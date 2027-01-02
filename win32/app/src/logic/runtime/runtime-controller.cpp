/*
 * ------------------------------------------------------------------------
 * 名称：runtime-controller.cpp
 * 说明：运行模块控制器的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-25
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "logic/runtime/runtime-controller.hpp"

#include <algorithm>
#include <cmath>

#include "shared/i18n/i18n.hpp"
#include "shared/machine-cards/missing-cards.hpp"





namespace ember::win32::logic {

using ::ember::i18n::tr;
using ::ember::i18n::trf;

namespace {

/** 最后一次授权运行的事件之后，调试运行中的状态再保持这么久。 */
constexpr unsigned kDebugHoldMilliseconds = 800;

std::string failedText(const std::string& action, const std::string& reason) { return trf("{action}失败：{reason}", {{"action", action}, {"reason", reason}}); }

}  // namespace

RuntimeController::RuntimeController(contracts::RequestBroker& broker, contracts::CoreGateway& core, contracts::ShellStateService& state) : broker_(broker), core_(core), state_(state) {}

RuntimeController::~RuntimeController() {
  *alive_ = false;
  if (skinUnsubscribe_) skinUnsubscribe_();
  for (const auto& stop : stops_) stop();
}

void RuntimeController::setSkinSource(contracts::SkinSource& source) {
  if (skinUnsubscribe_) skinUnsubscribe_();
  skinSource_ = &source;
  skinUnsubscribe_ = source.subscribe([this] { changed(); });
}

std::function<void()> RuntimeController::attach(contracts::ShellApi& shell) {
  const auto stopAll = [this] {
    for (const auto& stop : stops_) stop();
    stops_.clear();
    if (debugTimer_ != 0 && shell_ != nullptr) shell_->stopTimer(debugTimer_);
    if (movieTimer_ != 0 && shell_ != nullptr) shell_->stopTimer(movieTimer_);
    debugTimer_ = 0;
    movieTimer_ = 0;
    debugDriven_ = false;
    movieBusy_ = false;
    stepping_ = false;
    shell_ = nullptr;
    ++generation_;
    ++statusRequest_;
    ++movieRequest_;
  };
  stopAll();
  shell_ = &shell;
  stops_.push_back(core_.onEvent([this](const std::string& name, const nlohmann::json& data) { handleEvent(name, data); }));
  stops_.push_back(core_.onStatusChange([this](const contracts::CoreStatus& status) { handleCoreStatus(status); }));
  if (const auto& saved = state_.get().layout.selectedMachine) selectedMachine_ = *saved;
  refreshAll();
  // 核心已经就绪时现在就恢复保存的速度与制式；还没就绪的在核心状态推送为运行中时恢复
  if (core_.status().state == contracts::CoreState::Running) {
    applySavedSpeed();
    applySavedRegion();
  }
  return stopAll;
}

contracts::RuntimeControls RuntimeController::availability() const { return controlAvailability(status_, selectedMachine_, machines_); }

bool RuntimeController::debugDriven() const { return debugDriven_ && status_ && status_->machine && status_->powerOn; }

contracts::MachineState RuntimeController::displayState() const { return debugDriven() ? contracts::MachineState::Running : machineState(status_); }

std::string RuntimeController::pauseToggleLabel() const { return debugDriven() ? std::string(tr("暂停")) : pauseToggleText(status_); }

void RuntimeController::markDebugDriven() {
  if (shell_ == nullptr) return;
  if (debugTimer_ != 0) shell_->stopTimer(debugTimer_);
  const auto alive = alive_;
  debugTimer_ = shell_->startTimer(kDebugHoldMilliseconds, [this, alive] {
    if (!*alive) return;
    debugTimer_ = 0;
    debugDriven_ = false;
    changed();
  });
  if (debugDriven_) return;
  debugDriven_ = true;
  changed();
}

void RuntimeController::clearDebugDriven() {
  if (debugTimer_ != 0 && shell_ != nullptr) shell_->stopTimer(debugTimer_);
  debugTimer_ = 0;
  if (!debugDriven_) return;
  debugDriven_ = false;
  changed();
}

contracts::RuntimeView RuntimeController::view() const {
  contracts::RuntimeView result;
  result.state = displayState();
  result.powerToggleText = powerToggleText(status_);
  result.pauseToggleText = pauseToggleLabel();
  result.controls = availability();
  result.volume = volume_;
  result.muted = muted_;
  result.capturesMouse = capturesMouse(screen_.captureMouse, status_);
  result.exclusiveKeyboard = exclusiveKeyboard(familyKeyboard_, status_);
  result.padHints = padOccupancyHints(status_);
  result.resetCount = resetCount_;
  if (status_ && status_->region) {
    for (const RegionChoice& choice : regionChoices(status_)) {
      if (choice.id == *status_->region) result.regionLabel = choice.label;
    }
  }
  result.speedLabel = status_ && status_->maxSpeed ? tr("不限速") : std::to_string(speedPercent()) + "%";
  result.speedPinned = status_ && (status_->maxSpeed || status_->speedPercent != 100);
  result.speedChangeCount = speedChangeCount_;
  result.movie = movie_;
  result.stepFrames = stepFrames_;
  const bool powered = status_ && status_->machine && status_->powerOn;
  result.controls.movieRecord = powered && !movieBusy_;
  result.controls.moviePlay = powered && !movieBusy_ && (movie_.mode == "playing" || (movie_.mode != "recording" && movie_.stored));
  result.controls.movieSave = movie_.stored && !movieBusy_;
  result.controls.movieOpen = status_.has_value() && !movieBusy_;
  result.controls.rewind = stateAvailable() && !movieBusy_;
  result.controls.step = powered && !status_->running && !stepping_ && !movieBusy_;
  result.screen = screen_;
  result.screen.aspect = state_.get().layout.screenAspect;
  result.screen.color = state_.get().layout.screenColor;
  result.screen.filter = state_.get().layout.screenFilter;
  result.screen.tvEffect = state_.get().layout.tvEffect;
  if (skinSource_ != nullptr) result.screen.skin = skinSource_->current();
  result.showFps = state_.get().layout.showFps;
  return result;
}

void RuntimeController::changed() {
  // 回调里可能取消订阅，先复制一份再逐个调用
  const auto listeners = listeners_;
  for (const auto& [id, listener] : listeners) {
    if (listeners_.find(id) != listeners_.end()) listener();
  }
  if (shell_ != nullptr) shell_->refreshCommands();
}

std::function<void()> RuntimeController::subscribe(std::function<void()> handler) {
  const int id = nextListener_++;
  listeners_[id] = std::move(handler);
  const auto alive = alive_;
  return [this, alive, id] {
    if (*alive) listeners_.erase(id);
  };
}

void RuntimeController::ask(const std::string& name, nlohmann::json params, std::function<void(const contracts::CoreReply&)> done) {
  const auto alive = alive_;
  const auto generation = generation_;
  broker_.request(name, std::move(params), [this, alive, generation, done = std::move(done)](contracts::CoreReply reply) {
    // 控制器已经销毁，或这之间断开过、重新接上过：旧的回复不处理
    if (!*alive || generation != generation_ || shell_ == nullptr) return;
    done(reply);
  });
}

void RuntimeController::report(const std::string& action, const contracts::CoreReply& reply) {
  if (shell_ != nullptr) shell_->notify(failedText(action, reply.error.message), contracts::NotificationLevel::Error);
}

void RuntimeController::perform(const std::string& action, const std::string& request, nlohmann::json params, bool refreshRecentAfter) {
  if (shell_ == nullptr) return;
  ask(request, std::move(params), [this, action, refreshRecentAfter](const contracts::CoreReply& reply) {
    if (!reply.ok) report(action, reply);
    refreshStatus();
    if (refreshRecentAfter) refreshRecent();
    // 操作结束后焦点回到画面，键盘才能继续控制游戏
    if (screenFocus_) screenFocus_();
  });
}

void RuntimeController::togglePower() {
  switch (powerToggleAction(status_, selectedMachine_, machines_)) {
    case PowerToggleAction::PowerOff: perform(tr("断电"), "runtime.powerOff", nlohmann::json::object()); break;
    case PowerToggleAction::PowerOn: perform(tr("开机"), "runtime.powerOn", {{"resume", true}}); break;
    case PowerToggleAction::Boot: bootMachine(selectedMachine_); break;
    case PowerToggleAction::None: break;
  }
}

void RuntimeController::togglePause() {
  if (!status_ || !status_->machine || !status_->powerOn) return;
  // 调试运行中界面显示的是运行中，点“暂停”就是暂停，不能按核心此刻恰好停着发成继续
  const bool showsRunning = debugDriven();
  clearDebugDriven();
  if (showsRunning || status_->running) perform(tr("暂停"), "runtime.pause", nlohmann::json::object());
  else perform(tr("继续"), "runtime.resume", nlohmann::json::object());
}

void RuntimeController::softReset() {
  if (!availability().softReset) return;
  perform(tr("软复位"), "runtime.reset", {{"kind", "soft"}});
}

void RuntimeController::hardReset() {
  if (!availability().hardReset) return;
  perform(tr("硬复位"), "runtime.reset", {{"kind", "hard"}});
}

void RuntimeController::softResetHolding(const std::string& action, const std::vector<std::string>& keys) {
  if (!availability().softReset) return;
  perform(action, "runtime.reset", {{"kind", "soft"}, {"holdKeys", keys}});
}

void RuntimeController::pressMachineKey(const std::string& code, bool down) {
  if (keyInput_) keyInput_(code, down);
}

void RuntimeController::ejectCartridge() {
  if (!status_ || !status_->cartridge) return;
  perform(tr("关闭卡带"), "cartridges.eject", nlohmann::json::object());
}

void RuntimeController::exportPackage() {
  if (shell_ == nullptr || !status_ || !status_->cartridge) return;
  nlohmann::json params = nlohmann::json::object();
  if (const auto name = cartridgeText(status_)) params["name"] = *name;
  ask("cartridges.openExportFile", std::move(params), [this](const contracts::CoreReply& reply) {
    if (!reply.ok) report(tr("导出游戏包"), reply);
    else if (!reply.result.value("canceled", false)) shell_->notify(tr("已导出游戏包"), contracts::NotificationLevel::Info);
    if (screenFocus_) screenFocus_();
  });
}

void RuntimeController::openCartridge() { perform(tr("打开卡带"), "cartridges.open", nlohmann::json::object(), true); }

void RuntimeController::openDroppedCartridge(std::int64_t droppedId) { perform(tr("打开卡带"), "cartridges.open", {{"droppedId", droppedId}}, true); }

void RuntimeController::openRecent(std::int64_t id) { perform(tr("打开卡带"), "cartridges.openRecent", {{"id", id}}, true); }

void RuntimeController::clearRecent() { perform(tr("清空最近打开的列表"), "cartridges.clearRecent", nlohmann::json::object(), true); }

void RuntimeController::bootMachine(const std::string& id) {
  if (std::none_of(machines_.begin(), machines_.end(), [&id](const MachineEntry& entry) { return entry.id == id; })) return;
  if (shell_ == nullptr) return;
  ask("machines.boot", {{"machine", id}}, [this](const contracts::CoreReply& reply) {
    if (!reply.ok) {
      report(tr("开机"), reply);
    } else if (const std::string notice = shared::missingCardsNotice(reply.result); !notice.empty()) {
      shell_->notify(notice, contracts::NotificationLevel::Warning);
    }
    refreshStatus();
    // 操作结束后焦点回到画面，键盘才能继续控制游戏
    if (screenFocus_) screenFocus_();
  });
}

void RuntimeController::selectMachine(const std::string& id) {
  if (selectedMachine_ == id) return;
  selectedMachine_ = id;
  shared::ShellLayout layout = state_.get().layout;
  layout.selectedMachine = id;
  state_.updateLayout(layout);
  changed();
}

void RuntimeController::setScreenAspect(shared::ScreenAspect aspect) {
  if (state_.get().layout.screenAspect == aspect) return;
  shared::ShellLayout layout = state_.get().layout;
  layout.screenAspect = aspect;
  state_.updateLayout(layout);
  changed();
}

void RuntimeController::setScreenColor(shared::ScreenColor color) {
  if (state_.get().layout.screenColor == color) return;
  shared::ShellLayout layout = state_.get().layout;
  layout.screenColor = color;
  state_.updateLayout(layout);
  changed();
}

void RuntimeController::setScreenFilter(shared::ScreenFilter filter) {
  if (state_.get().layout.screenFilter == filter) return;
  shared::ShellLayout layout = state_.get().layout;
  layout.screenFilter = filter;
  state_.updateLayout(layout);
  changed();
}

void RuntimeController::setTvEffect(shared::TvEffect effect) {
  if (state_.get().layout.tvEffect == effect) return;
  shared::ShellLayout layout = state_.get().layout;
  layout.tvEffect = effect;
  state_.updateLayout(layout);
  changed();
}

void RuntimeController::toggleShowFps() {
  shared::ShellLayout layout = state_.get().layout;
  layout.showFps = !layout.showFps;
  state_.updateLayout(layout);
  changed();
}

int RuntimeController::speedPercent() const { return status_ ? status_->speedPercent : 100; }

bool RuntimeController::speedIs(int percent) const { return !(status_ && status_->maxSpeed) && speedPercent() == percent; }

void RuntimeController::setSpeed(int percent) {
  if (shell_ == nullptr) return;
  // 选的档位记到外壳设置里，下次启动与核心重启后沿用
  if (shared::isSpeedPercent(percent) && state_.get().layout.speedPercent != percent) {
    shared::ShellLayout layout = state_.get().layout;
    layout.speedPercent = percent;
    state_.updateLayout(layout);
  }
  if (speedIs(percent)) return;
  perform(tr("调速"), "runtime.setSpeed", {{"percent", percent}});
}

void RuntimeController::applySavedSpeed() {
  const int saved = state_.get().layout.speedPercent;
  // 核心每次启动都是 100，保存的也是 100 时不用发
  if (shell_ == nullptr || saved == shared::kDefaultSpeedPercent) return;
  ask("runtime.setSpeed", {{"percent", saved}}, [this](const contracts::CoreReply& reply) {
    if (!reply.ok) {
      report(tr("恢复运行速度"), reply);
      return;
    }
    refreshStatus();
  });
}

void RuntimeController::speedUp() {
  if (const auto target = fasterSpeed(speedPercent())) setSpeed(*target);
}

void RuntimeController::speedDown() {
  if (const auto target = slowerSpeed(speedPercent())) setSpeed(*target);
}

void RuntimeController::selectAndBootMachine(const std::string& id) {
  // 已选的机型正在运行（通电，运行或暂停）时再点它什么都不做
  if (id == selectedMachine_ && status_ && status_->powerOn) return;
  selectMachine(id);
  bootMachine(id);
}

void RuntimeController::setVolume(int value) {
  volume_ = std::min(100, std::max(0, value));
  changed();
  adjustSound({{"volume", volume_}});
}

void RuntimeController::toggleMute() { adjustSound({{"muted", !muted_}}); }

void RuntimeController::adjustSound(nlohmann::json params) {
  if (shell_ == nullptr) return;
  const auto current = ++soundRequest_;
  ask("output.setVolume", std::move(params), [this, current](const contracts::CoreReply& reply) {
    if (!reply.ok) {
      report(tr("调整音量"), reply);
      return;
    }
    if (soundRequest_ != current) return;
    volume_ = reply.result.value("volume", volume_);
    muted_ = reply.result.value("muted", muted_);
    changed();
  });
}

void RuntimeController::toggleFamilyKeyboard() {
  if (shell_ == nullptr) return;
  ask("input.setFamilyKeyboard", {{"connected", !familyKeyboard_}}, [this](const contracts::CoreReply& reply) {
    if (!reply.ok) {
      report(tr("设置 Family BASIC 键盘"), reply);
      return;
    }
    familyKeyboard_ = reply.result.value("connected", false);
    changed();
  });
}

void RuntimeController::toggleColorSwitch() {
  if (!colorSwitchAvailable()) return;
  perform(tr("切换彩色/单色"), "runtime.setColorSwitch", {{"on", !colorSwitchOn()}});
}

void RuntimeController::setBasicVersion(unsigned version) {
  if (!basicVersionSwitchAvailable() || shell_ == nullptr) return;
  if (static_cast<int>(version) == basicVersion()) return;
  ask("runtime.setBasicVersion", {{"version", static_cast<int>(version)}}, [this](const contracts::CoreReply& reply) {
    if (!reply.ok) {
      report(tr("切换 BASIC 版本"), reply);
      return;
    }
    refreshStatus();
    /* 开关参与地址译码：通电时断电重开让新版本生效，断电时下次开机自然用新档位。 */
    if (status_ && status_->powerOn) hardReset();
    if (screenFocus_) screenFocus_();
  });
}

void RuntimeController::setRegion(const std::string& region) {
  if (shell_ == nullptr || !shared::isRegionSetting(region)) return;
  // 选的制式记到外壳设置里，下次启动与核心重启后沿用
  if (state_.get().layout.regionSetting != region) {
    shared::ShellLayout layout = state_.get().layout;
    layout.regionSetting = region;
    state_.updateLayout(layout);
  }
  if (region == regionSetting()) return;
  perform(tr("设置制式"), "runtime.setRegion", {{"region", region}});
}

void RuntimeController::applySavedRegion() {
  const std::string saved = state_.get().layout.regionSetting;
  // 核心每次启动都是自动，保存的也是自动时不用发
  if (shell_ == nullptr || saved == shared::kRegionAuto) return;
  ask("runtime.setRegion", {{"region", saved}}, [this](const contracts::CoreReply& reply) {
    if (!reply.ok) {
      report(tr("恢复制式"), reply);
      return;
    }
    refreshStatus();
  });
}

void RuntimeController::typeClipboardText() {
  if (shell_ == nullptr || !typingAvailable() || !clipboardReader_) return;
  // 正在输入时再按就是停止，核心不看文字，也就不用读剪贴板
  std::string text;
  if (!typing_) {
    const auto clipboard = clipboardReader_();
    if (!clipboard || clipboard->empty()) {
      shell_->notify(tr("剪贴板里没有文字"), contracts::NotificationLevel::Warning);
      return;
    }
    text = *clipboard;
  }
  ask("input.typeText", {{"text", text}}, [this](const contracts::CoreReply& reply) {
    if (!reply.ok) {
      report(tr("输入剪贴板文字"), reply);
      return;
    }
    typing_ = reply.result.value("active", false);
    // 操作后焦点回到画面，键盘才能继续控制机器
    if (screenFocus_) screenFocus_();
  });
}

void RuntimeController::handleEvent(const std::string& name, const nlohmann::json& data) {
  if (name == "preferences.changed") {
    if (data.is_object() && data.contains("id") && data["id"].is_string() && data.contains("value")) applySetting(data["id"].get<std::string>(), data["value"]);
  } else if (name == "input.familyKeyboardChanged") {
    if (data.is_object() && data.contains("connected") && data["connected"].is_boolean() && data["connected"].get<bool>() != familyKeyboard_) {
      familyKeyboard_ = data["connected"].get<bool>();
      changed();
    }
  } else if (name == "runtime.stateChanged") {
    // 机器重新开始（复位、上电、装入新机型或卡带）时，画面的提示再显示一阵；计数等最新状态回复到达后再增加
    if (data.is_object() && data.contains("reason") && (data["reason"] == "reset" || data["reason"] == "powerOn" || data["reason"] == "load")) ++resetPending_;
    // 调试服务的授权运行每步都开始、结束一次：界面按“调试运行中”稳定显示，不跟着来回切换；用户自己的操作立即结束它
    const std::string reason = data.is_object() && data.contains("reason") && data["reason"].is_string() ? data["reason"].get<std::string>() : std::string();
    // 调速（含调回 100%）时速度提示显示一阵；计数同样等最新状态回复到达后再增加
    if (reason == "speed") ++speedChangePending_;
    if (reason == "loadState") adoptRegionSetting_ = true;
    if (reason == "run" || reason == "runEnded") markDebugDriven();
    else if (reason == "pause" || reason == "resume" || reason == "reset" || reason == "powerOn" || reason == "powerOff" || reason == "load" || reason == "eject" || reason == "error") clearDebugDriven();
    refreshStatus();
    if (reason == "powerOff" || reason == "reset" || reason == "load" || reason == "eject" || reason == "loadState") refreshMovieStatus();
  } else if (name == "cartridges.loaded") {
    refreshStatus();
    refreshRecent();
    // 打开卡带成功后已选机型跟随核心报告的主机：经典 FC，或卡带插进的整机（通电中的 Bit 79）
    if (status_ && status_->machine) selectMachine(*status_->machine);
  } else if (name == "machines.changed") {
    refreshMachines();
  } else if (name == "movie.changed") {
    refreshMovieStatus();
  } else if (name == "states.slotsChanged") {
    refreshStateSlots();
  } else if (name == "input.typingFinished") {
    typing_ = false;
    if (shell_ == nullptr || !data.is_object()) return;
    const auto typed = data.value("typed", std::int64_t{0});
    const auto skipped = data.value("skipped", std::int64_t{0});
    const bool aborted = data.value("aborted", false);
    const bool nothing = typed == 0 && !aborted;
    shell_->notify(typingFinishedText(typed, skipped, aborted), nothing ? contracts::NotificationLevel::Warning : contracts::NotificationLevel::Info);
  }
}

void RuntimeController::handleCoreStatus(const contracts::CoreStatus& status) {
  if (status.state == contracts::CoreState::Running) {
    refreshAll();
    applySavedSpeed();
    applySavedRegion();
    return;
  }
  // 重启过程中先清掉旧状态，就绪后重新读取
  ++statusRequest_;
  status_.reset();
  stateKey_.clear();
  stateSlots_.clear();
  typing_ = false;
  movie_ = contracts::MovieView{};
  movieBusy_ = false;
  stepping_ = false;
  if (movieTimer_ != 0 && shell_ != nullptr) shell_->stopTimer(movieTimer_);
  movieTimer_ = 0;
  ++movieRequest_;
  changed();
}

void RuntimeController::refreshAll() {
  refreshStatus();
  refreshRecent();
  refreshMachines();
  refreshVolume();
  refreshSettings();
  refreshFamilyKeyboard();
  refreshMovieStatus();
}

void RuntimeController::refreshStatus() {
  if (shell_ == nullptr) return;
  const auto current = ++statusRequest_;
  ask("runtime.status", nlohmann::json::object(), [this, current](const contracts::CoreReply& reply) {
    // 核心没有就绪时读不到，等核心状态推送后再读，不报错
    if (!reply.ok || statusRequest_ != current) return;
    status_ = parseRuntimeStatus(reply.result);
    // 重新开始事件先到、状态后到：并入计数，界面拿到的制式与速度已是新机器的
    resetCount_ += resetPending_;
    resetPending_ = 0;
    speedChangeCount_ += speedChangePending_;
    speedChangePending_ = 0;
    // 读档后核心里手动选的制式是存档带来的，记到外壳设置里，下次启动与核心重启后沿用
    if (adoptRegionSetting_) {
      adoptRegionSetting_ = false;
      if (status_ && !status_->regionFixed && shared::isRegionSetting(status_->regionSetting) && state_.get().layout.regionSetting != status_->regionSetting) {
        shared::ShellLayout layout = state_.get().layout;
        layout.regionSetting = status_->regionSetting;
        state_.updateLayout(layout);
      }
    }
    // 即时存档槽按机型与卡带分开，机器变了才重新读
    if (const std::string key = stateSlotsKey(status_); key != stateKey_) {
      stateKey_ = key;
      stateSlots_.clear();
      if (!key.empty()) refreshStateSlots();
    }
    changed();
  });
}

void RuntimeController::refreshStateSlots() {
  if (shell_ == nullptr) return;
  ask("states.slots", nlohmann::json::object(), [this](const contracts::CoreReply& reply) {
    if (!reply.ok) return;
    stateSlots_ = parseStateSlots(reply.result);
    changed();
  });
}

void RuntimeController::saveStateSlot(int slot) {
  if (shell_ == nullptr || !stateAvailable()) return;
  ask("states.saveSlot", {{"slot", slot}}, [this, slot](const contracts::CoreReply& reply) {
    if (!reply.ok) report(tr("即时存档"), reply);
    else shell_->notify(trf("已存入即时存档 {slot} 号槽", {{"slot", slot}}), contracts::NotificationLevel::Info);
    // 操作后焦点回到画面，键盘才能继续控制机器
    if (screenFocus_) screenFocus_();
  });
}

void RuntimeController::loadStateSlot(int slot) {
  if (shell_ == nullptr || !stateAvailable()) return;
  ask("states.loadSlot", {{"slot", slot}}, [this, slot](const contracts::CoreReply& reply) {
    if (!reply.ok) report(tr("读取即时存档"), reply);
    else shell_->notify(trf("已读取即时存档 {slot} 号槽", {{"slot", slot}}), contracts::NotificationLevel::Info);
    refreshStatus();
    if (screenFocus_) screenFocus_();
  });
}

void RuntimeController::saveStateFile() {
  if (shell_ == nullptr || !stateAvailable()) return;
  ask("states.openSaveFile", nlohmann::json::object(), [this](const contracts::CoreReply& reply) {
    if (!reply.ok) report(tr("保存即时存档"), reply);
    else if (!reply.result.value("canceled", false)) shell_->notify(tr("已保存即时存档文件"), contracts::NotificationLevel::Info);
    if (screenFocus_) screenFocus_();
  });
}

void RuntimeController::loadStateFile() {
  if (shell_ == nullptr || !stateAvailable()) return;
  ask("states.openLoadFile", nlohmann::json::object(), [this](const contracts::CoreReply& reply) {
    if (!reply.ok) report(tr("读取即时存档文件"), reply);
    else if (!reply.result.value("canceled", false)) shell_->notify(tr("已读取即时存档文件"), contracts::NotificationLevel::Info);
    refreshStatus();
    if (screenFocus_) screenFocus_();
  });
}

void RuntimeController::toggleMovieRecording() {
  if (movie_.mode == "recording") movieOperation(tr("停止录制"), "movie.stop", nlohmann::json::object());
  else movieOperation(tr("开始录制"), "movie.record", {{"restart", false}});
}

void RuntimeController::toggleMoviePlayback() {
  if (movie_.mode == "playing") movieOperation(tr("停止回放"), "movie.stop", nlohmann::json::object());
  else movieOperation(tr("回放录像"), "movie.play", {{"restart", false}});
}

void RuntimeController::saveMovie() { movieOperation(tr("保存录像"), "movie.openSaveFile", nlohmann::json::object(), true); }

void RuntimeController::loadMovie() { movieOperation(tr("打开录像"), "movie.openLoadFile", nlohmann::json::object(), true); }

void RuntimeController::movieOperation(const std::string& action, const std::string& request, nlohmann::json params, bool saveOrLoad) {
  if (shell_ == nullptr || movieBusy_) return;
  movieBusy_ = true;
  ++movieRequest_;
  changed();
  ask(request, std::move(params), [this, action, saveOrLoad](const contracts::CoreReply& reply) {
    movieBusy_ = false;
    if (!reply.ok) report(action, reply);
    else if (!reply.result.value("canceled", false)) {
      if (const auto movie = parseMovieStatus(reply.result)) movie_ = *movie;
      if (saveOrLoad) shell_->notify(trf("{action}完成", {{"action", action}}), contracts::NotificationLevel::Info);
      refreshStatus();
    }
    refreshMovieStatus();
    changed();
    if (screenFocus_) screenFocus_();
  });
}

void RuntimeController::refreshMovieStatus() {
  if (shell_ == nullptr) return;
  const auto current = ++movieRequest_;
  ask("movie.status", nlohmann::json::object(), [this, current](const contracts::CoreReply& reply) {
    if (!reply.ok || current != movieRequest_) return;
    if (const auto movie = parseMovieStatus(reply.result)) movie_ = *movie;
    scheduleMovieRefresh();
    changed();
  });
}

void RuntimeController::scheduleMovieRefresh() {
  if (shell_ == nullptr) return;
  const bool active = movie_.mode == "recording" || movie_.mode == "playing";
  if (!active) {
    if (movieTimer_ != 0) shell_->stopTimer(movieTimer_);
    movieTimer_ = 0;
    return;
  }
  if (movieTimer_ != 0) return;
  const auto alive = alive_;
  movieTimer_ = shell_->startTimer(500, [this, alive] {
    if (!*alive) return;
    movieTimer_ = 0;
    refreshMovieStatus();
  });
}

void RuntimeController::rewind() {
  if (shell_ == nullptr || !stateAvailable() || movieBusy_) return;
  movieBusy_ = true;
  changed();
  ask("runtime.rewind", {{"seconds", 3}}, [this](const contracts::CoreReply& reply) {
    movieBusy_ = false;
    if (!reply.ok) report(tr("后退 3 秒"), reply);
    else shell_->notify(tr("已后退 3 秒"), contracts::NotificationLevel::Info);
    refreshStatus();
    refreshMovieStatus();
    changed();
    if (screenFocus_) screenFocus_();
  });
}

void RuntimeController::stepForward() {
  if (shell_ == nullptr || stepping_ || !status_ || !status_->powerOn || status_->running) return;
  stepping_ = true;
  changed();
  ask("runtime.step", {{"unit", "frame"}, {"count", stepFrames_}}, [this](const contracts::CoreReply& reply) {
    stepping_ = false;
    if (!reply.ok) report(tr("逐帧运行"), reply);
    refreshStatus();
    refreshMovieStatus();
    changed();
    if (screenFocus_) screenFocus_();
  });
}

void RuntimeController::setStepFrames(int frames) {
  if (frames != 1 && frames != 2 && frames != 5 && frames != 10) return;
  if (stepFrames_ == frames) return;
  stepFrames_ = frames;
  changed();
}

void RuntimeController::refreshRecent() {
  if (shell_ == nullptr) return;
  ask("cartridges.recent", nlohmann::json::object(), [this](const contracts::CoreReply& reply) {
    if (!reply.ok) return;
    recent_ = parseRecent(reply.result);
    changed();
  });
}

void RuntimeController::refreshMachines() {
  if (shell_ == nullptr) return;
  ask("machines.list", nlohmann::json::object(), [this](const contracts::CoreReply& reply) {
    if (!reply.ok) return;
    machines_ = parseMachines(reply.result);
    changed();
  });
}

void RuntimeController::refreshVolume() {
  if (shell_ == nullptr) return;
  const auto current = ++soundRequest_;
  ask("output.setVolume", nlohmann::json::object(), [this, current](const contracts::CoreReply& reply) {
    if (!reply.ok || soundRequest_ != current) return;
    volume_ = reply.result.value("volume", volume_);
    muted_ = reply.result.value("muted", muted_);
    changed();
  });
}

void RuntimeController::refreshFamilyKeyboard() {
  if (shell_ == nullptr) return;
  ask("input.getFamilyKeyboard", nlohmann::json::object(), [this](const contracts::CoreReply& reply) {
    if (!reply.ok) return;
    const bool connected = reply.result.value("connected", false);
    if (connected == familyKeyboard_) return;
    familyKeyboard_ = connected;
    changed();
  });
}

void RuntimeController::refreshSettings() {
  if (shell_ == nullptr) return;
  ask("preferences.list", nlohmann::json::object(), [this](const contracts::CoreReply& reply) {
    if (!reply.ok || !reply.result.is_object() || !reply.result.contains("settings") || !reply.result["settings"].is_array()) return;
    // 读不到的项继续用默认值，所以先回到默认再逐项套用
    screen_ = contracts::ScreenSettings{};
    for (const auto& item : reply.result["settings"]) {
      if (item.is_object() && item.contains("id") && item["id"].is_string() && item.contains("value")) applySetting(item["id"].get<std::string>(), item["value"]);
    }
    changed();
  });
}

void RuntimeController::applySetting(const std::string& id, const nlohmann::json& value) {
  const contracts::ScreenSettings before = screen_;
  if (id == "display.scaling" && value.is_string()) {
    if (value == "fit") screen_.scaling = shared::ScreenScaling::Fit;
    else if (value == "integer") screen_.scaling = shared::ScreenScaling::Integer;
  } else if (id == "display.showAllLines" && value.is_boolean()) {
    screen_.showAllLines = value.get<bool>();
  } else if (id == "display.fullScreen" && value.is_string()) {
    if (value == "keep") screen_.fullScreenStretch = false;
    else if (value == "stretch") screen_.fullScreenStretch = true;
  } else if (id == "input.captureMouse" && value.is_boolean()) {
    screen_.captureMouse = value.get<bool>();
  } else if (id == "display.showStartupStatus" && value.is_boolean()) {
    screen_.showStartupStatus = value.get<bool>();
  }
  const bool same = before.scaling == screen_.scaling && before.showAllLines == screen_.showAllLines && before.fullScreenStretch == screen_.fullScreenStretch && before.captureMouse == screen_.captureMouse && before.showStartupStatus == screen_.showStartupStatus;
  if (!same) changed();
}

}  // namespace ember::win32::logic
