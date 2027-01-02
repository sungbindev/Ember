/*
 * ------------------------------------------------------------------------
 * 名称：clipboard-text.cpp
 * 说明：读取系统剪贴板文字的实现：CF_UNICODETEXT。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-08
 * 备注：别的程序可能正占用剪贴板，打开失败时短暂重试几次。
 * ------------------------------------------------------------------------
 */

#include "platform/clipboard/clipboard-text.hpp"

#include <windows.h>

#include "platform/text/wide-text.hpp"

namespace ember::win32::platform {

namespace {

constexpr int kOpenAttempts = 5;
constexpr DWORD kRetryDelayMilliseconds = 10;

bool openClipboard() {
  for (int attempt = 0; attempt < kOpenAttempts; ++attempt) {
    if (OpenClipboard(nullptr) != FALSE) return true;
    Sleep(kRetryDelayMilliseconds);
  }
  return false;
}

}  // namespace

std::optional<std::string> readClipboardText() {
  if (!openClipboard()) return std::nullopt;
  std::optional<std::string> result;
  if (HANDLE handle = GetClipboardData(CF_UNICODETEXT)) {
    if (const auto* text = static_cast<const wchar_t*>(GlobalLock(handle))) {
      result = narrow(text);
      GlobalUnlock(handle);
    }
  }
  CloseClipboard();
  return result;
}

}  // namespace ember::win32::platform
