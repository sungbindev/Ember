/*
 * ------------------------------------------------------------------------
 * 名称：device-rules.cpp
 * 说明：设备接入模块纯规则的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-07
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "logic/devices/device-rules.hpp"

#include <algorithm>

#include "shared/i18n/i18n.hpp"





namespace ember::win32::logic {

using ::ember::i18n::tr;

using ::ember::i18n::trf;
using ::ember::i18n::trNoop;

namespace {

/** 用户可见的文字。 */
constexpr const char* kVirtualDescription = trNoop("载入声音文件当磁带，由模拟器播放与录音。");
constexpr const char* kPhysicalDescription = trNoop("磁带接口直接连到电脑的声音输入与声音输出：输入接真录音机的放音端，输出接真录音机的录音端；这时不能载入磁带、播放或录音。");
constexpr const char* kNotConnected = trNoop("（未连接）");
constexpr const char* kUnavailable = trNoop("（已禁用或未插入）");
constexpr const char* kInputKind = trNoop("声音输入");
constexpr const char* kOutputKind = trNoop("声音输出");

std::string stringOf(const nlohmann::json& object, const char* key) {
  const auto found = object.find(key);
  return found != object.end() && found->is_string() ? found->get<std::string>() : std::string();
}

bool boolOf(const nlohmann::json& object, const char* key) {
  const auto found = object.find(key);
  return found != object.end() && found->is_boolean() && found->get<bool>();
}

/** 读出所选的设备：缺项或标识为空时没有值。 */
std::optional<AudioEndpoint> endpointOf(const nlohmann::json& object, const char* key) {
  const auto found = object.find(key);
  if (found == object.end() || !found->is_object()) return std::nullopt;
  AudioEndpoint endpoint{stringOf(*found, "id"), stringOf(*found, "name")};
  if (endpoint.id.empty()) return std::nullopt;
  return endpoint;
}

nlohmann::json endpointJson(const AudioEndpoint& endpoint) { return {{"id", endpoint.id}, {"name", endpoint.name}}; }

bool listed(const std::optional<AudioEndpoint>& selected, const std::vector<AudioDeviceInfo>& available) {
  return selected && std::any_of(available.begin(), available.end(), [&](const AudioDeviceInfo& device) { return device.id == selected->id; });
}

/** 所选的设备在列表里但此刻不可用（已禁用、没有插入，或当前系统用不了）。 */
bool listedButUnavailable(const std::optional<AudioEndpoint>& selected, const std::vector<AudioDeviceInfo>& devices) {
  return selected && std::any_of(devices.begin(), devices.end(), [&](const AudioDeviceInfo& device) { return device.id == selected->id && !device.available; });
}

/** 不可用的设备名称后面的标注：有原因写原因，否则是“（已禁用或未插入）”。 */
std::string unavailableMark(const AudioDeviceInfo& device) { return device.unavailableReason.empty() ? std::string(tr(kUnavailable)) : "（" + device.unavailableReason + "）"; }

/** 所选设备不可用时的提示。 */
std::string unavailableHint(const std::string& kindText, const std::string& selectedId, const std::vector<AudioDeviceInfo>& devices) {
  for (const AudioDeviceInfo& device : devices) {
    if (device.id != selectedId) continue;
    if (!device.unavailableReason.empty()) return trf("所选的{kindText}设备{unavailableReason}，当前系统用不了。", {{"kindText", kindText}, {"unavailableReason", device.unavailableReason}});
  }
  return trf("所选的{kindText}设备已禁用或没有插入，在系统的声音设置里启用或插好后会自动接入。", {{"kindText", kindText}});
}

}  // namespace

std::optional<TapeAttachment> parseTapeAttachment(const nlohmann::json& tape) {
  if (!tape.is_object()) return std::nullopt;
  const std::string source = stringOf(tape, "source");
  if (source != "virtual" && source != "physical") return std::nullopt;
  TapeAttachment attachment;
  attachment.physical = source == "physical";
  attachment.input = endpointOf(tape, "input");
  attachment.output = endpointOf(tape, "output");
  attachment.inputConnected = boolOf(tape, "inputConnected");
  attachment.outputConnected = boolOf(tape, "outputConnected");
  return attachment;
}

std::optional<std::vector<AudioDeviceInfo>> parseDeviceList(const nlohmann::json& result) {
  const auto found = result.is_object() ? result.find("devices") : result.end();
  if (!result.is_object() || found == result.end() || !found->is_array()) return std::nullopt;
  std::vector<AudioDeviceInfo> devices;
  for (const auto& item : *found) {
    if (!item.is_object()) continue;
    AudioDeviceInfo device{stringOf(item, "id"), stringOf(item, "name"), boolOf(item, "isDefault"), true};
    const auto available = item.find("available");
    if (available != item.end() && available->is_boolean()) device.available = available->get<bool>();
    device.unavailableReason = stringOf(item, "unavailableReason");
    if (!device.id.empty()) devices.push_back(std::move(device));
  }
  return devices;
}

nlohmann::json tapeSettingParams(bool physical, const std::optional<AudioEndpoint>& input, const std::optional<AudioEndpoint>& output) {
  nlohmann::json tape = {{"source", physical ? "physical" : "virtual"}};
  if (input) tape["input"] = endpointJson(*input);
  if (output) tape["output"] = endpointJson(*output);
  return {{"tape", tape}};
}

std::vector<contracts::DeviceChoice> buildChoices(const std::optional<AudioEndpoint>& selected, const std::vector<AudioDeviceInfo>& available) {
  std::vector<contracts::DeviceChoice> choices;
  if (selected && !listed(selected, available)) choices.push_back({selected->id, selected->name + tr(kNotConnected)});
  for (const AudioDeviceInfo& device : available) choices.push_back({device.id, device.available ? device.name : device.name + unavailableMark(device)});
  return choices;
}

std::string buildHint(const std::string& kindText, const std::optional<AudioEndpoint>& selected, const std::vector<AudioDeviceInfo>& available, const std::string& listError, bool connected, bool physical) {
  if (!listError.empty()) return trf("无法列出{kindText}设备：{listError}", {{"kindText", kindText}, {"listError", listError}});
  if (selected && !listed(selected, available)) return trf("所选的{kindText}设备没有连接，接上后会自动接入。", {{"kindText", kindText}});
  if (listedButUnavailable(selected, available)) return unavailableHint(kindText, selected->id, available);
  if (selected && physical && !connected) return trf("所选的{kindText}设备无法打开，可能被其他程序占用。", {{"kindText", kindText}});
  if (!selected && std::none_of(available.begin(), available.end(), [](const AudioDeviceInfo& device) { return device.available; })) return trf("没有可用的{kindText}设备", {{"kindText", kindText}});
  return std::string();
}

contracts::TapeDeviceView buildTapeView(const std::optional<TapeAttachment>& attachment, const std::vector<AudioDeviceInfo>& inputs, const std::string& inputError,
                                        const std::vector<AudioDeviceInfo>& outputs, const std::string& outputError) {
  contracts::TapeDeviceView view;
  const TapeAttachment current = attachment.value_or(TapeAttachment{});
  view.physical = current.physical;
  view.description = current.physical ? tr(kPhysicalDescription) : tr(kVirtualDescription);
  view.inputs = buildChoices(current.input, inputs);
  view.input = current.input ? current.input->id : std::string();
  view.inputHint = buildHint(tr(kInputKind), current.input, inputs, inputError, current.inputConnected, current.physical);
  view.outputs = buildChoices(current.output, outputs);
  view.output = current.output ? current.output->id : std::string();
  view.outputHint = buildHint(tr(kOutputKind), current.output, outputs, outputError, current.outputConnected, current.physical);
  return view;
}

}  // namespace ember::win32::logic
