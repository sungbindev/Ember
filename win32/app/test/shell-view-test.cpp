/*
 * ------------------------------------------------------------------------
 * 名称：shell-view-test.cpp
 * 说明：外壳界面的测试：底部面板“自动收缩”的豁免范围——点在面板、标题栏、独立小窗口弹层
 *       （菜单、时间轴、通知、悬停提示）与系统栏的面板按钮上都不收缩，点空白处才收缩；
 *       状态项的多帧图标换帧只改图标、不重建系统栏；通知按钮保持在打印机右边。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-20
 * 备注：用真实的 ShellController 加运行模块做模型，界面用控件库的离屏根容器。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "logic/runtime/runtime-controller.hpp"
#include "logic/runtime/runtime-module.hpp"
#include "logic/shell/shell-controller.hpp"
#include "logic/shell/shell-module.hpp"
#include "win32/ui/progress-bar.hpp"
#include "win32/ui/root.hpp"
#include "win32/ui/select.hpp"
#include "support/fakes.hpp"
#include "ui/shell/main-window-view.hpp"
#include "ui/shell/shell-view.hpp"

namespace {

using namespace ember::win32;
using nlohmann::json;
using ::win32::ui::Point;
using ::win32::ui::Rect;

/** 固定区域的弹层。 */
class BoxLayer final : public ::win32::ui::Widget {
 public:
  explicit BoxLayer(Rect box) : box_(box) {}
  void arrangeBox() { arrange(box_); }

 private:
  Rect box_;
};

/** 只含一个多帧图标状态项的模块（相当于打印机打印中）。 */
contracts::ShellModule animatedModule() {
  contracts::ShellModule module;
  module.name = "animated";
  contracts::ShellStatusItemDefinition item;
  item.id = "animated.printer";
  item.alignEnd = true;
  item.view = []() -> std::optional<contracts::ShellStatusItemView> {
    contracts::ShellStatusItemView view;
    view.icons = {contracts::ShellIcon::PrinterFeed1, contracts::ShellIcon::PrinterFeed2, contracts::ShellIcon::PrinterFeed3};
    return view;
  };
  module.statusItems.push_back(item);
  return module;
}

/** 只含一个带弹出面板的状态项的模块（相当于打印机图标）。 */
contracts::ShellModule popupModule() {
  contracts::ShellModule module;
  module.name = "popup";
  contracts::ShellStatusItemDefinition item;
  item.id = "popup.printer";
  item.alignEnd = true;
  item.popup = true;
  item.view = []() -> std::optional<contracts::ShellStatusItemView> {
    contracts::ShellStatusItemView view;
    view.title = "打印机";
    view.icons = {contracts::ShellIcon::PrinterFeed1};
    return view;
  };
  module.statusItems.push_back(item);
  return module;
}

/** 只含一个右侧文字状态项的模块（相当于调试模式，登记在打印机之后）。 */
contracts::ShellModule debugTextModule() {
  contracts::ShellModule module;
  module.name = "zdebug";
  contracts::ShellStatusItemDefinition item;
  item.id = "zdebug.mode";
  item.alignEnd = true;
  item.view = []() -> std::optional<contracts::ShellStatusItemView> {
    contracts::ShellStatusItemView view{"调试模式", "调试模式", contracts::ShellTone::Success};
    return view;
  };
  module.statusItems.push_back(item);
  return module;
}

/** 只含一个标题栏项的模块：有进度时只显示进度条，百分比在悬停提示里，没有时不显示。 */
contracts::ShellModule progressModule(const std::optional<double>& progress) {
  contracts::ShellModule module;
  module.name = "progress";
  contracts::ShellTitleBarItemDefinition item;
  item.id = "progress.download";
  item.view = [&progress]() -> std::optional<contracts::ShellTitleBarItemView> {
    if (!progress) return std::nullopt;
    return contracts::ShellTitleBarItemView{std::string(), "正在下载 " + std::to_string(static_cast<int>(*progress * 100)) + "%", progress};
  };
  module.titleBarItems.push_back(std::move(item));
  return module;
}

/** 在控件树里找第一个进度条。 */
const ::win32::ui::ProgressBar* findProgressBar(const ::win32::ui::Widget& parent) {
  for (const auto& child : parent.children()) {
    if (const auto* bar = dynamic_cast<const ::win32::ui::ProgressBar*>(child.get())) return bar;
    if (const auto* found = findProgressBar(*child)) return found;
  }
  return nullptr;
}

std::vector<contracts::ShellModule> sceneModules(logic::RuntimeController& controller, const contracts::ShellStateService& state, bool animated, const std::optional<double>* titleProgress, bool popup, bool debugText) {
  std::vector<contracts::ShellModule> modules{logic::createShellModule(state), logic::createRuntimeModule(controller)};
  if (animated) modules.push_back(animatedModule());
  if (popup) modules.push_back(popupModule());
  if (debugText) modules.push_back(debugTextModule());
  if (titleProgress != nullptr) modules.push_back(progressModule(*titleProgress));
  return modules;
}

struct Scene {
  /** 标题栏进度项要读的进度，要比外壳活得久，所以声明在最前面。 */
  std::optional<double> titleProgress;
  test::FakeCoreGateway core;
  test::FakeBroker broker{core};
  test::FakeShellState state;
  test::FakeShellApi shellApi;
  logic::RuntimeController controller{broker, core, state};
  test::FakeShellWindow window;
  test::FakeShellDialogs dialogs;
  test::FakeNotifier notifier;
  test::FakeDroppedFiles dropped;
  test::FakeShellTimer timer;
  logic::ShellController shell;
  ::win32::ui::Root root{::win32::ui::ThemeName::Dark, 1.0};
  ui::MainWindowView* view{nullptr};
  std::unique_ptr<ui::ShellView> shellView;

  explicit Scene(bool animated = false, bool titleItem = false, bool popupItem = false, bool debugItem = false) : shell(logic::buildShellRegistry(sceneModules(controller, state, animated, titleItem ? &titleProgress : nullptr, popupItem, debugItem)), window, dialogs, notifier, state, dropped, timer) {
    core.replies["runtime.status"] = [](const json&) { return contracts::CoreReply::success(json{{"power", "off"}, {"mode", "paused"}, {"frame", 0}, {"cycles", 0}, {"speed", 1}, {"mouse", false}}); };
    core.replies["machines.list"] = [](const json&) { return contracts::CoreReply::success(json{{"machines", json::array()}}); };
    core.replies["cartridges.recent"] = [](const json&) { return contracts::CoreReply::success(json{{"items", json::array()}}); };
    core.replies["output.setVolume"] = [](const json&) { return contracts::CoreReply::success(json{{"volume", 80}, {"muted", false}}); };
    core.replies["preferences.list"] = [](const json&) { return contracts::CoreReply::success(json{{"settings", json::array()}}); };
    core.replies["input.getFamilyKeyboard"] = [](const json&) { return contracts::CoreReply::success(json{{"connected", false}}); };
    controller.attach(shellApi);
    shell.attachModules();
    auto created = std::make_unique<ui::MainWindowView>();
    view = created.get();
    root.setContent(std::move(created));
    root.layout({800, 600});
    shellView = std::make_unique<ui::ShellView>(root, *view, shell, [](std::function<void()> task) { task(); });
    shellView->setPanelContent("runtime.panel", [] { return std::make_unique<::win32::ui::Widget>(); });
    shellView->setStatusPopupContent("popup.printer", [] { return std::make_unique<::win32::ui::Widget>(); });
    shellView->refresh();
    root.layout({800, 600});
  }

  /** 带弹出面板的状态项（按悬停提示找）。 */
  ::win32::ui::StatusBarItem* popupItem() {
    for (const auto& child : view->frame().statusBar()->children()) {
      auto* item = dynamic_cast<::win32::ui::StatusBarItem*>(child.get());
      if (item != nullptr && item->tooltip().has_value() && item->tooltip()->text == "打印机") return item;
    }
    return nullptr;
  }

  void click(Point point) {
    root.mouseMove(point, 0);
    root.mouseDown(point, ::win32::ui::MouseButton::Left, 0);
    root.mouseUp(point, ::win32::ui::MouseButton::Left, 0);
  }

  void openPanel() {
    shell.togglePanel("runtime.panel");
    ASSERT_TRUE(shell.openPanel().has_value());
    ASSERT_TRUE(shell.openPanel()->autoCollapseOn);
  }
};

TEST(ShellView, TheRightSideReadsDebugModeThenPrinterThenNotification) {
  Scene s(false, false, true, true);
  const ::win32::ui::StatusBarItem* printer = s.popupItem();
  ASSERT_NE(printer, nullptr);
  const ::win32::ui::StatusBarItem* debugItem = nullptr;
  const ::win32::ui::NotificationButton* notification = nullptr;
  for (const auto& child : s.view->frame().statusBar()->children()) {
    if (const auto* button = dynamic_cast<const ::win32::ui::NotificationButton*>(child.get())) notification = button;
    if (const auto* item = dynamic_cast<const ::win32::ui::StatusBarItem*>(child.get())) {
      if (item->tooltip().has_value() && item->tooltip()->text == "调试模式") debugItem = item;
    }
  }
  ASSERT_NE(notification, nullptr);
  ASSERT_NE(debugItem, nullptr);
  EXPECT_GT(notification->bounds().x, printer->bounds().x) << "通知铃铛在最右，打印机在它左边";
  EXPECT_GT(printer->bounds().x, debugItem->bounds().x) << "调试模式在打印机的左边";
}

TEST(ShellView, ClickingBlankSpaceCollapsesTheAutoCollapsePanel) {
  Scene s;
  s.openPanel();
  s.shellView->handleMouseDown(Point{400, 300});
  EXPECT_FALSE(s.shell.openPanel().has_value()) << "点空白处收缩";
}

TEST(ShellView, ClickingThePanelOrTitleBarDoesNotCollapseIt) {
  Scene s;
  s.openPanel();
  const Rect panel = s.view->frame().bottomRegion()->bounds();
  s.shellView->handleMouseDown(Point{panel.x + 10, panel.y + 5});
  EXPECT_TRUE(s.shell.openPanel().has_value());
  s.shellView->handleMouseDown(Point{400, 10});
  EXPECT_TRUE(s.shell.openPanel().has_value()) << "标题栏（含菜单）不算面板之外";
}

TEST(ShellView, ClickingAFloatingLayerDoesNotCollapseThePanel) {
  Scene s;
  s.openPanel();
  // 独立小窗口弹层（时间轴、菜单、通知、提示都走这条路）：点在上面不算点在面板之外
  BoxLayer layer(Rect{300, 200, 120, 60});
  s.root.showLayer(&layer, [](::win32::ui::Widget*) {}, true);
  layer.arrangeBox();
  s.shellView->handleMouseDown(Point{350, 220});
  EXPECT_TRUE(s.shell.openPanel().has_value());
  // 弹层之外的空白处仍收缩
  s.shellView->handleMouseDown(Point{400, 400});
  EXPECT_FALSE(s.shell.openPanel().has_value());
  s.root.hideLayer(&layer);
}

TEST(ShellView, ClickingThePanelButtonDoesNotCollapseThePanel) {
  Scene s;
  s.openPanel();
  // 系统栏左侧的面板按钮：点它是切换面板，不算点在面板之外
  const auto& buttons = s.view->frame().statusBar()->children();
  ASSERT_FALSE(buttons.empty());
  const Rect button = buttons.front()->bounds();
  s.shellView->handleMouseDown(Point{button.x + button.width / 2, button.y + button.height / 2});
  EXPECT_TRUE(s.shell.openPanel().has_value());
}

TEST(ShellView, RightClickingThePanelButtonOpensItsContextMenuWithoutTogglingThePanel) {
  Scene s;
  const ::win32::ui::ContextMenu* menu = nullptr;
  for (const auto& child : s.view->children()) {
    if (const auto* found = dynamic_cast<const ::win32::ui::ContextMenu*>(child.get())) menu = found;
  }
  ASSERT_NE(menu, nullptr);
  const Rect button = s.view->frame().statusBar()->children().front()->bounds();
  const Point center{button.x + button.width / 2, button.y + button.height / 2};
  s.root.mouseMove(center, 0);
  s.root.mouseDown(center, ::win32::ui::MouseButton::Right, 0);
  s.root.mouseUp(center, ::win32::ui::MouseButton::Right, 0);
  EXPECT_TRUE(menu->isOpen());
  EXPECT_FALSE(s.shell.openPanel().has_value()) << "右键不展开面板";
}

TEST(ShellView, TheMouseUpDoesNotTakeTheFocusFromAMenuThePanelContentOpened) {
  Scene s;
  int returned = 0;
  s.shellView->setFocusScreen([&returned] { ++returned; });
  auto* menu = static_cast<::win32::ui::ContextMenu*>(s.view->addChild(std::make_unique<::win32::ui::ContextMenu>()));
  ::win32::ui::MenuItem item;
  item.id = "a";
  item.label = "A";
  menu->open(Point{100, 100}, {item}, [](const std::string&) {});
  ASSERT_TRUE(menu->isOpen());
  s.shellView->handleMouseUp();
  EXPECT_TRUE(menu->isOpen()) << "鼠标抬起后把焦点还给画面，不能把面板里打开的菜单关掉";
  EXPECT_EQ(returned, 0);
  menu->close();
  s.shellView->handleMouseUp();
  EXPECT_EQ(returned, 1) << "菜单关闭后照常把焦点还给画面";
}

TEST(ShellView, TheMouseUpKeepsAnOpenSelectFocused) {
  Scene s;
  int returned = 0;
  s.shellView->setFocusScreen([&returned] { ++returned; });
  ::win32::ui::Select* select = nullptr;
  s.shellView->setPanelContent("runtime.panel", [&select] {
    auto content = std::make_unique<::win32::ui::Select>();
    content->setAllowEmpty(false);
    content->setOptions({{"1", "1"}, {"2", "2"}});
    content->setValue("1");
    select = content.get();
    return content;
  });
  s.openPanel();
  s.shellView->refresh();
  s.root.layout({800, 600});
  ASSERT_NE(select, nullptr);
  const Rect box = select->bounds();
  s.click(Point{box.x + box.width / 2, box.y + box.height / 2});
  ASSERT_TRUE(select->open());
  s.shellView->handleMouseUp();
  EXPECT_TRUE(select->open()) << "归还画面焦点不能把刚打开的下拉关掉";
  EXPECT_EQ(returned, 0);
}

TEST(ShellView, TheStatusItemStaysPressedWhileItsPopupIsOpen) {
  Scene s(false, false, true);
  auto* item = s.popupItem();
  ASSERT_NE(item, nullptr);
  EXPECT_FALSE(item->pressedState());
  const Rect box = item->bounds();
  const Point center{box.x + box.width / 2, box.y + box.height / 2};
  s.click(center);
  EXPECT_TRUE(item->pressedState()) << "弹出面板开着时状态项保持按下，鼠标移开也不恢复";
  s.root.mouseMove(Point{400, 300}, 0);
  EXPECT_TRUE(item->pressedState());
  s.click(center);
  EXPECT_FALSE(item->pressedState()) << "再点一次关闭面板，恢复正常";
}

TEST(ShellView, TheTitleBarShowsAProgressBarWhileAnItemHasProgressAndRemovesItAfterwards) {
  Scene s(false, true);
  EXPECT_EQ(findProgressBar(s.view->titleBar()), nullptr) << "没有进度时标题栏里没有进度条";
  s.titleProgress = 0.4;
  s.shellView->refresh();
  const auto* bar = findProgressBar(s.view->titleBar());
  ASSERT_NE(bar, nullptr);
  EXPECT_DOUBLE_EQ(bar->value(), 0.4);
  ASSERT_TRUE(bar->tooltip().has_value());
  s.titleProgress = 0.7;
  s.shellView->refresh();
  const auto* same = findProgressBar(s.view->titleBar());
  EXPECT_EQ(same, bar) << "进度变化时原地更新，不重建（重建会打断悬停提示）";
  EXPECT_DOUBLE_EQ(same->value(), 0.7);
  s.titleProgress.reset();
  s.shellView->refresh();
  EXPECT_EQ(findProgressBar(s.view->titleBar()), nullptr) << "进度结束后进度条消失";
}

TEST(ShellView, AChangedStatusItemIsUpdatedInPlaceAndTheOtherItemsAreNotRebuilt) {
  Scene s(false, false, true);
  const auto setCartridge = [&s](const std::string& path) {
    s.core.replies["runtime.status"] = [path](const json&) {
      return contracts::CoreReply::success(json{{"power", "on"}, {"mode", "running"}, {"frame", 0}, {"cycles", 0}, {"speed", 1}, {"mouse", false}, {"machine", "fc"}, {"cartridge", {{"path", path}, {"pluginName", "NROM"}}}});
    };
    s.core.emitEvent("runtime.stateChanged", json::object());
    s.shellView->refresh();
  };
  const auto itemTexts = [&s] {
    std::vector<std::string> texts;
    for (const auto& child : s.view->frame().statusBar()->children()) {
      if (const auto* item = dynamic_cast<const ::win32::ui::StatusBarItem*>(child.get())) texts.push_back(item->text());
    }
    return texts;
  };
  setCartridge("a.nes");
  std::vector<const ::win32::ui::Widget*> before;
  for (const auto& child : s.view->frame().statusBar()->children()) before.push_back(child.get());
  ASSERT_GE(before.size(), 3U);
  const auto firstTexts = itemTexts();
  ASSERT_NE(std::find(firstTexts.begin(), firstTexts.end(), "a.nes"), firstTexts.end());

  setCartridge("b.nes");
  const auto& after = s.view->frame().statusBar()->children();
  ASSERT_EQ(after.size(), before.size());
  for (std::size_t index = 0; index < after.size(); ++index) {
    EXPECT_EQ(after[index].get(), before[index]) << "只有内容变了的项原地更新，其余项不重建（重建会打断悬停与点击）";
  }
  const auto texts = itemTexts();
  EXPECT_NE(std::find(texts.begin(), texts.end(), "b.nes"), texts.end());
  EXPECT_EQ(std::find(texts.begin(), texts.end(), "a.nes"), texts.end());
}

TEST(ShellView, TheIconAnimationAdvancesWithoutRebuildingTheStatusBar) {
  Scene s(true);
  ASSERT_EQ(s.root.pendingTimers().size(), 1U) << "多帧图标的状态项启动换帧定时器";
  std::vector<const ::win32::ui::Widget*> before;
  for (const auto& child : s.view->frame().statusBar()->children()) before.push_back(child.get());
  ASSERT_FALSE(before.empty());
  s.root.fireTimer(s.root.pendingTimers()[0]);
  const auto& after = s.view->frame().statusBar()->children();
  ASSERT_EQ(after.size(), before.size());
  for (std::size_t index = 0; index < after.size(); ++index) {
    EXPECT_EQ(after[index].get(), before[index]) << "换帧只改图标，系统栏的项不重建（重建会打断按下与悬停提示）";
    EXPECT_GT(after[index]->bounds().width, 0.0);
  }
  EXPECT_EQ(s.root.pendingTimers().size(), 1U) << "换帧后接着登记下一次";
}

}  // namespace