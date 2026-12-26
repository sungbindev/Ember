/*
 * ------------------------------------------------------------------------
 * 名称：shell-module.cpp
 * 说明：外壳自己的登记项的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-19
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "logic/shell/shell-module.hpp"

#include "logic/shell/language-rules.hpp"
#include "logic/shell/shell-registry-builder.hpp"
#include "shared/i18n/i18n.hpp"

namespace ember::win32::logic {

using ::ember::i18n::trNoop;

using ::ember::i18n::tr;

namespace {

/** “电视皮肤”子菜单的排序值是 1，这两个菜单项排在它后面。 */
constexpr int kAfterSkinMenuOrder = 2;

/** 电视效果在菜单里显示的名字。 */
const char* tvEffectLabel(shared::TvEffect effect) {
  switch (effect) {
    case shared::TvEffect::Off: return tr("关");
    case shared::TvEffect::ScanlinesSoft: return tr("扫描线（柔和）");
    case shared::TvEffect::Scanlines: return tr("扫描线（标准）");
    case shared::TvEffect::Ntsc: return tr("NTSC 电视");
    case shared::TvEffect::Pal: return tr("PAL 电视");
    case shared::TvEffect::Crt: return tr("显像管（曲面）");
    case shared::TvEffect::CrtFlat: return tr("显像管（平面）");
  }
  return tr("关");
}

}  // namespace

contracts::ShellModule createShellModule(const contracts::ShellStateService& state) {
  using contracts::ShellApi;
  using contracts::ShellCommandDefinition;
  using contracts::ShellMenuItemDefinition;
  using contracts::ShellViewState;

  contracts::ShellModule module;
  module.name = kShellNamespace;

  ShellCommandDefinition quit;
  quit.id = kShellQuitCommand;
  quit.title = [] { return std::string(tr("退出")); };
  quit.run = [](ShellApi& shell) { shell.quit(); };
  module.commands.push_back(std::move(quit));

  ShellCommandDefinition fullScreen;
  fullScreen.id = kShellFullScreenCommand;
  fullScreen.title = [] { return std::string(tr("全屏")); };
  fullScreen.defaultShortcut = "Ctrl+F11";
  fullScreen.run = [](ShellApi& shell) { shell.toggleFullScreen(); };
  fullScreen.checked = [](const ShellViewState& view) { return view.fullScreen; };
  module.commands.push_back(std::move(fullScreen));

  ShellCommandDefinition alwaysOnTop;
  alwaysOnTop.id = kShellAlwaysOnTopCommand;
  alwaysOnTop.title = [] { return std::string(tr("窗口始终置顶")); };
  alwaysOnTop.run = [](ShellApi& shell) { shell.toggleAlwaysOnTop(); };
  alwaysOnTop.checked = [](const ShellViewState& view) { return view.alwaysOnTop; };
  module.commands.push_back(std::move(alwaysOnTop));

  // “画面比例”子菜单：8:7 与 4:3 二选一，选中的打对勾，取值保存在界面状态里；画面相关的一组排在这里，前面有分隔线
  ShellMenuItemDefinition screenAspectItem;
  screenAspectItem.menu = "settings";
  screenAspectItem.separatorBefore = true;
  screenAspectItem.submenu = contracts::ShellSubmenuDefinition{kShellScreenAspectSubmenu, trNoop("画面比例"), [&state] {
    const shared::ScreenAspect current = state.get().layout.screenAspect;
    std::vector<contracts::ShellSubmenuEntry> entries;
    const auto add = [&entries, current](const char* id, const char* label, shared::ScreenAspect aspect) {
      contracts::ShellSubmenuEntry entry;
      entry.id = id;
      entry.label = label;
      entry.checked = current == aspect;
      entry.run = [aspect](ShellApi& shell) { shell.setScreenAspect(aspect); };
      entries.push_back(std::move(entry));
    };
    add("8:7", tr("8:7（像素原始比例）"), shared::ScreenAspect::Ratio8x7);
    add("4:3", tr("4:3（电视）"), shared::ScreenAspect::Ratio4x3);
    return entries;
  }};
  module.menuItems.push_back(std::move(screenAspectItem));

  // “画面尺寸”子菜单：按下的那一刻把窗口调成相应大小并记住选择，选中的打对勾，取值保存在界面状态里
  ShellMenuItemDefinition screenSizeItem;
  screenSizeItem.menu = "settings";
  screenSizeItem.submenu = contracts::ShellSubmenuDefinition{kShellScreenSizeSubmenu, trNoop("画面尺寸"), [&state] {
    const std::optional<int> current = state.get().layout.screenSize;
    std::vector<contracts::ShellSubmenuEntry> entries;
    for (int multiple = shared::kMinScreenSize; multiple <= shared::kMaxScreenSize; ++multiple) {
      contracts::ShellSubmenuEntry entry;
      entry.id = std::to_string(multiple) + "x";
      entry.label = entry.id;
      entry.checked = current == multiple;
      entry.run = [multiple](ShellApi& shell) { shell.setScreenSize(multiple); };
      entries.push_back(std::move(entry));
    }
    return entries;
  }};
  module.menuItems.push_back(std::move(screenSizeItem));

  // “画面色彩”子菜单：彩色、绿屏、黑白三选一，选中的打对勾，取值保存在界面状态里
  ShellMenuItemDefinition screenColorItem;
  screenColorItem.menu = "settings";
  screenColorItem.submenu = contracts::ShellSubmenuDefinition{kShellScreenColorSubmenu, trNoop("画面色彩"), [&state] {
    const shared::ScreenColor current = state.get().layout.screenColor;
    std::vector<contracts::ShellSubmenuEntry> entries;
    const auto add = [&entries, current](const char* id, const char* label, shared::ScreenColor color) {
      contracts::ShellSubmenuEntry entry;
      entry.id = id;
      entry.label = label;
      entry.checked = current == color;
      entry.run = [color](ShellApi& shell) { shell.setScreenColor(color); };
      entries.push_back(std::move(entry));
    };
    add("color", tr("彩色"), shared::ScreenColor::Color);
    add("green", tr("绿屏"), shared::ScreenColor::Green);
    add("gray", tr("黑白"), shared::ScreenColor::Gray);
    return entries;
  }};
  module.menuItems.push_back(std::move(screenColorItem));

  // “画面效果”子菜单：像素与平滑二选一，选中的打对勾，取值保存在界面状态里
  ShellMenuItemDefinition screenFilterItem;
  screenFilterItem.menu = "settings";
  screenFilterItem.submenu = contracts::ShellSubmenuDefinition{kShellScreenFilterSubmenu, trNoop("画面效果"), [&state] {
    const shared::ScreenFilter current = state.get().layout.screenFilter;
    std::vector<contracts::ShellSubmenuEntry> entries;
    const auto add = [&entries, current](const char* id, const char* label, shared::ScreenFilter filter) {
      contracts::ShellSubmenuEntry entry;
      entry.id = id;
      entry.label = label;
      entry.checked = current == filter;
      entry.run = [filter](ShellApi& shell) { shell.setScreenFilter(filter); };
      entries.push_back(std::move(entry));
    };
    add("pixel", tr("像素"), shared::ScreenFilter::Pixel);
    add("smooth", tr("平滑"), shared::ScreenFilter::Smooth);
    return entries;
  }};
  module.menuItems.push_back(std::move(screenFilterItem));

  // “电视效果”子菜单：关与六种扫描线、显像管效果，
  // 按 kTvEffects 的顺序，选中的打对勾，取值保存在界面状态里
  ShellMenuItemDefinition tvEffectItem;
  tvEffectItem.menu = "settings";
  tvEffectItem.submenu = contracts::ShellSubmenuDefinition{kShellTvEffectSubmenu, trNoop("电视效果"), [&state] {
    const shared::TvEffect current = state.get().layout.tvEffect;
    std::vector<contracts::ShellSubmenuEntry> entries;
    for (const shared::TvEffect effect : shared::kTvEffects) {
      contracts::ShellSubmenuEntry entry;
      entry.id = shared::tvEffectName(effect);
      entry.label = tvEffectLabel(effect);
      entry.checked = current == effect;
      entry.run = [effect](ShellApi& shell) { shell.setTvEffect(effect); };
      entries.push_back(std::move(entry));
    }
    return entries;
  }};
  module.menuItems.push_back(std::move(tvEffectItem));

  // “电视皮肤”子菜单（skins 模块，排序值 1）
  // 要紧跟在电视效果后面，所以全屏与窗口始终置顶的排序值是 2；全屏前面有分隔线，与画面设置分组
  ShellMenuItemDefinition fullScreenItem;
  fullScreenItem.menu = "settings";
  fullScreenItem.command = kShellFullScreenCommand;
  fullScreenItem.order = kAfterSkinMenuOrder;
  fullScreenItem.separatorBefore = true;
  module.menuItems.push_back(std::move(fullScreenItem));

  ShellMenuItemDefinition alwaysOnTopItem;
  alwaysOnTopItem.menu = "settings";
  alwaysOnTopItem.command = kShellAlwaysOnTopCommand;
  alwaysOnTopItem.order = kAfterSkinMenuOrder;
  module.menuItems.push_back(std::move(alwaysOnTopItem));

  ShellMenuItemDefinition quitItem;
  quitItem.menu = "file";
  quitItem.command = kShellQuitCommand;
  quitItem.separatorBefore = true;
  module.menuItems.push_back(std::move(quitItem));
  return module;
}

}  // namespace ember::win32::logic
