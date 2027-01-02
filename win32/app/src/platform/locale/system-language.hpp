/*
 * ------------------------------------------------------------------------
 * 名称：system-language.hpp
 * 说明：取操作系统的首选界面语言。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-10
 * 备注：优先用当前用户的首选界面语言列表，取不到时用用户的默认区域名称。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <string>
#include <vector>

namespace ember::win32::platform {

/** 系统的首选界面语言标签（如 zh-CN、en-US），从前往后；取不到时为空。 */
[[nodiscard]] std::vector<std::string> systemLanguageTags();

}  // namespace ember::win32::platform
