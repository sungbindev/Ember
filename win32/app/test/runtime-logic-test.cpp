/*
 * ------------------------------------------------------------------------
 * 名称：runtime-logic-test.cpp
 * 说明：运行模块逻辑的测试：纯规则（状态、可用性、文字、机型选项）、运行模块控制器（初始读取、选择机型、开机与断电、控制、打开卡带与最近打开、音量与静音、Family BASIC 键盘、画面设置、核心重启、断开）、运行模块的登记项，以及输入控制器的消息。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-29
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <algorithm>
#include <utility>

#include "logic/input/input-controller.hpp"
#include "logic/runtime/runtime-controller.hpp"
#include "logic/runtime/runtime-module.hpp"
#include "logic/runtime/runtime-rules.hpp"
#include "logic/shell/shell-controller.hpp"
#include "logic/shell/shell-module.hpp"
#include "support/fakes.hpp"

namespace ember::win32 {
namespace {

using contracts::CoreReply;
using contracts::MachineState;
using nlohmann::json;

const json kNoStatus = json::object();

json statusJson(const std::string& power, const std::string& mode, const std::string& machine = "", bool mouse = false, const std::string& path = "") {
  json status = {{"power", power}, {"mode", mode}, {"frame", 0}, {"cycles", 0}, {"speed", 1}, {"mouse", mouse}};
  if (!machine.empty()) status["machine"] = machine;
  if (!path.empty()) status["cartridge"] = {{"path", path}, {"pluginName", "NROM"}};
  return status;
}

json machinesJson() {
  return {{"machines",
           json::array({{{"id", "fc"}, {"name", "经典 FC"}, {"needsRom", false}, {"supported", true}},
                        {{"id", "sb97"}, {"name", "小霸王 SB97"}, {"needsRom", true}, {"supported", true}},
                        {{"id", "sb2000"}, {"name", "小霸王 SB2000"}, {"needsRom", true}, {"supported", true}, {"rom", {{"fileName", "SB2K_ROM.rom"}, {"size", 524288}, {"label", "SB2K_ROM.rom"}}}},
                        {{"id", "bbg1"}, {"name", "步步高 软驱一号"}, {"needsRom", true}, {"supported", false}}})}};
}

TEST(RuntimeRules, StateTextsFollowPowerAndMode) {
  using logic::RuntimeStatus;
  EXPECT_EQ(logic::machineState(std::nullopt), MachineState::Unknown);
  EXPECT_FALSE(logic::stateText(std::nullopt).has_value());
  EXPECT_EQ(logic::machineState(logic::parseRuntimeStatus(statusJson("off", "paused"))), MachineState::None);
  EXPECT_EQ(logic::stateText(logic::parseRuntimeStatus(statusJson("off", "paused"))), "未开机");
  EXPECT_EQ(logic::stateText(logic::parseRuntimeStatus(statusJson("off", "paused", "fc"))), "已断电");
  EXPECT_EQ(logic::stateText(logic::parseRuntimeStatus(statusJson("on", "paused", "fc"))), "已暂停");
  EXPECT_EQ(logic::stateText(logic::parseRuntimeStatus(statusJson("on", "running", "fc"))), "运行中");
  EXPECT_EQ(logic::powerToggleText(logic::parseRuntimeStatus(statusJson("on", "running", "fc"))), "断电");
  EXPECT_EQ(logic::powerToggleText(logic::parseRuntimeStatus(statusJson("off", "paused", "fc"))), "开机");
  EXPECT_EQ(logic::pauseToggleText(logic::parseRuntimeStatus(statusJson("on", "running", "fc"))), "暂停");
  EXPECT_EQ(logic::pauseToggleText(logic::parseRuntimeStatus(statusJson("on", "paused", "fc"))), "继续");
}

TEST(RuntimeRules, StatusItemsOnlyHaveTextWhenThereIsInformation) {
  const auto none = logic::parseRuntimeStatus(statusJson("off", "paused"));
  EXPECT_EQ(logic::hostText(none, "sb2000"), "小霸王 SB2000");
  EXPECT_FALSE(logic::cartridgeText(none).has_value());
  EXPECT_FALSE(logic::pluginText(none).has_value());
  EXPECT_FALSE(logic::hostText(std::nullopt, "fc").has_value());
  const auto loaded = logic::parseRuntimeStatus(statusJson("on", "running", "fc", false, "D:\\roms\\Super Game.nes"));
  EXPECT_FALSE(logic::hostText(loaded, "sb2000").has_value());
  EXPECT_FALSE(logic::hostText(none, "fc").has_value());
  EXPECT_EQ(logic::cartridgeText(loaded), "Super Game.nes");
  EXPECT_EQ(logic::pluginText(loaded), "NROM");
  EXPECT_EQ(logic::hostText(logic::parseRuntimeStatus(statusJson("on", "running", "unknown1")), "fc"), "unknown1");
}

TEST(RuntimeRules, RomVersionFollowsTheRunningRomOrTheSelectedMachinesRom) {
  const auto machines = logic::parseMachines(machinesJson());
  json running = statusJson("on", "running", "yuxing98");
  running["romLabel"] = "V9.0-98";
  EXPECT_EQ(logic::romVersionText(logic::parseRuntimeStatus(running), "sb2000", machines), "V9.0-98") << "开机后用正在运行的 ROM，不看已选机型";
  EXPECT_FALSE(logic::romVersionText(logic::parseRuntimeStatus(statusJson("on", "running", "yuxing98")), "sb2000", machines).has_value());
  json classic = statusJson("on", "running", "fc", false, "a.nes");
  classic["romLabel"] = "x";
  EXPECT_FALSE(logic::romVersionText(logic::parseRuntimeStatus(classic), "sb2000", machines).has_value());
  const auto none = logic::parseRuntimeStatus(statusJson("off", "paused"));
  EXPECT_EQ(logic::romVersionText(none, "sb2000", machines), "SB2K_ROM.rom") << "没有开机时是已选机型已添加的 ROM";
  EXPECT_FALSE(logic::romVersionText(none, "sb97", machines).has_value());
  EXPECT_FALSE(logic::romVersionText(none, "fc", machines).has_value());
  EXPECT_FALSE(logic::romVersionText(std::nullopt, "sb2000", machines).has_value());
}

TEST(RuntimeRules, AvailabilityFollowsStateAndSelectedMachine) {
  const auto machines = logic::parseMachines(machinesJson());
  auto controls = logic::controlAvailability(std::nullopt, "fc", machines);
  EXPECT_FALSE(controls.powerToggle || controls.pauseToggle || controls.softReset || controls.hardReset || controls.eject);
  // 没有开机：选了有 ROM 的整机机型才能开机，其余置灰
  controls = logic::controlAvailability(logic::parseRuntimeStatus(statusJson("off", "paused")), "sb2000", machines);
  EXPECT_TRUE(controls.powerToggle);
  EXPECT_FALSE(controls.pauseToggle || controls.softReset || controls.hardReset);
  EXPECT_FALSE(logic::controlAvailability(logic::parseRuntimeStatus(statusJson("off", "paused")), "sb97", machines).powerToggle);
  EXPECT_FALSE(logic::controlAvailability(logic::parseRuntimeStatus(statusJson("off", "paused")), "bbg1", machines).powerToggle);
  EXPECT_FALSE(logic::controlAvailability(logic::parseRuntimeStatus(statusJson("off", "paused")), "fc", machines).powerToggle);
  // 断电：卡带还在时能开机，不能暂停与复位，能关闭卡带
  controls = logic::controlAvailability(logic::parseRuntimeStatus(statusJson("off", "paused", "fc", false, "a.nes")), "fc", machines);
  EXPECT_TRUE(controls.powerToggle);
  EXPECT_TRUE(controls.eject);
  EXPECT_FALSE(controls.pauseToggle || controls.softReset || controls.hardReset);
  controls = logic::controlAvailability(logic::parseRuntimeStatus(statusJson("on", "running", "fc", false, "a.nes")), "fc", machines);
  EXPECT_TRUE(controls.powerToggle && controls.pauseToggle && controls.softReset && controls.hardReset);
  // 已选经典 FC、装入的是学习机：要先打开卡带
  EXPECT_FALSE(logic::controlAvailability(logic::parseRuntimeStatus(statusJson("off", "paused", "sb2000")), "fc", machines).powerToggle);
  // 金字塔学习机是内建机型，状态栏显示它的机型名
  EXPECT_EQ(logic::hostText(logic::parseRuntimeStatus(statusJson("on", "running", "plq")), "fc"), "声像卡 普里奇");
  EXPECT_EQ(logic::hostText(logic::parseRuntimeStatus(statusJson("on", "running", "qls")), "fc"), "声像卡 奇老师");
  EXPECT_EQ(logic::hostText(logic::parseRuntimeStatus(statusJson("on", "running", "pec9588")), "fc"), "金字塔 PEC-9588");
  EXPECT_EQ(logic::hostText(logic::parseRuntimeStatus(statusJson("on", "running", "pec586")), "fc"), "金字塔 PEC-586");
  EXPECT_EQ(logic::hostText(logic::parseRuntimeStatus(statusJson("on", "running", "pec686f")), "fc"), "金字塔 PEC-686F");
  EXPECT_EQ(logic::hostText(logic::parseRuntimeStatus(statusJson("on", "running", "yuxingc")), "fc"), "裕兴 C 型");
  EXPECT_EQ(logic::hostText(logic::parseRuntimeStatus(statusJson("on", "running", "yuxing98")), "fc"), "裕兴 98 型");
  EXPECT_EQ(logic::hostText(logic::parseRuntimeStatus(statusJson("on", "running", "cece")), "fc"), "中华机 CEC-E");
  EXPECT_EQ(logic::hostText(logic::parseRuntimeStatus(statusJson("on", "running", "bungkw2000")), "fc"), "邦谷 KW2000");
  EXPECT_EQ(logic::hostText(logic::parseRuntimeStatus(statusJson("on", "running", "lingtong")), "fc"), "灵童 SMART-128B");
  EXPECT_EQ(logic::hostText(logic::parseRuntimeStatus(statusJson("on", "running", "lingtong32k")), "fc"), "灵童 SMART-128B（32K）");
  EXPECT_EQ(logic::hostText(logic::parseRuntimeStatus(statusJson("on", "running", "bit79")), "fc"), "普泽 Bit 79");
}

TEST(RuntimeRules, MachineChoicesOnlyListMachinesWithAnAvailableRom) {
  // 夹具里只有小霸王 SB2000 扫描到 ROM；sb97 没有 ROM、bbg1 暂未支持，都不显示
  const auto choices = logic::machineChoices(logic::parseMachines(machinesJson()));
  ASSERT_EQ(choices.size(), 1U);
  EXPECT_EQ(choices[0].id, "sb2000");
  EXPECT_EQ(choices[0].brand, "小霸王");
  EXPECT_EQ(choices[0].model, "SB2000");
  EXPECT_FALSE(choices[0].separatorBefore) << "第一个可见选项上面不加分隔线";
  EXPECT_TRUE(logic::machineChoices({}).empty()) << "什么都没扫描到时菜单是空的";
  auto machines = machinesJson();
  machines["machines"][3]["rom"] = {{"fileName", "BBG.rom"}};
  EXPECT_EQ(logic::machineChoices(logic::parseMachines(machines)).size(), 1U) << "暂未支持的机型即使有 ROM 也不显示";
  machines["machines"][2].erase("rom");
  EXPECT_TRUE(logic::machineChoices(logic::parseMachines(machines)).empty()) << "ROM 被移除后机型不再显示";
}

TEST(RuntimeRules, MachineChoicesKeepTheOrderAndSeparateBrandsAtTheFirstVisibleMachine) {
  // 全部机型都扫描到 ROM 时：顺序固定（声像卡排第一组），分隔线在每个品牌的第一个机型上
  static constexpr const char* kIds[] = {"plq", "qls", "sb97", "sb2000", "bbkyuyin2", "bbg1", "bbg98", "pec586", "pec686f", "pec9388", "pec9588", "yuxingbs2", "yuxing486", "yuxing586",
                                         "yuxingc", "yuxingd", "yuxing98", "yuxingf", "bungv10a", "bungv15a", "bungkw2000", "bungkw3000", "bt686", "bt040", "lingtong32k", "lingtong", "bit79", "cec1", "cece", "cec2000", "apple2", "apple2plus", "apple2e", "apple2ee"};
  json full = {{"machines", json::array()}};
  for (const char* id : kIds) full["machines"].push_back({{"id", id}, {"name", id}, {"needsRom", true}, {"supported", true}, {"rom", {{"fileName", "x.rom"}}}});
  const auto choices = logic::machineChoices(logic::parseMachines(full));
  ASSERT_EQ(choices.size(), 34U);
  EXPECT_EQ(choices[0].brand, "声像卡");
  EXPECT_EQ(choices[0].model, "普里奇");
  EXPECT_EQ(choices[1].model, "奇老师");
  for (std::size_t index = 0; index < choices.size(); ++index) {
    EXPECT_EQ(choices[index].id, kIds[index]);
    const bool brandStart = index == 0 || choices[index].brand != choices[index - 1].brand;
    EXPECT_EQ(choices[index].separatorBefore, index > 0 && brandStart) << kIds[index];
  }
  // 品牌的首个机型没有 ROM 时，分隔线移到同品牌的下一个可见机型上
  full["machines"][0].erase("rom");
  full["machines"][7].erase("rom");
  full["machines"][8].erase("rom");
  const auto filtered = logic::machineChoices(logic::parseMachines(full));
  ASSERT_EQ(filtered.size(), 31U);
  EXPECT_EQ(filtered[0].id, "qls") << "普里奇没有 ROM 时声像卡组从奇老师开始";
  EXPECT_FALSE(filtered[0].separatorBefore);
  const auto pec9388 = std::find_if(filtered.begin(), filtered.end(), [](const logic::MachineChoice& choice) { return choice.id == "pec9388"; });
  ASSERT_NE(pec9388, filtered.end());
  EXPECT_TRUE(pec9388->separatorBefore) << "PEC-586 与 PEC-686F 隐藏后分隔线在 PEC-9388 上";
}

TEST(RuntimeRules, TheThreeChineseLearningMachinesAreTheCecMachines) {
  for (const char* id : {"cec1", "cece", "cec2000"}) EXPECT_TRUE(logic::isCecMachine(id)) << id;
  for (const char* id : {"cec", "yuxingc", "apple2", "fc", ""}) EXPECT_FALSE(logic::isCecMachine(id)) << id;
}

TEST(RuntimeRules, MouseIsCapturedOnlyWhenEnabledAndTheMachineIsPoweredOnWithAMouse) {
  EXPECT_TRUE(logic::capturesMouse(true, logic::parseRuntimeStatus(statusJson("on", "running", "sb2000", true))));
  EXPECT_FALSE(logic::capturesMouse(false, logic::parseRuntimeStatus(statusJson("on", "running", "sb2000", true))));
  EXPECT_FALSE(logic::capturesMouse(true, logic::parseRuntimeStatus(statusJson("on", "running", "fc", false))));
  EXPECT_FALSE(logic::capturesMouse(true, logic::parseRuntimeStatus(statusJson("off", "off", "sb2000", true))));
  EXPECT_FALSE(logic::capturesMouse(true, std::nullopt));
}

TEST(RuntimeRules, EachOccupiedPadGetsOneHintWhilePoweredOn) {
  auto result = statusJson("on", "running", "fc");
  result["padOccupants"] = json::array({{{"pad", 0}, {"device", "printer"}}, {{"pad", 1}, {"device", "mouse"}}, {{"pad", 1}, {"device", "printer"}}, {{"pad", 0}, {"device", "lamp"}}});
  const auto hints = logic::padOccupancyHints(logic::parseRuntimeStatus(result));
  ASSERT_EQ(hints.size(), 2U) << "同一个口只写一次，不认识的设备不算";
  EXPECT_EQ(hints[0], "手柄 1 已被打印机占用");
  EXPECT_EQ(hints[1], "手柄 2 已被鼠标占用");
  result["power"] = "off";
  EXPECT_TRUE(logic::padOccupancyHints(logic::parseRuntimeStatus(result)).empty()) << "断电时不提示";
  EXPECT_TRUE(logic::padOccupancyHints(std::nullopt).empty());
}

TEST(RuntimeRules, KeyboardIsExclusiveForHandheldMachinesAndWithTheFamilyKeyboard) {
  const auto status = [](const char* machine) { return logic::parseRuntimeStatus(statusJson("on", "running", machine, false)); };
  // 学习机整机机型独占，经典 FC 的普通游戏不独占
  EXPECT_TRUE(logic::exclusiveKeyboard(false, status("sb2000")));
  EXPECT_TRUE(logic::exclusiveKeyboard(false, status("sb97")));
  EXPECT_TRUE(logic::exclusiveKeyboard(false, status("bbg1")));
  EXPECT_FALSE(logic::exclusiveKeyboard(false, status("fc")));
  // 接入 Family BASIC 键盘后独占
  EXPECT_TRUE(logic::exclusiveKeyboard(true, status("fc")));
  // 还没开机或还没读到状态时只看 Family BASIC 键盘
  EXPECT_FALSE(logic::exclusiveKeyboard(false, std::nullopt));
  EXPECT_TRUE(logic::exclusiveKeyboard(true, std::nullopt));
}

TEST(RuntimeRules, KeyboardIsExclusiveWhenTheCoreSaysACartridgeKeyboardBelongsToTheMachine) {
  // 学习卡的主机是 fc，键盘有没有交给机器只有核心知道；Esc、Tab、F 键要一起交给机器
  auto result = statusJson("on", "running", "fc", false);
  EXPECT_FALSE(logic::exclusiveKeyboard(false, logic::parseRuntimeStatus(result))) << "核心没给键盘归属时按经典 FC 处理";
  result["keyboard"] = true;
  EXPECT_TRUE(logic::exclusiveKeyboard(false, logic::parseRuntimeStatus(result)));
  result["keyboard"] = false;
  EXPECT_FALSE(logic::exclusiveKeyboard(false, logic::parseRuntimeStatus(result)));
}

/** 带假核心的运行模块控制器。 */
struct RuntimeFixture {
  test::FakeCoreGateway core;
  test::FakeBroker broker{core};
  test::FakeShellState state;
  test::FakeShellApi shell;
  logic::RuntimeController controller{broker, core, state};
  std::function<void()> detach;
  std::function<void()> unsubscribe;
  int focusCalls{0};
  int changes{0};

  RuntimeFixture() {
    reply("runtime.status", statusJson("off", "paused"));
    reply("machines.list", machinesJson());
    reply("cartridges.recent", {{"items", json::array({{{"id", 1}, {"name", "a.nes"}}, {{"id", 2}, {"name", "b.nes"}}})}});
    reply("output.setVolume", {{"volume", 80}, {"muted", false}});
    reply("preferences.list", {{"settings", json::array()}});
    reply("input.getFamilyKeyboard", {{"connected", false}});
    controller.setScreenFocus([this] { ++focusCalls; });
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

TEST(RuntimeController, ReadsStatusRecentMachinesAndVolumeWhenAttached) {
  RuntimeFixture f;
  EXPECT_FALSE(f.controller.status().has_value());
  EXPECT_EQ(f.controller.selectedMachine(), "fc");
  EXPECT_EQ(f.controller.view().state, MachineState::Unknown);
  EXPECT_FALSE(f.controller.availability().powerToggle);
  f.attach();
  ASSERT_TRUE(f.controller.status().has_value());
  EXPECT_EQ(f.controller.view().state, MachineState::None);
  EXPECT_EQ(f.controller.recent().size(), 2U);
  EXPECT_EQ(f.controller.machines().size(), 4U);
  EXPECT_EQ(f.controller.view().volume, 80);
  EXPECT_GT(f.shell.refreshes, 0);
  EXPECT_GT(f.changes, 0);
}

TEST(RuntimeController, StatusStaysUnknownWhenTheCoreCannotAnswerYet) {
  RuntimeFixture f;
  f.fail("runtime.status", "核心还没有就绪");
  f.attach();
  EXPECT_FALSE(f.controller.status().has_value());
  EXPECT_TRUE(f.shell.notices.empty());
}

TEST(RuntimeController, MachinesAreReadAgainAfterTheRomChanges) {
  RuntimeFixture f;
  f.attach();
  ASSERT_EQ(logic::machineChoices(f.controller.machines()).size(), 1U) << "只有 sb2000 有 ROM";
  auto machines = machinesJson();
  machines["machines"][1]["rom"] = {{"name", "SB97.rom"}};
  f.reply("machines.list", machines);
  f.core.emitEvent("machines.changed", json::object());
  const auto choices = logic::machineChoices(f.controller.machines());
  ASSERT_EQ(choices.size(), 2U) << "添加 ROM 后 sb97 也显示出来";
  EXPECT_EQ(choices[0].id, "sb97");
}

TEST(RuntimeController, SelectingAMachineOnlySavesItAndDoesNotBoot) {
  RuntimeFixture f;
  f.attach();
  f.controller.selectMachine("sb2000");
  EXPECT_EQ(f.controller.selectedMachine(), "sb2000");
  EXPECT_EQ(f.state.state.layout.selectedMachine, std::optional<std::string>("sb2000"));
  EXPECT_EQ(f.count("machines.boot"), 0);
  f.controller.selectMachine("sb2000");
  EXPECT_EQ(f.state.layoutUpdates, 1);
}

TEST(RuntimeModule, TheYuxingMachineMenuBreaksBeforeTheCModel) {
  RuntimeFixture f;
  json machines = {{"machines", json::array()}};
  for (const char* id : {"yuxingbs2", "yuxing486", "yuxing586", "yuxingc", "yuxingd", "yuxing98", "yuxingf"}) {
    machines["machines"].push_back({{"id", id}, {"name", id}, {"needsRom", true}, {"supported", true}, {"rom", {{"fileName", "x.rom"}}}});
  }
  f.reply("machines.list", machines);
  f.attach();
  const auto module = logic::createRuntimeModule(f.controller);
  ASSERT_TRUE(module.menuItems[0].submenu.has_value());
  auto entries = module.menuItems[0].submenu->entries();
  ASSERT_EQ(entries.size(), 8U) << "一个品牌标题加七个型号";
  EXPECT_TRUE(entries[0].heading);
  for (std::size_t index = 1; index < entries.size(); ++index) EXPECT_TRUE(entries[index].chip);
  EXPECT_FALSE(entries[1].chipBreakBefore);
  EXPECT_FALSE(entries[2].chipBreakBefore);
  EXPECT_FALSE(entries[3].chipBreakBefore);
  EXPECT_EQ(entries[4].id, "yuxingc");
  EXPECT_TRUE(entries[4].chipBreakBefore) << "C 型开始第二行，两行分别有三个和四个型号";
  EXPECT_FALSE(entries[5].chipBreakBefore);
  EXPECT_FALSE(entries[6].chipBreakBefore);
  EXPECT_FALSE(entries[7].chipBreakBefore);

  for (std::size_t index = 0; index < 3; ++index) machines["machines"][index].erase("rom");
  f.reply("machines.list", machines);
  f.core.emitEvent("machines.changed", json::object());
  entries = module.menuItems[0].submenu->entries();
  ASSERT_EQ(entries.size(), 5U);
  EXPECT_EQ(entries[1].id, "yuxingc");
  EXPECT_FALSE(entries[1].chipBreakBefore) << "C 型成为首个可见型号时不另留一行品牌标题";
}

TEST(RuntimeRules, TheRegionFieldsAreParsedAndDefaultToAutoWithoutAnActualRegion) {
  const auto missing = logic::parseRuntimeStatus(statusJson("on", "running", "fc"));
  ASSERT_TRUE(missing.has_value());
  EXPECT_FALSE(missing->region.has_value());
  EXPECT_EQ(missing->regionSetting, "auto");
  auto result = statusJson("on", "running", "fc");
  result["region"] = "dendy";
  result["regionSetting"] = "dendy";
  const auto parsed = logic::parseRuntimeStatus(result);
  EXPECT_EQ(parsed->region.value_or(""), "dendy");
  EXPECT_EQ(parsed->regionSetting, "dendy");
  EXPECT_FALSE(missing->regionFixed);
  result["regionFixed"] = true;
  EXPECT_TRUE(logic::parseRuntimeStatus(result)->regionFixed);
}

TEST(RuntimeRules, TheRegionChoicesAreFixedAndAutoNamesTheRegionInUse) {
  const auto none = logic::regionChoices(std::nullopt);
  ASSERT_EQ(none.size(), 4U);
  EXPECT_EQ(none[0].id, "auto");
  EXPECT_EQ(none[1].id, "ntsc");
  EXPECT_EQ(none[2].id, "pal");
  EXPECT_EQ(none[3].id, "dendy");
  EXPECT_TRUE(none[0].hint.empty()) << "没有卡带时不写实际制式";
  auto status = statusJson("on", "running", "fc");
  status["region"] = "pal";
  const auto choices = logic::regionChoices(logic::parseRuntimeStatus(status));
  EXPECT_EQ(choices[0].hint, choices[2].label);
  EXPECT_TRUE(choices[2].hint.empty());
  EXPECT_TRUE(choices[0].checked);
  EXPECT_FALSE(choices[0].disabled);
  EXPECT_FALSE(choices[3].disabled);
}

TEST(RuntimeRules, WhenARegionIsPickedAutoDoesNotNameTheRegionInUse) {
  auto status = statusJson("on", "running", "fc");
  status["region"] = "pal";
  status["regionSetting"] = "pal";
  const auto choices = logic::regionChoices(logic::parseRuntimeStatus(status));
  EXPECT_TRUE(choices[0].hint.empty());
  EXPECT_FALSE(choices[0].checked);
  EXPECT_TRUE(choices[2].checked);
}

TEST(RuntimeRules, AFixedRegionMachineChecksItsOwnRegionAndDisablesEveryChoice) {
  auto status = statusJson("on", "running", "sb97");
  status["region"] = "dendy";
  status["regionFixed"] = true;
  status["regionSetting"] = "ntsc";
  const auto choices = logic::regionChoices(logic::parseRuntimeStatus(status));
  ASSERT_EQ(choices.size(), 4U);
  EXPECT_TRUE(choices[3].checked) << "学习机勾在它自己的制式上";
  for (std::size_t index = 0; index < 3; ++index) EXPECT_FALSE(choices[index].checked) << "写死机型上手动设置无效，不勾选";
  for (const auto& choice : choices) {
    EXPECT_TRUE(choice.disabled);
    EXPECT_TRUE(choice.hint.empty());
  }
  auto apple = statusJson("on", "running", "apple2");
  apple["region"] = "ntsc";
  apple["regionFixed"] = true;
  const auto appleChoices = logic::regionChoices(logic::parseRuntimeStatus(apple));
  EXPECT_TRUE(appleChoices[1].checked) << "苹果机型、中华学习机勾在 NTSC 上";
  EXPECT_FALSE(appleChoices[0].checked);
}

TEST(RuntimeController, PickingARegionIsSavedToTheShellSettingsAndSentToTheCore) {
  RuntimeFixture f;
  auto status = statusJson("on", "running", "fc");
  status["regionSetting"] = "auto";
  f.reply("runtime.status", status);
  f.reply("runtime.setRegion", {{"region", "pal"}});
  f.attach();
  EXPECT_EQ(f.controller.regionSetting(), "auto");
  status["regionSetting"] = "pal";
  status["region"] = "pal";
  f.reply("runtime.status", status);
  f.controller.setRegion("pal");
  ASSERT_NE(f.last("runtime.setRegion"), nullptr);
  EXPECT_EQ(f.last("runtime.setRegion")->params, json({{"region", "pal"}}));
  EXPECT_EQ(f.state.state.layout.regionSetting, "pal") << "选的制式保存到外壳设置";
  EXPECT_EQ(f.controller.regionSetting(), "pal") << "设完重新读状态";
  const int sets = f.count("runtime.setRegion");
  f.controller.setRegion("pal");
  EXPECT_EQ(f.count("runtime.setRegion"), sets) << "已经是这个值时不再发";
  f.controller.setRegion("secam");
  EXPECT_EQ(f.count("runtime.setRegion"), sets) << "不认得的制式不发也不保存";
  EXPECT_EQ(f.state.state.layout.regionSetting, "pal");
}

TEST(RuntimeController, TheSavedRegionIsSentWhenTheCoreIsReadyAndNothingIsSentForAuto) {
  RuntimeFixture f;
  f.attach();
  f.core.setState(contracts::CoreState::Running);
  EXPECT_EQ(f.count("runtime.setRegion"), 0) << "保存的是自动时不用发";
  f.detach();
  f.state.state.layout.regionSetting = "dendy";
  f.core.setState(contracts::CoreState::Starting);
  f.attach();
  EXPECT_EQ(f.count("runtime.setRegion"), 0) << "核心还没就绪，等它就绪再发";
  f.core.setState(contracts::CoreState::Running);
  ASSERT_EQ(f.count("runtime.setRegion"), 1);
  EXPECT_EQ(f.last("runtime.setRegion")->params, json({{"region", "dendy"}}));
  f.core.setState(contracts::CoreState::Starting);
  f.core.setState(contracts::CoreState::Running);
  EXPECT_EQ(f.count("runtime.setRegion"), 2) << "核心重启后制式回到自动，要再送一次";
  f.fail("runtime.setRegion", "核心没有答复");
  f.core.setState(contracts::CoreState::Starting);
  f.core.setState(contracts::CoreState::Running);
  EXPECT_EQ(f.shell.notices.back().first, "恢复制式失败：核心没有答复");
}

TEST(RuntimeController, TheRegionSavedWithAStateBecomesTheSavedSelectionAfterLoadingIt) {
  RuntimeFixture f;
  auto status = statusJson("on", "running", "fc");
  status["regionSetting"] = "auto";
  f.reply("runtime.status", status);
  f.attach();
  EXPECT_EQ(f.state.state.layout.regionSetting, "auto");

  status["regionSetting"] = "pal";
  status["region"] = "pal";
  f.reply("runtime.status", status);
  f.core.emitEvent("runtime.stateChanged", {{"reason", "loadState"}});
  EXPECT_EQ(f.state.state.layout.regionSetting, "pal") << "读档带来的制式记到外壳设置";

  f.state.state.layout.regionSetting = "ntsc";
  status["region"] = "dendy";
  status["regionFixed"] = true;
  f.reply("runtime.status", status);
  f.core.emitEvent("runtime.stateChanged", {{"reason", "loadState"}});
  EXPECT_EQ(f.state.state.layout.regionSetting, "ntsc") << "制式写死的机型不动保存的选择";
}

TEST(RuntimeRules, TheColorSwitchFieldsAreParsedAndDefaultToNoSwitchOnColor) {
  const auto missing = logic::parseRuntimeStatus(statusJson("on", "running", "cec1"));
  ASSERT_TRUE(missing.has_value());
  EXPECT_FALSE(missing->colorSwitch);
  EXPECT_TRUE(missing->colorSwitchOn) << "核心没给时按彩色";
  auto result = statusJson("on", "running", "cec1");
  result["colorSwitch"] = true;
  result["colorSwitchOn"] = false;
  const auto parsed = logic::parseRuntimeStatus(result);
  EXPECT_TRUE(parsed->colorSwitch);
  EXPECT_FALSE(parsed->colorSwitchOn);
}

TEST(RuntimeController, TheColorSwitchTogglesThroughTheCoreOnlyOnMachinesWithOne) {
  RuntimeFixture f;
  auto withSwitch = statusJson("on", "running", "cec1");
  withSwitch["colorSwitch"] = true;
  withSwitch["colorSwitchOn"] = true;
  f.reply("runtime.status", withSwitch);
  f.reply("runtime.setColorSwitch", {{"on", false}});
  f.attach();
  EXPECT_TRUE(f.controller.colorSwitchAvailable());
  EXPECT_TRUE(f.controller.colorSwitchOn());
  withSwitch["colorSwitchOn"] = false;
  f.reply("runtime.status", withSwitch);
  f.controller.toggleColorSwitch();
  ASSERT_NE(f.last("runtime.setColorSwitch"), nullptr);
  EXPECT_EQ(f.last("runtime.setColorSwitch")->params, json({{"on", false}}));
  EXPECT_FALSE(f.controller.colorSwitchOn()) << "拨完重新读状态";
  f.reply("runtime.setColorSwitch", {{"on", true}});
  withSwitch["colorSwitchOn"] = true;
  f.reply("runtime.status", withSwitch);
  f.controller.toggleColorSwitch();
  EXPECT_EQ(f.last("runtime.setColorSwitch")->params, json({{"on", true}}));
  EXPECT_TRUE(f.controller.colorSwitchOn());
  f.fail("runtime.setColorSwitch", "写不进去");
  f.controller.toggleColorSwitch();
  EXPECT_EQ(f.shell.notices.back().first, "切换彩色/单色失败：写不进去");
}

TEST(RuntimeController, TheColorSwitchDoesNothingWithoutAMachineSwitch) {
  RuntimeFixture f;
  f.reply("runtime.status", statusJson("on", "running", "sb97"));
  f.attach();
  EXPECT_FALSE(f.controller.colorSwitchAvailable());
  f.controller.toggleColorSwitch();
  EXPECT_EQ(f.count("runtime.setColorSwitch"), 0);
}

TEST(RuntimeRules, TheBasicVersionFieldsAreParsedAndDefaultToNoSwitchOnBs2a) {
  const auto missing = logic::parseRuntimeStatus(statusJson("on", "running", "yuxingbs2"));
  ASSERT_TRUE(missing.has_value());
  EXPECT_FALSE(missing->basicVersionSwitch);
  EXPECT_EQ(missing->basicVersion, 0) << "核心没给时按 BS.2A";
  auto result = statusJson("on", "running", "yuxingbs2");
  result["basicVersionSwitch"] = true;
  result["basicVersion"] = 1;
  const auto parsed = logic::parseRuntimeStatus(result);
  EXPECT_TRUE(parsed->basicVersionSwitch);
  EXPECT_EQ(parsed->basicVersion, 1);
}

TEST(RuntimeController, SettingTheBasicVersionHardResetsWhenPoweredOn) {
  RuntimeFixture f;
  auto bs2 = statusJson("on", "running", "yuxingbs2");
  bs2["basicVersionSwitch"] = true;
  bs2["basicVersion"] = 0;
  f.reply("runtime.status", bs2);
  f.reply("runtime.setBasicVersion", {{"version", 1}});
  f.reply("runtime.reset", {{"state", {{"power", "on"}, {"mode", "running"}}}});
  f.attach();
  EXPECT_TRUE(f.controller.basicVersionSwitchAvailable());
  EXPECT_EQ(f.controller.basicVersion(), 0);
  f.controller.setBasicVersion(0);
  EXPECT_EQ(f.count("runtime.setBasicVersion"), 0) << "档位没变时不发";
  bs2["basicVersion"] = 1;
  f.reply("runtime.status", bs2);
  f.controller.setBasicVersion(1);
  ASSERT_NE(f.last("runtime.setBasicVersion"), nullptr);
  EXPECT_EQ(f.last("runtime.setBasicVersion")->params, json({{"version", 1}}));
  ASSERT_NE(f.last("runtime.reset"), nullptr);
  EXPECT_EQ(f.last("runtime.reset")->params, json({{"kind", "hard"}})) << "开关参与地址译码，通电时断电重开生效";
  EXPECT_EQ(f.controller.basicVersion(), 1);
}

TEST(RuntimeController, SettingTheBasicVersionWhilePoweredOffOnlyRemembersIt) {
  RuntimeFixture f;
  auto bs2 = statusJson("off", "paused", "yuxingbs2");
  bs2["basicVersionSwitch"] = true;
  bs2["basicVersion"] = 0;
  f.reply("runtime.status", bs2);
  f.reply("runtime.setBasicVersion", {{"version", 1}});
  f.attach();
  f.controller.setBasicVersion(1);
  ASSERT_NE(f.last("runtime.setBasicVersion"), nullptr);
  EXPECT_EQ(f.count("runtime.reset"), 0) << "断电时不复位，下次开机自然用新档位";
}

TEST(RuntimeController, SettingTheBasicVersionDoesNothingWithoutAMachineSwitch) {
  RuntimeFixture f;
  f.reply("runtime.status", statusJson("on", "running", "sb97"));
  f.attach();
  EXPECT_FALSE(f.controller.basicVersionSwitchAvailable());
  f.controller.setBasicVersion(1);
  EXPECT_EQ(f.count("runtime.setBasicVersion"), 0);
}

TEST(RuntimeModule, TheSwitchMenusOnlyAppearOnMachinesWithTheSwitches) {
  test::FakeShellWindow window;
  test::FakeShellDialogs dialogs;
  test::FakeNotifier notifier;
  test::FakeDroppedFiles dropped;
  test::FakeShellTimer timer;
  const auto findItem = [](const contracts::ShellMenuModel& menu, const std::string& id) {
    return std::find_if(menu.items.begin(), menu.items.end(), [&id](const contracts::ShellMenuEntry& entry) { return entry.id == id; });
  };
  // 中华学习机：“彩色显示”出现且可用，Ctrl+F12 认领；没有“BASIC 版本”
  RuntimeFixture cec;
  auto cecStatus = statusJson("on", "running", "cec1");
  cecStatus["colorSwitch"] = true;
  cecStatus["colorSwitchOn"] = true;
  cec.reply("runtime.status", cecStatus);
  cec.reply("runtime.setColorSwitch", {{"on", false}});
  logic::ShellController cecShell(logic::buildShellRegistry({logic::createShellModule(cec.state), logic::createRuntimeModule(cec.controller)}), window, dialogs, notifier, cec.state, dropped, timer);
  cecShell.attachModules();
  const auto cecMenus = cecShell.menus();
  const auto color = findItem(cecMenus[1], "runtime.colorToggle");
  ASSERT_NE(color, cecMenus[1].items.end());
  EXPECT_FALSE(color->disabled);
  EXPECT_EQ(findItem(cecMenus[1], "runtime.basicVersion"), cecMenus[1].items.end());
  EXPECT_TRUE(cecShell.runShortcut("Ctrl+F12"));
  EXPECT_NE(cec.last("runtime.setColorSwitch"), nullptr);
  cecShell.detachModules();
  // 裕兴 BS2in1：“BASIC 版本”子菜单出现，两档单选当前档位带勾，选中另一档设给核心；没有“彩色显示”
  RuntimeFixture bs2;
  auto bs2Status = statusJson("on", "running", "yuxingbs2");
  bs2Status["basicVersionSwitch"] = true;
  bs2Status["basicVersion"] = 0;
  bs2.reply("runtime.status", bs2Status);
  bs2.reply("runtime.setBasicVersion", {{"version", 1}});
  bs2.reply("runtime.reset", {{"state", {{"power", "on"}, {"mode", "running"}}}});
  logic::ShellController bs2Shell(logic::buildShellRegistry({logic::createShellModule(bs2.state), logic::createRuntimeModule(bs2.controller)}), window, dialogs, notifier, bs2.state, dropped, timer);
  bs2Shell.attachModules();
  const auto bs2Menus = bs2Shell.menus();
  EXPECT_EQ(findItem(bs2Menus[1], "runtime.colorToggle"), bs2Menus[1].items.end());
  EXPECT_FALSE(bs2Shell.runShortcut("Ctrl+F12")) << "没有彩色/单色开关，快捷键不认领";
  const auto basic = findItem(bs2Menus[1], "runtime.basicVersion");
  ASSERT_NE(basic, bs2Menus[1].items.end());
  EXPECT_EQ(basic->label, "BASIC 版本");
  ASSERT_EQ(basic->items.size(), 2U);
  EXPECT_EQ(basic->items[0].label, "BS.2A");
  EXPECT_TRUE(basic->items[0].radio);
  EXPECT_TRUE(basic->items[0].checked.value()) << "当前档位带勾";
  EXPECT_EQ(basic->items[1].label, "BS PLUS");
  EXPECT_FALSE(basic->items[1].checked.value());
  bs2Shell.selectMenuItem("runtime.basicVersion.1");
  ASSERT_NE(bs2.last("runtime.setBasicVersion"), nullptr);
  EXPECT_EQ(bs2.last("runtime.setBasicVersion")->params, json({{"version", 1}}));
  bs2Shell.detachModules();
}

TEST(RuntimeController, SelectAndBootRemembersTheMachineAndBootsIt) {
  RuntimeFixture f;
  f.reply("runtime.status", statusJson("on", "running", "sb97"));
  f.attach();
  f.controller.selectAndBootMachine("sb2000");
  ASSERT_EQ(f.count("machines.boot"), 1);
  EXPECT_EQ(f.last("machines.boot")->params, json({{"machine", "sb2000"}}));
  EXPECT_EQ(f.controller.selectedMachine(), "sb2000");
  EXPECT_EQ(f.state.layoutUpdates, 1);
  EXPECT_GE(f.focusCalls, 1);
}

TEST(RuntimeController, SelectingTheRunningCheckedMachineAgainDoesNothing) {
  for (const char* mode : {"running", "paused"}) {
    RuntimeFixture f;
    f.state.state.layout.selectedMachine = "sb2000";
    f.reply("runtime.status", statusJson("on", mode, "sb2000"));
    f.attach();
    f.controller.selectAndBootMachine("sb2000");
    EXPECT_EQ(f.count("machines.boot"), 0) << mode;
    EXPECT_EQ(f.state.layoutUpdates, 0) << mode;
    // 点别的机型照常立即开机，并记住新点的
    f.controller.selectAndBootMachine("sb97");
    EXPECT_EQ(f.count("machines.boot"), 1) << mode;
    EXPECT_EQ(f.controller.selectedMachine(), "sb97") << mode;
  }
}

TEST(RuntimeController, SelectingTheCheckedMachineAfterPowerOffBootsIt) {
  RuntimeFixture f;
  f.state.state.layout.selectedMachine = "sb2000";
  f.reply("runtime.status", statusJson("off", "paused", "sb2000"));
  f.attach();
  f.controller.selectAndBootMachine("sb2000");
  EXPECT_EQ(f.count("machines.boot"), 1);
}

TEST(RuntimeController, BootFailureIsNotifiedAndTheChoiceIsStillRemembered) {
  RuntimeFixture f;
  f.fail("machines.boot", "ROM 不合格");
  f.attach();
  f.controller.selectAndBootMachine("sb2000");
  ASSERT_EQ(f.shell.notices.size(), 1U);
  EXPECT_EQ(f.shell.notices[0].first, "开机失败：ROM 不合格");
  EXPECT_EQ(f.shell.notices[0].second, contracts::NotificationLevel::Error);
  EXPECT_EQ(f.controller.selectedMachine(), "sb2000");
}

TEST(RuntimeController, ReusesTheSavedMachineOfTheLastRun) {
  RuntimeFixture f;
  f.state.state.layout.selectedMachine = "sb2000";
  f.attach();
  EXPECT_EQ(f.controller.selectedMachine(), "sb2000");
  EXPECT_EQ(f.state.layoutUpdates, 0);
}

TEST(RuntimeController, PowerWithClassicSelectedNeedsALoadedCartridge) {
  RuntimeFixture f;
  f.attach();
  f.controller.togglePower();
  EXPECT_EQ(f.count("runtime.powerOn"), 0);
  EXPECT_EQ(f.count("machines.boot"), 0);
  f.reply("runtime.status", statusJson("off", "paused", "fc", false, "a.nes"));
  f.core.emitEvent("runtime.stateChanged", json::object());
  f.controller.togglePower();
  ASSERT_EQ(f.count("runtime.powerOn"), 1);
  EXPECT_EQ(f.last("runtime.powerOn")->params, json({{"resume", true}}));
}

TEST(RuntimeController, PowerWhenOnTurnsItOffAndAMachineBootsWithItsRom) {
  RuntimeFixture f;
  f.reply("runtime.status", statusJson("on", "running", "fc", false, "a.nes"));
  f.attach();
  f.controller.togglePower();
  EXPECT_EQ(f.count("runtime.powerOff"), 1);
  RuntimeFixture g;
  g.state.state.layout.selectedMachine = "sb2000";
  g.attach();
  g.controller.togglePower();
  EXPECT_EQ(g.count("machines.boot"), 1);
  // 没有 ROM 的机型不发请求
  RuntimeFixture h;
  h.state.state.layout.selectedMachine = "sb97";
  h.attach();
  h.controller.togglePower();
  EXPECT_EQ(h.count("machines.boot"), 0);
}

TEST(RuntimeController, PowerFailureIsNotifiedAndTheStateIsReadAgain) {
  RuntimeFixture f;
  f.reply("runtime.status", statusJson("on", "running", "fc", false, "a.nes"));
  f.fail("runtime.powerOff", "机器忙");
  f.attach();
  const int before = f.count("runtime.status");
  f.controller.togglePower();
  ASSERT_EQ(f.shell.notices.size(), 1U);
  EXPECT_EQ(f.shell.notices[0].first, "断电失败：机器忙");
  EXPECT_EQ(f.count("runtime.status"), before + 1);
}

TEST(RuntimeController, PauseResumeAndResetsOnlyWorkWhenPoweredOn) {
  RuntimeFixture f;
  f.reply("runtime.status", statusJson("on", "running", "fc", false, "a.nes"));
  f.attach();
  f.controller.togglePause();
  EXPECT_EQ(f.count("runtime.pause"), 1);
  f.reply("runtime.status", statusJson("on", "paused", "fc", false, "a.nes"));
  f.core.emitEvent("runtime.stateChanged", json::object());
  f.controller.togglePause();
  EXPECT_EQ(f.count("runtime.resume"), 1);
  f.controller.softReset();
  f.controller.hardReset();
  EXPECT_EQ(f.last("runtime.reset")->params, json({{"kind", "hard"}}));
  EXPECT_EQ(f.count("runtime.reset"), 2);

  RuntimeFixture off;
  off.reply("runtime.status", statusJson("off", "paused", "fc", false, "a.nes"));
  off.attach();
  off.controller.togglePause();
  off.controller.softReset();
  off.controller.hardReset();
  EXPECT_EQ(off.count("runtime.pause") + off.count("runtime.resume") + off.count("runtime.reset"), 0);
  off.controller.ejectCartridge();
  EXPECT_EQ(off.count("cartridges.eject"), 1);

  RuntimeFixture none;
  none.attach();
  none.controller.ejectCartridge();
  EXPECT_EQ(none.count("cartridges.eject"), 0);
}

TEST(RuntimeController, OpeningACartridgeRefreshesTheRecentListAndFollowsTheLoadedEvent) {
  RuntimeFixture f;
  f.state.state.layout.selectedMachine = "sb2000";
  f.attach();
  const int recentBefore = f.count("cartridges.recent");
  f.controller.openCartridge();
  EXPECT_EQ(f.last("cartridges.open")->params, json::object());
  EXPECT_EQ(f.count("cartridges.recent"), recentBefore + 1);
  // 装入成功的事件：已选机型回到经典 FC 并保存
  f.core.emitEvent("cartridges.loaded", json::object());
  EXPECT_EQ(f.controller.selectedMachine(), "fc");
  EXPECT_EQ(f.state.state.layout.selectedMachine, std::optional<std::string>("fc"));
}

TEST(RuntimeController, LoadingACartridgeSelectsTheMachineTheCoreReports) {
  /* 卡带插进通电中的 Bit 79：已选机型是 Bit 79，不是经典 FC。 */
  RuntimeFixture into;
  into.controller.selectMachine("bit79");
  into.reply("runtime.status", statusJson("on", "running", "bit79", false, "a.nes"));
  into.attach();
  into.core.emitEvent("cartridges.loaded", json::object());
  EXPECT_EQ(into.controller.selectedMachine(), "bit79");
  EXPECT_EQ(into.state.state.layout.selectedMachine, std::optional<std::string>("bit79"));

  /* Bit 79 断电时打开卡带：核心按经典 FC 装配，已选机型回到经典 FC。 */
  RuntimeFixture off;
  off.controller.selectMachine("bit79");
  off.reply("runtime.status", statusJson("on", "running", "fc", false, "a.nes"));
  off.attach();
  off.core.emitEvent("cartridges.loaded", json::object());
  EXPECT_EQ(off.controller.selectedMachine(), "fc");
  EXPECT_EQ(off.state.state.layout.selectedMachine, std::optional<std::string>("fc"));
}

TEST(RuntimeController, DroppedAndRecentCartridgesCarryTheirIds) {
  RuntimeFixture f;
  f.attach();
  f.controller.openDroppedCartridge(7);
  EXPECT_EQ(f.last("cartridges.open")->params, json({{"droppedId", 7}}));
  f.controller.openRecent(2);
  EXPECT_EQ(f.last("cartridges.openRecent")->params, json({{"id", 2}}));
  f.fail("cartridges.openRecent", "文件已不存在");
  f.controller.openRecent(2);
  ASSERT_EQ(f.shell.notices.size(), 1U);
  EXPECT_EQ(f.shell.notices[0].first, "打开卡带失败：文件已不存在");
}

TEST(RuntimeController, ExportingAPackageAsksForASavePathWithTheCartridgeName) {
  RuntimeFixture f;
  f.reply("runtime.status", statusJson("on", "running", "fc", false, "D:\\roms\\game.nes"));
  f.attach();
  f.reply("cartridges.openExportFile", {{"canceled", false}});
  f.controller.exportPackage();
  EXPECT_EQ(f.last("cartridges.openExportFile")->params, json({{"name", "game.nes"}}));
  ASSERT_EQ(f.shell.notices.size(), 1U);
  EXPECT_EQ(f.shell.notices[0].first, "已导出游戏包");

  /* 取消时不提示；失败时报错；没有卡带时不发请求。 */
  f.reply("cartridges.openExportFile", {{"canceled", true}});
  f.controller.exportPackage();
  EXPECT_EQ(f.shell.notices.size(), 1U);
  f.fail("cartridges.openExportFile", "卡槽是空的");
  f.controller.exportPackage();
  ASSERT_EQ(f.shell.notices.size(), 2U);
  EXPECT_EQ(f.shell.notices[1].first, "导出游戏包失败：卡槽是空的");

  RuntimeFixture none;
  none.attach();
  none.controller.exportPackage();
  EXPECT_EQ(none.count("cartridges.openExportFile"), 0);
}

TEST(RuntimeController, ClearingTheRecentListAsksTheShellAndRefreshesTheList) {
  RuntimeFixture f;
  f.attach();
  const int recentBefore = f.count("cartridges.recent");
  f.controller.clearRecent();
  EXPECT_EQ(f.last("cartridges.clearRecent")->params, json::object());
  EXPECT_EQ(f.count("cartridges.recent"), recentBefore + 1);
}

TEST(RuntimeController, VolumeIsClampedAndTheCoreValueWins) {
  RuntimeFixture f;
  f.attach();
  f.reply("output.setVolume", {{"volume", 100}, {"muted", false}});
  f.controller.setVolume(150);
  EXPECT_EQ(f.last("output.setVolume")->params, json({{"volume", 100}}));
  f.reply("output.setVolume", {{"volume", 40}, {"muted", false}});
  f.controller.setVolume(-5);
  EXPECT_EQ(f.last("output.setVolume")->params, json({{"volume", 0}}));
  EXPECT_EQ(f.controller.view().volume, 40);
}

TEST(RuntimeController, MuteKeepsTheVolumeAndFailuresAreNotified) {
  RuntimeFixture f;
  f.attach();
  f.reply("output.setVolume", {{"volume", 80}, {"muted", true}});
  f.controller.toggleMute();
  EXPECT_EQ(f.last("output.setVolume")->params, json({{"muted", true}}));
  EXPECT_TRUE(f.controller.view().muted);
  EXPECT_EQ(f.controller.view().volume, 80);
  f.fail("output.setVolume", "声音设备不可用");
  f.controller.toggleMute();
  EXPECT_EQ(f.shell.notices.back().first, "调整音量失败：声音设备不可用");
}

TEST(RuntimeController, DisplaySettingsFollowThePreferences) {
  RuntimeFixture f;
  f.reply("preferences.list", {{"settings", json::array({{{"id", "display.scaling"}, {"value", "integer"}},
                                                        {{"id", "display.showAllLines"}, {"value", false}},
                                                        {{"id", "display.showStartupStatus"}, {"value", false}},
                                                        {{"id", "input.captureMouse"}, {"value", false}}})}});
  f.attach();
  const auto view = f.controller.view();
  EXPECT_EQ(view.screen.scaling, shared::ScreenScaling::Integer);
  EXPECT_FALSE(view.screen.showAllLines);
  EXPECT_FALSE(view.screen.showStartupStatus);
  EXPECT_FALSE(view.screen.captureMouse);
  // 其他地方改了取值同样跟随
  f.core.emitEvent("preferences.changed", {{"id", "display.scaling"}, {"value", "fit"}});
  EXPECT_EQ(f.controller.view().screen.scaling, shared::ScreenScaling::Fit);
  f.core.emitEvent("preferences.changed", {{"id", "display.showStartupStatus"}, {"value", true}});
  EXPECT_TRUE(f.controller.view().screen.showStartupStatus);
}

TEST(RuntimeController, ViewCarriesTheActualRegionAndSpeedForTheScreenOverlay) {
  RuntimeFixture f;
  auto status = statusJson("on", "running", "fc");
  status["region"] = "pal";
  status["speed"] = 200;
  f.reply("runtime.status", status);
  f.attach();
  auto view = f.controller.view();
  EXPECT_EQ(view.regionLabel, "PAL（50 Hz）") << "用实际生效的制式，不用手动选择";
  EXPECT_EQ(view.speedLabel, "200%");
  EXPECT_TRUE(view.speedPinned);
  status["speed"] = 100;
  f.reply("runtime.status", status);
  f.core.emitEvent("runtime.stateChanged", {{"reason", "speed"}});
  view = f.controller.view();
  EXPECT_EQ(view.speedLabel, "100%");
  EXPECT_FALSE(view.speedPinned);
  EXPECT_EQ(view.speedChangeCount, 1U) << "调回 100% 也计数，画面据此限时显示速度";
  status["maxSpeed"] = true;
  f.reply("runtime.status", status);
  f.core.emitEvent("runtime.stateChanged", {{"reason", "speed"}});
  view = f.controller.view();
  EXPECT_EQ(view.speedLabel, "不限速");
  EXPECT_TRUE(view.speedPinned) << "不限速也算非正常速度";
}

TEST(RuntimeController, FamilyKeyboardIsReadFromAndSetThroughTheInputRequests) {
  RuntimeFixture f;
  f.reply("input.getFamilyKeyboard", {{"connected", true}});
  f.attach();
  EXPECT_TRUE(f.controller.familyKeyboard());
  // 调试服务或别处改了状态，核心发事件，跟着变
  f.core.emitEvent("input.familyKeyboardChanged", {{"connected", false}});
  EXPECT_FALSE(f.controller.familyKeyboard());
  // 菜单勾选发请求，状态以核心的回复为准
  f.reply("input.setFamilyKeyboard", {{"connected", true}});
  f.controller.toggleFamilyKeyboard();
  EXPECT_EQ(f.last("input.setFamilyKeyboard")->params, json({{"connected", true}}));
  EXPECT_TRUE(f.controller.familyKeyboard());
  f.reply("input.setFamilyKeyboard", {{"connected", false}});
  f.controller.toggleFamilyKeyboard();
  EXPECT_EQ(f.last("input.setFamilyKeyboard")->params, json({{"connected", false}}));
  EXPECT_FALSE(f.controller.familyKeyboard());
  f.fail("input.setFamilyKeyboard", "写不进去");
  f.controller.toggleFamilyKeyboard();
  EXPECT_EQ(f.shell.notices.back().first, "设置 Family BASIC 键盘失败：写不进去");
  EXPECT_FALSE(f.controller.familyKeyboard());
  // 不相关的首选项变化不影响它
  f.core.emitEvent("input.familyKeyboardChanged", {{"connected", true}});
  f.core.emitEvent("preferences.changed", {{"id", "display.scaling"}, {"value", "fit"}});
  EXPECT_TRUE(f.controller.familyKeyboard());
}

TEST(RuntimeController, TypingTheClipboardSendsItsTextToTheCoreAndASecondCallStopsTheTyping) {
  RuntimeFixture f;
  f.reply("runtime.status", statusJson("on", "running", "sb2000"));
  f.reply("input.typeText", {{"active", true}});
  f.attach();
  f.controller.setClipboardReader([] { return std::optional<std::string>("print \"hello\""); });
  f.controller.typeClipboardText();
  EXPECT_EQ(f.last("input.typeText")->params, json({{"text", "print \"hello\""}}));
  EXPECT_EQ(f.focusCalls, 1) << "操作后焦点回到画面";
  // 正在输入时再按是停止：不再读剪贴板，发的文字为空
  f.controller.setClipboardReader([] { return std::optional<std::string>(); });
  f.reply("input.typeText", {{"active", false}});
  f.controller.typeClipboardText();
  EXPECT_EQ(f.count("input.typeText"), 2);
  EXPECT_EQ(f.last("input.typeText")->params, json({{"text", ""}}));
  EXPECT_TRUE(f.shell.notices.empty());
}

TEST(RuntimeController, TypingTheClipboardNotifiesWhenThereIsNoTextOrTheCoreRefuses) {
  RuntimeFixture f;
  f.reply("runtime.status", statusJson("on", "running", "fc", false, "a.nes"));
  f.attach();
  f.controller.setClipboardReader([] { return std::optional<std::string>(); });
  f.controller.typeClipboardText();
  ASSERT_EQ(f.shell.notices.size(), 1U);
  EXPECT_EQ(f.shell.notices[0].first, "剪贴板里没有文字");
  EXPECT_EQ(f.shell.notices[0].second, contracts::NotificationLevel::Warning);
  EXPECT_EQ(f.count("input.typeText"), 0);
  f.controller.setClipboardReader([] { return std::optional<std::string>("abc"); });
  f.fail("input.typeText", "没有键盘");
  f.controller.typeClipboardText();
  EXPECT_EQ(f.shell.notices.back().first, "输入剪贴板文字失败：没有键盘");
}

TEST(RuntimeController, TypingTheClipboardDoesNothingWhenThePowerIsOffOrThereIsNoClipboardReader) {
  RuntimeFixture off;
  off.reply("runtime.status", statusJson("off", "paused", "sb2000"));
  off.attach();
  off.controller.setClipboardReader([] { return std::optional<std::string>("abc"); });
  EXPECT_FALSE(off.controller.typingAvailable());
  off.controller.typeClipboardText();
  EXPECT_EQ(off.count("input.typeText"), 0);
  EXPECT_TRUE(off.shell.notices.empty());

  RuntimeFixture noReader;
  noReader.reply("runtime.status", statusJson("on", "running", "sb2000"));
  noReader.attach();
  EXPECT_TRUE(noReader.controller.typingAvailable());
  noReader.controller.typeClipboardText();
  EXPECT_EQ(noReader.count("input.typeText"), 0);
}

TEST(RuntimeController, TheTypingFinishedEventIsNotifiedWithTheCounts) {
  RuntimeFixture f;
  f.reply("runtime.status", statusJson("on", "running", "sb2000"));
  f.attach();
  f.core.emitEvent("input.typingFinished", {{"typed", 12}, {"skipped", 0}, {"aborted", false}});
  EXPECT_EQ(f.shell.notices.back().first, "已输入 12 个字符");
  EXPECT_EQ(f.shell.notices.back().second, contracts::NotificationLevel::Info);
  f.core.emitEvent("input.typingFinished", {{"typed", 0}, {"skipped", 2}, {"aborted", false}});
  EXPECT_EQ(f.shell.notices.back().second, contracts::NotificationLevel::Warning) << "一个字符也没敲用警告";
  // 结束后不再算“正在输入”：下一次按键要重新读剪贴板
  f.reply("input.typeText", {{"active", true}});
  f.controller.setClipboardReader([] { return std::optional<std::string>("x"); });
  f.controller.typeClipboardText();
  f.core.emitEvent("input.typingFinished", {{"typed", 1}, {"skipped", 0}, {"aborted", false}});
  f.controller.typeClipboardText();
  EXPECT_EQ(f.last("input.typeText")->params, json({{"text", "x"}}));
}

TEST(RuntimeRules, TheTypingFinishedTextTellsTypedSkippedAndStopped) {
  EXPECT_EQ(logic::typingFinishedText(12, 0, false), "已输入 12 个字符");
  EXPECT_EQ(logic::typingFinishedText(12, 3, false), "已输入 12 个字符，跳过 3 个不能输入的字符");
  EXPECT_EQ(logic::typingFinishedText(5, 0, true), "已停止输入，已输入 5 个字符");
  EXPECT_EQ(logic::typingFinishedText(0, 2, false), "没有可以输入的字符，跳过 2 个不能输入的字符");
}

TEST(RuntimeController, ScreenFilterAndTvEffectAreKeptInTheShellStateAndNotInThePreferences) {
  RuntimeFixture f;
  f.state.state.layout.screenFilter = shared::ScreenFilter::Smooth;
  f.state.state.layout.tvEffect = shared::TvEffect::Ntsc;
  f.reply("preferences.list", {{"settings", json::array({{{"id", "display.scaling"}, {"value", "integer"}}})}});
  f.attach();
  // 启动时沿用上次保存的，读首选项不会把它们冲掉
  EXPECT_EQ(f.controller.view().screen.filter, shared::ScreenFilter::Smooth);
  EXPECT_EQ(f.controller.view().screen.tvEffect, shared::TvEffect::Ntsc);
  int changes = 0;
  const auto stop = f.controller.subscribe([&changes] { ++changes; });
  const int saved = f.state.layoutUpdates;
  f.controller.setScreenFilter(shared::ScreenFilter::Pixel);
  EXPECT_EQ(f.controller.view().screen.filter, shared::ScreenFilter::Pixel);
  EXPECT_EQ(f.state.state.layout.screenFilter, shared::ScreenFilter::Pixel);
  f.controller.setTvEffect(shared::TvEffect::CrtFlat);
  EXPECT_EQ(f.controller.view().screen.tvEffect, shared::TvEffect::CrtFlat);
  EXPECT_EQ(f.state.state.layout.tvEffect, shared::TvEffect::CrtFlat);
  EXPECT_EQ(f.state.layoutUpdates, saved + 2);
  EXPECT_EQ(changes, 2);
  // 取值没有变化时不保存也不通知
  f.controller.setScreenFilter(shared::ScreenFilter::Pixel);
  f.controller.setTvEffect(shared::TvEffect::CrtFlat);
  EXPECT_EQ(f.state.layoutUpdates, saved + 2);
  EXPECT_EQ(changes, 2);
  f.core.emitEvent("preferences.changed", {{"id", "display.scaling"}, {"value", "fit"}});
  EXPECT_EQ(f.controller.view().screen.filter, shared::ScreenFilter::Pixel);
  EXPECT_EQ(f.controller.view().screen.tvEffect, shared::TvEffect::CrtFlat);
  stop();
}

TEST(RuntimeController, ScreenAspectIsKeptInTheShellStateAndNotInThePreferences) {
  RuntimeFixture f;
  f.state.state.layout.screenAspect = shared::ScreenAspect::Ratio4x3;
  f.attach();
  // 启动时沿用上次保存的，读首选项不会把它冲掉
  EXPECT_EQ(f.controller.view().screen.aspect, shared::ScreenAspect::Ratio4x3);
  int changes = 0;
  const auto stop = f.controller.subscribe([&changes] { ++changes; });
  const int saved = f.state.layoutUpdates;
  f.controller.setScreenAspect(shared::ScreenAspect::Ratio8x7);
  EXPECT_EQ(f.controller.view().screen.aspect, shared::ScreenAspect::Ratio8x7);
  EXPECT_EQ(f.state.state.layout.screenAspect, shared::ScreenAspect::Ratio8x7);
  EXPECT_EQ(f.state.layoutUpdates, saved + 1);
  EXPECT_EQ(changes, 1);
  // 取值没有变化时不保存也不通知
  f.controller.setScreenAspect(shared::ScreenAspect::Ratio8x7);
  EXPECT_EQ(f.state.layoutUpdates, saved + 1);
  EXPECT_EQ(changes, 1);
  // 首选项里没有画面比例，读到同名的项也不影响它
  f.core.emitEvent("preferences.changed", {{"id", "display.aspect"}, {"value", "4:3"}});
  EXPECT_EQ(f.controller.view().screen.aspect, shared::ScreenAspect::Ratio8x7);
  stop();
}

TEST(RuntimeController, ScreenColorIsKeptInTheShellStateAndNotInThePreferences) {
  RuntimeFixture f;
  f.state.state.layout.screenColor = shared::ScreenColor::Green;
  f.reply("preferences.list", {{"settings", json::array({{{"id", "display.scaling"}, {"value", "integer"}}})}});
  f.attach();
  // 启动时沿用上次保存的，读首选项不会把它冲掉
  EXPECT_EQ(f.controller.view().screen.color, shared::ScreenColor::Green);
  int changes = 0;
  const auto stop = f.controller.subscribe([&changes] { ++changes; });
  const int saved = f.state.layoutUpdates;
  f.controller.setScreenColor(shared::ScreenColor::Color);
  EXPECT_EQ(f.controller.view().screen.color, shared::ScreenColor::Color);
  EXPECT_EQ(f.state.state.layout.screenColor, shared::ScreenColor::Color);
  EXPECT_EQ(f.state.layoutUpdates, saved + 1);
  EXPECT_EQ(changes, 1);
  // 取值没有变化时不保存也不通知
  f.controller.setScreenColor(shared::ScreenColor::Color);
  EXPECT_EQ(f.state.layoutUpdates, saved + 1);
  EXPECT_EQ(changes, 1);
  f.core.emitEvent("preferences.changed", {{"id", "display.scaling"}, {"value", "fit"}});
  EXPECT_EQ(f.controller.view().screen.color, shared::ScreenColor::Color);
  stop();
}

TEST(RuntimeController, ShowFpsIsKeptInTheShellStateAndNotInThePreferences) {
  RuntimeFixture f;
  f.attach();
  EXPECT_FALSE(f.controller.view().showFps) << "出厂默认不显示";
  int changes = 0;
  const auto stop = f.controller.subscribe([&changes] { ++changes; });
  const int saved = f.state.layoutUpdates;
  f.controller.toggleShowFps();
  EXPECT_TRUE(f.controller.view().showFps);
  EXPECT_TRUE(f.state.state.layout.showFps);
  EXPECT_EQ(f.state.layoutUpdates, saved + 1);
  EXPECT_EQ(changes, 1);
  EXPECT_EQ(f.count("preferences.set"), 0);
  f.controller.toggleShowFps();
  EXPECT_FALSE(f.state.state.layout.showFps);
  stop();
}

TEST(RuntimeRules, TheSpeedFieldsAreParsedAndTheStepsGoOneAtATime) {
  auto result = statusJson("on", "running", "fc");
  result.erase("speed");
  EXPECT_EQ(logic::parseRuntimeStatus(result)->speedPercent, 100) << "核心没给时按 1 倍";
  EXPECT_FALSE(logic::parseRuntimeStatus(result)->maxSpeed);
  result["speed"] = 300;
  result["maxSpeed"] = true;
  EXPECT_EQ(logic::parseRuntimeStatus(result)->speedPercent, 300);
  EXPECT_TRUE(logic::parseRuntimeStatus(result)->maxSpeed);
  EXPECT_EQ(logic::fasterSpeed(75), 100);
  EXPECT_EQ(logic::fasterSpeed(100), 200);
  EXPECT_EQ(logic::fasterSpeed(250), 300) << "不在档位上时去往下一个更快的档位";
  EXPECT_EQ(logic::fasterSpeed(500), 600);
  EXPECT_FALSE(logic::fasterSpeed(600).has_value());
  EXPECT_FALSE(logic::fasterSpeed(1000).has_value());
  EXPECT_EQ(logic::slowerSpeed(100), 75);
  EXPECT_EQ(logic::slowerSpeed(75), 50);
  EXPECT_EQ(logic::slowerSpeed(50), 25);
  EXPECT_EQ(logic::slowerSpeed(25), 10);
  EXPECT_EQ(logic::slowerSpeed(200), 100);
  EXPECT_EQ(logic::slowerSpeed(450), 400);
  EXPECT_EQ(logic::slowerSpeed(1000), 600) << "调试里设得比最快一档还快时，减速回到最快一档";
  EXPECT_FALSE(logic::slowerSpeed(10).has_value());
}

TEST(RuntimeController, SpeedGoesThroughTheCoreOneStepAtATimeAndTheChosenStepIsSaved) {
  RuntimeFixture f;
  auto status = statusJson("on", "running", "fc", false, "a.nes");
  status["speed"] = 100;
  f.reply("runtime.status", status);
  f.reply("runtime.setSpeed", json::object());
  f.attach();
  EXPECT_EQ(f.controller.speedPercent(), 100);
  EXPECT_TRUE(f.controller.speedIs(100));
  const int saved = f.state.layoutUpdates;
  f.controller.setSpeed(100);
  EXPECT_EQ(f.count("runtime.setSpeed"), 0) << "已经是这一档时什么都不做";
  EXPECT_EQ(f.state.layoutUpdates, saved);
  status["speed"] = 200;
  f.reply("runtime.status", status);
  f.controller.speedUp();
  ASSERT_NE(f.last("runtime.setSpeed"), nullptr);
  EXPECT_EQ(f.last("runtime.setSpeed")->params, json({{"percent", 200}}));
  EXPECT_EQ(f.controller.speedPercent(), 200) << "发完请求重新读状态";
  EXPECT_EQ(f.state.state.layout.speedPercent, 200) << "选的档位保存到外壳设置";
  EXPECT_EQ(f.state.layoutUpdates, saved + 1);
  status["speed"] = 300;
  f.reply("runtime.status", status);
  f.controller.speedUp();
  EXPECT_EQ(f.last("runtime.setSpeed")->params, json({{"percent", 300}}));
  EXPECT_EQ(f.state.state.layout.speedPercent, 300);
  status["speed"] = 600;
  f.reply("runtime.status", status);
  f.controller.setSpeed(600);
  EXPECT_EQ(f.last("runtime.setSpeed")->params, json({{"percent", 600}}));
  EXPECT_EQ(f.state.state.layout.speedPercent, 600);
  const int calls = f.count("runtime.setSpeed");
  f.controller.speedUp();
  EXPECT_EQ(f.count("runtime.setSpeed"), calls) << "已经最快时什么都不做";
  f.controller.speedDown();
  EXPECT_EQ(f.last("runtime.setSpeed")->params, json({{"percent", 500}}));
  EXPECT_EQ(f.state.state.layout.speedPercent, 500);
  f.fail("runtime.setSpeed", "核心没有答复");
  f.controller.setSpeed(200);
  EXPECT_EQ(f.shell.notices.back().first, "调速失败：核心没有答复");
  f.controller.setSpeed(1000);
  EXPECT_EQ(f.state.state.layout.speedPercent, 200) << "不在档位范围里的速度不保存";
}

TEST(RuntimeController, SpeedSlowsBelow100AndTheLowestStepIsSaved) {
  RuntimeFixture f;
  auto status = statusJson("on", "running", "fc", false, "a.nes");
  status["speed"] = 100;
  f.reply("runtime.status", status);
  f.reply("runtime.setSpeed", json::object());
  f.attach();
  f.controller.speedDown();
  EXPECT_EQ(f.last("runtime.setSpeed")->params, json({{"percent", 75}}));
  for (const auto [current, target] : {std::pair<int, int>{75, 50}, {50, 25}, {25, 10}}) {
    status["speed"] = current;
    f.reply("runtime.status", status);
    f.controller.speedDown();
    EXPECT_EQ(f.last("runtime.setSpeed")->params, json({{"percent", target}}));
  }
  EXPECT_EQ(f.state.state.layout.speedPercent, 10);
  const int calls = f.count("runtime.setSpeed");
  f.controller.speedDown();
  EXPECT_EQ(f.count("runtime.setSpeed"), calls) << "10% 已经是最慢挡位";
}

TEST(RuntimeController, TheSavedSpeedIsSentWhenTheCoreIsReadyAndAfterEachCoreRestart) {
  RuntimeFixture f;
  f.state.state.layout.speedPercent = 300;
  f.attach();
  EXPECT_EQ(f.count("runtime.setSpeed"), 0) << "核心还没就绪，等它就绪再发";
  f.core.setState(contracts::CoreState::Running);
  ASSERT_EQ(f.count("runtime.setSpeed"), 1);
  EXPECT_EQ(f.last("runtime.setSpeed")->params, json({{"percent", 300}}));
  f.core.setState(contracts::CoreState::Starting);
  f.core.setState(contracts::CoreState::Running);
  EXPECT_EQ(f.count("runtime.setSpeed"), 2) << "核心重启后速度回到 100，要再送一次";
  f.fail("runtime.setSpeed", "核心没有答复");
  f.core.setState(contracts::CoreState::Starting);
  f.core.setState(contracts::CoreState::Running);
  EXPECT_EQ(f.shell.notices.back().first, "恢复运行速度失败：核心没有答复");
}

TEST(RuntimeController, TheSavedSpeedIsSentAtOnceWhenTheCoreIsAlreadyReadyAndNothingIsSentFor100) {
  RuntimeFixture f;
  f.core.setState(contracts::CoreState::Running);
  f.attach();
  EXPECT_EQ(f.count("runtime.setSpeed"), 0) << "保存的是 100 时不用发";
  f.detach();
  f.state.state.layout.speedPercent = 500;
  f.attach();
  ASSERT_EQ(f.count("runtime.setSpeed"), 1);
  EXPECT_EQ(f.last("runtime.setSpeed")->params, json({{"percent", 500}}));
}

TEST(RuntimeController, SpeedIsNotChangedWithoutAnAttachedShell) {
  RuntimeFixture f;
  f.controller.setSpeed(200);
  EXPECT_EQ(f.count("runtime.setSpeed"), 0);
}

TEST(RuntimeController, MovieRecordingPlaybackRewindAndFrameStepUseTheCoreRequests) {
  RuntimeFixture f;
  auto status = statusJson("on", "paused", "fc", false, "a.nes");
  status["stateSupported"] = true;
  f.reply("runtime.status", status);
  const json idle = {{"movie", {{"mode", "idle"}, {"frame", 0}, {"events", 0}, {"frames", 0}, {"stored", false}}}};
  f.reply("movie.status", idle);
  f.attach();
  EXPECT_FALSE(f.controller.view().controls.moviePlay);
  EXPECT_TRUE(f.controller.view().controls.movieRecord);

  f.reply("movie.record", {{"movie", {{"mode", "recording"}, {"frame", 0}, {"events", 0}, {"frames", 0}, {"stored", false}}}});
  f.reply("movie.status", {{"movie", {{"mode", "recording"}, {"frame", 0}, {"events", 0}, {"frames", 0}, {"stored", false}}}});
  f.controller.toggleMovieRecording();
  EXPECT_EQ(f.last("movie.record")->params, json({{"restart", false}}));
  EXPECT_EQ(f.controller.view().movie.mode, "recording");
  f.reply("movie.stop", {{"movie", {{"mode", "idle"}, {"frame", 0}, {"events", 2}, {"frames", 30}, {"stored", true}}}});
  f.reply("movie.status", {{"movie", {{"mode", "idle"}, {"frame", 0}, {"events", 2}, {"frames", 30}, {"stored", true}}}});
  f.controller.toggleMovieRecording();
  EXPECT_TRUE(f.controller.view().movie.stored);
  EXPECT_TRUE(f.controller.view().controls.moviePlay);

  f.reply("movie.play", {{"movie", {{"mode", "playing"}, {"frame", 0}, {"events", 2}, {"frames", 30}, {"stored", true}}}});
  f.reply("movie.status", {{"movie", {{"mode", "playing"}, {"frame", 0}, {"events", 2}, {"frames", 30}, {"stored", true}}}});
  f.controller.toggleMoviePlayback();
  EXPECT_EQ(f.last("movie.play")->params, json({{"restart", false}}));
  EXPECT_EQ(f.controller.view().movie.mode, "playing");

  f.controller.setStepFrames(10);
  f.reply("runtime.step", json::object());
  f.controller.stepForward();
  EXPECT_EQ(f.last("runtime.step")->params, json({{"unit", "frame"}, {"count", 10}}));
  f.reply("runtime.rewind", json::object());
  f.controller.rewind();
  EXPECT_EQ(f.last("runtime.rewind")->params, json({{"seconds", 3}}));
  EXPECT_EQ(f.shell.notices.back().first, "已后退 3 秒");
  f.reply("movie.status", {{"movie", {{"mode", "idle"}, {"frame", 0}, {"events", 2}, {"frames", 30}, {"stored", true}}}});
  f.core.emitEvent("movie.changed", json::object());
  EXPECT_TRUE(f.controller.view().movie.stored) << "调试工具改变录像后面板也刷新";
  status["mode"] = "running";
  f.reply("runtime.status", status);
  f.core.emitEvent("runtime.stateChanged", {{"reason", "resume"}});
  EXPECT_FALSE(f.controller.view().controls.step) << "逐帧运行与帧数选择只在暂停时可用";
}

TEST(RuntimeController, AStaleStopReplyIsReplacedByTheActualMovieStatus) {
  RuntimeFixture f;
  f.reply("runtime.status", statusJson("on", "paused", "fc", false, "a.nes"));
  const json recording = {{"movie", {{"mode", "recording"}, {"frame", 10}, {"events", 1}, {"frames", 0}, {"stored", false}}}};
  f.reply("movie.status", {{"movie", {{"mode", "idle"}, {"frame", 0}, {"events", 0}, {"frames", 0}, {"stored", false}}}});
  f.reply("movie.record", recording);
  f.attach();
  f.reply("movie.status", recording);
  f.controller.toggleMovieRecording();
  f.reply("movie.stop", recording);
  f.reply("movie.status", {{"movie", {{"mode", "idle"}, {"frame", 0}, {"events", 1}, {"frames", 10}, {"stored", true}}}});
  f.controller.toggleMovieRecording();
  EXPECT_EQ(f.controller.view().movie.mode, "idle");
  EXPECT_TRUE(f.controller.view().movie.stored);
}

TEST(RuntimeController, KeyboardIsExclusiveOnlyForHandheldMachinesOrTheFamilyKeyboard) {
  RuntimeFixture f;
  f.reply("runtime.status", statusJson("on", "running", "fc", false, "a.nes"));
  f.attach();
  EXPECT_FALSE(f.controller.view().exclusiveKeyboard);
  f.core.emitEvent("input.familyKeyboardChanged", {{"connected", true}});
  EXPECT_TRUE(f.controller.view().exclusiveKeyboard);
  f.core.emitEvent("input.familyKeyboardChanged", {{"connected", false}});
  EXPECT_FALSE(f.controller.view().exclusiveKeyboard);
  f.reply("runtime.status", statusJson("on", "running", "sb2000", true));
  f.core.emitEvent("runtime.stateChanged", json::object());
  EXPECT_TRUE(f.controller.view().exclusiveKeyboard);
}

TEST(RuntimeController, ResetCountGrowsWhenTheCoreRestartsTheMachine) {
  RuntimeFixture f;
  f.reply("runtime.status", statusJson("on", "running", "sb2000", true));
  f.attach();
  EXPECT_EQ(f.controller.view().resetCount, 0U);
  // 状态读不到时计数不增加，等最新状态回复到达后才并入（提示用的制式与速度同步更新）
  f.fail("runtime.status", "核心忙");
  f.core.emitEvent("runtime.stateChanged", {{"reason", "reset"}});
  EXPECT_EQ(f.controller.view().resetCount, 0U);
  f.reply("runtime.status", statusJson("on", "running", "sb2000", true));
  f.core.emitEvent("runtime.stateChanged", {{"reason", "pause"}});
  EXPECT_EQ(f.controller.view().resetCount, 1U);
  f.core.emitEvent("runtime.stateChanged", {{"reason", "load"}});
  EXPECT_EQ(f.controller.view().resetCount, 2U);
  f.core.emitEvent("runtime.stateChanged", {{"reason", "powerOn"}});
  EXPECT_EQ(f.controller.view().resetCount, 3U);
}

TEST(RuntimeController, AuthorizedRunsAreShownAsASteadyDebugRunInsteadOfFlippingBetweenRunningAndPaused) {
  RuntimeFixture f;
  f.reply("runtime.status", statusJson("on", "paused", "fc", false, "a.nes"));
  f.attach();
  EXPECT_EQ(f.controller.view().state, MachineState::Paused);
  f.core.emitEvent("runtime.stateChanged", {{"reason", "run"}});
  EXPECT_TRUE(f.controller.debugDriven());
  EXPECT_EQ(f.controller.view().state, MachineState::Running);
  EXPECT_EQ(f.controller.view().pauseToggleText, "暂停");
  // 每步结束时核心报告的是暂停，界面仍按调试运行中显示；每次事件重新计时，只留一个定时器
  f.core.emitEvent("runtime.stateChanged", {{"reason", "runEnded"}});
  EXPECT_EQ(f.controller.view().state, MachineState::Running);
  ASSERT_EQ(f.shell.timers.size(), 1U);
  // 一段时间没有新的授权运行：回到核心报告的状态
  f.shell.timers.begin()->second.task();
  EXPECT_FALSE(f.controller.debugDriven());
  EXPECT_EQ(f.controller.view().state, MachineState::Paused);
}

TEST(RuntimeController, ThePlayersOwnActionsEndTheDebugRunAtOnce) {
  RuntimeFixture f;
  f.reply("runtime.status", statusJson("on", "paused", "fc", false, "a.nes"));
  f.attach();
  f.core.emitEvent("runtime.stateChanged", {{"reason", "run"}});
  ASSERT_TRUE(f.controller.debugDriven());
  f.core.emitEvent("runtime.stateChanged", {{"reason", "pause"}});
  EXPECT_FALSE(f.controller.debugDriven());
  EXPECT_TRUE(f.shell.timers.empty());
  EXPECT_EQ(f.controller.view().state, MachineState::Paused);

  // 调试运行中点“暂停”就是暂停，不会因为核心此刻恰好停着而发成继续
  f.core.emitEvent("runtime.stateChanged", {{"reason", "run"}});
  f.controller.togglePause();
  EXPECT_EQ(f.count("runtime.pause"), 1);
  EXPECT_EQ(f.count("runtime.resume"), 0);
  EXPECT_FALSE(f.controller.debugDriven());
}

TEST(RuntimeController, MouseCaptureNeedsTheSettingAndAMachineWithAMouse) {
  RuntimeFixture f;
  f.reply("runtime.status", statusJson("on", "running", "sb2000", true));
  f.attach();
  EXPECT_TRUE(f.controller.view().capturesMouse);
  f.core.emitEvent("preferences.changed", {{"id", "input.captureMouse"}, {"value", false}});
  EXPECT_FALSE(f.controller.view().capturesMouse);
}

TEST(RuntimeController, CoreRestartClearsTheStatusAndReadsEverythingWhenReadyAgain) {
  RuntimeFixture f;
  f.reply("runtime.status", statusJson("on", "running", "fc", false, "a.nes"));
  f.attach();
  ASSERT_TRUE(f.controller.status().has_value());
  f.core.setState(contracts::CoreState::Starting);
  EXPECT_FALSE(f.controller.status().has_value());
  EXPECT_FALSE(f.controller.availability().powerToggle);
  const int before = f.count("runtime.status");
  f.core.setState(contracts::CoreState::Running);
  EXPECT_EQ(f.count("runtime.status"), before + 1);
  EXPECT_TRUE(f.controller.status().has_value());
  f.core.setState(contracts::CoreState::Failed);
  EXPECT_FALSE(f.controller.status().has_value());
}

TEST(RuntimeController, DetachingStopsEventsAndForgetsPendingReplies) {
  RuntimeFixture f;
  f.attach();
  EXPECT_GT(f.core.subscriberCount(), 0U);
  f.detach();
  EXPECT_EQ(f.core.subscriberCount(), 0U);
  const int before = f.count("runtime.status");
  f.core.emitEvent("runtime.stateChanged", json::object());
  EXPECT_EQ(f.count("runtime.status"), before);
  // 没有接上时操作不发请求
  f.controller.softReset();
  f.controller.openCartridge();
  EXPECT_EQ(f.count("cartridges.open"), 0);
  // 重新接上时先断开旧的订阅
  f.attach();
  f.attach();
  EXPECT_EQ(f.core.subscriberCount(), 2U);
}

TEST(RuntimeModule, TheReleaseMouseCommandCallsTheScreensReleaseFunctionAndTakesMouseGestures) {
  RuntimeFixture f;
  f.reply("runtime.status", statusJson("on", "running", "fc", false, "D:\\roms\\game.nes"));
  int released = 0;
  f.controller.setMouseRelease([&released] { ++released; });
  test::FakeShellWindow window;
  test::FakeShellDialogs dialogs;
  test::FakeNotifier notifier;
  test::FakeDroppedFiles dropped;
  test::FakeShellTimer timer;
  logic::ShellController shell(logic::buildShellRegistry({logic::createShellModule(f.state), logic::createRuntimeModule(f.controller)}), window, dialogs, notifier, f.state, dropped, timer);
  shell.attachModules();
  const auto found = shell.registry().commands.find(logic::kRuntimeReleaseMouseCommand);
  ASSERT_NE(found, shell.registry().commands.end());
  EXPECT_TRUE(found->second.acceptsMouse);
  EXPECT_EQ(found->second.settingsTitle ? found->second.settingsTitle() : found->second.title(), "释放鼠标");
  EXPECT_TRUE(shell.runShortcut("MiddleClick"));
  EXPECT_EQ(released, 1);
  EXPECT_FALSE(shell.runShortcut("RightDoubleClick")) << "默认没有命令用双击右键，右键照常送给机器";
  EXPECT_EQ(released, 1);
}

TEST(RuntimeModule, TheCecComboCommandsResetWhileHoldingTheirKeyAndOnlyWorkOnAPoweredCec) {
  RuntimeFixture f;
  f.reply("runtime.status", statusJson("on", "running", "cec1"));
  test::FakeShellWindow window;
  test::FakeShellDialogs dialogs;
  test::FakeNotifier notifier;
  test::FakeDroppedFiles dropped;
  test::FakeShellTimer timer;
  logic::ShellController shell(logic::buildShellRegistry({logic::createShellModule(f.state), logic::createRuntimeModule(f.controller)}), window, dialogs, notifier, f.state, dropped, timer);
  shell.attachModules();
  EXPECT_EQ(shell.registry().shortcuts.at("Ctrl+F5"), "runtime.cecSelfTest");
  EXPECT_EQ(shell.registry().shortcuts.at("Ctrl+F6"), "runtime.cecStartCold");
  EXPECT_TRUE(shell.runShortcut("Ctrl+F5"));
  EXPECT_EQ(f.last("runtime.reset")->params, json({{"kind", "soft"}, {"holdKeys", {"F8"}}})) << "自检按住 TEST（F8）";
  EXPECT_TRUE(shell.runShortcut("Ctrl+F6"));
  EXPECT_EQ(f.last("runtime.reset")->params, json({{"kind", "soft"}, {"holdKeys", {"F7"}}})) << "冷启动按住西文（F7）";
  EXPECT_EQ(f.count("runtime.reset"), 2);

  RuntimeFixture classic;
  classic.reply("runtime.status", statusJson("on", "running", "fc", false, "a.nes"));
  logic::ShellController other(logic::buildShellRegistry({logic::createShellModule(classic.state), logic::createRuntimeModule(classic.controller)}), window, dialogs, notifier, classic.state, dropped, timer);
  other.attachModules();
  EXPECT_FALSE(other.runShortcut("Ctrl+F5")) << "不是中华学习机时命令置灰，快捷键不认领";
  EXPECT_FALSE(other.runShortcut("Ctrl+F6"));
  EXPECT_EQ(classic.count("runtime.reset"), 0);
}

TEST(RuntimeModule, KeyMappingCommandsPressAndReleaseMachineKeysAndFormTheirOwnGroups) {
  RuntimeFixture f;
  f.reply("runtime.status", statusJson("on", "running", "cec1"));
  std::vector<std::pair<std::string, bool>> keys;
  f.controller.setKeyInput([&keys](const std::string& code, bool down) { keys.emplace_back(code, down); });
  test::FakeShellWindow window;
  test::FakeShellDialogs dialogs;
  test::FakeNotifier notifier;
  test::FakeDroppedFiles dropped;
  test::FakeShellTimer timer;
  logic::ShellController shell(logic::buildShellRegistry({logic::createShellModule(f.state), logic::createRuntimeModule(f.controller)}), window, dialogs, notifier, f.state, dropped, timer);
  shell.attachModules();
  // 两个按键映射分组：中华机按键（四个单键在前、两个复位组合键在后）、翻页键；都没有默认快捷键
  const auto groups = shell.keybindings().view().groups;
  const auto cec = std::find_if(groups.begin(), groups.end(), [](const contracts::KeybindingGroupView& group) { return group.label == "中华机按键"; });
  ASSERT_NE(cec, groups.end());
  ASSERT_EQ(cec->rows.size(), 6U);
  const std::vector<std::string> labels = {"QUIT", "TEST", "中文", "西文", "Ctrl+复位+TEST（自检）", "Ctrl+复位+西文（冷启动）"};
  for (std::size_t index = 0; index < labels.size(); ++index) {
    EXPECT_EQ(cec->rows[index].label, labels[index]);
    if (index < 4) EXPECT_TRUE(cec->rows[index].shortcut.empty()) << "单键映射没有默认快捷键";
  }
  const auto page = std::find_if(groups.begin(), groups.end(), [](const contracts::KeybindingGroupView& group) { return group.label == "翻页键"; });
  ASSERT_NE(page, groups.end());
  ASSERT_EQ(page->rows.size(), 2U);
  EXPECT_EQ(page->rows[0].label, "Page Up");
  EXPECT_EQ(page->rows[1].label, "Page Down");
  EXPECT_TRUE(page->rows[0].shortcut.empty());
  // 按下快捷键就按下机器上的键，松开快捷键就松开
  shell.keybindings().startCapture("runtime.cecQuit");
  EXPECT_TRUE(shell.keybindings().shortcutKeyPressed('Q', 0));
  EXPECT_TRUE(shell.runShortcut("Q"));
  ASSERT_EQ(keys.size(), 1U);
  EXPECT_EQ(keys[0], std::make_pair(std::string("Pause"), true));
  shell.releaseShortcut("Q");
  ASSERT_EQ(keys.size(), 2U);
  EXPECT_EQ(keys[1], std::make_pair(std::string("Pause"), false));
  // 翻页键在通电的机器上可用
  shell.keybindings().startCapture("runtime.pageUp");
  EXPECT_TRUE(shell.keybindings().shortcutKeyPressed(0x21, shared::kShortcutAlt));
  EXPECT_TRUE(shell.runShortcut("Alt+PageUp"));
  EXPECT_EQ(keys.back(), std::make_pair(std::string("PageUp"), true));
  shell.releaseShortcut("Alt+PageUp");
  EXPECT_EQ(keys.back(), std::make_pair(std::string("PageUp"), false));
  // 不是中华学习机时单键映射置灰，快捷键不认领；翻页键仍可用
  RuntimeFixture classic;
  classic.reply("runtime.status", statusJson("on", "running", "fc", false, "a.nes"));
  logic::ShellController other(logic::buildShellRegistry({logic::createShellModule(classic.state), logic::createRuntimeModule(classic.controller)}), window, dialogs, notifier, classic.state, dropped, timer);
  other.attachModules();
  other.keybindings().startCapture("runtime.cecQuit");
  EXPECT_TRUE(other.keybindings().shortcutKeyPressed('Q', 0));
  EXPECT_FALSE(other.runShortcut("Q"));
  other.keybindings().startCapture("runtime.pageDown");
  EXPECT_TRUE(other.keybindings().shortcutKeyPressed(0x22, shared::kShortcutAlt));
  EXPECT_TRUE(other.runShortcut("Alt+PageDown"));
}

TEST(RuntimeModule, RegistersMenusShortcutsAndStatusItemsOfTheSpecification) {
  RuntimeFixture f;
  f.reply("runtime.status", statusJson("on", "running", "fc", false, "D:\\roms\\game.nes"));
  test::FakeShellWindow window;
  test::FakeShellDialogs dialogs;
  test::FakeNotifier notifier;
  test::FakeDroppedFiles dropped;
  test::FakeShellTimer timer;
  logic::ShellController shell(logic::buildShellRegistry({logic::createShellModule(f.state), logic::createRuntimeModule(f.controller)}), window, dialogs, notifier, f.state, dropped, timer);
  shell.attachModules();
  const auto& registry = shell.registry();
  EXPECT_EQ(registry.screenOwner, "runtime");
  EXPECT_EQ(registry.shortcuts.at("Ctrl+O"), "runtime.openCartridge");
  EXPECT_EQ(registry.shortcuts.at("Ctrl+F9"), "runtime.powerToggle");
  EXPECT_EQ(registry.shortcuts.at("Ctrl+F8"), "runtime.pauseToggle");
  EXPECT_EQ(registry.shortcuts.at("Ctrl+F7"), "runtime.softReset");
  EXPECT_EQ(registry.shortcuts.at("Ctrl+Shift+F7"), "runtime.hardReset");
  EXPECT_EQ(registry.shortcuts.at("Ctrl+F11"), "shell.toggleFullScreen");
  EXPECT_EQ(registry.shortcuts.at("Ctrl+F12"), "runtime.colorToggle");
  EXPECT_EQ(registry.shortcuts.at("Ctrl+Shift+V"), "runtime.typeClipboard") << "输入剪贴板文字不用 Ctrl+V，机器里的 ^V 要留给机器";
  EXPECT_EQ(registry.shortcuts.at("MiddleClick"), "runtime.releaseMouse") << "释放鼠标默认是按下滚轮键";
  const auto menus = shell.menus();
  ASSERT_EQ(menus.size(), 3U);
  ASSERT_EQ(menus[0].items.size(), 7U);
  EXPECT_EQ(menus[0].items[0].label, "打开卡带");
  EXPECT_EQ(menus[0].items[1].label, "最近打开");
  EXPECT_EQ(menus[0].items[2].label, "关闭卡带");
  EXPECT_EQ(menus[0].items[3].label, "导出游戏包");
  EXPECT_FALSE(menus[0].items[3].disabled) << "装着卡带时能导出";
  EXPECT_EQ(menus[0].items[4].label, "即时存档");
  EXPECT_TRUE(menus[0].items[4].separatorBefore);
  EXPECT_EQ(menus[0].items[5].label, "读取即时存档");
  EXPECT_EQ(menus[0].items[6].label, "退出");
  EXPECT_EQ(menus[0].items[1].items.size(), 3U) << "2 个最近打开的卡带加分隔线后的“清空最近打开的列表”";
  EXPECT_EQ(menus[0].items[1].items[2].label, "清空最近打开的列表");
  EXPECT_TRUE(menus[0].items[1].items[2].separatorBefore);
  EXPECT_EQ(menus[0].items[4].items.size(), 11U) << "10 个槽加分隔线后的“保存到文件”";
  EXPECT_EQ(menus[0].items[5].items.size(), 11U);
  // “内建机型”是“机器”菜单的第一项（名称固定，不随已选机型变），后面是开机或断电（前面有分隔线）；
  // 经典 FC 没有彩色/单色开关与 BASIC 版本开关，“彩色显示”与“BASIC 版本”整项不出现
  ASSERT_EQ(menus[1].items.size(), 8U);
  EXPECT_EQ(menus[1].items[0].label, "内建机型");
  EXPECT_FALSE(menus[1].items[0].separatorBefore);
  // 子菜单顶部是说明块，下面只列扫描到可用 ROM 的机型：夹具里只有 sb2000，
  // 品牌只有一个可见型号时也分组：品牌标题加并排的型号
  const auto& machineItems = menus[1].items[0].items;
  ASSERT_EQ(machineItems.size(), 3U);
  EXPECT_TRUE(machineItems[0].note);
  EXPECT_NE(machineItems[0].label.find("NES ROM"), std::string::npos) << "说明内置机型与 NES 文件机型的区别";
  EXPECT_TRUE(machineItems[1].heading);
  EXPECT_EQ(machineItems[1].label, "小霸王");
  EXPECT_FALSE(machineItems[1].separatorBefore);
  EXPECT_TRUE(machineItems[2].chip);
  EXPECT_FALSE(machineItems[2].disabled);
  EXPECT_FALSE(machineItems[2].separatorBefore);
  EXPECT_EQ(machineItems[2].label, "SB2000");
  EXPECT_EQ(machineItems[2].id, "runtime.machine.sb2000");
  const auto bung = std::find_if(machineItems.begin(), machineItems.end(), [](const contracts::ShellMenuEntry& entry) { return entry.id == "runtime.machine.bungv10a"; });
  EXPECT_EQ(bung, machineItems.end()) << "没有 ROM 的邦谷不显示";
  EXPECT_EQ(menus[1].items[1].label, "断电");
  EXPECT_TRUE(menus[1].items[1].separatorBefore);
  EXPECT_EQ(menus[1].items[2].label, "暂停");
  EXPECT_TRUE(menus[1].items[3].separatorBefore);
  EXPECT_FALSE(menus[1].items[5].checked.value());
  EXPECT_EQ(menus[1].items[7].label, "输入剪贴板文字");
  EXPECT_TRUE(menus[1].items[7].separatorBefore);
  EXPECT_FALSE(menus[1].items[7].disabled) << "机器通电时可用";
  EXPECT_FALSE(shell.runShortcut("Ctrl+F12")) << "没有彩色/单色开关的机器上快捷键不认领，按键照常交给机器";
  // “设置”菜单是外壳自己的七项：画面比例、画面尺寸、画面色彩、画面效果、电视效果、全屏、窗口始终置顶
  ASSERT_EQ(menus[2].items.size(), 7U);
  EXPECT_EQ(menus[2].items[3].label, "画面效果");
  const auto host = shell.statusItems(false);
  ASSERT_EQ(host.size(), 2U);
  EXPECT_EQ(host[0].text, "game.nes");
  EXPECT_EQ(host[1].text, "NROM");
  const auto buttons = shell.panelButtons();
  ASSERT_EQ(buttons.size(), 1U);
  EXPECT_EQ(buttons[0].icon, contracts::ShellIcon::PlayerPlay);
  EXPECT_EQ(buttons[0].tone, contracts::ShellTone::Success);
  EXPECT_EQ(buttons[0].hint, "运行：运行中");
  // 调试服务连续授权运行时：播放图标不随每步的暂停与运行切换
  f.core.emitEvent("runtime.stateChanged", {{"reason", "runEnded"}});
  const auto debugButtons = shell.panelButtons();
  EXPECT_EQ(debugButtons[0].icon, contracts::ShellIcon::PlayerPlay);
  EXPECT_EQ(debugButtons[0].tone, contracts::ShellTone::Warning);
  EXPECT_EQ(debugButtons[0].hint, "运行：调试运行中");
  // 右键菜单：开机或断电（随状态变名）、软复位、硬复位
  ASSERT_EQ(buttons[0].menu.size(), 3U);
  EXPECT_EQ(buttons[0].menu[0].id, "runtime.powerToggle");
  EXPECT_EQ(buttons[0].menu[0].label, "断电");
  EXPECT_EQ(buttons[0].menu[1].label, "软复位");
  EXPECT_EQ(buttons[0].menu[2].label, "硬复位");
  EXPECT_FALSE(buttons[0].menu[2].disabled);
  // 拖入 .nes 交给运行模块，要经请求带上编号
  shell.dropFiles({"C:\\roms\\drop.nes"});
  EXPECT_EQ(f.last("cartridges.open")->params, json({{"droppedId", 1}}));
  // 选了整机机型后，“内建机型”的名称固定不变，选中的型号在子菜单里打对勾
  f.controller.selectMachine("sb2000");
  const auto afterSelect = shell.menus();
  EXPECT_EQ(afterSelect[1].items[0].label, "内建机型");
  EXPECT_TRUE(afterSelect[1].items[0].items[2].checked.value());
  shell.detachModules();
}

TEST(RuntimeModule, TheSpeedSubmenuHoldsTheSpeedCommandsAndTheStepsAndSitsBeforeTheShellsOwnItems) {
  RuntimeFixture f;
  auto status = statusJson("on", "running", "fc", false, "a.nes");
  status["speed"] = 100;
  f.reply("runtime.status", status);
  f.reply("runtime.setSpeed", json::object());
  test::FakeShellWindow window;
  test::FakeShellDialogs dialogs;
  test::FakeNotifier notifier;
  test::FakeDroppedFiles dropped;
  test::FakeShellTimer timer;
  logic::ShellController shell(logic::buildShellRegistry({logic::createShellModule(f.state), logic::createRuntimeModule(f.controller), logic::createRuntimeSpeedModule(f.controller)}), window, dialogs, notifier, f.state, dropped, timer);
  shell.attachModules();
  const auto find = [&shell](const std::string& label) -> contracts::ShellMenuEntry {
    const auto menus = shell.menus();
    for (const auto& item : menus[2].items) {
      if (item.label == label) return item;
      for (const auto& sub : item.items) {
        if (sub.label == label) return sub;
      }
    }
    return {};
  };
  const auto speedMenu = find("调速");
  ASSERT_EQ(speedMenu.items.size(), 13U) << "加速、减速、原速，再加十个常用挡位";
  EXPECT_EQ(speedMenu.items[0].label, "加速");
  EXPECT_EQ(speedMenu.items[1].label, "减速");
  EXPECT_EQ(speedMenu.items[2].label, "原速");
  EXPECT_FALSE(speedMenu.items[2].checked.has_value());
  EXPECT_FALSE(speedMenu.items[2].separatorBefore);
  EXPECT_EQ(speedMenu.items[3].label, "10%");
  EXPECT_TRUE(speedMenu.items[3].separatorBefore) << "三条命令与挡位之间有分隔线";
  EXPECT_EQ(speedMenu.items[4].label, "25%");
  EXPECT_EQ(speedMenu.items[5].label, "50%");
  EXPECT_EQ(speedMenu.items[6].label, "75%");
  EXPECT_EQ(speedMenu.items[7].label, "100%");
  EXPECT_TRUE(speedMenu.items[7].checked.value());
  EXPECT_EQ(speedMenu.items[8].label, "200%");
  EXPECT_FALSE(speedMenu.items[8].checked.value());
  EXPECT_EQ(speedMenu.items[11].label, "500%");
  EXPECT_EQ(speedMenu.items[12].label, "600%");
  // 加速、减速、原速、显示帧率是带默认快捷键的命令；前三条在“调速”子菜单里，菜单项上显示快捷键
  const auto up = find("加速");
  EXPECT_EQ(up.id, "speed.menu.speed.up");
  EXPECT_EQ(up.shortcut, "Ctrl+=");
  EXPECT_FALSE(up.disabled);
  const auto down = find("减速");
  EXPECT_EQ(down.shortcut, "Ctrl+-");
  EXPECT_FALSE(down.disabled) << "100% 还可以减到 75%";
  EXPECT_EQ(find("原速").shortcut, "Ctrl+0");
  EXPECT_EQ(find("显示帧率").shortcut, "Ctrl+Shift+F");
  EXPECT_EQ(shell.registry().shortcuts.at("Ctrl+="), "speed.up");
  EXPECT_EQ(shell.registry().shortcuts.at("Ctrl+-"), "speed.down");
  EXPECT_EQ(shell.registry().shortcuts.at("Ctrl+0"), "speed.reset");
  EXPECT_EQ(shell.registry().shortcuts.at("Ctrl+Shift+F"), "speed.showFps");
  const auto settingsMenus = shell.menus();
  const auto& items = settingsMenus[2].items;
  size_t speedAt = items.size();
  size_t fpsAt = items.size();
  size_t sizeAt = items.size();
  for (size_t index = 0; index < items.size(); ++index) {
    if (items[index].label == "调速") speedAt = index;
    if (items[index].label == "显示帧率") fpsAt = index;
    if (items[index].label == "画面尺寸") sizeAt = index;
  }
  ASSERT_LT(fpsAt, items.size());
  EXPECT_EQ(speedAt, 0U) << "这里的设置菜单里“调速”排在最前";
  EXPECT_FALSE(items[speedAt].separatorBefore) << "菜单里的第一项不画分隔线";
  EXPECT_EQ(items[speedAt + 1].label, "制式") << "“制式”紧跟在“调速”后面";
  ASSERT_EQ(items[speedAt + 1].items.size(), 4U) << "自动、NTSC、PAL、Dendy";
  EXPECT_EQ(items[speedAt + 1].items[0].label, "自动");
  EXPECT_TRUE(items[speedAt + 1].items[0].checked.value()) << "没手动选时是自动";
  EXPECT_FALSE(items[speedAt + 1].items[2].checked.value());
  EXPECT_EQ(fpsAt, speedAt + 2);
  EXPECT_LT(fpsAt, sizeAt) << "外壳自己的“画面尺寸”等排在后面";
  // 选 300%：经核心设置；核心报告 300% 后对勾跟着移动，用快捷键加速到 400%、减速到 200%
  status["speed"] = 300;
  f.reply("runtime.status", status);
  shell.selectMenuItem("speed.menu.percent300");
  EXPECT_EQ(f.last("runtime.setSpeed")->params, json({{"percent", 300}}));
  const auto after = find("调速");
  EXPECT_TRUE(after.items[9].checked.value());
  EXPECT_FALSE(after.items[7].checked.value());
  EXPECT_FALSE(find("减速").disabled);
  EXPECT_TRUE(shell.runShortcut("Ctrl+="));
  EXPECT_EQ(f.last("runtime.setSpeed")->params, json({{"percent", 400}}));
  EXPECT_TRUE(shell.runShortcut("Ctrl+-"));
  EXPECT_EQ(f.last("runtime.setSpeed")->params, json({{"percent", 200}}));
  // 原速：不管现在是多少都回到 100%，菜单项与快捷键都可以
  shell.selectMenuItem("speed.menu.speed.reset");
  EXPECT_EQ(f.last("runtime.setSpeed")->params, json({{"percent", 100}}));
  status["speed"] = 500;
  f.reply("runtime.status", status);
  const int resets = f.count("runtime.setSpeed");
  EXPECT_TRUE(shell.runShortcut("Ctrl+0"));
  EXPECT_EQ(f.count("runtime.setSpeed"), resets + 1);
  EXPECT_EQ(f.last("runtime.setSpeed")->params, json({{"percent", 100}}));
  // 600% 时“加速”置灰，菜单项与快捷键都不起作用
  status["speed"] = 600;
  f.reply("runtime.status", status);
  shell.selectMenuItem("speed.menu.percent600");
  EXPECT_TRUE(find("加速").disabled);
  const int calls = f.count("runtime.setSpeed");
  shell.selectMenuItem("speed.menu.speed.up");
  EXPECT_EQ(f.count("runtime.setSpeed"), calls);
  EXPECT_TRUE(shell.runShortcut("Ctrl+="));
  EXPECT_EQ(f.count("runtime.setSpeed"), calls) << "置灰时快捷键不起作用";
  // “显示帧率”是勾选项，选一次开、再选一次关，保存在界面状态里，快捷键同样切换
  EXPECT_FALSE(find("显示帧率").checked.value());
  shell.selectMenuItem("speed.showFps");
  EXPECT_TRUE(find("显示帧率").checked.value());
  EXPECT_TRUE(f.state.state.layout.showFps);
  EXPECT_TRUE(shell.runShortcut("Ctrl+Shift+F"));
  EXPECT_FALSE(find("显示帧率").checked.value());
  shell.detachModules();
}

TEST(InputController, KeysAreSentOnceAndReleasedTogether) {
  test::FakeCoreGateway core;
  logic::InputController input(core);
  input.nativeKey("KeyA", true);
  input.nativeKey("KeyA", true);
  input.nativeKey("KeyB", true);
  input.nativeKey("", true);
  input.nativeKey("KeyC", false);
  ASSERT_EQ(core.inputs.size(), 2U);
  EXPECT_EQ(core.inputs[0], json({{"type", "key"}, {"code", "KeyA"}, {"down", true}}));
  input.nativeKey("KeyA", false);
  EXPECT_EQ(core.inputs.back(), json({{"type", "key"}, {"code", "KeyA"}, {"down", false}}));
  input.releaseAllKeys();
  ASSERT_EQ(core.inputs.size(), 4U);
  EXPECT_EQ(core.inputs.back(), json({{"type", "key"}, {"code", "KeyB"}, {"down", false}}));
  input.releaseAllKeys();
  EXPECT_EQ(core.inputs.size(), 4U);
}

TEST(InputController, MouseMessagesCarryPositionDeltaButtonsAndWheel) {
  test::FakeCoreGateway core;
  logic::InputController input(core);
  input.mouseAt(contracts::MouseKind::Move, {10, 20}, 0, 0);
  input.mouseAt(contracts::MouseKind::Down, {12.5, 18}, 1, 0);
  input.mouseAt(contracts::MouseKind::Wheel, {12.5, 18}, 9, 1.5);
  ASSERT_EQ(core.inputs.size(), 3U);
  EXPECT_EQ(core.inputs[0], json({{"type", "mouse"}, {"kind", "move"}, {"x", 10.0}, {"y", 20.0}, {"dx", 0.0}, {"dy", 0.0}, {"buttons", 0}, {"wheel", 0.0}}));
  EXPECT_EQ(core.inputs[1]["dx"], 2.5);
  EXPECT_EQ(core.inputs[1]["dy"], -2.0);
  EXPECT_EQ(core.inputs[1]["buttons"], 1);
  // 按键位只取低三位
  EXPECT_EQ(core.inputs[2]["buttons"], 1);
  EXPECT_EQ(core.inputs[2]["wheel"], 1.5);
  input.mouseLeave(0);
  EXPECT_EQ(core.inputs.back()["kind"], "leave");
  EXPECT_EQ(core.inputs.back()["x"], 12.5);
  // 离开后的第一次移动不带位移
  input.mouseAt(contracts::MouseKind::Move, {100, 100}, 0, 0);
  EXPECT_EQ(core.inputs.back()["dx"], 0.0);
}

TEST(InputController, CapturedMouseStartsAtTheCenterAndStaysInsideTheFrame) {
  test::FakeCoreGateway core;
  logic::InputController input(core);
  input.mouseMoveBy(contracts::MouseKind::Move, 10, -20, 0, 0);
  EXPECT_EQ(core.inputs[0]["x"], 138.0);
  EXPECT_EQ(core.inputs[0]["y"], 100.0);
  input.mouseMoveBy(contracts::MouseKind::Move, 1000, 1000, 0, 0);
  EXPECT_EQ(core.inputs[1]["x"], 256.0);
  EXPECT_EQ(core.inputs[1]["y"], 240.0);
  EXPECT_EQ(core.inputs[1]["dx"], 1000.0);
  input.mouseMoveBy(contracts::MouseKind::Move, -1000, -1000, 0, 0);
  EXPECT_EQ(core.inputs[2]["x"], 0.0);
}

TEST(InputController, GamepadsAreReportedOnChangeRoundedAndDisconnectedWhenGone) {
  test::FakeCoreGateway core;
  logic::InputController input(core);
  contracts::GamepadSample pad;
  pad.index = 0;
  pad.id = "Xbox 360 Controller (XInput STANDARD GAMEPAD)";
  pad.buttons = {true, false};
  pad.axes = {0.123456, -2.0};
  input.pollGamepads({pad});
  input.pollGamepads({pad});
  ASSERT_EQ(core.inputs.size(), 1U);
  EXPECT_EQ(core.inputs[0]["axes"], json::array({0.12, -1.0}));
  EXPECT_EQ(core.inputs[0]["buttons"], json::array({true, false}));
  pad.buttons = {true, true};
  input.pollGamepads({pad});
  EXPECT_EQ(core.inputs.size(), 2U);
  input.pollGamepads({});
  ASSERT_EQ(core.inputs.size(), 3U);
  EXPECT_EQ(core.inputs.back()["connected"], false);
  EXPECT_EQ(core.inputs.back()["id"], pad.id);
  input.pollGamepads({});
  EXPECT_EQ(core.inputs.size(), 3U);
  input.pollGamepads({pad});
  input.disconnectGamepads();
  EXPECT_EQ(core.inputs.back()["connected"], false);
}

TEST(InputController, TooManyButtonsAndAxesAreCutAndLongIdsTruncated) {
  test::FakeCoreGateway core;
  logic::InputController input(core);
  contracts::GamepadSample pad;
  pad.id = std::string(300, 'x');
  pad.buttons = std::vector<bool>(40, true);
  pad.axes = std::vector<double>(20, 0.5);
  input.pollGamepads({pad});
  EXPECT_EQ(core.inputs[0]["buttons"].size(), 32U);
  EXPECT_EQ(core.inputs[0]["axes"].size(), 16U);
  EXPECT_EQ(core.inputs[0]["id"].get<std::string>().size(), 256U);
}

TEST(RuntimeRules, TheStateSlotsAreParsedLabelledAndKeyedByMachineAndCartridge) {
  const auto slots = logic::parseStateSlots({{"supported", true}, {"slots", json::array({{{"slot", 1}, {"used", false}}, {{"slot", 2}, {"used", true}, {"savedAt", 1'700'000'000}}, {{"used", true}}})}});
  ASSERT_EQ(slots.size(), 2U) << "没有槽号的项丢弃";
  EXPECT_FALSE(slots[0].used);
  EXPECT_TRUE(slots[1].used);
  EXPECT_EQ(slots[1].savedAt, 1'700'000'000);
  EXPECT_EQ(logic::stateSlotLabel(slots[0]), "1. <空>");
  const std::string used = logic::stateSlotLabel(slots[1]);
  EXPECT_EQ(used.substr(0, 3), "2. ");
  EXPECT_EQ(used.size(), 19U) << "“2. 年-月-日 时:分”";
  EXPECT_TRUE(logic::parseStateSlots(json::object()).empty());
  EXPECT_TRUE(logic::parseStateSlots({{"slots", "x"}}).empty());

  EXPECT_EQ(logic::stateSlotsKey(std::nullopt), "");
  EXPECT_EQ(logic::stateSlotsKey(logic::parseRuntimeStatus(statusJson("off", "paused"))), "") << "没有机器时没有标识";
  auto cartridge = statusJson("on", "running", "fc", false, "a.nes");
  cartridge["cartridge"]["crc32All"] = "AB12CD34";
  EXPECT_EQ(logic::stateSlotsKey(logic::parseRuntimeStatus(cartridge)), "fc:AB12CD34");
  auto whole = statusJson("on", "running", "sb2000");
  whole["romLabel"] = "V9.0-98";
  EXPECT_EQ(logic::stateSlotsKey(logic::parseRuntimeStatus(whole)), "sb2000:V9.0-98");
}

TEST(RuntimeRules, StateSupportIsParsedAndDefaultsToUnsupported) {
  const auto missing = logic::parseRuntimeStatus(statusJson("on", "running", "fc"));
  ASSERT_TRUE(missing.has_value());
  EXPECT_FALSE(missing->stateSupported);
  auto result = statusJson("on", "running", "fc");
  result["stateSupported"] = true;
  EXPECT_TRUE(logic::parseRuntimeStatus(result)->stateSupported);
}

/** 一台支持即时存档的 FC：卡带有校验和，存档槽 2 号有存档。 */
void replyWithAStateCapableFc(RuntimeFixture& f, const std::string& crc = "AB12CD34") {
  auto status = statusJson("on", "paused", "fc", false, "a.nes");
  status["cartridge"]["crc32All"] = crc;
  status["stateSupported"] = true;
  f.reply("runtime.status", status);
  f.reply("states.slots", {{"supported", true}, {"slots", json::array({{{"slot", 1}, {"used", false}}, {{"slot", 2}, {"used", true}, {"savedAt", 1'700'000'000}}})}});
}

TEST(RuntimeController, TheStateSlotsAreReadWhenTheMachineOrCartridgeChangesAndWhenTheCoreSaysTheyChanged) {
  RuntimeFixture f;
  replyWithAStateCapableFc(f);
  f.attach();
  EXPECT_EQ(f.count("states.slots"), 1);
  ASSERT_EQ(f.controller.stateSlots().size(), 2U);
  EXPECT_TRUE(f.controller.stateSlots()[1].used);
  EXPECT_TRUE(f.controller.stateAvailable());

  f.core.emitEvent("runtime.stateChanged", json::object());
  EXPECT_EQ(f.count("states.slots"), 1) << "机器没换就不重新读";
  f.core.emitEvent("states.slotsChanged", json::object());
  EXPECT_EQ(f.count("states.slots"), 2);

  replyWithAStateCapableFc(f, "FFFF0000");
  f.core.emitEvent("runtime.stateChanged", json::object());
  EXPECT_EQ(f.count("states.slots"), 3) << "换了卡带要重新读";

  f.reply("runtime.status", statusJson("off", "paused"));
  f.core.emitEvent("runtime.stateChanged", json::object());
  EXPECT_TRUE(f.controller.stateSlots().empty()) << "没有机器时槽清空";
  EXPECT_FALSE(f.controller.stateAvailable());
}

TEST(RuntimeController, SavingAndLoadingASlotGoThroughTheCoreReportAndReturnTheFocusToTheScreen) {
  RuntimeFixture f;
  replyWithAStateCapableFc(f);
  f.attach();
  const int focusBefore = f.focusCalls;
  f.controller.saveStateSlot(3);
  EXPECT_EQ(f.last("states.saveSlot")->params, json({{"slot", 3}}));
  EXPECT_EQ(f.shell.notices.back().first, "已存入即时存档 3 号槽");
  EXPECT_EQ(f.shell.notices.back().second, contracts::NotificationLevel::Info);
  f.controller.loadStateSlot(2);
  EXPECT_EQ(f.last("states.loadSlot")->params, json({{"slot", 2}}));
  EXPECT_EQ(f.shell.notices.back().first, "已读取即时存档 2 号槽");
  EXPECT_EQ(f.focusCalls, focusBefore + 2);

  f.fail("states.saveSlot", "磁盘满了");
  f.controller.saveStateSlot(1);
  EXPECT_EQ(f.shell.notices.back().first, "即时存档失败：磁盘满了");
  EXPECT_EQ(f.shell.notices.back().second, contracts::NotificationLevel::Error);
}

TEST(RuntimeController, TheStateFilesAreChosenByTheShellAndCancelingSaysNothing) {
  RuntimeFixture f;
  replyWithAStateCapableFc(f);
  f.attach();
  f.reply("states.openSaveFile", {{"canceled", true}});
  f.controller.saveStateFile();
  EXPECT_EQ(f.count("states.openSaveFile"), 1);
  EXPECT_TRUE(f.shell.notices.empty());

  f.reply("states.openSaveFile", {{"canceled", false}});
  f.controller.saveStateFile();
  EXPECT_EQ(f.shell.notices.back().first, "已保存即时存档文件");

  f.reply("states.openLoadFile", {{"canceled", false}});
  f.controller.loadStateFile();
  EXPECT_EQ(f.shell.notices.back().first, "已读取即时存档文件");
  f.fail("states.openLoadFile", "这个存档属于另一个卡带");
  f.controller.loadStateFile();
  EXPECT_EQ(f.shell.notices.back().first, "读取即时存档文件失败：这个存档属于另一个卡带");
}

TEST(RuntimeController, StateOperationsDoNothingWhenTheMachineCannotSaveStates) {
  RuntimeFixture f;
  f.reply("runtime.status", statusJson("on", "running", "sb2000"));
  f.attach();
  EXPECT_FALSE(f.controller.stateAvailable());
  f.controller.saveStateSlot(1);
  f.controller.loadStateSlot(1);
  f.controller.saveStateFile();
  f.controller.loadStateFile();
  EXPECT_EQ(f.count("states.saveSlot"), 0);
  EXPECT_EQ(f.count("states.loadSlot"), 0);
  EXPECT_EQ(f.count("states.openSaveFile"), 0);
  EXPECT_EQ(f.count("states.openLoadFile"), 0);
}

TEST(RuntimeModule, TheStateSubmenusShowTheSlotsWithTheirShortcutsAndFollowAvailability) {
  RuntimeFixture f;
  replyWithAStateCapableFc(f);
  test::FakeShellWindow window;
  test::FakeShellDialogs dialogs;
  test::FakeNotifier notifier;
  test::FakeDroppedFiles dropped;
  test::FakeShellTimer timer;
  logic::ShellController shell(logic::buildShellRegistry({logic::createShellModule(f.state), logic::createRuntimeModule(f.controller)}), window, dialogs, notifier, f.state, dropped, timer);
  shell.attachModules();
  const auto& registry = shell.registry();
  EXPECT_EQ(registry.shortcuts.at("Ctrl+1"), "runtime.stateSave1");
  EXPECT_EQ(registry.shortcuts.at("Ctrl+7"), "runtime.stateSave7");
  EXPECT_EQ(registry.shortcuts.at("Alt+1"), "runtime.stateLoad1");
  EXPECT_EQ(registry.shortcuts.at("Alt+7"), "runtime.stateLoad7");
  EXPECT_EQ(registry.shortcuts.at("Ctrl+S"), "runtime.stateSaveFile");
  EXPECT_EQ(registry.shortcuts.at("Ctrl+9"), "runtime.stateSave9");
  EXPECT_EQ(registry.shortcuts.at("Alt+0"), "runtime.stateLoad10") << "10 号槽读档用 Alt+0";
  EXPECT_FALSE(registry.shortcuts.contains("Ctrl+0") && registry.shortcuts.at("Ctrl+0") == "runtime.stateSave10") << "Ctrl+0 留给“原速”";

  const auto menus = shell.menus();
  const auto& save = menus[0].items[4];
  const auto& load = menus[0].items[5];
  ASSERT_EQ(save.items.size(), 11U);
  EXPECT_EQ(save.items[0].label, "1. <空>");
  EXPECT_EQ(save.items[0].shortcut, "Ctrl+1");
  EXPECT_FALSE(save.items[0].disabled);
  EXPECT_EQ(save.items[1].label.substr(0, 3), "2. ");
  EXPECT_NE(save.items[1].label, "2. <空>");
  EXPECT_EQ(save.items[9].label, "10. <空>");
  EXPECT_EQ(save.items[9].shortcut, "") << "10 号槽的存档没有默认快捷键";
  EXPECT_EQ(save.items[10].label, "保存到文件");
  EXPECT_TRUE(save.items[10].separatorBefore);
  EXPECT_EQ(save.items[10].shortcut, "Ctrl+S");
  ASSERT_EQ(load.items.size(), 11U);
  EXPECT_TRUE(load.items[0].disabled) << "空槽不能读档";
  EXPECT_FALSE(load.items[1].disabled);
  EXPECT_EQ(load.items[10].label, "从文件读取");
  EXPECT_FALSE(load.items[10].disabled);

  EXPECT_TRUE(shell.runShortcut("Ctrl+Alt+F3"));
  EXPECT_EQ(f.last("states.saveSlot")->params, json({{"slot", 3}}));
  shell.runCommand("runtime.stateLoad1");
  EXPECT_EQ(f.count("states.loadSlot"), 0) << "空槽的读档命令置灰，不执行";
  shell.runCommand("runtime.stateLoad2");
  EXPECT_EQ(f.last("states.loadSlot")->params, json({{"slot", 2}}));
  shell.detachModules();
}

TEST(RuntimeModule, TheStateEntriesAreGrayedOutWhenTheMachineCannotSaveStates) {
  RuntimeFixture f;
  f.reply("runtime.status", statusJson("on", "running", "sb2000"));
  test::FakeShellWindow window;
  test::FakeShellDialogs dialogs;
  test::FakeNotifier notifier;
  test::FakeDroppedFiles dropped;
  test::FakeShellTimer timer;
  logic::ShellController shell(logic::buildShellRegistry({logic::createShellModule(f.state), logic::createRuntimeModule(f.controller)}), window, dialogs, notifier, f.state, dropped, timer);
  shell.attachModules();
  const auto menus = shell.menus();
  for (const auto& submenu : {menus[0].items[4], menus[0].items[5]}) {
    for (const auto& entry : submenu.items) EXPECT_TRUE(entry.disabled) << entry.label;
  }
  shell.detachModules();
}

}  // namespace
}  // namespace ember::win32
