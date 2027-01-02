/*
 * ------------------------------------------------------------------------
 * 名称：theme-sync.cpp
 * 说明：主题同步的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-19
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "entry/preferences/theme-sync.hpp"

#include <memory>
#include <optional>

#include "shared/i18n/i18n.hpp"





namespace ember::win32::entry {

using ::ember::i18n::trf;

namespace {

constexpr const char* kThemeSettingId = "appearance.theme";
constexpr const char* kZoomSettingId = "appearance.zoom";
/** “放大一档”“放大两档”的缩放系数。 */
constexpr double kLargeZoom = 1.25;
constexpr double kLargerZoom = 1.5;

std::optional<double> parseZoom(const nlohmann::json& value) {
  if (!value.is_string()) return std::nullopt;
  const std::string text = value.get<std::string>();
  if (text == "system") return 1.0;
  if (text == "large") return kLargeZoom;
  if (text == "larger") return kLargerZoom;
  return std::nullopt;
}

std::optional<ThemeSource> parseSource(const nlohmann::json& value) {
  if (!value.is_string()) return std::nullopt;
  const std::string text = value.get<std::string>();
  if (text == "system") return ThemeSource::System;
  if (text == "dark") return ThemeSource::Dark;
  if (text == "light") return ThemeSource::Light;
  return std::nullopt;
}

}  // namespace

ThemeSync::ThemeSync(contracts::CoreGateway& core, std::function<void(ThemeSource)> apply, std::function<void(const std::string&)> onError, std::function<void()> onFirst, std::function<void(double)> applyZoom)
    : core_(core), apply_(std::move(apply)), onError_(std::move(onError)), onFirst_(std::move(onFirst)), applyZoom_(std::move(applyZoom)), alive_(std::make_shared<bool>(true)) {
  stopEvents_ = core_.onEvent([this](const std::string& name, const nlohmann::json& data) {
    if (name != "preferences.changed" || !data.is_object() || !data.contains("value")) return;
    const std::string id = data.value("id", std::string{});
    if (id == kThemeSettingId) {
      if (const auto source = parseSource(data["value"])) apply_(*source);
    } else if (id == kZoomSettingId && applyZoom_) {
      if (const auto zoom = parseZoom(data["value"])) applyZoom_(*zoom);
    }
  });
  stopStatus_ = core_.onStatusChange([this](const contracts::CoreStatus& status) {
    if (status.state == contracts::CoreState::Running) refresh();
    // 核心起不来时不会再有主题，不能让主窗口一直等
    if (status.state == contracts::CoreState::Failed) settle();
  });
  if (core_.status().state == contracts::CoreState::Running) refresh();
}

ThemeSync::~ThemeSync() {
  *alive_ = false;
  stopEvents_();
  stopStatus_();
}

void ThemeSync::settle() {
  if (settled_) return;
  settled_ = true;
  if (onFirst_) onFirst_();
}

void ThemeSync::refresh() {
  core_.request("preferences.list", nlohmann::json::object(), [this, alive = alive_](contracts::CoreReply reply) {
    if (!*alive) return;
    if (!reply.ok) {
      if (onError_) onError_(trf("读取主题设置失败：{code}", {{"code", reply.error.code}}));
    } else if (reply.result.is_object() && reply.result.contains("settings") && reply.result["settings"].is_array()) {
      for (const nlohmann::json& setting : reply.result["settings"]) {
        if (!setting.is_object() || !setting.contains("value")) continue;
        const std::string id = setting.value("id", std::string{});
        if (id == kThemeSettingId) {
          if (const auto source = parseSource(setting["value"])) apply_(*source);
        } else if (id == kZoomSettingId && applyZoom_) {
          if (const auto zoom = parseZoom(setting["value"])) applyZoom_(*zoom);
        }
      }
    }
    settle();
  });
}

}  // namespace ember::win32::entry
