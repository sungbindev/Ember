/*
 * ------------------------------------------------------------------------
 * 名称：media-logic-test.cpp
 * 说明：介质模块逻辑的测试：纯规则（盘片、状态与位置文字，按钮的可用状态，设备面板的内容）、介质模块控制器（初始读取、载入、取出、写保护、磁带的播放与录音、事件、通知、核心重启、断开）与介质模块的登记项（读写灯、软盘名、拖入文件的处理）。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-19
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

#include "logic/media/media-controller.hpp"
#include "logic/media/media-module.hpp"
#include "logic/media/media-rules.hpp"
#include "support/fakes.hpp"

namespace ember::win32 {
namespace {

using contracts::CoreReply;
using nlohmann::json;
using logic::FloppyState;
using logic::PrinterMode;
using logic::TapeMode;
using logic::TapeState;

FloppyState floppy(int drive, bool inserted, const std::string& file = "", bool motor = false, int cylinder = 0) {
  FloppyState state;
  state.drive = drive;
  state.inserted = inserted;
  state.fileName = file;
  state.motor = motor;
  state.cylinder = cylinder;
  return state;
}

json floppyJson(int drive, bool inserted, const std::string& file = "", bool motor = false, int cylinder = 0, bool modified = false, bool protectedDisk = false) {
  json item = {{"drive", drive}, {"inserted", inserted}, {"writeProtected", protectedDisk}, {"modified", modified}, {"size", 0}, {"cylinder", cylinder}, {"motor", motor}, {"faults", json::object()}};
  if (!file.empty()) item["fileName"] = file;
  return item;
}

json tapeJson(bool loaded, const std::string& mode = "stopped", const std::string& file = "", double position = 0, double duration = 0, int serial = 0) {
  json status = {{"loaded", loaded}, {"mode", mode}, {"position", position}, {"duration", duration}, {"stereo", false}, {"serial", serial}};
  if (!file.empty()) status["fileName"] = file;
  return status;
}

json timelineJson(int serial, const std::string& state, double progress = 0, const std::vector<int>& peaks = {}, double duration = 0) {
  return {{"serial", serial}, {"state", state}, {"progress", progress}, {"duration", duration}, {"step", peaks.empty() ? 0.0 : 0.1}, {"peaks", peaks}, {"blanks", json::array()}};
}

TEST(MediaRules, ParsesStatusesAndIgnoresBadShapes) {
  const auto floppies = logic::parseFloppies({{"drives", json::array({floppyJson(1, false), floppyJson(0, true, "a.img", true, 12)})}});
  ASSERT_EQ(floppies.size(), 2U);
  EXPECT_EQ(floppies[0].drive, 0);
  EXPECT_EQ(floppies[0].fileName, "a.img");
  EXPECT_TRUE(floppies[0].motor);
  EXPECT_EQ(floppies[0].cylinder, 12);
  EXPECT_TRUE(logic::parseFloppies(json::object()).empty());
  EXPECT_TRUE(logic::parseFloppies(json::array()).empty());
  EXPECT_FALSE(logic::parseTape(json::object()).has_value());
  const auto tape = logic::parseTape(tapeJson(true, "playing", "a.wav", 5.5, 61));
  ASSERT_TRUE(tape.has_value());
  EXPECT_TRUE(tape->loaded);
  EXPECT_EQ(tape->mode, TapeMode::Playing);
  EXPECT_FALSE(logic::parsePrinter(json::object()).has_value());
  const auto modeOf = [](const json& status) { return logic::parsePrinter({{"status", status}})->mode; };
  EXPECT_EQ(modeOf({{"state", "done"}}), PrinterMode::Done);
  EXPECT_EQ(modeOf({{"state", "printing"}}), PrinterMode::Printing);
  EXPECT_EQ(modeOf({{"state", "waiting"}}), PrinterMode::Waiting);
  EXPECT_EQ(modeOf({{"state", "idle"}}), PrinterMode::Idle);
  EXPECT_EQ(modeOf({{"state", "idle"}, {"attached", false}}), PrinterMode::Detached);
  EXPECT_EQ(modeOf({{"state", "printing"}, {"attached", true}}), PrinterMode::Printing);
  const auto printer = logic::parsePrinter({{"status", {{"state", "waiting"}, {"hasContent", true}, {"pages", 3}, {"lastFile", "p.png"}}}});
  ASSERT_TRUE(printer.has_value());
  EXPECT_TRUE(printer->hasContent);
  EXPECT_EQ(printer->pages, 3);
  EXPECT_EQ(printer->lastFile, "p.png");
}

TEST(MediaRules, FloppyTexts) {
  EXPECT_EQ(logic::driveLabel(0), "A");
  EXPECT_EQ(logic::driveLabel(1), "B");
  EXPECT_EQ(logic::diskText(std::nullopt), "空");
  EXPECT_EQ(logic::diskText(floppy(0, false)), "空");
  EXPECT_EQ(logic::diskText(floppy(0, true, "a.img")), "a.img");
  auto modified = floppy(0, true, "a.img");
  modified.modified = true;
  EXPECT_EQ(logic::diskText(modified), "a.img（有未保存的修改）");
  EXPECT_EQ(logic::floppyStateText(std::nullopt), "无盘片");
  EXPECT_EQ(logic::floppyStateText(floppy(0, false)), "无盘片");
  EXPECT_EQ(logic::floppyStateText(floppy(0, true, "a.img")), "空闲");
  EXPECT_EQ(logic::floppyStateText(floppy(0, true, "a.img", true, 7)), "读写中（磁道 7）");
}

TEST(MediaRules, TapeAndPrinterTexts) {
  EXPECT_EQ(logic::printerStateText(std::nullopt), "空闲");
  EXPECT_EQ(logic::printerStateText(PrinterMode::Printing), "打印中");
  EXPECT_EQ(logic::printerStateText(PrinterMode::Waiting), "停在撕纸位置");
  EXPECT_EQ(logic::printerStateText(PrinterMode::Done), "打印完成");
  EXPECT_EQ(logic::printerStateText(PrinterMode::Detached), "未接");
  EXPECT_EQ(logic::printerTitleText("pins9", PrinterMode::Detached), "打印机：未接");
  EXPECT_EQ(logic::printerTitleText("pins9", PrinterMode::Idle), "打印机：9 针（空闲）");
  EXPECT_EQ(logic::printerTitleText("pins24", PrinterMode::Printing), "打印机：24 针（打印中）");
  EXPECT_EQ(logic::tapeNameText(std::nullopt), "空");
  EXPECT_EQ(logic::tapeStateText(std::nullopt), "无磁带");
  EXPECT_EQ(logic::tapePositionText(std::nullopt), "—");
  const auto noTape = logic::parseTape(tapeJson(false));
  EXPECT_EQ(logic::tapeStateText(noTape), "无磁带");
  EXPECT_EQ(logic::tapePositionText(noTape), "—");
  const auto stopped = logic::parseTape(tapeJson(true, "stopped", "a.wav", 5, 0));
  EXPECT_EQ(logic::tapeNameText(stopped), "a.wav");
  EXPECT_EQ(logic::tapeStateText(stopped), "已停止");
  EXPECT_EQ(logic::tapePositionText(stopped), "0:05");
  EXPECT_EQ(logic::tapeStateText(logic::parseTape(tapeJson(true, "playing", "a.wav"))), "播放中");
  EXPECT_EQ(logic::tapeStateText(logic::parseTape(tapeJson(true, "recording", "a.wav"))), "录音中");
  EXPECT_EQ(logic::tapePositionText(logic::parseTape(tapeJson(true, "playing", "a.wav", 65, 1689))), "1:05 / 28:09");
  EXPECT_EQ(logic::tapePositionText(logic::parseTape(tapeJson(true, "playing", "a.wav", 3725, 7325))), "1:02:05 / 2:02:05");
}

TEST(MediaRules, FloppyButtonsFollowTheDisk) {
  auto none = logic::floppyAvailability(std::nullopt);
  EXPECT_FALSE(none.insert || none.eject || none.writeProtect);
  auto empty = logic::floppyAvailability(floppy(0, false));
  EXPECT_TRUE(empty.insert);
  EXPECT_FALSE(empty.eject || empty.writeProtect);
  auto loaded = logic::floppyAvailability(floppy(0, true, "a.img"));
  EXPECT_TRUE(loaded.insert && loaded.eject && loaded.writeProtect);
}

TEST(MediaRules, TapeButtonsFollowTheTape) {
  auto none = logic::tapeAvailability(std::nullopt);
  EXPECT_FALSE(none.eject || none.play || none.record || none.stop);
  // 没有磁带：播放可点（选磁带），录音可点（选保存文件），不要求主机通电
  auto empty = logic::tapeAvailability(logic::parseTape(tapeJson(false)));
  EXPECT_TRUE(empty.play && empty.record);
  EXPECT_FALSE(empty.eject || empty.stop);
  // 有磁带且停止：取出、播放、录音都可点
  auto loaded = logic::tapeAvailability(logic::parseTape(tapeJson(true, "stopped", "a.wav")));
  EXPECT_TRUE(loaded.eject && loaded.play && loaded.record);
  EXPECT_FALSE(loaded.stop);
  // 播放或录音中只有停止与取出
  auto playing = logic::tapeAvailability(logic::parseTape(tapeJson(true, "playing", "a.wav")));
  EXPECT_TRUE(playing.stop && playing.eject);
  EXPECT_FALSE(playing.play || playing.record);
}

json physicalTapeJson(bool attached, const std::string& input, const std::string& output, bool inputConnected = true, bool outputConnected = true, bool recording = false, double recordedSeconds = 0) {
  json status = tapeJson(attached, attached ? "playing" : "stopped", attached ? "线路输入" : "");
  json physical = {{"attached", attached}, {"inputConnected", inputConnected}, {"outputConnected", outputConnected}, {"recording", recording}, {"recordedSeconds", recordedSeconds}};
  if (!input.empty()) physical["inputName"] = input;
  if (!output.empty()) physical["outputName"] = output;
  status["physical"] = physical;
  return status;
}

TEST(MediaRules, AVirtualDeckHasNoPhysicalState) {
  const auto tape = logic::parseTape(tapeJson(true, "stopped", "a.wav"));
  ASSERT_TRUE(tape.has_value());
  EXPECT_FALSE(tape->physical.attached);
  const auto view = logic::buildMediaView({}, tape, {});
  EXPECT_TRUE(view.tape.physicalTip.empty());
  EXPECT_EQ(view.tape.disk, "a.wav");
}

TEST(MediaRules, ParsesThePhysicalStateOfTheDeck) {
  const auto tape = logic::parseTape(physicalTapeJson(true, "线路输入 (USB 声卡)", "", true, false));
  ASSERT_TRUE(tape.has_value());
  EXPECT_TRUE(tape->physical.attached);
  EXPECT_EQ(tape->physical.inputName, "线路输入 (USB 声卡)");
  EXPECT_FALSE(tape->physical.outputName.has_value());
  EXPECT_TRUE(tape->physical.inputConnected);
  EXPECT_FALSE(tape->physical.outputConnected);
}

TEST(MediaRules, APhysicalDeckShowsTheDevicesAndOnlyRecordingIsAvailable) {
  const auto both = logic::parseTape(physicalTapeJson(true, "麦克风", "扬声器"));
  const auto view = logic::buildMediaView({}, both, {});
  EXPECT_EQ(view.tape.disk, "已接入物理设备：输入 麦克风，输出 扬声器");
  EXPECT_EQ(view.tape.position, "—");
  EXPECT_EQ(view.tape.state, "物理设备");
  EXPECT_FALSE(view.tape.canPlay || view.tape.canStop || view.tape.canEject) << "载入、取出、播放不可用，没在录时也没有停止";
  EXPECT_TRUE(view.tape.canRecord) << "声音输入已打开时可以录音";
  EXPECT_FALSE(view.tape.canOpenTimeline);
  EXPECT_NE(view.tape.physicalTip.find("点录音可以把声音输入保存成 WAV"), std::string::npos);
  EXPECT_FALSE(logic::buildTimelineView(both, std::nullopt).available);
  EXPECT_FALSE(logic::timelineNeedsRefresh(both, std::nullopt)) << "物理接入时没有时间轴";
}

TEST(MediaRules, APhysicalDeckWhoseInputIsNotOpenCannotRecord) {
  json status = physicalTapeJson(true, "麦克风", "", false);
  status["loaded"] = false;
  const auto view = logic::buildMediaView({}, logic::parseTape(status), {});
  EXPECT_FALSE(view.tape.canRecord) << "声音输入没有打开时不能录";
  EXPECT_FALSE(view.tape.canStop);
}

TEST(MediaRules, ARecordingPhysicalDeckShowsTheRecordedTimeAndOnlyStopIsAvailable) {
  const auto tape = logic::parseTape(physicalTapeJson(true, "麦克风", "", true, false, true, 75.4));
  ASSERT_TRUE(tape.has_value());
  EXPECT_TRUE(tape->physical.recording);
  EXPECT_DOUBLE_EQ(tape->physical.recordedSeconds, 75.4);
  const auto view = logic::buildMediaView({}, tape, {});
  EXPECT_EQ(view.tape.state, "录音中");
  EXPECT_EQ(view.tape.position, "1:15");
  EXPECT_FALSE(view.tape.canRecord);
  EXPECT_TRUE(view.tape.canStop);
  EXPECT_FALSE(view.tape.canPlay || view.tape.canEject);
}

TEST(MediaRules, APhysicalDeckMarksDevicesThatAreNotConnectedAndSidesThatAreNotUsed) {
  EXPECT_EQ(logic::tapeNameText(logic::parseTape(physicalTapeJson(true, "麦克风", "", true, false))), "已接入物理设备：输入 麦克风，输出 不接");
  EXPECT_EQ(logic::tapeNameText(logic::parseTape(physicalTapeJson(true, "", "扬声器"))), "已接入物理设备：输入 不接，输出 扬声器");
  EXPECT_EQ(logic::tapeNameText(logic::parseTape(physicalTapeJson(true, "麦克风", "扬声器", false, false))), "已接入物理设备：输入 麦克风（未连接），输出 扬声器（未连接）");
}

TEST(MediaRules, ParsesTheTimelineAndTheTapeSerial) {
  EXPECT_EQ(logic::parseTape(tapeJson(true, "stopped", "a.wav", 0, 0, 7))->serial, 7);
  EXPECT_FALSE(logic::parseTimeline(json::object()).has_value());
  EXPECT_FALSE(logic::parseTimeline({{"timeline", json::object()}}).has_value());
  json timeline = timelineJson(4, "ready", 1, {0, 50, 100}, 12.5);
  timeline["peaks"] = json::array({0, 50, 100, 250});
  timeline["blanks"] = json::array({json{{"start", 1.0}, {"end", 2.5}}});
  const auto parsed = logic::parseTimeline({{"timeline", timeline}});
  ASSERT_TRUE(parsed.has_value());
  EXPECT_EQ(parsed->serial, 4);
  EXPECT_EQ(parsed->mode, logic::TimelineMode::Ready);
  EXPECT_DOUBLE_EQ(parsed->duration, 12.5);
  EXPECT_EQ(parsed->peaks, (std::vector<std::uint8_t>{0, 50, 100, 100})) << "超过 100 的值按 100";
  ASSERT_EQ(parsed->blanks.size(), 1U);
  EXPECT_DOUBLE_EQ(parsed->blanks[0].second, 2.5);
  EXPECT_EQ(logic::parseTimeline({{"timeline", timelineJson(1, "analyzing", 0.5)}})->mode, logic::TimelineMode::Analyzing);
  EXPECT_EQ(logic::parseTimeline({{"timeline", timelineJson(1, "failed")}})->mode, logic::TimelineMode::Failed);
  EXPECT_EQ(logic::parseTimeline({{"timeline", timelineJson(1, "none")}})->mode, logic::TimelineMode::None);
}

TEST(MediaRules, TheTimelineViewDependsOnTheTapeAndTheAnalysis) {
  const auto stopped = logic::parseTape(tapeJson(true, "stopped", "a.wav", 3, 100, 2));
  EXPECT_FALSE(logic::buildTimelineView(std::nullopt, std::nullopt).available);
  EXPECT_FALSE(logic::buildTimelineView(logic::parseTape(tapeJson(false)), std::nullopt).available) << "没有磁带";
  EXPECT_FALSE(logic::buildTimelineView(logic::parseTape(tapeJson(true, "recording", "a.wav", 3, 0, 2)), std::nullopt).available) << "录音时不能定位";
  EXPECT_TRUE(logic::buildTimelineView(logic::parseTape(tapeJson(true, "playing", "a.wav", 3, 100, 2)), std::nullopt).available);
  EXPECT_TRUE(logic::buildMediaView({}, stopped, {}).tape.canOpenTimeline);
  EXPECT_FALSE(logic::buildMediaView({}, logic::parseTape(tapeJson(true, "recording", "a.wav")), {}).tape.canOpenTimeline);

  // 还没读到、读到的是上一盘的：按“分析中 0%”
  auto view = logic::buildTimelineView(stopped, std::nullopt);
  EXPECT_EQ(view.notice, "分析中 0%");
  EXPECT_FALSE(view.ready);
  EXPECT_DOUBLE_EQ(view.duration, 100);
  EXPECT_DOUBLE_EQ(view.position, 3);
  EXPECT_EQ(logic::buildTimelineView(stopped, logic::parseTimeline({{"timeline", timelineJson(1, "ready", 1, {10, 20}, 5)}})).notice, "分析中 0%");
  // 分析中带进度
  EXPECT_EQ(logic::buildTimelineView(stopped, logic::parseTimeline({{"timeline", timelineJson(2, "analyzing", 0.456)}})).notice, "分析中 45%");
  // 分析完成：给出包络，没有说明
  view = logic::buildTimelineView(stopped, logic::parseTimeline({{"timeline", timelineJson(2, "ready", 1, {10, 20}, 5)}}));
  EXPECT_TRUE(view.ready);
  EXPECT_TRUE(view.notice.empty());
  EXPECT_EQ(view.peaks, (std::vector<std::uint8_t>{10, 20}));
  EXPECT_EQ(view.serial, 2);
  EXPECT_EQ(logic::buildTimelineView(stopped, logic::parseTimeline({{"timeline", timelineJson(2, "failed")}})).notice, "无法分析这盘磁带的声音");
  // 磁带机不知道总时长时取分析出的
  const auto unknown = logic::parseTape(tapeJson(true, "stopped", "a.wav", 0, 0, 2));
  EXPECT_DOUBLE_EQ(logic::buildTimelineView(unknown, logic::parseTimeline({{"timeline", timelineJson(2, "ready", 1, {10}, 12.5)}})).duration, 12.5);
}

TEST(MediaRules, TheTimelineIsReadAgainOnlyWhenItIsMissingStaleOrStillBeingAnalyzed) {
  const auto loaded = logic::parseTape(tapeJson(true, "stopped", "a.wav", 0, 10, 2));
  const auto timelineOf = [](int serial, const char* state) { return logic::parseTimeline({{"timeline", timelineJson(serial, state)}}); };
  EXPECT_FALSE(logic::timelineNeedsRefresh(std::nullopt, std::nullopt));
  EXPECT_FALSE(logic::timelineNeedsRefresh(logic::parseTape(tapeJson(false)), std::nullopt)) << "没有磁带不读";
  EXPECT_TRUE(logic::timelineNeedsRefresh(loaded, std::nullopt));
  EXPECT_TRUE(logic::timelineNeedsRefresh(loaded, timelineOf(1, "ready"))) << "读到的是上一盘的";
  EXPECT_TRUE(logic::timelineNeedsRefresh(loaded, timelineOf(2, "analyzing"))) << "还在分析，要更新进度";
  EXPECT_FALSE(logic::timelineNeedsRefresh(loaded, timelineOf(2, "ready")));
  EXPECT_FALSE(logic::timelineNeedsRefresh(loaded, timelineOf(2, "failed")));
}

TEST(MediaRules, ViewListsTheTapeAndOnlyTheDrivesTheMachineHas) {
  const auto unknown = logic::buildMediaView({}, std::nullopt, {});
  EXPECT_TRUE(unknown.floppies.empty()) << "还不知道机型时不列软驱";
  EXPECT_EQ(unknown.tape.disk, "空") << "磁带机一直列出";
  contracts::MediaExpansionRow both;
  both.firstFloppy = true;
  both.secondFloppy = true;
  const auto empty = logic::buildMediaView({}, std::nullopt, {}, both);
  ASSERT_EQ(empty.floppies.size(), 2U);
  EXPECT_EQ(empty.floppies[0].label, "软驱 A");
  EXPECT_EQ(empty.floppies[1].label, "软驱 B");
  EXPECT_EQ(empty.floppies[0].disk, "空");
  EXPECT_FALSE(empty.floppies[0].canInsert) << "状态还没读到时按钮置灰";
  EXPECT_FALSE(empty.floppies[1].canInsert);
  auto locked = floppy(0, true, "a.img");
  locked.writeProtected = true;
  const auto view = logic::buildMediaView({locked}, logic::parseTape(tapeJson(true, "stopped", "t.wav", 3, 10)), {}, both);
  EXPECT_TRUE(view.floppies[0].writeProtected);
  EXPECT_TRUE(view.floppies[0].canEject);
  EXPECT_EQ(view.tape.position, "0:03 / 0:10");
}

TEST(MediaRules, DriveBIsHiddenOnAMachineWithoutIt) {
  contracts::MediaExpansionRow withoutB;
  withoutB.firstFloppy = true;
  const auto view = logic::buildMediaView({floppy(0, true, "a.img"), floppy(1, true, "b.img")}, std::nullopt, {}, withoutB);
  ASSERT_EQ(view.floppies.size(), 1U) << "软驱 B 整行不显示";
  EXPECT_EQ(view.floppies[0].drive, 0);
  EXPECT_TRUE(view.floppies[0].canInsert);
  contracts::MediaExpansionRow both;
  both.firstFloppy = true;
  both.secondFloppy = true;
  const auto supported = logic::buildMediaView({floppy(0, false), floppy(1, false)}, std::nullopt, {}, both);
  ASSERT_EQ(supported.floppies.size(), 2U);
  EXPECT_TRUE(supported.floppies[1].canInsert);
  EXPECT_EQ(supported.floppies[1].state, "无盘片");
}

TEST(MediaRules, DrivesAreHiddenOnAMachineWithoutFloppy) {
  const contracts::MediaExpansionRow noFloppy;
  const auto view = logic::buildMediaView({floppy(0, true, "a.img"), floppy(1, true, "b.img")}, std::nullopt, {}, noFloppy);
  EXPECT_TRUE(view.floppies.empty()) << "没有软驱的机型两行都不显示，盘片留在驱动器里";
  EXPECT_FALSE(view.tape.disk.empty()) << "磁带机不受影响";
  contracts::MediaExpansionRow both;
  both.firstFloppy = true;
  both.secondFloppy = true;
  const auto supported = logic::buildMediaView({floppy(0, false)}, std::nullopt, {}, both);
  ASSERT_EQ(supported.floppies.size(), 2U);
  EXPECT_TRUE(supported.floppies[0].canInsert);
  EXPECT_EQ(supported.floppies[0].state, "无盘片");
}

TEST(MediaRules, ThePrinterViewShowsTheChoicesTheStateAndWhetherThePaperCanBeEjected) {
  const auto detached = logic::buildPrinterView("pins9", "wide", "png", logic::PrinterState{PrinterMode::Detached});
  EXPECT_EQ(detached.state, "未接");
  EXPECT_TRUE(detached.wide);
  EXPECT_FALSE(detached.canChooseWide) << "只有 24 针打印机认宽行纸";
  EXPECT_FALSE(detached.canEject);
  EXPECT_EQ(detached.pages, "还没有输出");
  EXPECT_EQ(detached.lastFile, "最近一页：—");
  EXPECT_EQ(logic::buildPrinterView("pins9", "narrow", "png", std::nullopt).state, "空闲") << "还没读到状态";
  logic::PrinterState waiting{PrinterMode::Waiting, true, 2, "p.png"};
  const auto view = logic::buildPrinterView("pins24", "narrow", "pdf", waiting);
  EXPECT_EQ(view.model, "pins24");
  EXPECT_EQ(view.format, "pdf");
  EXPECT_FALSE(view.wide);
  EXPECT_TRUE(view.canChooseWide);
  EXPECT_EQ(view.state, "停在撕纸位置");
  EXPECT_EQ(view.pages, "已输出 2 页");
  EXPECT_EQ(view.lastFile, "最近一页：p.png");
  EXPECT_TRUE(view.canEject) << "纸上有内容时可以退纸";
}

/** 带假核心的介质模块控制器。 */
struct MediaFixture {
  test::FakeCoreGateway core;
  test::FakeBroker broker{core};
  test::FakeShellApi shell;
  test::FakeShellState state;
  logic::MediaController controller{broker, core, state};
  std::function<void()> detach;
  std::function<void()> unsubscribe;
  int changes{0};

  MediaFixture() {
    reply("media.floppyStatus", {{"drives", json::array({floppyJson(0, true, "a.img")})}});
    reply("media.printerStatus", {{"status", {{"state", "idle"}, {"hasContent", false}, {"pages", 0}}}});
    reply("media.tapeStatus", {{"status", tapeJson(false)}});
    reply("runtime.status", {{"machine", "fc"}});
    reply("machines.list", {{"machines", json::array({json{{"id", "fc"}, {"firstFloppy", true}, {"secondFloppy", false}}})}});
    reply("machines.listPorts", {{"ports", json::array()}});
    reply("machines.listSlots", {{"slots", json::array()}});
    unsubscribe = controller.subscribe([this] { ++changes; });
  }

  void attach() { detach = controller.attach(shell); }
  void reply(const std::string& name, const json& result) {
    core.replies[name] = [result](const json&) { return CoreReply::success(result); };
  }
  void fail(const std::string& name, const std::string& message) {
    core.replies[name] = [message](const json&) { return CoreReply::failure("x.failed", message); };
  }
  [[nodiscard]] int count(const std::string& name) const {
    int total = 0;
    for (const auto& call : core.calls) total += call.name == name ? 1 : 0;
    return total;
  }
  [[nodiscard]] const test::FakeCoreGateway::Call* last(const std::string& name) const {
    for (auto it = core.calls.rbegin(); it != core.calls.rend(); ++it) {
      if (it->name == name) return &*it;
    }
    return nullptr;
  }
};

TEST(MediaController, ReadsFloppiesPrinterAndTapeWhenAttached) {
  MediaFixture f;
  EXPECT_TRUE(f.controller.view().floppies.empty()) << "还不知道机型时不列软驱";
  f.attach();
  ASSERT_EQ(f.controller.floppies().size(), 1U);
  EXPECT_EQ(f.controller.view().floppies[0].disk, "a.img");
  EXPECT_TRUE(f.controller.view().floppies[0].canEject);
  EXPECT_TRUE(f.controller.tape().has_value());
  EXPECT_GE(f.changes, 1);
  EXPECT_GE(f.shell.refreshes, 1);
}

TEST(MediaController, FloppyOperationsSendTheirRequestsAndRefresh) {
  MediaFixture f;
  f.attach();
  const int before = f.count("media.floppyStatus");
  f.controller.insertFloppy(0);
  ASSERT_NE(f.last("media.openFloppy"), nullptr);
  EXPECT_EQ(f.last("media.openFloppy")->params, (json{{"drive", 0}}));
  f.controller.insertDroppedFloppy(0, 7);
  EXPECT_EQ(f.last("media.openFloppy")->params, (json{{"drive", 0}, {"droppedId", 7}}));
  f.controller.ejectFloppy(0);
  EXPECT_EQ(f.last("media.floppyEject")->params, (json{{"drive", 0}}));
  f.controller.setWriteProtected(0, true);
  EXPECT_EQ(f.last("media.floppyWriteProtect")->params, (json{{"drive", 0}, {"writeProtected", true}}));
  EXPECT_EQ(f.count("media.floppyStatus"), before + 4);
}

TEST(MediaController, FailedOperationsAreReportedByNotification) {
  MediaFixture f;
  f.attach();
  f.fail("media.openFloppy", "文件无效");
  f.controller.insertFloppy(0);
  ASSERT_EQ(f.shell.notices.size(), 1U);
  EXPECT_EQ(f.shell.notices[0].first, "载入软盘镜像失败：文件无效");
  EXPECT_EQ(f.shell.notices[0].second, contracts::NotificationLevel::Error);
  f.fail("media.floppyEject", "写回失败");
  f.controller.ejectFloppy(0);
  EXPECT_EQ(f.shell.notices.back().first, "取出软盘失败：写回失败");
}

TEST(MediaController, ChoosingAPrinterSavesItAndTellsTheCore) {
  MediaFixture f;
  f.attach();
  EXPECT_EQ(f.controller.printerModel(), "pins9");
  f.controller.setPrinterModel("pins24");
  EXPECT_EQ(f.state.get().layout.printerModel, "pins24") << "保存到界面状态，下次启动沿用";
  ASSERT_NE(f.last("media.printerSetModel"), nullptr);
  EXPECT_EQ(f.last("media.printerSetModel")->params, (json{{"model", "pins24"}}));
}

TEST(MediaController, TheSavedPrinterIsSentWhenTheCoreStartsRunning) {
  MediaFixture f;
  shared::ShellLayout layout = f.state.get().layout;
  layout.printerModel = "pins9";
  layout.printerPaper = "wide";
  layout.printerFormat = "pdf";
  f.state.updateLayout(layout);
  f.attach();
  f.core.setState(contracts::CoreState::Running);
  ASSERT_NE(f.last("media.printerSetModel"), nullptr);
  EXPECT_EQ(f.last("media.printerSetModel")->params, (json{{"model", "pins9"}}));
  ASSERT_NE(f.last("media.printerSetPaper"), nullptr);
  EXPECT_EQ(f.last("media.printerSetPaper")->params, (json{{"paper", "wide"}}));
  ASSERT_NE(f.last("media.printerSetFormat"), nullptr);
  EXPECT_EQ(f.last("media.printerSetFormat")->params, (json{{"format", "pdf"}}));
}

TEST(MediaController, ChoosingTheOutputFormatSavesItAndTellsTheCore) {
  MediaFixture f;
  f.attach();
  EXPECT_EQ(f.controller.printerFormat(), "png");
  f.controller.setPrinterFormat("pdf");
  EXPECT_EQ(f.state.get().layout.printerFormat, "pdf") << "保存到界面状态，下次启动沿用";
  ASSERT_NE(f.last("media.printerSetFormat"), nullptr);
  EXPECT_EQ(f.last("media.printerSetFormat")->params, (json{{"format", "pdf"}}));
  EXPECT_EQ(f.controller.view().printer.format, "pdf");
  const int before = f.count("media.printerSetFormat");
  f.controller.setPrinterFormat("pdf");
  EXPECT_EQ(f.count("media.printerSetFormat"), before) << "选同一项不重发";
}

TEST(MediaController, ChoosingWidePaperSavesItAndTellsTheCore) {
  MediaFixture f;
  f.attach();
  f.controller.setPrinterWide(true);
  EXPECT_EQ(f.state.get().layout.printerPaper, "wide") << "保存到界面状态，下次启动沿用";
  ASSERT_NE(f.last("media.printerSetPaper"), nullptr);
  EXPECT_EQ(f.last("media.printerSetPaper")->params, (json{{"paper", "wide"}}));
  EXPECT_TRUE(f.controller.view().printer.wide);
}

TEST(MediaController, EjectingThePaperFlushesThePrinter) {
  MediaFixture f;
  f.attach();
  f.controller.ejectPaper();
  EXPECT_EQ(f.count("media.printerFlush"), 1);
  f.fail("media.printerFlush", "没有内容");
  f.controller.ejectPaper();
  EXPECT_EQ(f.shell.notices.back().first, "退纸失败：没有内容");
}

TEST(MediaController, OnlyANewPrintedPageIsAnnounced) {
  MediaFixture f;
  f.attach();
  f.core.emitEvent("media.printed", {{"fileName", "p.png"}, {"page", 1}, {"updated", false}});
  ASSERT_EQ(f.shell.notices.size(), 1U);
  f.core.emitEvent("media.printed", {{"fileName", "p.png"}, {"page", 1}, {"updated", true}});
  EXPECT_EQ(f.shell.notices.size(), 1U) << "同一页再次输出不再通知";
}

TEST(MediaController, TapeOperationsSendTheirRequests) {
  MediaFixture f;
  f.reply("media.tapeStatus", {{"status", tapeJson(true, "stopped", "a.wav")}});
  f.attach();
  f.controller.playTape();
  EXPECT_EQ(f.count("media.tapePlay"), 1);
  EXPECT_EQ(f.count("media.openTape"), 0);
  f.controller.stopTape();
  EXPECT_EQ(f.count("media.tapeStop"), 1);
  f.controller.ejectTape();
  EXPECT_EQ(f.count("media.tapeEject"), 1);
  f.controller.recordTape();
  EXPECT_EQ(f.count("media.openTapeRecording"), 1);
  f.controller.loadDroppedTape(9);
  EXPECT_EQ(f.last("media.openTape")->params, (json{{"droppedId", 9}}));
}

TEST(MediaController, ReadsTheTimelineOfTheLoadedTapeAndFollowsTheAnalysisToTheEnd) {
  MediaFixture f;
  f.reply("media.tapeStatus", {{"status", tapeJson(true, "stopped", "a.wav", 0, 10, 5)}});
  f.reply("media.tapeTimeline", {{"timeline", timelineJson(5, "analyzing", 0.4)}});
  f.attach();
  EXPECT_EQ(f.count("media.tapeTimeline"), 1) << "读到磁带后读一次时间轴";
  auto view = f.controller.timelineView();
  EXPECT_TRUE(view.available);
  EXPECT_EQ(view.notice, "分析中 40%");
  EXPECT_TRUE(view.ready == false);

  // 分析中时每次读磁带状态都继续读时间轴（磁带状态本身没有变化）
  f.controller.refresh();
  EXPECT_EQ(f.count("media.tapeTimeline"), 2);
  f.reply("media.tapeTimeline", {{"timeline", timelineJson(5, "ready", 1, {10, 20, 30}, 10)}});
  f.core.emitEvent("media.tapeAnalyzed", {{"serial", 5}});
  EXPECT_EQ(f.count("media.tapeTimeline"), 3) << "核心发 media.tapeAnalyzed 时立即读取";
  view = f.controller.timelineView();
  EXPECT_TRUE(view.ready);
  EXPECT_EQ(view.peaks.size(), 3U);
  EXPECT_TRUE(view.notice.empty());

  // 分析完成后不再重复读取
  f.controller.refresh();
  EXPECT_EQ(f.count("media.tapeTimeline"), 3);

  // 换了一盘磁带（序号变了）：重新读，旧的包络不再使用
  f.reply("media.tapeStatus", {{"status", tapeJson(true, "stopped", "b.wav", 0, 20, 6)}});
  f.reply("media.tapeTimeline", {{"timeline", timelineJson(6, "analyzing", 0.1)}});
  f.controller.refresh();
  EXPECT_EQ(f.count("media.tapeTimeline"), 4);
  view = f.controller.timelineView();
  EXPECT_FALSE(view.ready);
  EXPECT_EQ(view.serial, 6);
  EXPECT_EQ(view.notice, "分析中 10%");

  // 取出磁带：时间轴作废，弹层不可用
  f.reply("media.tapeStatus", {{"status", tapeJson(false, "stopped", "", 0, 0, 7)}});
  f.controller.refresh();
  EXPECT_FALSE(f.controller.timelineView().available);
}

TEST(MediaController, SeekingTheTapeSendsThePositionAndRefreshes) {
  MediaFixture f;
  f.attach();
  const int before = f.count("media.tapeStatus");
  f.controller.seekTape(12.5);
  ASSERT_NE(f.last("media.tapeSeek"), nullptr);
  EXPECT_EQ(f.last("media.tapeSeek")->params, (json{{"position", 12.5}}));
  EXPECT_EQ(f.count("media.tapeStatus"), before + 1);
  f.fail("media.tapeSeek", "磁带机正在录音，不能定位");
  f.controller.seekTape(1);
  EXPECT_EQ(f.shell.notices.back().first, "磁带定位失败：磁带机正在录音，不能定位");
}

TEST(MediaController, PlayWithoutATapePicksOneAndPlaysIt) {
  MediaFixture f;
  f.attach();
  // 选定后立即播放，不要求主机通电
  f.reply("media.openTape", {{"canceled", false}, {"status", tapeJson(true, "stopped", "a.wav")}});
  f.controller.playTape();
  EXPECT_EQ(f.count("media.openTape"), 1);
  EXPECT_EQ(f.count("media.tapePlay"), 1);
  f.controller.playTape();
  EXPECT_EQ(f.count("media.tapePlay"), 2);
  // 用户取消：什么都不发生
  f.reply("media.openTape", {{"canceled", true}});
  f.controller.playTape();
  EXPECT_EQ(f.count("media.tapePlay"), 2);
  EXPECT_TRUE(f.shell.notices.empty());
  // 选磁带失败：通知
  f.fail("media.openTape", "无法解码");
  f.controller.playTape();
  EXPECT_EQ(f.shell.notices.back().first, "播放磁带失败：无法解码");
}

TEST(MediaController, EventsRefreshStateAndNotify) {
  MediaFixture f;
  f.attach();
  const int floppyReads = f.count("media.floppyStatus");
  f.core.emitEvent("media.changed", {{"device", "floppy"}, {"drive", 0}});
  f.core.emitEvent("runtime.stateChanged", json::object());
  f.core.emitEvent("machines.changed", json::object());
  EXPECT_EQ(f.count("media.floppyStatus"), floppyReads + 3);
  f.core.emitEvent("runtime.stateChanged", {{"reason", "run"}});
  f.core.emitEvent("runtime.stateChanged", {{"reason", "runEnded"}});
  EXPECT_EQ(f.count("media.floppyStatus"), floppyReads + 3) << "授权运行的开始与结束不重读介质";
  f.core.emitEvent("devices.attachmentsChanged", {{"tape", {{"source", "physical"}}}});
  EXPECT_EQ(f.count("media.floppyStatus"), floppyReads + 4) << "设备接入设置变了，磁带机一行要重新读取";
  f.core.emitEvent("media.printed", {{"fileName", "p1.png"}, {"page", 3}});
  ASSERT_EQ(f.shell.notices.size(), 1U);
  EXPECT_EQ(f.shell.notices[0].first, "打印机输出了第 3 页：p1.png");
  EXPECT_EQ(f.shell.notices[0].second, contracts::NotificationLevel::Info);
  f.core.emitEvent("media.printFailed", {{"message", "目录无法写入"}});
  EXPECT_EQ(f.shell.notices.back().first, "打印机输出失败：目录无法写入");
  f.core.emitEvent("media.floppySaveFailed", {{"drive", 0}, {"message", "文件被占用"}});
  EXPECT_EQ(f.shell.notices.back().first, "自动保存软盘镜像失败：文件被占用");
  // 事件数据格式不对时不通知
  const auto notices = f.shell.notices.size();
  f.core.emitEvent("media.printed", {{"page", 3}});
  EXPECT_EQ(f.shell.notices.size(), notices);
}

TEST(MediaController, RefreshWithoutChangeDoesNotNotify) {
  MediaFixture f;
  f.attach();
  const int changes = f.changes;
  const int refreshes = f.shell.refreshes;
  f.controller.refresh();
  EXPECT_EQ(f.changes, changes);
  EXPECT_EQ(f.shell.refreshes, refreshes);
  f.reply("media.floppyStatus", {{"drives", json::array({floppyJson(0, true, "a.img", true, 5)})}});
  f.controller.refresh();
  EXPECT_EQ(f.changes, changes + 1);
}

json slotCardJson(const std::string& kind, const std::string& card, const std::string& name) { return json{{"kind", kind}, {"card", card}, {"name", name}}; }

/** 一个槽的 machines.listSlots 项：card 为空时是空槽。 */
json slotJson(int slot, const json& card, const json& choices, bool acceptsRomCards) {
  json item{{"slot", slot}, {"acceptsRomCards", acceptsRomCards}, {"choices", choices}};
  if (!card.is_null()) item["card"] = card;
  return item;
}

TEST(MediaRules, SlotLabelsUseTheCoreNameWhenGiven) {
  auto chip = slotJson(1, json(), json::array(), true);
  chip["label"] = "扩展芯片";
  const auto slots = logic::parseSlotRows({{"slots", json::array({chip, slotJson(2, json(), json::array(), false)})}});
  ASSERT_EQ(slots.size(), 2U);
  EXPECT_EQ(slots[0].name, "扩展芯片");
  EXPECT_TRUE(slots[1].name.empty());
  contracts::MediaExpansionRow expansion;
  expansion.slots = slots;
  const auto view = logic::buildMediaView({}, std::nullopt, {}, expansion);
  EXPECT_EQ(view.expansion.slots[0].label, "扩展芯片") << "裕兴的槽显示核心给的名字";
  EXPECT_EQ(view.expansion.slots[0].cardText, "空");
  EXPECT_EQ(view.expansion.slots[1].label, "槽 2") << "没有名字的槽仍显示槽号";
}

TEST(MediaController, ExpansionSlotFollowsTheRememberedMachineBeforePowerOn) {
  MediaFixture f;
  f.state.state.layout.selectedMachine = "cec1";
  f.reply("runtime.status", json::object());
  f.reply("machines.list", {{"machines", json::array({json{{"id", "fc"}, {"secondFloppy", false}}, json{{"id", "cec1"}, {"secondFloppy", true}}})}});
  f.reply("machines.listSlots", {{"slots", json::array({slotJson(1, slotCardJson("builtin", "z80", "Z80 卡"), json::array({slotCardJson("builtin", "printer", "打印机接口卡"), slotCardJson("builtin", "z80", "Z80 卡")}), false)})}});
  f.attach();
  const auto expansion = f.controller.view().expansion;
  ASSERT_EQ(expansion.slots.size(), 1U);
  EXPECT_EQ(expansion.slots[0].slot, 1);
  EXPECT_EQ(expansion.slots[0].label, "槽 1");
  EXPECT_EQ(expansion.slots[0].cardText, "Z80 卡");
  EXPECT_EQ(expansion.slots[0].choices.size(), 2U);
  EXPECT_FALSE(expansion.slots[0].acceptsRomCards);
  EXPECT_TRUE(expansion.secondFloppy);
  ASSERT_EQ(f.controller.view().floppies.size(), 2U);
  // 开机后以主机的型号为准
  f.reply("runtime.status", {{"machine", "fc"}});
  f.reply("machines.listSlots", {{"slots", json::array()}});
  f.controller.refresh();
  EXPECT_TRUE(f.controller.view().expansion.slots.empty()) << "fc 没有扩展槽，整行不显示";
  ASSERT_EQ(f.controller.view().floppies.size(), 1U) << "软驱 B 跟着机型的 secondFloppy，不支持时整行不显示";
  EXPECT_EQ(f.controller.view().floppies[0].drive, 0);
}

/** 一个端口的 machines.listPorts 项。 */
json portJson(const std::string& port, const std::string& device, const json& choices, const std::string& occupiedBy = "") {
  json item{{"port", port}, {"device", device}, {"choices", choices}};
  if (!occupiedBy.empty()) item["occupiedBy"] = occupiedBy;
  return item;
}

TEST(MediaRules, ThePortRowListsOnlyThePortsTheMachineHasAndMarksOccupiedOnes) {
  const auto ports = logic::parsePortRows({{"ports", json::array({portJson("pad1", "joypad", json::array({"joypad"})), portJson("pad2", "none", json::array({"joypad", "mouse"}), "parallel"), portJson("parallel", "printer", json::array({"printer", "none"}))})}});
  ASSERT_EQ(ports.size(), 3U);
  const auto view = logic::buildMediaView({}, std::nullopt, {}, {}, ports);
  ASSERT_EQ(view.ports.ports.size(), 3U) << "机型没有的端口不列出";
  EXPECT_EQ(view.ports.ports[0].label, "手柄口 1");
  EXPECT_EQ(view.ports.ports[0].deviceText, "手柄");
  EXPECT_FALSE(view.ports.ports[0].canChange) << "只能接手柄";
  EXPECT_EQ(view.ports.ports[1].deviceText, "被并口占用");
  EXPECT_FALSE(view.ports.ports[1].canChange);
  EXPECT_EQ(view.ports.ports[2].deviceText, "打印机");
  EXPECT_TRUE(view.ports.ports[2].canChange);
  EXPECT_EQ(view.ports.ports[2].choices[1].name, "不接");
  EXPECT_TRUE(logic::buildMediaView({}, std::nullopt, {}).ports.ports.empty()) << "还没有机型时不列端口";
}

TEST(MediaRules, TheModemStatusTextFollowsTheLineAndTheCallAndIsEmptyWhenNoModemIsAttached) {
  const auto status = [](const char* line, const char* state = "onHook", int rate = 0) {
    return json{{"attached", true}, {"state", state}, {"rate", rate}, {"line", {{"state", line}}}};
  };
  EXPECT_EQ(logic::parseModemStatusText(status("stopped")), "没有电话线");
  EXPECT_EQ(logic::parseModemStatusText(status("connecting")), "正在连接电话线");
  EXPECT_EQ(logic::parseModemStatusText(status("rejected")), "电话线未连通");
  EXPECT_EQ(logic::parseModemStatusText(status("disconnected")), "电话线未连通");
  EXPECT_EQ(logic::parseModemStatusText(status("registered")), "电话线已连接");
  EXPECT_EQ(logic::parseModemStatusText(status("registered", "dialing")), "拨号中");
  EXPECT_EQ(logic::parseModemStatusText(status("registered", "ringing")), "振铃");
  EXPECT_EQ(logic::parseModemStatusText(status("registered", "handshaking")), "握手中");
  EXPECT_EQ(logic::parseModemStatusText(status("registered", "connected", 2400)), "通话中 2400");
  EXPECT_TRUE(logic::parseModemStatusText({{"attached", false}}).empty());
  EXPECT_TRUE(logic::parseModemStatusText(json::object()).empty());
}

TEST(MediaRules, TheModemPortRowShowsTheStatusAfterTheDeviceName) {
  const auto ports = logic::parsePortRows({{"ports", json::array({portJson("pad2", "modem", json::array({"joypad", "modem", "none"}))})}});
  EXPECT_EQ(logic::buildMediaView({}, std::nullopt, {}, {}, ports, "电话线已连接").ports.ports[0].deviceText, "调制解调器（电话线已连接）");
  EXPECT_EQ(logic::buildMediaView({}, std::nullopt, {}, {}, ports).ports.ports[0].deviceText, "调制解调器") << "还没读到状态时只写设备名";
  const auto joypad = logic::parsePortRows({{"ports", json::array({portJson("pad2", "joypad", json::array({"joypad", "modem"}))})}});
  EXPECT_EQ(logic::buildMediaView({}, std::nullopt, {}, {}, joypad, "电话线已连接").ports.ports[0].deviceText, "手柄") << "状态只跟调制解调器";
}

TEST(MediaController, TheModemStatusIsReadOnlyWhileAModemIsAttachedAndShownInThePortRow) {
  MediaFixture f;
  f.state.state.layout.selectedMachine = "yuxing";
  f.reply("runtime.status", json::object());
  f.reply("machines.list", {{"machines", json::array({json{{"id", "yuxing"}, {"secondFloppy", false}}})}});
  f.reply("machines.listSlots", {{"slots", json::array()}});
  f.reply("machines.listPorts", {{"ports", json::array({portJson("pad2", "joypad", json::array({"joypad", "modem"}))})}});
  f.reply("modem.status", {{"attached", true}, {"state", "onHook"}, {"rate", 0}, {"line", {{"state", "registered"}}}});
  f.attach();
  EXPECT_EQ(f.count("modem.status"), 0) << "没有接调制解调器时不读";
  f.reply("machines.listPorts", {{"ports", json::array({portJson("pad2", "modem", json::array({"joypad", "modem"}))})}});
  f.core.emitEvent("machines.portsChanged", json::object());
  EXPECT_EQ(f.count("modem.status"), 1);
  EXPECT_EQ(f.controller.view().ports.ports[0].deviceText, "调制解调器（电话线已连接）");
  f.reply("machines.listPorts", {{"ports", json::array({portJson("pad2", "joypad", json::array({"joypad", "modem"}))})}});
  f.core.emitEvent("machines.portsChanged", json::object());
  EXPECT_EQ(f.controller.view().ports.ports[0].deviceText, "手柄");
}

TEST(MediaController, PortsAreReadForTheMachineAndSwitchedThroughTheCore) {
  MediaFixture f;
  f.state.state.layout.selectedMachine = "sb2000";
  f.reply("runtime.status", json::object());
  f.reply("machines.list", {{"machines", json::array({json{{"id", "sb2000"}, {"secondFloppy", false}}})}});
  f.reply("machines.listSlots", {{"slots", json::array()}});
  f.reply("machines.listPorts", {{"ports", json::array({portJson("pad2", "joypad", json::array({"joypad", "none"}))})}});
  f.reply("machines.setPortDevice", {{"ports", json::array()}});
  f.attach();
  ASSERT_NE(f.last("machines.listPorts"), nullptr);
  EXPECT_EQ(f.last("machines.listPorts")->params, (json{{"machine", "sb2000"}}));
  EXPECT_EQ(f.controller.view().ports.ports[0].deviceText, "手柄");
  EXPECT_TRUE(f.controller.view().ports.ports[0].canChange);
  f.controller.setPortDevice("pad2", "none");
  ASSERT_NE(f.last("machines.setPortDevice"), nullptr);
  EXPECT_EQ(f.last("machines.setPortDevice")->params, (json{{"machine", "sb2000"}, {"port", "pad2"}, {"device", "none"}}));
}

TEST(MediaRules, ThePcLinkCableDeviceHasItsOwnName) {
  const auto ports = logic::parsePortRows({{"ports", json::array({portJson("parallel", "pclink", json::array({"printer", "pclink", "none"}))})}});
  const auto view = logic::buildMediaView({}, std::nullopt, {}, {}, ports);
  EXPECT_EQ(view.ports.ports[0].deviceText, "PC 通讯电缆");
  EXPECT_EQ(view.ports.ports[0].choices[1].name, "PC 通讯电缆");
}

TEST(MediaController, ChoosingPcLinkDirectorySavesItAndSwitchesTheParallelPort) {
  MediaFixture f;
  f.state.state.layout.selectedMachine = "bbg1";
  f.reply("runtime.status", json::object());
  f.reply("machines.list", {{"machines", json::array({json{{"id", "bbg1"}, {"secondFloppy", true}}})}});
  f.reply("machines.listSlots", {{"slots", json::array()}});
  f.reply("machines.listPorts", {{"ports", json::array({portJson("parallel", "printer", json::array({"printer", "pclink", "none"}))})}});
  f.reply("preferences.pickDirectory", {{"canceled", false}, {"path", "C:\\share"}});
  f.reply("machines.setPcLinkDirectory", {{"path", "C:\\share"}});
  f.reply("machines.setPortDevice", {{"ports", json::array()}});
  f.attach();
  f.controller.choosePcLinkDirectory();
  EXPECT_EQ(f.state.state.layout.pcLinkDirectory, "C:\\share");
  EXPECT_EQ(f.controller.view().pcLinkDirectory, "C:\\share") << "菜单里的当前目录取自界面状态";
  ASSERT_NE(f.last("machines.setPcLinkDirectory"), nullptr);
  EXPECT_EQ(f.last("machines.setPcLinkDirectory")->params, (json{{"path", "C:\\share"}}));
  ASSERT_NE(f.last("machines.setPortDevice"), nullptr);
  EXPECT_EQ(f.last("machines.setPortDevice")->params, (json{{"machine", "bbg1"}, {"port", "parallel"}, {"device", "pclink"}}));
}

TEST(MediaController, CancelingThePcLinkDirectoryPickerChangesNothing) {
  MediaFixture f;
  f.state.state.layout.selectedMachine = "bbg1";
  f.reply("runtime.status", json::object());
  f.reply("machines.list", {{"machines", json::array({json{{"id", "bbg1"}, {"secondFloppy", true}}})}});
  f.reply("machines.listSlots", {{"slots", json::array()}});
  f.reply("machines.listPorts", {{"ports", json::array({portJson("parallel", "printer", json::array({"printer", "pclink", "none"}))})}});
  f.reply("preferences.pickDirectory", {{"canceled", true}});
  f.attach();
  const int before = f.count("machines.setPcLinkDirectory");
  f.controller.choosePcLinkDirectory();
  EXPECT_EQ(f.count("machines.setPcLinkDirectory"), before);
  EXPECT_TRUE(f.state.state.layout.pcLinkDirectory.empty());
}

TEST(MediaController, AnEmptySlotShowsEmptyAndTheRomCardIsNamedByItsFile) {
  MediaFixture f;
  f.state.state.layout.selectedMachine = "pec9588";
  f.reply("runtime.status", json::object());
  f.reply("machines.list", {{"machines", json::array({json{{"id", "pec9588"}, {"secondFloppy", false}}})}});
  f.reply("machines.listSlots", {{"slots", json::array({slotJson(1, json(), json::array(), true), slotJson(2, slotCardJson("rom", "rom", "hanzi.rom"), json::array({slotCardJson("rom", "rom", "hanzi.rom")}), true)})}});
  f.attach();
  const auto expansion = f.controller.view().expansion;
  ASSERT_EQ(expansion.slots.size(), 2U);
  EXPECT_FALSE(expansion.slots[0].card.has_value());
  EXPECT_EQ(expansion.slots[0].cardText, "空");
  EXPECT_TRUE(expansion.slots[0].acceptsRomCards);
  EXPECT_EQ(expansion.slots[1].cardText, "hanzi.rom");
}

TEST(MediaController, InsertingABuiltinCardSendsItsIdAndRebootsTheRunningMachine) {
  MediaFixture f;
  f.reply("runtime.status", {{"machine", "cec1"}});
  f.reply("machines.list", {{"machines", json::array({json{{"id", "cec1"}, {"secondFloppy", true}}})}});
  f.reply("machines.listSlots", {{"slots", json::array({slotJson(1, json(), json::array(), false)})}});
  f.reply("machines.insertCard", {{"slots", json::array()}});
  f.reply("machines.boot", {{"machine", "cec1"}, {"missingCards", json::array()}});
  f.attach();
  f.controller.insertCard(1, {"builtin", "ram128", "128K 内存卡（汉卡）"});
  ASSERT_NE(f.last("machines.insertCard"), nullptr);
  EXPECT_EQ(f.last("machines.insertCard")->params, (json{{"machine", "cec1"}, {"slot", 1}, {"card", "ram128"}}));
  ASSERT_NE(f.last("machines.boot"), nullptr);
  EXPECT_EQ(f.last("machines.boot")->params, (json{{"machine", "cec1"}}));
}

TEST(MediaController, InsertingARomCardSendsItsFileName) {
  MediaFixture f;
  f.reply("runtime.status", {{"machine", "pec9588"}});
  f.reply("machines.list", {{"machines", json::array({json{{"id", "pec9588"}, {"secondFloppy", false}}})}});
  f.reply("machines.listSlots", {{"slots", json::array({slotJson(2, json(), json::array(), true)})}});
  f.reply("machines.insertCard", {{"slots", json::array()}});
  f.reply("machines.boot", {{"machine", "pec9588"}, {"missingCards", json::array()}});
  f.attach();
  f.controller.insertCard(2, {"rom", "rom", "hanzi.rom"});
  ASSERT_NE(f.last("machines.insertCard"), nullptr);
  EXPECT_EQ(f.last("machines.insertCard")->params, (json{{"machine", "pec9588"}, {"slot", 2}, {"file", "hanzi.rom"}}));
}

TEST(MediaController, UnpluggingACardBeforePowerOnOnlyRemembersItWithoutRebooting) {
  MediaFixture f;
  f.state.state.layout.selectedMachine = "cec1";
  f.reply("runtime.status", json::object());
  f.reply("machines.list", {{"machines", json::array({json{{"id", "cec1"}, {"secondFloppy", true}}})}});
  f.reply("machines.listSlots", {{"slots", json::array({slotJson(1, slotCardJson("builtin", "z80", "Z80 卡"), json::array(), false)})}});
  f.reply("machines.removeCard", {{"slots", json::array()}});
  f.attach();
  f.controller.removeCard(1);
  ASSERT_NE(f.last("machines.removeCard"), nullptr);
  EXPECT_EQ(f.last("machines.removeCard")->params, (json{{"machine", "cec1"}, {"slot", 1}}));
  EXPECT_EQ(f.last("machines.boot"), nullptr);
}

TEST(MediaController, ChoosingACardRomRebootsOnlyWhenTheUserPickedAFile) {
  MediaFixture f;
  f.reply("runtime.status", {{"machine", "pec9588"}});
  f.reply("machines.list", {{"machines", json::array({json{{"id", "pec9588"}, {"secondFloppy", false}}})}});
  f.reply("machines.listSlots", {{"slots", json::array({slotJson(1, json(), json::array(), true)})}});
  f.reply("machines.openCardRom", {{"canceled", true}});
  f.reply("machines.boot", {{"machine", "pec9588"}, {"missingCards", json::array()}});
  f.attach();
  f.controller.chooseCardRom(1);
  ASSERT_NE(f.last("machines.openCardRom"), nullptr);
  EXPECT_EQ(f.last("machines.openCardRom")->params, (json{{"machine", "pec9588"}, {"slot", 1}}));
  EXPECT_EQ(f.last("machines.boot"), nullptr) << "取消选择时什么都不发生";
  f.reply("machines.openCardRom", {{"canceled", false}, {"slots", json::array()}});
  f.controller.chooseCardRom(1);
  EXPECT_NE(f.last("machines.boot"), nullptr);
}

TEST(MediaController, RebootingAfterInsertingWarnsAboutRomCardsWhoseFilesAreGone) {
  MediaFixture f;
  f.reply("runtime.status", {{"machine", "pec9588"}});
  f.reply("machines.list", {{"machines", json::array({json{{"id", "pec9588"}, {"secondFloppy", false}}})}});
  f.reply("machines.listSlots", {{"slots", json::array({slotJson(1, json(), json::array(), true)})}});
  f.reply("machines.insertCard", {{"slots", json::array()}});
  f.reply("machines.boot", {{"machine", "pec9588"}, {"missingCards", json::array({json{{"slot", 2}, {"file", "gone.rom"}}})}});
  f.attach();
  f.controller.insertCard(1, {"rom", "rom", "a.rom"});
  ASSERT_FALSE(f.shell.notices.empty());
  EXPECT_NE(f.shell.notices.back().first.find("gone.rom"), std::string::npos);
  EXPECT_EQ(f.shell.notices.back().second, contracts::NotificationLevel::Warning);
}

TEST(MediaController, CoreRestartClearsAndRereads) {
  MediaFixture f;
  f.attach();
  f.core.setState(contracts::CoreState::Starting);
  EXPECT_TRUE(f.controller.floppies().empty());
  EXPECT_FALSE(f.controller.tape().has_value());
  EXPECT_TRUE(f.controller.view().floppies.empty());
  f.core.setState(contracts::CoreState::Running);
  EXPECT_EQ(f.controller.floppies().size(), 1U);
}

TEST(MediaController, DetachingStopsEverything) {
  MediaFixture f;
  f.attach();
  f.detach();
  const int calls = static_cast<int>(f.core.calls.size());
  f.core.emitEvent("media.changed", {{"device", "tape"}, {"drive", 0}});
  f.controller.insertFloppy(0);
  f.controller.refresh();
  EXPECT_EQ(static_cast<int>(f.core.calls.size()), calls);
  EXPECT_EQ(f.core.subscriberCount(), 0U);
}

TEST(MediaModule, PanelLampFollowsTheFloppyMotors) {
  MediaFixture f;
  const auto module = logic::createMediaModule(f.controller);
  ASSERT_EQ(module.bottomPanels.size(), 1U);
  const auto& panel = module.bottomPanels[0];
  EXPECT_EQ(panel.id, "media.devices");
  EXPECT_EQ(panel.title, "设备");
  EXPECT_EQ(panel.icon, contracts::ShellIcon::DeviceFloppy);
  EXPECT_TRUE(panel.autoCollapse);
  // 没有读到软驱：不显示灯
  EXPECT_FALSE(panel.lamp().has_value());
  f.attach();
  auto lamp = panel.lamp();
  ASSERT_TRUE(lamp.has_value());
  EXPECT_FALSE(lamp->lit);
  EXPECT_EQ(lamp->label, "软驱读写灯");
  EXPECT_TRUE(lamp->inIcon);
  f.reply("media.floppyStatus", {{"drives", json::array({floppyJson(0, true, "a.img", true, 3)})}});
  f.controller.refresh();
  EXPECT_TRUE(panel.lamp()->lit);
}

TEST(MediaModule, StatusItemsShowOnlyLoadedFloppiesAndTheTape) {
  MediaFixture f;
  const auto module = logic::createMediaModule(f.controller);
  ASSERT_EQ(module.statusItems.size(), 6U) << "四个软盘名项加一个磁带名项和一个打印机项";
  EXPECT_EQ(module.statusItems[0].id, "media.floppy.0");
  EXPECT_EQ(module.statusItems[4].id, "media.tape");
  for (std::size_t index = 0; index < 5; ++index) EXPECT_FALSE(module.statusItems[index].alignEnd);
  EXPECT_TRUE(module.statusItems[5].alignEnd) << "打印机项在系统栏右侧";
  EXPECT_FALSE(module.statusItems[0].view().has_value());
  EXPECT_FALSE(module.statusItems[4].view().has_value()) << "没有磁带时不显示磁带名";
  f.attach();
  const auto view = module.statusItems[0].view();
  ASSERT_TRUE(view.has_value());
  EXPECT_EQ(view->text, "a.img");
  EXPECT_TRUE(view->label.empty()) << "只有一个软驱时不带驱动器名";
  EXPECT_EQ(view->title, "软驱 A 的盘片");
  EXPECT_FALSE(module.statusItems[1].view().has_value());
  // 磁带机里有磁带时显示磁带图标与文件名
  f.reply("media.tapeStatus", {{"status", tapeJson(true, "stopped", "lesson.m4a")}});
  f.controller.refresh();
  const auto tapeView = module.statusItems[4].view();
  ASSERT_TRUE(tapeView.has_value());
  EXPECT_EQ(tapeView->text, "lesson.m4a");
  EXPECT_EQ(tapeView->title, "磁带机的磁带");
  ASSERT_EQ(tapeView->icons.size(), 1U);
  EXPECT_EQ(tapeView->icons[0], contracts::ShellIcon::DeviceAudioTape);
  f.reply("media.tapeStatus", {{"status", tapeJson(false)}});
  f.controller.refresh();
  EXPECT_FALSE(module.statusItems[4].view().has_value()) << "取出磁带后磁带名消失";
  // 有多个软驱时每项带驱动器名标签；没有盘片的软驱不显示
  f.reply("media.floppyStatus", {{"drives", json::array({floppyJson(0, true, "a.img"), floppyJson(1, true, "b.img"), floppyJson(2, false)})}});
  f.controller.refresh();
  EXPECT_EQ(module.statusItems[0].view()->text, "a.img");
  EXPECT_EQ(module.statusItems[0].view()->label, "A:");
  EXPECT_EQ(module.statusItems[1].view()->text, "b.img");
  EXPECT_EQ(module.statusItems[1].view()->label, "B:");
  EXPECT_EQ(module.statusItems[1].view()->title, "软驱 B 的盘片");
  EXPECT_FALSE(module.statusItems[2].view().has_value());
}

TEST(MediaModule, DroppedFilesAreClaimedByExtension) {
  MediaFixture f;
  const auto module = logic::createMediaModule(f.controller);
  ASSERT_EQ(module.fileHandlers.size(), 2U);
  EXPECT_EQ(module.fileHandlers[0].id, "media.floppyImage");
  EXPECT_EQ(module.fileHandlers[0].extensions, (std::vector<std::string>{"img", "ima", "vfd", "dsk", "flp", "do", "po", "d13", "2mg", "2img", "nib", "woz"}));
  EXPECT_EQ(module.fileHandlers[1].id, "media.tapeSound");
  EXPECT_NE(std::find(module.fileHandlers[1].extensions.begin(), module.fileHandlers[1].extensions.end(), "wav"), module.fileHandlers[1].extensions.end());
  f.attach();
  module.fileHandlers[0].open({5, "disk.img"});
  EXPECT_EQ(f.last("media.openFloppy")->params, (json{{"drive", 0}, {"droppedId", 5}}));
  module.fileHandlers[1].open({6, "song.wav"});
  EXPECT_EQ(f.last("media.openTape")->params, (json{{"droppedId", 6}}));
}

}  // namespace
}  // namespace ember::win32
