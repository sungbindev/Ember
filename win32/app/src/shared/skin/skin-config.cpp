/*
 * ------------------------------------------------------------------------
 * 名称：skin-config.cpp
 * 说明：电视皮肤配置的转换、修正与几何换算。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-13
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
  SkinLed& led = config.led;
  led.width = clampTo(led.width, kSkinMinLedExtent, kSkinMaxLedExtent);
  led.height = clampTo(led.height, kSkinMinLedExtent, kSkinMaxLedExtent);
  if (led.shape == SkinLedShape::Circle) led.width = led.height = std::max(led.width, led.height);
  led.centerX = clampTo(led.centerX, 0.0, 1.0);
  led.centerY = clampTo(led.centerY, 0.0, 1.0);
}

nlohmann::json skinConfigToJson(const SkinConfig& config) {
  nlohmann::json screen = {{"x", roundForJson(config.screen.x)}, {"y", roundForJson(config.screen.y)}, {"width", roundForJson(config.screen.width)}, {"height", roundForJson(config.screen.height)}, {"radius", roundForJson(config.screenRadius)}};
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

ScreenRect skinPicturePixels(const SkinConfig& config, int boxWidth, int boxHeight) {
  const ScreenRect screen = skinScreenPixels(config, boxWidth, boxHeight);
  const double shorter = std::min(screen.width, screen.height);
  const int inset = static_cast<int>(std::lround(glassInset(shorter, skinScreenRadiusPixels(config, boxWidth, boxHeight))));
  if (screen.width <= 2 * inset || screen.height <= 2 * inset) return screen;
  return ScreenRect{screen.x + inset, screen.y + inset, screen.width - 2 * inset, screen.height - 2 * inset};
}

SkinRect skinPictureRect(const SkinConfig& config, int imageWidth, int imageHeight) {
  if (imageWidth <= 0 || imageHeight <= 0) return config.screen;
  const double screenWidth = config.screen.width * imageWidth;
  const double screenHeight = config.screen.height * imageHeight;
  const double shorter = std::min(screenWidth, screenHeight);
  const double inset = glassInset(shorter, config.screenRadius * shorter);
  if (screenWidth <= 2 * inset || screenHeight <= 2 * inset) return config.screen;
  const double insetX = inset / imageWidth;
  const double insetY = inset / imageHeight;
  return SkinRect{config.screen.x + insetX, config.screen.y + insetY, config.screen.width - 2 * insetX, config.screen.height - 2 * insetY};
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
