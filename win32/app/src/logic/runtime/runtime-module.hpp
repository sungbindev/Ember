/*
 * ------------------------------------------------------------------------
 * 名称：runtime-module.hpp
 * 说明：运行模块在外壳里的登记项：显示区（画面）、底部面板的“运行”（系统栏左侧的运行按钮，图标实时显示运行状态）、命令与默认快捷键、“文件”与“机器”菜单、系统栏项（主机型号、ROM 版本、卡带、mapper 插件）、拖入卡带的处理与常驻部分。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-20
 * 备注：登记项都绑定同一个控制器，由组装根创建并传入；规则见 docs/05-界面.md 第 3、4.1、5、6 节。
 *       “机器”菜单的第一项“内建机型”（名称固定）只列程序里有实现且 ROM 目录里扫描到可用 ROM 的整机机型，
 *       没有 ROM、暂未支持的不显示；已选的一项前面打对勾，点一项就记住它并直接开机；没有经典 FC（经典 FC 按卡带开机，打开卡带即选中；卡带插进通电中的 Bit 79 时选中 Bit 79）；
 *       文件菜单的“最近打开”随最近打开的清单变化，没有记录时置灰；“导出游戏包”没有卡带时置灰。
 *       快捷键：打开卡带 Ctrl+O，开机或断电 Ctrl+F9，暂停或继续 Ctrl+F8，
 *       软复位 Ctrl+F7，硬复位 Ctrl+Shift+F7，彩色显示 Ctrl+F12（只在中华学习机开机时出现，快捷键也只在它出现时响应）。
 *       “BASIC 版本”子菜单（BS.2A / BS PLUS 单选）只在裕兴 BS2in1 开机时出现，选中后通电时断电重开生效。
 * ------------------------------------------------------------------------
 */

#pragma once

#include "contracts/shell/shell-registry.hpp"
#include "logic/runtime/runtime-controller.hpp"

namespace ember::win32::logic {

/** 底部面板“运行”页签的标识。 */
inline constexpr const char* kRuntimePanelId = "runtime.panel";
/** “释放鼠标”命令：默认快捷键是按下滚轮键，可在快捷键设置里改成双击右键或键盘快捷键。 */
inline constexpr const char* kRuntimeReleaseMouseCommand = "runtime.releaseMouse";
/** “设置”菜单里“调速”子菜单的标识，以及“加速”“减速”“原速”“显示帧率”命令的标识。 */
inline constexpr const char* kSpeedSubmenuId = "speed.menu";
inline constexpr const char* kSpeedUpCommand = "speed.up";
inline constexpr const char* kSpeedDownCommand = "speed.down";
inline constexpr const char* kSpeedResetCommand = "speed.reset";
inline constexpr const char* kShowFpsCommand = "speed.showFps";

/** 创建运行模块的登记项；控制器必须比登记表活得久。 */
[[nodiscard]] contracts::ShellModule createRuntimeModule(RuntimeController& controller);

/**
 * 创建“设置→调速（含加速、减速、原速）、显示帧率”的登记项（模块名 speed）；用同一个控制器，登记在各模块之后、外壳自己的“画面尺寸”等之前，
 * 菜单里排在“mapper 插件”与“画面尺寸”之间。默认快捷键：加速 Ctrl+=，减速 Ctrl+-，原速 Ctrl+0，显示帧率 Ctrl+Shift+F。
 */
[[nodiscard]] contracts::ShellModule createRuntimeSpeedModule(RuntimeController& controller);

}  // namespace ember::win32::logic
