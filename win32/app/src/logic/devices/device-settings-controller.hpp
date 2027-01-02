/*
 * ------------------------------------------------------------------------
 * 名称：device-settings-controller.hpp
 * 说明：设备接入模块的控制器：核心就绪后读取设备的接入设置与可用的声音设备，订阅 devices.attachmentsChanged 保持最新，核心重启后重新读取；执行换接入方式、选声音输入、选声音输出，并按需刷新设备列表。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-07
 * 备注：保存不在本地先改：请求成功后以核心给出的结果为准，失败时保持原样并用通知给出核心的说明；
 *       设备列表由对话框显示时与展开下拉框之前调用 refreshDevices 重新读取，核心没有设备插拔事件；读不出时保留上一次的列表并在下拉框下面提示原因；规则见 docs/05-界面.md 的“设备接入”一节。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "contracts/core-gateway/core-gateway.hpp"
#include "contracts/devices/device-settings-model.hpp"
#include "contracts/shell/request-broker.hpp"
#include "contracts/shell/shell-registry.hpp"
#include "logic/devices/device-rules.hpp"

namespace ember::win32::logic {

/** 设备接入模块的控制器。 */
class DeviceSettingsController final : public contracts::DeviceSettingsModel {
 public:
  /**
   * @param broker 请求中转：接入设置与设备列表都经它读取与保存。
   * @param core 核心网关：订阅核心事件与核心运行状态。
   */
  DeviceSettingsController(contracts::RequestBroker& broker, contracts::CoreGateway& core);
  ~DeviceSettingsController() override;
  DeviceSettingsController(const DeviceSettingsController&) = delete;
  DeviceSettingsController& operator=(const DeviceSettingsController&) = delete;

  /**
   * 接上外壳：订阅核心事件与核心运行状态，并读取接入设置与设备列表。
   * @returns 断开的函数。
   */
  std::function<void()> attach(contracts::ShellApi& shell);

  // ---- DeviceSettingsModel ----
  [[nodiscard]] contracts::DeviceSettingsView view() const override;
  void setTapePhysical(bool physical) override;
  void setTapeInput(const std::string& deviceId) override;
  void setTapeOutput(const std::string& deviceId) override;
  void refreshDevices() override;
  [[nodiscard]] std::function<void()> subscribe(std::function<void()> handler) override;

  /** 界面语言切换后重新取数据（核心给的文字随语言变）。 */
  void reload() { load(); }

 private:
  void load();
  void handleEvent(const std::string& name, const nlohmann::json& data);
  void handleCoreStatus(const contracts::CoreStatus& status);
  /** 保存修改后的磁带机接入设置：成功后以核心给出的结果为准，失败时用通知提示。 */
  void apply(bool physical, const std::optional<AudioEndpoint>& input, const std::optional<AudioEndpoint>& output);
  /** 读一种声音设备的列表。 */
  void listDevices(const char* kind, bool input);
  void report(const std::string& text);
  /** 内容变了才通知订阅者；force 为 true 时内容没变也通知。 */
  void changed(bool force = false);
  void ask(const std::string& name, nlohmann::json params, std::function<void(const contracts::CoreReply&)> done);
  /** 在列表里或当前所选的设备里按标识找设备；找不到时没有值。 */
  [[nodiscard]] std::optional<AudioEndpoint> findEndpoint(const std::string& id, bool input) const;

  contracts::RequestBroker& broker_;
  contracts::CoreGateway& core_;
  contracts::ShellApi* shell_{nullptr};
  std::vector<std::function<void()>> stops_;
  std::shared_ptr<bool> alive_{std::make_shared<bool>(true)};
  std::uint64_t generation_{0};
  std::uint64_t loadRequest_{0};

  contracts::DeviceSettingsLoad load_{contracts::DeviceSettingsLoad::Loading};
  std::string message_;
  std::optional<TapeAttachment> attachment_;
  std::vector<AudioDeviceInfo> inputs_;
  std::vector<AudioDeviceInfo> outputs_;
  std::string inputError_;
  std::string outputError_;
  contracts::DeviceSettingsView shown_;
  std::map<int, std::function<void()>> listeners_;
  int nextListener_{1};
};

}  // namespace ember::win32::logic
