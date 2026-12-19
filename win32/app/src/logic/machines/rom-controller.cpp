/*
 * ------------------------------------------------------------------------
 * 名称：rom-controller.cpp
 * 说明：“机型与 ROM”对话框控制器的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-21
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "logic/machines/rom-controller.hpp"

#include <algorithm>

#include "shared/i18n/i18n.hpp"





namespace ember::win32::logic {

using ::ember::i18n::tr;
using ::ember::i18n::trf;

RomController::RomController(contracts::RequestBroker& broker, contracts::CoreGateway& core, contracts::RomArchiveSource& archive) : broker_(broker), core_(core), archive_(archive) {}

RomController::~RomController() {
  *alive_ = false;
  for (const auto& stop : stops_) stop();
}

std::function<void()> RomController::attach(contracts::ShellApi& shell) {
  const auto stopAll = [this] {
    for (const auto& stop : stops_) stop();
    stops_.clear();
    shell_ = nullptr;
    ++generation_;
    ++loadRequest_;
    // 断开外壳后未回来的下载回复被丢弃，下载中的标记一并清掉
    downloading_ = false;
    downloadProgress_ = 0;
    picker_ = {};
  };
  stopAll();
  shell_ = &shell;
  stops_.push_back(core_.onEvent([this](const std::string& name, const nlohmann::json&) { handleEvent(name); }));
  stops_.push_back(core_.onStatusChange([this](const contracts::CoreStatus& status) { handleCoreStatus(status); }));
  stops_.push_back(archive_.subscribeProgress([this](double value) {
    if (!downloading_) return;
    downloadProgress_ = value;
    changed();
  }));
  load();
  return stopAll;
}

contracts::RomView RomController::view() const {
  contracts::RomView result;
  result.load = load_;
  result.message = message_;
  result.downloading = downloading_;
  result.downloadProgress = downloadProgress_;
  if (load_ == contracts::MachinesLoad::Ready) result.rows = buildRomRows(machines_);
  return result;
}

void RomController::changed() {
  const auto listeners = listeners_;
  for (const auto& [id, listener] : listeners) {
    if (listeners_.find(id) != listeners_.end()) listener();
  }
}

std::function<void()> RomController::subscribe(std::function<void()> handler) {
  const int id = nextListener_++;
  listeners_[id] = std::move(handler);
  const auto alive = alive_;
  return [this, alive, id] {
    if (*alive) listeners_.erase(id);
  };
}

void RomController::ask(const std::string& name, nlohmann::json params, std::function<void(const contracts::CoreReply&)> done) {
  const auto alive = alive_;
  const auto generation = generation_;
  broker_.request(name, std::move(params), [this, alive, generation, done = std::move(done)](contracts::CoreReply reply) {
    if (!*alive || generation != generation_ || shell_ == nullptr) return;
    done(reply);
  });
}

void RomController::report(const std::string& text) {
  if (shell_ != nullptr) shell_->notify(text, contracts::NotificationLevel::Error);
}

void RomController::notifySuccess(const std::string& text) {
  if (shell_ != nullptr) shell_->notify(text, contracts::NotificationLevel::Success);
}

const Machine* RomController::find(const std::string& id) const {
  for (const Machine& machine : machines_) {
    if (machine.id == id) return &machine;
  }
  return nullptr;
}

void RomController::load() {
  if (shell_ == nullptr) return;
  const auto current = ++loadRequest_;
  ask("machines.list", nlohmann::json::object(), [this, current](const contracts::CoreReply& reply) {
    if (loadRequest_ != current) return;
    auto machines = reply.ok ? parseRomMachines(reply.result) : std::nullopt;
    if (!machines) {
      load_ = contracts::MachinesLoad::Failed;
      message_ = machineErrorText(reply.ok ? contracts::CoreError{} : reply.error);
      machines_.clear();
    } else {
      load_ = contracts::MachinesLoad::Ready;
      message_.clear();
      machines_ = std::move(*machines);
    }
    changed();
  });
}

void RomController::handleEvent(const std::string& name) {
  if (name == "machines.changed") load();
}

void RomController::handleCoreStatus(const contracts::CoreStatus& status) {
  if (status.state == contracts::CoreState::Running) {
    load();
    return;
  }
  ++loadRequest_;
  load_ = contracts::MachinesLoad::Loading;
  message_.clear();
  machines_.clear();
  changed();
}

void RomController::choose(const std::string& machine) {
  if (shell_ == nullptr) return;
  ask("machines.listRoms", {{"machine", machine}}, [this, machine](const contracts::CoreReply& reply) {
    if (!reply.ok) {
      report(machineErrorText(reply.error));
      return;
    }
    const auto versions = parseRomVersions(reply.result);
    if (!versions) {
      report(machineErrorText({}));
      return;
    }
    if (versions->empty()) {
      chooseFile(machine);
      return;
    }
    const Machine* known = find(machine);
    picker_.machine = machine;
    picker_.name = known != nullptr ? known->name : machine;
    picker_.choices = buildRomChoices(*versions);
    changed();
    shell_->openDialog(kMachineVersionsDialogId);
  });
}

void RomController::pickVersion(const std::string& fileName) {
  if (shell_ == nullptr) return;
  const std::string machine = picker_.machine;
  const std::string name = picker_.name;
  const bool current = std::any_of(picker_.choices.begin(), picker_.choices.end(), [&fileName](const contracts::RomChoice& choice) { return choice.selected && choice.fileName == fileName; });
  const Machine* known = find(machine);
  const bool hadRom = known != nullptr && known->hasRom;
  shell_->toggleDialog(kMachineVersionsDialogId);
  if (current) return;
  ask("machines.selectRom", {{"machine", machine}, {"fileName", fileName}}, [this, name, fileName, hadRom](const contracts::CoreReply& reply) {
    if (!reply.ok) {
      report(machineErrorText(reply.error));
      return;
    }
    notifySuccess(trf("{hadRom}{name} 的 ROM：{fileName}", {{"hadRom", std::string(hadRom ? tr("已替换 ") : tr("已添加 "))}, {"name", name}, {"fileName", fileName}}));
  });
}

void RomController::pickFile() {
  if (shell_ == nullptr) return;
  const std::string machine = picker_.machine;
  shell_->toggleDialog(kMachineVersionsDialogId);
  chooseFile(machine);
}

void RomController::chooseFile(const std::string& machine) {
  if (shell_ == nullptr) return;
  const Machine* known = find(machine);
  const std::string name = known != nullptr ? known->name : machine;
  const bool hadRom = known != nullptr && known->hasRom;
  ask("machines.openRom", {{"machine", machine}}, [this, name, hadRom](const contracts::CoreReply& reply) {
    if (!reply.ok) {
      report(machineErrorText(reply.error));
      return;
    }
    if (!reply.result.is_object() || reply.result.value("canceled", false) || !reply.result.contains("machine")) return;
    const auto updated = parseRomMachine(reply.result["machine"]);
    if (!updated || !updated->hasRom) return;
    notifySuccess(trf("{hadRom}{name} 的 ROM：{romFileName}", {{"hadRom", std::string(hadRom ? tr("已替换 ") : tr("已添加 "))}, {"name", name}, {"romFileName", updated->romFileName}}));
  });
}

void RomController::chooseDirectory() {
  if (shell_ == nullptr) return;
  ask("machines.openRoms", nlohmann::json::object(), [this](const contracts::CoreReply& reply) {
    if (!reply.ok) {
      report(machineErrorText(reply.error));
      return;
    }
    if (!reply.result.is_object() || reply.result.value("canceled", false)) return;
    const auto summary = parseRomImport(reply.result);
    if (!summary) return;
    const auto notice = romImportNotice(*summary);
    shell_->notify(notice.first, notice.second);
  });
}

void RomController::download() {
  if (shell_ == nullptr || downloading_) return;
  downloading_ = true;
  downloadProgress_ = 0;
  changed();
  ask("machines.downloadRoms", nlohmann::json::object(), [this](const contracts::CoreReply& reply) {
    downloading_ = false;
    downloadProgress_ = 0;
    changed();
    if (!reply.ok) {
      report(machineErrorText(reply.error));
      return;
    }
    const auto summary = parseRomImport(reply.result);
    if (!summary) return;
    const auto notice = romDownloadNotice(*summary);
    shell_->notify(notice.first, notice.second);
  });
}

void RomController::remove(const std::string& machine) {
  if (shell_ == nullptr) return;
  const Machine* known = find(machine);
  const std::string name = known != nullptr ? known->name : machine;
  ask("machines.removeRom", {{"machine", machine}}, [this, name](const contracts::CoreReply& reply) {
    if (!reply.ok) {
      report(machineErrorText(reply.error));
      return;
    }
    notifySuccess(trf("已移除 {name} 的 ROM", {{"name", name}}));
  });
}

void RomController::openDirectory() {
  if (shell_ == nullptr) return;
  ask("machines.openRomDirectory", nlohmann::json::object(), [this](const contracts::CoreReply& reply) {
    if (!reply.ok) report(machineErrorText(reply.error));
  });
}

}  // namespace ember::win32::logic
