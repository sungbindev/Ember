/*
 * ------------------------------------------------------------------------
 * 名称：cheat-handlers.hpp
 * 说明：cheats 模块里外壳自己处理的请求：openImportFile（弹出选择窗口，导入一个金手指文件）、
 *       openExportFile（弹出保存窗口，把这个游戏的金手指导出成文件）。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-10
 * 备注：路径只来自用户在系统窗口里的选择，界面不能指定；
 *       cheats.importFile 与 cheats.exportFile 标 mainOnly，所以经网关以外壳的身份发起。
 * ------------------------------------------------------------------------
 */

#pragma once

#include "contracts/core-gateway/core-gateway.hpp"
#include "contracts/shell/file-dialog.hpp"
#include "entry/main-requests/main-request-handler.hpp"

namespace ember::win32::entry {

/** cheats 请求处理所需的依赖。 */
struct CheatDependencies {
  contracts::CoreGateway& core;
  contracts::FileDialog& dialog;
};

/** 创建 cheats 模块的处理函数。 */
[[nodiscard]] MainRequestHandlers createCheatHandlers(CheatDependencies dependencies);

}  // namespace ember::win32::entry
