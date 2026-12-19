/*
 * ------------------------------------------------------------------------
 * 名称：skin-rules.cpp
 * 说明：电视皮肤编辑的纯规则的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-13
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "logic/skins/skin-rules.hpp"

#include <algorithm>
#include <cmath>

namespace ember::win32::logic {

using contracts::SkinGrip;
using contracts::SkinHit;
using contracts::SkinTarget;

namespace {

/** 指示灯在预览图上的矩形（图宽图高的比例）。 */
struct Box {
  double left{0};
  double top{0};
  double right{0};
  double bottom{0};
};

double imageRatio(int imageWidth, int imageHeight) { return imageWidth > 0 && imageHeight > 0 ? static_cast<double>(imageWidth) / static_cast<double>(imageHeight) : 1.0; }

Box ledBox(const shared::SkinLed& led, int imageWidth, int imageHeight) {
  const contracts::SkinPreviewRect rect = ledPreviewRect(led, imageWidth, imageHeight);
  return Box{rect.x, rect.y, rect.x + rect.width, rect.y + rect.height};
}

bool near(double x, double y, double cornerX, double cornerY, double toleranceX, double toleranceY) { return std::abs(x - cornerX) <= toleranceX && std::abs(y - cornerY) <= toleranceY; }

/** 抓住屏幕区域四个角之一时，对角（不动的那个角）的位置与伸展方向。 */
struct ScreenAnchor {
  double x;
  double y;
  double directionX;
  double directionY;
};

ScreenAnchor screenAnchor(const shared::SkinRect& rect, SkinGrip grip) {
  const bool right = grip == SkinGrip::TopRight || grip == SkinGrip::BottomRight;
  const bool bottom = grip == SkinGrip::BottomLeft || grip == SkinGrip::BottomRight;
  return ScreenAnchor{right ? rect.x : rect.right(), bottom ? rect.y : rect.bottom(), right ? 1.0 : -1.0, bottom ? 1.0 : -1.0};
}

shared::SkinConfig dragScreen(const SkinDragState& drag, double x, double y, int imageWidth, int imageHeight, bool lockRatio) {
  shared::SkinConfig config = drag.original;
  const shared::SkinRect& original = drag.original.screen;
  if (drag.hit.grip == SkinGrip::Move) {
    config.screen.x = std::clamp(original.x + (x - drag.startX), 0.0, 1.0 - original.width);
    config.screen.y = std::clamp(original.y + (y - drag.startY), 0.0, 1.0 - original.height);
    return config;
  }
  const ScreenAnchor anchor = screenAnchor(original, drag.hit.grip);
  double width = std::max(shared::kSkinMinScreenExtent, (x - anchor.x) * anchor.directionX);
  double height = std::max(shared::kSkinMinScreenExtent, (y - anchor.y) * anchor.directionY);
  const double availableWidth = anchor.directionX > 0 ? 1.0 - anchor.x : anchor.x;
  const double availableHeight = anchor.directionY > 0 ? 1.0 - anchor.y : anchor.y;
  if (lockRatio) {
    const double heightPerWidth = shared::skinScreenHeightFor(1.0, imageWidth, imageHeight);
    width = std::min({std::max(width, height / heightPerWidth), availableWidth, availableHeight / heightPerWidth});
    height = width * heightPerWidth;
  } else {
    width = std::min(width, availableWidth);
    height = std::min(height, availableHeight);
  }
  config.screen.width = width;
  config.screen.height = height;
  config.screen.x = anchor.directionX > 0 ? anchor.x : anchor.x - width;
  config.screen.y = anchor.directionY > 0 ? anchor.y : anchor.y - height;
  return config;
}

shared::SkinConfig dragLed(const SkinDragState& drag, double x, double y, int imageWidth, int imageHeight) {
  shared::SkinConfig config = drag.original;
  const shared::SkinLed& original = drag.original.led;
  if (drag.hit.grip == SkinGrip::Move) {
    config.led.centerX = original.centerX + (x - drag.startX);
    config.led.centerY = original.centerY + (y - drag.startY);
    return config;
  }
  // 抓右下角缩放：左上角不动；宽高都相对图宽，纵向在预览图上的比例要乘图宽除以图高
  const Box box = ledBox(original, imageWidth, imageHeight);
  const double ratio = imageRatio(imageWidth, imageHeight);
  double width = std::clamp(x - box.left, shared::kSkinMinLedExtent, shared::kSkinMaxLedExtent);
  double height = std::clamp((y - box.top) / ratio, shared::kSkinMinLedExtent, shared::kSkinMaxLedExtent);
  if (original.shape == shared::SkinLedShape::Circle) width = height = std::max(width, height);
  config.led.width = width;
  config.led.height = height;
  config.led.centerX = box.left + width / 2.0;
  config.led.centerY = box.top + height * ratio / 2.0;
  return config;
}

}  // namespace

contracts::SkinPreviewRect ledPreviewRect(const shared::SkinLed& led, int imageWidth, int imageHeight) {
  // 指示灯的高度相对图宽，换成相对图高要乘图宽除以图高
  const double height = led.height * imageRatio(imageWidth, imageHeight);
  return contracts::SkinPreviewRect{led.centerX - led.width / 2.0, led.centerY - height / 2.0, led.width, height};
}

SkinHit hitTestSkin(const shared::SkinConfig& config, int imageWidth, int imageHeight, double x, double y, double tolerance) {
  const double ratio = imageRatio(imageWidth, imageHeight);
  // 横纵方向上同样多的设备像素：纵向的容差要乘图宽除以图高
  const double toleranceX = tolerance;
  const double toleranceY = tolerance * ratio;
  if (config.led.enabled) {
    const Box box = ledBox(config.led, imageWidth, imageHeight);
    const double width = box.right - box.left;
    const double height = box.bottom - box.top;
    // 灯够大时右下角可以抓来缩放，太小时整个都是“移动”
    if (width > 3.0 * toleranceX && height > 3.0 * toleranceY && near(x, y, box.right, box.bottom, toleranceX, toleranceY)) return SkinHit{SkinTarget::Led, SkinGrip::BottomRight};
    const double centerX = (box.left + box.right) / 2.0;
    const double centerY = (box.top + box.bottom) / 2.0;
    if (std::abs(x - centerX) <= std::max(width / 2.0, toleranceX) && std::abs(y - centerY) <= std::max(height / 2.0, toleranceY)) return SkinHit{SkinTarget::Led, SkinGrip::Move};
  }
  const shared::SkinRect& screen = config.screen;
  if (near(x, y, screen.x, screen.y, toleranceX, toleranceY)) return SkinHit{SkinTarget::Screen, SkinGrip::TopLeft};
  if (near(x, y, screen.right(), screen.y, toleranceX, toleranceY)) return SkinHit{SkinTarget::Screen, SkinGrip::TopRight};
  if (near(x, y, screen.x, screen.bottom(), toleranceX, toleranceY)) return SkinHit{SkinTarget::Screen, SkinGrip::BottomLeft};
  if (near(x, y, screen.right(), screen.bottom(), toleranceX, toleranceY)) return SkinHit{SkinTarget::Screen, SkinGrip::BottomRight};
  if (x >= screen.x && x <= screen.right() && y >= screen.y && y <= screen.bottom()) return SkinHit{SkinTarget::Screen, SkinGrip::Move};
  return SkinHit{};
}

shared::SkinConfig dragSkin(const SkinDragState& drag, double x, double y, int imageWidth, int imageHeight, bool lockRatio) {
  shared::SkinConfig config;
  switch (drag.hit.target) {
    case SkinTarget::Screen: config = dragScreen(drag, x, y, imageWidth, imageHeight, lockRatio); break;
    case SkinTarget::Led: config = dragLed(drag, x, y, imageWidth, imageHeight); break;
    case SkinTarget::None: return drag.original;
  }
  shared::sanitizeSkinConfig(config);
  return config;
}

shared::SkinConfig lockScreenRatio(const shared::SkinConfig& config, int imageWidth, int imageHeight) {
  shared::SkinConfig result = config;
  const double heightPerWidth = shared::skinScreenHeightFor(1.0, imageWidth, imageHeight);
  double width = result.screen.width;
  // 高度放不下时缩小宽度，下边界不出图
  width = std::min(width, (1.0 - result.screen.y) / heightPerWidth);
  result.screen.width = width;
  result.screen.height = width * heightPerWidth;
  shared::sanitizeSkinConfig(result);
  return result;
}

bool isScreenRatioLocked(const shared::SkinConfig& config, int imageWidth, int imageHeight) {
  const double expected = shared::skinScreenHeightFor(config.screen.width, imageWidth, imageHeight);
  return config.screen.height > 0 && std::abs(expected - config.screen.height) / config.screen.height <= 0.02;
}

int roundnessToSlider(double roundness) { return std::clamp(static_cast<int>(std::lround(roundness / kSkinMaxRoundness * contracts::kSkinSliderMax)), contracts::kSkinSliderMin, contracts::kSkinSliderMax); }

double sliderToRoundness(int value) { return std::clamp(value, contracts::kSkinSliderMin, contracts::kSkinSliderMax) / static_cast<double>(contracts::kSkinSliderMax) * kSkinMaxRoundness; }

int ledExtentToSlider(double extent) {
  const double fraction = (extent - shared::kSkinMinLedExtent) / (kSkinMaxLedSliderExtent - shared::kSkinMinLedExtent);
  return std::clamp(static_cast<int>(std::lround(fraction * contracts::kSkinSliderMax)), contracts::kSkinSliderMin, contracts::kSkinSliderMax);
}

double sliderToLedExtent(int value) {
  const double fraction = std::clamp(value, contracts::kSkinSliderMin, contracts::kSkinSliderMax) / static_cast<double>(contracts::kSkinSliderMax);
  return shared::kSkinMinLedExtent + fraction * (kSkinMaxLedSliderExtent - shared::kSkinMinLedExtent);
}

std::uint32_t toArgb(const shared::SkinRgb& color, double alpha) {
  const auto channel = [](double value) { return static_cast<std::uint32_t>(std::clamp(std::lround(value * 255.0), 0L, 255L)); };
  return (channel(alpha) << 24) | (channel(color.r) << 16) | (channel(color.g) << 8) | channel(color.b);
}

}  // namespace ember::win32::logic
