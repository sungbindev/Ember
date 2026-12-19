/*
 * ------------------------------------------------------------------------
 * 名称：skin-config.hpp
 * 说明：电视皮肤的配置：一张图片，加上屏幕区域、屏幕圆角与电源指示灯的位置、形状、大小、颜色；
 *       配置与 skin.json 之间的转换、默认值、取值修正，以及按显示区域大小换算出的像素矩形。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-13
 * 备注：位置与大小都用相对皮肤图的比例保存（矩形相对图的宽高，指示灯的宽高都相对图的宽度），
 *       图片换了分辨率、被缩小后用于显示，配置都不用改；
 *       屏幕区域的内容铺满整个矩形，比例由使用者在对话框里保持 4:3；
 *       单位是设备像素的矩形用 ScreenRect。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

#include "shared/screen/screen-layout.hpp"

namespace ember::win32::shared {

/** 皮肤里的矩形：x、y、width、height 都是相对皮肤图宽高的比例（0 到 1）。 */
struct SkinRect {
  double x{0};
  double y{0};
  double width{0};
  double height{0};

  [[nodiscard]] double right() const { return x + width; }
  [[nodiscard]] double bottom() const { return y + height; }
  [[nodiscard]] bool operator==(const SkinRect& other) const = default;
};

/** 电源指示灯的形状：圆形（宽高相等）或方形（宽高可以不同）。 */
enum class SkinLedShape { Circle, Square };

/** 电源指示灯亮起时的颜色（常见的几种）。 */
enum class SkinLedColor { Green, Red, Orange, Yellow, Blue, White };

/** 可选的指示灯颜色，按对话框里的顺序。 */
inline constexpr std::array<SkinLedColor, 6> kSkinLedColors = {SkinLedColor::Green, SkinLedColor::Red, SkinLedColor::Orange, SkinLedColor::Yellow, SkinLedColor::Blue, SkinLedColor::White};

/** 指示灯颜色在 skin.json 里的名字。 */
[[nodiscard]] const char* skinLedColorName(SkinLedColor color);

/** 一个红绿蓝颜色，每个分量 0 到 1。 */
struct SkinRgb {
  float r{0};
  float g{0};
  float b{0};
};

/** 指示灯亮起时的颜色。 */
[[nodiscard]] SkinRgb skinLedOnColor(SkinLedColor color);
/** 指示灯熄灭时的颜色：亮色压暗，像没通电的灯罩。 */
[[nodiscard]] SkinRgb skinLedOffColor(SkinLedColor color);

/** 电源指示灯。 */
struct SkinLed {
  bool enabled{false};
  SkinLedShape shape{SkinLedShape::Circle};
  /** 中心的位置，相对皮肤图的宽与高。 */
  double centerX{0.5};
  double centerY{0.9};
  /** 宽与高，都相对皮肤图的宽度，所以宽高相等时在图上就是正圆或正方。 */
  double width{0.02};
  double height{0.02};
  SkinLedColor color{SkinLedColor::Green};

  [[nodiscard]] bool operator==(const SkinLed& other) const = default;
};

/** 一个电视皮肤的配置。 */
struct SkinConfig {
  /** 皮肤的标识：皮肤文件夹的名字。 */
  std::string id;
  /** 菜单与对话框里显示的名字。 */
  std::string name;
  /** 图片文件名，在皮肤文件夹里。 */
  std::string image;
  /** 屏幕区域。 */
  SkinRect screen;
  /** 屏幕圆角的半径，相对屏幕矩形较短边的比例（0 到 0.5）。 */
  double screenRadius{0};
  SkinLed led;

  [[nodiscard]] bool operator==(const SkinConfig& other) const = default;
};

/** 屏幕区域的标准宽高比：真电视的屏幕是 4:3。 */
inline constexpr double kSkinScreenRatio = 4.0 / 3.0;
/** 屏幕区域的最小边长（相对图的宽高）。 */
inline constexpr double kSkinMinScreenExtent = 0.05;
/** 指示灯的最小边长（相对图的宽度）。 */
inline constexpr double kSkinMinLedExtent = 0.004;
/** 指示灯的最大边长（相对图的宽度）。 */
inline constexpr double kSkinMaxLedExtent = 0.12;
/** 皮肤名字的最大长度（字节）。 */
inline constexpr std::size_t kSkinMaxNameLength = 64;
/** 皮肤图片文件的大小上限（字节）。 */
inline constexpr std::uintmax_t kSkinMaxImageBytes = 40ull * 1024 * 1024;
/** 皮肤包文件的扩展名（不带点）。 */
inline constexpr const char* kSkinPackageExtension = "emberskin";
/** 皮肤包里配置文件的条目名，以及它解压后的大小上限（字节）。 */
inline constexpr const char* kSkinPackageConfigEntry = "skin.json";
inline constexpr std::uintmax_t kSkinMaxConfigBytes = 64ull * 1024;
/** 皮肤包文件的大小上限（字节）：一张最大的图片加上配置文件与压缩包自身的开销。 */
inline constexpr std::uintmax_t kSkinMaxPackageBytes = kSkinMaxImageBytes + 1024 * 1024;

/** 皮肤标识：小写字母、数字与短横线，1 到 48 个字符。 */
[[nodiscard]] bool isSkinId(std::string_view text);

/**
 * 图片文件名：不含目录，扩展名是支持的图片格式（png、jpg、jpeg、bmp、gif、tif、tiff，不分大小写）。
 */
[[nodiscard]] bool isSkinImageName(std::string_view name);

/** 皮肤包的文件名：不含目录，扩展名是 .emberskin（不分大小写），扩展名前至少有一个字符。 */
[[nodiscard]] bool isSkinPackageName(std::string_view name);

/** 支持的图片扩展名（带点，小写），选择文件的对话框据此设置筛选。 */
[[nodiscard]] const std::array<const char*, 7>& skinImageExtensions();

/**
 * 修正配置里不合理的取值：名字去掉首尾空白并限长，矩形限制在图内且不小于最小边长，
 * 圆角限制在 0 到 0.5，指示灯的大小限制在范围内、圆形取宽高较大者作为边长，中心限制在图内。
 */
void sanitizeSkinConfig(SkinConfig& config);

/** 配置转成 skin.json 的内容。 */
[[nodiscard]] nlohmann::json skinConfigToJson(const SkinConfig& config);

/**
 * skin.json 的内容转成配置；结构不对（缺字段、类型不对、图片名不合格）时没有值。
 * 数值不合理的会被修正（见 sanitizeSkinConfig）。
 * @param id 皮肤标识（取自文件夹名）。
 */
[[nodiscard]] std::optional<SkinConfig> parseSkinConfig(const nlohmann::json& raw, const std::string& id);

/**
 * 导入一张图片后的初始配置：屏幕区域居中、4:3、占图宽的六成（太高时缩小），圆角很小，不带指示灯。
 * @param imageWidth 图片宽（像素）。
 * @param imageHeight 图片高（像素）。
 */
[[nodiscard]] SkinConfig defaultSkinConfig(const std::string& id, const std::string& name, const std::string& image, int imageWidth, int imageHeight);

/** 第一次启用指示灯时的位置与大小：屏幕区域右下角的下方，边长约图宽的 2%。 */
[[nodiscard]] SkinLed defaultSkinLed(const SkinConfig& config, int imageWidth, int imageHeight);

/**
 * 按屏幕区域在图里的像素比例，把宽度固定后的高度算成保持 4:3 的比例。
 * @param widthFraction 屏幕区域相对图宽的比例。
 * @param imageWidth 图片宽（像素）。
 * @param imageHeight 图片高（像素）。
 * @returns 屏幕区域相对图高的比例。
 */
[[nodiscard]] double skinScreenHeightFor(double widthFraction, int imageWidth, int imageHeight);

/** 屏幕区域在 boxWidth × boxHeight 的显示区域里的设备像素矩形（边缘四舍五入）。 */
[[nodiscard]] ScreenRect skinScreenPixels(const SkinConfig& config, int boxWidth, int boxHeight);

/**
 * 游戏画面在显示区域里的设备像素矩形：屏幕区域向里缩进一圈（显像管玻璃的厚度），
 * 四边缩进的像素数相同，屏幕区域里留出的一圈是黑色。
 * 缩进多少由 glassInset 按屏幕圆角自动算：圆角越大越宽，圆角很小时是一圈固定的细边。
 * 屏幕区域太小缩不了时就是屏幕区域本身。
 */
[[nodiscard]] ScreenRect skinPicturePixels(const SkinConfig& config, int boxWidth, int boxHeight);

/**
 * 同 skinPicturePixels，但用相对图宽、图高的比例（不取整），对话框预览里画游戏画面用。
 * @param imageWidth 皮肤图宽（像素），不大于 0 时返回屏幕区域。
 * @param imageHeight 皮肤图高（像素）。
 */
[[nodiscard]] SkinRect skinPictureRect(const SkinConfig& config, int imageWidth, int imageHeight);

/** 屏幕圆角的半径（设备像素）。 */
[[nodiscard]] double skinScreenRadiusPixels(const SkinConfig& config, int boxWidth, int boxHeight);

/** 指示灯在 boxWidth × boxHeight 的显示区域里的设备像素矩形（不四舍五入，以便平滑绘制）。 */
struct SkinPixelRect {
  double x{0};
  double y{0};
  double width{0};
  double height{0};
};
[[nodiscard]] SkinPixelRect skinLedPixels(const SkinLed& led, int boxWidth, int boxHeight);

}  // namespace ember::win32::shared
