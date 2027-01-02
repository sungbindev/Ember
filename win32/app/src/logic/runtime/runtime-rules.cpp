/*
 * ------------------------------------------------------------------------
 * 名称：runtime-rules.cpp
 * 说明：运行模块纯规则的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-25
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "logic/runtime/runtime-rules.hpp"

#include <algorithm>
#include <ctime>
#include <iterator>

#include "shared/i18n/i18n.hpp"





namespace ember::win32::logic {

using ::ember::i18n::trn;

using ::ember::i18n::tr;
using ::ember::i18n::trf;
using ::ember::i18n::trNoop;

namespace {

/** 主机型号的显示名；表里没有的型号显示型号标识本身。 */
struct HostName {
  const char* id;
  const char* name;
};
constexpr HostName kHostNames[] = {{"fc", trNoop("经典 FC")}, {"plq", trNoop("声像卡 普里奇")}, {"qls", trNoop("声像卡 奇老师")},
                                   {"sb97", trNoop("小霸王 SB97")},     {"sb2000", trNoop("小霸王 SB2000")},        {"bbkyuyin2", trNoop("步步高 语音二号")},
                                   {"bbg1", trNoop("步步高 软驱一号")}, {"bbg98", trNoop("步步高 98型")}, {"pec586", trNoop("金字塔 PEC-586")}, {"pec686f", trNoop("金字塔 PEC-686F")}, {"pec9388", trNoop("金字塔 PEC-9388")}, {"pec9588", trNoop("金字塔 PEC-9588")}, {"yuxingc", trNoop("裕兴 C 型")}, {"yuxingd", trNoop("裕兴 D 型")},
                                   {"yuxing98", trNoop("裕兴 98 型")}, {"yuxingf", trNoop("裕兴 F 型")}, {"yuxing486", trNoop("裕兴 486")}, {"yuxing586", trNoop("裕兴 586")}, {"yuxingbs2", trNoop("裕兴 BS-2（2合1）")},
                                   {"bungv10a", trNoop("邦谷 V1.0a")}, {"bungv15a", trNoop("邦谷 V1.5a")}, {"bungkw2000", trNoop("邦谷 KW2000")}, {"bungkw3000", trNoop("邦谷 KW3000")},
                                   {"bt686", trNoop("八通 BT-686")}, {"bt040", trNoop("八通 BT040")}, {"lingtong32k", trNoop("灵童 SMART-128B（32K）")}, {"lingtong", trNoop("灵童 SMART-128B")}, {"bit79", trNoop("普泽 Bit 79")}, {"cec1", trNoop("中华机 CEC-I")}, {"cece", trNoop("中华机 CEC-E")},
                                   {"cec2000", trNoop("中华机 CEC-2000")}, {"apple2", trNoop("苹果 II")},  {"apple2plus", trNoop("苹果 II+")}, {"apple2e", trNoop("苹果 IIe")}, {"apple2ee", trNoop("苹果 IIe（增强版）")}};

std::string stringOf(const nlohmann::json& object, const char* key) {
  const auto found = object.find(key);
  return found != object.end() && found->is_string() ? found->get<std::string>() : std::string();
}

bool boolOf(const nlohmann::json& object, const char* key) {
  const auto found = object.find(key);
  return found != object.end() && found->is_boolean() && found->get<bool>();
}

}  // namespace

std::optional<RuntimeStatus> parseRuntimeStatus(const nlohmann::json& result) {
  if (!result.is_object() || !result.contains("power") || !result.contains("mode")) return std::nullopt;
  RuntimeStatus status;
  status.powerOn = stringOf(result, "power") == "on";
  status.running = stringOf(result, "mode") == "running";
  if (const auto machine = stringOf(result, "machine"); !machine.empty()) status.machine = machine;
  if (const auto found = result.find("cartridge"); found != result.end() && found->is_object()) status.cartridge = RuntimeCartridge{stringOf(*found, "path"), stringOf(*found, "pluginName"), stringOf(*found, "crc32All")};
  status.mouse = boolOf(result, "mouse");
  status.keyboard = boolOf(result, "keyboard");
  status.colorSwitch = boolOf(result, "colorSwitch");
  status.stateSupported = boolOf(result, "stateSupported");
  if (const auto found = result.find("colorSwitchOn"); found != result.end() && found->is_boolean()) status.colorSwitchOn = found->get<bool>();
  status.basicVersionSwitch = boolOf(result, "basicVersionSwitch");
  if (const auto found = result.find("basicVersion"); found != result.end() && found->is_number_integer()) status.basicVersion = static_cast<int>(found->get<long long>());
  if (const auto found = result.find("speed"); found != result.end() && found->is_number_integer() && found->get<long long>() > 0) status.speedPercent = static_cast<int>(std::min<long long>(found->get<long long>(), 1000));
  status.maxSpeed = boolOf(result, "maxSpeed");
  if (const auto found = result.find("padOccupants"); found != result.end() && found->is_array()) {
    for (const auto& item : *found) {
      if (!item.is_object() || !item.contains("pad") || !item["pad"].is_number_integer()) continue;
      const std::string device = stringOf(item, "device");
      if (device == "printer" || device == "mouse" || device == "modem") status.padOccupants.emplace_back(item["pad"].get<int>(), device);
    }
  }
  if (const auto label = stringOf(result, "romLabel"); !label.empty()) status.romLabel = label;
  if (const auto region = stringOf(result, "region"); !region.empty()) status.region = region;
  if (const auto setting = stringOf(result, "regionSetting"); !setting.empty()) status.regionSetting = setting;
  if (const auto fixed = result.find("regionFixed"); fixed != result.end() && fixed->is_boolean()) status.regionFixed = fixed->get<bool>();
  return status;
}

std::optional<contracts::MovieView> parseMovieStatus(const nlohmann::json& result) {
  const auto found = result.is_object() ? result.find("movie") : result.end();
  if (found == result.end() || !found->is_object()) return std::nullopt;
  const auto& source = *found;
  contracts::MovieView movie;
  movie.mode = stringOf(source, "mode");
  if (movie.mode != "idle" && movie.mode != "recording" && movie.mode != "playing") return std::nullopt;
  for (const auto [key, target] : {std::pair<const char*, std::int64_t*>{"frame", &movie.frame}, {"events", &movie.events}, {"frames", &movie.frames}}) {
    const auto value = source.find(key);
    if (value == source.end() || !value->is_number_integer() || value->get<std::int64_t>() < 0) return std::nullopt;
    *target = value->get<std::int64_t>();
  }
  movie.stored = boolOf(source, "stored");
  return movie;
}

std::optional<int> fasterSpeed(int current) {
  for (const int step : kSpeedSteps) {
    if (step > current) return step;
  }
  return std::nullopt;
}

std::optional<int> slowerSpeed(int current) {
  for (auto step = std::rbegin(kSpeedSteps); step != std::rend(kSpeedSteps); ++step) {
    if (*step < current) return *step;
  }
  return std::nullopt;
}

std::vector<MachineEntry> parseMachines(const nlohmann::json& result) {
  std::vector<MachineEntry> machines;
  const auto list = result.is_object() ? result.find("machines") : result.end();
  if (!result.is_object() || list == result.end() || !list->is_array()) return machines;
  for (const auto& item : *list) {
    if (!item.is_object()) continue;
    MachineEntry entry;
    entry.id = stringOf(item, "id");
    entry.name = stringOf(item, "name");
    entry.needsRom = boolOf(item, "needsRom");
    entry.supported = boolOf(item, "supported");
    entry.hasRom = item.contains("rom") && !item["rom"].is_null();
    if (entry.hasRom && item["rom"].is_object()) entry.romLabel = stringOf(item["rom"], "label");
    if (!entry.id.empty()) machines.push_back(std::move(entry));
  }
  return machines;
}

std::vector<RecentCartridge> parseRecent(const nlohmann::json& result) {
  std::vector<RecentCartridge> items;
  const auto list = result.is_object() ? result.find("items") : result.end();
  if (!result.is_object() || list == result.end() || !list->is_array()) return items;
  for (const auto& item : *list) {
    if (!item.is_object() || !item.contains("id") || !item["id"].is_number_integer()) continue;
    items.push_back({item["id"].get<std::int64_t>(), stringOf(item, "name")});
  }
  return items;
}

std::vector<StateSlotView> parseStateSlots(const nlohmann::json& result) {
  std::vector<StateSlotView> slots;
  const auto list = result.is_object() ? result.find("slots") : result.end();
  if (!result.is_object() || list == result.end() || !list->is_array()) return slots;
  for (const auto& item : *list) {
    if (!item.is_object() || !item.contains("slot") || !item["slot"].is_number_integer()) continue;
    StateSlotView view;
    view.slot = item["slot"].get<int>();
    view.used = boolOf(item, "used");
    if (const auto found = item.find("savedAt"); found != item.end() && found->is_number_integer()) view.savedAt = found->get<std::int64_t>();
    slots.push_back(view);
  }
  return slots;
}

std::string stateSlotsKey(const std::optional<RuntimeStatus>& status) {
  if (!status || !status->machine) return std::string();
  return *status->machine + ":" + (status->cartridge ? status->cartridge->crc32All : status->romLabel.value_or(std::string()));
}

std::string stateSlotLabel(const StateSlotView& slot) {
  std::string label = std::to_string(slot.slot) + ". ";
  if (!slot.used) return trf("{label}<空>", {{"label", label}});
  const std::time_t seconds = static_cast<std::time_t>(slot.savedAt);
  std::tm local{};
  if (localtime_s(&local, &seconds) != 0) return trf("{label}已存档", {{"label", label}});
  char text[32] = {};
  std::strftime(text, sizeof(text), "%Y-%m-%d %H:%M", &local);
  return label + text;
}

std::string fileNameOf(const std::string& path) {
  const std::size_t slash = path.find_last_of("\\/");
  return slash == std::string::npos ? path : path.substr(slash + 1);
}

contracts::MachineState machineState(const std::optional<RuntimeStatus>& status) {
  if (!status) return contracts::MachineState::Unknown;
  if (!status->machine) return contracts::MachineState::None;
  if (!status->powerOn) return contracts::MachineState::Off;
  return status->running ? contracts::MachineState::Running : contracts::MachineState::Paused;
}

std::optional<std::string> stateText(const std::optional<RuntimeStatus>& status) {
  switch (machineState(status)) {
    case contracts::MachineState::Unknown: return std::nullopt;
    case contracts::MachineState::None: return std::string(tr("未开机"));
    case contracts::MachineState::Off: return std::string(tr("已断电"));
    case contracts::MachineState::Paused: return std::string(tr("已暂停"));
    case contracts::MachineState::Running: return std::string(tr("运行中"));
  }
  return std::nullopt;
}

std::optional<std::string> hostText(const std::optional<RuntimeStatus>& status, const std::string& selectedMachine) {
  if (!status) return std::nullopt;
  const std::string machine = status->machine.value_or(selectedMachine);
  if (machine == kClassicMachine) return std::nullopt;
  for (const auto& host : kHostNames) {
    if (machine == host.id) return std::string(tr(host.name));
  }
  return machine;
}

std::optional<std::string> romVersionText(const std::optional<RuntimeStatus>& status, const std::string& selectedMachine, const std::vector<MachineEntry>& machines) {
  if (!status) return std::nullopt;
  if (status->machine) return *status->machine == kClassicMachine ? std::nullopt : status->romLabel;
  if (selectedMachine == kClassicMachine) return std::nullopt;
  const auto info = std::find_if(machines.begin(), machines.end(), [&selectedMachine](const MachineEntry& entry) { return entry.id == selectedMachine; });
  if (info == machines.end() || !info->hasRom || info->romLabel.empty()) return std::nullopt;
  return info->romLabel;
}

std::optional<std::string> cartridgeText(const std::optional<RuntimeStatus>& status) {
  if (!status || !status->cartridge) return std::nullopt;
  return fileNameOf(status->cartridge->path);
}

std::optional<std::string> pluginText(const std::optional<RuntimeStatus>& status) {
  if (!status || !status->cartridge) return std::nullopt;
  return status->cartridge->pluginName;
}

std::string powerToggleText(const std::optional<RuntimeStatus>& status) { return status && status->powerOn ? tr("断电") : tr("开机"); }

std::string pauseToggleText(const std::optional<RuntimeStatus>& status) { return machineState(status) == contracts::MachineState::Running ? tr("暂停") : tr("继续"); }

PowerToggleAction powerToggleAction(const std::optional<RuntimeStatus>& status, const std::string& selectedMachine, const std::vector<MachineEntry>& machines) {
  if (!status) return PowerToggleAction::None;
  if (status->powerOn) return PowerToggleAction::PowerOff;
  // 经典 FC 装着卡带时，断电后能再开机。
  if (selectedMachine == kClassicMachine) return status->machine == std::optional<std::string>(kClassicMachine) ? PowerToggleAction::PowerOn : PowerToggleAction::None;
  const auto info = std::find_if(machines.begin(), machines.end(), [&selectedMachine](const MachineEntry& entry) { return entry.id == selectedMachine; });
  return info != machines.end() && info->supported && info->hasRom ? PowerToggleAction::Boot : PowerToggleAction::None;
}

contracts::RuntimeControls controlAvailability(const std::optional<RuntimeStatus>& status, const std::string& selectedMachine, const std::vector<MachineEntry>& machines) {
  const auto state = machineState(status);
  const bool powered = state == contracts::MachineState::Paused || state == contracts::MachineState::Running;
  contracts::RuntimeControls controls;
  controls.powerToggle = powerToggleAction(status, selectedMachine, machines) != PowerToggleAction::None;
  controls.pauseToggle = powered;
  controls.softReset = powered;
  controls.hardReset = powered;
  controls.eject = status && status->cartridge.has_value();
  return controls;
}

bool capturesMouse(bool enabled, const std::optional<RuntimeStatus>& status) {
  return enabled && status && status->powerOn && status->mouse;
}

std::vector<std::string> padOccupancyHints(const std::optional<RuntimeStatus>& status) {
  std::vector<std::string> hints;
  if (!status || !status->powerOn) return hints;
  std::vector<int> seen;
  for (const auto& [pad, device] : status->padOccupants) {
    if (std::find(seen.begin(), seen.end(), pad) != seen.end()) continue;
    seen.push_back(pad);
    hints.push_back(trf("手柄 {pad} 已被{printer}占用", {{"pad", pad + 1}, {"printer", (device == "printer" ? tr("打印机") : (device == "modem" ? tr("调制解调器") : tr("鼠标")))}}));
  }
  return hints;
}

bool exclusiveKeyboard(bool familyKeyboard, const std::optional<RuntimeStatus>& status) {
  return familyKeyboard || (status && (status->keyboard || (status->machine && *status->machine != kClassicMachine)));
}

std::vector<MachineChoice> machineChoices(const std::vector<MachineEntry>& machines) {
  struct Choice {
    const char* id;
    const char* brand;
    const char* model;
  };
  static constexpr Choice kChoices[] = {{"plq", trNoop("声像卡"), trNoop("普里奇")},
                                        {"qls", trNoop("声像卡"), trNoop("奇老师")},
                                        {"sb97", trNoop("小霸王"), "SB97"},
                                        {"sb2000", trNoop("小霸王"), "SB2000"},
                                        {"bbkyuyin2", trNoop("步步高"), trNoop("语音二号")},
                                        {"bbg1", trNoop("步步高"), trNoop("软驱一号")},
                                        {"bbg98", trNoop("步步高"), trNoop("98 型")},
                                        {"pec586", trNoop("金字塔"), "PEC-586"},
                                        {"pec686f", trNoop("金字塔"), "PEC-686F"},
                                        {"pec9388", trNoop("金字塔"), "PEC-9388"},
                                        {"pec9588", trNoop("金字塔"), "PEC-9588"},
                                        {"yuxingbs2", trNoop("裕兴"), trNoop("BS-2（2合1）")},
                                        {"yuxing486", trNoop("裕兴"), "486"},
                                        {"yuxing586", trNoop("裕兴"), "586"},
                                        {"yuxingc", trNoop("裕兴"), trNoop("C 型")},
                                        {"yuxingd", trNoop("裕兴"), trNoop("D 型")},
                                        {"yuxing98", trNoop("裕兴"), trNoop("98 型")},
                                        {"yuxingf", trNoop("裕兴"), trNoop("F 型")},
                                        {"bungv10a", trNoop("邦谷"), "V1.0a"},
                                        {"bungv15a", trNoop("邦谷"), "V1.5a"},
                                        {"bungkw2000", trNoop("邦谷"), "KW2000"},
                                        {"bungkw3000", trNoop("邦谷"), "KW3000"},
                                        {"bt686", trNoop("八通"), "BT-686"},
                                        {"bt040", trNoop("八通"), "BT040"},
                                        {"lingtong32k", trNoop("灵童"), trNoop("SMART-128B（32K）")},
                                        {"lingtong", trNoop("灵童"), "SMART-128B"},
                                        {"bit79", trNoop("普泽"), "Bit 79"},
                                        {"cec1", trNoop("中华机"), "CEC-I"},
                                        {"cece", trNoop("中华机"), "CEC-E"},
                                        {"cec2000", trNoop("中华机"), "CEC-2000"},
                                        {"apple2", trNoop("苹果"), "II"},
                                        {"apple2plus", trNoop("苹果"), "II+"},
                                        {"apple2e", trNoop("苹果"), "IIe"},
                                        {"apple2ee", trNoop("苹果"), trNoop("IIe（增强版）")}};
  // 只列程序里有实现且 ROM 目录里扫描到可用 ROM 的机型；其余的不显示
  std::vector<MachineChoice> result;
  std::string lastBrand;
  for (const auto& choice : kChoices) {
    const auto info = std::find_if(machines.begin(), machines.end(), [&choice](const MachineEntry& entry) { return entry.id == choice.id; });
    if (info == machines.end() || !info->supported || !info->hasRom) continue;
    std::string brand = tr(choice.brand);
    // 分隔线在每段可见机型里换品牌的第一个上，品牌的首个机型被隐藏时移到下一个
    const bool separator = !result.empty() && brand != lastBrand;
    result.push_back({choice.id, brand, tr(choice.model), separator});
    lastBrand = std::move(brand);
  }
  return result;
}

std::vector<RegionChoice> regionChoices(const std::optional<RuntimeStatus>& status) {
  struct Choice {
    const char* id;
    const char* label;
  };
  static constexpr Choice kChoices[] = {{"auto", trNoop("自动")}, {"ntsc", trNoop("NTSC（60 Hz）")}, {"pal", trNoop("PAL（50 Hz）")}, {"dendy", trNoop("Dendy（50 Hz）")}};
  const std::string effective = status && status->region ? *status->region : std::string();
  const bool fixed = status && status->regionFixed;
  // 制式写死的机型上手动设置无效，打勾在它自己的制式上；其他机型按手动选的打勾
  const std::string setting = fixed ? effective : (status ? status->regionSetting : std::string("auto"));
  std::vector<RegionChoice> result;
  for (const auto& choice : kChoices) {
    std::string hint;
    // 只有选的是“自动”时，它右侧才写实际用的制式
    if (std::string(choice.id) == "auto" && setting == "auto" && !effective.empty()) {
      const auto actual = std::find_if(std::begin(kChoices), std::end(kChoices), [&effective](const Choice& other) { return effective == other.id; });
      if (actual != std::end(kChoices)) hint = tr(actual->label);
    }
    result.push_back({choice.id, tr(choice.label), hint, choice.id == setting, fixed});
  }
  return result;
}

std::string typingFinishedText(std::int64_t typed, std::int64_t skipped, bool aborted) {
  const std::string typedText = trn("已输入 {count} 个字符", typed);
  std::vector<std::string> parts;
  if (aborted) parts = {tr("已停止输入"), typedText};
  else if (typed == 0) parts = {tr("没有可以输入的字符")};
  else parts = {typedText};
  if (skipped > 0) parts.push_back(trn("跳过 {count} 个不能输入的字符", skipped));
  std::string result;
  for (const std::string& part : parts) result += (result.empty() ? std::string() : std::string(tr("，"))) + part;
  return result;
}

}  // namespace ember::win32::logic
