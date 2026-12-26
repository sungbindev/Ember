/*
 * ------------------------------------------------------------------------
 * 名称：cheats-module.hpp
 * 说明：金手指模块在外壳里的登记项：“金手指”对话框、
 *       打开它的命令与“机器”菜单里的菜单项、“启用金手指”总开关（勾选项），
 *       加上常驻部分（读取金手指并保持最新，让菜单里的勾选跟随总开关）。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-10
 * 备注：对话框是独立的系统窗口，同一时间只开一个；控制器由组装根创建并传入，
 *       对话框内容控件与登记项共用；规则见 docs/05-界面.md 第 4.9 节。
 * ------------------------------------------------------------------------
 */

#pragma once

#include "contracts/shell/shell-registry.hpp"
#include "logic/cheats/cheats-controller.hpp"

namespace ember::win32::logic {

/** “金手指”对话框的标识。 */
inline constexpr const char* kCheatsDialogId = "cheats.manager";
/** 打开金手指对话框的命令。 */
inline constexpr const char* kCheatsOpenCommand = "cheats.open";
/** 切换金手指总开关的命令。 */
inline constexpr const char* kCheatsToggleCommand = "cheats.toggleEnabled";

/** 创建金手指模块的登记项；控制器必须比登记表活得久。 */
[[nodiscard]] contracts::ShellModule createCheatsModule(CheatsController& controller);

}  // namespace ember::win32::logic
