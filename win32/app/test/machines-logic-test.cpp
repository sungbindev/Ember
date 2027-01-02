/*
 * ------------------------------------------------------------------------
 * 名称：machines-logic-test.cpp
 * 说明：机型模块逻辑的测试：纯规则（机型清单的读取、ROM 状态文字、对话框的行、ROM 版本清单、添加结果的通知文字、错误说明）、“机型与 ROM”控制器（读取、添加、替换时的版本选择、移除、打开目录、事件、核心重启、断开）与机型模块的登记项。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-21
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include "logic/machines/rom-controller.hpp"
#include "logic/machines/machines-module.hpp"
#include "logic/machines/machines-rules.hpp"
#include "support/fakes.hpp"

namespace ember::win32 {
namespace {

using contracts::CoreReply;
using contracts::MachinesLoad;
using nlohmann::json;

json machine(const std::string& id, const std::string& name, bool needsRom, bool supported, const json& rom = nullptr) {
  json item = {{"id", id}, {"name", name}, {"needsRom", needsRom}, {"supported", supported}};
  if (!rom.is_null()) item["rom"] = rom;
  return item;
}

json machinesResult() {
  return {{"machines", json::array({machine("fc", "经典 FC", false, true), machine("sb97", "小霸王 SB97", true, true), machine("sb2000", "小霸王 SB2000", true, true, {{"fileName", "SB2K_ROM.NES"}, {"size", 524304}}),
                                    machine("bbg1", "步步高 软驱一号", true, false)})}};
}

TEST(MachinesRules, RomStatusAndRowsOnlyForMachinesThatNeedRom) {
  const auto machines = *logic::parseRomMachines(machinesResult());
  ASSERT_EQ(machines.size(), 4U);
  EXPECT_EQ(logic::romStatusText(machines[1]), "未添加");
  EXPECT_EQ(logic::romStatusText(machines[2]), "SB2K_ROM.NES（512 KB）");
  EXPECT_EQ(logic::romStatusText(machines[3]), "暂未支持");
  const auto rows = logic::buildRomRows(machines);
  ASSERT_EQ(rows.size(), 3U);
  EXPECT_EQ(rows[0].machine, "sb97");
  EXPECT_TRUE(rows[1].hasRom);
  EXPECT_FALSE(rows[2].supported);
}

TEST(MachinesRules, BadShapesAreRejectedOrSkipped) {
  EXPECT_FALSE(logic::parseRomMachines(json::object()).has_value());
  EXPECT_FALSE(logic::parseRomMachines({{"machines", 1}}).has_value());
  EXPECT_FALSE(logic::parseRomMachine(json::array()).has_value());
  EXPECT_FALSE(logic::parseRomMachine({{"name", "没有标识"}}).has_value());
  const json broken = {{"machines", json::array({machine("sb97", "小霸王 SB97", true, true), 5, {{"name", "没有标识"}}})}};
  EXPECT_EQ(logic::parseRomMachines(broken)->size(), 1U);
}

TEST(MachinesRules, RomImportCountsAddedUnrecognizedAndVersionFiles) {
  const json result = {{"added", json::array({machine("sb2000", "小霸王 SB2000", true, true), machine("yuxing98", "裕兴 98 型", true, true)})},
                       {"versions", 3},
                       {"cards", 2},
                       {"skipped", json::array({{{"fileName", "a.rom"}, {"reason", "unrecognized"}}, 5})}};
  const auto summary = logic::parseRomImport(result);
  ASSERT_TRUE(summary.has_value());
  EXPECT_EQ(*summary, (logic::RomImport{2, 1, 3, 2}));
  EXPECT_EQ(logic::parseRomImport({{"added", json::array()}, {"skipped", json::array()}}), (logic::RomImport{0, 0, 0, 0})) << "没有 versions、cards 字段按 0 算";
  EXPECT_FALSE(logic::parseRomImport(json::object()).has_value());
  EXPECT_FALSE(logic::parseRomImport({{"added", 1}, {"skipped", json::array()}}).has_value());
}

TEST(MachinesRules, RomImportNoticeIsSuccessWhenSomethingWasAddedOrSavedAndWarningOtherwise) {
  auto notice = logic::romImportNotice({3, 0, 0, 0});
  EXPECT_EQ(notice.first, "已从目录添加 3 个机型的 ROM");
  EXPECT_EQ(notice.second, contracts::NotificationLevel::Success);
  notice = logic::romImportNotice({1, 2, 4, 0});
  EXPECT_EQ(notice.first, "已从目录添加 1 个机型的 ROM；2 个文件认不出是哪个机型的 ROM，已跳过");
  notice = logic::romImportNotice({0, 1, 2, 0});
  EXPECT_EQ(notice.first, "已从目录保存 2 个 ROM 文件，各机型已有 ROM，可点“替换”选择版本；1 个文件认不出是哪个机型的 ROM，已跳过");
  EXPECT_EQ(notice.second, contracts::NotificationLevel::Success);
  notice = logic::romImportNotice({0, 0, 0, 3});
  EXPECT_EQ(notice.first, "已添加扩展卡；已添加 3 张扩展卡，在设备面板的扩展槽里插卡") << "只有扩展卡也是成功";
  EXPECT_EQ(notice.second, contracts::NotificationLevel::Success);
  notice = logic::romImportNotice({0, 1, 0, 0});
  EXPECT_EQ(notice.first, "目录里没有可添加的 ROM；1 个文件认不出是哪个机型的 ROM，已跳过");
  EXPECT_EQ(notice.second, contracts::NotificationLevel::Warning);
}

TEST(MachinesRules, RomDownloadNoticeFollowsTheSameLevels) {
  auto notice = logic::romDownloadNotice({5, 0, 3, 0});
  EXPECT_EQ(notice.first, "已下载并添加 5 个机型的 ROM");
  EXPECT_EQ(notice.second, contracts::NotificationLevel::Success);
  notice = logic::romDownloadNotice({0, 0, 4, 0});
  EXPECT_EQ(notice.first, "已下载 4 个 ROM 文件，各机型已有 ROM，可点“替换”选择版本");
  EXPECT_EQ(notice.second, contracts::NotificationLevel::Success);
  notice = logic::romDownloadNotice({2, 0, 0, 10});
  EXPECT_EQ(notice.first, "已下载并添加 2 个机型的 ROM；已添加 10 张扩展卡，在设备面板的扩展槽里插卡");
  notice = logic::romDownloadNotice({0, 0, 0, 0});
  EXPECT_EQ(notice.first, "ROM 包里没有可添加的文件");
  EXPECT_EQ(notice.second, contracts::NotificationLevel::Warning);
}

TEST(MachinesRules, RomVersionsAreReadAndShownWithLabelFileNameAndSize) {
  const json result = {{"versions", json::array({{{"fileName", "yx-v9.0-98.rom"}, {"size", 1048576}, {"label", "V9.0-98"}, {"selected", true}},
                                                 {{"fileName", "mine.rom"}, {"size", 524288}, {"label", "mine.rom"}, {"selected", false}},
                                                 {{"size", 1}},
                                                 5})}};
  const auto versions = logic::parseRomVersions(result);
  ASSERT_TRUE(versions.has_value());
  ASSERT_EQ(versions->size(), 2U) << "没有文件名的项与不是对象的项跳过";
  const auto choices = logic::buildRomChoices(*versions);
  EXPECT_EQ(choices[0], (contracts::RomChoice{"yx-v9.0-98.rom", "V9.0-98", "yx-v9.0-98.rom（1024 KB）", true}));
  EXPECT_EQ(choices[1], (contracts::RomChoice{"mine.rom", "mine.rom", "512 KB", false})) << "版本名就是文件名时说明里只有大小";
  EXPECT_FALSE(logic::parseRomVersions(json::object()).has_value());
  EXPECT_FALSE(logic::parseRomVersions({{"versions", 1}}).has_value());
}

TEST(MachinesRules, ErrorTextFallsBack) {
  EXPECT_EQ(logic::machineErrorText({"x", "核心未启动"}), "核心未启动");
  EXPECT_EQ(logic::machineErrorText({"x", ""}), "操作失败。");
}

/** 带假核心的“机型与 ROM”控制器。 */
struct RomFixture {
  test::FakeCoreGateway core;
  test::FakeBroker broker{core};
  test::FakeShellApi shell;
  test::FakeRomArchive archive;
  logic::RomController controller{broker, core, archive};
  std::function<void()> detach;
  int changes{0};
  std::function<void()> unsubscribe;

  RomFixture() {
    reply("machines.list", machinesResult());
    reply("machines.listRoms", {{"versions", json::array()}});
    unsubscribe = controller.subscribe([this] { ++changes; });
  }

  void attach() { detach = controller.attach(shell); }
  void reply(const std::string& name, const json& result) {
    core.replies[name] = [result](const json&) { return CoreReply::success(result); };
  }
  void fail(const std::string& name, const std::string& message) {
    core.replies[name] = [message](const json&) { return CoreReply::failure("machines.romInvalid", message); };
  }
  [[nodiscard]] const test::FakeCoreGateway::Call* last(const std::string& name) const {
    for (auto it = core.calls.rbegin(); it != core.calls.rend(); ++it) {
      if (it->name == name) return &*it;
    }
    return nullptr;
  }
};

TEST(RomController, ListsOnlyMachinesThatNeedRom) {
  RomFixture f;
  EXPECT_EQ(f.controller.view().load, MachinesLoad::Loading);
  f.attach();
  const auto view = f.controller.view();
  EXPECT_EQ(view.load, MachinesLoad::Ready);
  ASSERT_EQ(view.rows.size(), 3U);
  EXPECT_EQ(view.rows[1].status, "SB2K_ROM.NES（512 KB）");
  EXPECT_FALSE(view.rows[2].supported);
  EXPECT_GE(f.changes, 1);
}

TEST(RomController, ReadFailureShowsTheCoreMessage) {
  RomFixture f;
  f.fail("machines.list", "核心未启动");
  f.attach();
  EXPECT_EQ(f.controller.view().load, MachinesLoad::Failed);
  EXPECT_EQ(f.controller.view().message, "核心未启动");
  EXPECT_TRUE(f.controller.view().rows.empty());
}

TEST(RomController, ChooseAddsOrReplacesAndNotifiesWithTheFileName) {
  RomFixture f;
  f.attach();
  f.reply("machines.openRom", {{"canceled", false}, {"machine", machine("sb97", "小霸王 SB97", true, true, {{"fileName", "SB97.ROM"}, {"size", 524288}})}});
  f.controller.choose("sb97");
  EXPECT_EQ(f.last("machines.openRom")->params, (json{{"machine", "sb97"}}));
  ASSERT_EQ(f.shell.notices.size(), 1U);
  EXPECT_EQ(f.shell.notices[0].first, "已添加 小霸王 SB97 的 ROM：SB97.ROM");
  EXPECT_EQ(f.shell.notices[0].second, contracts::NotificationLevel::Success);
  f.reply("machines.openRom", {{"canceled", false}, {"machine", machine("sb2000", "小霸王 SB2000", true, true, {{"fileName", "NEW.NES"}, {"size", 524304}})}});
  f.controller.choose("sb2000");
  EXPECT_EQ(f.shell.notices.back().first, "已替换 小霸王 SB2000 的 ROM：NEW.NES");
}

/** 两个版本：a.rom 没有选用，b.rom 是当前使用的。 */
json twoVersions() {
  return {{"versions", json::array({{{"fileName", "a.rom"}, {"size", 1048576}, {"label", "V8.0-C"}, {"selected", false}}, {{"fileName", "b.rom"}, {"size", 1048576}, {"label", "V9.0-98"}, {"selected", true}}})}};
}

TEST(RomController, ChooseOpensTheVersionDialogWhenTheMachineHasVersions) {
  RomFixture f;
  f.attach();
  f.reply("machines.listRoms", twoVersions());
  f.controller.choose("sb2000");
  EXPECT_EQ(f.last("machines.listRoms")->params, (json{{"machine", "sb2000"}}));
  EXPECT_EQ(f.last("machines.openRom"), nullptr) << "有版本时先让用户选，不直接弹文件窗口";
  EXPECT_EQ(f.shell.dialogs, (std::vector<std::string>{"machines.versions"}));
  const auto view = f.controller.choiceView();
  EXPECT_EQ(view.machine, "sb2000");
  EXPECT_EQ(view.name, "小霸王 SB2000");
  ASSERT_EQ(view.choices.size(), 2U);
  EXPECT_EQ(view.choices[0].label, "V8.0-C");
  EXPECT_TRUE(view.choices[1].selected);
}

TEST(RomController, ListingFailureIsNotifiedAndOpensNothing) {
  RomFixture f;
  f.attach();
  f.fail("machines.listRoms", "无法读取 ROM 目录");
  f.controller.choose("sb2000");
  EXPECT_TRUE(f.shell.dialogs.empty());
  ASSERT_EQ(f.shell.notices.size(), 1U);
  EXPECT_EQ(f.shell.notices[0].first, "无法读取 ROM 目录");
  EXPECT_EQ(f.shell.notices[0].second, contracts::NotificationLevel::Error);
}

TEST(RomController, PickingAVersionClosesTheDialogSelectsItAndNotifies) {
  RomFixture f;
  f.attach();
  f.reply("machines.listRoms", twoVersions());
  f.controller.choose("sb2000");
  f.controller.pickVersion("a.rom");
  EXPECT_EQ(f.shell.dialogs, (std::vector<std::string>{"machines.versions", "machines.versions"})) << "第二次是关闭";
  EXPECT_EQ(f.last("machines.selectRom")->params, (json{{"machine", "sb2000"}, {"fileName", "a.rom"}}));
  ASSERT_EQ(f.shell.notices.size(), 1U);
  EXPECT_EQ(f.shell.notices[0].first, "已替换 小霸王 SB2000 的 ROM：a.rom");
  EXPECT_EQ(f.shell.notices[0].second, contracts::NotificationLevel::Success);
  f.fail("machines.selectRom", "这个机型的 ROM 目录里没有 a.rom");
  f.controller.pickVersion("a.rom");
  EXPECT_EQ(f.shell.notices.back().first, "这个机型的 ROM 目录里没有 a.rom");
  EXPECT_EQ(f.shell.notices.back().second, contracts::NotificationLevel::Error);
}

TEST(RomController, PickingTheCurrentVersionOnlyClosesTheDialog) {
  RomFixture f;
  f.attach();
  f.reply("machines.listRoms", twoVersions());
  f.controller.choose("sb2000");
  f.controller.pickVersion("b.rom");
  EXPECT_EQ(f.shell.dialogs.size(), 2U);
  EXPECT_EQ(f.last("machines.selectRom"), nullptr);
  EXPECT_TRUE(f.shell.notices.empty());
}

TEST(RomController, PickingAVersionForAMachineWithoutARomSaysAdded) {
  RomFixture f;
  f.attach();
  f.reply("machines.listRoms", twoVersions());
  f.controller.choose("sb97");
  f.controller.pickVersion("a.rom");
  EXPECT_EQ(f.shell.notices.back().first, "已添加 小霸王 SB97 的 ROM：a.rom");
}

TEST(RomController, PickingAFileClosesTheDialogAndOpensTheFileWindowForTheSameMachine) {
  RomFixture f;
  f.attach();
  f.reply("machines.listRoms", twoVersions());
  f.controller.choose("sb2000");
  f.reply("machines.openRom", {{"canceled", false}, {"machine", machine("sb2000", "小霸王 SB2000", true, true, {{"fileName", "OWN.ROM"}, {"size", 524288}})}});
  f.controller.pickFile();
  EXPECT_EQ(f.shell.dialogs.size(), 2U);
  EXPECT_EQ(f.last("machines.openRom")->params, (json{{"machine", "sb2000"}}));
  EXPECT_EQ(f.shell.notices.back().first, "已替换 小霸王 SB2000 的 ROM：OWN.ROM");
}

TEST(RomController, CancelIsSilentAndErrorsAreNotified) {
  RomFixture f;
  f.attach();
  f.reply("machines.openRom", {{"canceled", true}});
  f.controller.choose("sb97");
  EXPECT_TRUE(f.shell.notices.empty());
  f.fail("machines.openRom", "小霸王 SB2000 的 ROM 的 PRG 必须是 512KB");
  f.controller.choose("sb2000");
  ASSERT_EQ(f.shell.notices.size(), 1U);
  EXPECT_EQ(f.shell.notices[0].first, "小霸王 SB2000 的 ROM 的 PRG 必须是 512KB");
  EXPECT_EQ(f.shell.notices[0].second, contracts::NotificationLevel::Error);
}

TEST(RomController, ChooseDirectorySummarizesTheImportAndCancelIsSilent) {
  RomFixture f;
  f.attach();
  f.reply("machines.openRoms", {{"canceled", true}});
  f.controller.chooseDirectory();
  EXPECT_TRUE(f.shell.notices.empty());
  f.reply("machines.openRoms", {{"canceled", false}, {"added", json::array({machine("sb2000", "小霸王 SB2000", true, true)})}, {"skipped", json::array({{{"fileName", "x.rom"}, {"reason", "unrecognized"}}})}});
  f.controller.chooseDirectory();
  ASSERT_EQ(f.shell.notices.size(), 1U);
  EXPECT_EQ(f.shell.notices[0].first, "已从目录添加 1 个机型的 ROM；1 个文件认不出是哪个机型的 ROM，已跳过");
  EXPECT_EQ(f.shell.notices[0].second, contracts::NotificationLevel::Success);
  f.fail("machines.openRoms", "找不到目录");
  f.controller.chooseDirectory();
  EXPECT_EQ(f.shell.notices.back().first, "找不到目录");
  EXPECT_EQ(f.shell.notices.back().second, contracts::NotificationLevel::Error);
}

TEST(RomController, RemoveNotifiesAndOpenDirectoryReportsFailure) {
  RomFixture f;
  f.attach();
  f.controller.remove("sb2000");
  EXPECT_EQ(f.last("machines.removeRom")->params, (json{{"machine", "sb2000"}}));
  EXPECT_EQ(f.shell.notices.back().first, "已移除 小霸王 SB2000 的 ROM");
  f.controller.openDirectory();
  EXPECT_NE(f.last("machines.openRomDirectory"), nullptr);
  const std::size_t notices = f.shell.notices.size();
  f.fail("machines.openRomDirectory", "无法打开 ROM 目录：没有权限");
  f.controller.openDirectory();
  ASSERT_EQ(f.shell.notices.size(), notices + 1);
  EXPECT_EQ(f.shell.notices.back().first, "无法打开 ROM 目录：没有权限");
}

TEST(RomController, MachinesChangedReloadsAndCoreRestartClears) {
  RomFixture f;
  f.attach();
  f.reply("machines.list", {{"machines", json::array({machine("sb97", "小霸王 SB97", true, true, {{"fileName", "A.ROM"}, {"size", 524288}})})}});
  f.core.emitEvent("machines.changed", {{"machine", "sb97"}});
  ASSERT_EQ(f.controller.view().rows.size(), 1U);
  EXPECT_TRUE(f.controller.view().rows[0].hasRom);
  f.core.setState(contracts::CoreState::Starting);
  EXPECT_EQ(f.controller.view().load, MachinesLoad::Loading);
  EXPECT_TRUE(f.controller.view().rows.empty());
  f.detach();
  EXPECT_EQ(f.core.subscriberCount(), 0U);
}

TEST(MachinesModule, RegistersTheDialogTheCommandAndTheSettingsMenuItem) {
  test::FakeCoreGateway core;
  test::FakeBroker broker{core};
  test::FakeRomArchive archive;
  logic::RomController rom(broker, core, archive);
  const auto module = logic::createMachinesModule(rom);
  EXPECT_EQ(module.name, "machines");
  ASSERT_EQ(module.dialogs.size(), 2U);
  EXPECT_EQ(module.dialogs[0].id, "machines.rom");
  EXPECT_EQ(module.dialogs[0].title, "机型与 ROM");
  EXPECT_EQ(module.dialogs[1].id, "machines.versions");
  EXPECT_EQ(module.dialogs[1].title, "选择 ROM 版本");
  ASSERT_EQ(module.commands.size(), 1U);
  EXPECT_EQ(module.commands[0].id, "machines.open");
  EXPECT_TRUE(module.commands[0].defaultShortcut.empty());
  test::FakeShellApi shell;
  module.commands[0].run(shell);
  EXPECT_EQ(shell.dialogs, (std::vector<std::string>{"machines.rom"}));
  ASSERT_EQ(module.menuItems.size(), 1U);
  EXPECT_EQ(module.menuItems[0].menu, "settings");
  EXPECT_EQ(module.menuItems[0].command, "machines.open");
}

TEST(MachinesModule, AttachConnectsTheControllerAndDetachDisconnectsIt) {
  test::FakeCoreGateway core;
  test::FakeBroker broker{core};
  test::FakeShellApi shell;
  test::FakeRomArchive archive;
  logic::RomController rom(broker, core, archive);
  const auto module = logic::createMachinesModule(rom);
  const auto detach = module.attach(shell);
  EXPECT_EQ(core.subscriberCount(), 2U);
  detach();
  EXPECT_EQ(core.subscriberCount(), 0U);
  EXPECT_TRUE(archive.progressHandlers.empty());
}

/** 把下载请求留着不回复的请求中转，用它模拟下载进行中。 */
class HoldingBroker final : public contracts::RequestBroker {
 public:
  explicit HoldingBroker(test::FakeCoreGateway& gateway) : gateway_(gateway) {}

  void request(const std::string& name, json params, contracts::CoreReplyHandler done) override {
    if (name == "machines.downloadRoms") {
      ++downloads;
      held = std::move(done);
      return;
    }
    gateway_.request(name, std::move(params), std::move(done));
  }

  contracts::CoreReplyHandler held;
  int downloads{0};

 private:
  test::FakeCoreGateway& gateway_;
};

TEST(RomController, DownloadShowsProgressWhileRunningAndIgnoresRepeatedClicks) {
  test::FakeCoreGateway core;
  core.replies["machines.list"] = [](const json&) { return CoreReply::success(machinesResult()); };
  HoldingBroker broker(core);
  test::FakeRomArchive archive;
  test::FakeShellApi shell;
  logic::RomController controller(broker, core, archive);
  const auto detach = controller.attach(shell);

  EXPECT_FALSE(controller.view().downloading);
  archive.publishProgress(0.5);
  EXPECT_DOUBLE_EQ(controller.view().downloadProgress, 0) << "没在下载时进度不记";

  controller.download();
  controller.download();
  EXPECT_EQ(broker.downloads, 1) << "下载中再点不会重复发起";
  EXPECT_TRUE(controller.view().downloading);
  EXPECT_DOUBLE_EQ(controller.view().downloadProgress, 0);
  archive.publishProgress(0.4);
  EXPECT_DOUBLE_EQ(controller.view().downloadProgress, 0.4);

  broker.held(CoreReply::success({{"added", json::array()}, {"skipped", json::array()}, {"versions", 0}}));
  EXPECT_FALSE(controller.view().downloading) << "完成后恢复";
  EXPECT_DOUBLE_EQ(controller.view().downloadProgress, 0);
  controller.download();
  EXPECT_EQ(broker.downloads, 2);
  broker.held(CoreReply::failure("machines.downloadFailed", "网络不通"));
  EXPECT_FALSE(controller.view().downloading) << "出错后也恢复";
  EXPECT_EQ(shell.notices.back().first, "网络不通");
  detach();
}

}  // namespace
}  // namespace ember::win32
