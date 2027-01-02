/*
 * ------------------------------------------------------------------------
 * 名称：shell-registry.hpp
 * 说明：外壳的登记项类型与外壳接口：各模块登记显示区、对话框、命令（含默认快捷键）、菜单项（命令或子菜单）、底部面板页签、状态项、标题栏项、文件处理项与常驻部分，
 *       外壳只渲染登记表；命令与面板经外壳接口打开对话框、展开面板、通知外壳重算命令状态。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-29
 * 备注：登记项的标识以“模块名.”开头，外壳自己的以 shell. 开头，规则见 docs/06-构建与模块登记.md 第 3.1 节与 docs/05-界面.md；
 *       本文件只有数据与接口，不含任何控件：面板内容、画面区等控件由界面层按标识提供（ui/shell 的控件登记），所以这里的面板与状态项只描述“显示什么”。
 *       显示区只有一个（中间固定显示，没有标签页），其他界面都是对话框；每个底部面板页签在系统栏左侧有一个按钮。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <functional>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "contracts/shell/dropped-files.hpp"
#include "shared/i18n/i18n.hpp"
#include "shared/screen/screen-layout.hpp"

namespace ember::win32::contracts {

using ::ember::i18n::trNoop;

/** 菜单栏的菜单，按显示顺序；没有任何菜单项的菜单不显示。 */
struct ShellMenuInfo {
  const char* id;
  const char* label;
  /** Alt 加这个字母打开菜单。 */
  char mnemonic;
};

inline constexpr ShellMenuInfo kShellMenus[] = {{"file", trNoop("文件"), 'F'}, {"machine", trNoop("机器"), 'M'}, {"settings", trNoop("设置"), 'S'}, {"help", trNoop("帮助"), 'H'}};

/** 面板按钮与状态项用到的图标。PrinterFeed1 到 3 是打印机走纸动画的三帧。 */
enum class ShellIcon { PlayerPlay, PlayerPause, DeviceFloppy, DeviceAudioTape, Printer, PrinterFeed1, PrinterFeed2, PrinterFeed3 };

/** 状态项与面板按钮的等级：success 改文字颜色，图标有强调部分时（如播放三角形）强调部分也填成成功色；warning 与 error 配对应的图标。 */
enum class ShellTone { Normal, Success, Warning, Error };

/** 通知的级别。 */
enum class NotificationLevel { Info, Success, Warning, Error };

/** 通知里的链接：显示在消息下面，点击后执行 run；label 为空表示没有链接。 */
struct NotificationAction {
  std::string label;
  std::function<void()> run;
};

/** 外壳当前的视图状态，命令用它决定菜单项是否可用、是否勾选。 */
struct ShellViewState {
  bool bottomPanelOpen{false};
  /** 底部面板里当前的页签；面板关闭时为空。 */
  std::string activePanelId;
  bool fullScreen{false};
  /** 窗口是否始终置顶。 */
  bool alwaysOnTop{false};
  /** 现在打开着的对话框标识；每次渲染菜单与执行命令前由外壳重新取。 */
  std::set<std::string> openDialogs;
};

/** 外壳的一次性定时器：到点在界面线程执行任务；模块用它做周期任务（每次到点后再登记下一次）。 */
class ShellTimer {
 public:
  virtual ~ShellTimer() = default;
  /** 登记一次性定时器，返回编号。 */
  virtual unsigned schedule(unsigned milliseconds, std::function<void()> task) = 0;
  /** 取消还没到点的定时器；已经到点或不存在时什么都不做。 */
  virtual void cancel(unsigned id) = 0;
};

/** 外壳接口：显示区、面板与命令经它调用外壳。 */
class ShellApi {
 public:
  virtual ~ShellApi() = default;
  /** 打开对话框；已打开时聚焦它。 */
  virtual void openDialog(const std::string& dialogId) = 0;
  /** 对话框开着就关闭，关着就打开。 */
  virtual void toggleDialog(const std::string& dialogId) = 0;
  /** 点击面板按钮：面板关着就展开并切到该页签，开着而且就是该页签就收起，开着但在别的页签就切过去。 */
  virtual void togglePanel(const std::string& panelId) = 0;
  /** 进入或退出全屏。 */
  virtual void toggleFullScreen() = 0;
  /** 窗口置顶或取消置顶。 */
  virtual void toggleAlwaysOnTop() = 0;
  /** 把窗口调成画面为 1 倍到 5 倍尺寸的大小（电视画面的像素按整数倍显示）；全屏时不处理。 */
  virtual void setScreenSize(int multiple) = 0;
  /** 设置画面比例（8:7 或 4:3）并保存。 */
  virtual void setScreenAspect(shared::ScreenAspect aspect) = 0;
  /** 设置画面色彩（彩色或绿屏）并保存。 */
  virtual void setScreenColor(shared::ScreenColor color) = 0;
  /** 设置画面效果（像素或平滑）并保存。 */
  virtual void setScreenFilter(shared::ScreenFilter filter) = 0;
  /** 设置电视效果并保存。 */
  virtual void setTvEffect(shared::TvEffect effect) = 0;
  /** 退出应用。 */
  virtual void quit() = 0;
  /** 执行命令；命令不存在或当前不可用时什么都不做。 */
  virtual void runCommand(const std::string& commandId) = 0;
  /** 通知外壳重新计算菜单里命令的名称、勾选与可用状态，并重画状态栏（模块自己的状态变化后调用）。 */
  virtual void refreshCommands() = 0;
  /** 弹出通知；给出 action 时消息下面带一个链接。 */
  virtual void notify(const std::string& text, NotificationLevel level, NotificationAction action = {}) = 0;
  /** 登记一次性定时器（界面线程执行），返回编号；模块的周期任务用它。 */
  virtual unsigned startTimer(unsigned milliseconds, std::function<void()> task) = 0;
  /** 取消还没到点的定时器。 */
  virtual void stopTimer(unsigned id) = 0;
};

/** 对话框：独立的系统窗口，同一个对话框同时只开一个，再次打开时聚焦已有的；内容由界面层按标识提供。 */
struct ShellDialogDefinition {
  /** 标识，如 preferences.preferences。 */
  std::string id;
  /** 对话框标题（原文，显示时翻译）。 */
  std::string title;
  /** 内容区初始宽度（逻辑像素）；0 表示不登记（最小宽度按内容算的对话框，登记了初始宽度时打开用它与最小宽度中大的，没登记就用最小宽度）。 */
  int width{0};
  /** 内容区初始高度；0 表示按内容（最小高度按内容算的对话框，登记了初始高度时打开用它与最小高度中大的）。 */
  int height{0};
  /** 最小宽度与最小高度；0 表示不限。 */
  int minWidth{0};
  int minHeight{0};
  /** 最小宽度、最小高度按内容算（刚好装下内容、不换行，见 Widget::minimumSize），不低于上面的 minWidth、minHeight。 */
  bool fitMinWidth{false};
  bool fitMinHeight{false};
  /** 非模态：打开期间主窗口仍然可用，有最小化按钮（只最小化它自己），不总盖在主窗口上面。 */
  bool modeless{false};
  /** 停靠在主窗口左边：打开时贴在主窗口左边、上沿对齐、高度同主窗口；拖近主窗口左边时磁吸，吸住后跟随主窗口移动，主窗口置顶时一起置顶；只对非模态对话框有效。 */
  bool dockLeft{false};
  /** 总盖在主窗口上面（以主窗口为归属窗口，点主窗口不会把它盖到后面）；主窗口仍然可用，只对非模态对话框有效。 */
  bool aboveMain{false};
};

/** 命令：菜单项与快捷键都经命令执行动作。 */
struct ShellCommandDefinition {
  /** 标识，如 runtime.powerToggle。 */
  std::string id;
  /** 菜单里显示的名称；每次渲染菜单都重新取（如“开机”与“断电”的切换）。 */
  std::function<std::string()> title;
  /**
   * 快捷键设置里显示的名称；名称随状态变化的命令（如“开机”与“断电”）
   * 在这里给出固定的名称，没有设置时用 title 的结果；每次取都重新求值，所以语言切换后能刷新。
   */
  std::function<std::string()> settingsTitle;
  /**
   * 快捷键设置里所属分组的名称（原文，显示时翻译）；
   * 不在菜单里的命令给出后单独成组（同名的命令在一组），为空时按菜单分组，不在菜单里就放“其他”。
   */
  std::string settingsGroup;
  /** 设置分组内的排序值，小的在前，相同时按标识排序；只对 settingsGroup 的命令有用。 */
  int settingsOrder{0};
  /** 默认快捷键，如 Ctrl+Shift+K；全部命令之间不能重复；没有时为空；用户可以在首选项的“快捷键”里改。 */
  std::string defaultShortcut;
  /**
   * 快捷键可以设成鼠标手势（按下滚轮键、双击右键，不要求 Ctrl、
   * Alt）；只有“释放鼠标”这类在捕获鼠标期间使用的命令要。
   */
  bool acceptsMouse{false};
  std::function<void(ShellApi&)> run;
  /**
   * 触发本命令的快捷键松开时执行（不看 enabled）；按键映射的命令用它松开机器上的键，
   * 没有设置时松开不做任何事。
   */
  std::function<void(ShellApi&)> release;
  /** 当前是否可用，没有设置时总是可用。 */
  std::function<bool(const ShellViewState&)> enabled;
  /** 当前是否在菜单里出现：不可见时菜单里整项不出现，快捷键也不响应；没有设置时总是可见。快捷键设置页仍列出全部命令。 */
  std::function<bool(const ShellViewState&)> visible;
  /** 菜单项是否勾选，没有设置时不是勾选项。 */
  std::function<bool(const ShellViewState&)> checked;
};

/**
 * 子菜单里的一项：选中时执行 run，不登记成命令（没有快捷键，项目随数据变化，如最近打开的卡带）；
 * 给出 command 时这一项是该命令的入口，名称、快捷键与可用状态取自命令，选中即执行命令。
 */
struct ShellSubmenuEntry {
  /** 在子菜单里唯一的标识。 */
  std::string id;
  /** 引用的命令标识，只能是本模块的命令；没有时为空。 */
  std::string command;
  std::string label;
  /** 右侧的提示文字，如“暂未支持”。 */
  std::string hint;
  bool disabled{false};
  /** 有值时是单选项：选中的一项前面打对勾，选中只执行 run，菜单关闭。 */
  std::optional<bool> checked;
  bool separatorBefore{false};
  /** 分组标题：只显示文字，不能选中，不执行 run。 */
  bool heading{false};
  /** 并排选项：与上一个并排选项排在同一行（上一项不是并排选项时另起一行），只显示名称。 */
  bool chip{false};
  /** 从本项开始另起一行；只用于并排选项。 */
  bool chipBreakBefore{false};
  /** 说明块：占满整行的提示框（Callout 样式），不能选中，不执行 run。 */
  bool note{false};
  std::function<void(ShellApi&)> run;
};

/** 子菜单。 */
struct ShellSubmenuDefinition {
  /** 标识，以模块名开头，如 runtime.machine；子菜单项的菜单项标识是“子菜单标识.项标识”。 */
  std::string id;
  /** 菜单里显示的名称（原文，显示时翻译）。 */
  std::string title;
  /** 当前的子菜单项；每次渲染菜单时调用，没有项时这一项置灰。 */
  std::function<std::vector<ShellSubmenuEntry>()> entries;
  /** 当前是否在菜单里出现：不可见时菜单里整项不出现；没有设置时总是可见。 */
  std::function<bool(const ShellViewState&)> visible;
};

/** 菜单项排序值：排在所在菜单的最后。 */
inline constexpr int kShellMenuOrderLast = 100;

/** 菜单项：放在某个菜单里的一条命令，或一个子菜单（二选一）。 */
struct ShellMenuItemDefinition {
  /** 所在菜单的标识（kShellMenus 里的 id）。 */
  std::string menu;
  /** 命令标识；与 submenu 二选一。 */
  std::string command;
  std::optional<ShellSubmenuDefinition> submenu;
  /** 助记字母（菜单打开时按它直接选中）；没有时为空。 */
  std::string mnemonic;
  bool separatorBefore{false};
  /**
   * 排序值：同一个菜单里按它从小到大排，相同的按模块登记的先后（默认 0）；
   * 要排在菜单最后用 kShellMenuOrderLast。
   */
  int order{0};
};

/** 面板按钮此刻的外观：图标、颜色与悬停提示随模块状态变化。 */
struct ShellPanelLook {
  ShellIcon icon{ShellIcon::PlayerPlay};
  ShellTone tone{ShellTone::Normal};
  /** 悬停提示；为空时用面板名称。 */
  std::string hint;
};

/** 面板按钮上的指示灯（如软驱读写灯）。 */
struct ShellPanelLamp {
  bool lit{false};
  /** 可访问名称，写明这盏灯表示什么。 */
  std::string label;
  /** 为 true 时灯画成图标里的强调部分（亮时填亮色，熄时填暗色）；为 false 时灯是文字后的小灯。 */
  bool inIcon{false};
};

/** 底部面板：同时在系统栏左侧有一个只有图标的按钮，点击展开或收起面板并切到本面板的内容；面板内容由界面层按标识提供。 */
struct ShellPanelDefinition {
  /** 标识，如 runtime.panel。 */
  std::string id;
  /** 面板名称，也是状态栏按钮的悬停提示与可访问名称。 */
  std::string title;
  /** 按钮上的图标，没有 look 时使用。 */
  ShellIcon icon{ShellIcon::PlayerPlay};
  /** 按钮当前的外观；没有设置时用 icon 与 title。 */
  std::function<ShellPanelLook()> look;
  /** 为 true 时面板标题栏有“自动收缩”开关（开关状态由外壳保存），开关开着时点面板之外的地方就收起面板。 */
  bool autoCollapse{false};
  /** 按钮上的指示灯；没有设置或返回空值表示不显示。 */
  std::function<std::optional<ShellPanelLamp>()> lamp;
  /** 右键点按钮弹出的菜单：本模块登记的命令标识，按顺序显示（名称、快捷键与置灰都取自命令）；为空时右键没有菜单。 */
  std::vector<std::string> contextCommands;
};

/** 状态项此刻显示的内容。 */
struct ShellStatusItemView {
  std::string text;
  /** 悬停提示，说明这一项是什么。 */
  std::string title;
  ShellTone tone{ShellTone::Normal};
  /**
   * 次要项：跟在前一项后面的补充说明（如机型后的 ROM 版本），
   * 小一号、用弱化的文字色，与前一项属于同一组。
   */
  bool secondary{false};
  /** 图标帧：空是没有图标；一帧是静态图标；多帧是动画，外壳按固定间隔循环播放；text 为空时只画图标。 */
  std::vector<ShellIcon> icons;
  /** 文字前的小标签（如软驱的“A:”），小一号、弱化色；空是没有。 */
  std::string label;
};

/** 状态栏项：放在系统栏左侧或右侧，左侧的状态项排在面板按钮之后，右侧最后一项是通知按钮。 */
struct ShellStatusItemDefinition {
  /** 标识，如 runtime.host。 */
  std::string id;
  /** true 在右侧，false 在左侧。 */
  bool alignEnd{false};
  /** 此刻显示的内容；返回空值表示没有信息，这一项不显示，不用占位字符。 */
  std::function<std::optional<ShellStatusItemView>()> view;
  /** 点击状态项；没有设置时状态项不是按钮。 */
  std::function<void(ShellApi&)> click;
  /**
   * 为 true 时点击在状态项上方弹出小窗口（弹出面板），再点一次关闭，
   * 不再调用 click；面板的内容由界面层按状态项的标识提供。
   */
  bool popup{false};
};

/** 标题栏项此刻显示的内容。 */
struct ShellTitleBarItemView {
  std::string text;
  std::string hint;
  /** 有值时这一项只显示成进度条（从 0 到 1），百分比等写在 hint 里，text 不用；
   *  不是按钮，点击不起作用。 */
  std::optional<double> progress;
};

/** 标题栏项：放在标题栏右侧、系统窗口按钮左边（如“更新”按钮）。 */
struct ShellTitleBarItemDefinition {
  /** 标识，如 system.update。 */
  std::string id;
  /** 此刻显示的内容；返回空值表示没有内容要显示。 */
  std::function<std::optional<ShellTitleBarItemView>()> view;
  std::function<void(ShellApi&)> click;
};

/** 拖入窗口的文件的处理：按扩展名认领文件，打开的办法由模块自己决定（经主进程请求的 droppedId）。 */
struct ShellFileHandlerDefinition {
  /** 标识，如 runtime.cartridge。 */
  std::string id;
  /** 认领的扩展名，小写、不带点；全部处理项之间不能重复。 */
  std::vector<std::string> extensions;
  /** 打开拖入的文件；失败由模块自己用通知提示。 */
  std::function<void(const DroppedFile&)> open;
};

/** 一个模块在外壳中的登记项。 */
struct ShellModule {
  /** 模块名，与 schema 与目录名一致。 */
  std::string name;
  /** 是否提供显示区的内容：整个应用只能有一个模块提供。 */
  bool hasScreen{false};
  std::vector<ShellDialogDefinition> dialogs;
  std::vector<ShellCommandDefinition> commands;
  std::vector<ShellMenuItemDefinition> menuItems;
  std::vector<ShellPanelDefinition> bottomPanels;
  std::vector<ShellStatusItemDefinition> statusItems;
  std::vector<ShellTitleBarItemDefinition> titleBarItems;
  std::vector<ShellFileHandlerDefinition> fileHandlers;
  /** 常驻部分：外壳启动后接上外壳接口，维护模块自己的状态、订阅核心事件，返回断开的函数；没有设置时不接。 */
  std::function<std::function<void()>(ShellApi&)> attach;
};

}  // namespace ember::win32::contracts
