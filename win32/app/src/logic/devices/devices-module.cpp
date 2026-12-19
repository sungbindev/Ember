/*
 * ------------------------------------------------------------------------
 * 名称：devices-module.cpp
 * 说明：设备接入模块登记项的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-07
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "logic/devices/devices-module.hpp"

#include "shared/i18n/i18n.hpp"





namespace ember::win32::logic {

using ::ember::i18n::tr;

using ::ember::i18n::trNoop;

namespace {

constexpr const char* kTitle = trNoop("设备接入");

}  // namespace

contracts::ShellModule createDevicesModule(DeviceSettingsController& controller) {
  contracts::ShellModule module;
  module.name = "devices";

  contracts::ShellDialogDefinition dialog;
  dialog.id = kDeviceSettingsDialogId;
  dialog.title = kTitle;
  dialog.fitMinWidth = true;
  dialog.fitMinHeight = true;
  module.dialogs.push_back(std::move(dialog));

  contracts::ShellCommandDefinition open;
  open.id = kDeviceSettingsOpenCommand;
  open.title = [] { return std::string(tr(kTitle)); };
  open.run = [](contracts::ShellApi& shell) { shell.openDialog(kDeviceSettingsDialogId); };
  module.commands.push_back(std::move(open));

  contracts::ShellMenuItemDefinition item;
  item.menu = "settings";
  item.command = kDeviceSettingsOpenCommand;
  module.menuItems.push_back(std::move(item));

  module.attach = [&controller](contracts::ShellApi& shell) { return controller.attach(shell); };
  return module;
}

}  // namespace ember::win32::logic
