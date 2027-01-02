/*
 * ------------------------------------------------------------------------
 * 名称：shell-view.hpp
 * 说明：外壳的界面：用控件库的窗口框架拼出标题栏与菜单、中间固定的显示区、底部面板、系统栏与通知，内容都来自外壳模型（登记表）；处理窗口级的快捷键与 Alt+助记字母、面板的自动收缩、焦点回到画面。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-16
 * 备注：规则见 docs/05-界面.md 第 2、3、5、6 节：没有活动栏、边栏、标签栏与右边栏；底部面板只经系统栏左侧的面板按钮展开，高度由内容决定，不能拖动、不保存；
 *       全屏时只显示画面（标题栏、系统栏与底部面板都隐藏）；显示区与面板内容是控件，由组装根按标识注入（界面各模块之间不互相引用）。
 *       模型变化时先标记，经 post 推迟到当前事件处理之后再重建，免得在按钮自己的点击回调里销毁按钮；每一部分内容没变时不重建（菜单打开期间状态变化不会把菜单弄关）。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "contracts/shell/shell-model.hpp"
#include "win32/ui/context-menu.hpp"
#include "win32/ui/flyout.hpp"
#include "win32/ui/notification.hpp"
#include "win32/ui/progress-bar.hpp"
#include "win32/ui/root.hpp"
#include "win32/ui/status-bar.hpp"
#include "win32/ui/tooltip.hpp"
#include "ui/shell/main-window-view.hpp"

namespace ember::win32::ui {

/** 外壳的界面。 */
class ShellView final : public contracts::ShellNotifier {
 public:
  /** 控件的工厂：每次要显示时创建一个新的。 */
  using WidgetFactory = std::function<std::unique_ptr<::win32::ui::Widget>()>;

  /**
   * @param root 窗口的根容器，通知与悬停提示要用；必须比本对象活得久。
   * @param view 主窗口的内容，必须比本对象活得久。
   * @param model 外壳模型。
   * @param post 把任务推到当前事件处理之后执行（界面线程）。
   */
  ShellView(::win32::ui::Root& root, MainWindowView& view, contracts::ShellModel& model, std::function<void(std::function<void()>)> post);
  ~ShellView() override;
  ShellView(const ShellView&) = delete;
  ShellView& operator=(const ShellView&) = delete;

  /** 设置显示区的内容（整个应用只有一个）。 */
  void setScreen(std::unique_ptr<::win32::ui::Widget> screen);
  /** 登记底部面板页签的内容工厂；面板收起时内容销毁，展开时重新创建。 */
  void setPanelContent(const std::string& panelId, WidgetFactory factory);
  /**
   * 登记状态项弹出面板的内容工厂；面板关闭后内容销毁，
   * 打开时重新创建。width 是内容的宽度（逻辑像素），
   * 0 表示用弹出面板的默认宽度，负数（kFitWidth）表示按内容自己的自然宽度定。
   */
  static constexpr double kFitWidth = -1;
  void setStatusPopupContent(const std::string& itemId, WidgetFactory factory, double width = 0);
  /** 登记把焦点还给画面区的函数：主窗口里点完鼠标、菜单关闭后调用。 */
  void setFocusScreen(std::function<void()> focus) { focusScreen_ = std::move(focus); }

  /** 立即按模型重建全部内容（启动时调用一次）。 */
  void refresh();

  /**
   * 窗口级的按键：通知面板的 Esc、Alt+助记字母打开菜单、命令的快捷键。
   * @param virtualKey Windows 虚拟键码。
   * @param modifiers 修饰键组合（Ctrl、Shift、Alt）。
   * @param repeat 是否是按住不放产生的重复事件。
   * @returns 是否已处理（已处理的按键不再交给控件）。
   */
  bool handleKeyDown(int virtualKey, unsigned modifiers, bool repeat);
  /**
   * 窗口级的按键松开：触发过快捷键的键松开时通知模型（按键映射的命令据此松开机器上的键）。
   * @returns 是否已处理（已处理的松开不再交给控件）。
   */
  bool handleKeyUp(int virtualKey);
  /** 在窗口里按下了鼠标（窗口坐标，逻辑像素）：面板的“自动收缩”据此收起面板。 */
  void handleMouseDown(::win32::ui::Point position);
  /** 在窗口里松开了鼠标：焦点还给画面区（焦点在文字输入控件上、菜单打开着时不还）。 */
  void handleMouseUp();

  /** 全屏时只显示画面。 */
  void setFullScreen(bool fullScreen);

  [[nodiscard]] ::win32::ui::NotificationCenter& notifications() { return *center_; }
  [[nodiscard]] ::win32::ui::MenuBar* menuBar() const { return menuBar_; }

  // ---- ShellNotifier ----
  void notify(const std::string& text, contracts::NotificationLevel level, contracts::NotificationAction action) override;

 private:
  void scheduleRefresh();
  void rebuildMenus();
  void rebuildStatusBar();
  /** 状态项的弹出面板（如打印机图标）：关着就在状态项上方打开，开着就关闭。 */
  void toggleStatusPopup(const std::string& itemId, ::win32::ui::Widget& item);
  /** 关闭状态项的弹出面板并销毁它的内容。 */
  void closeStatusPopup();
  /** 弹出面板开着时，触发它的状态项保持按下状态（同通知按钮），其余状态项恢复。 */
  void syncStatusPopupPressed();
  /** 右键点系统栏里的面板按钮：在鼠标位置弹出该按钮登记的右键菜单（每次现取，名称与可用状态随模块状态变化）。 */
  void showPanelButtonMenu(const std::string& panelId, ::win32::ui::Point position);
  /** 状态项动画换帧：定时器到点时调用。 */
  void advanceStatusAnim();
  void rebuildTitleBarItems();
  void rebuildPanel();
  void applyFullScreen();

  ::win32::ui::Root& root_;
  MainWindowView& view_;
  contracts::ShellModel& model_;
  std::function<void(std::function<void()>)> post_;
  std::unique_ptr<::win32::ui::NotificationCenter> center_;
  std::unique_ptr<::win32::ui::Tooltip> tooltip_;
  ::win32::ui::MenuBar* menuBar_{nullptr};
  /** 面板按钮的右键菜单，是主窗口内容的子控件。 */
  ::win32::ui::ContextMenu* contextMenu_{nullptr};
  /** 状态项的弹出面板与它属于哪一项（没有打开时为空）。 */
  std::unique_ptr<::win32::ui::Flyout> statusPopup_;
  std::string statusPopupId_;
  /** 系统栏里的状态项，按登记项标识索引，随系统栏重建。 */
  std::map<std::string, ::win32::ui::StatusBarItem*> statusItems_;
  std::map<std::string, WidgetFactory> statusPopupFactories_;
  /** 状态项弹出面板的内容宽度，没有登记的用弹出面板的默认宽度。 */
  std::map<std::string, double> statusPopupWidths_;
  std::map<std::string, WidgetFactory> panelFactories_;
  /**
   * 触发过快捷键、还没松开的键：虚拟键码到命中的快捷键文字
   * （松开时按它通知，不看此刻的修饰键）。
   */
  std::map<int, std::string> pressedShortcuts_;
  std::function<void()> focusScreen_;
  /** 系统栏左侧的面板按钮（点它们不算点在面板之外）。 */
  std::vector<::win32::ui::Widget*> panelButtons_;
  /** 每一部分上一次重建时的内容签名，没变就不重建。 */
  std::string menusSignature_;
  /** 系统栏上一次重建时各项的组成与顺序、每一项的内容；组成没变只原地更新内容变了的项。 */
  std::string statusStructure_;
  std::vector<std::string> statusContents_;
  std::string titleSignature_;
  /** 标题栏里的进度条，按登记项标识索引，进度变化时原地更新。 */
  std::map<std::string, ::win32::ui::ProgressBar*> titleProgressBars_;
  std::string panelSignature_;
  bool refreshPending_{false};
  bool fullScreen_{false};
  /** 状态项动画的换帧定时器编号；0 表示没有登记。 */
  unsigned statusAnimTimer_{0};
  /** 状态项动画的累计帧数。 */
  unsigned statusAnimFrame_{0};
  /** 系统栏里当前带多帧图标的状态项与它们的各帧图标；系统栏重建时刷新，换帧只改图标。 */
  struct AnimatedStatusItem {
    ::win32::ui::StatusBarItem* item;
    std::vector<contracts::ShellIcon> frames;
  };
  std::vector<AnimatedStatusItem> animatedItems_;
  /** 对象存在期间为 true：推迟的重建执行时对象已经销毁就不处理。 */
  std::shared_ptr<bool> alive_{std::make_shared<bool>(true)};
};

}  // namespace ember::win32::ui
