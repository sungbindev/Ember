/*
 * ------------------------------------------------------------------------
 * 名称：screen-layout.cpp
 * 说明：画面版面计算的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-19
 * 备注：取整的方式与网页版一致：Math.round 对正数是四舍五入（0.5 向上）。
 * ------------------------------------------------------------------------
 */

#include "shared/screen/screen-layout.hpp"

#include <algorithm>
#include <cmath>

namespace ember::win32::shared {

namespace {

/** 像素宽高比 8:7 的宽与高。 */
constexpr double kPixelAspectWidth = 8;
constexpr double kPixelAspectHeight = 7;
/** 整数倍缩放判断“放得下几倍”时允许的误差（倍数的小数部分）。 */
constexpr double kIntegerTolerance = 0.02;

/** 同 JavaScript 的 Math.round：四舍五入，0.5 向上。 */
double roundHalfUp(double value) { return std::floor(value + 0.5); }

/** 把宽高限制在画布内并居中；居中的偏移与网页版（原点在左下角）取整后的位置相同。 */
ScreenRect centered(double canvasWidth, double canvasHeight, double width, double height) {
  const double fittedWidth = std::max(0.0, std::min(canvasWidth, roundHalfUp(width)));
  const double fittedHeight = std::max(0.0, std::min(canvasHeight, roundHalfUp(height)));
  const double x = std::floor((canvasWidth - fittedWidth) / 2);
  const double bottom = std::floor((canvasHeight - fittedHeight) / 2);
  return ScreenRect{static_cast<int>(x), static_cast<int>(canvasHeight - (bottom + fittedHeight)), static_cast<int>(fittedWidth), static_cast<int>(fittedHeight)};
}

}  // namespace

int cropLinesFor(bool showAllLines) { return showAllLines ? 0 : kCroppedLines; }

double displayAspectRatio(ScreenAspect aspect, double frameWidth, double frameHeight) {
  if (aspect == ScreenAspect::Ratio4x3) return 4.0 / 3.0;
  return (frameWidth * kPixelAspectWidth) / kPixelAspectHeight / frameHeight;
}

double nominalScreenRatio(ScreenAspect aspect, int cropLines) { return displayAspectRatio(aspect, kNominalFrameWidth, kNominalFrameHeight - cropLines * 2); }

ScreenSize nominalScreenSize(ScreenAspect aspect, int cropLines, int multiple) {
  const ScreenSize picture = nominalScreenSizeForRatio(nominalScreenRatio(aspect, cropLines), cropLines, multiple);
  // 向上取整，这样框里的画布（glassCanvas，向下取整缩进）不会小于画面
  const int inset = static_cast<int>(std::ceil(glassInset(picture.height, 0.0) - 1e-9));
  return ScreenSize{picture.width + 2 * inset, picture.height + 2 * inset};
}

double glassInset(double shorterSide, double cornerRadius) { return std::max(kGlassMargin * shorterSide, kCornerClearance * cornerRadius); }

ScreenRect glassCanvas(int boxWidth, int boxHeight) {
  if (boxWidth <= 0 || boxHeight <= 0) return ScreenRect{};
  const double shorter = std::min(boxWidth, boxHeight);
  const int inset = static_cast<int>(std::floor(glassInset(shorter, 0.0) / (1.0 + 2.0 * kGlassMargin) + 1e-9));
  return ScreenRect{inset, inset, boxWidth - 2 * inset, boxHeight - 2 * inset};
}

double nominalBoxRatio(ScreenAspect aspect, int cropLines) { return (nominalScreenRatio(aspect, cropLines) + 2.0 * kGlassMargin) / (1.0 + 2.0 * kGlassMargin); }

ScreenSize nominalScreenSizeForRatio(double ratio, int cropLines, int multiple) {
  const int height = (kNominalFrameHeight - cropLines * 2) * std::max(1, multiple);
  return ScreenSize{static_cast<int>(roundHalfUp(height * ratio)), height};
}

ScreenRect computeScreenRect(double canvasWidth, double canvasHeight, double frameWidth, double frameHeight, ScreenAspect aspect, ScreenScaling scaling) {
  if (!(canvasWidth > 0 && canvasHeight > 0 && frameWidth > 0 && frameHeight > 0)) return ScreenRect{};
  if (scaling == ScreenScaling::Stretch) return ScreenRect{0, 0, static_cast<int>(canvasWidth), static_cast<int>(canvasHeight)};
  const double ratio = displayAspectRatio(aspect, frameWidth, frameHeight);
  if (scaling == ScreenScaling::Integer) {
    // 画布差一两个像素也算到这一倍（窗口大小与玻璃边的取整会差几个像素）
    const double multiple = std::floor(std::min(canvasHeight / frameHeight, canvasWidth / (frameHeight * ratio)) + kIntegerTolerance);
    if (multiple >= 1) return centered(canvasWidth, canvasHeight, frameHeight * multiple * ratio, frameHeight * multiple);
  }
  if (canvasWidth / canvasHeight >= ratio) return centered(canvasWidth, canvasHeight, canvasHeight * ratio, canvasHeight);
  return centered(canvasWidth, canvasHeight, canvasWidth, canvasWidth / ratio);
}

}  // namespace ember::win32::shared
