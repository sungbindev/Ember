/*
 * ------------------------------------------------------------------------
 * 名称：system-language.cpp
 * 说明：取操作系统的首选界面语言的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-10
 * 备注：GetUserPreferredUILanguages 返回以两个空字符结尾的多字符串（Windows Vista 起可用，
 *       Windows 7 也有）。
 * ------------------------------------------------------------------------
 */

#include "platform/locale/system-language.hpp"

#include <windows.h>

#include "platform/text/wide-text.hpp"

namespace ember::win32::platform {

std::vector<std::string> systemLanguageTags() {
  std::vector<std::string> tags;
  ULONG count = 0;
  ULONG size = 0;
  if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, nullptr, &size) != FALSE && size > 0) {
    std::wstring buffer(size, L'\0');
    if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, buffer.data(), &size) != FALSE) {
      std::size_t start = 0;
      while (start < buffer.size() && buffer[start] != L'\0') {
        const std::size_t end = buffer.find(L'\0', start);
        tags.push_back(narrow(std::wstring_view(buffer.data() + start, end - start)));
        start = end + 1;
      }
    }
  }
  if (tags.empty()) {
    wchar_t name[LOCALE_NAME_MAX_LENGTH] = {};
    if (GetUserDefaultLocaleName(name, LOCALE_NAME_MAX_LENGTH) > 0) tags.push_back(narrow(name));
  }
  return tags;
}

}  // namespace ember::win32::platform
