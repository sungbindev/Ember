/*
 * ------------------------------------------------------------------------
 * 名称：cheats-logic-test.cpp
 * 说明：金手指模块逻辑的测试：纯规则（核心结果的读取、
 *       数字与文字的写法、添加与编辑与搜索请求的检查）、
 *       控制器（读取、启用与删除、清空先询问、编辑区、保存、
 *       总开关、导入导出、内存搜索、事件、断开）与模块的登记项。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-10
 * 备注：核心的回复用假网关给；控制器收到的通知记在假外壳里。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include "logic/cheats/cheats-controller.hpp"
#include "logic/cheats/cheats-module.hpp"
#include "logic/cheats/cheats-rules.hpp"
#include "support/fakes.hpp"

namespace ember::win32 {
namespace {

using contracts::CheatsLoad;
using contracts::CoreReply;
using nlohmann::json;

json freezeEntry(int id, int address, int value, const std::string& name, bool enabled = true) {
  return {{"id", id}, {"kind", "freeze"}, {"address", address}, {"value", value}, {"width", 1}, {"name", name}, {"enabled", enabled}};
}

json patchEntry(int id) { return {{"id", id}, {"kind", "patch"}, {"address", 0x8123}, {"value", 0x42}, {"width", 1}, {"compare", 0x10}, {"code", "SXIOPO"}, {"enabled", false}}; }

json listing(bool available = true, bool powered = true, int limit = 8) {
  return {{"available", available}, {"powered", powered}, {"enabled", true}, {"limit", limit}, {"cheats", json::array({freezeEntry(1, 117, 99, "生命"), patchEntry(2)})}};
}

/* ---------------------------------------------------------------- 规则 */

TEST(CheatsRules, ParsesTheListingAndSkipsBrokenEntries) {
  auto result = listing();
  result["cheats"].push_back(5);
  result["cheats"].push_back({{"id", 9}, {"kind", "other"}, {"address", 1}, {"value", 1}, {"width", 1}});
  result["cheats"].push_back({{"id", 10}, {"kind", "freeze"}, {"address", 0x10000}, {"value", 1}, {"width", 1}});
  const auto parsed = logic::parseCheatListing(result);
  ASSERT_TRUE(parsed.has_value());
  EXPECT_TRUE(parsed->available);
  EXPECT_TRUE(parsed->powered);
  EXPECT_EQ(parsed->limit, 8);
  ASSERT_EQ(parsed->items.size(), 2U);
  EXPECT_TRUE(parsed->items[1].patch);
  EXPECT_EQ(parsed->items[1].compare, 0x10);
  EXPECT_FALSE(parsed->items[1].enabled);
  EXPECT_FALSE(logic::parseCheatListing(json::object()).has_value());
}

TEST(CheatsRules, WritesAddressesValuesAndRows) {
  EXPECT_EQ(logic::addressText(0x75), "$0075");
  EXPECT_EQ(logic::valueText(99, 1), "99 ($63)");
  EXPECT_EQ(logic::valueText(0x1234, 2), "4660 ($1234)");
  const auto row = logic::toRow(*logic::parseCheatItem(patchEntry(2)));
  EXPECT_EQ(row.kind, "补丁");
  EXPECT_EQ(row.address, "$8123");
  EXPECT_EQ(row.value, "66 ($42)");
  EXPECT_EQ(row.compare, "$10");
  EXPECT_EQ(row.code, "SXIOPO");
  EXPECT_EQ(logic::toRow(*logic::parseCheatItem(freezeEntry(1, 117, 99, "生命"))).kind, "冻结");
}

TEST(CheatsRules, ParsesNumbersInDecimalOrHex) {
  EXPECT_EQ(logic::parseNumber("99", false), 99);
  EXPECT_EQ(logic::parseNumber("$63", false), 99);
  EXPECT_EQ(logic::parseNumber(" 0x63 ", false), 99);
  EXPECT_EQ(logic::parseNumber("ff", true), 255);
  EXPECT_EQ(logic::parseNumber("-5", false, true), -5);
  EXPECT_FALSE(logic::parseNumber("-5", false).has_value());
  EXPECT_FALSE(logic::parseNumber("-$5", false, true).has_value());
  EXPECT_FALSE(logic::parseNumber("abc", false).has_value());
  EXPECT_FALSE(logic::parseNumber("", false).has_value());
}

TEST(CheatsRules, LimitsTheNameWithoutCuttingACharacter) {
  const std::string name(30 * 3, 'x');
  EXPECT_EQ(logic::limitName(name).size(), 64U);
  std::string chinese;
  for (int i = 0; i < 30; ++i) chinese += "金";
  EXPECT_EQ(logic::limitName(chinese).size(), 63U);
  EXPECT_EQ(logic::limitName("短"), "短");
}

TEST(CheatsRules, AddRequestFromACodeOrFromAddressAndValue) {
  contracts::CheatDraft draft;
  draft.useCode = true;
  draft.code = " SXIOPO ";
  draft.name = "无敌";
  auto request = logic::buildAddRequest(draft);
  EXPECT_TRUE(request.check.ok);
  EXPECT_EQ(request.request, "cheats.add");
  EXPECT_EQ(request.params, (json{{"code", "SXIOPO"}, {"name", "无敌"}}));
  draft.code = "";
  EXPECT_TRUE(logic::buildAddRequest(draft).check.code);

  contracts::CheatDraft fields;
  fields.useCode = false;
  fields.address = "$75";
  fields.value = "99";
  fields.width = 2;
  request = logic::buildAddRequest(fields);
  EXPECT_TRUE(request.check.ok);
  EXPECT_EQ(request.params, (json{{"kind", "freeze"}, {"address", 117}, {"value", 99}, {"width", 2}}));

  fields.patch = true;
  fields.compare = "$42";
  request = logic::buildAddRequest(fields);
  EXPECT_EQ(request.params, (json{{"kind", "patch"}, {"address", 117}, {"value", 99}, {"compare", 66}}));
  fields.compare = "256";
  EXPECT_TRUE(logic::buildAddRequest(fields).check.compare);
}

TEST(CheatsRules, AddRequestMarksEveryBadInput) {
  contracts::CheatDraft fields;
  fields.useCode = false;
  fields.address = "zz";
  fields.value = "300";
  fields.width = 1;
  const auto request = logic::buildAddRequest(fields);
  EXPECT_FALSE(request.check.ok);
  EXPECT_TRUE(request.check.address);
  EXPECT_TRUE(request.check.value);
  EXPECT_FALSE(request.check.compare);
}

TEST(CheatsRules, EditRequestOnlyRenamesAPatchAndChecksTheFreezeValue) {
  contracts::CheatDraft draft;
  draft.name = "新名";
  draft.value = "300";
  draft.width = 1;
  auto request = logic::buildEditRequest(2, true, draft);
  EXPECT_TRUE(request.check.ok);
  EXPECT_EQ(request.params, (json{{"id", 2}, {"name", "新名"}}));
  request = logic::buildEditRequest(1, false, draft);
  EXPECT_TRUE(request.check.value);
  draft.value = "$FF";
  request = logic::buildEditRequest(1, false, draft);
  EXPECT_EQ(request.params, (json{{"id", 1}, {"name", "新名"}, {"value", 255}, {"width", 1}}));
}

TEST(CheatsRules, SearchRequestsNeedAValueOnlyWhenTheConditionDoes) {
  contracts::CheatSearchInput input;
  input.compare = "any";
  auto request = logic::buildSearchStart(input);
  EXPECT_TRUE(request.check.ok);
  EXPECT_EQ(request.params, (json{{"width", 1}, {"isSigned", false}}));

  input.compare = "equal";
  EXPECT_TRUE(logic::buildSearchStart(input).check.value);
  input.value = "-1";
  EXPECT_TRUE(logic::buildSearchStart(input).check.value);
  input.isSigned = true;
  request = logic::buildSearchStart(input);
  EXPECT_TRUE(request.check.ok);
  EXPECT_EQ(request.params["value"], -1);
  input.value = "200";
  EXPECT_TRUE(logic::buildSearchStart(input).check.value);

  contracts::CheatSearchInput filter;
  filter.compare = "changed";
  EXPECT_TRUE(logic::buildSearchFilter(7, filter).check.ok);
  filter.compare = "increased";
  EXPECT_EQ(logic::buildSearchFilter(7, filter).params, (json{{"id", 7}, {"compare", "increased"}}));
  filter.value = "2";
  EXPECT_EQ(logic::buildSearchFilter(7, filter).params["value"], 2);
  filter.compare = "equal";
  filter.value = "";
  EXPECT_TRUE(logic::buildSearchFilter(7, filter).check.value);
}

/* ---------------------------------------------------------------- 控制器 */

struct Fixture {
  test::FakeCoreGateway core;
  test::FakeBroker broker{core};
  test::FakeShellApi shell;
  test::FakeConfirmation confirmation;
  test::FakeShellState state;
  logic::CheatsController controller{broker, core, confirmation, state};
  std::function<void()> detach;
  std::function<void()> unsubscribe;
  int changes{0};

  Fixture() {
    reply("cheats.list", listing());
    unsubscribe = controller.subscribe([this] { ++changes; });
  }

  void attach() { detach = controller.attach(shell); }
  void reply(const std::string& name, const json& result) {
    core.replies[name] = [result](const json&) { return CoreReply::success(result); };
  }
  void fail(const std::string& name, const std::string& message) {
    core.replies[name] = [message](const json&) { return CoreReply::failure("cheats.failed", message); };
  }
  [[nodiscard]] const test::FakeCoreGateway::Call* last(const std::string& name) const {
    for (auto it = core.calls.rbegin(); it != core.calls.rend(); ++it) {
      if (it->name == name) return &*it;
    }
    return nullptr;
  }
  [[nodiscard]] int count(const std::string& name) const {
    int total = 0;
    for (const auto& call : core.calls) total += call.name == name ? 1 : 0;
    return total;
  }
};

TEST(CheatsController, LoadsOnAttachAndShowsTheRows) {
  Fixture f;
  EXPECT_EQ(f.controller.view().load, CheatsLoad::Loading);
  f.attach();
  const auto view = f.controller.view();
  EXPECT_EQ(view.load, CheatsLoad::Ready);
  EXPECT_TRUE(view.available);
  EXPECT_TRUE(view.powered);
  EXPECT_EQ(view.limit, 8);
  ASSERT_EQ(view.rows.size(), 2U);
  EXPECT_EQ(view.rows[0].name, "生命");
  EXPECT_EQ(view.rows[0].address, "$0075");
  EXPECT_EQ(view.rows[0].value, "99 ($63)");
  EXPECT_FALSE(view.rows[1].enabled);
  EXPECT_GT(f.shell.refreshes, 0);
}

TEST(CheatsController, FailedListShowsTheCoreMessage) {
  Fixture f;
  f.fail("cheats.list", "读取失败了");
  f.attach();
  EXPECT_EQ(f.controller.view().load, CheatsLoad::Failed);
  EXPECT_EQ(f.controller.view().message, "读取失败了");
  EXPECT_TRUE(f.controller.view().rows.empty());
}

TEST(CheatsController, SetEnabledUsesTheCheatTheCoreReturnsAndFailureReloads) {
  Fixture f;
  f.attach();
  auto enabledPatch = patchEntry(2);
  enabledPatch["enabled"] = true;
  f.reply("cheats.update", {{"cheat", enabledPatch}});
  f.controller.setEnabled(2, true);
  EXPECT_EQ(f.last("cheats.update")->params, (json{{"id", 2}, {"enabled", true}}));
  EXPECT_TRUE(f.controller.view().rows[1].enabled);
  EXPECT_TRUE(f.shell.notices.empty());

  f.fail("cheats.update", "改不了");
  const int lists = f.count("cheats.list");
  f.controller.setEnabled(1, false);
  ASSERT_EQ(f.shell.notices.size(), 1U);
  EXPECT_EQ(f.shell.notices[0].first, "改不了");
  EXPECT_EQ(f.shell.notices[0].second, contracts::NotificationLevel::Error);
  EXPECT_EQ(f.count("cheats.list"), lists + 1);
}

TEST(CheatsController, RemovingARowDropsItFromTheListAndFailureKeepsIt) {
  Fixture f;
  f.attach();
  f.controller.remove(1);
  EXPECT_EQ(f.last("cheats.remove")->params, (json{{"id", 1}}));
  EXPECT_EQ(f.controller.view().rows.size(), 1U);
  f.fail("cheats.remove", "删不掉");
  f.controller.remove(2);
  EXPECT_EQ(f.controller.view().rows.size(), 1U);
  EXPECT_EQ(f.shell.notices.back().first, "删不掉");
}

TEST(CheatsController, ClearAllAsksFirstAndTellsTheCount) {
  Fixture f;
  f.attach();
  f.confirmation.answer = false;
  f.controller.clearAll();
  EXPECT_EQ(f.confirmation.asked.size(), 1U);
  EXPECT_EQ(f.last("cheats.clear"), nullptr);
  f.confirmation.answer = true;
  f.reply("cheats.clear", {{"removed", 2}});
  f.controller.clearAll();
  EXPECT_NE(f.last("cheats.clear"), nullptr);
  EXPECT_TRUE(f.controller.view().rows.empty());
  EXPECT_EQ(f.shell.notices.back().first, "已删除 2 项金手指");
  EXPECT_EQ(f.shell.notices.back().second, contracts::NotificationLevel::Success);
}

TEST(CheatsController, BeginAddOpensAFreshEditorEachTimeAndTheLimitStopsIt) {
  Fixture f;
  f.attach();
  f.controller.beginAdd();
  auto editor = f.controller.view().editor;
  EXPECT_TRUE(editor.open);
  EXPECT_EQ(editor.editId, 0);
  EXPECT_TRUE(editor.draft.useCode);
  const auto first = editor.revision;
  EXPECT_EQ(f.shell.dialogs, (std::vector<std::string>{"cheats.add"}));
  f.controller.cancelEditor();
  EXPECT_FALSE(f.controller.view().editor.open);
  EXPECT_EQ(f.shell.dialogs, (std::vector<std::string>{"cheats.add", "cheats.add"})) << "取消时关掉对话框";
  f.controller.beginAdd();
  EXPECT_GT(f.controller.view().editor.revision, first);

  Fixture full;
  full.reply("cheats.list", listing(true, true, 2));
  full.attach();
  full.controller.beginAdd();
  EXPECT_FALSE(full.controller.view().editor.open);
  EXPECT_TRUE(full.shell.dialogs.empty());
  EXPECT_EQ(full.shell.notices.back().first, "金手指最多 2 项，先删掉不用的");
}

TEST(CheatsController, EditOpensTheEditDialogAndSwitchingClosesTheOtherOne) {
  Fixture f;
  f.attach();
  f.controller.beginAdd();
  f.controller.beginEdit(1);
  EXPECT_EQ(f.shell.dialogs, (std::vector<std::string>{"cheats.add", "cheats.add", "cheats.edit"})) << "先关掉添加对话框再打开编辑对话框";
  EXPECT_EQ(f.controller.view().editor.editId, 1);
  f.controller.cancelEditor();
  EXPECT_EQ(f.shell.dialogs.back(), "cheats.edit");
  EXPECT_EQ(f.shell.dialogs.size(), 4U);
}

TEST(CheatsController, TheUserClosingTheDialogDropsTheEditorWithoutClosingItAgain) {
  Fixture f;
  f.attach();
  f.controller.beginAdd();
  const int changes = f.changes;
  f.controller.editorClosed();
  EXPECT_FALSE(f.controller.view().editor.open);
  EXPECT_GT(f.changes, changes);
  EXPECT_EQ(f.shell.dialogs.size(), 1U);
  f.controller.cancelEditor();
  EXPECT_EQ(f.shell.dialogs.size(), 1U);
}

TEST(CheatsController, SaveAddsACheatAndClosesTheEditorAndItsDialog) {
  Fixture f;
  f.attach();
  f.reply("cheats.add", {{"cheat", freezeEntry(3, 0x40, 5, "金钱")}});
  f.controller.beginAdd();
  contracts::CheatDraft draft;
  draft.useCode = false;
  draft.address = "$40";
  draft.value = "5";
  draft.name = "金钱";
  const auto check = f.controller.save(draft);
  EXPECT_TRUE(check.ok);
  EXPECT_EQ(f.last("cheats.add")->params, (json{{"kind", "freeze"}, {"address", 64}, {"value", 5}, {"name", "金钱"}, {"width", 1}}));
  const auto view = f.controller.view();
  EXPECT_FALSE(view.editor.open);
  ASSERT_EQ(view.rows.size(), 3U);
  EXPECT_EQ(f.shell.dialogs, (std::vector<std::string>{"cheats.add", "cheats.add"}));
}

TEST(CheatsController, SaveWithBadInputSendsNothingAndAFailedSaveKeepsTheEditor) {
  Fixture f;
  f.attach();
  f.controller.beginAdd();
  contracts::CheatDraft draft;
  draft.useCode = false;
  draft.address = "zz";
  draft.value = "1";
  const auto check = f.controller.save(draft);
  EXPECT_FALSE(check.ok);
  EXPECT_TRUE(check.address);
  EXPECT_EQ(f.last("cheats.add"), nullptr);

  draft.address = "10";
  f.fail("cheats.add", "码不对");
  EXPECT_TRUE(f.controller.save(draft).ok);
  EXPECT_TRUE(f.controller.view().editor.open);
  EXPECT_EQ(f.shell.notices.back().first, "码不对");
}

TEST(CheatsController, EditingAPatchOnlyChangesTheName) {
  Fixture f;
  f.attach();
  f.controller.beginEdit(2);
  const auto editor = f.controller.view().editor;
  EXPECT_TRUE(editor.open);
  EXPECT_TRUE(editor.editingPatch);
  EXPECT_EQ(editor.draft.address, "$8123");
  auto renamed = patchEntry(2);
  renamed["name"] = "改了名";
  f.reply("cheats.update", {{"cheat", renamed}});
  auto draft = editor.draft;
  draft.name = "改了名";
  EXPECT_TRUE(f.controller.save(draft).ok);
  EXPECT_EQ(f.last("cheats.update")->params, (json{{"id", 2}, {"name", "改了名"}}));
  EXPECT_EQ(f.controller.view().rows[1].name, "改了名");
  EXPECT_FALSE(f.controller.view().editor.open);
}

TEST(CheatsController, EditorIsClosedWhenTheEditedCheatIsGone) {
  Fixture f;
  f.attach();
  f.controller.beginEdit(1);
  f.reply("cheats.list", {{"available", true}, {"powered", true}, {"enabled", true}, {"limit", 8}, {"cheats", json::array({patchEntry(2)})}});
  f.core.emitEvent("cheats.changed", json::object());
  EXPECT_FALSE(f.controller.view().editor.open);
  EXPECT_EQ(f.controller.view().rows.size(), 1U);
}

TEST(CheatsController, MasterSwitchIsSavedInTheShellStateAndTheMenuFollowsIt) {
  Fixture f;
  f.attach();
  EXPECT_TRUE(f.controller.masterEnabled());
  const int refreshes = f.shell.refreshes;
  f.controller.setMasterEnabled(false);
  EXPECT_EQ(f.last("cheats.setEnabled")->params, (json{{"enabled", false}}));
  EXPECT_FALSE(f.state.state.layout.cheatsEnabled) << "总开关保存到外壳设置";
  EXPECT_FALSE(f.controller.masterEnabled());
  EXPECT_FALSE(f.controller.view().enabled);
  EXPECT_GT(f.shell.refreshes, refreshes);
  f.controller.toggleMaster();
  EXPECT_TRUE(f.controller.masterEnabled());
  EXPECT_TRUE(f.state.state.layout.cheatsEnabled);
  // 失败只通知，保存的选择不变，核心重启后再送。
  f.fail("cheats.setEnabled", "送不到核心");
  f.controller.toggleMaster();
  EXPECT_FALSE(f.controller.masterEnabled());
  EXPECT_FALSE(f.state.state.layout.cheatsEnabled);
  EXPECT_EQ(f.shell.notices.back().first, "送不到核心");
}

TEST(CheatsController, ImportAndExportTellTheResultAndStaySilentWhenCanceled) {
  Fixture f;
  f.attach();
  f.reply("cheats.openImportFile", {{"canceled", true}});
  f.controller.importFile();
  EXPECT_TRUE(f.shell.notices.empty());
  f.reply("cheats.openImportFile", {{"added", 2}, {"skipped", 1}});
  f.controller.importFile();
  EXPECT_EQ(f.shell.notices.back().first, "已导入 2 项金手指，跳过 1 项（重复、不合格或超过上限）");
  f.reply("cheats.openImportFile", {{"added", 3}, {"skipped", 0}});
  f.controller.importFile();
  EXPECT_EQ(f.shell.notices.back().first, "已导入 3 项金手指");
  f.reply("cheats.openExportFile", {{"count", 2}});
  f.controller.exportFile();
  EXPECT_EQ(f.shell.notices.back().first, "已导出 2 项金手指");
  f.fail("cheats.openExportFile", "写不了文件");
  f.controller.exportFile();
  EXPECT_EQ(f.shell.notices.back().second, contracts::NotificationLevel::Error);
}

json searchResult(int count, const json& matches = json::array()) { return {{"search", {{"id", 7}, {"count", count}}}, {"matches", matches}}; }

TEST(CheatsController, SearchStartListsTheMatchesAndFilterNarrowsThem) {
  Fixture f;
  f.attach();
  f.reply("cheats.searchStart", {{"search", {{"id", 7}, {"count", 2}}}});
  f.reply("cheats.searchList", searchResult(2, json::array({{{"address", 117}, {"value", 3}, {"previous", 3}}, {{"address", 118}, {"value", 3}, {"previous", 4}}})));
  contracts::CheatSearchInput input;
  input.compare = "equal";
  input.value = "3";
  EXPECT_TRUE(f.controller.searchStart(input).ok);
  EXPECT_EQ(f.last("cheats.searchStart")->params, (json{{"width", 1}, {"isSigned", false}, {"compare", "equal"}, {"value", 3}}));
  auto view = f.controller.view();
  EXPECT_TRUE(view.search.started);
  EXPECT_EQ(view.search.count, 2);
  ASSERT_EQ(view.search.matches.size(), 2U);
  EXPECT_EQ(view.search.matches[0].addressText, "$0075");
  EXPECT_EQ(view.search.matches[1].previous, "4");

  f.reply("cheats.searchFilter", {{"search", {{"id", 7}, {"count", 1}}}});
  f.reply("cheats.searchList", searchResult(1, json::array({{{"address", 118}, {"value", 2}, {"previous", 3}}})));
  contracts::CheatSearchInput filter;
  filter.compare = "changed";
  EXPECT_TRUE(f.controller.searchFilter(filter).ok);
  EXPECT_EQ(f.last("cheats.searchFilter")->params, (json{{"id", 7}, {"compare", "changed"}}));
  view = f.controller.view();
  EXPECT_EQ(view.search.count, 1);
  ASSERT_EQ(view.search.matches.size(), 1U);

  f.controller.searchClose();
  EXPECT_EQ(f.last("cheats.searchClose")->params, (json{{"id", 7}}));
  EXPECT_FALSE(f.controller.view().search.started);
}

TEST(CheatsRules, RestartingWithAComparisonThatNeedsAPreviousSearchStartsOverFromAll) {
  contracts::CheatSearchInput input;
  input.compare = "changed";
  EXPECT_EQ(logic::buildSearchStart(input).params, (json{{"width", 1}, {"isSigned", false}}));
  input.compare = "decreased";
  EXPECT_EQ(logic::buildSearchStart(input).params, (json{{"width", 1}, {"isSigned", false}}));
}

TEST(CheatsController, AFailedRestartLeavesTheSearchClosedAndTheViewInSync) {
  Fixture f;
  f.attach();
  f.reply("cheats.searchStart", {{"search", {{"id", 7}, {"count", 2}}}});
  f.reply("cheats.searchList", searchResult(2));
  contracts::CheatSearchInput input;
  input.compare = "any";
  EXPECT_TRUE(f.controller.searchStart(input).ok);
  ASSERT_TRUE(f.controller.view().search.started);
  f.fail("cheats.searchStart", "没有快照");
  const int before = f.changes;
  EXPECT_TRUE(f.controller.searchStart(input).ok);
  EXPECT_FALSE(f.controller.view().search.started);
  EXPECT_GT(f.changes, before) << "界面要跟着回到未开始的状态，否则“清除”点了没反应";
}

TEST(CheatsController, SearchWithBadValueSendsNothing) {
  Fixture f;
  f.attach();
  contracts::CheatSearchInput input;
  input.compare = "equal";
  input.value = "abc";
  const auto check = f.controller.searchStart(input);
  EXPECT_FALSE(check.ok);
  EXPECT_TRUE(check.value);
  EXPECT_EQ(f.last("cheats.searchStart"), nullptr);
  EXPECT_FALSE(f.controller.searchFilter(input).value);
  EXPECT_EQ(f.last("cheats.searchFilter"), nullptr);
}

TEST(CheatsController, AddFromAMatchFillsTheAddressAndTheCurrentValue) {
  Fixture f;
  f.attach();
  f.reply("cheats.searchStart", {{"search", {{"id", 7}, {"count", 1}}}});
  f.reply("cheats.searchList", searchResult(1, json::array({{{"address", 117}, {"value", 3}, {"previous", 3}}})));
  contracts::CheatSearchInput input;
  input.width = 2;
  input.compare = "any";
  EXPECT_TRUE(f.controller.searchStart(input).ok);
  f.controller.beginAddFromMatch(117, 2);
  const auto editor = f.controller.view().editor;
  EXPECT_TRUE(editor.open);
  EXPECT_EQ(editor.editId, 0);
  EXPECT_FALSE(editor.draft.useCode);
  EXPECT_EQ(editor.draft.address, "$0075");
  EXPECT_EQ(editor.draft.value, "3");
  EXPECT_EQ(editor.draft.width, 2);
}

TEST(CheatsController, ChangingTheGameDropsTheSearchAndTheEditor) {
  Fixture f;
  f.attach();
  f.reply("cheats.searchStart", {{"search", {{"id", 7}, {"count", 1}}}});
  f.reply("cheats.searchList", searchResult(1));
  contracts::CheatSearchInput input;
  input.compare = "any";
  EXPECT_TRUE(f.controller.searchStart(input).ok);
  f.controller.beginAdd();
  const int lists = f.count("cheats.list");
  f.core.emitEvent("cartridges.loaded", json::object());
  const auto view = f.controller.view();
  EXPECT_FALSE(view.search.started);
  EXPECT_FALSE(view.editor.open);
  EXPECT_EQ(f.shell.dialogs, (std::vector<std::string>{"cheats.add", "cheats.add"}));
  EXPECT_EQ(f.count("cheats.list"), lists + 1);
}

TEST(CheatsController, NoMachineClosesTheEditorAndTheSearch) {
  Fixture f;
  f.attach();
  f.controller.beginAdd();
  f.reply("cheats.list", {{"available", false}, {"powered", false}, {"enabled", true}, {"limit", 8}, {"cheats", json::array()}});
  f.core.emitEvent("runtime.stateChanged", {{"reason", "eject"}});
  const auto view = f.controller.view();
  EXPECT_FALSE(view.available);
  EXPECT_FALSE(view.editor.open);
  EXPECT_EQ(f.shell.dialogs.size(), 2U);
}

TEST(CheatsController, CoreRestartsReloadAndResendTheSavedMasterSwitch) {
  Fixture f;
  f.attach();
  f.controller.setMasterEnabled(false);
  f.core.setState(contracts::CoreState::Starting);
  EXPECT_EQ(f.controller.view().load, CheatsLoad::Loading);
  const int lists = f.count("cheats.list");
  const int sets = f.count("cheats.setEnabled");
  f.core.setState(contracts::CoreState::Running);
  EXPECT_EQ(f.count("cheats.list"), lists + 1);
  EXPECT_EQ(f.controller.view().load, CheatsLoad::Ready);
  // 核心每次启动总开关都是开，保存的关要再送一次。
  EXPECT_EQ(f.count("cheats.setEnabled"), sets + 1);
  EXPECT_EQ(f.last("cheats.setEnabled")->params, (json{{"enabled", false}}));
}

TEST(CheatsController, AttachingToARunningCoreResendsTheSavedMasterSwitch) {
  Fixture f;
  f.state.state.layout.cheatsEnabled = false;
  f.core.current.state = contracts::CoreState::Running;
  f.attach();
  EXPECT_EQ(f.last("cheats.setEnabled")->params, (json{{"enabled", false}}));
  EXPECT_FALSE(f.controller.view().enabled);
}

TEST(CheatsController, DetachStopsEventsAndSubscriptionsCanBeCanceled) {
  Fixture f;
  f.attach();
  f.detach();
  const int lists = f.count("cheats.list");
  f.core.emitEvent("cheats.changed", json::object());
  EXPECT_EQ(f.count("cheats.list"), lists);
  EXPECT_EQ(f.core.subscriberCount(), 0U);
  f.unsubscribe();
  const int changes = f.changes;
  f.controller.beginEdit(1);
  EXPECT_EQ(f.changes, changes);
}

/* ---------------------------------------------------------------- 模块 */

TEST(CheatsModule, RegistersTheDialogTheCommandsTheMenuItemsAndAttaches) {
  Fixture f;
  const auto module = logic::createCheatsModule(f.controller);
  EXPECT_EQ(module.name, "cheats");
  ASSERT_EQ(module.dialogs.size(), 3U);
  EXPECT_EQ(module.dialogs[0].id, "cheats.manager");
  EXPECT_EQ(module.dialogs[0].title, "金手指");
  EXPECT_TRUE(module.dialogs[0].modeless) << "打开着也能操作游戏";
  EXPECT_TRUE(module.dialogs[1].modeless);
  EXPECT_TRUE(module.dialogs[2].modeless);
  for (const auto& dialog : module.dialogs) EXPECT_TRUE(dialog.aboveMain) << "点游戏窗口时不会被盖到后面";
  EXPECT_EQ(module.dialogs[1].id, "cheats.add");
  EXPECT_EQ(module.dialogs[1].title, "添加金手指");
  EXPECT_TRUE(module.dialogs[1].fitMinHeight);
  EXPECT_EQ(module.dialogs[2].id, "cheats.edit");
  EXPECT_EQ(module.dialogs[2].title, "编辑金手指");
  ASSERT_EQ(module.commands.size(), 2U);
  EXPECT_EQ(module.commands[0].id, "cheats.open");
  module.commands[0].run(f.shell);
  EXPECT_EQ(f.shell.dialogs, (std::vector<std::string>{"cheats.manager"}));
  EXPECT_EQ(module.commands[1].id, "cheats.toggleEnabled");
  ASSERT_TRUE(module.commands[1].checked);
  const contracts::ShellViewState state;
  EXPECT_TRUE(module.commands[1].checked(state));
  f.attach();
  module.commands[1].run(f.shell);
  EXPECT_FALSE(module.commands[1].checked(state));
  ASSERT_EQ(module.menuItems.size(), 2U);
  EXPECT_EQ(module.menuItems[0].menu, "machine");
  EXPECT_TRUE(module.menuItems[0].separatorBefore);
  EXPECT_EQ(module.menuItems[1].command, "cheats.toggleEnabled");
  const auto detach = module.attach(f.shell);
  EXPECT_TRUE(static_cast<bool>(detach));
  detach();
}

}  // namespace
}  // namespace ember::win32
