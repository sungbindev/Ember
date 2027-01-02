/*
 * ------------------------------------------------------------------------
 * 名称：skin-module.hpp
 * 说明：电视皮肤模块在外壳里的登记项：“电视皮肤”对话框（添加图片与设置屏幕、
 *       指示灯）、打开它的命令，以及“设置”菜单里的“电视皮肤”
 *       子菜单（无、全部皮肤，最后一项是“添加与设置皮肤”）。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-13
 * 备注：子菜单排在“电视效果”之后（shell 模块里画面相关的四个菜单项排序值更小）；命令没有快捷键；
 *       对话框是非模态的独立窗口，打开期间主窗口仍然可用，
 *       改动立即在主窗口里生效；控制器由组装根创建并传入，必须比登记表活得久。
 * ------------------------------------------------------------------------
 */

#pragma once

#include "contracts/shell/shell-registry.hpp"
#include "logic/skins/skin-controller.hpp"

namespace ember::win32::logic {

/** “电视皮肤”对话框的标识。 */
inline constexpr const char* kSkinManagerDialogId = "skins.manager";
/** 打开电视皮肤对话框的命令。 */
inline constexpr const char* kSkinManagerOpenCommand = "skins.openManager";
/** “设置”菜单里“电视皮肤”子菜单的标识。 */
inline constexpr const char* kSkinSubmenuId = "skins.tvSkin";

/** 创建电视皮肤模块的登记项。 */
[[nodiscard]] contracts::ShellModule createSkinModule(SkinController& controller);

}  // namespace ember::win32::logic
