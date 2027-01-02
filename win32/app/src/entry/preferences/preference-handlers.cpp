/*
 * ------------------------------------------------------------------------
 * 名称：preference-handlers.cpp
 * 说明：preferences 模块的外壳请求处理的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-19
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "entry/preferences/preference-handlers.hpp"

#include <algorithm>
#include <cctype>
#include <string>

#include "entry/main-requests/param-reader.hpp"
#include "shared/i18n/i18n.hpp"

namespace ember::win32::entry {

using ::ember::i18n::tr;

namespace {

/** 目录记忆的用途标识长度上限（见 shared/last-directories）。 */
constexpr std::size_t kMaxPurposeLength = 64;

}  // namespace

MainRequestHandlers createPreferenceHandlers(PreferenceDependencies dependencies) {
  MainRequestHandlers handlers;

  handlers["preferences.pickDirectory"] = [dependencies](const nlohmann::json& params, contracts::CoreReplyHandler done) {
    const ParamReader reader(params, {"id"});
    // 每个设置项的按钮记住自己的目录：用途是 folder 加上设置项标识里的字母与数字
    std::string purpose = "folder";
    for (const char letter : reader.requiredString("id")) {
      if (std::isalnum(static_cast<unsigned char>(letter)) != 0) purpose += letter;
    }
    purpose.resize(std::min<std::size_t>(purpose.size(), kMaxPurposeLength));
    const auto path = dependencies.dialog.pickDirectory({tr("选择文件夹"), purpose});
    done(path ? contracts::CoreReply::success({{"canceled", false}, {"path", *path}}) : contracts::CoreReply::success({{"canceled", true}}));
  };

  return handlers;
}

}  // namespace ember::win32::entry
