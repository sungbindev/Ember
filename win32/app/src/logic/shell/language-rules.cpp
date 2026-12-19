/*
 * ------------------------------------------------------------------------
 * 名称：language-rules.cpp
 * 说明：界面语言选择的纯规则的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-10
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "logic/shell/language-rules.hpp"

namespace ember::win32::logic {

bool isLanguageChoice(const std::string& choice) {
  ::ember::i18n::Language ignored{};
  return choice == kLanguageSystem || ::ember::i18n::languageFromTag(choice, ignored);
}

::ember::i18n::Language resolveLanguageChoice(const std::string& choice, const std::vector<std::string>& systemTags) {
  ::ember::i18n::Language language{};
  if (choice != kLanguageSystem && ::ember::i18n::languageFromTag(choice, language)) return language;
  return ::ember::i18n::matchLanguage(systemTags);
}

}  // namespace ember::win32::logic
