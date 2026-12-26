/*
 * ------------------------------------------------------------------------
 * 名称：system-file-clipboard.cpp
 * 说明：系统剪贴板里文件与文件夹的读写的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-11
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "infra/clipboard/system-file-clipboard.hpp"

#include "platform/clipboard/clipboard-files.hpp"

namespace ember::win32::infra {

bool SystemFileClipboard::hasFiles() const { return platform::clipboardHasFiles(); }

contracts::ClipboardFiles SystemFileClipboard::read() const {
  platform::ClipboardPaths files = platform::readClipboardFiles();
  return contracts::ClipboardFiles{std::move(files.paths), files.cut};
}

bool SystemFileClipboard::write(const std::vector<std::string>& paths, bool cut) { return platform::writeClipboardFiles(paths, cut); }

void SystemFileClipboard::clear() { platform::clearClipboard(); }

}  // namespace ember::win32::infra
