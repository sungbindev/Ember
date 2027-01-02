/*
 * ------------------------------------------------------------------------
 * 名称：filemanager-module.cpp
 * 说明：媒体库模块登记项的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-25
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "logic/filemanager/filemanager-module.hpp"

#include "shared/i18n/i18n.hpp"





namespace ember::win32::logic {

using ::ember::i18n::tr;

using ::ember::i18n::trNoop;

namespace {

/** 对话框内容区的初始宽度、初始高度与最小高度（逻辑像素）；最小宽度按内容算：只显示资源管理器时就是它的最小宽度，展开镜像内容后窗口会变宽。 */
constexpr int kDialogWidth = 260;
constexpr int kDialogHeight = 560;
constexpr int kDialogMinHeight = 360;

constexpr const char* kTitle = trNoop("媒体库");
/** “文件”菜单里这一项的助记字母。 */
constexpr const char* kMnemonic = "L";

}  // namespace

contracts::ShellModule createFileManagerModule(FileManagerController& controller) {
  contracts::ShellModule module;
  module.name = "filemanager";

  contracts::ShellDialogDefinition dialog;
  dialog.id = kFileManagerDialogId;
  dialog.title = kTitle;
  dialog.width = kDialogWidth;
  dialog.height = kDialogHeight;
  dialog.minHeight = kDialogMinHeight;
  dialog.fitMinWidth = true;
  dialog.modeless = true;
  dialog.dockLeft = true;
  module.dialogs.push_back(std::move(dialog));

  // 菜单项是开关：开着时打对号，再点一次关闭
  contracts::ShellCommandDefinition open;
  open.id = kFileManagerOpenCommand;
  open.title = [] { return std::string(tr(kTitle)); };
  open.run = [](contracts::ShellApi& shell) { shell.toggleDialog(kFileManagerDialogId); };
  open.checked = [](const contracts::ShellViewState& view) { return view.openDialogs.count(kFileManagerDialogId) != 0; };
  module.commands.push_back(std::move(open));

  contracts::ShellMenuItemDefinition item;
  item.menu = "file";
  item.command = kFileManagerOpenCommand;
  item.mnemonic = kMnemonic;
  item.separatorBefore = true;
  module.menuItems.push_back(std::move(item));

  module.attach = [&controller](contracts::ShellApi& shell) { return controller.attach(shell); };
  return module;
}

}  // namespace ember::win32::logic
