/*
 * ------------------------------------------------------------------------
 * 名称：language-choice.cpp
 * 说明：读取“语言”选择的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-10
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "shared/preferences/language-choice.hpp"

namespace ember::win32::shared {

namespace {

constexpr const char* kSettingId = "appearance.language";
constexpr int kFileVersion = 1;

}  // namespace

std::string readLanguageChoice(const nlohmann::json& preferences) {
  if (!preferences.is_object() || !preferences.contains("version") || preferences["version"] != kFileVersion) return "system";
  if (!preferences.contains("values") || !preferences["values"].is_object()) return "system";
  const nlohmann::json& values = preferences["values"];
  if (!values.contains(kSettingId) || !values[kSettingId].is_string()) return "system";
  return values[kSettingId].get<std::string>();
}

}  // namespace ember::win32::shared
