/*
 * ------------------------------------------------------------------------
 * 名称：device-settings-controller.cpp
 * 说明：设备接入模块控制器的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-07
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "logic/devices/device-settings-controller.hpp"

#include <algorithm>

#include "shared/i18n/i18n.hpp"





namespace ember::win32::logic {

using ::ember::i18n::tr;

using ::ember::i18n::trNoop;

namespace {

/** 用户可见的文字。 */
constexpr const char* kFailed = trNoop("操作失败。");
constexpr const char* kSaveFailedPrefix = trNoop("设备接入设置失败：");

std::string errorText(const contracts::CoreError& error) { return error.message.empty() ? std::string(tr(kFailed)) : error.message; }

}  // namespace

DeviceSettingsController::DeviceSettingsController(contracts::RequestBroker& broker, contracts::CoreGateway& core) : broker_(broker), core_(core) {}

DeviceSettingsController::~DeviceSettingsController() {
  *alive_ = false;
  for (const auto& stop : stops_) stop();
}

std::function<void()> DeviceSettingsController::attach(contracts::ShellApi& shell) {
  const auto stopAll = [this] {
    for (const auto& stop : stops_) stop();
    stops_.clear();
    shell_ = nullptr;
    ++generation_;
    ++loadRequest_;
  };
  stopAll();
  shell_ = &shell;
  stops_.push_back(core_.onEvent([this](const std::string& name, const nlohmann::json& data) { handleEvent(name, data); }));
  stops_.push_back(core_.onStatusChange([this](const contracts::CoreStatus& status) { handleCoreStatus(status); }));
  load();
  return stopAll;
}

contracts::DeviceSettingsView DeviceSettingsController::view() const {
  contracts::DeviceSettingsView view;
  view.load = load_;
  view.message = message_;
  if (load_ == contracts::DeviceSettingsLoad::Ready) view.tape = buildTapeView(attachment_, inputs_, inputError_, outputs_, outputError_);
  return view;
}

void DeviceSettingsController::changed(bool force) {
  const contracts::DeviceSettingsView now = view();
  if (now == shown_ && !force) return;
  shown_ = now;
  // 回调里可能取消订阅，先复制一份再逐个调用
  const auto listeners = listeners_;
  for (const auto& [id, listener] : listeners) {
    if (listeners_.find(id) != listeners_.end()) listener();
  }
}

std::function<void()> DeviceSettingsController::subscribe(std::function<void()> handler) {
  const int id = nextListener_++;
  listeners_[id] = std::move(handler);
  const auto alive = alive_;
  return [this, alive, id] {
    if (*alive) listeners_.erase(id);
  };
}

void DeviceSettingsController::ask(const std::string& name, nlohmann::json params, std::function<void(const contracts::CoreReply&)> done) {
  const auto alive = alive_;
  const auto generation = generation_;
  broker_.request(name, std::move(params), [this, alive, generation, done = std::move(done)](contracts::CoreReply reply) {
    // 控制器已经销毁，或这之间断开过、重新接上过：旧的回复不处理
    if (!*alive || generation != generation_ || shell_ == nullptr) return;
    done(reply);
  });
}

void DeviceSettingsController::report(const std::string& text) {
  if (shell_ != nullptr) shell_->notify(tr(kSaveFailedPrefix) + text, contracts::NotificationLevel::Error);
}

void DeviceSettingsController::load() {
  if (shell_ == nullptr) return;
  const auto current = ++loadRequest_;
  ask("devices.getAttachments", nlohmann::json::object(), [this, current](const contracts::CoreReply& reply) {
    if (loadRequest_ != current) return;
    auto attachment = reply.ok && reply.result.is_object() && reply.result.contains("tape") ? parseTapeAttachment(reply.result["tape"]) : std::nullopt;
    if (!attachment) {
      load_ = contracts::DeviceSettingsLoad::Failed;
      message_ = errorText(reply.ok ? contracts::CoreError{} : reply.error);
      attachment_.reset();
    } else {
      load_ = contracts::DeviceSettingsLoad::Ready;
      message_.clear();
      attachment_ = std::move(*attachment);
    }
    changed();
    if (load_ == contracts::DeviceSettingsLoad::Ready) refreshDevices();
  });
}

void DeviceSettingsController::handleEvent(const std::string& name, const nlohmann::json& data) {
  if (name != "devices.attachmentsChanged" || !data.is_object() || !data.contains("tape")) return;
  auto attachment = parseTapeAttachment(data["tape"]);
  if (!attachment) return;
  load_ = contracts::DeviceSettingsLoad::Ready;
  message_.clear();
  attachment_ = std::move(*attachment);
  changed();
}

void DeviceSettingsController::handleCoreStatus(const contracts::CoreStatus& status) {
  if (status.state == contracts::CoreState::Running) {
    load();
    return;
  }
  ++loadRequest_;
  load_ = contracts::DeviceSettingsLoad::Loading;
  message_.clear();
  attachment_.reset();
  inputs_.clear();
  outputs_.clear();
  inputError_.clear();
  outputError_.clear();
  changed();
}

void DeviceSettingsController::listDevices(const char* kind, bool input) {
  ask("devices.list", {{"kind", kind}}, [this, input](const contracts::CoreReply& reply) {
    auto devices = reply.ok && reply.result.is_object() ? parseDeviceList(reply.result) : std::nullopt;
    std::string& error = input ? inputError_ : outputError_;
    if (devices) {
      (input ? inputs_ : outputs_) = std::move(*devices);
      error.clear();
    } else {
      // 读不出时保留上一次的列表，提示原因
      error = errorText(reply.ok ? contracts::CoreError{} : reply.error);
    }
    changed();
  });
}

void DeviceSettingsController::refreshDevices() {
  if (shell_ == nullptr || load_ != contracts::DeviceSettingsLoad::Ready) return;
  listDevices("audioInput", true);
  listDevices("audioOutput", false);
}

std::optional<AudioEndpoint> DeviceSettingsController::findEndpoint(const std::string& id, bool input) const {
  for (const AudioDeviceInfo& device : input ? inputs_ : outputs_) {
    if (device.id == id) return AudioEndpoint{device.id, device.name};
  }
  std::optional<AudioEndpoint> selected;
  if (attachment_) selected = input ? attachment_->input : attachment_->output;
  if (selected && selected->id == id) return selected;
  return std::nullopt;
}

void DeviceSettingsController::apply(bool physical, const std::optional<AudioEndpoint>& input, const std::optional<AudioEndpoint>& output) {
  if (shell_ == nullptr) return;
  ask("devices.setAttachment", tapeSettingParams(physical, input, output), [this](const contracts::CoreReply& reply) {
    if (!reply.ok) {
      report(errorText(reply.error));
    } else if (reply.result.is_object() && reply.result.contains("tape")) {
      if (auto next = parseTapeAttachment(reply.result["tape"])) attachment_ = std::move(*next);
    }
    // 保存失败时内容没变，也要通知界面：界面上的控件已经换成用户的选择，要回到核心的内容
    changed(true);
  });
}

void DeviceSettingsController::setTapePhysical(bool physical) {
  if (load_ != contracts::DeviceSettingsLoad::Ready || !attachment_) return;
  apply(physical, attachment_->input, attachment_->output);
}

void DeviceSettingsController::setTapeInput(const std::string& deviceId) {
  if (load_ != contracts::DeviceSettingsLoad::Ready || !attachment_) return;
  std::optional<AudioEndpoint> endpoint;
  if (!deviceId.empty()) {
    endpoint = findEndpoint(deviceId, true);
    if (!endpoint) return;
  }
  apply(attachment_->physical, endpoint, attachment_->output);
}

void DeviceSettingsController::setTapeOutput(const std::string& deviceId) {
  if (load_ != contracts::DeviceSettingsLoad::Ready || !attachment_) return;
  std::optional<AudioEndpoint> endpoint;
  if (!deviceId.empty()) {
    endpoint = findEndpoint(deviceId, false);
    if (!endpoint) return;
  }
  apply(attachment_->physical, attachment_->input, endpoint);
}

}  // namespace ember::win32::logic
