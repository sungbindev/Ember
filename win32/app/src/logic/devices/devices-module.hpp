/*
 * ------------------------------------------------------------------------
 * 名称：devices-module.hpp
 * 说明：设备接入模块在外壳里的登记项：“设备接入”对话框、打开它的命令与“设置”菜单里的菜单项（紧跟“手柄设置”），加上常驻部分（读取接入设置并保持最新）。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-07
 * 备注：命令没有快捷键；对话框是独立的系统窗口，同一时间只开一个；控制器由组装根创建并传入，对话框内容控件与登记项共用；规则见 docs/05-界面.md 的“设备接入”一节。
 * ------------------------------------------------------------------------
 */

#pragma once

#include "contracts/shell/shell-registry.hpp"
#include "logic/devices/device-settings-controller.hpp"

namespace ember::win32::logic {

/** “设备接入”对话框的标识。 */
inline constexpr const char* kDeviceSettingsDialogId = "devices.attachments";
/** 打开设备接入的命令。 */
inline constexpr const char* kDeviceSettingsOpenCommand = "devices.openAttachments";

/** 创建设备接入模块的登记项；控制器必须比登记表活得久。 */
[[nodiscard]] contracts::ShellModule createDevicesModule(DeviceSettingsController& controller);

}  // namespace ember::win32::logic
