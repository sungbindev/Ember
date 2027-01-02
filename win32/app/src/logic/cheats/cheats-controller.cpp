/*
 * ------------------------------------------------------------------------
 * 名称：cheats-controller.cpp
 * 说明：金手指模块控制器的实现，见 cheats-controller.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-10
 * ------------------------------------------------------------------------
 */

#include "logic/cheats/cheats-controller.hpp"

#include <algorithm>

#include "shared/i18n/i18n.hpp"

namespace ember::win32::logic {

using ::ember::i18n::tr;
using ::ember::i18n::trf;
using ::ember::i18n::trNoop;
using nlohmann::json;

namespace {

/** 用户可见的文字。 */
constexpr const char* kListFailed = trNoop("读取金手指失败");
constexpr const char* kUpdateFailed = trNoop("修改金手指失败");
constexpr const char* kRemoveFailed = trNoop("删除金手指失败");
constexpr const char* kSaveFailed = trNoop("保存金手指失败");
constexpr const char* kImportFailed = trNoop("导入金手指失败");
constexpr const char* kExportFailed = trNoop("导出金手指失败");
constexpr const char* kSearchFailed = trNoop("内存搜索失败");
constexpr const char* kSwitchFailed = trNoop("修改金手指总开关失败");
constexpr const char* kClearTitle = trNoop("删除全部金手指");
constexpr const char* kClearFailed = trNoop("删除全部金手指失败");

/** 搜索结果最多列出的个数。 */
constexpr int kMatchLimit = 100;

}  // namespace

CheatsController::CheatsController(contracts::RequestBroker& broker, contracts::CoreGateway& core, contracts::Confirmation& confirmation, contracts::ShellStateService& state) : broker_(broker), core_(core), confirmation_(confirmation), state_(state) {}

CheatsController::~CheatsController() {
  *alive_ = false;
  for (const auto& stop : stops_) stop();
}

std::function<void()> CheatsController::attach(contracts::ShellApi& shell) {
  const auto stopAll = [this] {
    for (const auto& stop : stops_) stop();
    stops_.clear();
    shell_ = nullptr;
    ++generation_;
    ++loadRequest_;
    ++matchRequest_;
  };
  stopAll();
  shell_ = &shell;
  stops_.push_back(core_.onEvent([this](const std::string& name, const json& data) { handleEvent(name, data); }));
  stops_.push_back(core_.onStatusChange([this](const contracts::CoreStatus& status) { handleCoreStatus(status); }));
  load();
  // 核心已经就绪时现在就恢复保存的总开关；还没就绪的在核心状态推送为运行中时恢复
  if (core_.status().state == contracts::CoreState::Running) applySavedMaster();
  return stopAll;
}

const CheatItem* CheatsController::find(int id) const {
  const auto found = std::find_if(listing_.items.begin(), listing_.items.end(), [id](const CheatItem& item) { return item.id == id; });
  return found == listing_.items.end() ? nullptr : &*found;
}

contracts::CheatsView CheatsController::view() const {
  contracts::CheatsView result;
  result.load = load_;
  result.message = message_;
  result.available = listing_.available;
  result.powered = listing_.powered;
  result.enabled = masterEnabled();
  result.limit = listing_.limit;
  if (load_ != contracts::CheatsLoad::Ready) return result;
  for (const CheatItem& item : listing_.items) result.rows.push_back(toRow(item));
  result.editor = editor_;
  result.search = search_;
  return result;
}

void CheatsController::changed() {
  const auto listeners = listeners_;
  for (const auto& [id, listener] : listeners) {
    if (listeners_.find(id) != listeners_.end()) listener();
  }
}

std::function<void()> CheatsController::subscribe(std::function<void()> handler) {
  const int id = nextListener_++;
  listeners_[id] = std::move(handler);
  const auto alive = alive_;
  return [this, alive, id] {
    if (*alive) listeners_.erase(id);
  };
}

void CheatsController::refreshMenu() {
  if (shell_ != nullptr) shell_->refreshCommands();
}

void CheatsController::ask(const std::string& name, json params, std::function<void(const contracts::CoreReply&)> done) {
  const auto alive = alive_;
  const auto generation = generation_;
  broker_.request(name, std::move(params), [this, alive, generation, done = std::move(done)](contracts::CoreReply reply) {
    if (!*alive || generation != generation_ || shell_ == nullptr) return;
    done(reply);
  });
}

void CheatsController::report(const std::string& text) {
  if (shell_ != nullptr) shell_->notify(text, contracts::NotificationLevel::Error);
}

void CheatsController::notifySuccess(const std::string& text) {
  if (shell_ != nullptr) shell_->notify(text, contracts::NotificationLevel::Success);
}

/* ---------------------------------------------------------------- 读取与事件 */

void CheatsController::load() {
  if (shell_ == nullptr) return;
  const auto current = ++loadRequest_;
  ask("cheats.list", json::object(), [this, current](const contracts::CoreReply& reply) {
    if (loadRequest_ != current) return;
    auto listing = reply.ok ? parseCheatListing(reply.result) : std::nullopt;
    if (!listing) {
      load_ = contracts::CheatsLoad::Failed;
      message_ = cheatErrorText(reply.ok ? contracts::CoreError{} : reply.error, tr(kListFailed));
      listing_ = {};
    } else {
      load_ = contracts::CheatsLoad::Ready;
      message_.clear();
      listing_ = std::move(*listing);
      settle();
    }
    changed();
    refreshMenu();
  });
}

void CheatsController::settle() {
  if (editor_.open && editor_.editId != 0 && find(editor_.editId) == nullptr) closeEditor();
  if (!listing_.available) {
    closeEditor();
    resetSearch(false);
  }
}

void CheatsController::openEditorDialog(const char* dialogId) {
  if (shell_ == nullptr) return;
  if (editorDialog_ != nullptr && std::string(editorDialog_) != dialogId) shell_->toggleDialog(editorDialog_);
  editorDialog_ = dialogId;
  shell_->openDialog(dialogId);
}

void CheatsController::closeEditor() {
  const bool wasOpen = editor_.open;
  editor_.open = false;
  const char* dialog = editorDialog_;
  editorDialog_ = nullptr;
  if (wasOpen && dialog != nullptr && shell_ != nullptr) shell_->toggleDialog(dialog);
}

void CheatsController::editorClosed() {
  editorDialog_ = nullptr;
  if (!editor_.open) return;
  editor_.open = false;
  changed();
}

void CheatsController::resetSearch(bool closeOnCore) {
  if (closeOnCore && searchId_ != 0 && shell_ != nullptr) ask("cheats.searchClose", {{"id", searchId_}}, [](const contracts::CoreReply&) {});
  searchId_ = 0;
  ++matchRequest_;
  search_ = {};
}

void CheatsController::handleEvent(const std::string& name, const json& data) {
  if (name == "cheats.changed") {
    load();
    return;
  }
  if (name == "cartridges.loaded" || name == "machines.changed") {
    // 换了游戏，旧的搜索与编辑作废。
    resetSearch(false);
    closeEditor();
    changed();
    load();
    return;
  }
  if (name == "runtime.stateChanged") {
    const std::string reason = data.is_object() ? data.value("reason", std::string{}) : std::string{};
    if (reason == "load" || reason == "eject") {
      resetSearch(false);
      closeEditor();
      changed();
    }
    load();
  }
}

void CheatsController::handleCoreStatus(const contracts::CoreStatus& status) {
  if (status.state == contracts::CoreState::Running) {
    load();
    applySavedMaster();
    return;
  }
  ++loadRequest_;
  ++matchRequest_;
  load_ = contracts::CheatsLoad::Loading;
  message_.clear();
  searchId_ = 0;
  search_ = {};
  changed();
}

/* ---------------------------------------------------------------- 列表的操作 */

void CheatsController::setMasterEnabled(bool enabled) {
  if (shell_ == nullptr) return;
  // 总开关记到外壳设置里，下次启动与核心重启后沿用
  if (state_.get().layout.cheatsEnabled != enabled) {
    shared::ShellLayout layout = state_.get().layout;
    layout.cheatsEnabled = enabled;
    state_.updateLayout(layout);
  }
  changed();
  refreshMenu();
  ask("cheats.setEnabled", {{"enabled", enabled}}, [this](const contracts::CoreReply& reply) {
    if (!reply.ok) report(cheatErrorText(reply.error, tr(kSwitchFailed)));
  });
}

void CheatsController::applySavedMaster() {
  // 核心每次启动总开关都是开，保存的也是开时不用发
  if (shell_ == nullptr || state_.get().layout.cheatsEnabled) return;
  ask("cheats.setEnabled", {{"enabled", false}}, [this](const contracts::CoreReply& reply) {
    if (!reply.ok) report(cheatErrorText(reply.error, tr(kSwitchFailed)));
  });
}

void CheatsController::setEnabled(int id, bool enabled) {
  if (shell_ == nullptr) return;
  ask("cheats.update", {{"id", id}, {"enabled", enabled}}, [this](const contracts::CoreReply& reply) {
    if (!reply.ok) {
      report(cheatErrorText(reply.error, tr(kUpdateFailed)));
      // 失败时界面上的勾选已经变了，重新读一次让它回到真实的状态。
      load();
      return;
    }
    const auto item = reply.result.is_object() && reply.result.contains("cheat") ? parseCheatItem(reply.result["cheat"]) : std::nullopt;
    if (!item) return;
    const auto found = std::find_if(listing_.items.begin(), listing_.items.end(), [&item](const CheatItem& existing) { return existing.id == item->id; });
    if (found != listing_.items.end()) *found = *item;
    changed();
  });
}

void CheatsController::remove(int id) {
  if (shell_ == nullptr) return;
  ask("cheats.remove", {{"id", id}}, [this, id](const contracts::CoreReply& reply) {
    if (!reply.ok) {
      report(cheatErrorText(reply.error, tr(kRemoveFailed)));
      return;
    }
    listing_.items.erase(std::remove_if(listing_.items.begin(), listing_.items.end(), [id](const CheatItem& item) { return item.id == id; }), listing_.items.end());
    settle();
    changed();
  });
}

void CheatsController::clearAll() {
  if (shell_ == nullptr || listing_.items.empty()) return;
  const std::size_t count = listing_.items.size();
  if (!confirmation_.ask(tr(kClearTitle), trf("删除这个游戏的全部 {count} 项金手指？删除后不能恢复。", {{"count", count}}))) return;
  ask("cheats.clear", json::object(), [this](const contracts::CoreReply& reply) {
    if (!reply.ok) {
      report(cheatErrorText(reply.error, tr(kClearFailed)));
      return;
    }
    listing_.items.clear();
    settle();
    changed();
    notifySuccess(trf("已删除 {count} 项金手指", {{"count", reply.result.is_object() ? reply.result.value("removed", 0) : 0}}));
  });
}

/* ---------------------------------------------------------------- 编辑区 */

void CheatsController::beginAdd() {
  if (shell_ == nullptr || !listing_.available) return;
  if (static_cast<int>(listing_.items.size()) >= listing_.limit) {
    report(trf("金手指最多 {limit} 项，先删掉不用的", {{"limit", listing_.limit}}));
    return;
  }
  const std::uint64_t revision = editor_.revision + 1;
  editor_ = {};
  editor_.open = true;
  editor_.revision = revision;
  changed();
  openEditorDialog(kCheatsAddDialogId);
}

void CheatsController::beginEdit(int id) {
  const CheatItem* item = find(id);
  if (item == nullptr) return;
  const std::uint64_t revision = editor_.revision + 1;
  editor_ = {};
  editor_.open = true;
  editor_.editId = id;
  editor_.editingPatch = item->patch;
  editor_.draft = draftFromItem(*item);
  editor_.revision = revision;
  changed();
  openEditorDialog(kCheatsEditDialogId);
}

void CheatsController::beginAddFromMatch(int address, int width) {
  if (shell_ == nullptr || !listing_.available) return;
  if (static_cast<int>(listing_.items.size()) >= listing_.limit) {
    report(trf("金手指最多 {limit} 项，先删掉不用的", {{"limit", listing_.limit}}));
    return;
  }
  const std::uint64_t revision = editor_.revision + 1;
  editor_ = {};
  editor_.open = true;
  editor_.revision = revision;
  editor_.draft.useCode = false;
  editor_.draft.address = addressText(address);
  editor_.draft.width = width;
  editor_.draft.value = "0";
  for (const contracts::CheatMatchRow& match : search_.matches) {
    if (match.address == address) editor_.draft.value = match.value;
  }
  changed();
  openEditorDialog(kCheatsAddDialogId);
}

void CheatsController::cancelEditor() {
  if (!editor_.open) return;
  closeEditor();
  changed();
}

contracts::CheatDraftCheck CheatsController::save(const contracts::CheatDraft& draft) {
  const DraftRequest request = editor_.editId == 0 ? buildAddRequest(draft) : buildEditRequest(editor_.editId, editor_.editingPatch, draft);
  if (!request.check.ok || shell_ == nullptr) return request.check;
  ask(request.request, request.params, [this](const contracts::CoreReply& reply) {
    if (!reply.ok) {
      report(cheatErrorText(reply.error, tr(kSaveFailed)));
      return;
    }
    const auto item = reply.result.is_object() && reply.result.contains("cheat") ? parseCheatItem(reply.result["cheat"]) : std::nullopt;
    if (item) {
      const auto found = std::find_if(listing_.items.begin(), listing_.items.end(), [&item](const CheatItem& existing) { return existing.id == item->id; });
      if (found != listing_.items.end()) {
        *found = *item;
      } else {
        listing_.items.push_back(*item);
        std::sort(listing_.items.begin(), listing_.items.end(), [](const CheatItem& a, const CheatItem& b) { return a.id < b.id; });
      }
    }
    closeEditor();
    changed();
  });
  return request.check;
}

/* ---------------------------------------------------------------- 导入与导出 */

void CheatsController::importFile() {
  if (shell_ == nullptr) return;
  ask("cheats.openImportFile", json::object(), [this](const contracts::CoreReply& reply) {
    if (!reply.ok) {
      report(cheatErrorText(reply.error, tr(kImportFailed)));
      return;
    }
    if (!reply.result.is_object() || reply.result.value("canceled", false)) return;
    const int added = reply.result.value("added", 0);
    const int skipped = reply.result.value("skipped", 0);
    notifySuccess(skipped > 0 ? trf("已导入 {added} 项金手指，跳过 {skipped} 项（重复、不合格或超过上限）", {{"added", added}, {"skipped", skipped}}) : trf("已导入 {added} 项金手指", {{"added", added}}));
  });
}

void CheatsController::exportFile() {
  if (shell_ == nullptr) return;
  ask("cheats.openExportFile", json::object(), [this](const contracts::CoreReply& reply) {
    if (!reply.ok) {
      report(cheatErrorText(reply.error, tr(kExportFailed)));
      return;
    }
    if (!reply.result.is_object() || reply.result.value("canceled", false)) return;
    notifySuccess(trf("已导出 {count} 项金手指", {{"count", reply.result.value("count", 0)}}));
  });
}

/* ---------------------------------------------------------------- 内存搜索 */

void CheatsController::loadMatches() {
  if (shell_ == nullptr || searchId_ == 0) return;
  const auto current = ++matchRequest_;
  ask("cheats.searchList", {{"id", searchId_}, {"limit", kMatchLimit}}, [this, current](const contracts::CoreReply& reply) {
    if (matchRequest_ != current) return;
    if (!reply.ok) {
      report(cheatErrorText(reply.error, tr(kSearchFailed)));
      return;
    }
    const auto listed = parseSearchListed(reply.result);
    if (!listed) return;
    search_.count = listed->count;
    search_.matches = listed->matches;
    changed();
  });
}

contracts::CheatSearchCheck CheatsController::searchStart(const contracts::CheatSearchInput& input) {
  const SearchRequest request = buildSearchStart(input);
  if (!request.check.ok || shell_ == nullptr) return request.check;
  // 重新开始：先把核心里旧的搜索结束掉。
  resetSearch(true);
  ask("cheats.searchStart", request.params, [this, input](const contracts::CoreReply& reply) {
    if (!reply.ok) {
      report(cheatErrorText(reply.error, tr(kSearchFailed)));
      changed();
      return;
    }
    const auto started = parseSearchStarted(reply.result);
    if (!started) return;
    searchId_ = started->id;
    search_ = {};
    search_.started = true;
    search_.width = input.width;
    search_.isSigned = input.isSigned;
    search_.count = started->count;
    changed();
    loadMatches();
  });
  return request.check;
}

contracts::CheatSearchCheck CheatsController::searchFilter(const contracts::CheatSearchInput& input) {
  if (searchId_ == 0) return {};
  contracts::CheatSearchInput filled = input;
  filled.width = search_.width;
  filled.isSigned = search_.isSigned;
  const SearchRequest request = buildSearchFilter(searchId_, filled);
  if (!request.check.ok || shell_ == nullptr) return request.check;
  ask("cheats.searchFilter", request.params, [this](const contracts::CoreReply& reply) {
    if (!reply.ok) {
      report(cheatErrorText(reply.error, tr(kSearchFailed)));
      if (reply.error.code == "cheats.noSearch") {
        resetSearch(false);
        changed();
      }
      return;
    }
    const auto started = parseSearchStarted(reply.result);
    if (!started) return;
    search_.count = started->count;
    changed();
    loadMatches();
  });
  return request.check;
}

void CheatsController::searchClose() {
  if (searchId_ == 0) return;
  resetSearch(true);
  changed();
}

}  // namespace ember::win32::logic
