/*
 * ------------------------------------------------------------------------
 * 名称：media-controller.cpp
 * 说明：介质模块控制器的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-25
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "logic/media/media-controller.hpp"

#include "shared/i18n/i18n.hpp"
#include "shared/machine-cards/missing-cards.hpp"





namespace ember::win32::logic {

using ::ember::i18n::tr;
using ::ember::i18n::trf;
using ::ember::i18n::trNoop;

namespace {

constexpr const char* kOpenPrinterDirectory = trNoop("打开输出目录");
/** 运行期间读取打印机状态的间隔（毫秒）；系统栏的打印中动画也按这个节奏换帧。 */
constexpr unsigned kPrinterPollMilliseconds = 400;

std::string failedText(const std::string& action, const std::string& reason) { return trf("{action}失败：{reason}", {{"action", action}, {"reason", reason}}); }

std::string messageOf(const nlohmann::json& data) {
  const auto found = data.is_object() ? data.find("message") : data.end();
  return found != data.end() && found->is_string() ? found->get<std::string>() : std::string();
}

}  // namespace

MediaController::MediaController(contracts::RequestBroker& broker, contracts::CoreGateway& core, contracts::ShellStateService& state) : broker_(broker), core_(core), state_(state) {}

MediaController::~MediaController() {
  *alive_ = false;
  for (const auto& stop : stops_) stop();
}

std::function<void()> MediaController::attach(contracts::ShellApi& shell) {
  const auto stopAll = [this] {
    stopPrinterPoll();
    for (const auto& stop : stops_) stop();
    stops_.clear();
    shell_ = nullptr;
    ++generation_;
    ++floppyRequest_;
    ++printerRequest_;
    ++tapeRequest_;
    ++timelineRequest_;
  };
  stopAll();
  shell_ = &shell;
  stops_.push_back(core_.onEvent([this](const std::string& name, const nlohmann::json& data) { handleEvent(name, data); }));
  stops_.push_back(core_.onStatusChange([this](const contracts::CoreStatus& status) { handleCoreStatus(status); }));
  /* 接上时核心已经在运行：先送打印机、纸与输出格式的选择，之后核心每次重新运行由 handleCoreStatus 再送。 */
  if (core_.status().state == contracts::CoreState::Running) {
    sendPrinterPaper();
    sendPrinterModel();
    sendPrinterFormat();
    sendPcLinkDirectory();
  }
  refreshAll();
  return stopAll;
}

contracts::MediaView MediaController::view() const {
  contracts::MediaView view = buildMediaView(floppies_, tape_, buildPrinterView(printerModel(), printerPaper(), printerFormat(), printer_), expansion_, ports_, modemStatus_);
  view.pcLinkDirectory = state_.get().layout.pcLinkDirectory;
  return view;
}

void MediaController::changed() {
  // 回调里可能取消订阅，先复制一份再逐个调用
  const auto listeners = listeners_;
  for (const auto& [id, listener] : listeners) {
    if (listeners_.find(id) != listeners_.end()) listener();
  }
  if (shell_ != nullptr) shell_->refreshCommands();
}

std::function<void()> MediaController::subscribe(std::function<void()> handler) {
  const int id = nextListener_++;
  listeners_[id] = std::move(handler);
  const auto alive = alive_;
  return [this, alive, id] {
    if (*alive) listeners_.erase(id);
  };
}

void MediaController::ask(const std::string& name, nlohmann::json params, std::function<void(const contracts::CoreReply&)> done) {
  const auto alive = alive_;
  const auto generation = generation_;
  broker_.request(name, std::move(params), [this, alive, generation, done = std::move(done)](contracts::CoreReply reply) {
    // 控制器已经销毁，或这之间断开过、重新接上过：旧的回复不处理
    if (!*alive || generation != generation_ || shell_ == nullptr) return;
    done(reply);
  });
}

void MediaController::report(const std::string& action, const std::string& reason) {
  if (shell_ != nullptr) shell_->notify(failedText(action, reason), contracts::NotificationLevel::Error);
}

void MediaController::perform(const std::string& action, const std::string& request, nlohmann::json params) {
  if (shell_ == nullptr) return;
  ask(request, std::move(params), [this, action](const contracts::CoreReply& reply) {
    if (!reply.ok) report(action, reply.error.message);
    refreshAll();
  });
}

void MediaController::insertFloppy(int drive) { perform(tr("载入软盘镜像"), "media.openFloppy", {{"drive", drive}}); }

void MediaController::insertDroppedFloppy(int drive, std::int64_t droppedId) { perform(tr("载入软盘镜像"), "media.openFloppy", {{"drive", drive}, {"droppedId", droppedId}}); }

void MediaController::ejectFloppy(int drive) { perform(tr("取出软盘"), "media.floppyEject", {{"drive", drive}}); }

void MediaController::setWriteProtected(int drive, bool writeProtected) { perform(tr("设置写保护"), "media.floppyWriteProtect", {{"drive", drive}, {"writeProtected", writeProtected}}); }

void MediaController::ejectTape() { perform(tr("取出磁带"), "media.tapeEject", nlohmann::json::object()); }

void MediaController::loadDroppedTape(std::int64_t droppedId) { perform(tr("载入磁带"), "media.openTape", {{"droppedId", droppedId}}); }

void MediaController::recordTape() { perform(tr("磁带录音"), "media.openTapeRecording", nlohmann::json::object()); }

void MediaController::stopTape() { perform(tr("停止磁带"), "media.tapeStop", nlohmann::json::object()); }

void MediaController::seekTape(double seconds) { perform(tr("磁带定位"), "media.tapeSeek", {{"position", seconds}}); }

contracts::MediaTimelineView MediaController::timelineView() const { return buildTimelineView(tape_, timeline_); }

void MediaController::playTape() {
  if (shell_ == nullptr) return;
  if (tape_ && tape_->loaded) {
    perform(tr("播放磁带"), "media.tapePlay", nlohmann::json::object());
    return;
  }
  // 没有磁带：先选磁带，载入后立即开始播放；用户取消时什么都不发生
  ask("media.openTape", nlohmann::json::object(), [this](const contracts::CoreReply& reply) {
    if (!reply.ok) {
      report(tr("播放磁带"), reply.error.message);
      refreshAll();
      return;
    }
    const bool canceled = reply.result.is_object() && reply.result.value("canceled", false);
    const auto loaded = reply.result.is_object() && reply.result.contains("status") ? parseTape(reply.result["status"]) : std::nullopt;
    if (!canceled && loaded) {
      perform(tr("播放磁带"), "media.tapePlay", nlohmann::json::object());
      return;
    }
    refreshAll();
  });
}

void MediaController::handleEvent(const std::string& name, const nlohmann::json& data) {
  // 授权运行的开始与结束不改变介质与电源，不重读
  if (name == "runtime.stateChanged" && data.is_object() && data.contains("reason") && (data["reason"] == "run" || data["reason"] == "runEnded")) return;
  if (name == "media.changed" || name == "runtime.stateChanged" || name == "machines.changed" || name == "machines.portsChanged" || name == "devices.attachmentsChanged") {
    refreshAll();
  } else if (name == "media.printed") {
    refreshPrinter();
    const auto file = data.is_object() ? data.find("fileName") : data.end();
    const auto page = data.is_object() ? data.find("page") : data.end();
    // 同一页接着打印后再次输出（替换了原文件）时不再通知
    const bool updated = data.is_object() && data.value("updated", false);
    if (!updated && file != data.end() && file->is_string() && page != data.end() && page->is_number_integer() && shell_ != nullptr) {
      shell_->notify(trf("打印机输出了第 {page} 页：{file}", {{"page", page->get<int>()}, {"file", file->get<std::string>()}}), contracts::NotificationLevel::Info, {tr(kOpenPrinterDirectory), [this] { openPrinterDirectory(); }});
    }
  } else if (name == "media.printFailed") {
    report(tr("打印机输出"), messageOf(data));
  } else if (name == "media.tapeAnalyzed") {
    refreshTimeline();
  } else if (name == "media.floppySaveFailed") {
    report(tr("自动保存软盘镜像"), messageOf(data));
  }
}

void MediaController::handleCoreStatus(const contracts::CoreStatus& status) {
  if (status.state == contracts::CoreState::Running) {
    sendPrinterPaper();
    sendPrinterModel();
    sendPrinterFormat();
    sendPcLinkDirectory();
    refreshAll();
    startPrinterPoll();
    return;
  }
  clear();
}

const std::string& MediaController::printerModel() const { return state_.get().layout.printerModel; }

const std::string& MediaController::printerPaper() const { return state_.get().layout.printerPaper; }

const std::string& MediaController::printerFormat() const { return state_.get().layout.printerFormat; }

void MediaController::setPrinterModel(const std::string& model) {
  if (model == printerModel()) return;
  shared::ShellLayout layout = state_.get().layout;
  layout.printerModel = model;
  state_.updateLayout(layout);
  sendPrinterModel();
  changed();
}

void MediaController::sendPrinterModel() {
  if (shell_ == nullptr) return;
  ask("media.printerSetModel", {{"model", printerModel()}}, [this](const contracts::CoreReply& reply) {
    if (!reply.ok) report(tr("选择打印机"), reply.error.message);
    refreshPrinter();
  });
}

void MediaController::setPrinterWide(bool wide) {
  const std::string paper = wide ? shared::kWidePaper : shared::kNarrowPaper;
  if (paper == printerPaper()) return;
  shared::ShellLayout layout = state_.get().layout;
  layout.printerPaper = paper;
  state_.updateLayout(layout);
  sendPrinterPaper();
  changed();
}

void MediaController::sendPrinterPaper() {
  if (shell_ == nullptr) return;
  ask("media.printerSetPaper", {{"paper", printerPaper()}}, [this](const contracts::CoreReply& reply) {
    if (!reply.ok) report(tr("选择打印纸"), reply.error.message);
  });
}

void MediaController::setPrinterFormat(const std::string& format) {
  if (format == printerFormat()) return;
  shared::ShellLayout layout = state_.get().layout;
  layout.printerFormat = format;
  state_.updateLayout(layout);
  sendPrinterFormat();
  changed();
}

void MediaController::sendPrinterFormat() {
  if (shell_ == nullptr) return;
  ask("media.printerSetFormat", {{"format", printerFormat()}}, [this](const contracts::CoreReply& reply) {
    if (!reply.ok) report(tr("选择输出格式"), reply.error.message);
  });
}

void MediaController::ejectPaper() { perform(tr("退纸"), "media.printerFlush", nlohmann::json::object()); }

void MediaController::startPrinterPoll() {
  if (printerPollTimer_ != 0 || shell_ == nullptr) return;
  printerPollTimer_ = shell_->startTimer(kPrinterPollMilliseconds, [this] {
    printerPollTimer_ = 0;
    if (shell_ == nullptr) return;
    refreshPrinter();
    refreshModem();
    startPrinterPoll();
  });
}

void MediaController::stopPrinterPoll() {
  if (printerPollTimer_ != 0 && shell_ != nullptr) shell_->stopTimer(printerPollTimer_);
  printerPollTimer_ = 0;
}

void MediaController::openPrinterDirectory() {
  if (shell_ == nullptr) return;
  ask("media.openPrinterDirectory", nlohmann::json::object(), [this](const contracts::CoreReply& reply) {
    if (!reply.ok) shell_->notify(reply.error.message, contracts::NotificationLevel::Error);
  });
}

void MediaController::refreshAll() {
  refreshFloppies();
  refreshPrinter();
  refreshTape();
  refreshExpansion();
}

void MediaController::refreshExpansion() {
  if (shell_ == nullptr) return;
  const auto current = ++expansionRequest_;
  ask("runtime.status", nlohmann::json::object(), [this, current](const contracts::CoreReply& reply) {
    if (!reply.ok || expansionRequest_ != current) return;
    std::string machine;
    if (reply.result.is_object() && reply.result.contains("machine") && reply.result["machine"].is_string()) machine = reply.result["machine"].get<std::string>();
    runningMachine_ = machine;
    // 还没有开机时没有主机型号，按记住的已选机型显示
    if (machine.empty()) machine = state_.get().layout.selectedMachine.value_or(std::string());
    ask("machines.list", nlohmann::json::object(), [this, current, machine](const contracts::CoreReply& listReply) {
      if (!listReply.ok || expansionRequest_ != current) return;
      bool firstFloppy = false;
      bool secondFloppy = false;
      if (listReply.result.is_object() && listReply.result.contains("machines") && listReply.result["machines"].is_array()) {
        for (const auto& item : listReply.result["machines"]) {
          if (item.is_object() && item.value("id", std::string()) == machine) {
            firstFloppy = item.value("firstFloppy", true);
            secondFloppy = item.value("secondFloppy", false);
          }
        }
      }
      if (machine.empty()) {
        applyExpansion(current, machine, firstFloppy, secondFloppy, {});
        applyPorts(current, {});
        return;
      }
      ask("machines.listPorts", {{"machine", machine}}, [this, current](const contracts::CoreReply& portsReply) {
        applyPorts(current, portsReply.ok ? parsePortRows(portsReply.result) : std::vector<contracts::MediaPortRow>());
      });
      ask("machines.listSlots", {{"machine", machine}}, [this, current, machine, firstFloppy, secondFloppy](const contracts::CoreReply& slotsReply) {
        if (expansionRequest_ != current) return;
        applyExpansion(current, machine, firstFloppy, secondFloppy, slotsReply.ok ? parseSlotRows(slotsReply.result) : std::vector<contracts::MediaSlotRow>());
      });
    });
  });
}

void MediaController::applyExpansion(std::uint64_t request, const std::string& machine, bool firstFloppy, bool secondFloppy, std::vector<contracts::MediaSlotRow> slots) {
  if (expansionRequest_ != request) return;
  contracts::MediaExpansionRow next;
  next.slots = std::move(slots);
  next.firstFloppy = firstFloppy;
  next.secondFloppy = secondFloppy;
  currentMachine_ = machine;
  if (next == expansion_) return;
  expansion_ = std::move(next);
  changed();
}

void MediaController::applyPorts(std::uint64_t request, std::vector<contracts::MediaPortRow> ports) {
  if (expansionRequest_ != request || ports == ports_) return;
  ports_ = std::move(ports);
  changed();
  refreshModem();
}

void MediaController::setPortDevice(const std::string& port, const std::string& device) {
  if (shell_ == nullptr || currentMachine_.empty()) return;
  ask("machines.setPortDevice", {{"machine", currentMachine_}, {"port", port}, {"device", device}}, [this](const contracts::CoreReply& reply) {
    if (!reply.ok) report(tr("选择端口设备"), reply.error.message);
    refreshAll();
  });
}

void MediaController::choosePcLinkDirectory() {
  if (shell_ == nullptr) return;
  ask("preferences.pickDirectory", {{"id", "pcLink"}}, [this](const contracts::CoreReply& reply) {
    if (!reply.ok || reply.result.value("canceled", true)) return;
    const std::string path = reply.result.value("path", "");
    if (path.empty()) return;
    shared::ShellLayout layout = state_.get().layout;
    layout.pcLinkDirectory = path;
    state_.updateLayout(layout);
    sendPcLinkDirectory();
    /* 选目录的同时把并口换成 PC 通讯电缆。 */
    if (!currentMachine_.empty()) {
      ask("machines.setPortDevice", {{"machine", currentMachine_}, {"port", "parallel"}, {"device", "pclink"}}, [this](const contracts::CoreReply& portReply) {
        if (!portReply.ok) report(tr("选择 PC 通讯电缆"), portReply.error.message);
        refreshAll();
      });
    }
  });
}

void MediaController::sendPcLinkDirectory() {
  if (shell_ == nullptr) return;
  ask("machines.setPcLinkDirectory", {{"path", state_.get().layout.pcLinkDirectory}}, [this](const contracts::CoreReply& reply) {
    if (!reply.ok) report(tr("设置 PC 通讯共享目录"), reply.error.message);
  });
}

void MediaController::applySlots(const std::string& machine) {
  // 插拔卡是硬件配置变化：正在运行这个机型时重新装配开机生效，否则下次开机时生效
  if (runningMachine_ != machine) {
    refreshAll();
    return;
  }
  ask("machines.boot", {{"machine", machine}}, [this](const contracts::CoreReply& reply) {
    if (!reply.ok) {
      report(tr("开机"), reply.error.message);
    } else if (const std::string notice = shared::missingCardsNotice(reply.result); !notice.empty() && shell_ != nullptr) {
      shell_->notify(notice, contracts::NotificationLevel::Warning);
    }
    refreshAll();
  });
}

void MediaController::insertCard(int slot, const contracts::MediaSlotCard& card) {
  if (shell_ == nullptr || currentMachine_.empty()) return;
  const std::string machine = currentMachine_;
  nlohmann::json params = {{"machine", machine}, {"slot", slot}};
  if (card.kind == "rom") params["file"] = card.name;
  else params["card"] = card.card;
  ask("machines.insertCard", std::move(params), [this, machine, name = card.name](const contracts::CoreReply& reply) {
    if (!reply.ok) {
      report(trf("插入{card}", {{"card", name}}), reply.error.message);
      refreshAll();
      return;
    }
    applySlots(machine);
  });
}

void MediaController::chooseCardRom(int slot) {
  if (shell_ == nullptr || currentMachine_.empty()) return;
  const std::string machine = currentMachine_;
  ask("machines.openCardRom", {{"machine", machine}, {"slot", slot}}, [this, machine](const contracts::CoreReply& reply) {
    if (!reply.ok) {
      report(tr("导入卡 ROM"), reply.error.message);
      refreshAll();
      return;
    }
    // 用户取消选择时什么都不发生
    if (reply.result.is_object() && reply.result.value("canceled", false)) return;
    applySlots(machine);
  });
}

void MediaController::removeCard(int slot) {
  if (shell_ == nullptr || currentMachine_.empty()) return;
  const std::string machine = currentMachine_;
  ask("machines.removeCard", {{"machine", machine}, {"slot", slot}}, [this, machine](const contracts::CoreReply& reply) {
    if (!reply.ok) {
      report(tr("卸载卡"), reply.error.message);
      refreshAll();
      return;
    }
    applySlots(machine);
  });
}

void MediaController::refreshFloppies() {
  if (shell_ == nullptr) return;
  const auto current = ++floppyRequest_;
  ask("media.floppyStatus", nlohmann::json::object(), [this, current](const contracts::CoreReply& reply) {
    // 核心没有就绪时读不到，等核心状态推送后再读，不报错
    if (!reply.ok || floppyRequest_ != current) return;
    auto next = parseFloppies(reply.result);
    if (next == floppies_) return;
    floppies_ = std::move(next);
    changed();
  });
}

void MediaController::refreshPrinter() {
  if (shell_ == nullptr) return;
  const auto current = ++printerRequest_;
  ask("media.printerStatus", nlohmann::json::object(), [this, current](const contracts::CoreReply& reply) {
    if (!reply.ok || printerRequest_ != current) return;
    const auto next = parsePrinter(reply.result);
    if (next == printer_) return;
    printer_ = next;
    changed();
  });
}

void MediaController::refreshModem() {
  if (shell_ == nullptr) return;
  const bool attached = std::any_of(ports_.begin(), ports_.end(), [](const contracts::MediaPortRow& port) { return port.device == "modem" && port.occupiedBy.empty(); });
  if (!attached) {
    ++modemRequest_;
    if (!modemStatus_.empty()) {
      modemStatus_.clear();
      changed();
    }
    return;
  }
  const auto current = ++modemRequest_;
  ask("modem.status", nlohmann::json::object(), [this, current](const contracts::CoreReply& reply) {
    if (!reply.ok || modemRequest_ != current) return;
    auto next = parseModemStatusText(reply.result);
    if (next == modemStatus_) return;
    modemStatus_ = std::move(next);
    changed();
  });
}

void MediaController::refreshTape() {
  if (shell_ == nullptr) return;
  const auto current = ++tapeRequest_;
  ask("media.tapeStatus", nlohmann::json::object(), [this, current](const contracts::CoreReply& reply) {
    if (!reply.ok || tapeRequest_ != current) return;
    const auto next = reply.result.is_object() && reply.result.contains("status") ? parseTape(reply.result["status"]) : std::nullopt;
    const bool tapeChanged = next != tape_;
    tape_ = next;
    // 没有磁带时时间轴作废；换了一盘或还在分析时重新读（分析中时磁带状态可能一直没变，进度要靠这里推进）
    if (!tape_ || !tape_->loaded) timeline_.reset();
    if (timelineNeedsRefresh(tape_, timeline_)) refreshTimeline();
    if (tapeChanged) changed();
  });
}

void MediaController::refreshTimeline() {
  if (shell_ == nullptr) return;
  const auto current = ++timelineRequest_;
  ask("media.tapeTimeline", nlohmann::json::object(), [this, current](const contracts::CoreReply& reply) {
    if (!reply.ok || timelineRequest_ != current) return;
    auto next = parseTimeline(reply.result);
    if (next == timeline_) return;
    timeline_ = std::move(next);
    changed();
  });
}

void MediaController::clear() {
  stopPrinterPoll();
  ++floppyRequest_;
  ++printerRequest_;
  ++expansionRequest_;
  ++tapeRequest_;
  ++timelineRequest_;
  floppies_.clear();
  printer_.reset();
  expansion_ = {};
  ports_.clear();
  currentMachine_.clear();
  runningMachine_.clear();
  modemStatus_.clear();
  ++modemRequest_;
  tape_.reset();
  timeline_.reset();
  changed();
}

}  // namespace ember::win32::logic
