/*
 * ------------------------------------------------------------------------
 * 名称：skin-preview.cpp
 * 说明：电视皮肤预览与摆放控件的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-13
 * 备注：颜色是固定的（与被模拟的画面一样不随主题变化）：
 *       暗底、绿色的屏幕方框与白色的把手，保证在任何图片上都看得清。
 * ------------------------------------------------------------------------
 */

#include "ui/skins/skin-preview.hpp"

#include <algorithm>
#include <cmath>

#include "win32/ui/canvas.hpp"
#include "win32/ui/host.hpp"
#include "shared/i18n/i18n.hpp"

namespace ember::win32::ui {

using ::ember::i18n::tr;
using ::ember::i18n::trNoop;

namespace {

using namespace ::win32::ui;

constexpr const char* kEmptyHint = trNoop("点左边的“导入…”，选一张电视机的图片或别人分享的皮肤包");
constexpr const char* kBrokenHint = trNoop("这张图片无法显示");
constexpr const char* kScreenLabel = trNoop("游戏画面");

/** 控件的默认大小（没有给出可用空间时）。 */
constexpr double kPreferredWidth = 520;
constexpr double kPreferredHeight = 380;
/** 把手（角上的小方块）的边长，以及点中把手的容差（逻辑像素）。 */
constexpr double kHandleSize = 10;
constexpr double kHandleTolerance = 9;
/** 指示灯在预览里至少画成这么大的圆环，免得太小找不到。 */
constexpr double kLedRingMinimum = 18;
constexpr double kSquareLedRounding = 0.18;
constexpr double kBorderWidth = 2;
constexpr double kFontSize = 13;
/** 真实画面的刷新间隔（毫秒），约 30 帧每秒。 */
constexpr unsigned kLiveFrameMilliseconds = 33;

const Color kBackdrop = Color::rgba(16, 17, 19);
const Color kScreenBorder = Color::rgba(46, 204, 113);
const Color kScreenFill = Color::rgba(0, 0, 0);
const Color kHandleFill = Color::rgba(255, 255, 255);
const Color kText = Color::rgba(235, 235, 235);
const Color kRing = Color::rgba(255, 255, 255, 200);

TextStyle textStyle(double size, Color color) {
  TextStyle style;
  style.fontSize = size;
  style.color = color;
  style.align = TextAlign::Center;
  style.lineHeight = 0;
  return style;
}

void drawHandle(Canvas& canvas, double centerX, double centerY) {
  const Rect rect{centerX - kHandleSize / 2.0, centerY - kHandleSize / 2.0, kHandleSize, kHandleSize};
  canvas.drawBox(rect, BoxStyle{kHandleFill, 2, 1.5, kScreenBorder});
}

}  // namespace

SkinPreview::SkinPreview(contracts::SkinManagerModel& model) : model_(model), view_(model.view()) {}

void SkinPreview::refresh() {
  view_ = model_.view();
  invalidate();
}

void SkinPreview::setPowered(bool powered) {
  if (powered_ == powered) return;
  powered_ = powered;
  invalidate();
}

Size SkinPreview::measure(Size available) { return Size{available.width > 0 ? available.width : kPreferredWidth, available.height > 0 ? available.height : kPreferredHeight}; }

SkinPreview::~SkinPreview() {
  if (timer_ != 0 && host() != nullptr) host()->stopTimer(timer_);
}

void SkinPreview::arrange(const Rect& bounds) {
  Widget::arrange(bounds);
  startTimer();
}

void SkinPreview::startTimer() {
  if (timer_ == 0 && host() != nullptr) timer_ = host()->startTimer(this, kLiveFrameMilliseconds);
}

void SkinPreview::onTimer(unsigned id) {
  if (id == 0 || id != timer_) return;
  timer_ = 0;
  if (view_.hasSkin) invalidate();
  startTimer();
}

Size SkinPreview::fitSize(Size available) const {
  if (view_.imageWidth <= 0 || view_.imageHeight <= 0 || available.width <= 0 || available.height <= 0) return available;
  const double ratio = static_cast<double>(view_.imageWidth) / static_cast<double>(view_.imageHeight);
  const double width = std::min(available.width, available.height * ratio);
  return Size{width, width / ratio};
}

Rect SkinPreview::imageRect() const {
  const Rect area = bounds();
  if (view_.imageWidth <= 0 || view_.imageHeight <= 0 || area.width <= 0 || area.height <= 0) return Rect{};
  const double ratio = static_cast<double>(view_.imageWidth) / static_cast<double>(view_.imageHeight);
  const double width = std::min(area.width, area.height * ratio);
  const double height = width / ratio;
  return Rect{area.x + (area.width - width) / 2.0, area.y + (area.height - height) / 2.0, width, height};
}

Point SkinPreview::toImage(Point position) const {
  const Rect image = imageRect();
  if (image.width <= 0 || image.height <= 0) return Point{};
  return Point{(position.x - image.x) / image.width, (position.y - image.y) / image.height};
}

Rect SkinPreview::toWindow(const contracts::SkinPreviewRect& rect) const {
  const Rect image = imageRect();
  return Rect{image.x + rect.x * image.width, image.y + rect.y * image.height, rect.width * image.width, rect.height * image.height};
}

contracts::SkinHit SkinPreview::hitAt(Point position) const {
  const Rect image = imageRect();
  if (!editable() || image.width <= 0) return contracts::SkinHit{};
  const Point point = toImage(position);
  return model_.hit(point.x, point.y, kHandleTolerance / image.width);
}

CursorKind SkinPreview::cursor() const {
  if (dragging_) return CursorKind::Move;
  const contracts::SkinHit hit = hitAt(lastPosition_);
  if (hit.target == contracts::SkinTarget::None) return CursorKind::Arrow;
  return hit.grip == contracts::SkinGrip::Move ? CursorKind::Move : CursorKind::Hand;
}

void SkinPreview::paint(Canvas& canvas) {
  const Rect area = bounds();
  canvas.fillRect(area, kBackdrop);
  const Rect image = imageRect();
  const double scale = canvas.scale();
  const auto bitmap = image.width > 0 ? model_.previewBitmap(static_cast<int>(std::lround(image.width * scale)), static_cast<int>(std::lround(image.height * scale))) : nullptr;
  if (!view_.hasSkin || !bitmap) {
    TextStyle style = textStyle(kFontSize, kText);
    style.wrap = true;
    canvas.drawText(view_.hasSkin ? tr(kBrokenHint) : tr(kEmptyHint), area.inset(Insets::all(24)), style, VerticalAlign::Center);
    return;
  }
  canvas.drawBitmap(bitmap->pixels.data(), bitmap->width, bitmap->height, image);

  // 屏幕区域是显像管玻璃：黑底，圆角随“屏幕圆角”；
  // 玻璃里面留出一圈边，边里画主窗口正在显示的真实画面
  // （机器没有画面时写一行字），绿色边框标出屏幕区域
  const Rect screen = toWindow(view_.screen);
  const double radius = view_.screenRadius * std::min(screen.width, screen.height);
  canvas.drawBox(screen, BoxStyle{kScreenFill, radius, 0, kTransparent});
  if (const auto frame = model_.liveFrame(); frame && frame->width > 0 && frame->height > 0) canvas.drawBitmap(frame->pixels.data(), frame->width, frame->height, toWindow(view_.picture));
  else canvas.drawText(tr(kScreenLabel), screen, textStyle(kFontSize, kText.withOpacity(0.85)), VerticalAlign::Center);
  canvas.drawBox(screen, BoxStyle{kTransparent, radius, kBorderWidth, kScreenBorder});

  if (view_.ledEnabled) {
    const Rect led = toWindow(view_.led);
    const double ledRadius = view_.ledShape == shared::SkinLedShape::Circle ? std::min(led.width, led.height) / 2.0 : std::min(led.width, led.height) * kSquareLedRounding;
    const Color lit = Color{powered_ ? view_.ledOnColor : view_.ledOffColor};
    if (powered_) canvas.drawBox(led.outset(Insets::all(4)), BoxStyle{lit.withOpacity(0.3), ledRadius + 4, 0, kTransparent});
    canvas.drawBox(led, BoxStyle{lit, ledRadius, 0, kTransparent});
    // 灯很小时再画一圈白环，方便找到
    const double ringWidth = std::max(led.width, kLedRingMinimum);
    const double ringHeight = std::max(led.height, kLedRingMinimum);
    const Rect ring{led.x + led.width / 2.0 - ringWidth / 2.0, led.y + led.height / 2.0 - ringHeight / 2.0, ringWidth, ringHeight};
    canvas.drawBox(ring, BoxStyle{kTransparent, view_.ledShape == shared::SkinLedShape::Circle ? ringHeight / 2.0 : 3.0, 1, kRing});
  }
  if (!editable()) return;
  drawHandle(canvas, screen.x, screen.y);
  drawHandle(canvas, screen.right(), screen.y);
  drawHandle(canvas, screen.x, screen.bottom());
  drawHandle(canvas, screen.right(), screen.bottom());
  if (view_.ledEnabled) {
    const Rect led = toWindow(view_.led);
    if (led.width > 3.0 * kHandleSize && led.height > 3.0 * kHandleSize) drawHandle(canvas, led.right(), led.bottom());
  }
}

bool SkinPreview::onMouseDown(const MouseEvent& event) {
  if (event.button != MouseButton::Left) return false;
  const contracts::SkinHit hit = hitAt(event.position);
  if (hit.target == contracts::SkinTarget::None) return false;
  const Point point = toImage(event.position);
  model_.beginDrag(hit, point.x, point.y);
  dragging_ = true;
  if (host() != nullptr) host()->captureMouse(this);
  return true;
}

bool SkinPreview::onMouseMove(const MouseEvent& event) {
  lastPosition_ = event.position;
  if (!dragging_) return false;
  const Point point = toImage(event.position);
  model_.dragTo(point.x, point.y);
  return true;
}

bool SkinPreview::onMouseUp(const MouseEvent& event) {
  if (!dragging_) return false;
  dragging_ = false;
  if (host() != nullptr) host()->releaseMouse(this);
  const Point point = toImage(event.position);
  model_.dragTo(point.x, point.y);
  model_.endDrag();
  return true;
}

}  // namespace ember::win32::ui
