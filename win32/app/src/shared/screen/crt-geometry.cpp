/*
 * ------------------------------------------------------------------------
 * 名称：crt-geometry.cpp
 * 说明：显像管（曲面）效果的几何计算的实现（竖直轴的圆柱面）。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-08
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "shared/screen/crt-geometry.hpp"

#include <algorithm>
#include <cmath>

namespace ember::win32::shared {

namespace {

/** 观看距离与曲率半径（以显示器的宽为单位），与着色器里的常量一致。 */
constexpr double kDistance = 3.0;
constexpr double kRadius = 3.5;

struct Vec2 {
  double x;
  double y;
};

/** 圆柱面上的图像坐标（横向是弧长、纵向是高度）正推到显示器平面上的点。 */
Vec2 forward(Vec2 uv) {
  const double angle = uv.x / kRadius;
  const double depth = kRadius * (1.0 - std::cos(angle));
  const double factor = kDistance / (kDistance + depth);
  return Vec2{kRadius * std::sin(angle) * factor, uv.y * factor};
}

}  // namespace

CrtStretch crtStretchFor(double aspectX, double aspectY, bool showAll) {
  const Vec2 aspect{aspectX, aspectY};
  const Vec2 center{0.0, 0.0};
  const Vec2 half{0.5 * aspect.x, 0.5 * aspect.y};
  const Vec2 low{forward(Vec2{-half.x, center.y}).x / aspect.x, forward(Vec2{center.x, -half.y}).y / aspect.y};
  const Vec2 high{forward(Vec2{half.x, center.y}).x / aspect.x, forward(Vec2{center.x, half.y}).y / aspect.y};
  // 默认取较小的缩放：左右正好铺满画面框，上下超出的一小条裁掉，不留黑边；
  // showAll 取较大的缩放：整幅画面都在画面框里，左右留一小条黑
  const double spanX = high.x - low.x;
  const double spanY = high.y - low.y;
  return CrtStretch{(high.x + low.x) * aspect.x * 0.5, (high.y + low.y) * aspect.y * 0.5, showAll ? std::max(spanX, spanY) : std::min(spanX, spanY)};
}

}  // namespace ember::win32::shared
