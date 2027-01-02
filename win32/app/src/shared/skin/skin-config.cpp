/*
 * ------------------------------------------------------------------------
 * 名称：skin-config.cpp
 * 说明：电视皮肤配置的转换、修正与几何换算。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-20
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "shared/skin/skin-config.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace ember::win32::shared {

namespace {

constexpr int kConfigVersion = 1;
constexpr double kDefaultScreenWidth = 0.6;
constexpr double kMaxDefaultScreenHeight = 0.7;
constexpr double kDefaultScreenRadius = 0.04;
constexpr double kDefaultBezelLightStrength = 0.35;
constexpr double kDefaultLedExtent = 0.02;
/** 保存到 skin.json 时数值保留的小数位：比一个像素的万分之一更细。 */
constexpr double kJsonPrecision = 100000.0;
constexpr double kLedOffBrightness = 0.2;

double clampTo(double value, double low, double high) {
  if (!std::isfinite(value)) return low;
  return std::clamp(value, low, high);
}

double roundForJson(double value) { return std::round(value * kJsonPrecision) / kJsonPrecision; }

/** 去掉首尾的空白，并把名字限制在上限内（不把一个多字节字符截成两半）。 */
std::string normalizedName(const std::string& text) {
  std::size_t begin = 0;
  std::size_t end = text.size();
  while (begin < end && std::isspace(static_cast<unsigned char>(text[begin])) != 0) ++begin;
  while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1])) != 0) --end;
  std::string name = text.substr(begin, end - begin);
  if (name.size() > kSkinMaxNameLength) {
    std::size_t cut = kSkinMaxNameLength;
    while (cut > 0 && (static_cast<unsigned char>(name[cut]) & 0xC0) == 0x80) --cut;
    name.resize(cut);
  }
  return name;
}

std::string lowered(std::string_view text) {
  std::string result(text);
  std::transform(result.begin(), result.end(), result.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return result;
}

bool numberField(const nlohmann::json& object, const char* key, double& value) {
  if (!object.contains(key) || !object[key].is_number()) return false;
  value = object[key].get<double>();
  return true;
}

}  // namespace

const char* skinLedColorName(SkinLedColor color) {
  switch (color) {
    case SkinLedColor::Green: return "green";
    case SkinLedColor::Red: return "red";
    case SkinLedColor::Orange: return "orange";
    case SkinLedColor::Yellow: return "yellow";
    case SkinLedColor::Blue: return "blue";
    case SkinLedColor::White: return "white";
  }
  return "green";
}

SkinRgb skinLedOnColor(SkinLedColor color) {
  switch (color) {
    case SkinLedColor::Green: return {0.20f, 1.00f, 0.30f};
    case SkinLedColor::Red: return {1.00f, 0.15f, 0.12f};
    case SkinLedColor::Orange: return {1.00f, 0.55f, 0.10f};
    case SkinLedColor::Yellow: return {1.00f, 0.90f, 0.15f};
    case SkinLedColor::Blue: return {0.25f, 0.55f, 1.00f};
    case SkinLedColor::White: return {1.00f, 1.00f, 0.95f};
  }
  return {0.20f, 1.00f, 0.30f};
}

SkinRgb skinLedOffColor(SkinLedColor color) {
  const SkinRgb on = skinLedOnColor(color);
  const auto dim = static_cast<float>(kLedOffBrightness);
  return {on.r * dim, on.g * dim, on.b * dim};
}

bool isSkinId(std::string_view text) {
  if (text.empty() || text.size() > 48) return false;
  return std::all_of(text.begin(), text.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; });
}

const std::array<const char*, 7>& skinImageExtensions() {
  static const std::array<const char*, 7> kExtensions = {".png", ".jpg", ".jpeg", ".bmp", ".gif", ".tif", ".tiff"};
  return kExtensions;
}

bool isSkinImageName(std::string_view name) {
  if (name.empty() || name.size() > 128) return false;
  if (name.find_first_of("/\\:") != std::string_view::npos || name.front() == '.') return false;
  if (std::any_of(name.begin(), name.end(), [](char c) { return static_cast<unsigned char>(c) < 0x20; })) return false;
  const std::size_t dot = name.rfind('.');
  if (dot == std::string_view::npos) return false;
  const std::string extension = lowered(name.substr(dot));
  return std::any_of(skinImageExtensions().begin(), skinImageExtensions().end(), [&extension](const char* allowed) { return extension == allowed; });
}

bool isSkinPackageName(std::string_view name) {
  if (name.empty() || name.size() > 128) return false;
  if (name.find_first_of("/\\:") != std::string_view::npos || name.front() == '.') return false;
  if (std::any_of(name.begin(), name.end(), [](char c) { return static_cast<unsigned char>(c) < 0x20; })) return false;
  const std::string suffix = std::string(".") + kSkinPackageExtension;
  return name.size() > suffix.size() && lowered(name.substr(name.size() - suffix.size())) == suffix;
}

void sanitizeSkinConfig(SkinConfig& config) {
  config.name = normalizedName(config.name);
  SkinRect& screen = config.screen;
  screen.width = clampTo(screen.width, kSkinMinScreenExtent, 1.0);
  screen.height = clampTo(screen.height, kSkinMinScreenExtent, 1.0);
  screen.x = clampTo(screen.x, 0.0, 1.0 - screen.width);
  screen.y = clampTo(screen.y, 0.0, 1.0 - screen.height);
  config.screenRadius = clampTo(config.screenRadius, 0.0, 0.5);
  config.screenBendX = clampTo(config.screenBendX, -kSkinMaxScreenBend, kSkinMaxScreenBend);
  config.screenBendY = clampTo(config.screenBendY, -kSkinMaxScreenBend, kSkinMaxScreenBend);
  // 向外凸的边仍要留在图片里
  if (config.screenBendX > 0) config.screenBendX = std::min(config.screenBendX, std::min(screen.x, 1.0 - screen.right()) / screen.width);
  if (config.screenBendY > 0) config.screenBendY = std::min(config.screenBendY, std::min(screen.y, 1.0 - screen.bottom()) / screen.height);
  config.bezelLightStrength = clampTo(config.bezelLightStrength, 0.0, 1.0);
  config.bezelLightSpread = clampTo(config.bezelLightSpread, 0.01, kSkinMaxBezelLightSpread);
  SkinLed& led = config.led;
  led.width = clampTo(led.width, kSkinMinLedExtent, kSkinMaxLedExtent);
  led.height = clampTo(led.height, kSkinMinLedExtent, kSkinMaxLedExtent);
  if (led.shape == SkinLedShape::Circle) led.width = led.height = std::max(led.width, led.height);
  led.centerX = clampTo(led.centerX, 0.0, 1.0);
  led.centerY = clampTo(led.centerY, 0.0, 1.0);
}

nlohmann::json skinConfigToJson(const SkinConfig& config) {
  nlohmann::json screen = {{"x", roundForJson(config.screen.x)},
                           {"y", roundForJson(config.screen.y)},
                           {"width", roundForJson(config.screen.width)},
                           {"height", roundForJson(config.screen.height)},
                           {"radius", roundForJson(config.screenRadius)},
                           {"bendX", roundForJson(config.screenBendX)},
                           {"bendY", roundForJson(config.screenBendY)},
                           {"lightStrength", roundForJson(config.bezelLightStrength)},
                           {"lightSpread", roundForJson(config.bezelLightSpread)}};
  nlohmann::json led = {{"enabled", config.led.enabled},
                        {"shape", config.led.shape == SkinLedShape::Circle ? "circle" : "square"},
                        {"x", roundForJson(config.led.centerX)},
                        {"y", roundForJson(config.led.centerY)},
                        {"width", roundForJson(config.led.width)},
                        {"height", roundForJson(config.led.height)},
                        {"color", skinLedColorName(config.led.color)}};
  return nlohmann::json{{"version", kConfigVersion}, {"name", config.name}, {"image", config.image}, {"screen", std::move(screen)}, {"led", std::move(led)}};
}

std::optional<SkinConfig> parseSkinConfig(const nlohmann::json& raw, const std::string& id) {
  if (!raw.is_object() || !isSkinId(id)) return std::nullopt;
  if (!raw.contains("name") || !raw["name"].is_string() || !raw.contains("image") || !raw["image"].is_string()) return std::nullopt;
  if (!raw.contains("screen") || !raw["screen"].is_object()) return std::nullopt;
  SkinConfig config;
  config.id = id;
  config.name = raw["name"].get<std::string>();
  config.image = raw["image"].get<std::string>();
  if (!isSkinImageName(config.image)) return std::nullopt;
  const nlohmann::json& screen = raw["screen"];
  if (!numberField(screen, "x", config.screen.x) || !numberField(screen, "y", config.screen.y) || !numberField(screen, "width", config.screen.width) || !numberField(screen, "height", config.screen.height)) return std::nullopt;
  numberField(screen, "radius", config.screenRadius);
  numberField(screen, "bendX", config.screenBendX);
  numberField(screen, "bendY", config.screenBendY);
  numberField(screen, "lightStrength", config.bezelLightStrength);
  numberField(screen, "lightSpread", config.bezelLightSpread);
  if (raw.contains("led") && raw["led"].is_object()) {
    const nlohmann::json& led = raw["led"];
    if (led.contains("enabled") && led["enabled"].is_boolean()) config.led.enabled = led["enabled"].get<bool>();
    if (led.contains("shape") && led["shape"].is_string()) config.led.shape = led["shape"].get<std::string>() == "square" ? SkinLedShape::Square : SkinLedShape::Circle;
    numberField(led, "x", config.led.centerX);
    numberField(led, "y", config.led.centerY);
    numberField(led, "width", config.led.width);
    numberField(led, "height", config.led.height);
    if (led.contains("color") && led["color"].is_string()) {
      const std::string name = led["color"].get<std::string>();
      for (const SkinLedColor color : kSkinLedColors) {
        if (name == skinLedColorName(color)) config.led.color = color;
      }
    }
  }
  sanitizeSkinConfig(config);
  if (config.name.empty()) return std::nullopt;
  return config;
}

double skinScreenHeightFor(double widthFraction, int imageWidth, int imageHeight) {
  if (imageWidth <= 0 || imageHeight <= 0) return widthFraction / kSkinScreenRatio;
  return widthFraction * static_cast<double>(imageWidth) / static_cast<double>(imageHeight) / kSkinScreenRatio;
}

SkinConfig defaultSkinConfig(const std::string& id, const std::string& name, const std::string& image, int imageWidth, int imageHeight) {
  SkinConfig config;
  config.id = id;
  config.name = name;
  config.image = image;
  double width = kDefaultScreenWidth;
  double height = skinScreenHeightFor(width, imageWidth, imageHeight);
  if (height > kMaxDefaultScreenHeight) {
    height = kMaxDefaultScreenHeight;
    width = imageWidth > 0 && imageHeight > 0 ? height * static_cast<double>(imageHeight) / static_cast<double>(imageWidth) * kSkinScreenRatio : width;
  }
  config.screen = SkinRect{(1.0 - width) / 2.0, (1.0 - height) / 2.0, width, height};
  config.screenRadius = kDefaultScreenRadius;
  config.bezelLightStrength = kDefaultBezelLightStrength;
  sanitizeSkinConfig(config);
  return config;
}

SkinLed defaultSkinLed(const SkinConfig& config, int imageWidth, int imageHeight) {
  SkinLed led;
  led.enabled = true;
  led.shape = SkinLedShape::Circle;
  led.width = led.height = kDefaultLedExtent;
  const double heightFraction = imageWidth > 0 && imageHeight > 0 ? kDefaultLedExtent * static_cast<double>(imageWidth) / static_cast<double>(imageHeight) : kDefaultLedExtent;
  led.centerX = config.screen.right() - kDefaultLedExtent / 2.0;
  led.centerY = config.screen.bottom() + heightFraction * 2.0;
  led.color = SkinLedColor::Green;
  SkinConfig probe = config;
  probe.led = led;
  sanitizeSkinConfig(probe);
  return probe.led;
}

ScreenRect skinScreenPixels(const SkinConfig& config, int boxWidth, int boxHeight) {
  const int left = static_cast<int>(std::lround(config.screen.x * boxWidth));
  const int top = static_cast<int>(std::lround(config.screen.y * boxHeight));
  const int right = static_cast<int>(std::lround(config.screen.right() * boxWidth));
  const int bottom = static_cast<int>(std::lround(config.screen.bottom() * boxHeight));
  if (right <= left || bottom <= top) return ScreenRect{};
  return ScreenRect{left, top, right - left, bottom - top};
}

double skinScreenRadiusPixels(const SkinConfig& config, int boxWidth, int boxHeight) {
  const ScreenRect screen = skinScreenPixels(config, boxWidth, boxHeight);
  return config.screenRadius * static_cast<double>(std::min(screen.width, screen.height));
}

double skinGlassInsetPixels(const SkinConfig& config, int boxWidth, int boxHeight) {
  const ScreenRect screen = skinScreenPixels(config, boxWidth, boxHeight);
  return glassInset(std::min(screen.width, screen.height), skinScreenRadiusPixels(config, boxWidth, boxHeight));
}

double skinScreenSignedDistance(const SkinConfig& config, int boxWidth, int boxHeight, double x, double y) {
  const ScreenRect screen = skinScreenPixels(config, boxWidth, boxHeight);
  if (screen.width <= 0 || screen.height <= 0) return std::max(boxWidth, boxHeight);
  const double halfWidth = screen.width / 2.0;
  const double halfHeight = screen.height / 2.0;
  const double offsetX = std::abs(x - (screen.x + halfWidth));
  const double offsetY = std::abs(y - (screen.y + halfHeight));
  const double normalizedX = std::clamp(offsetX / halfWidth, 0.0, 1.0);
  const double normalizedY = std::clamp(offsetY / halfHeight, 0.0, 1.0);
  const double radius = skinScreenRadiusPixels(config, boxWidth, boxHeight);
  const double cornerX = offsetX - (halfWidth - radius);
  const double cornerY = offsetY - (halfHeight - radius);
  const double rounded = std::hypot(std::max(cornerX, 0.0), std::max(cornerY, 0.0)) + std::min(std::max(cornerX, cornerY), 0.0) - radius;
  // 两个抛物线项在边中点位移最大，到四角与轮廓外都归零
  const double bendX = config.screenBendX * screen.width * (1.0 - normalizedY * normalizedY);
  const double bendY = config.screenBendY * screen.height * (1.0 - normalizedX * normalizedX);
  return rounded - bendX - bendY;
}

ScreenRect skinPicturePixels(const SkinConfig& config, int boxWidth, int boxHeight) {
  const ScreenRect screen = skinScreenPixels(config, boxWidth, boxHeight);
  const double inset = skinGlassInsetPixels(config, boxWidth, boxHeight);
  const int left = static_cast<int>(std::lround(screen.x - config.screenBendX * screen.width + inset));
  const int top = static_cast<int>(std::lround(screen.y - config.screenBendY * screen.height + inset));
  const int right = static_cast<int>(std::lround(screen.x + screen.width + config.screenBendX * screen.width - inset));
  const int bottom = static_cast<int>(std::lround(screen.y + screen.height + config.screenBendY * screen.height - inset));
  if (right <= left || bottom <= top) return screen;
  return ScreenRect{left, top, right - left, bottom - top};
}

ScreenSize nominalSkinSize(const SkinConfig& config, int imageWidth, int imageHeight, int cropLines, int multiple) {
  if (imageWidth <= 0 || imageHeight <= 0) return ScreenSize{};
  const int targetHeight = (kNominalFrameHeight - cropLines * 2) * std::max(1, multiple);
  const double imageRatio = static_cast<double>(imageWidth) / static_cast<double>(imageHeight);
  const auto boxAtHeight = [imageRatio](int height) {
    return ScreenSize{std::max(1, static_cast<int>(std::lround(height * imageRatio))), height};
  };
  // 实际画面随显示框增大；找出让画面达到目标高度的最小显示框
  int high = std::max(1, targetHeight);
  while (skinPicturePixels(config, boxAtHeight(high).width, high).height < targetHeight) high *= 2;
  int low = 1;
  while (low < high) {
    const int middle = low + (high - low) / 2;
    const ScreenSize box = boxAtHeight(middle);
    if (skinPicturePixels(config, box.width, box.height).height < targetHeight) low = middle + 1;
    else high = middle;
  }
  return boxAtHeight(low);
}

SkinTextureUv skinPictureTextureUv(const SkinConfig& config, int boxWidth, int boxHeight, double x, double y) {
  const ScreenRect screen = skinScreenPixels(config, boxWidth, boxHeight);
  const double inset = skinGlassInsetPixels(config, boxWidth, boxHeight);
  const double halfWidth = screen.width / 2.0 - inset;
  const double halfHeight = screen.height / 2.0 - inset;
  if (halfWidth <= 0 || halfHeight <= 0) return SkinTextureUv{0.5, 0.5};
  const double centerX = screen.x + screen.width / 2.0;
  const double centerY = screen.y + screen.height / 2.0;
  const double baseU = (x - centerX) / halfWidth;
  const double baseV = (y - centerY) / halfHeight;
  const double bendX = config.screenBendX * screen.width / halfWidth;
  const double bendY = config.screenBendY * screen.height / halfHeight;
  double u = baseU;
  double v = baseV;
  // 正向映射：X=u(1+bendX(1-v²))，Y=v(1+bendY(1-u²))；逐次代回求源坐标
  for (int iteration = 0; iteration < 4; ++iteration) {
    u = baseU / (1.0 + bendX * (1.0 - v * v));
    v = baseV / (1.0 + bendY * (1.0 - u * u));
  }
  return SkinTextureUv{(u + 1.0) / 2.0, (v + 1.0) / 2.0};
}

SkinPixelRect skinLedPixels(const SkinLed& led, int boxWidth, int boxHeight) {
  SkinPixelRect rect;
  rect.width = led.width * boxWidth;
  rect.height = led.height * boxWidth;
  rect.x = led.centerX * boxWidth - rect.width / 2.0;
  rect.y = led.centerY * boxHeight - rect.height / 2.0;
  return rect;
}

}  // namespace ember::win32::shared
