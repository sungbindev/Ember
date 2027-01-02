/*
 * ------------------------------------------------------------------------
 * 名称：shell-logic-test.cpp
 * 说明：外壳逻辑的测试：快捷键的写法与检查、登记表的汇总与检查、外壳控制器（命令、菜单、面板、自动收缩、状态项、拖入文件）。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-19
 * 备注：行为规则见 docs/05-界面.md 第 2、5、6 节。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <algorithm>

#include "logic/shell/keybindings-controller.hpp"
#include "logic/shell/shell-controller.hpp"
#include "logic/shell/shell-module.hpp"
#include "logic/shell/shell-registry-builder.hpp"
#include "shared/shortcut/shortcut.hpp"
#include "support/fakes.hpp"

namespace ember::win32 {
namespace {

using contracts::ShellApi;
using contracts::ShellCommandDefinition;
using contracts::ShellModule;

const std::vector<char> kMnemonics = {'F', 'M', 'S', 'H'};

ShellCommandDefinition command(const std::string& id, const std::string& shortcut = "", std::function<void(ShellApi&)> run = {}) {
  ShellCommandDefinition result;
  result.id = id;
  result.title = [id] { return id; };
  result.defaultShortcut = shortcut;
  result.run = run ? std::move(run) : [](ShellApi&) {};
  return result;
}

contracts::ShellMenuItemDefinition menuItem(const std::string& menu, const std::string& commandId, bool separator = false) {
  contracts::ShellMenuItemDefinition item;
  item.menu = menu;
  item.command = commandId;
  item.separatorBefore = separator;
  return item;
}

std::string registryError(std::vector<ShellModule> modules) {
  try {
    (void)logic::buildShellRegistry(std::move(modules));
  } catch (const std::runtime_error& error) {
    return error.what();
  }
  return {};
}

TEST(Shortcut, WritesModifiersInCtrlShiftAltOrder) {
  EXPECT_EQ(shared::shortcutFromKey('K', shared::kShortcutAlt | shared::kShortcutCtrl | shared::kShortcutShift), "Ctrl+Shift+Alt+K");
  EXPECT_EQ(shared::shortcutFromKey(0x78, 0), "F9");
  EXPECT_EQ(shared::shortcutFromKey(0xbc, shared::kShortcutCtrl), "Ctrl+,");
  EXPECT_EQ(shared::shortcutFromKey(0x1b, 0), "Esc");
  EXPECT_EQ(shared::shortcutFromKey(0x26, 0), "Up");
  EXPECT_FALSE(shared::shortcutFromKey(0x10, 0).has_value());
  EXPECT_FALSE(shared::shortcutFromKey(0x5b, 0).has_value());
}

TEST(Shortcut, AcceptsTheDefaultShortcutsOfEmber) {
  for (const char* shortcut : {"Ctrl+O", "Ctrl+F9", "Ctrl+F8", "Ctrl+F7", "Ctrl+Shift+F7", "Ctrl+F11", "Ctrl+F12", "Ctrl+,", "Alt+Z"}) EXPECT_FALSE(shared::checkShortcut(shortcut, kMnemonics).has_value()) << shortcut;
}

TEST(Shortcut, RejectsBadWritingReservedAndMnemonicInAnyModifierOrder) {
  EXPECT_TRUE(shared::checkShortcut("ctrl+o", kMnemonics).has_value());
  EXPECT_TRUE(shared::checkShortcut("Ctrl+", kMnemonics).has_value());
  EXPECT_TRUE(shared::checkShortcut("F25", kMnemonics).has_value());
  EXPECT_TRUE(shared::checkShortcut("Ctrl+Ctrl+K", kMnemonics).has_value()) << "修饰键不能重复";
  EXPECT_TRUE(shared::checkShortcut("Ctrl+C", kMnemonics).has_value());
  EXPECT_TRUE(shared::checkShortcut("Shift+Ctrl+C", kMnemonics).has_value()) << "保留组合按规范写法比较";
  EXPECT_TRUE(shared::checkShortcut("Alt+F4", kMnemonics).has_value());
  EXPECT_TRUE(shared::checkShortcut("Alt+F", kMnemonics).has_value());
}

TEST(Shortcut, SingleKeysAndAnyModifierOrderAreAllowed) {
  for (const char* shortcut : {"K", "Shift+K", "F1", "F9", "F12", "Shift+F7", "Shift+Ctrl+O", "Alt+Shift+K"}) EXPECT_FALSE(shared::checkShortcut(shortcut, kMnemonics).has_value()) << shortcut;
}

TEST(Shortcut, NormalizeRewritesModifiersInCtrlShiftAltOrder) {
  EXPECT_EQ(shared::normalizeShortcut("Shift+Ctrl+O"), "Ctrl+Shift+O");
  EXPECT_EQ(shared::normalizeShortcut("Alt+Shift+Ctrl+K"), "Ctrl+Shift+Alt+K");
  EXPECT_EQ(shared::normalizeShortcut("F9"), "F9");
  EXPECT_EQ(shared::normalizeShortcut("MiddleClick"), "MiddleClick");
  EXPECT_EQ(shared::normalizeShortcut("ctrl+o"), "ctrl+o") << "写法不合格的原样返回";
}

TEST(Shortcut, ResolveNormalizesOverridesAndDetectsConflictsAcrossOrders) {
  const std::vector<shared::CommandShortcut> commands = {{"a.open", "Ctrl+O", false}, {"a.other", "", false}};
  const auto taken = shared::resolveShortcuts(commands, {{"a.other", "Shift+Ctrl+O"}}, kMnemonics);
  EXPECT_EQ(taken.at("a.other"), "Ctrl+O") << "其他顺序的修改规范化后采用";
  EXPECT_EQ(taken.at("a.open"), "") << "默认快捷键被别的命令的修改占用";
  const auto plain = shared::resolveShortcuts(commands, {{"a.other", "Alt+Shift+K"}}, kMnemonics);
  EXPECT_EQ(plain.at("a.other"), "Shift+Alt+K");
  EXPECT_EQ(plain.at("a.open"), "Ctrl+O");
}

TEST(Shortcut, MouseGesturesAreOnlyForCommandsThatAcceptThem) {
  EXPECT_TRUE(shared::isValidShortcutText("MiddleClick"));
  EXPECT_TRUE(shared::isValidShortcutText("RightDoubleClick"));
  EXPECT_FALSE(shared::isValidShortcutText("LeftClick"));
  EXPECT_FALSE(shared::checkShortcut("MiddleClick", kMnemonics, true).has_value()) << "接受鼠标的命令可以用鼠标手势";
  EXPECT_FALSE(shared::checkShortcut("RightDoubleClick", kMnemonics, true).has_value());
  EXPECT_TRUE(shared::checkShortcut("MiddleClick", kMnemonics).has_value()) << "不接受鼠标的命令不能用";
  EXPECT_FALSE(shared::checkShortcut("Ctrl+Alt+R", kMnemonics, true).has_value());
  EXPECT_EQ(shared::shortcutDisplayText("MiddleClick"), "按下滚轮键");
  EXPECT_EQ(shared::shortcutDisplayText("RightDoubleClick"), "双击右键");
  EXPECT_EQ(shared::shortcutDisplayText("Ctrl+K"), "Ctrl+K");
}

TEST(Shortcut, TheCaptureHintFollowsTheReleaseShortcut) {
  EXPECT_EQ(shared::mouseCaptureHintText("MiddleClick"), "点击捕获鼠标，按下滚轮键释放");
  EXPECT_EQ(shared::mouseCaptureHintText("RightDoubleClick"), "点击捕获鼠标，双击右键释放");
  EXPECT_EQ(shared::mouseCaptureHintText("Ctrl+Alt+R"), "点击捕获鼠标，按 Ctrl+Alt+R 释放");
  EXPECT_EQ(shared::mouseCaptureHintText(""), "点击捕获鼠标");
}

TEST(Shortcut, ResolveKeepsAMouseGestureOnlyForCommandsThatAcceptIt) {
  const std::vector<shared::CommandShortcut> commands = {{"a.release", "MiddleClick", true}, {"a.open", "Ctrl+O", false}};
  const auto plain = shared::resolveShortcuts(commands, {}, kMnemonics);
  EXPECT_EQ(plain.at("a.release"), "MiddleClick");
  const auto overridden = shared::resolveShortcuts(commands, {{"a.open", "MiddleClick"}, {"a.release", "Ctrl+Alt+R"}}, kMnemonics);
  EXPECT_EQ(overridden.at("a.open"), "Ctrl+O") << "不接受鼠标的命令设了鼠标手势不采用";
  EXPECT_EQ(overridden.at("a.release"), "Ctrl+Alt+R");
  const auto doubled = shared::resolveShortcuts(commands, {{"a.release", "RightDoubleClick"}}, kMnemonics);
  EXPECT_EQ(doubled.at("a.release"), "RightDoubleClick") << "双击右键可以设给接受鼠标的命令";
}

/** 一条“释放鼠标”命令（默认按下滚轮键、接受鼠标手势）与一条普通命令。 */
struct KeybindingsFixture {
  std::map<std::string, ShellCommandDefinition> commands;
  std::vector<contracts::ShellMenuItemDefinition> menuItems;
  test::FakeShellState state;
  int changed{0};
  std::unique_ptr<logic::KeybindingsController> controller;

  KeybindingsFixture() {
    auto release = command("a.release", "MiddleClick");
    release.acceptsMouse = true;
    commands.emplace("a.release", std::move(release));
    commands.emplace("a.open", command("a.open", "Ctrl+O"));
    menuItems.push_back(menuItem("file", "a.open"));
    controller = std::make_unique<logic::KeybindingsController>(commands, menuItems, state, [this] { ++changed; });
  }

  [[nodiscard]] contracts::KeybindingRowView row(const std::string& id) const {
    for (const auto& group : controller->view().groups) {
      for (const auto& item : group.rows) {
        if (item.id == id) return item;
      }
    }
    return {};
  }
};

TEST(Keybindings, CommandsWithASettingsGroupFormTheirOwnGroupBetweenTheMenuGroupsAndOther) {
  KeybindingsFixture f;
  auto combo = command("a.combo", "Ctrl+F5");
  combo.settingsGroup = "组合键";
  f.commands.emplace("a.combo", std::move(combo));
  logic::KeybindingsController controller(f.commands, f.menuItems, f.state, [] {});
  const auto groups = controller.view().groups;
  ASSERT_EQ(groups.size(), 3U);
  EXPECT_EQ(groups[0].label, "文件");
  EXPECT_EQ(groups[1].label, "组合键");
  ASSERT_EQ(groups[1].rows.size(), 1U);
  EXPECT_EQ(groups[1].rows[0].id, "a.combo");
  EXPECT_EQ(groups[1].rows[0].shortcut, "Ctrl+F5");
  EXPECT_EQ(groups[2].label, "其他");
}

TEST(Keybindings, SingleKeysCanBeAssignedAndSavedOverridesAreNormalized) {
  KeybindingsFixture f;
  f.controller->startCapture("a.open");
  EXPECT_TRUE(f.controller->shortcutKeyPressed('K', 0));
  EXPECT_EQ(f.controller->shortcutOf("a.open"), "K");
  EXPECT_EQ(f.state.get().layout.keybindings.at("a.open"), "K");
  EXPECT_EQ(f.controller->commandFor("K"), "a.open");

  // 读到的修改修饰键顺序不限，规范化后采用
  test::FakeShellState state;
  state.state.layout.keybindings["a.open"] = "Shift+Ctrl+K";
  std::map<std::string, ShellCommandDefinition> commands;
  commands.emplace("a.open", command("a.open", "Ctrl+O"));
  logic::KeybindingsController controller(commands, {}, state, [] {});
  EXPECT_EQ(controller.shortcutOf("a.open"), "Ctrl+Shift+K");
  EXPECT_EQ(controller.commandFor("Ctrl+Shift+K"), "a.open");
}

TEST(Keybindings, SettingsGroupRowsFollowSettingsOrderThenId) {
  KeybindingsFixture f;
  for (const auto& [id, order] : std::vector<std::pair<std::string, int>>{{"a.b", 2}, {"a.a", 1}, {"a.c", 2}}) {
    auto mapping = command(id, "");
    mapping.settingsGroup = "映射";
    mapping.settingsOrder = order;
    f.commands.emplace(id, std::move(mapping));
  }
  logic::KeybindingsController controller(f.commands, f.menuItems, f.state, [] {});
  const auto groups = controller.view().groups;
  const auto group = std::find_if(groups.begin(), groups.end(), [](const contracts::KeybindingGroupView& g) { return g.label == "映射"; });
  ASSERT_NE(group, groups.end());
  ASSERT_EQ(group->rows.size(), 3U);
  EXPECT_EQ(group->rows[0].id, "a.a");
  EXPECT_EQ(group->rows[1].id, "a.b");
  EXPECT_EQ(group->rows[2].id, "a.c");
}

TEST(Keybindings, TheReleaseCommandStartsWithTheMiddleClick) {
  KeybindingsFixture f;
  EXPECT_EQ(f.controller->shortcutOf("a.release"), "MiddleClick");
  EXPECT_EQ(f.controller->commandFor("MiddleClick"), "a.release");
  const auto row = f.row("a.release");
  EXPECT_EQ(row.shortcutText, "按下滚轮键");
  EXPECT_TRUE(row.acceptsMouse);
  EXPECT_FALSE(row.changed);
  EXPECT_FALSE(f.row("a.open").acceptsMouse);
}

TEST(Keybindings, AMouseGestureCanBeAssignedToACommandThatAcceptsIt) {
  KeybindingsFixture f;
  f.controller->clear("a.release");
  EXPECT_EQ(f.controller->shortcutOf("a.release"), "");
  f.controller->startCapture("a.release");
  EXPECT_TRUE(f.controller->shortcutMousePressed("MiddleClick"));
  EXPECT_EQ(f.controller->shortcutOf("a.release"), "MiddleClick");
  EXPECT_EQ(f.row("a.release").shortcutText, "按下滚轮键");
  EXPECT_FALSE(f.row("a.release").capturing);
  EXPECT_GE(f.changed, 1);
  // 双击右键也可以设给它
  f.controller->startCapture("a.release");
  EXPECT_TRUE(f.controller->shortcutMousePressed("RightDoubleClick"));
  EXPECT_EQ(f.controller->shortcutOf("a.release"), "RightDoubleClick");
  EXPECT_EQ(f.row("a.release").shortcutText, "双击右键");
  EXPECT_EQ(f.controller->commandFor("MiddleClick").has_value(), false) << "滚轮键不再属于它";
  f.controller->reset("a.release");
  EXPECT_EQ(f.controller->shortcutOf("a.release"), "MiddleClick");
}

TEST(Keybindings, MouseGesturesAreIgnoredWhenNothingIsWaitingOrTheCommandDoesNotAcceptThem) {
  KeybindingsFixture f;
  EXPECT_FALSE(f.controller->shortcutMousePressed("MiddleClick")) << "没有在等";
  f.controller->startCapture("a.open");
  EXPECT_FALSE(f.controller->shortcutMousePressed("MiddleClick")) << "这条命令不能用鼠标手势，鼠标照常工作";
  EXPECT_TRUE(f.row("a.open").capturing) << "仍在等键盘";
  EXPECT_EQ(f.controller->shortcutOf("a.open"), "Ctrl+O");
}

TEST(Keybindings, TheReleaseCommandCanAlsoTakeAKeyboardShortcutOrBeCleared) {
  KeybindingsFixture f;
  f.controller->startCapture("a.release");
  EXPECT_TRUE(f.controller->shortcutKeyPressed('R', shared::kShortcutCtrl | shared::kShortcutAlt));
  EXPECT_EQ(f.controller->shortcutOf("a.release"), "Ctrl+Alt+R");
  f.controller->clear("a.release");
  EXPECT_EQ(f.controller->shortcutOf("a.release"), "");
  EXPECT_EQ(f.state.get().layout.keybindings.at("a.release"), "") << "清除也保存";
}

TEST(ShellRegistry, CollectsEverythingAndKeepsTheShellsMenuItemsLast) {
  ShellModule runtime;
  runtime.name = "runtime";
  runtime.hasScreen = true;
  runtime.commands.push_back(command("runtime.open", "Ctrl+O"));
  runtime.menuItems.push_back(menuItem("file", "runtime.open"));
  test::FakeShellState state;
  const auto registry = logic::buildShellRegistry({logic::createShellModule(state), runtime});
  EXPECT_EQ(registry.screenOwner, "runtime");
  EXPECT_EQ(registry.commands.size(), 4U);
  ASSERT_EQ(registry.menuItems.size(), 9U);
  EXPECT_EQ(registry.menuItems[0].command, "runtime.open");
  EXPECT_EQ(registry.menuItems[1].submenu->id, "shell.screenAspect");
  EXPECT_EQ(registry.menuItems[2].submenu->id, "shell.screenSize");
  EXPECT_EQ(registry.menuItems[3].submenu->id, "shell.screenColor");
  EXPECT_EQ(registry.menuItems[4].submenu->id, "shell.screenFilter");
  EXPECT_EQ(registry.menuItems[5].submenu->id, "shell.tvEffect");
  EXPECT_EQ(registry.menuItems[6].command, "shell.quit");
  EXPECT_EQ(registry.menuItems[7].command, "shell.toggleFullScreen");
  EXPECT_EQ(registry.menuItems[8].command, "shell.toggleAlwaysOnTop");
  EXPECT_EQ(registry.shortcuts.at("Ctrl+F11"), "shell.toggleFullScreen");
}

TEST(ShellRegistry, MenuItemsAreSortedByOrderAndEqualOrdersKeepTheRegistrationOrder) {
  ShellModule first;
  first.name = "first";
  first.commands.push_back(command("first.last"));
  first.commands.push_back(command("first.a"));
  auto last = menuItem("machine", "first.last");
  last.order = contracts::kShellMenuOrderLast;
  first.menuItems.push_back(last);
  first.menuItems.push_back(menuItem("machine", "first.a"));
  ShellModule second;
  second.name = "second";
  second.commands.push_back(command("second.b"));
  second.menuItems.push_back(menuItem("machine", "second.b"));
  const auto registry = logic::buildShellRegistry({first, second});
  ASSERT_EQ(registry.menuItems.size(), 3U);
  EXPECT_EQ(registry.menuItems[0].command, "first.a");
  EXPECT_EQ(registry.menuItems[1].command, "second.b");
  EXPECT_EQ(registry.menuItems[2].command, "first.last");
}

TEST(ShellRegistry, ReportsEveryProblemAtOnce) {
  ShellModule bad;
  bad.name = "Bad";
  ShellModule one;
  one.name = "one";
  one.hasScreen = true;
  one.commands.push_back(command("two.open"));
  one.commands.push_back(command("one.a", "Ctrl+F9"));
  one.commands.push_back(command("one.a"));
  one.commands.push_back(command("one.b", "Ctrl+F9"));
  one.commands.push_back(command("one.c", "Ctrl+C"));
  one.menuItems.push_back(menuItem("file", "one.missing"));
  one.menuItems.push_back(menuItem("nowhere", "one.a"));
  ShellModule two;
  two.name = "two";
  two.hasScreen = true;
  two.menuItems.push_back(menuItem("file", "one.a"));
  const std::string error = registryError({bad, one, two});
  EXPECT_NE(error.find("模块名“Bad”不合格或重复"), std::string::npos);
  EXPECT_NE(error.find("命令“two.open”的标识必须以“one.”开头"), std::string::npos);
  EXPECT_NE(error.find("命令“one.a”重复登记"), std::string::npos);
  EXPECT_NE(error.find("显示区只能有一个"), std::string::npos);
  EXPECT_NE(error.find("菜单项引用的命令不存在：one.missing"), std::string::npos);
  EXPECT_NE(error.find("放在不存在的菜单里：nowhere"), std::string::npos);
  EXPECT_NE(error.find("菜单项只能使用本模块的命令：one.a"), std::string::npos);
  EXPECT_NE(error.find("默认快捷键 Ctrl+F9 重复"), std::string::npos);
  EXPECT_NE(error.find("默认快捷键 Ctrl+C 不可用"), std::string::npos);
}

TEST(ShellRegistry, FileHandlersNeedValidAndUniqueExtensions) {
  ShellModule a;
  a.name = "a";
  a.fileHandlers.push_back({"a.nes", {"nes"}, [](const contracts::DroppedFile&) {}});
  a.fileHandlers.push_back({"a.bad", {".img"}, [](const contracts::DroppedFile&) {}});
  a.fileHandlers.push_back({"a.none", {}, [](const contracts::DroppedFile&) {}});
  ShellModule b;
  b.name = "b";
  b.fileHandlers.push_back({"b.nes", {"nes", "bin"}, [](const contracts::DroppedFile&) {}});
  const std::string error = registryError({a, b});
  EXPECT_NE(error.find("文件处理项“a.bad”的扩展名必须是小写字母与数字"), std::string::npos);
  EXPECT_NE(error.find("文件处理项“a.none”的扩展名必须是小写字母与数字"), std::string::npos);
  EXPECT_NE(error.find("“b.nes”与“a.nes”都认领了扩展名 nes"), std::string::npos);
}

TEST(ShellRegistry, SubmenusAndTheirIdsFollowTheSameRules) {
  ShellModule m;
  m.name = "m";
  contracts::ShellMenuItemDefinition item;
  item.menu = "file";
  item.submenu = contracts::ShellSubmenuDefinition{"other.recent", "最近打开", [] { return std::vector<contracts::ShellSubmenuEntry>{}; }};
  m.menuItems.push_back(item);
  EXPECT_NE(registryError({m}).find("子菜单“other.recent”的标识必须以“m.”开头"), std::string::npos);
}

/** 带外壳自己的登记项与一个示例模块的控制器。 */
struct Fixture {
  test::FakeShellState state;
  test::FakeDroppedFiles dropped;
  test::FakeShellWindow window;
  test::FakeShellDialogs dialogs;
  test::FakeNotifier notifier;
  test::FakeShellTimer timer;
  int runs{0};
  int opened{0};
  int versionsRuns{0};
  std::string lastDropped;
  bool powered{false};
  /** 机器上有没有拨动开关（sample.switch 命令与 sample.versions 子菜单的可见条件）。 */
  bool switchPresent{false};
  std::unique_ptr<logic::ShellController> controller;

  explicit Fixture(std::vector<std::string> autoCollapseOff = {}) {
    state.state.layout.autoCollapseOffPanels = std::move(autoCollapseOff);
    ShellModule sample;
    sample.name = "sample";
    sample.dialogs.push_back({"sample.settings", "设置", 400, 300, 0, 0});
    ShellCommandDefinition power = command("sample.power", "Ctrl+F9", [this](ShellApi&) { ++runs; });
    power.title = [this] { return powered ? std::string("断电") : std::string("开机"); };
    power.enabled = [](const contracts::ShellViewState& view) { return !view.fullScreen; };
    sample.commands.push_back(power);
    sample.commands.push_back(command("sample.ctrl", "Ctrl+O", [this](ShellApi&) { ++runs; }));
    sample.menuItems.push_back(menuItem("machine", "sample.power"));
    sample.menuItems.push_back(menuItem("machine", "sample.ctrl", true));
    ShellCommandDefinition switchCommand = command("sample.switch", "Ctrl+F12", [this](ShellApi&) { ++runs; });
    switchCommand.visible = [this](const contracts::ShellViewState&) { return switchPresent; };
    sample.commands.push_back(switchCommand);
    sample.menuItems.push_back(menuItem("machine", "sample.switch"));
    contracts::ShellMenuItemDefinition versions;
    versions.menu = "machine";
    contracts::ShellSubmenuDefinition versionsSubmenu;
    versionsSubmenu.id = "sample.versions";
    versionsSubmenu.title = "版本";
    versionsSubmenu.visible = [this](const contracts::ShellViewState&) { return switchPresent; };
    versionsSubmenu.entries = [this] {
      std::vector<contracts::ShellSubmenuEntry> entries;
      contracts::ShellSubmenuEntry entry;
      entry.id = "1";
      entry.label = "版本一";
      entry.run = [this](ShellApi&) { ++versionsRuns; };
      entries.push_back(entry);
      return entries;
    };
    versions.submenu = std::move(versionsSubmenu);
    sample.menuItems.push_back(versions);
    contracts::ShellMenuItemDefinition recent;
    recent.menu = "file";
    recent.submenu = contracts::ShellSubmenuDefinition{"sample.recent", "最近打开", [this] {
      std::vector<contracts::ShellSubmenuEntry> entries;
      contracts::ShellSubmenuEntry entry;
      entry.id = "1";
      entry.label = "game.nes";
      entry.run = [this](ShellApi&) { ++opened; };
      entries.push_back(entry);
      return entries;
    }};
    sample.menuItems.push_back(recent);
    contracts::ShellMenuItemDefinition empty;
    empty.menu = "file";
    empty.submenu = contracts::ShellSubmenuDefinition{"sample.empty", "没有的", [] { return std::vector<contracts::ShellSubmenuEntry>{}; }};
    sample.menuItems.push_back(empty);
    contracts::ShellPanelDefinition panel;
    panel.id = "sample.panel";
    panel.title = "运行";
    panel.autoCollapse = true;
    panel.contextCommands = {"sample.power", "sample.ctrl"};
    panel.look = [this] {
      contracts::ShellPanelLook look;
      look.icon = powered ? contracts::ShellIcon::PlayerPause : contracts::ShellIcon::PlayerPlay;
      look.hint = powered ? "运行：运行中" : "";
      return look;
    };
    sample.bottomPanels.push_back(panel);
    contracts::ShellPanelDefinition plain;
    plain.id = "sample.plain";
    plain.title = "普通";
    sample.bottomPanels.push_back(plain);
    contracts::ShellStatusItemDefinition host;
    host.id = "sample.host";
    host.view = [this]() -> std::optional<contracts::ShellStatusItemView> {
      if (!powered) return std::nullopt;
      return contracts::ShellStatusItemView{"经典 FC", "主机型号", contracts::ShellTone::Normal};
    };
    sample.statusItems.push_back(host);
    sample.fileHandlers.push_back({"sample.cartridge", {"nes"}, [this](const contracts::DroppedFile& file) { lastDropped = file.name; }});
    sample.attach = [this](ShellApi&) { return std::function<void()>([this] { ++detached; }); };
    controller = std::make_unique<logic::ShellController>(logic::buildShellRegistry({logic::createShellModule(state), sample}), window, dialogs, notifier, state, dropped, timer);
  }

  int detached{0};
};

TEST(ShellController, MenusShowNamesShortcutsStatesAndHideEmptyMenus) {
  Fixture f;
  const auto menus = f.controller->menus();
  // 帮助菜单没有项，不出现
  ASSERT_EQ(menus.size(), 3U);
  EXPECT_EQ(menus[0].id, "file");
  EXPECT_EQ(menus[1].id, "machine");
  EXPECT_EQ(menus[2].id, "settings");
  ASSERT_EQ(menus[1].items.size(), 2U);
  EXPECT_EQ(menus[1].items[0].label, "开机");
  EXPECT_EQ(menus[1].items[0].shortcut, "Ctrl+F9");
  EXPECT_FALSE(menus[1].items[0].separatorBefore);
  EXPECT_TRUE(menus[1].items[1].separatorBefore);
  // 文件菜单：最近打开子菜单、置灰的空子菜单、退出（前面有分隔线）
  ASSERT_EQ(menus[0].items.size(), 3U);
  EXPECT_EQ(menus[0].items[0].items.size(), 1U);
  EXPECT_EQ(menus[0].items[0].items[0].id, "sample.recent.1");
  EXPECT_TRUE(menus[0].items[1].disabled);
  EXPECT_TRUE(menus[0].items[1].items.empty());
  EXPECT_EQ(menus[0].items[2].id, "shell.quit");
  EXPECT_TRUE(menus[0].items[2].separatorBefore);
  // 设置菜单的第一项是“画面比例”子菜单（8:7 与 4:3，菜单里第一项不画分隔线），
  // 后面是“画面尺寸”（列出 1x 到 5x）、“画面色彩”“画面效果”“电视效果”四个子菜单（选中的打对勾）、
  // “全屏”（快捷键 Ctrl+F11，前面有分隔线）与“窗口始终置顶”两个勾选项
  ASSERT_EQ(menus[2].items.size(), 7U);
  EXPECT_EQ(menus[2].items[0].label, "画面比例");
  EXPECT_FALSE(menus[2].items[0].separatorBefore);
  ASSERT_EQ(menus[2].items[0].items.size(), 2U);
  EXPECT_EQ(menus[2].items[0].items[0].label, "8:7（像素原始比例）");
  EXPECT_EQ(menus[2].items[0].items[1].label, "4:3（电视）");
  ASSERT_TRUE(menus[2].items[0].items[0].checked.has_value());
  EXPECT_TRUE(*menus[2].items[0].items[0].checked) << "没保存过时是 8:7";
  EXPECT_FALSE(*menus[2].items[0].items[1].checked);
  EXPECT_EQ(menus[2].items[1].label, "画面尺寸");
  EXPECT_FALSE(menus[2].items[1].separatorBefore);
  ASSERT_EQ(menus[2].items[1].items.size(), 5U);
  EXPECT_EQ(menus[2].items[1].items[0].label, "1x");
  EXPECT_EQ(menus[2].items[1].items[3].label, "4x");
  EXPECT_EQ(menus[2].items[1].items[4].label, "5x");
  // 没选过画面尺寸时五项都是单选项且没有对勾
  ASSERT_TRUE(menus[2].items[1].items[0].checked.has_value());
  EXPECT_FALSE(*menus[2].items[1].items[0].checked);
  EXPECT_EQ(menus[2].items[2].label, "画面色彩");
  EXPECT_FALSE(menus[2].items[2].separatorBefore);
  ASSERT_EQ(menus[2].items[2].items.size(), 3U);
  EXPECT_EQ(menus[2].items[2].items[0].label, "彩色");
  EXPECT_EQ(menus[2].items[2].items[1].label, "绿屏");
  EXPECT_EQ(menus[2].items[2].items[2].label, "黑白");
  EXPECT_EQ(menus[2].items[3].label, "画面效果");
  ASSERT_EQ(menus[2].items[3].items.size(), 2U);
  EXPECT_EQ(menus[2].items[4].label, "电视效果");
  ASSERT_EQ(menus[2].items[4].items.size(), 7U);
  EXPECT_EQ(menus[2].items[4].items[0].label, "关");
  EXPECT_EQ(menus[2].items[4].items[6].label, "显像管（平面）");
  EXPECT_EQ(menus[2].items[5].id, "shell.toggleFullScreen");
  EXPECT_EQ(menus[2].items[5].shortcut, "Ctrl+F11");
  EXPECT_TRUE(menus[2].items[5].separatorBefore);
  ASSERT_TRUE(menus[2].items[5].checked.has_value());
  EXPECT_FALSE(*menus[2].items[5].checked);
  EXPECT_EQ(menus[2].items[6].id, "shell.toggleAlwaysOnTop");
  EXPECT_FALSE(menus[2].items[6].separatorBefore);
  ASSERT_TRUE(menus[2].items[6].checked.has_value());
  EXPECT_FALSE(*menus[2].items[6].checked);
  f.powered = true;
  EXPECT_EQ(f.controller->menus()[1].items[0].label, "断电");
}

TEST(ShellController, SelectingMenuItemsRunsCommandsAndSubmenuEntries) {
  Fixture f;
  f.controller->selectMenuItem("sample.power");
  EXPECT_EQ(f.runs, 1);
  f.controller->selectMenuItem("sample.recent.1");
  EXPECT_EQ(f.opened, 1);
  f.controller->selectMenuItem("sample.recent.nope");
  EXPECT_EQ(f.opened, 1);
  f.controller->selectMenuItem("shell.quit");
  EXPECT_EQ(f.window.quits, 1);
}

TEST(ShellController, DisabledCommandsDoNotRunAndTheirShortcutIsNotClaimed) {
  Fixture f;
  f.controller->setWindowState(true, false);
  const auto menus = f.controller->menus();
  EXPECT_TRUE(menus[1].items[0].disabled);
  f.controller->selectMenuItem("sample.power");
  EXPECT_FALSE(f.controller->runShortcut("Ctrl+F9")) << "置灰的命令不认领，按键照常交给机器";
  EXPECT_FALSE(f.controller->isShortcutRegistered("Ctrl+F9"));
  EXPECT_EQ(f.runs, 0);
  f.controller->setWindowState(false, false);
  EXPECT_TRUE(f.controller->runShortcut("Ctrl+F9"));
  EXPECT_EQ(f.runs, 1);
}

TEST(ShellController, InvisibleCommandsAndSubmenusVanishAndTheirShortcutIsNotClaimed) {
  Fixture f;
  const auto findItem = [](const contracts::ShellMenuModel& menu, const std::string& id) {
    return std::find_if(menu.items.begin(), menu.items.end(), [&id](const contracts::ShellMenuEntry& entry) { return entry.id == id; });
  };
  auto menus = f.controller->menus();
  EXPECT_EQ(findItem(menus[1], "sample.switch"), menus[1].items.end()) << "不可见的命令整项不出现";
  EXPECT_EQ(findItem(menus[1], "sample.versions"), menus[1].items.end()) << "不可见的子菜单整项不出现";
  EXPECT_FALSE(f.controller->runShortcut("Ctrl+F12")) << "不可见的命令快捷键不认领，按键照常交给机器";
  f.controller->selectMenuItem("sample.switch");
  f.controller->selectMenuItem("sample.versions.1");
  EXPECT_EQ(f.runs, 0);
  EXPECT_EQ(f.versionsRuns, 0);
  f.switchPresent = true;
  menus = f.controller->menus();
  const auto switchItem = findItem(menus[1], "sample.switch");
  ASSERT_NE(switchItem, menus[1].items.end());
  EXPECT_FALSE(switchItem->disabled);
  const auto versionsItem = findItem(menus[1], "sample.versions");
  ASSERT_NE(versionsItem, menus[1].items.end());
  ASSERT_EQ(versionsItem->items.size(), 1U);
  EXPECT_TRUE(f.controller->runShortcut("Ctrl+F12"));
  EXPECT_EQ(f.runs, 1);
  f.controller->selectMenuItem("sample.versions.1");
  EXPECT_EQ(f.versionsRuns, 1);
}

TEST(ShellController, OnlyRegisteredShortcutsAreClaimed) {
  Fixture f;
  EXPECT_TRUE(f.controller->runShortcut("Ctrl+O"));
  EXPECT_EQ(f.runs, 1);
  EXPECT_FALSE(f.controller->runShortcut("Ctrl+K"));
  // 没登记的按键不存在认领者
  EXPECT_FALSE(f.controller->runShortcut("F9"));
  EXPECT_EQ(f.runs, 1);
  EXPECT_TRUE(f.controller->isShortcutRegistered("Ctrl+O"));
  EXPECT_FALSE(f.controller->isShortcutRegistered("F9"));
}

TEST(ShellController, ReleaseShortcutRunsTheCommandsReleaseWithoutCheckingEnabled) {
  test::FakeShellState state;
  test::FakeShellWindow window;
  test::FakeShellDialogs dialogs;
  test::FakeNotifier notifier;
  test::FakeDroppedFiles dropped;
  test::FakeShellTimer timer;
  int pressed = 0;
  int released = 0;
  ShellModule sample;
  sample.name = "sample";
  auto mapping = command("sample.pageUp", "", [&pressed](ShellApi&) { ++pressed; });
  mapping.release = [&released](ShellApi&) { ++released; };
  mapping.enabled = [](const contracts::ShellViewState&) { return false; };
  sample.commands.push_back(std::move(mapping));
  logic::ShellController shell(logic::buildShellRegistry({logic::createShellModule(state), sample}), window, dialogs, notifier, state, dropped, timer);
  shell.attachModules();
  shell.keybindings().startCapture("sample.pageUp");
  EXPECT_TRUE(shell.keybindings().shortcutKeyPressed(0x21, shared::kShortcutAlt));
  EXPECT_EQ(shell.shortcutOf("sample.pageUp"), "Alt+PageUp");
  EXPECT_FALSE(shell.runShortcut("Alt+PageUp")) << "置灰的命令不认领";
  EXPECT_EQ(pressed, 0);
  shell.releaseShortcut("Alt+PageUp");
  EXPECT_EQ(released, 1) << "松开不看命令是否可用";
  shell.releaseShortcut("Ctrl+K");
  EXPECT_EQ(released, 1) << "没有命令用的快捷键松开不做任何事";
}

TEST(ShellController, KeysAreWrittenAsShortcutsThroughTheModel) {
  Fixture f;
  // 0x78 是 F9，0x4F 是 O，修饰键位 Ctrl=2
  EXPECT_EQ(f.controller->shortcutFromKey(0x78, 2), "Ctrl+F9");
  EXPECT_EQ(f.controller->shortcutFromKey(0x4F, 2), "Ctrl+O");
  // 修饰键本身不是快捷键
  EXPECT_FALSE(f.controller->shortcutFromKey(0x11, 2).has_value());
  // 是否含 Ctrl 或 Alt（外壳视图据此决定焦点在输入框时是否触发）
  EXPECT_TRUE(f.controller->shortcutHasCtrlOrAlt("Ctrl+F9"));
  EXPECT_TRUE(f.controller->shortcutHasCtrlOrAlt("Alt+PageUp"));
  EXPECT_FALSE(f.controller->shortcutHasCtrlOrAlt("F9"));
  EXPECT_FALSE(f.controller->shortcutHasCtrlOrAlt("Shift+K"));
}

TEST(ShellController, AltMnemonicOpensAMenuThatHasItems) {
  Fixture f;
  EXPECT_EQ(f.controller->menuForShortcut("Alt+F"), "file");
  EXPECT_EQ(f.controller->menuForShortcut("Alt+M"), "machine");
  // 帮助菜单没有项，Alt+H 不打开
  EXPECT_FALSE(f.controller->menuForShortcut("Alt+H").has_value());
  EXPECT_FALSE(f.controller->menuForShortcut("Alt+Z").has_value());
}

TEST(ShellController, FullScreenAndTopmostGoThroughTheWindowAndFollowItsState) {
  Fixture f;
  f.controller->runCommand("shell.toggleFullScreen");
  f.controller->runCommand("shell.toggleAlwaysOnTop");
  EXPECT_EQ(f.window.fullScreenToggles, 1);
  EXPECT_EQ(f.window.topmostToggles, 1);
  int changes = 0;
  f.controller->setOnChanged([&changes] { ++changes; });
  f.controller->setWindowState(true, true);
  EXPECT_TRUE(f.controller->fullScreen());
  EXPECT_TRUE(*f.controller->menus()[2].items[5].checked);
  f.controller->setWindowState(true, true);
  EXPECT_EQ(changes, 1);
}

TEST(ShellController, ScreenAspectMenuFollowsTheSavedStateAndHandsTheChoiceToTheWindow) {
  Fixture f;
  const auto aspectMenu = [&f] { return f.controller->menus()[2].items[0]; };
  EXPECT_TRUE(*aspectMenu().items[0].checked) << "默认 8:7";
  f.controller->selectMenuItem("shell.screenAspect.4:3");
  ASSERT_EQ(f.window.screenAspects.size(), 1U);
  EXPECT_EQ(f.window.screenAspects[0], shared::ScreenAspect::Ratio4x3);
  // 对勾取自界面状态：窗口控制只转交选择，保存之后菜单才跟着变
  EXPECT_TRUE(*aspectMenu().items[0].checked);
  shared::ShellLayout layout = f.state.get().layout;
  layout.screenAspect = shared::ScreenAspect::Ratio4x3;
  f.state.updateLayout(layout);
  EXPECT_FALSE(*aspectMenu().items[0].checked);
  EXPECT_TRUE(*aspectMenu().items[1].checked);
}

TEST(ShellController, ScreenSizeIsHandedToTheWindowSavedAndTicked) {
  Fixture f;
  const auto sizeMenu = [&f] { return f.controller->menus()[2].items[1]; };
  f.controller->selectMenuItem("shell.screenSize.3x");
  ASSERT_EQ(f.window.screenSizes.size(), 1U);
  EXPECT_EQ(f.window.screenSizes[0], 3);
  EXPECT_EQ(f.state.get().layout.screenSize, 3);
  EXPECT_TRUE(*sizeMenu().items[2].checked);
  EXPECT_FALSE(*sizeMenu().items[0].checked);
  // 再选别的项，对勾跟着换；重复选同一项不重复保存但仍调整窗口
  f.controller->selectMenuItem("shell.screenSize.5x");
  EXPECT_EQ(f.state.get().layout.screenSize, 5);
  EXPECT_TRUE(*sizeMenu().items[4].checked);
  EXPECT_FALSE(*sizeMenu().items[2].checked);
  f.controller->selectMenuItem("shell.screenSize.5x");
  EXPECT_EQ(f.window.screenSizes.size(), 3U);
}

TEST(ShellController, ManualWindowResizeClearsEveryPresetTickWithoutResizingAgain) {
  Fixture f;
  const auto sizeMenu = [&f] { return f.controller->menus()[2].items[1]; };
  f.controller->selectMenuItem("shell.screenSize.3x");
  ASSERT_EQ(f.state.get().layout.screenSize, 3);
  int changes = 0;
  f.controller->setOnChanged([&changes] { ++changes; });

  f.controller->windowManuallyResized();
  EXPECT_FALSE(f.state.get().layout.screenSize);
  for (const auto& item : sizeMenu().items) EXPECT_FALSE(*item.checked);
  EXPECT_EQ(f.window.screenSizes.size(), 1U) << "清除对勾不再次调整窗口";
  f.controller->windowManuallyResized();
  EXPECT_EQ(changes, 1) << "已经没有勾选时不重复通知";

  f.controller->selectMenuItem("shell.screenSize.2x");
  EXPECT_EQ(f.state.get().layout.screenSize, 2);
  EXPECT_TRUE(*sizeMenu().items[1].checked);
}

TEST(ShellController, ScreenColorMenuFollowsTheSavedStateAndHandsTheChoiceToTheWindow) {
  Fixture f;
  const auto colorMenu = [&f] { return f.controller->menus()[2].items[2]; };
  EXPECT_TRUE(*colorMenu().items[0].checked);
  EXPECT_FALSE(*colorMenu().items[1].checked);
  EXPECT_TRUE(colorMenu().items[0].radio);
  f.controller->selectMenuItem("shell.screenColor.green");
  ASSERT_EQ(f.window.screenColors.size(), 1U);
  EXPECT_EQ(f.window.screenColors[0], shared::ScreenColor::Green);
  // 对勾取自界面状态：窗口控制只转交选择，保存之后菜单才跟着变
  EXPECT_TRUE(*colorMenu().items[0].checked);
  shared::ShellLayout layout = f.state.get().layout;
  layout.screenColor = shared::ScreenColor::Green;
  f.state.updateLayout(layout);
  EXPECT_FALSE(*colorMenu().items[0].checked);
  EXPECT_TRUE(*colorMenu().items[1].checked);
  f.controller->selectMenuItem("shell.screenColor.gray");
  ASSERT_EQ(f.window.screenColors.size(), 2U);
  EXPECT_EQ(f.window.screenColors[1], shared::ScreenColor::Gray);
  layout.screenColor = shared::ScreenColor::Gray;
  f.state.updateLayout(layout);
  EXPECT_FALSE(*colorMenu().items[1].checked);
  EXPECT_TRUE(*colorMenu().items[2].checked);
}

TEST(ShellController, ScreenFilterMenuFollowsTheSavedStateAndHandsTheChoiceToTheWindow) {
  Fixture f;
  const auto filterMenu = [&f] { return f.controller->menus()[2].items[3]; };
  // 出厂默认是像素
  EXPECT_TRUE(*filterMenu().items[0].checked);
  EXPECT_FALSE(*filterMenu().items[1].checked);
  f.controller->selectMenuItem("shell.screenFilter.smooth");
  ASSERT_EQ(f.window.screenFilters.size(), 1U);
  EXPECT_EQ(f.window.screenFilters[0], shared::ScreenFilter::Smooth);
  // 对勾取自界面状态：保存之后菜单才跟着变
  EXPECT_TRUE(*filterMenu().items[0].checked);
  shared::ShellLayout layout = f.state.get().layout;
  layout.screenFilter = shared::ScreenFilter::Smooth;
  f.state.updateLayout(layout);
  EXPECT_FALSE(*filterMenu().items[0].checked);
  EXPECT_TRUE(*filterMenu().items[1].checked);
}

TEST(ShellController, TvEffectMenuFollowsTheSavedStateAndHandsTheChoiceToTheWindow) {
  Fixture f;
  const auto tvMenu = [&f] { return f.controller->menus()[2].items[4]; };
  EXPECT_TRUE(*tvMenu().items[0].checked);
  f.controller->selectMenuItem("shell.tvEffect.ntsc");
  ASSERT_EQ(f.window.tvEffects.size(), 1U);
  EXPECT_EQ(f.window.tvEffects[0], shared::TvEffect::Ntsc);
  f.controller->selectMenuItem("shell.tvEffect.crtFlat");
  EXPECT_EQ(f.window.tvEffects[1], shared::TvEffect::CrtFlat);
  EXPECT_TRUE(*tvMenu().items[0].checked);
  shared::ShellLayout layout = f.state.get().layout;
  layout.tvEffect = shared::TvEffect::Ntsc;
  f.state.updateLayout(layout);
  EXPECT_FALSE(*tvMenu().items[0].checked);
  EXPECT_TRUE(*tvMenu().items[3].checked);
}

TEST(ShellController, SettingTheLanguageSwitchesTheProcessLanguageAndTellsTheOuterLayer) {
  struct RestoreLanguage {
    ~RestoreLanguage() { ::ember::i18n::setLanguage(::ember::i18n::Language::ZhHans); }
  } restore;
  Fixture f;
  std::vector<::ember::i18n::Language> applied;
  int changes = 0;
  f.controller->setLanguageSupport([] { return std::vector<std::string>{"ja-JP"}; }, [&applied](::ember::i18n::Language language) { applied.push_back(language); });
  f.controller->setOnChanged([&changes] { ++changes; });
  f.controller->setLanguage("de");
  EXPECT_EQ(::ember::i18n::language(), ::ember::i18n::Language::De);
  ASSERT_EQ(applied.size(), 1U);
  EXPECT_EQ(applied[0], ::ember::i18n::Language::De);
  EXPECT_GE(changes, 1) << "要通知界面刷新";
  // 选“跟随系统”时按系统的首选语言匹配
  f.controller->setLanguage("system");
  EXPECT_EQ(::ember::i18n::language(), ::ember::i18n::Language::Ja);
  // 不认识的选择什么都不做
  const std::size_t appliedBefore = applied.size();
  f.controller->setLanguage("xx");
  EXPECT_EQ(::ember::i18n::language(), ::ember::i18n::Language::Ja);
  EXPECT_EQ(applied.size(), appliedBefore);
}

TEST(ShellController, MenuTextsFollowTheCurrentLanguage) {
  struct RestoreLanguage {
    ~RestoreLanguage() {
      ::ember::i18n::useCatalogForTesting(::ember::i18n::Language::En, nullptr);
      ::ember::i18n::setLanguage(::ember::i18n::Language::ZhHans);
    }
  } restore;
  // 语言包的条目要按原文的字节顺序排列
  static const ::ember::i18n::CatalogEntry entries[] = {{"画面尺寸", "Screen Size"}, {"画面比例", "Aspect Ratio"}, {"设置", "Settings"}};
  static const ::ember::i18n::Catalog catalog = {entries, 3};
  ::ember::i18n::useCatalogForTesting(::ember::i18n::Language::En, &catalog);
  Fixture f;
  EXPECT_EQ(f.controller->menus()[2].label, "设置");
  f.controller->setLanguage("en");
  const auto menus = f.controller->menus();
  EXPECT_EQ(menus[2].label, "Settings") << "菜单名取自语言包，不用重建登记表";
  EXPECT_EQ(menus[2].items[0].label, "Aspect Ratio");
  EXPECT_EQ(menus[2].items[1].label, "Screen Size");
}

TEST(ShellController, PanelButtonTogglesOpensSwitchesAndCloses) {
  Fixture f;
  EXPECT_FALSE(f.controller->openPanel().has_value());
  f.controller->togglePanel("sample.panel");
  ASSERT_TRUE(f.controller->openPanel().has_value());
  EXPECT_EQ(f.controller->openPanel()->id, "sample.panel");
  auto buttons = f.controller->panelButtons();
  ASSERT_EQ(buttons.size(), 2U);
  EXPECT_TRUE(buttons[0].pressed);
  EXPECT_FALSE(buttons[1].pressed);
  f.controller->togglePanel("sample.plain");
  EXPECT_EQ(f.controller->openPanel()->id, "sample.plain");
  f.controller->togglePanel("sample.plain");
  EXPECT_FALSE(f.controller->openPanel().has_value());
  EXPECT_FALSE(f.controller->panelButtons()[1].pressed);
  f.controller->togglePanel("sample.nope");
  EXPECT_FALSE(f.controller->openPanel().has_value());
  f.controller->togglePanel("sample.panel");
  f.controller->closePanel();
  EXPECT_FALSE(f.controller->openPanel().has_value());
}

TEST(ShellController, PanelButtonMenuListsTheRegisteredCommandsWithTheirCurrentNamesAndStates) {
  Fixture f;
  const auto menu = f.controller->panelButtons()[0].menu;
  ASSERT_EQ(menu.size(), 2U);
  EXPECT_EQ(menu[0].id, "sample.power");
  EXPECT_EQ(menu[0].label, "开机");
  EXPECT_EQ(menu[0].shortcut, "Ctrl+F9");
  EXPECT_FALSE(menu[0].disabled);
  EXPECT_EQ(menu[1].id, "sample.ctrl");
  EXPECT_TRUE(f.controller->panelButtons()[1].menu.empty()) << "没有登记右键命令的面板按钮没有菜单";
  f.powered = true;
  EXPECT_EQ(f.controller->panelButtons()[0].menu[0].label, "断电") << "名称随命令现在的状态变化";
  f.controller->selectMenuItem(menu[1].id);
  EXPECT_EQ(f.runs, 1) << "选中菜单项就是执行命令";
}

TEST(ShellRegistry, APanelContextMenuMustUseRegisteredCommands) {
  ShellModule m;
  m.name = "m";
  contracts::ShellPanelDefinition panel;
  panel.id = "m.panel";
  panel.title = "面板";
  panel.contextCommands = {"m.open", "m.missing"};
  m.bottomPanels.push_back(panel);
  m.commands.push_back(command("m.open"));
  const std::string error = registryError({m});
  EXPECT_NE(error.find("底部面板“m.panel”的右键菜单引用的命令不存在：m.missing"), std::string::npos);
  EXPECT_EQ(error.find("m.open"), std::string::npos);
}

TEST(ShellController, PanelButtonLookFollowsTheModuleState) {
  Fixture f;
  EXPECT_EQ(f.controller->panelButtons()[0].icon, contracts::ShellIcon::PlayerPlay);
  EXPECT_EQ(f.controller->panelButtons()[0].hint, "运行");
  f.powered = true;
  EXPECT_EQ(f.controller->panelButtons()[0].icon, contracts::ShellIcon::PlayerPause);
  EXPECT_EQ(f.controller->panelButtons()[0].hint, "运行：运行中");
}

TEST(ShellController, ClickingOutsideCollapsesOnlyPanelsWithAutoCollapseOn) {
  Fixture f;
  f.controller->togglePanel("sample.panel");
  ASSERT_TRUE(f.controller->openPanel().has_value());
  EXPECT_TRUE(f.controller->openPanel()->autoCollapse);
  EXPECT_TRUE(f.controller->openPanel()->autoCollapseOn);
  f.controller->pressedOutsidePanel();
  EXPECT_FALSE(f.controller->openPanel().has_value());
  // 没有登记自动收缩的面板点外面不收起
  f.controller->togglePanel("sample.plain");
  f.controller->pressedOutsidePanel();
  EXPECT_TRUE(f.controller->openPanel().has_value());
}

TEST(ShellController, TurningAutoCollapseOffIsSavedAndKeptNextTime) {
  Fixture f;
  f.controller->setPanelAutoCollapse("sample.panel", false);
  EXPECT_EQ(f.state.layoutUpdates, 1);
  EXPECT_EQ(f.state.state.layout.autoCollapseOffPanels, std::vector<std::string>{"sample.panel"});
  f.controller->togglePanel("sample.panel");
  EXPECT_FALSE(f.controller->openPanel()->autoCollapseOn);
  f.controller->pressedOutsidePanel();
  EXPECT_TRUE(f.controller->openPanel().has_value());
  // 同一个值再设一次不重复保存
  f.controller->setPanelAutoCollapse("sample.panel", false);
  EXPECT_EQ(f.state.layoutUpdates, 1);
  f.controller->setPanelAutoCollapse("sample.panel", true);
  EXPECT_TRUE(f.state.state.layout.autoCollapseOffPanels.empty());
  // 新的控制器从保存的状态读出
  Fixture next({"sample.panel"});
  next.controller->togglePanel("sample.panel");
  EXPECT_FALSE(next.controller->openPanel()->autoCollapseOn);
  EXPECT_EQ(next.state.layoutUpdates, 0);
}

TEST(ShellController, StatusItemsAreOnlyThereWhenTheyHaveInformation) {
  Fixture f;
  EXPECT_TRUE(f.controller->statusItems(false).empty());
  f.powered = true;
  const auto items = f.controller->statusItems(false);
  ASSERT_EQ(items.size(), 1U);
  EXPECT_EQ(items[0].text, "经典 FC");
  EXPECT_EQ(items[0].title, "主机型号");
  EXPECT_FALSE(items[0].clickable);
  EXPECT_TRUE(f.controller->statusItems(true).empty());
}

TEST(ShellController, AStatusItemWithAPopupIsClickableAndSaysSo) {
  Fixture f;
  ShellModule module;
  module.name = "printer";
  contracts::ShellStatusItemDefinition item;
  item.id = "printer.status";
  item.alignEnd = true;
  item.view = [] { return std::optional<contracts::ShellStatusItemView>(contracts::ShellStatusItemView{"", "打印机：未接", contracts::ShellTone::Normal}); };
  item.popup = true;
  module.statusItems.push_back(item);
  logic::ShellController controller(logic::buildShellRegistry({module}), f.window, f.dialogs, f.notifier, f.state, f.dropped, f.timer);
  const auto items = controller.statusItems(true);
  ASSERT_EQ(items.size(), 1U);
  EXPECT_TRUE(items[0].hasPopup);
  EXPECT_TRUE(items[0].clickable);
}

TEST(ShellController, DroppedFilesGoToTheHandlerOfTheirExtensionOrAreExplained) {
  Fixture f;
  f.controller->dropFiles({"C:\\roms\\Game.NES", "C:\\roms\\notes.txt", "C:\\roms\\noext", "C:\\roms\\unreadable.nes"});
  EXPECT_EQ(f.lastDropped, "Game.NES");
  ASSERT_EQ(f.notifier.notices.size(), 2U);
  EXPECT_EQ(f.notifier.notices[0].first, "不支持拖入的文件：notes.txt。可以拖入 NES 卡带、游戏包、软盘镜像或声音文件");
  EXPECT_EQ(f.notifier.notices[1].first, "不支持拖入的文件：noext。可以拖入 NES 卡带、游戏包、软盘镜像或声音文件");
  EXPECT_EQ(f.notifier.notices[0].second, contracts::NotificationLevel::Error);
  // 全部读不了时才说“无法读取”
  Fixture other;
  other.controller->dropFiles({"C:\\roms\\unreadable.nes"});
  ASSERT_EQ(other.notifier.notices.size(), 1U);
  EXPECT_EQ(other.notifier.notices[0].first, "无法读取拖入的文件，请从文件管理器里拖入磁盘上的文件");
}

TEST(ShellController, DialogsOpenOnlyWhenRegistered) {
  Fixture f;
  f.controller->openDialog("sample.settings");
  f.controller->openDialog("sample.nope");
  EXPECT_EQ(f.dialogs.opened, std::vector<std::string>{"sample.settings"});
}

TEST(ShellController, ModulesAttachOnceAndDetachWhenTheControllerEnds) {
  Fixture f;
  f.controller->attachModules();
  f.controller->attachModules();
  EXPECT_EQ(f.detached, 0);
  f.controller->detachModules();
  EXPECT_EQ(f.detached, 1);
  f.controller->attachModules();
  f.controller.reset();
  EXPECT_EQ(f.detached, 2);
}

}  // namespace
}  // namespace ember::win32
