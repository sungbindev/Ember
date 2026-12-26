/*
 * ------------------------------------------------------------------------
 * 名称：appearance-choice.cpp
 * 说明：读取“主题”与“界面大小”选择的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-21
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "shared/preferences/appearance-choice.hpp"

namespace ember::win32::shared {

namespace {

constexpr int kFileVersion = 1;

/** 取一个设置项的字符串值；文件版本不对、没有这一项或不是字符串时为空。 */
std::string settingText(const nlohmann::json& preferences, const char* id) {
  if (!preferences.is_object() || !preferences.contains("version") || preferences["version"] != kFileVersion) return {};
  if (!preferences.contains("values") || !preferences["values"].is_object()) return {};
  const nlohmann::json& values = preferences["values"];
  if (!values.contains(id) || !values[id].is_string()) return {};
  return values[id].get<std::string>();
}

}  // namespace

std::string readThemeChoice(const nlohmann::json& preferences) {
  const std::string value = settingText(preferences, "appearance.theme");
  if (value == "dark" || value == "light") return value;
  return "system";
}

double readZoomFactor(const nlohmann::json& preferences) {
  const std::string value = settingText(preferences, "appearance.zoom");
  if (value == "large") return 1.25;
  if (value == "larger") return 1.5;
  return 1.0;
}

}  // namespace ember::win32::shared