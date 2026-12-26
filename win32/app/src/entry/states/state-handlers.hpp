/*
 * ------------------------------------------------------------------------
 * 名称：state-handlers.hpp
 * 说明：states 模块里外壳自己处理的请求：openSaveFile（弹出保存窗口，
 *       把状态存成 .es 文件）、openLoadFile（弹出选择窗口，读一个 .es 文件）。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-09
 * 备注：路径只来自用户在系统窗口里的选择，界面不能指定；
 *       states.saveFile 与 states.loadFile 标 mainOnly，所以经网关以外壳的身份发起。
 * ------------------------------------------------------------------------
 */

#pragma once

#include "contracts/core-gateway/core-gateway.hpp"
#include "contracts/shell/file-dialog.hpp"
#include "entry/main-requests/main-request-handler.hpp"

namespace ember::win32::entry {

/** states 请求处理所需的依赖。 */
struct StateDependencies {
  contracts::CoreGateway& core;
  contracts::FileDialog& dialog;
};

/** 创建 states 模块的处理函数。 */
[[nodiscard]] MainRequestHandlers createStateHandlers(StateDependencies dependencies);

}  // namespace ember::win32::entry
