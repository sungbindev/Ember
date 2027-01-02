/*
 * ------------------------------------------------------------------------
 * 名称：clipboard-files.hpp
 * 说明：读写系统剪贴板里的文件与文件夹（CF_HDROP，路径用 UTF-8）。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-11
 * 备注：只在界面线程调用；写入时同时写上“Preferred DropEffect”，资源管理器据此区分复制与剪切。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <string>
#include <vector>

namespace ember::win32::platform {

/** 剪贴板里的文件路径，以及来源要的是不是剪切。 */
struct ClipboardPaths {
  std::vector<std::string> paths;
  bool cut{false};
};

/** 剪贴板里现在有没有文件（只查格式）。 */
[[nodiscard]] bool clipboardHasFiles();

/** 读剪贴板里的文件；剪贴板打不开或里面没有文件时路径为空。 */
[[nodiscard]] ClipboardPaths readClipboardFiles();

/** 用这些文件替换剪贴板的内容；成功返回 true。 */
bool writeClipboardFiles(const std::vector<std::string>& paths, bool cut);

/** 清空剪贴板。 */
void clearClipboard();

}  // namespace ember::win32::platform
