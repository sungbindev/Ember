/*
 * ------------------------------------------------------------------------
 * 名称：movie-handlers.hpp
 * 说明：movie 模块里外壳自己处理的请求：打开与保存用户选定的 .emov 文件。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-23
 * 备注：路径只来自系统文件窗口，界面不能指定。
 * ------------------------------------------------------------------------
 */

#pragma once

#include "contracts/core-gateway/core-gateway.hpp"
#include "contracts/shell/file-dialog.hpp"
#include "entry/main-requests/main-request-handler.hpp"

namespace ember::win32::entry {

/** movie 请求处理所需的依赖。 */
struct MovieDependencies {
  contracts::CoreGateway& core;
  contracts::FileDialog& dialog;
};

/** 创建 movie 模块的处理函数。 */
[[nodiscard]] MainRequestHandlers createMovieHandlers(MovieDependencies dependencies);

}  // namespace ember::win32::entry
