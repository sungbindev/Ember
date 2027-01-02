/*
 * ------------------------------------------------------------------------
 * 名称：skin-module.cpp
 * 说明：电视皮肤模块登记项的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-20
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "logic/skins/skin-module.hpp"

#include <algorithm>
#include <string>
#include <vector>

#include "shared/i18n/i18n.hpp"

namespace ember::win32::logic {

using ::ember::i18n::tr;
using ::ember::i18n::trNoop;

namespace {

constexpr const char* kTitle = trNoop("电视皮肤");
constexpr const char* kManageLabel = trNoop("添加与设置皮肤");
constexpr const char* kNoneEntryId = "none";
constexpr const char* kManageEntryId = "manage";
/**
 * 对话框内容区的初始大小与最小大小（逻辑像素）：
 * 左边一列是列表与设置，右边是预览；默认就用最小大小。
 */
constexpr int kDialogWidth = 780;
constexpr int kDialogHeight = 680;
constexpr int kDialogMinWidth = kDialogWidth;
constexpr int kDialogMinHeight = kDialogHeight;

}  // namespace

contracts::ShellModule createSkinModule(SkinController& controller) {
  contracts::ShellModule module;
  module.name = "skins";

  contracts::ShellDialogDefinition dialog;
  dialog.id = kSkinManagerDialogId;
  dialog.title = kTitle;
  dialog.width = kDialogWidth;
  dialog.height = kDialogHeight;
  dialog.minWidth = kDialogMinWidth;
  dialog.minHeight = kDialogMinHeight;
  dialog.modeless = true;
  dialog.aboveMain = true;
  module.dialogs.push_back(std::move(dialog));

  contracts::ShellCommandDefinition open;
  open.id = kSkinManagerOpenCommand;
  open.title = [] { return std::string(tr(kManageLabel)); };
  open.run = [](contracts::ShellApi& shell) { shell.openDialog(kSkinManagerDialogId); };
  module.commands.push_back(std::move(open));

  // “电视皮肤”子菜单：无与全部皮肤单选，最后是进入对话框的入口
  contracts::ShellMenuItemDefinition item;
  item.menu = "settings";
  item.submenu = contracts::ShellSubmenuDefinition{kSkinSubmenuId, kTitle, [&controller] {
    std::vector<contracts::ShellSubmenuEntry> entries;
    const std::vector<contracts::SkinListItem> skins = controller.menuSkins();
    contracts::ShellSubmenuEntry none;
    none.id = kNoneEntryId;
    none.label = tr("无");
    none.checked = std::none_of(skins.begin(), skins.end(), [](const contracts::SkinListItem& skin) { return skin.selected; });
    none.run = [&controller](contracts::ShellApi&) { controller.selectSkin(std::string{}); };
    entries.push_back(std::move(none));
    for (const contracts::SkinListItem& skin : skins) {
      contracts::ShellSubmenuEntry entry;
      entry.id = skin.id;
      entry.label = skin.name;
      entry.checked = skin.selected;
      entry.run = [&controller, id = skin.id](contracts::ShellApi&) { controller.selectSkin(id); };
      entries.push_back(std::move(entry));
    }
    contracts::ShellSubmenuEntry manage;
    manage.id = kManageEntryId;
    manage.command = kSkinManagerOpenCommand;
    manage.separatorBefore = true;
    entries.push_back(std::move(manage));
    return entries;
  }};
  // 排序值 1：shell 的菜单项排在其他模块之后，
  // 画面比例到电视效果五项是 0，全屏与置顶是 2，所以紧跟在“电视效果”后面
  item.order = 1;
  module.menuItems.push_back(std::move(item));

  module.attach = [&controller](contracts::ShellApi& shell) { return controller.attach(shell); };
  return module;
}

}  // namespace ember::win32::logic
