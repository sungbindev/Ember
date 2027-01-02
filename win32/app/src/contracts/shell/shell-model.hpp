/*
 * ------------------------------------------------------------------------
 * 名称：shell-model.hpp
 * 说明：外壳的界面模型与外壳依赖的端口：界面层从模型取菜单、面板按钮、状态项与标题栏项的当前内容，并把用户的操作（选菜单项、点面板按钮、按快捷键、拖入文件）交回模型；
 *       模型依赖的窗口控制、对话框与通知由端口抽象，窗口与控件的具体实现在界面层与平台层。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-29
 * 备注：模型不含任何控件与系统类型；模型内容变化（命令状态、面板展开、模块状态）时调用 setOnChanged 设置的回调，界面据此重新读取并重画。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "contracts/shell/shell-registry.hpp"

namespace ember::win32::contracts {

/** 菜单里的一项（已经算好名称、勾选与可用状态）。 */
struct ShellMenuEntry {
  /** 标识：命令的标识，或“子菜单标识.项标识”；选中时传回模型。 */
  std::string id;
  std::string label;
  std::string shortcut;
  std::string hint;
  bool disabled{false};
  std::optional<bool> checked;
  /** 单选项：选中后关闭菜单。 */
  bool radio{false};
  bool separatorBefore{false};
  std::string mnemonic;
  /** 分组标题（不可选中）。 */
  bool heading{false};
  /** 并排选项（与上一个并排选项同一行）。 */
  bool chip{false};
  /** 从本项开始另起一行；只用于并排选项。 */
  bool chipBreakBefore{false};
  /** 说明块：占满整行的提示框（Callout 样式），不能选中。 */
  bool note{false};
  /** 子菜单的项；非空时这一项是子菜单。 */
  std::vector<ShellMenuEntry> items;
};

/** 菜单栏里的一个菜单。 */
struct ShellMenuModel {
  std::string id;
  std::string label;
  char mnemonic{0};
  std::vector<ShellMenuEntry> items;
};

/** 系统栏左侧的面板按钮。 */
struct ShellPanelButton {
  std::string id;
  std::string title;
  ShellIcon icon{ShellIcon::PlayerPlay};
  ShellTone tone{ShellTone::Normal};
  /** 悬停提示。 */
  std::string hint;
  /** 面板开着并停在这个页签时为按下状态。 */
  bool pressed{false};
  std::optional<ShellPanelLamp> lamp;
  /** 右键菜单的项（已经算好名称与可用状态，选中时用 selectMenuItem）；没有时右键不弹菜单。 */
  std::vector<ShellMenuEntry> menu;
};

/** 状态项此刻的内容。 */
struct ShellStatusItemModel {
  std::string id;
  std::string text;
  std::string title;
  ShellTone tone{ShellTone::Normal};
  bool clickable{false};
  bool secondary{false};
  /** 图标帧：空是没有图标；多帧是动画，界面层循环播放。 */
  std::vector<ShellIcon> icons;
  /** 点击时在状态项上方弹出面板（内容由界面层按标识提供），而不是调用 clickStatusItem。 */
  bool hasPopup{false};
  /** 文字前的小标签（如软驱的“A:”）。 */
  std::string label;
};

/** 标题栏项此刻的内容。 */
struct ShellTitleBarItemModel {
  std::string id;
  std::string text;
  std::string hint;
  /** 有值时只显示成进度条（从 0 到 1），百分比等写在 hint 里，不是按钮。 */
  std::optional<double> progress;
};

/** 展开着的底部面板。 */
struct ShellOpenPanel {
  std::string id;
  std::string title;
  /** 面板标题栏是否有“自动收缩”开关，以及开关是否开着。 */
  bool autoCollapse{false};
  bool autoCollapseOn{false};
};

/** 外壳的界面模型。 */
class ShellModel {
 public:
  virtual ~ShellModel() = default;

  /** 菜单栏的菜单；没有任何项的菜单不在里面。 */
  [[nodiscard]] virtual std::vector<ShellMenuModel> menus() = 0;
  /** 选中了菜单项（标识见 ShellMenuEntry::id）。 */
  virtual void selectMenuItem(const std::string& itemId) = 0;
  /** Alt 加助记字母对应的菜单标识；字母不是菜单的助记字母或这个菜单没有项时没有值。 */
  [[nodiscard]] virtual std::optional<std::string> menuForShortcut(const std::string& shortcut) = 0;
  /** 把按键（Windows 虚拟键码，修饰键为 Shift=1、Ctrl=2、Alt=4 的位和）写成快捷键文字，如 Ctrl+O；不是合法的快捷键时没有值。 */
  [[nodiscard]] virtual std::optional<std::string> shortcutFromKey(int virtualKey, unsigned modifiers) const = 0;
  /** 快捷键文字里是否含 Ctrl 或 Alt；焦点在文字输入控件上时，不含的快捷键不触发，保证输入框还能打字。 */
  [[nodiscard]] virtual bool shortcutHasCtrlOrAlt(const std::string& shortcut) const = 0;
  /**
   * 按了快捷键：找到命令并执行。
   * @param shortcut 快捷键文字，如 Ctrl+F9。
   * @returns 是否有可用的命令认领了这个快捷键；命令置灰时不认领，按键照常交给机器。
   */
  virtual bool runShortcut(const std::string& shortcut) = 0;
  /**
   * 触发命令的快捷键松开了：命令登记了 release（如按键映射）就执行它，不看命令是否可用；
   * 没有命令用这个快捷键或命令没有 release 时什么都不做。
   */
  virtual void releaseShortcut(const std::string& shortcut) = 0;
  /** 这个快捷键是否已登记给某条命令且命令可用（与 runShortcut 的认领条件相同）。 */
  [[nodiscard]] virtual bool isShortcutRegistered(const std::string& shortcut) const = 0;

  [[nodiscard]] virtual std::vector<ShellPanelButton> panelButtons() = 0;
  [[nodiscard]] virtual std::vector<ShellStatusItemModel> statusItems(bool alignEnd) = 0;
  [[nodiscard]] virtual std::vector<ShellTitleBarItemModel> titleBarItems() = 0;
  virtual void clickStatusItem(const std::string& itemId) = 0;
  virtual void clickTitleBarItem(const std::string& itemId) = 0;

  /** 展开着的面板；没有展开时没有值。 */
  [[nodiscard]] virtual std::optional<ShellOpenPanel> openPanel() const = 0;
  virtual void togglePanel(const std::string& panelId) = 0;
  virtual void closePanel() = 0;
  /** 切换面板的“自动收缩”开关并保存。 */
  virtual void setPanelAutoCollapse(const std::string& panelId, bool on) = 0;
  /** 点在面板之外：展开着的面板的“自动收缩”开着就收起。 */
  virtual void pressedOutsidePanel() = 0;

  [[nodiscard]] virtual bool fullScreen() const = 0;
  /** 拖入窗口的文件（UTF-8 路径）：登记后按扩展名交给认领它的处理项，没有处理项认领的用通知说明。 */
  virtual void dropFiles(const std::vector<std::string>& paths) = 0;

  /** 设置内容变化时的回调；界面据此重新读取并重画。 */
  virtual void setOnChanged(std::function<void()> handler) = 0;
};

/** 窗口控制：全屏、置顶、画面尺寸、画面比例、画面色彩与退出，由窗口所在的层实现。 */
class ShellWindowControl {
 public:
  virtual ~ShellWindowControl() = default;
  virtual void toggleFullScreen() = 0;
  virtual void toggleAlwaysOnTop() = 0;
  /** 把窗口调成画面为整数倍尺寸的大小。 */
  virtual void setScreenSize(int multiple) = 0;
  /** 设置画面比例并保存。 */
  virtual void setScreenAspect(shared::ScreenAspect aspect) = 0;
  /** 设置画面色彩并保存。 */
  virtual void setScreenColor(shared::ScreenColor color) = 0;
  /** 设置画面效果（像素或平滑）并保存。 */
  virtual void setScreenFilter(shared::ScreenFilter filter) = 0;
  /** 设置电视效果并保存。 */
  virtual void setTvEffect(shared::TvEffect effect) = 0;
  virtual void quit() = 0;
};

/** 对话框的打开者：打开（或聚焦已有的）对话框、关闭对话框、告知对话框是否开着，由界面层实现。 */
class ShellDialogOpener {
 public:
  virtual ~ShellDialogOpener() = default;
  virtual void openDialog(const std::string& dialogId) = 0;
  /** 关闭对话框；没有打开时什么都不做。 */
  virtual void closeDialog(const std::string& dialogId) = 0;
  [[nodiscard]] virtual bool isOpen(const std::string& dialogId) const = 0;
};

/** 通知的发出者，由界面层实现。 */
class ShellNotifier {
 public:
  virtual ~ShellNotifier() = default;
  virtual void notify(const std::string& text, NotificationLevel level, NotificationAction action = {}) = 0;
};

}  // namespace ember::win32::contracts
