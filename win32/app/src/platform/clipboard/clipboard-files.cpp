/*
 * ------------------------------------------------------------------------
 * 名称：clipboard-files.cpp
 * 说明：读写系统剪贴板里文件与文件夹的实现：CF_HDROP 加 Preferred DropEffect。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-11
 * 备注：别的程序可能正占用剪贴板，打开失败时短暂重试几次。
 * ------------------------------------------------------------------------
 */

#include "platform/clipboard/clipboard-files.hpp"

#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>

#include <cstring>

#include "platform/text/wide-text.hpp"

namespace ember::win32::platform {

namespace {

constexpr int kOpenAttempts = 5;
constexpr DWORD kRetryDelayMilliseconds = 10;
/** 资源管理器复制与剪切时放在剪贴板里的“期望效果”格式的名称与取值。 */
constexpr wchar_t kPreferredDropEffect[] = L"Preferred DropEffect";
constexpr DWORD kEffectCopy = 1;
constexpr DWORD kEffectMove = 2;

bool openClipboard() {
  for (int attempt = 0; attempt < kOpenAttempts; ++attempt) {
    if (OpenClipboard(nullptr) != FALSE) return true;
    Sleep(kRetryDelayMilliseconds);
  }
  return false;
}

UINT effectFormat() {
  static const UINT format = RegisterClipboardFormatW(kPreferredDropEffect);
  return format;
}

/** 路径列表：DROPFILES 头，后面是一串以空字符结尾的宽字符路径，最后再加一个空字符。 */
HGLOBAL makeDropFiles(const std::vector<std::string>& paths) {
  std::vector<std::wstring> wide;
  std::size_t characters = 1;
  for (const std::string& path : paths) {
    wide.push_back(widen(path));
    characters += wide.back().size() + 1;
  }
  HGLOBAL global = GlobalAlloc(GHND, sizeof(DROPFILES) + characters * sizeof(wchar_t));
  if (global == nullptr) return nullptr;
  auto* drop = static_cast<DROPFILES*>(GlobalLock(global));
  if (drop == nullptr) {
    GlobalFree(global);
    return nullptr;
  }
  drop->pFiles = sizeof(DROPFILES);
  drop->fWide = TRUE;
  auto* cursor = reinterpret_cast<wchar_t*>(reinterpret_cast<unsigned char*>(drop) + sizeof(DROPFILES));
  for (const std::wstring& path : wide) {
    std::memcpy(cursor, path.c_str(), (path.size() + 1) * sizeof(wchar_t));
    cursor += path.size() + 1;
  }
  GlobalUnlock(global);
  return global;
}

HGLOBAL makeEffect(DWORD effect) {
  HGLOBAL global = GlobalAlloc(GHND, sizeof(DWORD));
  if (global == nullptr) return nullptr;
  auto* value = static_cast<DWORD*>(GlobalLock(global));
  if (value == nullptr) {
    GlobalFree(global);
    return nullptr;
  }
  *value = effect;
  GlobalUnlock(global);
  return global;
}

}  // namespace

bool clipboardHasFiles() { return IsClipboardFormatAvailable(CF_HDROP) != FALSE; }

ClipboardPaths readClipboardFiles() {
  ClipboardPaths result;
  if (!clipboardHasFiles() || !openClipboard()) return result;
  if (HANDLE handle = GetClipboardData(CF_HDROP)) {
    auto* drop = static_cast<HDROP>(handle);
    const UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
    for (UINT index = 0; index < count; ++index) {
      const UINT length = DragQueryFileW(drop, index, nullptr, 0);
      if (length == 0) continue;
      std::wstring path(length, L'\0');
      DragQueryFileW(drop, index, path.data(), length + 1);
      result.paths.push_back(narrow(path));
    }
  }
  if (HANDLE handle = GetClipboardData(effectFormat())) {
    if (const auto* effect = static_cast<const DWORD*>(GlobalLock(handle))) {
      result.cut = (*effect & kEffectMove) != 0 && (*effect & kEffectCopy) == 0;
      GlobalUnlock(handle);
    }
  }
  CloseClipboard();
  return result;
}

bool writeClipboardFiles(const std::vector<std::string>& paths, bool cut) {
  if (paths.empty() || !openClipboard()) return false;
  EmptyClipboard();
  HGLOBAL files = makeDropFiles(paths);
  HGLOBAL effect = makeEffect(cut ? kEffectMove : kEffectCopy);
  bool done = false;
  // SetClipboardData 成功后全局内存归系统所有，失败时才要自己释放
  if (files != nullptr && SetClipboardData(CF_HDROP, files) != nullptr) {
    files = nullptr;
    done = true;
    if (effect != nullptr && SetClipboardData(effectFormat(), effect) != nullptr) effect = nullptr;
  }
  CloseClipboard();
  if (files != nullptr) GlobalFree(files);
  if (effect != nullptr) GlobalFree(effect);
  return done;
}

void clearClipboard() {
  if (!openClipboard()) return;
  EmptyClipboard();
  CloseClipboard();
}

}  // namespace ember::win32::platform
