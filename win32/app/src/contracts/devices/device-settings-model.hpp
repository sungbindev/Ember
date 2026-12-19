/*
 * ------------------------------------------------------------------------
 * 名称：device-settings-model.hpp
 * 说明：设备接入模块给界面层的模型：“设备接入”对话框里磁带机一项要显示的内容（虚拟设备或物理设备、声音输入与声音输出的选项与当前选择、说明），以及用户的操作（换接入方式、选声音输入、选声音输出、刷新设备列表）。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-07
 * 备注：文字与可用状态由逻辑层算好，界面只显示；选项的值是核心给出的设备标识，界面不解读；
 *       每次操作都先交给核心（devices.setAttachment），保存成功后才显示新内容，失败时页面保持原样并由控制器用通知给出核心的说明；
 *       设备列表由 refreshDevices 向核心重新读取（对话框显示时与展开下拉框之前调用），读到后经 subscribe 通知界面。规则见 docs/05-界面.md 的“设备接入”一节。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <functional>
#include <string>
#include <vector>

namespace ember::win32::contracts {

/** 数据的读取状态。 */
enum class DeviceSettingsLoad {
  /** 正在读取（核心还没有就绪或核心正在重启）。 */
  Loading,
  Ready,
  /** 读取失败，说明在 message 里。 */
  Failed
};

/** 下拉框的一个选项。 */
struct DeviceChoice {
  /** 选项的值：设备标识。 */
  std::string value;
  /** 显示的文字：设备名称；所选的设备此刻不在系统里时后面注明“（未连接）”。 */
  std::string label;
  bool operator==(const DeviceChoice&) const = default;
};

/** 磁带机一项要显示的内容。 */
struct TapeDeviceView {
  /** 接入方式：true 物理设备，false 虚拟设备。 */
  bool physical{false};
  /** 一项的说明文字（接入方式下面一行）。 */
  std::string description;
  /** 声音输入的选项：所选但不在的设备排在最前，后面是系统里此刻可用的设备。 */
  std::vector<DeviceChoice> inputs;
  /** 所选声音输入设备的标识；不接时为空。 */
  std::string input;
  /** 声音输入下面的提示：没有可用的设备、所选设备未连接、列不出设备；没有要说的时为空。 */
  std::string inputHint;
  std::vector<DeviceChoice> outputs;
  std::string output;
  std::string outputHint;
  bool operator==(const TapeDeviceView&) const = default;
};

/** “设备接入”对话框此刻要显示的内容。 */
struct DeviceSettingsView {
  DeviceSettingsLoad load{DeviceSettingsLoad::Loading};
  /** 读取失败的说明。 */
  std::string message;
  TapeDeviceView tape;
  bool operator==(const DeviceSettingsView&) const = default;
};

/** 设备接入模块的模型。 */
class DeviceSettingsModel {
 public:
  virtual ~DeviceSettingsModel() = default;

  [[nodiscard]] virtual DeviceSettingsView view() const = 0;

  /** 切换磁带机的接入方式；声音输入与声音输出的选择原样保留。 */
  virtual void setTapePhysical(bool physical) = 0;
  /** 选声音输入设备（设备标识）；空串是不接。 */
  virtual void setTapeInput(const std::string& deviceId) = 0;
  /** 选声音输出设备（设备标识）；空串是不接。 */
  virtual void setTapeOutput(const std::string& deviceId) = 0;
  /** 向核心重新读取系统里可用的声音设备；读到后通知界面。 */
  virtual void refreshDevices() = 0;

  /** 订阅内容变化；返回取消订阅的函数。 */
  [[nodiscard]] virtual std::function<void()> subscribe(std::function<void()> handler) = 0;
};

}  // namespace ember::win32::contracts
