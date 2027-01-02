/*
 * ------------------------------------------------------------------------
 * 名称：screen-widget.cpp
 * 说明：运行画面控件的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-25
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "ui/runtime/screen-widget.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>

#include "win32/ui/canvas.hpp"
#include "win32/ui/offscreen.hpp"
#include "win32/ui/root.hpp"
#include "shared/i18n/i18n.hpp"

namespace ember::win32::ui {

using ::ember::i18n::tr;

using ::ember::i18n::trNoop;

namespace {

/** 提示框里的提示显示几秒后消失，不一直遮挡画面；左上角启动摘要用同一时长。 */
constexpr unsigned kHintMilliseconds = 4000;
/** 帧率每这么多毫秒算一次。 */
constexpr unsigned kFpsMilliseconds = 1000;
/** 还没有算出帧率时帧率框里的文字。 */
constexpr const char* kFpsPending = "-- FPS";
/** 没有设置提示文字的取值函数时用的捕获鼠标提示。 */
constexpr const char* kDefaultMouseHint = trNoop("点击捕获鼠标，按下滚轮键释放");

OverlayState overlayStateOf(contracts::MachineState state) {
  switch (state) {
    case contracts::MachineState::None: return OverlayState::NotPoweredOn;
    case contracts::MachineState::Off: return OverlayState::PoweredOff;
    case contracts::MachineState::Paused: return OverlayState::Paused;
    case contracts::MachineState::Unknown:
    case contracts::MachineState::Running: break;
  }
  return OverlayState::Hidden;
}

}  // namespace

ScreenWidget::ScreenWidget(contracts::RuntimeModel& model, contracts::ScreenHost& host, contracts::ScreenInput& input) : model_(model), host_(host), input_(input), view_(model.view()), resetCountSeen_(view_.resetCount), speedChangeCountSeen_(view_.speedChangeCount) {
  unsubscribe_ = model_.subscribe([this] { refresh(); });
  model_.setScreenFocus([this] { focusScreen(); });
  model_.setMouseRelease([this] {
    if (mouseCaptured_) releaseMouse();
  });
  host_.setOnMachineCursorLost([this] {
    if (mouseCaptured_) releaseMouse();
  });
  applyView();
  host_.setFrameVisible(false);
}

ScreenWidget::~ScreenWidget() {
  if (unsubscribe_) unsubscribe_();
  model_.setScreenFocus({});
  model_.setMouseRelease({});
  host_.setOnMachineCursorLost({});
  if (hintTimer_ != 0 && host() != nullptr) host()->stopTimer(hintTimer_);
  if (startupStatusTimer_ != 0 && host() != nullptr) host()->stopTimer(startupStatusTimer_);
  if (speedHintTimer_ != 0 && host() != nullptr) host()->stopTimer(speedHintTimer_);
  if (fpsTimer_ != 0 && host() != nullptr) host()->stopTimer(fpsTimer_);
  host_.setKeyboardMode(contracts::KeyboardMode::Off);
  host_.setMouseCaptured(false);
  host_.setOverlay(nullptr, 0, 0, {}, 0);
  host_.setBounds(shared::ScreenRect{});
}

void ScreenWidget::setWindowActive(bool active) {
  if (windowActive_ == active) return;
  windowActive_ = active;
  updateKeyboard();
}

void ScreenWidget::focusScreen() {
  if (host() != nullptr) host()->setFocus(this, false);
}

void ScreenWidget::setFullScreen(bool fullScreen) {
  if (fullScreen_ == fullScreen) return;
  fullScreen_ = fullScreen;
  applyView();
  updateBox();
}

bool ScreenWidget::stretching() const { return !view_.screen.skin && fullScreen_ && view_.screen.fullScreenStretch; }

void ScreenWidget::setEdgeBorder(double width) {
  if (edgeBorder_ == width) return;
  edgeBorder_ = width;
  updateBox();
}

double ScreenWidget::edgeInset(double border, double scale) {
  if (border <= 0 || scale <= 0) return 0;
  return std::max(1.0, std::ceil(border * scale - 1e-6)) / scale;
}

void ScreenWidget::applyView() {
  host_.setView(view_.screen.aspect, stretching() ? shared::ScreenScaling::Stretch : view_.screen.scaling, view_.screen.filter, view_.screen.color, view_.screen.showAllLines);
  host_.setTvEffect(view_.screen.tvEffect);
  host_.setSkin(view_.screen.skin);
}

void ScreenWidget::arrange(const ::win32::ui::Rect& bounds) {
  Widget::arrange(bounds);
  updateBox();
  updateFps();
}

void ScreenWidget::paint(::win32::ui::Canvas& canvas) {
  // 画面子窗口盖在这里；它还没有显示（或被弹层挖开）的地方是黑底
  if (box_.width > 0 && box_.height > 0) canvas.fillRect(box_, ::win32::ui::Color::rgba(0, 0, 0));
}

void ScreenWidget::updateBox() {
  if (host() == nullptr) return;
  ::win32::ui::Rect area = bounds();
  const double scale = host()->scale();
  // 窗口边框画在最外圈、盖在画面子窗口上面，画面框左右要避开它
  if (!fullScreen_ && edgeBorder_ > 0) {
    const double border = edgeInset(edgeBorder_, scale);
    const double left = std::max(area.x, border);
    const double right = std::min(area.right(), host()->viewportSize().width - border);
    area = ::win32::ui::Rect{left, area.y, std::max(0.0, right - left), area.height};
  }
  const double ratio = host_.nominalRatio();
  // 拉伸铺满时画面框就是整个显示区，不再按比例留边
  const double width = stretching() ? area.width : std::min(area.width, area.height * ratio);
  const double height = stretching() ? area.height : (ratio > 0 ? width / ratio : 0);
  box_ = ::win32::ui::Rect{area.x + (area.width - width) / 2, area.y + (area.height - height) / 2, std::max(0.0, width), std::max(0.0, height)};
  // 子窗口的位置与大小取整到设备像素：左上角四舍五入，右下角也四舍五入，相邻内容之间不留缝
  const int left = static_cast<int>(std::lround(box_.x * scale));
  const int top = static_cast<int>(std::lround(box_.y * scale));
  const int right = static_cast<int>(std::lround(box_.right() * scale));
  const int bottom = static_cast<int>(std::lround(box_.bottom() * scale));
  deviceRect_ = (right > left && bottom > top) ? shared::ScreenRect{left, top, right - left, bottom - top} : shared::ScreenRect{};
  host_.setBounds(deviceRect_);
  updateOverlay();
  invalidate();
}

void ScreenWidget::refresh() {
  const contracts::RuntimeView previous = view_;
  view_ = model_.view();
  applyView();
  host_.setFrameVisible(view_.state == contracts::MachineState::Paused || view_.state == contracts::MachineState::Running);
  // 皮肤上的电源指示灯：机器通电（运行或暂停）时亮
  host_.setSkinPowered(view_.state == contracts::MachineState::Paused || view_.state == contracts::MachineState::Running);
  // 不再带鼠标（或关掉了“点击画面捕获鼠标”）时，已有的捕获立即释放
  if (!view_.capturesMouse && mouseCaptured_) releaseMouse();
  // 启动摘要先于输入提示判断复位计数（updateHints 会把计数标记为已处理）
  updateStartupStatus();
  updateSpeedHint();
  updateHints();
  updateKeyboard();
  updateFps();
  if (previous.screen.aspect != view_.screen.aspect || previous.screen.showAllLines != view_.screen.showAllLines || previous.screen.fullScreenStretch != view_.screen.fullScreenStretch || previous.screen.skin != view_.screen.skin) updateBox();
  else updateOverlay();
}

void ScreenWidget::updateHints() {
  const bool active = view_.state == contracts::MachineState::Running || view_.state == contracts::MachineState::Paused;
  const bool mouse = view_.capturesMouse && active;
  const bool keyboard = view_.exclusiveKeyboard && active;
  bool restart = false;
  const bool reset = view_.resetCount != resetCountSeen_;
  resetCountSeen_ = view_.resetCount;
  if (mouse != mouseHintEligible_ || (reset && mouse)) {
    mouseHintEligible_ = mouse;
    mouseHintShown_ = mouse;
    mouseHintCurrent_ = mouse ? (mouseHintText_ ? mouseHintText_() : std::string(tr(kDefaultMouseHint))) : std::string();
    restart = restart || mouse;
  }
  if (keyboard != keyboardHintEligible_ || (reset && keyboard)) {
    keyboardHintEligible_ = keyboard;
    keyboardHintShown_ = keyboard;
    restart = restart || keyboard;
  }
  // 手柄口占用的提示在占用情况变化或机器复位（含切换机型）后显示一阵，其余时候占用着也不显示
  if (view_.padHints != padHintsSeen_ || (reset && !view_.padHints.empty())) {
    padHintsSeen_ = view_.padHints;
    padHintsShown_ = !padHintsSeen_.empty();
    restart = restart || padHintsShown_;
  }
  // 还有提示在计时且没有新的提示出现时，保持原来的计时
  if (!restart && (mouseHintShown_ || keyboardHintShown_ || padHintsShown_)) return;
  if (hintTimer_ != 0 && host() != nullptr) host()->stopTimer(hintTimer_);
  hintTimer_ = 0;
  if (restart && host() != nullptr) hintTimer_ = host()->startTimer(this, kHintMilliseconds);
}

void ScreenWidget::updateStartupStatus() {
  // 首选项关掉或机器不在通电状态：立即隐藏并停计时
  const bool powered = view_.state == contracts::MachineState::Running || view_.state == contracts::MachineState::Paused;
  const bool reset = view_.resetCount != resetCountSeen_;
  if (!view_.screen.showStartupStatus || !powered) {
    if (startupStatusTimer_ != 0 && host() != nullptr) host()->stopTimer(startupStatusTimer_);
    startupStatusTimer_ = 0;
    if (startupStatusShown_) {
      startupStatusShown_ = false;
      updateOverlay();
    }
    return;
  }
  // 机器重新开始（计数已在最新状态回复后增加）：重新显示并重新计时
  if (!reset) return;
  startupStatusShown_ = true;
  if (host() == nullptr) return;
  if (startupStatusTimer_ != 0) host()->stopTimer(startupStatusTimer_);
  startupStatusTimer_ = host()->startTimer(this, kHintMilliseconds);
  updateOverlay();
}

void ScreenWidget::updateSpeedHint() {
  const bool changed = view_.speedChangeCount != speedChangeCountSeen_;
  speedChangeCountSeen_ = view_.speedChangeCount;
  if (!changed) return;
  // 调速（含调回 100%）：显示 4 秒，每次调速重新计时；到时后非 100% 才留下常驻
  speedHintShown_ = true;
  if (host() == nullptr) return;
  if (speedHintTimer_ != 0) host()->stopTimer(speedHintTimer_);
  speedHintTimer_ = host()->startTimer(this, kHintMilliseconds);
  updateOverlay();
}

void ScreenWidget::onTimer(unsigned id) {
  if (id == startupStatusTimer_ && id != 0) {
    startupStatusTimer_ = 0;
    startupStatusShown_ = false;
    updateOverlay();
    return;
  }
  if (id == speedHintTimer_ && id != 0) {
    speedHintTimer_ = 0;
    speedHintShown_ = false;
    updateOverlay();
    return;
  }
  if (id == fpsTimer_ && id != 0) {
    fpsTimer_ = 0;
    const double now = fpsNow();
    const std::uint64_t frames = host_.publishedFrames();
    const double seconds = now - fpsTime_;
    if (seconds > 0) {
      // 非整数保留一位小数，整数不带小数位（0 就显示 0）；小数点固定用“.”，不随界面语言变
      const double fps = std::llround(static_cast<double>(frames - fpsFrames_) / seconds * 10.0) / 10.0;
      char text[32];
      if (fps == std::floor(fps)) std::snprintf(text, sizeof(text), "%.0f FPS", fps);
      else std::snprintf(text, sizeof(text), "%.1f FPS", fps);
      fpsText_ = text;
    }
    fpsFrames_ = frames;
    fpsTime_ = now;
    if (view_.showFps && host() != nullptr) fpsTimer_ = host()->startTimer(this, kFpsMilliseconds);
    updateOverlay();
    return;
  }
  if (id != hintTimer_) return;
  hintTimer_ = 0;
  mouseHintShown_ = false;
  keyboardHintShown_ = false;
  padHintsShown_ = false;
  updateOverlay();
}

void ScreenWidget::updateFps() {
  if (host() == nullptr) return;
  if (!view_.showFps) {
    if (fpsTimer_ != 0) host()->stopTimer(fpsTimer_);
    fpsTimer_ = 0;
    if (!fpsText_.empty()) {
      fpsText_.clear();
      updateOverlay();
    }
    return;
  }
  if (fpsTimer_ != 0) return;
  // 刚打开：从现在的帧数起算，一秒后第一次显示数值
  fpsFrames_ = host_.publishedFrames();
  fpsTime_ = fpsNow();
  fpsText_ = kFpsPending;
  fpsTimer_ = host()->startTimer(this, kFpsMilliseconds);
  updateOverlay();
}

double ScreenWidget::fpsNow() const {
  if (fpsClock_) return fpsClock_();
  return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

void ScreenWidget::updateOverlay() {
  if (host() == nullptr) return;
  OverlayKey key;
  // 有皮肤时画面按真电视机显示：没开机、断电屏幕全黑，暂停画面停住，都不显示状态提示
  key.state = view_.screen.skin ? OverlayState::Hidden : overlayStateOf(view_.state);
  key.mouseHint = mouseHintShown_ ? mouseHintCurrent_ : std::string();
  key.keyboardHint = keyboardHintShown_;
  key.padHints = padHintsShown_ ? view_.padHints : std::vector<std::string>();
  key.fpsText = view_.showFps ? fpsText_ : std::string();
  // 左上角：回放三角不受首选项与皮肤影响；启动摘要带速度，显示期间不另画常驻速度
  key.playingMovie = view_.movie.mode == "playing";
  if (startupStatusShown_ && view_.screen.showStartupStatus) {
    key.startupText = view_.regionLabel.empty() ? view_.speedLabel : view_.regionLabel + " · " + view_.speedLabel;
  }
  if (key.startupText.empty() && (view_.speedPinned || speedHintShown_)) key.speedText = view_.speedLabel;
  key.width = deviceRect_.width;
  key.height = deviceRect_.height;
  key.scale = host()->scale();
  key.language = static_cast<int>(::ember::i18n::language());
  if (overlayDrawn_ && key == overlayKey_) return;
  overlayKey_ = key;
  overlayDrawn_ = true;
  if ((key.state == OverlayState::Hidden && key.mouseHint.empty() && !key.keyboardHint && key.padHints.empty() && key.fpsText.empty() && !key.playingMovie && key.startupText.empty() && key.speedText.empty()) || key.width <= 0 || key.height <= 0) {
    host_.setOverlay(nullptr, 0, 0, {}, 0);
    return;
  }
  const double scale = key.scale;
  const ::win32::ui::Size logical{key.width / scale, key.height / scale};
  ::win32::ui::Root root(::win32::ui::ThemeName::Dark, scale);
  auto view = std::make_unique<ScreenOverlayView>(key.state, key.mouseHint, key.keyboardHint, key.padHints, key.fpsText, key.playingMovie, key.startupText, key.speedText);
  const ScreenOverlayView* viewPointer = view.get();
  root.setContent(std::move(view));
  root.layout(logical);
  ::win32::ui::OffscreenSurface surface(logical, scale);
  if (!surface.render(root, ::win32::ui::Color::rgba(0, 0, 0, 0))) {
    host_.setOverlay(nullptr, 0, 0, {}, 0);
    return;
  }
  // 提示框的设备像素矩形与画的时候一样，边缘四舍五入到设备像素
  std::vector<shared::ScreenRect> glass;
  for (const auto& box : viewPointer->glassRects()) {
    const int left = static_cast<int>(std::lround(box.x * scale));
    const int top = static_cast<int>(std::lround(box.y * scale));
    const int right = static_cast<int>(std::lround(box.right() * scale));
    const int bottom = static_cast<int>(std::lround(box.bottom() * scale));
    if (right > left && bottom > top) glass.push_back(shared::ScreenRect{left, top, right - left, bottom - top});
  }
  const auto pixels = surface.pixels();
  host_.setOverlay(pixels.data(), surface.pixelWidth(), surface.pixelHeight(), glass, static_cast<int>(std::lround(ScreenOverlayView::kCornerRadius * scale)));
}

void ScreenWidget::updateKeyboard() {
  // 持有焦点且窗口在前台时才采集键盘；学习机与 Family BASIC 键盘独占（独占期间应用里所有窗口都收不到键盘消息），经典 FC 共享，快捷键照常生效
  const bool want = focused() && windowActive_;
  const contracts::KeyboardMode mode = !want ? contracts::KeyboardMode::Off : (view_.exclusiveKeyboard ? contracts::KeyboardMode::Exclusive : contracts::KeyboardMode::Shared);
  if (mode != keyboardMode_) {
    keyboardMode_ = mode;
    host_.setKeyboardMode(mode);
  }
  if (!want && mouseCaptured_) releaseMouse();
}

void ScreenWidget::onStateChanged() {
  Widget::onStateChanged();
  updateKeyboard();
  // 指针离开画面：按最后的位置上报一次 leave（按着键拖动时等松开之后）
  if (!hovered() && inside_ && buttons_ == 0 && !mouseCaptured_) {
    inside_ = false;
    if (!view_.capturesMouse) input_.mouseLeave(0);
  }
}

void ScreenWidget::releaseMouse() {
  host_.setMouseCaptured(false);
  /* 告诉核心鼠标已经放开：插在手柄插座上的鼠标让出插座，手柄恢复工作。 */
  if (mouseCaptured_) input_.mouseLeave(0);
  mouseCaptured_ = false;
  buttons_ = 0;
}

::win32::ui::Point ScreenWidget::toDevice(::win32::ui::Point position) const {
  const double scale = host() != nullptr ? host()->scale() : 1.0;
  return ::win32::ui::Point{position.x * scale - deviceRect_.x, position.y * scale - deviceRect_.y};
}

int ScreenWidget::buttonBit(::win32::ui::MouseButton button) {
  switch (button) {
    case ::win32::ui::MouseButton::Left: return contracts::kMouseButtonLeft;
    case ::win32::ui::MouseButton::Right: return contracts::kMouseButtonRight;
    case ::win32::ui::MouseButton::Middle: return contracts::kMouseButtonMiddle;
    case ::win32::ui::MouseButton::None: break;
  }
  return 0;
}

bool ScreenWidget::onMouseDown(const ::win32::ui::MouseEvent& event) {
  if (mouseCaptured_) return true;
  focusScreen();
  if (view_.capturesMouse) {
    // 只有左键触发捕获：滚轮键专职释放，抖动回弹的按下与右键都不会把捕获拉回来
    if (event.button != ::win32::ui::MouseButton::Left) return true;
    // 第一次点击只用来捕获，不把这次按下送给机器
    mouseCaptured_ = host_.setMouseCaptured(true);
    /* 送一次没有位移的移动，告诉核心鼠标已经接通（插在手柄插座上的鼠标从这时起占用插座）。 */
    if (mouseCaptured_) input_.mouseMoveBy(contracts::MouseKind::Move, 0, 0, 0, 0);
    return true;
  }
  const int bit = buttonBit(event.button);
  buttons_ |= bit;
  // 按住拖到画面之外再松开，松开事件也要到这里
  if (host() != nullptr) host()->captureMouse(this);
  const ::win32::ui::Point device = toDevice(event.position);
  if (const auto point = host_.toFramePoint(device.x, device.y)) input_.mouseAt(contracts::MouseKind::Down, *point, buttons_, 0);
  return true;
}

bool ScreenWidget::onMouseUp(const ::win32::ui::MouseEvent& event) {
  if (mouseCaptured_ || view_.capturesMouse) return true;
  buttons_ &= ~buttonBit(event.button);
  const ::win32::ui::Point device = toDevice(event.position);
  if (const auto point = host_.toFramePoint(device.x, device.y)) input_.mouseAt(contracts::MouseKind::Up, *point, buttons_, 0);
  if (buttons_ == 0 && host() != nullptr) host()->releaseMouse(this);
  return true;
}

bool ScreenWidget::onMouseMove(const ::win32::ui::MouseEvent& event) {
  inside_ = true;
  // 开启了鼠标捕获的机器，没捕获时鼠标不进画面，里面的鼠标不跟着动
  if (mouseCaptured_ || view_.capturesMouse) return true;
  const ::win32::ui::Point device = toDevice(event.position);
  if (const auto point = host_.toFramePoint(device.x, device.y)) input_.mouseAt(contracts::MouseKind::Move, *point, buttons_, 0);
  return true;
}

bool ScreenWidget::onMouseWheel(const ::win32::ui::MouseEvent& event) {
  if (mouseCaptured_ || view_.capturesMouse) return true;
  const ::win32::ui::Point device = toDevice(event.position);
  // 输入端口里向下滚是正，控件库里向上滚是正
  if (const auto point = host_.toFramePoint(device.x, device.y)) input_.mouseAt(contracts::MouseKind::Wheel, *point, buttons_, -event.wheelDelta);
  return true;
}

}  // namespace ember::win32::ui
