/*
 * ------------------------------------------------------------------------
 * 名称：device-rules.hpp
 * 说明：设备接入模块用到的纯规则：从核心回复读出设备的接入设置与可用的声音设备，把用户的选择写成 devices.setAttachment 的参数，得出“设备接入”对话框里磁带机一项的说明、下拉框选项、当前选择与提示。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-07
 * 备注：规则见 docs/05-界面.md 的“设备接入”一节：下拉框列出系统里可用的全部声音设备；所选但此刻不在的设备排在最前，名称后写“（未连接）”，选择保留；
 *       没有任何设备时提示“没有可用的声音输入设备”（声音输出同理）；虚拟设备时说明里写明由模拟器播放与录音，物理设备时写明接线方式与虚拟功能不可用。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "contracts/devices/device-settings-model.hpp"

namespace ember::win32::logic {

/** 所选的一个声音设备。 */
struct AudioEndpoint {
  std::string id;
  std::string name;
  bool operator==(const AudioEndpoint&) const = default;
};

/** 系统里此刻可用的一个声音设备（devices.list 的一项）。 */
struct AudioDeviceInfo {
  std::string id;
  std::string name;
  bool isDefault{false};
  /** 此刻是否可用：false 是系统里已禁用或没有插入的设备，可以选中保存。 */
  bool available{true};
  /** 当前系统用不了这个设备的原因（如“需要 Windows 11”）；空表示没有，不可用只是已禁用或没有插入。 */
  std::string unavailableReason;
  bool operator==(const AudioDeviceInfo&) const = default;
};

/** 磁带机的接入设置与当前状态（devices.getAttachments 结果里的 tape）。 */
struct TapeAttachment {
  /** true 物理设备，false 虚拟设备。 */
  bool physical{false};
  std::optional<AudioEndpoint> input;
  std::optional<AudioEndpoint> output;
  bool inputConnected{false};
  bool outputConnected{false};
  bool operator==(const TapeAttachment&) const = default;
};

/** 从磁带机的接入设置（devices.getAttachments 结果或 devices.attachmentsChanged 数据里的 tape 对象）读出；格式不对时没有值。 */
[[nodiscard]] std::optional<TapeAttachment> parseTapeAttachment(const nlohmann::json& tape);

/** 从 devices.list 的结果读出设备，按核心给出的顺序；格式不对时没有值。 */
[[nodiscard]] std::optional<std::vector<AudioDeviceInfo>> parseDeviceList(const nlohmann::json& result);

/** devices.setAttachment 的参数：整体替换磁带机的接入设置。 */
[[nodiscard]] nlohmann::json tapeSettingParams(bool physical, const std::optional<AudioEndpoint>& input, const std::optional<AudioEndpoint>& output);

/**
 * 下拉框的选项：所选但此刻不在的设备排在最前（名称后写“（未连接）”），后面是可用的设备。
 * @param selected 所选的设备；不接时没有值。
 * @param available 系统里此刻可用的设备。
 */
[[nodiscard]] std::vector<contracts::DeviceChoice> buildChoices(const std::optional<AudioEndpoint>& selected, const std::vector<AudioDeviceInfo>& available);

/**
 * 下拉框下面的提示。
 * @param kindText “声音输入”或“声音输出”。
 * @param selected 所选的设备。
 * @param available 可用的设备。
 * @param listError 列出设备时的失败说明；没有失败时为空。
 * @param connected 核心报告的所选设备是否可用（在系统里，并且已经打开）；只在物理接入时才用来提示。
 * @param physical 是否物理接入。
 */
[[nodiscard]] std::string buildHint(const std::string& kindText, const std::optional<AudioEndpoint>& selected, const std::vector<AudioDeviceInfo>& available, const std::string& listError, bool connected, bool physical);

/** 磁带机一项此刻的内容；还没读到接入设置时为虚拟设备、没有选项。 */
[[nodiscard]] contracts::TapeDeviceView buildTapeView(const std::optional<TapeAttachment>& attachment, const std::vector<AudioDeviceInfo>& inputs, const std::string& inputError,
                                                       const std::vector<AudioDeviceInfo>& outputs, const std::string& outputError);

}  // namespace ember::win32::logic
