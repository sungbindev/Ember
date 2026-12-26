/*
 * ------------------------------------------------------------------------
 * 名称：skin-preview.cpp
 * 说明：电视皮肤预览与摆放控件的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-20
 * 备注：颜色是固定的（与被模拟的画面一样不随主题变化）：
 *       暗底、绿色的屏幕方框与白色的把手，保证在任何图片上都看得清。
 * ------------------------------------------------------------------------
 */

#include "ui/skins/skin-preview.hpp"

#include <algorithm>
#include <array>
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

shared::SkinConfig geometryFrom(const contracts::SkinManagerView& view) {
  shared::SkinConfig config;
  config.screen = shared::SkinRect{view.screen.x, view.screen.y, view.screen.width, view.screen.height};
  config.screenRadius = view.screenRadius;
  config.screenBendX = view.screenBendX;
  config.screenBendY = view.screenBendY;
  config.bezelLightStrength = view.bezelLightStrength;
  config.bezelLightSpread = view.bezelLightSpread;
  return config;
}

std::uint32_t sampleBitmap(const contracts::SkinPreviewBitmap& bitmap, double x, double y) {
  if (bitmap.width <= 0 || bitmap.height <= 0 || bitmap.pixels.empty()) return 0xFF000000u;
  const int column = std::clamp(static_cast<int>(std::floor(x)), 0, bitmap.width - 1);
  const int row = std::clamp(static_cast<int>(std::floor(y)), 0, bitmap.height - 1);
  return bitmap.pixels[static_cast<std::size_t>(row) * bitmap.width + column];
}

std::uint32_t sampleVideo(const contracts::SkinPreviewBitmap& frame, const shared::SkinConfig& config, int width, int height,
                          const shared::ScreenRect& video, double x, double y) {
  if (video.width <= 0 || video.height <= 0) return 0xFF000000u;
  const shared::SkinTextureUv uv = shared::skinPictureTextureUv(config, width, height, x, y);
  const double frameX = uv.u * frame.width - 0.5;
  const double frameY = uv.v * frame.height - 0.5;
  const int left = static_cast<int>(std::floor(frameX));
  const int top = static_cast<int>(std::floor(frameY));
  const double fractionX = frameX - left;
  const double fractionY = frameY - top;
  const std::uint32_t topLeft = sampleBitmap(frame, left, top);
  const std::uint32_t topRight = sampleBitmap(frame, left + 1, top);
  const std::uint32_t bottomLeft = sampleBitmap(frame, left, top + 1);
  const std::uint32_t bottomRight = sampleBitmap(frame, left + 1, top + 1);
  std::uint32_t pixel = 0xFF000000u;
  for (int shift = 0; shift <= 16; shift += 8) {
    const double upper = ((topLeft >> shift) & 0xFF) * (1.0 - fractionX) + ((topRight >> shift) & 0xFF) * fractionX;
    const double lower = ((bottomLeft >> shift) & 0xFF) * (1.0 - fractionX) + ((bottomRight >> shift) & 0xFF) * fractionX;
    const double value = upper * (1.0 - fractionY) + lower * fractionY;
    pixel |= static_cast<std::uint32_t>(std::clamp(static_cast<int>(std::lround(value)), 0, 255)) << shift;
  }
  return pixel;
}

std::array<double, 3> channels(std::uint32_t pixel) {
  return {static_cast<double>((pixel >> 16) & 0xFF), static_cast<double>((pixel >> 8) & 0xFF), static_cast<double>(pixel & 0xFF)};
}

std::array<double, 3> lightAt(const contracts::SkinPreviewBitmap& frame, const shared::SkinConfig& config, int width, int height,
                              const shared::ScreenRect& video, double x, double y) {
  return channels(sampleVideo(frame, config, width, height, video, x, y));
}

bool inside(const shared::ScreenRect& rect, double x, double y) {
  return x >= rect.x && x < rect.x + rect.width && y >= rect.y && y < rect.y + rect.height;
}

/** 按主窗口的几何规则合成预览，位图保持不透明。 */
contracts::SkinPreviewBitmap composePreview(const contracts::SkinManagerView& view, const contracts::SkinPreviewBitmap& source,
                                            const std::shared_ptr<const contracts::SkinPreviewBitmap>& frame) {
  contracts::SkinPreviewBitmap result = source;
  const shared::SkinConfig config = geometryFrom(view);
  const shared::ScreenRect screen = shared::skinScreenPixels(config, source.width, source.height);
  const shared::ScreenRect video = shared::skinPicturePixels(config, source.width, source.height);
  const double inset = shared::skinGlassInsetPixels(config, source.width, source.height);
  const double spread = config.bezelLightSpread * std::min(screen.width, screen.height);
  const bool hasFrame = frame && frame->width > 0 && frame->height > 0 && !frame->pixels.empty();
  const bool curved = config.screenRadius > 0 || config.screenBendX != 0 || config.screenBendY != 0;
  for (int y = 0; y < source.height; ++y) {
    for (int x = 0; x < source.width; ++x) {
      const std::size_t index = static_cast<std::size_t>(y) * source.width + x;
      const double pixelX = x + 0.5;
      const double pixelY = y + 0.5;
      const double distance = shared::skinScreenSignedDistance(config, source.width, source.height, pixelX, pixelY);
      const auto original = channels(source.pixels[index]);
      // 主窗口先画皮肤、屏幕黑底与画面外接矩形，装饰层再叠在上面
      const bool inVideo = inside(video, pixelX, pixelY);
      const auto content = hasFrame && inVideo ? channels(sampleVideo(*frame, config, source.width, source.height, video, pixelX, pixelY)) : std::array<double, 3>{};
      const double restore = curved ? std::clamp(distance + 0.5, 0.0, 1.0) : 0.0;
      const double glass = curved ? (1.0 - restore) * std::clamp(distance + inset + 0.5, 0.0, 1.0) : 0.0;
      const auto light = hasFrame && config.bezelLightStrength > 0 ? lightAt(*frame, config, source.width, source.height, video, pixelX, pixelY) : std::array<double, 3>{};
      const double illumination = config.bezelLightStrength * std::clamp(distance * 2.0, 0.0, 1.0) * std::exp2(-std::max(distance, 0.0) * 2.0 / std::max(spread, 1.0));
      std::uint32_t pixel = 0xFF000000u;
      for (int channel = 0; channel < 3; ++channel) {
        const double backdrop = inVideo ? content[channel] : (inside(screen, pixelX, pixelY) ? 0.0 : original[channel]);
        const double shaded = original[channel] * restore + backdrop * (1.0 - restore - glass) + light[channel] * illumination;
        pixel |= static_cast<std::uint32_t>(std::clamp(static_cast<int>(std::lround(shaded)), 0, 255)) << (16 - channel * 8);
      }
      result.pixels[index] = pixel;
    }
  }
  return result;
}

/** 沿射线用共享距离函数求轮廓，保证绿线、手柄与画面裁剪使用同一条曲线。 */
std::vector<Point> curvePoints(const shared::SkinConfig& config, int width, int height, const Rect& target) {
  constexpr int kSegments = 96;
  constexpr int kSearchSteps = 18;
  constexpr double kPi = 3.14159265358979323846;
  const shared::ScreenRect screen = shared::skinScreenPixels(config, width, height);
  const double centerX = screen.x + screen.width / 2.0;
  const double centerY = screen.y + screen.height / 2.0;
  const double bendExtent = std::max(std::abs(config.screenBendX) * screen.width, std::abs(config.screenBendY) * screen.height);
  std::vector<Point> points;
  points.reserve(kSegments + 1);
  for (int segment = 0; segment <= kSegments; ++segment) {
    const double angle = -kPi / 2.0 + segment * 2.0 * kPi / kSegments;
    const double directionX = std::cos(angle);
    const double directionY = std::sin(angle);
    const double toVertical = std::abs(directionX) > 1e-9 ? screen.width / 2.0 / std::abs(directionX) : 1e9;
    const double toHorizontal = std::abs(directionY) > 1e-9 ? screen.height / 2.0 / std::abs(directionY) : 1e9;
    double inside = 0;
    double outside = std::min(toVertical, toHorizontal) + bendExtent + 1.0;
    for (int search = 0; search < kSearchSteps; ++search) {
      const double middle = (inside + outside) / 2.0;
      const double distance = shared::skinScreenSignedDistance(config, width, height, centerX + directionX * middle, centerY + directionY * middle);
      if (distance <= 0) inside = middle;
      else outside = middle;
    }
    const double radius = (inside + outside) / 2.0;
    const double x = centerX + directionX * radius;
    const double y = centerY + directionY * radius;
    points.push_back(Point{target.x + x / width * target.width, target.y + y / height * target.height});
  }
  return points;
}

void drawCurve(Canvas& canvas, const std::vector<Point>& points) {
  for (std::size_t index = 1; index < points.size(); ++index) canvas.strokeLine(points[index - 1], points[index], kBorderWidth, kScreenBorder);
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
  const auto frame = model_.liveFrame();
  if (!composed_ || composedSource_ != bitmap || composedFrame_ != frame || composedView_ != view_) {
    composed_ = std::make_shared<const contracts::SkinPreviewBitmap>(composePreview(view_, *bitmap, frame));
    composedSource_ = bitmap;
    composedFrame_ = frame;
    composedView_ = view_;
  }
  canvas.drawBitmap(composed_->pixels.data(), composed_->width, composed_->height, image);

  // 绿色轮廓与四边中点使用实际弯曲后的边界
  const Rect screen = toWindow(view_.screen);
  const double bendX = view_.screenBendX * screen.width;
  const double bendY = view_.screenBendY * screen.height;
  drawCurve(canvas, curvePoints(geometryFrom(view_), bitmap->width, bitmap->height, image));
  if (!frame || frame->width <= 0 || frame->height <= 0) canvas.drawText(tr(kScreenLabel), screen, textStyle(kFontSize, kText.withOpacity(0.85)), VerticalAlign::Center);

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
  drawHandle(canvas, screen.x + screen.width / 2.0, screen.y - bendY);
  drawHandle(canvas, screen.x + screen.width / 2.0, screen.bottom() + bendY);
  drawHandle(canvas, screen.x - bendX, screen.y + screen.height / 2.0);
  drawHandle(canvas, screen.right() + bendX, screen.y + screen.height / 2.0);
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
