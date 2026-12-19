/*
 * ------------------------------------------------------------------------
 * 名称：screen-layout.hpp
 * 说明：画面区域的版面计算：画面比例与缩放方式的取值，以及在画布里按比例居中放置画面的矩形。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-19
 * 备注：单位是设备像素；矩形的原点在画布左上角（Direct3D 视口的约定），
 *       位置与网页版（原点在左下角）一一对应。画面比例 4:3 表示整帧的显示宽高比为 4:3，8:7 表示像素宽高比为 8:7；
 *       整数倍按垂直方向取整数倍（画面高度是帧高度的整数倍），水平方向随比例而定。画面只影响显示，不影响模拟。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <array>

namespace ember::win32::shared {

/** 画面比例：4:3 为整帧的显示宽高比，8:7 为像素宽高比。 */
enum class ScreenAspect { Ratio4x3, Ratio8x7 };

/** 缩放方式：适应窗口（尽量放大）、整数倍（放不下时取最大的整数倍）或拉伸铺满（不保持比例，只在全屏时由外壳使用，首选项里没有这一项）。 */
enum class ScreenScaling { Fit, Integer, Stretch };

/** 画面效果：平滑（适应窗口时用双线性插值，边缘柔和）或像素（始终最近邻采样，保持像素颗粒分明）；整数倍缩放时两者都是像素。 */
enum class ScreenFilter { Smooth, Pixel };

/**
 * 画面色彩：彩色（原样显示）、绿屏（只保留亮度，
 * 按绿色荧光屏的明暗显示）或黑白（只保留亮度，按黑白电视的明暗显示）；
 * 只影响显示，截图与调试事件里的帧仍是真实的彩色。
 */
enum class ScreenColor { Color, Green, Gray };

/**
 * 电视效果：关、扫描线（柔和、标准）、NTSC 电视（线较粗、
 * 横向略晕开、带荧光点）、PAL 电视（线较细、横向清晰、带荧光点），
 * 以及显像管（曲面、平面：弧形屏幕、圆角、荧光点与扫描线；
 * 曲面只在支持 Direct3D 10 的设备上有，否则退回标准扫描线）；
 * 只影响显示，截图与调试事件里的帧不变。
 */
enum class TvEffect { Off, ScanlinesSoft, Scanlines, Ntsc, Pal, Crt, CrtFlat };

/** 电视效果的全部取值，按菜单里的顺序。 */
inline constexpr std::array<TvEffect, 7> kTvEffects = {TvEffect::Off, TvEffect::ScanlinesSoft, TvEffect::Scanlines, TvEffect::Ntsc, TvEffect::Pal, TvEffect::Crt, TvEffect::CrtFlat};

/** 电视效果在界面状态文件里的名字。 */
inline constexpr const char* tvEffectName(TvEffect effect) {
  switch (effect) {
    case TvEffect::Off: return "off";
    case TvEffect::ScanlinesSoft: return "scanlineSoft";
    case TvEffect::Scanlines: return "scanline";
    case TvEffect::Ntsc: return "ntsc";
    case TvEffect::Pal: return "pal";
    case TvEffect::Crt: return "crt";
    case TvEffect::CrtFlat: return "crtFlat";
  }
  return "off";
}

/** 默认的画面比例：像素宽高比 8:7，画面不变形。 */
inline constexpr ScreenAspect kDefaultScreenAspect = ScreenAspect::Ratio8x7;

/** 默认的缩放方式。 */
inline constexpr ScreenScaling kDefaultScreenScaling = ScreenScaling::Fit;

/** 默认的画面效果。 */
inline constexpr ScreenFilter kDefaultScreenFilter = ScreenFilter::Pixel;

/** 默认的画面色彩。 */
inline constexpr ScreenColor kDefaultScreenColor = ScreenColor::Color;

/** 默认的电视效果：关。 */
inline constexpr TvEffect kDefaultTvEffect = TvEffect::Off;

/** 标准帧（FC 的整帧）的尺寸：画面框的显示比例按它算，不随当前这一帧的实际尺寸变化。 */
inline constexpr int kNominalFrameWidth = 256;
inline constexpr int kNominalFrameHeight = 240;

/** “显示全部 240 行”关闭时，画面上下各裁掉的行数。 */
inline constexpr int kCroppedLines = 8;

/** 画面在画布里的矩形，原点在左上角，单位是设备像素。 */
struct ScreenRect {
  int x{0};
  int y{0};
  int width{0};
  int height{0};

  [[nodiscard]] bool operator==(const ScreenRect& other) const = default;
};

/** “显示全部 240 行”对应的上下裁剪行数。 */
[[nodiscard]] int cropLinesFor(bool showAllLines);

/** 画面的尺寸（设备像素）。 */
struct ScreenSize {
  int width{0};
  int height{0};
};

/**
 * 画面按整数倍显示时的大小：高度是帧高度（减去上下裁剪的行）
 * 的 multiple 倍，宽度按画面比例算，与“整数倍”缩放的画面一致；
 * 再加上四周等宽的玻璃边（见 kGlassMargin），
 * 这样的大小是画面框（含玻璃边）的大小，里面的画面刚好是整数倍。
 * @param aspect 画面比例。
 * @param cropLines 上下各裁掉的行数。
 * @param multiple 倍数，不小于 1。
 */
[[nodiscard]] ScreenSize nominalScreenSize(ScreenAspect aspect, int cropLines, int multiple);

/**
 * 没有圆角的画面四周固定留的细边（显像管玻璃的厚度），占画面短边的比例；
 * 四边的像素数相同。
 */
inline constexpr double kGlassMargin = 0.015;

/**
 * 画面的四个角正好落在圆弧上时，角离两边各是半径的这么多倍（1 - √2/2 ≈ 0.293）。
 */
inline constexpr double kCornerClearance = 0.293;

/**
 * 画面四周留出的边宽（像素，四边相同）：取固定细边与“躲开圆角所需”中较大的一个，
 * 所以圆角越大边越宽，画面的四个角不会被圆角切掉。
 * @param shorterSide 画面（含边）较短一边的像素数。
 * @param cornerRadius 圆角半径（像素），没有圆角时为 0。
 */
[[nodiscard]] double glassInset(double shorterSide, double cornerRadius);

/**
 * 画面框（含玻璃边）里放画面的画布：四边各缩进同样多的像素
 * （框短边的 kGlassMargin/(1+2×kGlassMargin)，向下取整），
 * 所以 nominalScreenSize 算出的框里画布不小于整数倍的画面。原点在框的左上角。
 */
[[nodiscard]] ScreenRect glassCanvas(int boxWidth, int boxHeight);

/** 没有皮肤时画面框（含玻璃边）的宽高比，画面比例与裁剪行数相同。 */
[[nodiscard]] double nominalBoxRatio(ScreenAspect aspect, int cropLines);

/**
 * 同 nominalScreenSize，但宽高比由调用方给出：有电视皮肤时整张皮肤图当作“画面”，
 * 高度仍是帧高度（减去上下裁剪的行）的 multiple 倍，宽度按皮肤图的宽高比算，所以窗口里没有黑边。
 * @param ratio 宽除以高，必须大于 0。
 */
[[nodiscard]] ScreenSize nominalScreenSizeForRatio(double ratio, int cropLines, int multiple);

/** 画面的显示宽高比（宽除以高）。 */
[[nodiscard]] double displayAspectRatio(ScreenAspect aspect, double frameWidth, double frameHeight);

/** 标准帧在指定画面比例下的显示宽高比；cropLines 是上下各裁掉的行数。 */
[[nodiscard]] double nominalScreenRatio(ScreenAspect aspect, int cropLines = 0);

/**
 * 计算画面在画布里的矩形：按显示比例居中，周围留给黑底。
 * @param canvasWidth 画布宽度（设备像素）。
 * @param canvasHeight 画布高度。
 * @param frameWidth 帧宽度（像素）。
 * @param frameHeight 帧高度（像素）。
 * @param aspect 画面比例。
 * @param scaling 缩放方式；整数倍连一倍都放不下时退回适应窗口。
 * @returns 矩形；画布或帧的尺寸无效时宽高为 0。
 */
[[nodiscard]] ScreenRect computeScreenRect(double canvasWidth, double canvasHeight, double frameWidth, double frameHeight, ScreenAspect aspect, ScreenScaling scaling);

}  // namespace ember::win32::shared
