/*
 * ------------------------------------------------------------------------
 * 名称：screen-widget-test.cpp
 * 说明：运行画面控件的测试：鼠标捕获与释放、画面框避让边框、帧率框、
 *       左上角的启动摘要（4 秒、首选项可关）、常驻速度与录像回放三角。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-25
 * 备注：用控件库的根容器当宿主，鼠标事件经根容器的输入入口送入，路径与窗口收到系统消息后一致；
 *       画面宿主与输入端口用记录调用的假实现。
 *       布局：窗口 400x200，画面框是居中的 200x200（窗口坐标 x 从 100 到 300），两侧是黑边。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <functional>
#include <memory>
#include <vector>

#include "contracts/input/screen-input.hpp"
#include "contracts/runtime/runtime-model.hpp"
#include "contracts/runtime/screen-host.hpp"
#include "win32/ui/root.hpp"
#include "shared/i18n/i18n.hpp"
#include "shared/skin/skin-config.hpp"
#include "ui/runtime/screen-widget.hpp"

namespace ember::win32 {
namespace {

using ::win32::ui::MouseButton;
using ::win32::ui::Point;

/** 画面框是正方形：宽高比 1；记录是否被捕获，并能模拟机器光标丢失。 */
class FakeScreenHost final : public contracts::ScreenHost {
 public:
  void setBounds(const shared::ScreenRect& rect) override { rect_ = rect; }
  void setView(shared::ScreenAspect, shared::ScreenScaling, shared::ScreenFilter, shared::ScreenColor color, bool) override { color_ = color; }
  void setTvEffect(shared::TvEffect effect) override { tvEffect = effect; }
  void setSkin(const std::shared_ptr<const shared::SkinPackage>& value) override { skin = value; }
  void setSkinPowered(bool powered) override { skinPowered = powered; }
  [[nodiscard]] double nominalRatio() const override { return ratio; }
  void setFrameVisible(bool) override {}
  [[nodiscard]] std::uint64_t publishedFrames() const override { return frames; }
  void setOverlay(const std::uint8_t* pixels, int, int, const std::vector<shared::ScreenRect>& glass, int) override {
    overlayDrawn = pixels != nullptr;
    ++overlayCalls;
    glassRects = glass;
  }
  [[nodiscard]] std::optional<shared::FramePoint> toFramePoint(double x, double y) const override {
    if (rect_.width <= 0 || rect_.height <= 0) return std::nullopt;
    return shared::FramePoint{x * shared::kNominalFrameWidth / rect_.width, y * shared::kNominalFrameHeight / rect_.height};
  }
  void setKeyboardMode(contracts::KeyboardMode) override {}
  bool setMouseCaptured(bool captured) override {
    captured_ = captured;
    return captured_;
  }
  void setOnMouseGesture(std::function<bool(const std::string&)> handler) override { onGesture_ = std::move(handler); }
  void setOnMachineCursorLost(std::function<void()> handler) override { onCursorLost_ = std::move(handler); }

  /** 模拟核心确认机器没有光标。 */
  void loseCursor() {
    if (onCursorLost_) onCursorLost_();
  }
  [[nodiscard]] bool captured() const { return captured_; }
  /** 最近一次收到的画面色彩。 */
  [[nodiscard]] shared::ScreenColor color() const { return color_; }

  /** 核心送来的帧数（测试自己增加），以及最近一次叠加的提示位图是否有内容和毛玻璃矩形。 */
  std::uint64_t frames{0};
  bool overlayDrawn{false};
  int overlayCalls{0};
  std::vector<shared::ScreenRect> glassRects;
  /** 最近一次收到的电视效果。 */
  shared::TvEffect tvEffect{shared::kDefaultTvEffect};
  /** 画面框的宽高比（有皮肤时测试把它改成皮肤图的比例），最近一次收到的皮肤与指示灯的亮灭。 */
  double ratio{1.0};
  std::shared_ptr<const shared::SkinPackage> skin;
  bool skinPowered{false};

 private:
  shared::ScreenRect rect_;
  shared::ScreenColor color_{shared::kDefaultScreenColor};
  bool captured_{false};
  std::function<bool(const std::string&)> onGesture_;
  std::function<void()> onCursorLost_;
};

/** 记录机器鼠标收到的事件。 */
class FakeScreenInput final : public contracts::ScreenInput {
 public:
  void nativeKey(const std::string&, bool) override {}
  void releaseAllKeys() override {}
  void mouseAt(contracts::MouseKind kind, const shared::FramePoint&, int, double) override { kinds.push_back(kind); }
  void mouseMoveBy(contracts::MouseKind kind, double, double, int, double) override { kinds.push_back(kind); }
  void mouseLeave(int) override { kinds.push_back(contracts::MouseKind::Leave); }
  void pollGamepads(const std::vector<contracts::GamepadSample>&) override {}
  void disconnectGamepads() override {}

  [[nodiscard]] int count(contracts::MouseKind kind) const {
    int total = 0;
    for (const auto item : kinds) total += item == kind ? 1 : 0;
    return total;
  }

  std::vector<contracts::MouseKind> kinds;
};

class FakeRuntimeModel final : public contracts::RuntimeModel {
 public:
  [[nodiscard]] contracts::RuntimeView view() const override { return current; }
  void togglePower() override {}
  void togglePause() override {}
  void softReset() override {}
  void hardReset() override {}
  void setVolume(int) override {}
  void toggleMute() override {}
  void toggleMovieRecording() override {}
  void toggleMoviePlayback() override {}
  void saveMovie() override {}
  void loadMovie() override {}
  void rewind() override {}
  void stepForward() override {}
  void setStepFrames(int) override {}
  void setScreenFocus(std::function<void()>) override {}
  void releaseMouse() override {
    if (release_) release_();
  }
  void setMouseRelease(std::function<void()> release) override { release_ = std::move(release); }
  [[nodiscard]] std::function<void()> subscribe(std::function<void()> handler) override {
    handler_ = std::move(handler);
    return [this] { handler_ = {}; };
  }

  /** 改了 current 之后调用，让画面控件重新读取。 */
  void notify() {
    if (handler_) handler_();
  }

  contracts::RuntimeView current;

 private:
  std::function<void()> handler_;
  std::function<void()> release_;
};

struct Fixture {
  FakeRuntimeModel model;
  FakeScreenHost host;
  FakeScreenInput input;
  ::win32::ui::Root root{::win32::ui::ThemeName::Dark, 1.0};
  ui::ScreenWidget* widget{nullptr};

  explicit Fixture(bool capturesMouse) {
    model.current.state = contracts::MachineState::Running;
    model.current.capturesMouse = capturesMouse;
    auto content = std::make_unique<ui::ScreenWidget>(model, host, input);
    widget = content.get();
    root.setContent(std::move(content));
    root.layout(::win32::ui::Size{400, 200});
  }

  /** 画面框里的一点（窗口坐标 150,100）。 */
  void moveInside(double x = 150, double y = 100) { root.mouseMove(Point{x, y}, 0); }
};

TEST(ScreenWidgetLayout, TheScreenBoxStaysInsideTheWindowBorder) {
  Fixture f(false);
  f.widget->setEdgeBorder(1.0);
  f.root.layout(::win32::ui::Size{200, 200});  // 画面框宽度占满窗口
  const shared::ScreenRect& rect = f.widget->deviceRect();
  EXPECT_EQ(rect.x, 1) << "左边留出 1 像素的边框";
  EXPECT_EQ(rect.width, 198) << "右边也留出 1 像素";
}

TEST(ScreenWidgetMouse, ClickingTheScreenCapturesTheMouseWithoutSendingTheClick) {
  Fixture f(true);
  f.moveInside();
  f.root.mouseDown(Point{150, 100}, MouseButton::Left, 0);
  EXPECT_TRUE(f.host.captured());
  EXPECT_EQ(f.input.count(contracts::MouseKind::Down), 0) << "第一次点击只用来捕获，不送给机器";
  EXPECT_EQ(f.input.count(contracts::MouseKind::Move), 1) << "捕获时送一次没有位移的移动，核心据此知道鼠标接通了";
}

TEST(ScreenWidgetMouse, OnlyTheLeftButtonStartsTheCapture) {
  Fixture f(true);
  f.moveInside();
  f.root.mouseDown(Point{150, 100}, MouseButton::Middle, 0);
  EXPECT_FALSE(f.host.captured()) << "滚轮键不触发捕获，释放时的抖动回弹不会把捕获拉回来";
  f.root.mouseDown(Point{150, 100}, MouseButton::Right, 0);
  EXPECT_FALSE(f.host.captured()) << "右键也不触发捕获";
  EXPECT_TRUE(f.input.kinds.empty()) << "没捕获时这些按下不送给机器";
}

TEST(ScreenWidgetMouse, ReleasingTheCaptureTellsTheCoreTheMouseLeft) {
  Fixture f(true);
  f.moveInside();
  f.root.mouseDown(Point{150, 100}, MouseButton::Left, 0);
  f.model.releaseMouse();
  EXPECT_EQ(f.input.count(contracts::MouseKind::Leave), 1) << "“释放鼠标”命令放开鼠标，告诉核心鼠标离开";
  f.root.mouseDown(Point{150, 100}, MouseButton::Left, 0);
  f.model.current.capturesMouse = false;
  f.model.notify();
  EXPECT_EQ(f.input.count(contracts::MouseKind::Leave), 2) << "机器不再带鼠标时释放";
}

TEST(ScreenWidgetMouse, WithoutClickingNothingGoesToTheMachine) {
  Fixture f(true);
  f.moveInside(10, 100);
  f.moveInside(150, 100);
  f.moveInside(170, 110);
  f.root.mouseWheel(Point{150, 100}, 1, 0);
  f.moveInside(350, 100);
  EXPECT_FALSE(f.host.captured());
  EXPECT_TRUE(f.input.kinds.empty()) << "没点击画面时，移动、滚轮与离开都不送给机器";
}

TEST(ScreenWidgetMouse, ConfirmingThatTheMachineHasNoCursorReleasesTheCapture) {
  Fixture f(true);
  f.moveInside();
  f.root.mouseDown(Point{150, 100}, MouseButton::Left, 0);
  ASSERT_TRUE(f.host.captured());
  f.host.loseCursor();
  EXPECT_FALSE(f.host.captured());
}

TEST(ScreenWidgetMouse, CursorLostWhileNotCapturedDoesNothing) {
  Fixture f(true);
  f.host.loseCursor();
  EXPECT_FALSE(f.host.captured());
  EXPECT_TRUE(f.input.kinds.empty());
}

TEST(ScreenWidgetMouse, ReleaseMouseWhileNotCapturedDoesNothing) {
  Fixture f(true);
  f.model.releaseMouse();
  EXPECT_FALSE(f.host.captured());
  EXPECT_TRUE(f.input.kinds.empty());
}

TEST(ScreenWidgetMouse, TheCaptureHintTextIsAskedForWhenTheHintAppears) {
  Fixture f(false);
  int asked = 0;
  f.widget->setMouseHintText([&asked] {
    ++asked;
    return std::string("点击捕获鼠标，按下滚轮键释放");
  });
  f.model.current.capturesMouse = true;
  f.model.notify();
  EXPECT_TRUE(f.widget->captureHintShown());
  EXPECT_EQ(asked, 1);
}

TEST(ScreenWidgetHints, PadOccupancyHintShowsForAWhileWhenItChangesAndThenGoesAwayEvenIfStillOccupied) {
  Fixture f(false);
  f.model.current.padHints = {"手柄 2 已被鼠标占用"};
  f.model.notify();
  EXPECT_TRUE(f.widget->padHintsShown());
  for (const unsigned id : f.root.pendingTimers()) f.root.fireTimer(id);
  EXPECT_FALSE(f.widget->padHintsShown()) << "显示一阵后消失";
  f.model.notify();
  EXPECT_FALSE(f.widget->padHintsShown()) << "占用着、内容没变，不再显示";
  f.model.current.padHints.clear();
  f.model.notify();
  f.model.current.padHints = {"手柄 2 已被鼠标占用"};
  f.model.notify();
  EXPECT_TRUE(f.widget->padHintsShown()) << "占用解除后再次占用，提示再显示一阵";
}

TEST(ScreenWidgetHints, PadOccupancyHintShowsAgainAfterAResetEvenIfTheOccupancyIsTheSame) {
  Fixture f(false);
  f.model.current.padHints = {"手柄 2 已被鼠标占用"};
  f.model.notify();
  for (const unsigned id : f.root.pendingTimers()) f.root.fireTimer(id);
  ASSERT_FALSE(f.widget->padHintsShown());
  ++f.model.current.resetCount;
  f.model.notify();
  EXPECT_TRUE(f.widget->padHintsShown());
}

TEST(ScreenWidgetHints, StartupStatusShowsForFourSecondsAfterPowerOnOrResetAndRestartsOnEachReset) {
  Fixture f(false);
  unsigned startupId = 0;
  f.root.setTimerHandlers([&](unsigned id, unsigned milliseconds) { if (milliseconds == 4000) startupId = id; }, [](unsigned) {});
  f.model.current.regionLabel = "NTSC（60 Hz）";
  ++f.model.current.resetCount;
  f.model.notify();
  ASSERT_TRUE(f.widget->startupStatusShown());
  ASSERT_NE(startupId, 0U) << "时长与输入提示相同（4 秒），计时器独立";
  f.root.fireTimer(startupId);
  EXPECT_FALSE(f.widget->startupStatusShown()) << "100% 速度到时后什么都不留";
  startupId = 0;
  ++f.model.current.resetCount;
  f.model.notify();
  EXPECT_TRUE(f.widget->startupStatusShown()) << "再次复位重新显示";
  EXPECT_NE(startupId, 0U) << "重新计时";
}

TEST(ScreenWidgetHints, NonStandardSpeedStaysAfterTheStartupSummaryExpires) {
  Fixture f(false);
  unsigned startupId = 0;
  f.root.setTimerHandlers([&](unsigned id, unsigned milliseconds) { if (milliseconds == 4000) startupId = id; }, [](unsigned) {});
  f.model.current.speedLabel = "200%";
  f.model.current.speedPinned = true;
  ++f.model.current.resetCount;
  f.model.notify();
  ASSERT_TRUE(f.widget->startupStatusShown());
  f.root.fireTimer(startupId);
  ASSERT_FALSE(f.widget->startupStatusShown());
  EXPECT_TRUE(f.host.overlayDrawn) << "速度不是 100%，常驻提示还在";
  bool hasLeft = false;
  for (const auto& rect : f.host.glassRects) hasLeft = hasLeft || rect.x == 8;
  EXPECT_TRUE(hasLeft);
  f.model.current.speedPinned = false;
  f.model.current.speedLabel = "100%";
  ++f.model.current.speedChangeCount;
  f.model.notify();
  EXPECT_TRUE(f.host.overlayDrawn) << "调回 100% 也显示速度，只是不常驻";
  f.root.fireTimer(startupId);
  EXPECT_FALSE(f.host.overlayDrawn) << "4 秒后 100% 的速度提示消失";
}

TEST(ScreenWidgetHints, SpeedingBackToNormalShowsTheSpeedForFourSecondsThenGoesAway) {
  Fixture f(false);
  unsigned speedId = 0;
  f.root.setTimerHandlers([&](unsigned id, unsigned milliseconds) { if (milliseconds == 4000) speedId = id; }, [](unsigned) {});
  f.model.current.speedLabel = "100%";
  ++f.model.current.speedChangeCount;
  f.model.notify();
  ASSERT_TRUE(f.host.overlayDrawn);
  ASSERT_EQ(f.host.glassRects.size(), 1U);
  EXPECT_EQ(f.host.glassRects[0].x, 8) << "左上角的速度框";
  ASSERT_NE(speedId, 0U);
  f.root.fireTimer(speedId);
  EXPECT_FALSE(f.host.overlayDrawn) << "100% 不常驻，到时消失";
}

TEST(ScreenWidgetHints, TurningOffStartupStatusHidesItImmediatelyAndKeepsPlaybackAndPinnedSpeed) {
  Fixture f(false);
  unsigned startupId = 0;
  unsigned stopCalls = 0;
  f.root.setTimerHandlers([&](unsigned id, unsigned milliseconds) { if (milliseconds == 4000) startupId = id; }, [&](unsigned id) { if (id == startupId) ++stopCalls; });
  f.model.current.movie.mode = "playing";
  f.model.current.speedLabel = "200%";
  f.model.current.speedPinned = true;
  ++f.model.current.resetCount;
  f.model.notify();
  ASSERT_TRUE(f.widget->startupStatusShown());
  f.model.current.screen.showStartupStatus = false;
  f.model.notify();
  EXPECT_FALSE(f.widget->startupStatusShown()) << "关掉首选项立即隐藏";
  EXPECT_GE(stopCalls, 1U) << "同时停掉计时";
  EXPECT_TRUE(f.host.overlayDrawn) << "回放三角与常驻速度不受首选项影响";
  int leftBoxes = 0;
  for (const auto& rect : f.host.glassRects) leftBoxes += rect.x == 8 ? 1 : 0;
  EXPECT_EQ(leftBoxes, 2) << "三角与常驻速度各一个框，启动摘要已撤掉";
}

TEST(ScreenWidgetHints, PlaybackTriangleIsShownWhilePlayingAndGoesAwayWhenIdle) {
  Fixture f(false);
  EXPECT_FALSE(f.host.overlayDrawn);
  f.model.current.movie.mode = "playing";
  f.model.notify();
  ASSERT_TRUE(f.host.overlayDrawn);
  ASSERT_EQ(f.host.glassRects.size(), 1U);
  EXPECT_EQ(f.host.glassRects[0].x, 8);
  EXPECT_EQ(f.host.glassRects[0].y, 8);
  f.model.current.movie.mode = "idle";
  f.model.notify();
  EXPECT_FALSE(f.host.overlayDrawn) << "回放停止后三角消失";
}

TEST(ScreenWidgetMouse, ReleasingTheMouseAllowsCapturingAgain) {
  Fixture f(true);
  f.moveInside();
  f.root.mouseDown(Point{150, 100}, MouseButton::Left, 0);
  ASSERT_TRUE(f.host.captured());
  f.model.releaseMouse();
  EXPECT_FALSE(f.host.captured());
  f.root.mouseDown(Point{150, 100}, MouseButton::Left, 0);
  EXPECT_TRUE(f.host.captured());
}

TEST(ScreenWidgetMouse, TurningOffTheSettingReleasesTheCapture) {
  Fixture f(true);
  f.moveInside();
  f.root.mouseDown(Point{150, 100}, MouseButton::Left, 0);
  ASSERT_TRUE(f.host.captured());
  f.model.current.capturesMouse = false;
  f.model.notify();
  EXPECT_FALSE(f.host.captured());
}

TEST(ScreenWidgetMouse, PoweringOffReleasesTheCaptureAndClickingCannotCaptureAgain) {
  Fixture f(true);
  f.moveInside();
  f.root.mouseDown(Point{150, 100}, MouseButton::Left, 0);
  ASSERT_TRUE(f.host.captured());
  f.model.current.state = contracts::MachineState::Off;
  f.model.current.capturesMouse = false;
  f.model.notify();
  EXPECT_FALSE(f.host.captured());
  f.root.mouseDown(Point{150, 100}, MouseButton::Left, 0);
  EXPECT_FALSE(f.host.captured());
}

TEST(ScreenWidgetView, TheScreenColorGoesToTheHostAndFollowsTheModel) {
  Fixture f(false);
  EXPECT_EQ(f.host.color(), shared::ScreenColor::Color);
  f.model.current.screen.color = shared::ScreenColor::Green;
  f.model.notify();
  EXPECT_EQ(f.host.color(), shared::ScreenColor::Green);
}

TEST(ScreenWidgetView, TheTvEffectGoesToTheHostAndFollowsTheModel) {
  Fixture f(false);
  EXPECT_EQ(f.host.tvEffect, shared::TvEffect::Off);
  f.model.current.screen.tvEffect = shared::TvEffect::Ntsc;
  f.model.notify();
  EXPECT_EQ(f.host.tvEffect, shared::TvEffect::Ntsc);
  f.model.current.screen.tvEffect = shared::TvEffect::Pal;
  f.model.notify();
  EXPECT_EQ(f.host.tvEffect, shared::TvEffect::Pal);
  f.model.current.screen.tvEffect = shared::TvEffect::Crt;
  f.model.notify();
  EXPECT_EQ(f.host.tvEffect, shared::TvEffect::Crt);
  f.model.current.screen.tvEffect = shared::TvEffect::Off;
  f.model.notify();
  EXPECT_EQ(f.host.tvEffect, shared::TvEffect::Off);
}

TEST(ScreenWidgetView, TheStateTextIsRedrawnWhenTheLanguageChanges) {
  struct RestoreLanguage {
    ~RestoreLanguage() { ::ember::i18n::setLanguage(::ember::i18n::Language::ZhHans); }
  } restore;
  Fixture f(false);
  f.model.current.state = contracts::MachineState::None;
  f.model.notify();
  ASSERT_TRUE(f.host.overlayDrawn);
  const int drawn = f.host.overlayCalls;
  f.model.notify();
  EXPECT_EQ(f.host.overlayCalls, drawn) << "内容没变不重画";
  ::ember::i18n::setLanguage(::ember::i18n::Language::En);
  f.model.notify();
  EXPECT_EQ(f.host.overlayCalls, drawn + 1) << "换了语言，右下角提示要换成新语言的文字重画";
}

TEST(ScreenWidgetFps, TheFpsBoxIsRefreshedEverySecondWhileEnabledAndGoneWhenDisabled) {
  Fixture f(false);
  double now = 10.0;
  f.widget->setFpsClock([&now] { return now; });
  EXPECT_TRUE(f.widget->fpsText().empty());
  EXPECT_TRUE(f.host.glassRects.empty());
  f.host.frames = 100;
  f.model.current.showFps = true;
  f.model.notify();
  EXPECT_EQ(f.widget->fpsText(), "-- FPS") << "刚打开时还没有数值";
  EXPECT_EQ(f.host.glassRects.size(), 1U) << "右上角有一个带毛玻璃的框";
  f.host.frames += 60;
  now = 11.0;
  for (const unsigned id : f.root.pendingTimers()) f.root.fireTimer(id);
  EXPECT_EQ(f.widget->fpsText(), "60 FPS") << "整数不带小数位";
  // 调速后每秒送来的帧数不同；计时器走得比 1 秒慢时按实际间隔折算
  f.host.frames += 240;
  now = 12.0;
  for (const unsigned id : f.root.pendingTimers()) f.root.fireTimer(id);
  EXPECT_EQ(f.widget->fpsText(), "240 FPS");
  f.host.frames += 60;
  now = 13.5;
  for (const unsigned id : f.root.pendingTimers()) f.root.fireTimer(id);
  EXPECT_EQ(f.widget->fpsText(), "40 FPS");
  // 非整数帧率保留一位小数
  f.host.frames += 91;
  now = 15.0;
  for (const unsigned id : f.root.pendingTimers()) f.root.fireTimer(id);
  EXPECT_EQ(f.widget->fpsText(), "60.7 FPS");
  // 没有新帧时显示 0，不是 0.0
  now = 16.0;
  for (const unsigned id : f.root.pendingTimers()) f.root.fireTimer(id);
  EXPECT_EQ(f.widget->fpsText(), "0 FPS");
  // 关掉后框消失，计时器停止
  f.model.current.showFps = false;
  f.model.notify();
  EXPECT_TRUE(f.widget->fpsText().empty());
  EXPECT_TRUE(f.host.glassRects.empty());
  EXPECT_FALSE(f.host.overlayDrawn);
  EXPECT_TRUE(f.root.pendingTimers().empty());
}

TEST(ScreenWidgetFps, TurnedOnAtStartupStartsCountingWhenTheScreenIsLaidOut) {
  FakeRuntimeModel model;
  FakeScreenHost host;
  FakeScreenInput input;
  ::win32::ui::Root root{::win32::ui::ThemeName::Dark, 1.0};
  model.current.state = contracts::MachineState::Running;
  model.current.showFps = true;
  auto content = std::make_unique<ui::ScreenWidget>(model, host, input);
  const ui::ScreenWidget* widget = content.get();
  root.setContent(std::move(content));
  root.layout(::win32::ui::Size{400, 200});
  EXPECT_EQ(widget->fpsText(), "-- FPS");
  EXPECT_EQ(host.glassRects.size(), 1U);
}

TEST(ScreenWidgetMouse, MachinesWithoutAMouseGetTheClicksDirectly) {
  Fixture f(false);
  f.moveInside();
  f.root.mouseDown(Point{150, 100}, MouseButton::Left, 0);
  EXPECT_FALSE(f.host.captured());
  ASSERT_EQ(f.input.count(contracts::MouseKind::Down), 1);
  f.root.mouseUp(Point{150, 100}, MouseButton::Left, 0);
  EXPECT_EQ(f.input.count(contracts::MouseKind::Up), 1);
}

std::shared_ptr<const shared::SkinPackage> sampleSkin() {
  auto image = std::make_shared<shared::SkinImage>();
  image->width = 2;
  image->height = 1;
  image->pixels.assign(2, 0xFF000000u);
  return std::make_shared<shared::SkinPackage>(shared::SkinPackage{shared::defaultSkinConfig("u-1", "x", "image.png", 2, 1), image});
}

TEST(ScreenWidgetSkin, PassesTheSkinAndTheMachinePowerToTheHost) {
  Fixture f(false);
  const auto skin = sampleSkin();
  f.model.current.screen.skin = skin;
  f.model.notify();
  EXPECT_EQ(f.host.skin, skin);
  EXPECT_TRUE(f.host.skinPowered) << "运行中的机器通电，指示灯亮";
  f.model.current.state = contracts::MachineState::Paused;
  f.model.notify();
  EXPECT_TRUE(f.host.skinPowered) << "暂停时电视机还开着";
  f.model.current.state = contracts::MachineState::Off;
  f.model.notify();
  EXPECT_FALSE(f.host.skinPowered);
  f.model.current.state = contracts::MachineState::None;
  f.model.notify();
  EXPECT_FALSE(f.host.skinPowered);
  f.model.current.screen.skin = nullptr;
  f.model.notify();
  EXPECT_EQ(f.host.skin, nullptr);
}

TEST(ScreenWidgetSkin, NoStatusTextIsDrawnWhileASkinIsUsed) {
  Fixture f(false);
  f.model.current.state = contracts::MachineState::None;
  f.model.notify();
  EXPECT_TRUE(f.host.overlayDrawn) << "没有皮肤时显示未开机图标";
  f.model.current.screen.skin = sampleSkin();
  f.model.notify();
  EXPECT_FALSE(f.host.overlayDrawn) << "有皮肤时屏幕全黑，不显示任何文字";
  for (const contracts::MachineState state : {contracts::MachineState::Off, contracts::MachineState::Paused}) {
    f.model.current.state = state;
    f.model.notify();
    EXPECT_FALSE(f.host.overlayDrawn) << "断电与暂停也不显示";
  }
  f.model.current.screen.skin = nullptr;
  f.model.notify();
  EXPECT_TRUE(f.host.overlayDrawn) << "取消皮肤后暂停图标又显示";
}

TEST(ScreenWidgetSkin, TheBoxFollowsTheSkinRatioAndFullScreenStretchIsIgnored) {
  Fixture f(false);
  f.widget->setFullScreen(true);
  f.model.current.screen.fullScreenStretch = true;
  f.model.notify();
  EXPECT_EQ(f.widget->deviceRect().width, 400) << "没有皮肤时全屏拉伸铺满";
  f.host.ratio = 1.0;
  f.model.current.screen.skin = sampleSkin();
  f.model.notify();
  EXPECT_EQ(f.widget->deviceRect().width, 200) << "有皮肤时不拉伸，按皮肤图的比例适应窗口";
  EXPECT_EQ(f.widget->deviceRect().height, 200);
  f.host.ratio = 2.0;
  f.model.current.screen.skin = sampleSkin();
  f.model.notify();
  EXPECT_EQ(f.widget->deviceRect().width, 400);
  EXPECT_EQ(f.widget->deviceRect().height, 200);
}

}  // namespace
}  // namespace ember::win32
