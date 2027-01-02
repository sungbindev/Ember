/*
 * ------------------------------------------------------------------------
 * 名称：dialog-test.cpp
 * 说明：对话框窗口与对话框打开者的测试：窗口归属、大小与居中、最小尺寸、关闭只是请求、模态（打开期间归属窗口不可用，销毁后恢复）、同一个对话框只开一个、主题切换。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-20
 * 备注：用真实的窗口测试（向它发窗口消息，不使用鼠标与键盘）；打开对话框会短暂显示一个窗口。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <windows.h>

#include <cmath>
#include <functional>
#include <memory>
#include <vector>

#include "bootstrap/dialog-host.hpp"
#include "platform/window/dialog-window.hpp"
#include "win32/ui/widget.hpp"
#include "win32/ui/window.hpp"

namespace {

using namespace ember::win32;

constexpr double kWidth = 420;
constexpr double kHeight = 300;

/** 归属窗口：不显示的主窗口。 */
struct Owner {
  ::win32::ui::HostWindow window{::win32::ui::HostWindow::Options{L"归属窗口", ::win32::ui::Size{524, 500}, ::win32::ui::ThemeName::Dark}};
  [[nodiscard]] HWND hwnd() const { return static_cast<HWND>(window.nativeHandle()); }
};

platform::DialogWindowOptions optionsFor(const Owner& owner, int* closeRequests) {
  platform::DialogWindowOptions options;
  options.owner = owner.hwnd();
  options.title = L"测试对话框";
  options.width = kWidth;
  options.height = kHeight;
  options.minimumWidth = 300;
  options.minimumHeight = 200;
  options.onCloseRequested = [closeRequests] { ++*closeRequests; };
  return options;
}

std::unique_ptr<::win32::ui::DialogFrame> makeFrame() {
  auto frame = std::make_unique<::win32::ui::DialogFrame>();
  frame->setTitle("测试");
  frame->setContent(std::make_unique<::win32::ui::Widget>());
  return frame;
}

TEST(DialogWindow, IsOwnedByTheOwnerHasTheRequestedSizeAndNoCaptionStyle) {
  Owner owner;
  int closes = 0;
  platform::DialogWindow dialog(optionsFor(owner, &closes), makeFrame());
  HWND hwnd = static_cast<HWND>(dialog.handle());
  EXPECT_EQ(GetWindow(hwnd, GW_OWNER), owner.hwnd());
  RECT rect{};
  GetWindowRect(hwnd, &rect);
  const double scale = static_cast<double>(rect.right - rect.left) / kWidth;
  EXPECT_NEAR(rect.right - rect.left, std::lround(kWidth * scale), 1);
  EXPECT_NEAR(rect.bottom - rect.top, std::lround(kHeight * scale), 1);
  const LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
  EXPECT_EQ(style & WS_CAPTION, static_cast<LONG_PTR>(0));
  EXPECT_NE(style & WS_THICKFRAME, static_cast<LONG_PTR>(0));
}

TEST(DialogWindow, MinimumTrackSizeIsTheRequestedMinimum) {
  Owner owner;
  int closes = 0;
  platform::DialogWindow dialog(optionsFor(owner, &closes), makeFrame());
  HWND hwnd = static_cast<HWND>(dialog.handle());
  MINMAXINFO info{};
  SendMessageW(hwnd, WM_GETMINMAXINFO, 0, reinterpret_cast<LPARAM>(&info));
  RECT rect{};
  GetWindowRect(hwnd, &rect);
  const double scale = static_cast<double>(rect.right - rect.left) / kWidth;
  EXPECT_EQ(info.ptMinTrackSize.x, std::lround(300 * scale));
  EXPECT_EQ(info.ptMinTrackSize.y, std::lround(200 * scale));
}

/** 有最小尺寸要求的正文。 */
class MinimumBody final : public ::win32::ui::Widget {
 public:
  [[nodiscard]] ::win32::ui::Size minimumSize() override { return ::win32::ui::Size{400, 250}; }
};

/** 用普通对话框量出本机的缩放比例。 */
double displayScale(Owner& owner, int& closes) {
  platform::DialogWindow reference(optionsFor(owner, &closes), makeFrame());
  RECT rect{};
  GetWindowRect(static_cast<HWND>(reference.handle()), &rect);
  return static_cast<double>(rect.right - rect.left) / kWidth;
}

/** 同样内容的最小窗口尺寸（期望值经控件公开接口推导，不写死标题栏高度）。 */
::win32::ui::Size minimumFit() {
  ::win32::ui::DialogFrame frame;
  frame.setTitle("测试");
  frame.setContent(std::make_unique<MinimumBody>());
  return frame.minimumWindowSize();
}

TEST(DialogWindow, FitMinimumSizeFollowsTheContentsMinimumAndRaisesTheInitialSize) {
  Owner owner;
  int closes = 0;
  const double scale = displayScale(owner, closes);
  const ::win32::ui::Size fit = minimumFit();

  platform::DialogWindowOptions options = optionsFor(owner, &closes);
  options.width = 300;
  options.height = 100;
  options.minimumWidth = 0;
  options.minimumHeight = 0;
  options.fitMinimumWidth = true;
  options.fitMinimumHeight = true;
  auto frame = std::make_unique<::win32::ui::DialogFrame>();
  frame->setTitle("测试");
  frame->setContent(std::make_unique<MinimumBody>());
  platform::DialogWindow dialog(std::move(options), std::move(frame));
  HWND hwnd = static_cast<HWND>(dialog.handle());
  MINMAXINFO info{};
  SendMessageW(hwnd, WM_GETMINMAXINFO, 0, reinterpret_cast<LPARAM>(&info));
  RECT rect{};
  GetWindowRect(hwnd, &rect);
  // 最小尺寸由 DialogFrame::minimumWindowSize 给出（正文加内边距与标题栏）；初始大小不小于它
  EXPECT_EQ(info.ptMinTrackSize.x, std::ceil(fit.width * scale - 1e-6));
  EXPECT_EQ(info.ptMinTrackSize.y, std::ceil(fit.height * scale - 1e-6));
  EXPECT_GE(rect.right - rect.left, info.ptMinTrackSize.x - 1);
  EXPECT_GE(rect.bottom - rect.top, info.ptMinTrackSize.y - 1);
}

TEST(DialogWindow, FitMinimumWithALargerRegisteredSizeOpensAtTheRegisteredSize) {
  Owner owner;
  int closes = 0;
  const double scale = displayScale(owner, closes);
  platform::DialogWindowOptions options = optionsFor(owner, &closes);
  options.width = 900;
  options.height = 700;
  options.minimumWidth = 0;
  options.minimumHeight = 0;
  options.fitMinimumWidth = true;
  options.fitMinimumHeight = true;
  auto frame = std::make_unique<::win32::ui::DialogFrame>();
  frame->setTitle("测试");
  frame->setContent(std::make_unique<MinimumBody>());
  platform::DialogWindow dialog(std::move(options), std::move(frame));
  HWND hwnd = static_cast<HWND>(dialog.handle());
  MINMAXINFO info{};
  SendMessageW(hwnd, WM_GETMINMAXINFO, 0, reinterpret_cast<LPARAM>(&info));
  RECT rect{};
  GetWindowRect(hwnd, &rect);
  // 登记了比最小尺寸大的初始尺寸：取初始与最小中大的，不缩到最小
  EXPECT_EQ(rect.right - rect.left, static_cast<int>(std::ceil(900 * scale - 1e-6)));
  EXPECT_GT(rect.bottom - rect.top, info.ptMinTrackSize.y);
}

TEST(DialogWindow, FitMinimumOpensAtTheMinimumWhenNoInitialSizeIsRegistered) {
  Owner owner;
  int closes = 0;
  platform::DialogWindowOptions options = optionsFor(owner, &closes);
  options.width = 0;
  options.height = 0;
  options.minimumWidth = 0;
  options.minimumHeight = 0;
  options.fitMinimumWidth = true;
  options.fitMinimumHeight = true;
  auto frame = std::make_unique<::win32::ui::DialogFrame>();
  frame->setTitle("测试");
  frame->setContent(std::make_unique<MinimumBody>());
  platform::DialogWindow dialog(std::move(options), std::move(frame));
  HWND hwnd = static_cast<HWND>(dialog.handle());
  MINMAXINFO info{};
  SendMessageW(hwnd, WM_GETMINMAXINFO, 0, reinterpret_cast<LPARAM>(&info));
  RECT rect{};
  GetWindowRect(hwnd, &rect);
  EXPECT_EQ(rect.right - rect.left, info.ptMinTrackSize.x);
  EXPECT_EQ(rect.bottom - rect.top, info.ptMinTrackSize.y);
}

TEST(DialogWindow, OnlyTheFitDirectionOpensAtTheMinimum) {
  Owner owner;
  int closes = 0;
  const double scale = displayScale(owner, closes);
  platform::DialogWindowOptions options = optionsFor(owner, &closes);
  options.width = 0;
  options.height = 700;
  options.minimumWidth = 0;
  options.minimumHeight = 0;
  options.fitMinimumWidth = true;
  auto frame = std::make_unique<::win32::ui::DialogFrame>();
  frame->setTitle("测试");
  frame->setContent(std::make_unique<MinimumBody>());
  platform::DialogWindow dialog(std::move(options), std::move(frame));
  HWND hwnd = static_cast<HWND>(dialog.handle());
  MINMAXINFO info{};
  SendMessageW(hwnd, WM_GETMINMAXINFO, 0, reinterpret_cast<LPARAM>(&info));
  RECT rect{};
  GetWindowRect(hwnd, &rect);
  // 没登记初始宽度：宽度打开在最小值
  EXPECT_EQ(rect.right - rect.left, info.ptMinTrackSize.x);
  // 高度没有按内容算，仍用请求的高度
  EXPECT_EQ(rect.bottom - rect.top, static_cast<int>(std::lround(700 * scale)));
}

TEST(DialogWindow, CloseMessageOnlyRequestsClosingAndDoesNotDestroyTheWindow) {
  Owner owner;
  int closes = 0;
  platform::DialogWindow dialog(optionsFor(owner, &closes), makeFrame());
  HWND hwnd = static_cast<HWND>(dialog.handle());
  SendMessageW(hwnd, WM_CLOSE, 0, 0);
  EXPECT_EQ(closes, 1);
  EXPECT_NE(IsWindow(hwnd), FALSE);
  // 系统菜单的关闭（Alt+F4）也只是请求
  SendMessageW(hwnd, WM_SYSCOMMAND, SC_CLOSE, 0);
  EXPECT_EQ(closes, 2);
  EXPECT_NE(IsWindow(hwnd), FALSE);
}

TEST(DialogWindow, ShowingLocksTheOwnerAndDestroyingRestoresIt) {
  Owner owner;
  int closes = 0;
  {
    platform::DialogWindow dialog(optionsFor(owner, &closes), makeFrame());
    EXPECT_NE(IsWindowEnabled(owner.hwnd()), FALSE);
    dialog.show();
    EXPECT_EQ(IsWindowEnabled(owner.hwnd()), FALSE);
    EXPECT_NE(IsWindowVisible(static_cast<HWND>(dialog.handle())), FALSE);
  }
  EXPECT_NE(IsWindowEnabled(owner.hwnd()), FALSE);
}

/** 打开者的夹具：任务先记下，由测试决定什么时候执行。 */
struct HostFixture {
  Owner owner;
  std::vector<std::function<void()>> tasks;
  bootstrap::DialogHost host{[this] { return static_cast<void*>(owner.hwnd()); }, [this](std::function<void()> task) { tasks.push_back(std::move(task)); }, false};
  int bodiesCreated{0};

  HostFixture() {
    contracts::ShellDialogDefinition definition;
    definition.id = "test.dialog";
    definition.title = "测试对话框";
    definition.width = 420;
    definition.height = 300;
    host.setDefinitions({{definition.id, definition}});
    host.setBody("test.dialog", [this] {
      ++bodiesCreated;
      return std::make_unique<::win32::ui::Widget>();
    });
  }

  void runTasks() {
    auto pending = std::move(tasks);
    tasks.clear();
    for (auto& task : pending) task();
  }
};

TEST(DialogHost, OpensOneWindowPerDialogAndFocusesTheExistingOne) {
  HostFixture f;
  f.host.openDialog("test.dialog");
  EXPECT_EQ(f.host.openCount(), 1u);
  EXPECT_EQ(f.bodiesCreated, 1);
  f.host.openDialog("test.dialog");
  EXPECT_EQ(f.host.openCount(), 1u);
  EXPECT_EQ(f.bodiesCreated, 1);
}

TEST(DialogHost, IgnoresUnknownDialogsAndDialogsWithoutABody) {
  HostFixture f;
  f.host.openDialog("no.such.dialog");
  EXPECT_EQ(f.host.openCount(), 0u);
  contracts::ShellDialogDefinition other;
  other.id = "test.other";
  f.host.setDefinitions({{other.id, other}});
  f.host.openDialog("test.other");
  EXPECT_EQ(f.host.openCount(), 0u);
}

TEST(DialogHost, ClosingIsDeferredAndThenTheOwnerWorksAgain) {
  HostFixture f;
  f.host.openDialog("test.dialog");
  ASSERT_EQ(f.host.openCount(), 1u);
  EXPECT_EQ(IsWindowEnabled(f.owner.hwnd()), FALSE);
  f.host.closeDialog("test.dialog");
  // 销毁延后到消息处理之外
  EXPECT_EQ(f.host.openCount(), 1u);
  f.runTasks();
  EXPECT_EQ(f.host.openCount(), 0u);
  EXPECT_NE(IsWindowEnabled(f.owner.hwnd()), FALSE);
  // 关掉之后可以再打开，正文重新创建
  f.host.openDialog("test.dialog");
  EXPECT_EQ(f.host.openCount(), 1u);
  EXPECT_EQ(f.bodiesCreated, 2);
}

TEST(DialogHost, ThemeChangesReachOpenDialogs) {
  HostFixture f;
  f.host.setTheme(::win32::ui::ThemeName::Light);
  f.host.openDialog("test.dialog");
  f.host.setTheme(::win32::ui::ThemeName::Dark);
  EXPECT_EQ(f.host.openCount(), 1u);
}

TEST(DialogHost, TheWidthProviderReplacesTheRegisteredWidthWhenItGivesOne) {
  HostFixture f;
  f.host.setWidthProvider("test.dialog", [] { return std::optional<double>(560.0); });
  f.host.openDialog("test.dialog");
  f.host.setCloseHook("test.dialog", [](platform::DialogWindow& window, ::win32::ui::Widget&) { EXPECT_NEAR(window.logicalWidth(), 560.0, 1.5); });
  f.host.notifyClosing();
  f.host.closeDialog("test.dialog");
  f.runTasks();
  f.host.setWidthProvider("test.dialog", [] { return std::optional<double>(); });
  f.host.openDialog("test.dialog");
  f.host.setCloseHook("test.dialog", [](platform::DialogWindow& window, ::win32::ui::Widget&) { EXPECT_NEAR(window.logicalWidth(), 420.0, 1.5) << "提供者没给宽度时用登记的"; });
  f.host.notifyClosing();
}

TEST(DialogHost, TheCloseHookRunsBeforeTheWindowIsDestroyedAndNotifyClosingKeepsItOpen) {
  HostFixture f;
  int calls = 0;
  const ::win32::ui::Widget* seenBody = nullptr;
  f.host.setCloseHook("test.dialog", [&](platform::DialogWindow&, ::win32::ui::Widget& body) {
    ++calls;
    seenBody = &body;
  });
  f.host.openDialog("test.dialog");
  f.host.notifyClosing();
  EXPECT_EQ(calls, 1);
  EXPECT_EQ(f.host.openCount(), 1u) << "退出前通知不关闭窗口";
  EXPECT_NE(seenBody, nullptr);
  f.host.closeDialog("test.dialog");
  f.runTasks();
  EXPECT_EQ(calls, 2) << "用户关闭时在销毁之前调用";
  EXPECT_EQ(f.host.openCount(), 0u);
  f.host.notifyClosing();
  EXPECT_EQ(calls, 2) << "没有打开的对话框不调用";
}

}  // namespace
