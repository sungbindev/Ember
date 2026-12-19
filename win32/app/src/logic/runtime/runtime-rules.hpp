/*
 * ------------------------------------------------------------------------
 * 名称：runtime-rules.hpp
 * 说明：运行模块用到的纯规则：从 runtime.status 的结果得出机器的状态（未开机、已断电、已暂停、运行中）、各控制是否可用，运行面板与系统栏显示的文字，以及“选择机型”的选项。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-19
 * 备注：规则见 docs/05-界面.md 第 4.1 节：没有开机时暂停、复位置灰；断电时暂停与软复位置灰；硬复位只在通电时可用；
 *       “开机”按已选机型判断（见 powerToggleAction）；“关闭卡带”只在装着卡带时可用；状态还没读到时全部置灰。
 *       卡带、mapper 插件没有信息时文字函数返回空值，界面不显示这一项，不用“—”或“无”占位；主机型号与 ROM 版本在整机机型时有值（未开机时是已选机型），经典 FC 与状态还没读到时没有。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "contracts/runtime/runtime-model.hpp"

namespace ember::win32::logic {

/** 经典 FC 的机型标识：选它时要求已经装入 FC 卡带。 */
inline constexpr const char* kClassicMachine = "fc";
/** 是否是中华学习机（CEC-I、CEC-E、CEC-2000 的机型标识）：它们在核心里是同一个主机型号。 */
[[nodiscard]] inline bool isCecMachine(const std::string& machine) { return machine == "cec1" || machine == "cece" || machine == "cec2000"; }

/** 当前装入的卡带。 */
struct RuntimeCartridge {
  std::string path;
  std::string pluginName;
  /** PRG 加 CHR 的 CRC-32（8 位十六进制），用来区分同一机型上的不同卡带；核心没有给时为空。 */
  std::string crc32All;
};

/** runtime.status 的结果。 */
struct RuntimeStatus {
  bool powerOn{false};
  bool running{false};
  /** 主机型号；没有装入卡带也没有开机时没有。 */
  std::optional<std::string> machine;
  std::optional<RuntimeCartridge> cartridge;
  /** 整机机型开机所用 ROM 的版本（版本名或文件名）；经典 FC 与没有主机时没有。 */
  std::optional<std::string> romLabel;
  /** 机器现在是否带鼠标。 */
  bool mouse{false};
  /** 键盘现在是否属于机器（卡带声明了键盘设备、接入了 Family BASIC 键盘、学习机的 6576 模式）。 */
  bool keyboard{false};
  /** 机器上是否有彩色/单色拨动开关（中华学习机）。 */
  bool colorSwitch{false};
  /** 开关是否拨在彩色。 */
  bool colorSwitchOn{true};
  /** 运行速度的百分比（100 是正常速度）；没读到时按 100。 */
  int speedPercent{100};
  /** 是否不限速（调试用，界面不提供）；不限速时 speedPercent 保持最近一次设置的百分比。 */
  bool maxSpeed{false};
  /** 被设备占用的手柄口：口编号（0 是手柄 1）与设备（printer、mouse），按核心给的顺序。 */
  std::vector<std::pair<int, std::string>> padOccupants;
  /** 当前主机是否支持即时存档。 */
  bool stateSupported{false};
  /** 现在实际生效的制式（ntsc、pal、dendy）；没有主机与经典 FC 没装卡带时没有。 */
  std::optional<std::string> region;
  /** 手动选的制式（auto、ntsc、pal、dendy）；没读到时按 auto。 */
  std::string regionSetting{"auto"};
  /** 制式是否由机型写死（学习机、苹果机型、中华学习机），写死时手动选的制式无效。 */
  bool regionFixed{false};
};

/** 机型清单里的一项。 */
struct MachineEntry {
  std::string id;
  std::string name;
  bool needsRom{false};
  bool supported{false};
  /** 是否已添加 ROM。 */
  bool hasRom{false};
  /** 已添加 ROM 的版本（版本名或文件名）；没有 ROM 时为空。 */
  std::string romLabel;
};

/** 最近打开的清单里的一项：编号与显示名，没有路径。 */
struct RecentCartridge {
  std::int64_t id{0};
  std::string name;
};

/** 从 runtime.status 的结果读出状态；格式不对时没有值。 */
[[nodiscard]] std::optional<RuntimeStatus> parseRuntimeStatus(const nlohmann::json& result);

/**
 * “设置→调速”里的速度档位（百分比）：100%、200%、300%、400%、
 * 500%、600%，从慢到快；与保存的档位取值范围（shared::kMinSpeedPercent 到 kMaxSpeedPercent）
 * 一致，都在核心允许的上限 1000% 以内。
 */
inline constexpr int kSpeedSteps[] = {100, 200, 300, 400, 500, 600};
/** 比 current 快一档的速度；已经是最快一档（或更快）时没有。current 落在两档之间时取上面一档。 */
[[nodiscard]] std::optional<int> fasterSpeed(int current);
/** 比 current 慢一档的速度；已经是最慢一档（或更慢）时没有。current 落在两档之间时取下面一档。 */
[[nodiscard]] std::optional<int> slowerSpeed(int current);
/** 从 machines.list 的结果读出机型清单；格式不对时为空。 */
[[nodiscard]] std::vector<MachineEntry> parseMachines(const nlohmann::json& result);
/** 从 cartridges.recent 的结果读出清单；格式不对时为空。 */
[[nodiscard]] std::vector<RecentCartridge> parseRecent(const nlohmann::json& result);

/** 一个即时存档槽：槽号、有没有存档、存档时间（Unix 秒）。 */
struct StateSlotView {
  int slot{0};
  bool used{false};
  std::int64_t savedAt{0};
};

/** 从 states.slots 的结果读出存档槽；格式不对时为空。 */
[[nodiscard]] std::vector<StateSlotView> parseStateSlots(const nlohmann::json& result);

/**
 * 即时存档的槽是按机型与卡带分开的：这个标识变了就要重新读槽。
 * 机型加卡带校验和（或整机机型的 ROM 版本）；还没有机器时为空。
 */
[[nodiscard]] std::string stateSlotsKey(const std::optional<RuntimeStatus>& status);

/** 存档槽在菜单里的名称：“1. <空>”或“1. 2026-12-09 21:30”（本地时间）。 */
[[nodiscard]] std::string stateSlotLabel(const StateSlotView& slot);

/** 路径里的文件名部分。 */
[[nodiscard]] std::string fileNameOf(const std::string& path);

/** 机器的状态；status 没有值（还没读到）时为 Unknown。 */
[[nodiscard]] contracts::MachineState machineState(const std::optional<RuntimeStatus>& status);
/** 状态文字（未开机、已断电、已暂停、运行中）；还没读到状态时没有信息。 */
[[nodiscard]] std::optional<std::string> stateText(const std::optional<RuntimeStatus>& status);
/** 主机型号的显示文字：开机后是正在运行的主机，没有开机时是已选机型；经典 FC（有卡带名就够了）与状态还没读到时没有信息。 */
[[nodiscard]] std::optional<std::string> hostText(const std::optional<RuntimeStatus>& status, const std::string& selectedMachine);
/** ROM 版本的显示文字：开机后是正在运行的 ROM，没有开机时是已选机型已添加的 ROM；经典 FC、状态还没读到、没有 ROM 时没有信息。 */
[[nodiscard]] std::optional<std::string> romVersionText(const std::optional<RuntimeStatus>& status, const std::string& selectedMachine, const std::vector<MachineEntry>& machines);
/** 卡带的显示文字：卡带文件名；没有卡带（含整机机型用 ROM 开机）时没有信息。 */
[[nodiscard]] std::optional<std::string> cartridgeText(const std::optional<RuntimeStatus>& status);
/** mapper 插件的显示文字：插件名；没有卡带时没有信息。 */
[[nodiscard]] std::optional<std::string> pluginText(const std::optional<RuntimeStatus>& status);
/** 开机或断电按钮与菜单项的名称：通电时是“断电”，否则是“开机”。 */
[[nodiscard]] std::string powerToggleText(const std::optional<RuntimeStatus>& status);
/** 暂停或继续按钮与菜单项的名称：连续运行时是“暂停”，否则是“继续”。 */
[[nodiscard]] std::string pauseToggleText(const std::optional<RuntimeStatus>& status);

/** 开机或断电按钮这次要做的事：断电、上电（已装入的主机）、用已选机型的 ROM 开机，或不能做。 */
enum class PowerToggleAction { PowerOff, PowerOn, Boot, None };

/**
 * 开机或断电按钮这次要做什么。通电时是断电；未通电时按已选机型：整机机型（学习机）已支持并已添加 ROM 就开机（不需要卡带，当前装的是别的主机也用它重新开机），
 * 经典 FC 要求已经装入 FC 卡带，有就上电。状态还没读到时不能做。
 */
[[nodiscard]] PowerToggleAction powerToggleAction(const std::optional<RuntimeStatus>& status, const std::string& selectedMachine, const std::vector<MachineEntry>& machines);

/** 各控制是否可用；状态还没读到时全部置灰。 */
[[nodiscard]] contracts::RuntimeControls controlAvailability(const std::optional<RuntimeStatus>& status, const std::string& selectedMachine, const std::vector<MachineEntry>& machines);

/** 是否捕获鼠标：首选项“点击画面捕获鼠标”打开，并且机器现在带鼠标。 */
[[nodiscard]] bool capturesMouse(bool enabled, const std::optional<RuntimeStatus>& status);
/**
 * 画面右下角常驻的手柄口占用提示，如“手柄 1 已被打印机占用”；每个被占用的口一条，同一个口只写一次。
 * 状态还没读到或主机没有通电时为空。
 */
[[nodiscard]] std::vector<std::string> padOccupancyHints(const std::optional<RuntimeStatus>& status);

/**
 * 键盘是否独占：接入了 Family BASIC 键盘，或已开机的是学习机整机机型（不是经典 FC），
 * 或核心报告键盘属于机器（卡带声明了键盘设备）。
 */
[[nodiscard]] bool exclusiveKeyboard(bool familyKeyboard, const std::optional<RuntimeStatus>& status);

/** “选择机型”里的一个选项。 */
struct MachineChoice {
  std::string id;
  /** 完整的机型名，如“金字塔 PEC-9588”；已选机型的菜单名称与系统栏用它。 */
  std::string label;
  /** 品牌名，如“金字塔”；菜单里按品牌分组。 */
  std::string brand;
  /** 品牌下的型号名，如“9588”；菜单里在品牌名下面并排显示。 */
  std::string model;
  /** 不可选的原因；可选时为空。 */
  std::string hint;
  /** 上面是否加分隔线：不同品牌之间分开。 */
  bool separatorBefore{false};
};

/** “选择机型”的选项：全部整机机型，顺序固定；要程序里有实现并已添加 ROM 才可选，不可选的注明原因；经典 FC 不在里面。 */
[[nodiscard]] std::vector<MachineChoice> machineChoices(const std::vector<MachineEntry>& machines);

/** “机器”菜单第一项的名称：已选了整机机型时是它的名字，没选过（或已选的是经典 FC）时是“选择机型”。 */
[[nodiscard]] std::string machineMenuTitle(const std::vector<MachineEntry>& machines, const std::string& selectedMachine);

/** “制式”子菜单里的一个选项。 */
struct RegionChoice {
  /** auto、ntsc、pal、dendy。 */
  std::string id;
  std::string label;
  /** 右侧的提示：选中“自动”时，它写明实际用的制式；其余为空。 */
  std::string hint;
  /** 是否是现在选中的一项。 */
  bool checked{false};
  /** 是否不能选：制式由机型写死时全部不能选。 */
  bool disabled{false};
};

/**
 * “制式”子菜单的选项：自动、NTSC、PAL、Dendy，顺序固定。
 * 制式写死的机型（学习机、苹果机型）全部灰显，打勾在它自己的制式上；
 * 经典 FC 上都可以选，打勾在选中的一项。
 */
[[nodiscard]] std::vector<RegionChoice> regionChoices(const std::optional<RuntimeStatus>& status);

/**
 * 一次“输入剪贴板文字”结束时通知的文字：敲完、中途停止、
 * 没有可输入的字符三种说法，有跳过的字符时注明个数。
 */
[[nodiscard]] std::string typingFinishedText(std::int64_t typed, std::int64_t skipped, bool aborted);

}  // namespace ember::win32::logic
