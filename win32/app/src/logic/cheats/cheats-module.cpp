/*
 * ------------------------------------------------------------------------
 * 名称：cheats-module.cpp
 * 说明：金手指模块登记项的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-10
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "logic/cheats/cheats-module.hpp"

#include "shared/i18n/i18n.hpp"

namespace ember::win32::logic {

using ::ember::i18n::tr;
using ::ember::i18n::trNoop;

namespace {

/** 对话框内容区的初始大小与最小大小（逻辑像素）。 */
constexpr int kDialogWidth = 680;
constexpr int kDialogHeight = 540;
constexpr int kDialogMinWidth = 560;
constexpr int kDialogMinHeight = 420;

constexpr const char* kTitle = trNoop("金手指");
constexpr const char* kAddTitle = trNoop("添加金手指");
constexpr const char* kEditTitle = trNoop("编辑金手指");
constexpr const char* kToggleTitle = trNoop("启用金手指");

}  // namespace

contracts::ShellModule createCheatsModule(CheatsController& controller) {
  contracts::ShellModule module;
  module.name = "cheats";

  contracts::ShellDialogDefinition dialog;
  dialog.id = kCheatsDialogId;
  dialog.title = kTitle;
  dialog.width = kDialogWidth;
  dialog.height = kDialogHeight;
  dialog.minWidth = kDialogMinWidth;
  dialog.minHeight = kDialogMinHeight;
  dialog.modeless = true;
  dialog.aboveMain = true;
  module.dialogs.push_back(std::move(dialog));

  // 添加与编辑用同一个内容，对话框大小按内容算
  contracts::ShellDialogDefinition add;
  add.id = kCheatsAddDialogId;
  add.title = kAddTitle;
  add.fitMinWidth = true;
  add.fitMinHeight = true;
  add.modeless = true;
  add.aboveMain = true;
  module.dialogs.push_back(std::move(add));
  contracts::ShellDialogDefinition edit;
  edit.id = kCheatsEditDialogId;
  edit.title = kEditTitle;
  edit.fitMinWidth = true;
  edit.fitMinHeight = true;
  edit.modeless = true;
  edit.aboveMain = true;
  module.dialogs.push_back(std::move(edit));

  contracts::ShellCommandDefinition open;
  open.id = kCheatsOpenCommand;
  open.title = [] { return std::string(tr(kTitle)); };
  open.run = [](contracts::ShellApi& shell) { shell.openDialog(kCheatsDialogId); };
  module.commands.push_back(std::move(open));

  contracts::ShellCommandDefinition toggle;
  toggle.id = kCheatsToggleCommand;
  toggle.title = [] { return std::string(tr(kToggleTitle)); };
  toggle.run = [&controller](contracts::ShellApi&) { controller.toggleMaster(); };
  toggle.checked = [&controller](const contracts::ShellViewState&) { return controller.masterEnabled(); };
  module.commands.push_back(std::move(toggle));

  contracts::ShellMenuItemDefinition openItem;
  openItem.menu = "machine";
  openItem.command = kCheatsOpenCommand;
  openItem.separatorBefore = true;
  module.menuItems.push_back(std::move(openItem));

  contracts::ShellMenuItemDefinition toggleItem;
  toggleItem.menu = "machine";
  toggleItem.command = kCheatsToggleCommand;
  module.menuItems.push_back(std::move(toggleItem));

  module.attach = [&controller](contracts::ShellApi& shell) { return controller.attach(shell); };
  return module;
}

}  // namespace ember::win32::logic
