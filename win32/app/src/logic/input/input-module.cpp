/*
 * ------------------------------------------------------------------------
 * 名称：input-module.cpp
 * 说明：输入模块登记项的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-20
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "logic/input/input-module.hpp"

#include "shared/i18n/i18n.hpp"





namespace ember::win32::logic {

using ::ember::i18n::tr;

using ::ember::i18n::trNoop;

namespace {

constexpr const char* kTitle = trNoop("手柄设置");

}  // namespace

contracts::ShellModule createInputModule(GamepadSettingsController& controller) {
  contracts::ShellModule module;
  module.name = "input";

  contracts::ShellDialogDefinition dialog;
  dialog.id = kGamepadSettingsDialogId;
  dialog.title = kTitle;
  dialog.fitMinWidth = true;
  dialog.fitMinHeight = true;
  module.dialogs.push_back(std::move(dialog));

  contracts::ShellCommandDefinition open;
  open.id = kGamepadSettingsOpenCommand;
  open.title = [] { return std::string(tr(kTitle)); };
  open.run = [](contracts::ShellApi& shell) { shell.openDialog(kGamepadSettingsDialogId); };
  module.commands.push_back(std::move(open));

  contracts::ShellMenuItemDefinition item;
  item.menu = "settings";
  item.command = kGamepadSettingsOpenCommand;
  item.separatorBefore = true;
  module.menuItems.push_back(std::move(item));

  module.attach = [&controller](contracts::ShellApi& shell) { return controller.attach(shell); };
  return module;
}

}  // namespace ember::win32::logic
