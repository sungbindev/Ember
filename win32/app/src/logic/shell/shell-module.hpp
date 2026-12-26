/*
 * ------------------------------------------------------------------------
 * 名称：shell-module.hpp
 * 说明：外壳自己的登记项：命令与菜单项（文件→退出、设置→全屏、
 *       设置→窗口始终置顶、设置→画面比例、设置→画面尺寸、设置→画面色彩）。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-19
 * 备注：外壳自己也走登记表，所以快捷键冲突、标识前缀都按同样的规则检查；底部面板没有快捷键与菜单，只经系统栏左侧的按钮展开。
 * ------------------------------------------------------------------------
 */

#pragma once

#include "contracts/shell/shell-registry.hpp"
#include "contracts/shell/shell-state-service.hpp"

namespace ember::win32::logic {

/** 外壳命令的标识。 */
inline constexpr const char* kShellQuitCommand = "shell.quit";
inline constexpr const char* kShellFullScreenCommand = "shell.toggleFullScreen";
inline constexpr const char* kShellAlwaysOnTopCommand = "shell.toggleAlwaysOnTop";
/** “设置”菜单里“画面比例”子菜单的标识。 */
inline constexpr const char* kShellScreenAspectSubmenu = "shell.screenAspect";
/** “设置”菜单里“画面尺寸”子菜单的标识。 */
inline constexpr const char* kShellScreenSizeSubmenu = "shell.screenSize";
/** “设置”菜单里“画面色彩”子菜单的标识。 */
inline constexpr const char* kShellScreenColorSubmenu = "shell.screenColor";
/** “设置”菜单里“画面效果”与“电视效果”子菜单的标识。 */
inline constexpr const char* kShellScreenFilterSubmenu = "shell.screenFilter";
inline constexpr const char* kShellTvEffectSubmenu = "shell.tvEffect";

/**
 * 外壳自己的登记项，排在各模块之前。
 * @param state 界面状态：“画面比例”“画面色彩”等子菜单的对勾取自它，引用要一直有效。
 */
[[nodiscard]] contracts::ShellModule createShellModule(const contracts::ShellStateService& state);

}  // namespace ember::win32::logic
