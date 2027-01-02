/*
 * ------------------------------------------------------------------------
 * 名称：language-rules.hpp
 * 说明：界面语言选择的纯规则：选择值（跟随系统或某种语言的标签）
 *       是否合法，以及把选择解析成要用的语言。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-10
 * 备注：选择值保存在首选项里（appearance.language）：system 表示跟随系统，其余是语言标签。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <string>
#include <vector>

#include "shared/i18n/i18n.hpp"

namespace ember::win32::logic {

/** 跟随系统的选择值。 */
inline constexpr const char* kLanguageSystem = "system";

/** 选择值合法：system 或某个支持的语言标签。 */
[[nodiscard]] bool isLanguageChoice(const std::string& choice);

/**
 * 把选择值解析成要用的语言：选了具体语言就是它；跟随系统时按系统的首选语言列表匹配。
 * @param choice 选择值，不合法时按跟随系统处理。
 * @param systemTags 系统的首选语言标签，从前往后。
 */
[[nodiscard]] ::ember::i18n::Language resolveLanguageChoice(const std::string& choice, const std::vector<std::string>& systemTags);

}  // namespace ember::win32::logic
