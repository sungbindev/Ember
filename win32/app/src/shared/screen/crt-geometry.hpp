/*
 * ------------------------------------------------------------------------
 * 名称：crt-geometry.hpp
 * 说明：显像管（曲面）效果的几何计算：竖直轴的圆柱面（只横向弯）在给定的显示宽高比下，
 *       把整个弧面刚好放进画面框所需要的缩放与偏移。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-08
 * 备注：与 platform/display/screen.hlsl 里 crtMain 用的曲面参数一致（观看距离 3.0、
 *       横向曲率半径 3.5）；
 *       只在画面框的宽高比变化时算一次，结果经常量传给着色器；纯计算，不依赖 Windows。
 * ------------------------------------------------------------------------
 */

#pragma once

namespace ember::win32::shared {

/** 把弧面放进画面框的缩放：偏移（x、y，单位是画面框的宽）与倍数。 */
struct CrtStretch {
  double x{0.0};
  double y{0.0};
  double scale{1.0};
};

/**
 * 算出弧形屏幕放进画面框所需的缩放与偏移。
 * @param aspectX 画面框的显示宽度（比例，通常取 1）。
 * @param aspectY 画面框的显示高度（与 aspectX 同一个比例，如 0.75 表示 4:3）。
 * @param showAll 为真时整幅画面都要看得见（有电视皮肤时用，四边允许留一小条黑）；
 *        为假时填满画面框，上下多出的一小条裁掉。
 */
[[nodiscard]] CrtStretch crtStretchFor(double aspectX, double aspectY, bool showAll = false);

}  // namespace ember::win32::shared
