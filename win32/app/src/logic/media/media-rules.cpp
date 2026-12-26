/*
 * ------------------------------------------------------------------------
 * 名称：media-rules.cpp
 * 说明：介质模块纯规则的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-19
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "logic/media/media-rules.hpp"

#include <algorithm>
#include <cmath>

#include "shared/i18n/i18n.hpp"
#include "shared/shell-state/shell-state.hpp"

namespace ember::win32::logic {

using ::ember::i18n::trn;

using ::ember::i18n::tr;
using ::ember::i18n::trf;
using ::ember::i18n::trNoop;

namespace {

/** 面板里至少列出的软驱数：软驱 A 与软驱 B 一直存在，还没读到状态时也先列出，按钮置灰。 */
constexpr int kMinFloppyDrives = 2;

/** 机型没有接的软驱的状态文字。 */
constexpr const char* kFloppyUnsupportedText = trNoop("此机型不支持");

std::string stringOf(const nlohmann::json& object, const char* key) {
  const auto found = object.find(key);
  return found != object.end() && found->is_string() ? found->get<std::string>() : std::string();
}

bool boolOf(const nlohmann::json& object, const char* key) {
  const auto found = object.find(key);
  return found != object.end() && found->is_boolean() && found->get<bool>();
}

double numberOf(const nlohmann::json& object, const char* key) {
  const auto found = object.find(key);
  return found != object.end() && found->is_number() ? found->get<double>() : 0.0;
}

/** 把秒数写成“分:秒”，超过 1 小时写成“时:分:秒”。 */
std::string clockText(double seconds) {
  const long total = static_cast<long>(std::floor(std::max(0.0, seconds)));
  const long hours = total / 3600;
  const long minutes = (total % 3600) / 60;
  const std::string rest = (total % 60 < 10 ? "0" : "") + std::to_string(total % 60);
  if (hours > 0) return std::to_string(hours) + ":" + (minutes < 10 ? "0" : "") + std::to_string(minutes) + ":" + rest;
  return std::to_string(minutes) + ":" + rest;
}

/** 时间轴是否可用：里面有磁带且不在录音（录音时不能定位）；接入物理设备时没有时间轴。 */
bool tapeTimelineAvailable(const std::optional<TapeState>& tape) { return tape && tape->loaded && tape->mode != TapeMode::Recording && !tape->physical.attached; }

/** 磁带机接入物理设备时，设备面板磁带机行的开头和状态、按钮的悬停提示。 */
constexpr const char* kTapePhysicalPrefix = trNoop("已接入物理设备：");
constexpr const char* kTapePhysicalState = trNoop("物理设备");
constexpr const char* kTapePhysicalTip = trNoop("磁带机已接入物理设备：载入、取出、播放和定位不可用，播放由真录音机控制；机器开机且声音输入已连接时，点录音可以把声音输入保存成 WAV；在“设置→设备接入”里改回虚拟磁带机后才能用磁带功能");
constexpr const char* kTapePhysicalRecording = trNoop("录音中");
constexpr const char* kTapeNotConnected = trNoop("（未连接）");
constexpr const char* kTapeNoDevice = trNoop("不接");

/** 物理设备一侧的显示：设备名称，设备此刻不在时注明“未连接”；没有选时为“不接”。 */
std::string physicalSideText(const std::optional<std::string>& name, bool connected) {
  if (!name) return tr(kTapeNoDevice);
  return *name + (connected ? "" : tr(kTapeNotConnected));
}

}  // namespace

std::vector<FloppyState> parseFloppies(const nlohmann::json& result) {
  std::vector<FloppyState> floppies;
  const auto list = result.is_object() ? result.find("drives") : result.end();
  if (!result.is_object() || list == result.end() || !list->is_array()) return floppies;
  for (const auto& item : *list) {
    if (!item.is_object() || !item.contains("drive") || !item["drive"].is_number_integer()) continue;
    FloppyState floppy;
    floppy.drive = item["drive"].get<int>();
    floppy.inserted = boolOf(item, "inserted");
    floppy.fileName = stringOf(item, "fileName");
    floppy.writeProtected = boolOf(item, "writeProtected");
    floppy.modified = boolOf(item, "modified");
    floppy.cylinder = static_cast<int>(numberOf(item, "cylinder"));
    floppy.motor = boolOf(item, "motor");
    floppies.push_back(std::move(floppy));
  }
  std::sort(floppies.begin(), floppies.end(), [](const FloppyState& a, const FloppyState& b) { return a.drive < b.drive; });
  return floppies;
}

std::optional<TapeState> parseTape(const nlohmann::json& status) {
  if (!status.is_object() || !status.contains("mode")) return std::nullopt;
  TapeState tape;
  tape.connected = boolOf(status, "connected");
  tape.loaded = boolOf(status, "loaded");
  tape.fileName = stringOf(status, "fileName");
  const std::string mode = stringOf(status, "mode");
  tape.mode = mode == "playing" ? TapeMode::Playing : mode == "recording" ? TapeMode::Recording : TapeMode::Stopped;
  tape.position = numberOf(status, "position");
  tape.duration = numberOf(status, "duration");
  tape.serial = static_cast<std::int64_t>(numberOf(status, "serial"));
  const auto physical = status.find("physical");
  if (physical != status.end() && physical->is_object()) {
    tape.physical.attached = boolOf(*physical, "attached");
    const auto inputName = physical->find("inputName");
    if (inputName != physical->end() && inputName->is_string()) tape.physical.inputName = inputName->get<std::string>();
    const auto outputName = physical->find("outputName");
    if (outputName != physical->end() && outputName->is_string()) tape.physical.outputName = outputName->get<std::string>();
    tape.physical.inputConnected = boolOf(*physical, "inputConnected");
    tape.physical.outputConnected = boolOf(*physical, "outputConnected");
    tape.physical.recording = boolOf(*physical, "recording");
    tape.physical.recordedSeconds = numberOf(*physical, "recordedSeconds");
  }
  return tape;
}

std::optional<TimelineState> parseTimeline(const nlohmann::json& result) {
  const auto found = result.is_object() ? result.find("timeline") : result.end();
  if (!result.is_object() || found == result.end() || !found->is_object() || !found->contains("state")) return std::nullopt;
  const nlohmann::json& timeline = *found;
  TimelineState state;
  state.serial = static_cast<std::int64_t>(numberOf(timeline, "serial"));
  const std::string mode = stringOf(timeline, "state");
  state.mode = mode == "analyzing" ? TimelineMode::Analyzing : mode == "ready" ? TimelineMode::Ready : mode == "failed" ? TimelineMode::Failed : TimelineMode::None;
  state.progress = numberOf(timeline, "progress");
  state.duration = numberOf(timeline, "duration");
  state.step = numberOf(timeline, "step");
  const auto peaks = timeline.find("peaks");
  if (peaks != timeline.end() && peaks->is_array()) {
    state.peaks.reserve(peaks->size());
    for (const auto& item : *peaks) state.peaks.push_back(static_cast<std::uint8_t>(item.is_number() ? std::clamp(item.get<int>(), 0, 100) : 0));
  }
  const auto blanks = timeline.find("blanks");
  if (blanks != timeline.end() && blanks->is_array()) {
    for (const auto& item : *blanks) {
      if (item.is_object()) state.blanks.emplace_back(numberOf(item, "start"), numberOf(item, "end"));
    }
  }
  return state;
}

std::optional<PrinterState> parsePrinter(const nlohmann::json& result) {
  const auto status = result.is_object() ? result.find("status") : result.end();
  if (!result.is_object() || status == result.end() || !status->is_object()) return std::nullopt;
  PrinterState printer;
  const std::string state = stringOf(*status, "state");
  if (status->contains("attached") && !boolOf(*status, "attached")) printer.mode = PrinterMode::Detached;
  else if (state == "printing") printer.mode = PrinterMode::Printing;
  else if (state == "waiting") printer.mode = PrinterMode::Waiting;
  else if (state == "done") printer.mode = PrinterMode::Done;
  printer.hasContent = boolOf(*status, "hasContent");
  printer.pages = static_cast<std::int64_t>(numberOf(*status, "pages"));
  printer.lastFile = stringOf(*status, "lastFile");
  return printer;
}

std::string driveLabel(int drive) { return std::string(1, static_cast<char>('A' + drive)); }

std::string diskText(const std::optional<FloppyState>& floppy) {
  if (!floppy || !floppy->inserted) return tr("空");
  return floppy->fileName + (floppy->modified ? tr("（有未保存的修改）") : "");
}

std::string floppyStateText(const std::optional<FloppyState>& floppy) {
  if (!floppy || !floppy->inserted) return tr("无盘片");
  return floppy->motor ? trf("读写中（磁道 {cylinder}）", {{"cylinder", floppy->cylinder}}) : tr("空闲");
}

std::string printerStateText(const std::optional<PrinterMode>& printer) {
  switch (printer.value_or(PrinterMode::Idle)) {
    case PrinterMode::Printing: return tr("打印中");
    case PrinterMode::Waiting: return tr("停在撕纸位置");
    case PrinterMode::Done: return tr("打印完成");
    case PrinterMode::Detached: return tr("未接");
    case PrinterMode::Idle: break;
  }
  return tr("空闲");
}

std::string printerTitleText(const std::string& model, const std::optional<PrinterMode>& printer) {
  if (printer == PrinterMode::Detached) return tr("打印机：未接");
  const std::string pins = model == shared::kNinePinPrinter ? tr("9 针") : tr("24 针");
  return trf("打印机：{pins}（{printer}）", {{"pins", pins}, {"printer", printerStateText(printer)}});
}

contracts::MediaPrinterView buildPrinterView(const std::string& model, const std::string& paper, const std::string& format, const std::optional<PrinterState>& printer) {
  contracts::MediaPrinterView view;
  view.model = model;
  view.format = format;
  view.wide = paper == shared::kWidePaper;
  view.canChooseWide = model == shared::kTwentyFourPinPrinter;
  const bool attached = !(printer && printer->mode == PrinterMode::Detached);
  view.state = printerStateText(attached ? (printer ? std::optional<PrinterMode>(printer->mode) : std::nullopt) : std::optional<PrinterMode>(PrinterMode::Detached));
  view.pages = printer && printer->pages > 0 ? trn("已输出 {count} 页", printer->pages) : std::string(tr("还没有输出"));
  view.lastFile = trf("最近一页：{lastFile}", {{"lastFile", (printer && !printer->lastFile.empty() ? printer->lastFile : std::string("—"))}});
  view.canEject = attached && printer && printer->hasContent;
  return view;
}

std::string tapeNameText(const std::optional<TapeState>& tape) {
  if (tape && tape->physical.attached) {
    return trf("{tapePhysicalPrefix}输入 {inputConnected}，输出 {outputConnected}", {{"tapePhysicalPrefix", std::string(tr(kTapePhysicalPrefix))}, {"inputConnected", physicalSideText(tape->physical.inputName, tape->physical.inputConnected)}, {"outputConnected", physicalSideText(tape->physical.outputName, tape->physical.outputConnected)}});
  }
  return tape && tape->loaded ? tape->fileName : std::string(tr("空"));
}

std::string tapeStateText(const std::optional<TapeState>& tape) {
  if (tape && tape->physical.attached) return tape->physical.recording ? tr(kTapePhysicalRecording) : tr(kTapePhysicalState);
  if (!tape || !tape->loaded) return tr("无磁带");
  switch (tape->mode) {
    case TapeMode::Playing: return tr("播放中");
    case TapeMode::Recording: return tr("录音中");
    case TapeMode::Stopped: break;
  }
  return tr("已停止");
}

std::string tapePositionText(const std::optional<TapeState>& tape) {
  if (tape && tape->physical.attached) return tape->physical.recording ? clockText(tape->physical.recordedSeconds) : std::string("—");
  if (!tape || !tape->loaded) return "—";
  return tape->duration > 0 ? clockText(tape->position) + " / " + clockText(tape->duration) : clockText(tape->position);
}

FloppyAvailability floppyAvailability(const std::optional<FloppyState>& floppy) {
  if (!floppy) return {};
  return {true, floppy->inserted, floppy->inserted};
}

TapeAvailability tapeAvailability(const std::optional<TapeState>& tape) {
  if (!tape) return {};
  // 物理接入时只有录音与停止能用：声音输入已打开（loaded）才能开始录，录的时候才能停止
  if (tape->physical.attached) return {false, false, tape->loaded && !tape->physical.recording, tape->physical.recording};
  const bool stopped = tape->mode == TapeMode::Stopped;
  return {tape->loaded, !tape->loaded || (tape->connected && stopped), tape->connected && stopped, !stopped};
}

contracts::MediaView buildMediaView(const std::vector<FloppyState>& floppies, const std::optional<TapeState>& tape, const contracts::MediaPrinterView& printer,
                                    const contracts::MediaExpansionRow& expansion, const std::vector<contracts::MediaPortRow>& ports, const std::string& modemStatus) {
  contracts::MediaView view;
  const int count = std::max(kMinFloppyDrives, floppies.empty() ? 0 : floppies.back().drive + 1);
  for (int drive = 0; drive < count; ++drive) {
    const auto found = std::find_if(floppies.begin(), floppies.end(), [drive](const FloppyState& item) { return item.drive == drive; });
    const std::optional<FloppyState> floppy = found == floppies.end() ? std::nullopt : std::optional<FloppyState>(*found);
    const FloppyAvailability available = floppyAvailability(floppy);
    // 软驱 B 只有接了第二个软驱的机型才能用：盘片照常显示并可以取出，不能再放盘、不能改写保护
    const bool connected = drive == 0 || expansion.secondFloppy;
    contracts::MediaFloppyRow row;
    row.drive = drive;
    row.label = trf("软驱 {drive}", {{"drive", driveLabel(drive)}});
    row.disk = diskText(floppy);
    row.state = connected ? floppyStateText(floppy) : tr(kFloppyUnsupportedText);
    row.writeProtected = floppy && floppy->writeProtected;
    row.canWriteProtect = connected && available.writeProtect;
    row.canInsert = connected && available.insert;
    row.canEject = available.eject;
    view.floppies.push_back(std::move(row));
  }
  const TapeAvailability available = tapeAvailability(tape);
  view.tape = {tapeNameText(tape), tapePositionText(tape), tapeStateText(tape), available.eject, available.play, available.record, available.stop, tapeTimelineAvailable(tape),
               tape && tape->physical.attached ? std::string(tr(kTapePhysicalTip)) : std::string()};
  view.printer = printer;
  view.expansion = expansion;
  if (expansion.slots.empty()) view.expansion.text = tr("不支持");
  else view.expansion.text.clear();
  for (contracts::MediaSlotRow& slot : view.expansion.slots) {
    slot.label = trf("槽 {slot}", {{"slot", slot.slot}});
    slot.cardText = slot.card ? slot.card->name : std::string(tr("空"));
  }
  for (const char* name : {"pad1", "pad2", "parallel", "serial"}) {
    const auto found = std::find_if(ports.begin(), ports.end(), [name](const contracts::MediaPortRow& item) { return item.port == name; });
    contracts::MediaPortRow row = found == ports.end() ? contracts::MediaPortRow{} : *found;
    row.port = name;
    row.label = portName(name);
    for (contracts::MediaPortChoice& choice : row.choices) choice.name = portDeviceName(choice.device);
    if (found == ports.end()) row.deviceText = tr("没有");
    else if (!row.occupiedBy.empty()) row.deviceText = trf("被{port}占用", {{"port", portName(row.occupiedBy)}});
    else row.deviceText = portDeviceName(row.device);
    if (found != ports.end() && row.occupiedBy.empty() && row.device == "modem" && !modemStatus.empty()) row.deviceText = trf("{device}（{status}）", {{"device", row.deviceText}, {"status", modemStatus}});
    row.canChange = found != ports.end() && row.occupiedBy.empty() && row.choices.size() > 1;
    view.ports.ports.push_back(std::move(row));
  }
  return view;
}

namespace {

/** 从 SlotCardInfo 读出一张卡；必须有 kind、card、name。 */
std::optional<contracts::MediaSlotCard> parseSlotCard(const nlohmann::json& item) {
  if (!item.is_object()) return std::nullopt;
  contracts::MediaSlotCard card;
  card.kind = stringOf(item, "kind");
  card.card = stringOf(item, "card");
  card.name = stringOf(item, "name");
  if (card.kind.empty() || card.card.empty() || card.name.empty()) return std::nullopt;
  return card;
}

}  // namespace

std::vector<contracts::MediaSlotRow> parseSlotRows(const nlohmann::json& result) {
  std::vector<contracts::MediaSlotRow> slots;
  const auto list = result.is_object() ? result.find("slots") : result.end();
  if (!result.is_object() || list == result.end() || !list->is_array()) return slots;
  for (const auto& item : *list) {
    if (!item.is_object() || !item.contains("slot") || !item["slot"].is_number_integer()) continue;
    contracts::MediaSlotRow slot;
    slot.slot = item["slot"].get<int>();
    slot.acceptsRomCards = boolOf(item, "acceptsRomCards");
    const auto inserted = item.find("card");
    if (inserted != item.end()) slot.card = parseSlotCard(*inserted);
    const auto choices = item.find("choices");
    if (choices != item.end() && choices->is_array()) {
      for (const auto& choice : *choices) {
        if (auto card = parseSlotCard(choice)) slot.choices.push_back(std::move(*card));
      }
    }
    slots.push_back(std::move(slot));
  }
  std::sort(slots.begin(), slots.end(), [](const contracts::MediaSlotRow& a, const contracts::MediaSlotRow& b) { return a.slot < b.slot; });
  return slots;
}

std::string portName(const std::string& port) {
  if (port == "pad1") return tr("手柄口 1");
  if (port == "pad2") return tr("手柄口 2");
  if (port == "parallel") return tr("并口");
  return tr("串口");
}

std::string portDeviceName(const std::string& device) {
  if (device == "joypad") return tr("手柄");
  if (device == "mouse") return tr("鼠标");
  if (device == "printer") return tr("打印机");
  if (device == "pclink") return tr("PC 通讯电缆");
  if (device == "modem") return tr("调制解调器");
  return tr("不接");
}

std::string parseModemStatusText(const nlohmann::json& result) {
  if (!result.is_object() || !result.value("attached", false)) return {};
  const auto line = result.find("line");
  const std::string lineState = line != result.end() && line->is_object() ? stringOf(*line, "state") : std::string();
  if (lineState == "connecting") return tr("正在连接电话线");
  if (lineState == "rejected" || lineState == "disconnected") return tr("电话线未连通");
  if (lineState != "registered") return tr("没有电话线");
  // 线路已连通：通话中显示通话的进展，其余时候是线路的状态
  const std::string state = stringOf(result, "state");
  if (state == "dialing") return tr("拨号中");
  if (state == "ringing") return tr("振铃");
  if (state == "handshaking") return tr("握手中");
  if (state == "connected") return trf("通话中 {rate}", {{"rate", result.value("rate", 0)}});
  return tr("电话线已连接");
}

std::vector<contracts::MediaPortRow> parsePortRows(const nlohmann::json& result) {
  std::vector<contracts::MediaPortRow> ports;
  const auto list = result.is_object() ? result.find("ports") : result.end();
  if (!result.is_object() || list == result.end() || !list->is_array()) return ports;
  for (const auto& item : *list) {
    if (!item.is_object()) continue;
    contracts::MediaPortRow port;
    port.port = stringOf(item, "port");
    port.device = stringOf(item, "device");
    port.occupiedBy = stringOf(item, "occupiedBy");
    if (port.port.empty() || port.device.empty()) continue;
    const auto choices = item.find("choices");
    if (choices != item.end() && choices->is_array()) {
      for (const auto& choice : *choices) {
        if (choice.is_string()) port.choices.push_back({choice.get<std::string>(), {}});
      }
    }
    ports.push_back(std::move(port));
  }
  return ports;
}

bool timelineNeedsRefresh(const std::optional<TapeState>& tape, const std::optional<TimelineState>& timeline) {
  if (!tape || !tape->loaded || tape->physical.attached) return false;
  return !timeline || timeline->serial != tape->serial || timeline->mode == TimelineMode::Analyzing;
}

contracts::MediaTimelineView buildTimelineView(const std::optional<TapeState>& tape, const std::optional<TimelineState>& timeline) {
  contracts::MediaTimelineView view;
  view.available = tapeTimelineAvailable(tape);
  if (!view.available) return view;
  const bool matching = timeline && timeline->serial == tape->serial;
  view.position = tape->position;
  view.duration = tape->duration > 0 ? tape->duration : (matching && timeline->mode == TimelineMode::Ready ? timeline->duration : 0.0);
  view.serial = tape->serial;
  if (matching && timeline->mode == TimelineMode::Ready) {
    view.ready = true;
    view.step = timeline->step;
    view.peaks = timeline->peaks;
    for (const auto& [start, end] : timeline->blanks) view.blanks.push_back({start, end});
  } else if (matching && timeline->mode == TimelineMode::Failed) {
    view.notice = tr("无法分析这盘磁带的声音");
  } else {
    const double progress = matching && timeline->mode == TimelineMode::Analyzing ? std::clamp(timeline->progress, 0.0, 1.0) : 0.0;
    view.notice = trf("分析中 {progress}%", {{"progress", static_cast<int>(std::floor(progress * 100))}});
  }
  return view;
}

}  // namespace ember::win32::logic
