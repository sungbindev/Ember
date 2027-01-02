/*
 * ------------------------------------------------------------------------
 * 名称：media-rules.hpp
 * 说明：介质模块用到的纯规则：从核心回复读出软驱、磁带机与打印机的状态，得出设备面板每一行的文字与各按钮是否可用。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-19
 * 备注：规则见 docs/05-界面.md 第 4.3 节：没有盘片时取出与写保护置灰；软驱的状态分无盘片、
 *       空闲、读写中（带磁道）；打印机的状态分空闲、打印中、停在撕纸位置、打印完成；
 *       磁带机的状态分无磁带、已停止、播放中、录音中；磁带机是独立设备，对所有机型一直可用，不要求主机通电：
 *       载入与取出随时可用，有磁带就能取出（播放或录音时先停止再取出），没有磁带时“播放”可点（用来选磁带），
 *       停止时播放与录音都可点，播放或录音时只有停止可用。状态还没读到（没有值）时对应的按钮全部置灰。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "contracts/media/media-model.hpp"

namespace ember::win32::logic {

/** 一个软驱的状态（media.floppyStatus 的一项）。 */
struct FloppyState {
  int drive{0};
  bool inserted{false};
  std::string fileName;
  bool writeProtected{false};
  bool modified{false};
  int cylinder{0};
  bool motor{false};
  bool operator==(const FloppyState&) const = default;
};

/** 磁带机的工作状态。 */
enum class TapeMode { Stopped, Playing, Recording };

/** 磁带机接入物理设备的状态（media.tapeStatus 的 physical）。 */
struct TapePhysicalState {
  /** 是否接入了物理设备。 */
  bool attached{false};
  /** 声音输入、声音输出设备的名称；没有选时没有值。 */
  std::optional<std::string> inputName;
  std::optional<std::string> outputName;
  bool inputConnected{false};
  bool outputConnected{false};
  /** 是否正在把声音输入录成文件，以及已录的时长（秒）。 */
  bool recording{false};
  double recordedSeconds{0};
  bool operator==(const TapePhysicalState&) const = default;
};

/** 磁带机的状态（media.tapeStatus 的结果）。 */
struct TapeState {
  bool loaded{false};
  std::string fileName;
  TapeMode mode{TapeMode::Stopped};
  double position{0};
  double duration{0};
  /** 磁带的序号：每放入、取出或换掉一盘磁带加 1。 */
  std::int64_t serial{0};
  /** 物理设备的接入状态；接入物理设备时磁带机的虚拟功能都不可用。 */
  TapePhysicalState physical;
  bool operator==(const TapeState&) const = default;
};

/** 时间轴的分析状态。 */
enum class TimelineMode { None, Analyzing, Ready, Failed };

/** 磁带的时间轴（media.tapeTimeline 结果里的 timeline）。 */
struct TimelineState {
  std::int64_t serial{0};
  TimelineMode mode{TimelineMode::None};
  double progress{0};
  double duration{0};
  double step{0};
  std::vector<std::uint8_t> peaks;
  std::vector<std::pair<double, double>> blanks;
  bool operator==(const TimelineState&) const = default;
};

/** 打印机的工作状态：Detached 是打印机没有接在主机的端口上，Waiting 是纸停在撕纸位置。 */
enum class PrinterMode { Idle, Printing, Waiting, Done, Detached };

/** 打印机的状态（media.printerStatus 的结果）。 */
struct PrinterState {
  PrinterMode mode{PrinterMode::Idle};
  /** 纸上有内容（可以退纸）。 */
  bool hasContent{false};
  std::int64_t pages{0};
  std::string lastFile;
  bool operator==(const PrinterState&) const = default;
};

/** 从 media.floppyStatus 的结果读出各软驱，按编号排列；格式不对时为空。 */
[[nodiscard]] std::vector<FloppyState> parseFloppies(const nlohmann::json& result);
/** 从磁带机状态（media.tapeStatus 结果的 status，或 openTape 等结果里的 status）读出；格式不对时没有值。 */
[[nodiscard]] std::optional<TapeState> parseTape(const nlohmann::json& status);
/** 从 media.tapeTimeline 的结果读出时间轴；格式不对时没有值。 */
[[nodiscard]] std::optional<TimelineState> parseTimeline(const nlohmann::json& result);
/** 从 media.printerStatus 的结果读出打印机状态；格式不对时没有值。 */
[[nodiscard]] std::optional<PrinterState> parsePrinter(const nlohmann::json& result);

/** 驱动器的显示名：0 为 A，1 为 B。 */
[[nodiscard]] std::string driveLabel(int drive);
/** 盘片的显示文字：镜像文件名，有未保存的修改时在后面注明；没有盘片或软驱没有连接时为“空”。 */
[[nodiscard]] std::string diskText(const std::optional<FloppyState>& floppy);
/** 软驱的状态文字：无盘片、空闲、读写中（带磁道）；软驱没有连接时按无盘片。 */
[[nodiscard]] std::string floppyStateText(const std::optional<FloppyState>& floppy);
/** 打印机的状态文字；还没读到时按空闲显示，不接打印机时为“未接”。 */
[[nodiscard]] std::string printerStateText(const std::optional<PrinterMode>& printer);
/** 系统栏打印机项的悬停提示：“打印机：未接”，或“打印机：9 针（空闲）”一类的型号加状态。 */
[[nodiscard]] std::string printerTitleText(const std::string& model, const std::optional<PrinterMode>& printer);
/**
 * 打印机面板的内容。
 * @param model 用户选的打印机（shared::kNinePinPrinter 或 kTwentyFourPinPrinter）。
 * @param paper 用户选的纸（shared::kNarrowPaper 或 kWidePaper）。
 * @param format 用户选的输出格式（shared::kPngFormat 或 kPdfFormat）。
 * @param printer 读到的状态；还没读到时没有值。
 */
[[nodiscard]] contracts::MediaPrinterView buildPrinterView(const std::string& model, const std::string& paper, const std::string& format, const std::optional<PrinterState>& printer);
/** 磁带的显示文字：声音文件名；没有磁带或磁带机没有连接时为“空”。 */
[[nodiscard]] std::string tapeNameText(const std::optional<TapeState>& tape);
/** 磁带机的状态文字：无磁带、已停止、播放中、录音中；磁带机没有连接时按无磁带。 */
[[nodiscard]] std::string tapeStateText(const std::optional<TapeState>& tape);
/** 磁带的位置文字：“当前 / 总时长”，总时长不知道时只写当前位置；没有磁带时为破折号。 */
[[nodiscard]] std::string tapePositionText(const std::optional<TapeState>& tape);

/** 软驱各按钮是否可用；软驱没有连接（还没读到状态）时全部不可用。 */
struct FloppyAvailability {
  bool insert{false};
  bool eject{false};
  bool writeProtect{false};
};
[[nodiscard]] FloppyAvailability floppyAvailability(const std::optional<FloppyState>& floppy);

/** 磁带机各按钮是否可用；状态还没读到时全部不可用。 */
struct TapeAvailability {
  bool eject{false};
  bool play{false};
  bool record{false};
  bool stop{false};
};
[[nodiscard]] TapeAvailability tapeAvailability(const std::optional<TapeState>& tape);

/** 设备面板此刻的内容：只列当前机型支持的设备行——软驱 A 行只在 expansion.firstFloppy 为 true 时列出，软驱 B 行只在 expansion.secondFloppy 为 true 时列出（还没读到状态时按钮置灰）；端口行只列 ports 里给出的端口；扩展槽行只在有槽时显示，每个槽写上槽的名称与插着的卡名（空槽是“空”）；磁带机一直列出。 */
[[nodiscard]] contracts::MediaView buildMediaView(const std::vector<FloppyState>& floppies, const std::optional<TapeState>& tape, const contracts::MediaPrinterView& printer,
                                                   const contracts::MediaExpansionRow& expansion = {}, const std::vector<contracts::MediaPortRow>& ports = {},
                                                   const std::string& modemStatus = {});
/** 从 modem.status 的结果读出手柄口上调制解调器的状态文字：没有设置电话线是“没有电话线”，电话线连通是“电话线已连接”，通话时写拨号、振铃、握手、通话的进展；主机上没有接调制解调器或格式不对时为空。 */
[[nodiscard]] std::string parseModemStatusText(const nlohmann::json& result);
/** 从 machines.listSlots 或 machines.insertCard 等的结果读出扩展槽（槽号、显示名、插着的卡、能插的卡），按槽号排序；格式不对的项跳过。 */
[[nodiscard]] std::vector<contracts::MediaSlotRow> parseSlotRows(const nlohmann::json& result);
/** 从 machines.listPorts 的结果读出机型有的端口；格式不对时为空。只填核心给出的内容，显示文字由 buildMediaView 补。 */
[[nodiscard]] std::vector<contracts::MediaPortRow> parsePortRows(const nlohmann::json& result);
/** 设备的显示名：手柄、鼠标、打印机、调制解调器、无。 */
[[nodiscard]] std::string portDeviceName(const std::string& device);
/** 端口的显示名：手柄口 1、手柄口 2、并口、串口。 */
[[nodiscard]] std::string portName(const std::string& port);

/** 时间轴需要（重新）读取吗：里面有磁带，而且还没读过、读到的不是这盘磁带的、或还在分析中（要更新进度）。 */
[[nodiscard]] bool timelineNeedsRefresh(const std::optional<TapeState>& tape, const std::optional<TimelineState>& timeline);

/**
 * 时间轴弹层此刻的内容：有磁带且不在录音时才可用；总时长优先取磁带机的，不知道时取分析出的；
 * 读到的时间轴不是这盘磁带的（刚换磁带）按“分析中 0%”显示。
 */
[[nodiscard]] contracts::MediaTimelineView buildTimelineView(const std::optional<TapeState>& tape, const std::optional<TimelineState>& timeline);

}  // namespace ember::win32::logic
