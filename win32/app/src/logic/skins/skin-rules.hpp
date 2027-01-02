/*
 * ------------------------------------------------------------------------
 * 名称：skin-rules.hpp
 * 说明：电视皮肤编辑的纯规则：预览图上点中了屏幕区域还是指示灯的哪个位置、
 *       拖动时屏幕区域、四边弯曲与指示灯怎么变（含保持 4:3 与不出图）、
 *       滑块与实际取值的换算、预览用的颜色。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-20
 * 备注：位置都用相对图宽、图高的比例；指示灯的宽高相对图宽，
 *       所以换算成预览矩形时高度要乘图宽除以图高；不含任何界面或系统类型。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>

#include "contracts/skins/skin-manager-model.hpp"
#include "shared/skin/skin-config.hpp"

namespace ember::win32::logic {

/** 屏幕圆角滑块 100 对应的圆角（相对屏幕短边）。 */
inline constexpr double kSkinMaxRoundness = 0.25;
/** 受光扩散滑块 0 对应的范围（相对屏幕短边）。 */
inline constexpr double kSkinMinBezelLightSpread = 0.01;
/** 指示灯大小滑块 100 对应的边长（相对图宽）。 */
inline constexpr double kSkinMaxLedSliderExtent = 0.06;

/** 开始拖动时的快照：拖动的是什么、从哪里开始、开始前的配置。 */
struct SkinDragState {
  contracts::SkinHit hit;
  double startX{0};
  double startY{0};
  shared::SkinConfig original;
};

/**
 * 点中了什么：先看指示灯（它小，并且可能压在屏幕区域上），再看屏幕区域的四个角与内部。
 * @param tolerance 抓角的容差，相对图宽。
 */
[[nodiscard]] contracts::SkinHit hitTestSkin(const shared::SkinConfig& config, int imageWidth, int imageHeight, double x, double y, double tolerance);

/**
 * 拖到 (x, y) 之后的配置（已修正取值）：整体移动时大小不变、不出图；
 * 抓角缩放时对角不动，屏幕区域在 lockRatio 时保持 4:3、指示灯是圆形时保持正圆。
 */
[[nodiscard]] shared::SkinConfig dragSkin(const SkinDragState& drag, double x, double y, int imageWidth, int imageHeight, bool lockRatio);

/** 把屏幕区域调成 4:3（宽度不变，放不下时缩小宽度）。 */
[[nodiscard]] shared::SkinConfig lockScreenRatio(const shared::SkinConfig& config, int imageWidth, int imageHeight);

/** 屏幕区域的宽高比是否已经是 4:3（容许 2% 的误差）。 */
[[nodiscard]] bool isScreenRatioLocked(const shared::SkinConfig& config, int imageWidth, int imageHeight);

/** 屏幕圆角与滑块值（0 到 100）互相换算。 */
[[nodiscard]] int roundnessToSlider(double roundness);
[[nodiscard]] double sliderToRoundness(int value);
/** 屏幕边弯曲与滑块值（-100 到 100）互相换算。 */
[[nodiscard]] int bendToSlider(double bend);
[[nodiscard]] double sliderToBend(int value);
/** 机壳受光强度、扩散范围与滑块值（0 到 100）互相换算。 */
[[nodiscard]] int bezelLightStrengthToSlider(double strength);
[[nodiscard]] double sliderToBezelLightStrength(int value);
[[nodiscard]] int bezelLightSpreadToSlider(double spread);
[[nodiscard]] double sliderToBezelLightSpread(int value);

/** 指示灯边长（相对图宽）与滑块值（0 到 100）互相换算。 */
[[nodiscard]] int ledExtentToSlider(double extent);
[[nodiscard]] double sliderToLedExtent(int value);

/** 指示灯在预览图上的矩形（相对图宽与图高）。 */
[[nodiscard]] contracts::SkinPreviewRect ledPreviewRect(const shared::SkinLed& led, int imageWidth, int imageHeight);

/** 颜色转成 0xAARRGGBB。 */
[[nodiscard]] std::uint32_t toArgb(const shared::SkinRgb& color, double alpha);

}  // namespace ember::win32::logic
