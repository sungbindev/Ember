/*
 * ------------------------------------------------------------------------
 * 名称：screen-host-adapter.cpp
 * 说明：运行画面宿主的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-20
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "infra/display/screen-host-adapter.hpp"

#include <algorithm>
#include <numeric>

#include "platform/display/screen-window.hpp"
#include "platform/input/raw-input.hpp"
#include "platform/input/gamepads.hpp"
#include "platform/threading/ui-thread.hpp"
#include "shared/i18n/i18n.hpp"
#include "shared/input/scan-code-table.hpp"
#include "shared/shortcut/shortcut.hpp"
#include "shared/skin/skin-config.hpp"

namespace ember::win32::infra {

using ::ember::i18n::tr;

namespace {

/** 捕获鼠标期间，两次右键按下的间隔不超过这个毫秒数就算“双击右键”。 */
constexpr std::chrono::milliseconds kDoubleRightClick{400};
/** 读手柄的间隔：约一个画面帧。 */
constexpr unsigned kGamepadPollMilliseconds = 16;
/** 机器光标连续这么多帧看不到（约 0.5 秒）才算消失，避免程序把光标闪一下就退出捕获。 */
constexpr unsigned kCursorLostFrames = 30;

}  // namespace

ScreenHostAdapter::ScreenHostAdapter(void* parentWindow, contracts::FrameSource& frames, contracts::ScreenInput& input, platform::UiThread& ui, std::function<void(const std::string&)> onError)
    : frames_(frames), input_(input), ui_(ui), onError_(std::move(onError)) {
  window_ = std::make_unique<platform::ScreenWindow>(parentWindow);
  rawInput_ = std::make_unique<platform::RawInputCapture>(
      parentWindow, [this](const platform::RawKeyEvent& event) { handleRawKey(event.make, event.extended, event.prefixE1, event.up, event.virtualKey); },
      [this](const platform::RawMouseEvent& event) { handleRawMouse(event.dx, event.dy, event.buttons, event.pressed, event.released, event.wheel); });
  gamepads_ = std::make_unique<platform::Gamepads>();
  frames_.setOnFrame([this] { showLatestFrame(); });
  schedulePoll();
}

ScreenHostAdapter::~ScreenHostAdapter() {
  frames_.setOnFrame({});
  if (pollTimer_ != 0) ui_.cancelDelayed(pollTimer_);
  input_.releaseAllKeys();
  input_.disconnectGamepads();
}

void ScreenHostAdapter::setBounds(const shared::ScreenRect& rect) { window_->setBounds(rect); }

void ScreenHostAdapter::setView(shared::ScreenAspect aspect, shared::ScreenScaling scaling, shared::ScreenFilter filter, shared::ScreenColor color, bool showAllLines) {
  aspect_ = aspect;
  scaling_ = scaling;
  cropLines_ = shared::cropLinesFor(showAllLines);
  window_->setView(aspect, scaling, filter, color, cropLines_);
}

double ScreenHostAdapter::nominalRatio() const {
  if (skin_ && skin_->image && skin_->image->valid()) return static_cast<double>(skin_->image->width) / static_cast<double>(skin_->image->height);
  return shared::nominalBoxRatio(aspect_, cropLines_);
}

void ScreenHostAdapter::setTvEffect(shared::TvEffect effect) { window_->setTvEffect(effect); }

void ScreenHostAdapter::setSkin(const std::shared_ptr<const shared::SkinPackage>& skin) {
  if (skin_ == skin) return;
  skin_ = skin;
  window_->setSkin(skin);
}

void ScreenHostAdapter::setSkinPowered(bool powered) { window_->setSkinPowered(powered); }

void ScreenHostAdapter::setFrameVisible(bool visible) {
  frameVisible_ = visible;
  window_->setFrameVisible(visible);
}

std::shared_ptr<const contracts::SkinPreviewBitmap> ScreenHostAdapter::previewFrame() {
  const int height = static_cast<int>(frame_.height) - cropLines_ * 2;
  if (!frameVisible_ || frame_.width == 0 || height <= 0 || frame_.pixels.size() < static_cast<std::size_t>(frame_.width) * frame_.height) return nullptr;
  if (previewFrame_ && previewFrameNumber_ == frame_.number && previewCropLines_ == cropLines_) return previewFrame_;
  auto bitmap = std::make_shared<contracts::SkinPreviewBitmap>();
  bitmap->width = static_cast<int>(frame_.width);
  bitmap->height = height;
  bitmap->pixels.resize(static_cast<std::size_t>(bitmap->width) * height);
  // 帧像素的内存顺序是 R、G、B、A（小端整数低字节是 R），预览位图是 0xAARRGGBB，不透明
  const std::uint32_t* source = frame_.pixels.data() + static_cast<std::size_t>(cropLines_) * frame_.width;
  for (std::size_t i = 0; i < bitmap->pixels.size(); ++i) {
    const std::uint32_t pixel = source[i];
    bitmap->pixels[i] = 0xFF000000u | ((pixel & 0xFFu) << 16) | (pixel & 0xFF00u) | ((pixel >> 16) & 0xFFu);
  }
  previewFrame_ = std::move(bitmap);
  previewFrameNumber_ = frame_.number;
  previewCropLines_ = cropLines_;
  return previewFrame_;
}

void ScreenHostAdapter::setOverlay(const std::uint8_t* pixels, int width, int height, const std::vector<shared::ScreenRect>& glass, int glassRadius) { window_->setOverlay(pixels, width, height, glass, glassRadius); }


bool ScreenHostAdapter::handleMessage(unsigned message, std::uintptr_t wParam, std::intptr_t lParam, std::intptr_t& result) { return rawInput_->handle(message, wParam, lParam, result); }

shared::PointerView ScreenHostAdapter::pointerView(shared::ScreenRect& origin) const {
  const shared::ScreenRect bounds = window_->bounds();
  shared::PointerView view;
  view.canvasWidth = bounds.width;
  view.canvasHeight = bounds.height;
  view.aspect = aspect_;
  view.scaling = scaling_;
  view.cropLines = cropLines_;
  origin = shared::ScreenRect{};
  if (skin_) {
    origin = shared::skinPicturePixels(skin_->config, bounds.width, bounds.height);
    view.canvasWidth = origin.width;
    view.canvasHeight = origin.height;
    view.scaling = shared::ScreenScaling::Stretch;
  } else {
    // 画面在留着玻璃边的画布里
    origin = shared::glassCanvas(bounds.width, bounds.height);
    view.canvasWidth = origin.width;
    view.canvasHeight = origin.height;
  }
  return view;
}

std::optional<shared::FramePoint> ScreenHostAdapter::toFramePoint(double x, double y) const {
  if (skin_) {
    const shared::ScreenRect bounds = window_->bounds();
    if (bounds.width <= 0 || bounds.height <= 0) return std::nullopt;
    const shared::SkinTextureUv uv = shared::skinPictureTextureUv(skin_->config, bounds.width, bounds.height, x, y);
    const int visibleHeight = shared::kNominalFrameHeight - cropLines_ * 2;
    return shared::FramePoint{shared::roundCoordinate(uv.u * shared::kNominalFrameWidth), shared::roundCoordinate(cropLines_ + uv.v * visibleHeight)};
  }
  shared::ScreenRect origin;
  const shared::PointerView view = pointerView(origin);
  return shared::toFramePoint(x - origin.x, y - origin.y, view);
}

void ScreenHostAdapter::setKeyboardMode(contracts::KeyboardMode mode) {
  const bool captured = mode != contracts::KeyboardMode::Off;
  const bool exclusive = mode == contracts::KeyboardMode::Exclusive;
  if (captured == rawInput_->keyboardCaptured() && exclusive == rawInput_->keyboardExclusive()) return;
  if (!captured) input_.releaseAllKeys();
  // 重新开始采集时不知道此刻哪些修饰键按着，从“都没按”算起
  else if (!rawInput_->keyboardCaptured()) commandModifiers_ = 0;
  // 留给外壳的键先按松开处理（按键映射的机器键随之松开），再忘掉分流状态
  shellKeys_.releaseHeld(onShellKeyRelease_);
  shellKeys_.reset();
  rawInput_->setKeyboardCapture(captured, exclusive);
  if (rawInput_->keyboardCaptured() != captured || rawInput_->keyboardExclusive() != exclusive) onError_(tr("设置键盘采集方式失败"));
}

bool ScreenHostAdapter::setMouseCaptured(bool captured) {
  if (captured == rawInput_->mouseCaptured()) return rawInput_->mouseCaptured();
  if (captured) {
    const shared::ScreenRect area = window_->screenBounds();
    if (area.width <= 0) return false;
    haveRightDown_ = false;
    swallowedButtons_ = 0;
    cursorMissingFrames_ = 0;
    if (!rawInput_->setMouseCapture(true, area.x + area.width / 2, area.y + area.height / 2)) onError_(tr("开启鼠标捕获失败"));
  } else {
    rawInput_->setMouseCapture(false, 0, 0);
    // 释放捕获时松开所有鼠标按键，之后没有再次捕获前鼠标的事件都不送给机器
    input_.mouseLeave(0);
  }
  return rawInput_->mouseCaptured();
}

void ScreenHostAdapter::showLatestFrame() {
  if (!frames_.takeLatest(frame_)) return;
  if (!frame_.mouseCursorLost) cursorMissingFrames_ = 0;
  else if (cursorMissingFrames_ < kCursorLostFrames && ++cursorMissingFrames_ == kCursorLostFrames && onCursorLost_) onCursorLost_();
  window_->setFrame(frame_.pixels.data(), frame_.width, frame_.height);
  window_->render();
  if (recordLatency_) latencies_.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - frame_.publishedAt).count());
}

DisplayLatency ScreenHostAdapter::latency() const {
  DisplayLatency summary;
  if (latencies_.empty()) return summary;
  std::vector<double> sorted = latencies_;
  std::sort(sorted.begin(), sorted.end());
  summary.count = sorted.size();
  summary.average = std::accumulate(sorted.begin(), sorted.end(), 0.0) / static_cast<double>(sorted.size());
  summary.p95 = sorted[std::min(sorted.size() - 1, static_cast<std::size_t>(static_cast<double>(sorted.size()) * 0.95))];
  summary.max = sorted.back();
  return summary;
}

void ScreenHostAdapter::handleRawKey(std::uint16_t make, bool extended, bool prefixE1, bool up, int virtualKey) {
  const auto code = shared::scanCodeToKeyCode(make, extended, prefixE1);
  if (!code) return;
  const unsigned modifier = shared::commandModifierBit(*code);
  if (modifier != 0) commandModifiers_ = up ? (commandModifiers_ & ~modifier) : (commandModifiers_ | modifier);
  // 已登记的快捷键优先级最高，不交给机器：独占时窗口收不到键盘消息，命中的直接由外壳执行；
  // 共享时只吞下命中的键，执行走窗口的键盘消息，免得重复执行
  const bool exclusive = rawInput_->keyboardExclusive();
  const shared::ShellKeyFilter::Handler handler = exclusive ? onShellKey_ : shared::ShellKeyFilter::Handler([this](int key, unsigned modifiers) {
    const auto shortcut = shared::shortcutFromKey(key, modifiers);
    return shortcut && isShellShortcut_ && isShellShortcut_(*shortcut);
  });
  if (shellKeys_.takes(*code, up, virtualKey, commandModifiers_, handler, onShellKeyRelease_)) return;
  // 不独占时留给外壳的键不上报；松开照常上报（没按下过的键输入端口会忽略），避免按下后再按修饰键导致卡键
  if (!up && !exclusive && shared::isShellKey(*code, commandModifiers_)) return;
  input_.nativeKey(std::string(*code), !up);
}

void ScreenHostAdapter::handleRawMouse(int dx, int dy, int buttons, int pressed, int released, double wheel) {
  shared::ScreenRect origin;
  const shared::PointerView view = pointerView(origin);
  const auto units = shared::frameUnitsPerPixel(view);
  // 被外壳拿去做手势的按键按住期间不算按着；它的抬起也不送给机器
  const int swallowedReleased = released & swallowedButtons_;
  buttons &= ~swallowedButtons_;
  released &= ~swallowedReleased;
  swallowedButtons_ &= ~swallowedReleased;
  if ((dx != 0 || dy != 0) && units) input_.mouseMoveBy(contracts::MouseKind::Move, dx * units->x, dy * units->y, buttons, 0);
  if (pressed != 0) {
    if ((pressed & platform::kRawMouseMiddle) != 0 && onMouseGesture_ && onMouseGesture_(shared::kShortcutMiddleClick)) {
      swallowedButtons_ |= platform::kRawMouseMiddle;
      return;
    }
    if ((pressed & platform::kRawMouseRight) != 0) {
      const auto now = std::chrono::steady_clock::now();
      const bool doubled = haveRightDown_ && now - lastRightDown_ <= kDoubleRightClick;
      haveRightDown_ = !doubled;
      lastRightDown_ = now;
      // 没有命令用双击右键时不吞按键，右键照常送给机器
      if (doubled && onMouseGesture_ && onMouseGesture_(shared::kShortcutRightDoubleClick)) {
        swallowedButtons_ |= platform::kRawMouseRight;
        return;
      }
    }
    input_.mouseMoveBy(contracts::MouseKind::Down, 0, 0, buttons, 0);
  }
  if (released != 0) input_.mouseMoveBy(contracts::MouseKind::Up, 0, 0, buttons, 0);
  // 原始输入里向上滚是正，输入端口里向下滚是正
  if (wheel != 0) input_.mouseMoveBy(contracts::MouseKind::Wheel, 0, 0, buttons, -wheel);
}

void ScreenHostAdapter::pollGamepads() {
  std::vector<contracts::GamepadSample> samples;
  for (auto& reading : gamepads_->read()) {
    contracts::GamepadSample sample;
    sample.index = reading.index;
    sample.id = std::move(reading.id);
    sample.connected = true;
    sample.buttons = std::move(reading.buttons);
    sample.axes = std::move(reading.axes);
    samples.push_back(std::move(sample));
  }
  input_.pollGamepads(samples);
}

void ScreenHostAdapter::schedulePoll() {
  pollTimer_ = ui_.postDelayed(kGamepadPollMilliseconds, [this] {
    pollTimer_ = 0;
    pollGamepads();
    schedulePoll();
  });
}

}  // namespace ember::win32::infra
