/*
 * ------------------------------------------------------------------------
 * 名称：modem-module.hpp
 * 说明：电话线模块在外壳里的登记项：常驻部分（读取电话线并保持最新）。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：没有对话框、命令与菜单项：电话线设置在首选项的“调制解调器”分组里（内容是 ui/modem/phone-line-content，经组装根接进首选项）；规则见 docs/05-界面.md 第 4.5 节。
 * ------------------------------------------------------------------------
 */

#pragma once

#include "contracts/shell/shell-registry.hpp"
#include "logic/modem/phone-line-controller.hpp"

namespace ember::win32::logic {

/** 创建电话线模块的登记项；控制器必须比登记表活得久。 */
[[nodiscard]] contracts::ShellModule createModemModule(PhoneLineController& controller);

}  // namespace ember::win32::logic
