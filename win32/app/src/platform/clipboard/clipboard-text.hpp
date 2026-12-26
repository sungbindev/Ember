/*
 * ------------------------------------------------------------------------
 * 名称：clipboard-text.hpp
 * 说明：读取系统剪贴板里的文字（UTF-8）。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-08
 * 备注：只在界面线程调用。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <optional>
#include <string>

namespace ember::win32::platform {

/** 读剪贴板里的文字；剪贴板打不开或里面没有文字时为空。 */
[[nodiscard]] std::optional<std::string> readClipboardText();

}  // namespace ember::win32::platform
