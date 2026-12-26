/*
 * ------------------------------------------------------------------------
 * 名称：preferences-module.cpp
 * 说明：首选项模块登记项的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-20
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "logic/preferences/preferences-module.hpp"

#include "shared/i18n/i18n.hpp"





namespace ember::win32::logic {

using ::ember::i18n::tr;

using ::ember::i18n::trNoop;

namespace {

constexpr const char* kTitle = trNoop("首选项");
/** 打开时的内容区大小与最小大小（逻辑像素）：固定值，不按内容算，内容放不下时出滚动条。 */
constexpr int kInitialWidth = 640;
constexpr int kInitialHeight = 460;
constexpr int kMinimumWidth = 480;
constexpr int kMinimumHeight = 240;

}  // namespace

contracts::ShellModule createPreferencesModule(PreferencesController& preferences, UserDataController& userData) {
  contracts::ShellModule module;
  module.name = "preferences";

  contracts::ShellDialogDefinition dialog;
  dialog.id = kPreferencesDialogId;
  dialog.title = kTitle;
  dialog.width = kInitialWidth;
  dialog.height = kInitialHeight;
  dialog.minWidth = kMinimumWidth;
  dialog.minHeight = kMinimumHeight;
  dialog.modeless = true;
  dialog.aboveMain = true;
  module.dialogs.push_back(std::move(dialog));

  contracts::ShellCommandDefinition open;
  open.id = kPreferencesOpenCommand;
  open.title = [] { return std::string(tr(kTitle)); };
  open.defaultShortcut = "Ctrl+,";
  open.run = [](contracts::ShellApi& shell) { shell.openDialog(kPreferencesDialogId); };
  module.commands.push_back(std::move(open));

  contracts::ShellMenuItemDefinition item;
  item.menu = "settings";
  item.command = kPreferencesOpenCommand;
  module.menuItems.push_back(std::move(item));

  module.attach = [&preferences, &userData](contracts::ShellApi& shell) -> std::function<void()> {
    auto stopPreferences = preferences.attach(shell);
    auto stopUserData = userData.attach(shell);
    return [stopPreferences = std::move(stopPreferences), stopUserData = std::move(stopUserData)] {
      stopPreferences();
      stopUserData();
    };
  };
  return module;
}

}  // namespace ember::win32::logic
