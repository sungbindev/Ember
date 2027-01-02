/*
 * ------------------------------------------------------------------------
 * 名称：shell-view.cpp
 * 说明：外壳界面的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-29
 * 备注：底部面板的尺寸取控件库的外壳样式：标题行上边与右边留 4（space-xs）、左边留 10（content-padding），标题 13 号半粗；内容区上边留 8（space-md）、左右与下边留 10；两个按钮之间留 4。
 * ------------------------------------------------------------------------
 */

#include "ui/shell/shell-view.hpp"

#include <algorithm>

#include "win32/ui/button.hpp"
#include "win32/ui/label.hpp"
#include "win32/ui/progress-bar.hpp"
#include "win32/ui/select.hpp"
#include "shared/i18n/i18n.hpp"

namespace ember::win32::ui {

using ::ember::i18n::tr;

namespace {

using namespace ::win32::ui;

constexpr double kPanelPaddingXs = 4;
constexpr double kPanelPaddingMd = 8;
constexpr double kPanelPadding = 10;
constexpr double kPanelTitleFontSize = 13;
constexpr int kPanelTitleFontWeight = 600;

IconId iconOf(contracts::ShellIcon icon) {
  switch (icon) {
    case contracts::ShellIcon::PlayerPlay: return IconId::PlayerPlay;
    case contracts::ShellIcon::PlayerPause: return IconId::PlayerPause;
    case contracts::ShellIcon::DeviceFloppy: return IconId::HardDiskOne;
    case contracts::ShellIcon::DeviceAudioTape: return IconId::DeviceAudioTape;
    case contracts::ShellIcon::Printer: return IconId::Printer;
    case contracts::ShellIcon::PrinterFeed1: return IconId::PrinterFeed1;
    case contracts::ShellIcon::PrinterFeed2: return IconId::PrinterFeed2;
    case contracts::ShellIcon::PrinterFeed3: return IconId::PrinterFeed3;
  }
  return IconId::PlayerPlay;
}

/** 状态项动画的换帧间隔（毫秒）。 */
constexpr unsigned kStatusAnimMilliseconds = 300;

StatusItemTone toneOf(contracts::ShellTone tone) {
  switch (tone) {
    case contracts::ShellTone::Normal: return StatusItemTone::Normal;
    case contracts::ShellTone::Success: return StatusItemTone::Success;
    case contracts::ShellTone::Warning: return StatusItemTone::Warning;
    case contracts::ShellTone::Error: return StatusItemTone::Error;
  }
  return StatusItemTone::Normal;
}

NoticeLevel levelOf(contracts::NotificationLevel level) {
  switch (level) {
    case contracts::NotificationLevel::Info: return NoticeLevel::Info;
    case contracts::NotificationLevel::Success: return NoticeLevel::Success;
    case contracts::NotificationLevel::Warning: return NoticeLevel::Warning;
    case contracts::NotificationLevel::Error: return NoticeLevel::Error;
  }
  return NoticeLevel::Info;
}

MenuItem toMenuItem(const contracts::ShellMenuEntry& entry) {
  MenuItem item;
  item.id = entry.id;
  item.label = entry.label;
  item.checked = entry.checked;
  item.radio = entry.radio;
  item.disabled = entry.disabled;
  item.shortcut = entry.shortcut;
  item.separatorBefore = entry.separatorBefore;
  item.mnemonic = entry.mnemonic;
  item.hint = entry.hint;
  item.heading = entry.heading;
  item.chip = entry.chip;
  item.chipBreakBefore = entry.chipBreakBefore;
  item.note = entry.note;
  for (const auto& sub : entry.items) item.items.push_back(toMenuItem(sub));
  return item;
}

void appendSignature(std::string& out, const contracts::ShellMenuEntry& entry) {
  out += entry.id + '\x1f' + entry.label + '\x1f' + entry.shortcut + '\x1f' + entry.hint + '\x1f' + entry.mnemonic;
  out += entry.disabled ? 'd' : '-';
  out += entry.radio ? 'r' : '-';
  out += entry.separatorBefore ? 's' : '-';
  out += entry.heading ? 'h' : '-';
  out += entry.chip ? 'c' : '-';
  out += entry.chipBreakBefore ? 'b' : '-';
  out += entry.note ? 'n' : '-';
  out += entry.checked ? (*entry.checked ? 'T' : 'F') : 'N';
  out += '(';
  for (const auto& sub : entry.items) appendSignature(out, sub);
  out += ')';
}

/** 底部面板：标题行（面板标题，右边是自动收缩开关与关闭按钮）加内容。 */
class BottomPanelView final : public Widget {
 public:
  BottomPanelView(const contracts::ShellOpenPanel& panel, std::function<void()> onAutoCollapse, std::function<void()> onClose, std::unique_ptr<Widget> content) {
    auto title = std::make_unique<Label>(panel.title);
    title->setFontSize(kPanelTitleFontSize);
    title->setFontWeight(kPanelTitleFontWeight);
    title->setWrap(false);
    title_ = static_cast<Label*>(addChild(std::move(title)));
    if (panel.autoCollapse) {
      auto button = std::make_unique<Button>(tr("自动收缩"));
      button->setVariant(ButtonVariant::Ghost);
      button->setIconOnly(true);
      button->setCompact(true);
      button->setIcon(IconId::LayoutBottombarCollapse);
      button->setToggled(panel.autoCollapseOn);
      button->setTooltip(tr("自动收缩"));
      button->setOnClick(std::move(onAutoCollapse));
      autoButton_ = static_cast<Button*>(addChild(std::move(button)));
    }
    auto close = std::make_unique<Button>(tr("关闭"));
    close->setVariant(ButtonVariant::Ghost);
    close->setIconOnly(true);
    close->setCompact(true);
    close->setIcon(IconId::X);
    close->setTooltip(tr("关闭"));
    close->setOnClick(std::move(onClose));
    closeButton_ = static_cast<Button*>(addChild(std::move(close)));
    content_ = addChild(std::move(content));
  }

  [[nodiscard]] Size measure(Size available) override {
    const double width = available.width;
    return Size{width, headerHeight() + kPanelPaddingMd + content_->measure(Size{std::max(0.0, width - 2 * kPanelPadding), 0}).height + kPanelPadding};
  }

  void arrange(const Rect& bounds) override {
    Widget::arrange(bounds);
    const double header = headerHeight();
    double right = bounds.right() - kPanelPaddingXs;
    const Size closeSize = closeButton_->measure(Size{});
    right -= closeSize.width;
    closeButton_->arrange(Rect{right, bounds.y + kPanelPaddingXs + (header - kPanelPaddingXs - closeSize.height) / 2, closeSize.width, closeSize.height});
    if (autoButton_ != nullptr) {
      const Size autoSize = autoButton_->measure(Size{});
      right -= kPanelPaddingXs + autoSize.width;
      autoButton_->arrange(Rect{right, bounds.y + kPanelPaddingXs + (header - kPanelPaddingXs - autoSize.height) / 2, autoSize.width, autoSize.height});
    }
    const Size titleSize = title_->measure(Size{});
    title_->arrange(Rect{bounds.x + kPanelPadding, bounds.y + kPanelPaddingXs + (header - kPanelPaddingXs - titleSize.height) / 2, titleSize.width + 1, titleSize.height});
    const double top = bounds.y + header + kPanelPaddingMd;
    const double width = std::max(0.0, bounds.width - 2 * kPanelPadding);
    content_->arrange(Rect{bounds.x + kPanelPadding, top, width, content_->measure(Size{width, 0}).height});
  }

 private:
  /** 标题行的高度：上边留白加上标题与按钮里最高的一个。 */
  [[nodiscard]] double headerHeight() {
    double tallest = std::max(title_->measure(Size{}).height, closeButton_->measure(Size{}).height);
    if (autoButton_ != nullptr) tallest = std::max(tallest, autoButton_->measure(Size{}).height);
    return kPanelPaddingXs + tallest;
  }

  Label* title_{nullptr};
  Button* autoButton_{nullptr};
  Button* closeButton_{nullptr};
  Widget* content_{nullptr};
};

}  // namespace

ShellView::ShellView(Root& root, MainWindowView& view, contracts::ShellModel& model, std::function<void(std::function<void()>)> post) : root_(root), view_(view), model_(model), post_(std::move(post)) {
  center_ = std::make_unique<NotificationCenter>(root_);
  tooltip_ = std::make_unique<Tooltip>(root_);
  view_.frame().setNotificationCenter(center_.get());
  menuBar_ = view_.titleBar().setMenuBar(std::make_unique<MenuBar>());
  menuBar_->setOnSelect([this](const std::string&, const std::string& itemId, std::optional<bool>) { model_.selectMenuItem(itemId); });
  menuBar_->setOnOpenChange([this](const std::string& menuId) {
    if (!menuId.empty()) return;
    // 菜单关闭后把焦点还给画面区，并补上菜单打开期间没更新的内容；菜单打开着时更新内容不会关闭它
    scheduleRefresh();
    const auto alive = alive_;
    post_([this, alive] {
      if (*alive && focusScreen_ && menuBar_->openMenuId().empty()) focusScreen_();
    });
  });
  model_.setOnChanged([this] { scheduleRefresh(); });
  contextMenu_ = static_cast<ContextMenu*>(view_.addChild(std::make_unique<ContextMenu>()));
  statusPopup_ = std::make_unique<Flyout>();
  statusPopup_->setOnClosed([this] {
    // Esc 或点在面板之外关闭：这时还在面板自己的事件里，内容推迟到事件处理之后再销毁
    statusPopupId_.clear();
    syncStatusPopupPressed();
    const auto alive = alive_;
    post_([this, alive] {
      if (*alive && !statusPopup_->isOpen()) statusPopup_->setContent(nullptr);
    });
  });
  const auto alive = alive_;
  view_.setOnTimer([this, alive](unsigned) {
    if (*alive) advanceStatusAnim();
  });
}

ShellView::~ShellView() {
  *alive_ = false;
  statusPopup_.reset();
  if (statusAnimTimer_ != 0 && view_.host() != nullptr) view_.host()->stopTimer(statusAnimTimer_);
  model_.setOnChanged({});
  view_.frame().setNotificationCenter(nullptr);
}

void ShellView::setScreen(std::unique_ptr<Widget> screen) { view_.frame().setPage(std::move(screen)); }

void ShellView::setPanelContent(const std::string& panelId, WidgetFactory factory) { panelFactories_[panelId] = std::move(factory); }

void ShellView::setStatusPopupContent(const std::string& itemId, WidgetFactory factory, double width) {
  statusPopupFactories_[itemId] = std::move(factory);
  if (width != 0) statusPopupWidths_[itemId] = width;
  else statusPopupWidths_.erase(itemId);
}

void ShellView::notify(const std::string& text, contracts::NotificationLevel level, contracts::NotificationAction action) {
  center_->notify(text, levelOf(level), NoticeAction{std::move(action.label), std::move(action.run)});
}

void ShellView::scheduleRefresh() {
  if (refreshPending_) return;
  refreshPending_ = true;
  const auto alive = alive_;
  post_([this, alive] {
    if (!*alive) return;
    refreshPending_ = false;
    refresh();
  });
}

void ShellView::refresh() {
  rebuildMenus();
  rebuildStatusBar();
  rebuildTitleBarItems();
  rebuildPanel();
  applyFullScreen();
}

void ShellView::rebuildMenus() {
  // 菜单打开着时也更新：控件库原地更新弹层的内容并保留高亮项（勾选项切换后菜单保持打开，
  // 勾选标记要立刻更新，弹层窗口不重建所以不闪）
  const auto menus = model_.menus();
  std::string signature;
  for (const auto& menu : menus) {
    signature += menu.id + '\x1e';
    for (const auto& entry : menu.items) appendSignature(signature, entry);
  }
  if (signature == menusSignature_) return;
  menusSignature_ = signature;
  std::vector<MenuBarMenu> converted;
  for (const auto& menu : menus) {
    MenuBarMenu target;
    target.id = menu.id;
    target.label = menu.label;
    target.mnemonic = std::string(1, menu.mnemonic);
    for (const auto& entry : menu.items) target.items.push_back(toMenuItem(entry));
    converted.push_back(std::move(target));
  }
  menuBar_->setMenus(std::move(converted));
}

void ShellView::rebuildStatusBar() {
  StatusBar* bar = view_.frame().statusBar();
  if (bar == nullptr) return;
  const auto buttons = model_.panelButtons();
  const auto start = model_.statusItems(false);
  const auto end = model_.statusItems(true);
  // 项目的组成与顺序、每一项的内容分开比较：组成没变时只原地更新内容变了的项，
  // 否则一项变化（如运行与暂停的图标）就把整条系统栏重建，右侧的项悬停与点击被打断
  std::string structure;
  std::vector<std::string> contents;
  for (const auto& button : buttons) {
    structure += "b" + button.id + '\x1e';
    std::string content = button.title + '\x1f' + button.hint + '\x1f' + std::to_string(static_cast<int>(button.icon)) + std::to_string(static_cast<int>(button.tone)) + (button.pressed ? 'p' : '-');
    if (button.lamp) content += (button.lamp->lit ? 'L' : 'l') + button.lamp->label;
    contents.push_back(std::move(content));
  }
  const auto addItems = [&structure, &contents](const std::vector<contracts::ShellStatusItemModel>& items, char side) {
    for (const auto& item : items) {
      structure += std::string(1, side) + item.id + '\x1e';
      std::string content = item.text + '\x1f' + item.title + std::to_string(static_cast<int>(item.tone)) + (item.secondary ? 's' : '-') + '\x1f' + item.label + '\x1f';
      for (const auto icon : item.icons) content += std::to_string(static_cast<int>(icon)) + ',';
      contents.push_back(std::move(content));
    }
  };
  addItems(start, 's');
  addItems(end, 'e');
  if (structure == statusStructure_ && contents == statusContents_) return;

  const auto applyButton = [this](StatusBarItem& item, const auto& button) {
    item.setText(button.title);
    item.setIcon(iconOf(button.icon));
    item.setIconOnly(true);
    item.setTone(toneOf(button.tone));
    item.setTooltip(button.hint);
    item.setPressed(button.pressed);
    if (button.lamp) {
      StatusLamp lamp;
      lamp.lit = button.lamp->lit;
      lamp.label = button.lamp->label;
      lamp.onIconAccent = button.lamp->inIcon;
      item.setLamp(lamp);
    } else {
      item.setLamp(std::nullopt);
    }
  };
  const auto applyStatusItem = [this](StatusBarItem& item, const contracts::ShellStatusItemModel& model, bool atEnd) {
    item.setText(model.text);
    item.setTone(toneOf(model.tone));
    item.setSecondary(model.secondary);
    item.setLabel(model.label);
    // 左侧每个主要项起一组，次要项跟在后面算同一组；组与组之间、面板按钮与信息之间画细竖线
    item.setGroupStart(!atEnd && !model.secondary);
    if (!model.icons.empty()) {
      const std::size_t frame = model.icons.size() > 1 ? statusAnimFrame_ % model.icons.size() : 0;
      item.setIcon(iconOf(model.icons[frame]));
    } else {
      item.setIcon(std::nullopt);
    }
    item.setIconOnly(!model.icons.empty() && model.text.empty());
    if (!model.title.empty()) item.setTooltip(model.title);
    else item.clearTooltip();
  };
  // 有动画状态项时按固定间隔换帧；没有时停掉定时器
  const auto syncAnimationTimer = [this] {
    const bool animated = !animatedItems_.empty();
    if (animated && statusAnimTimer_ == 0 && view_.host() != nullptr) {
      statusAnimTimer_ = view_.host()->startTimer(&view_, kStatusAnimMilliseconds);
    } else if (!animated && statusAnimTimer_ != 0) {
      view_.host()->stopTimer(statusAnimTimer_);
      statusAnimTimer_ = 0;
    }
  };

  if (structure == statusStructure_ && contents.size() == statusContents_.size()) {
    std::size_t index = 0;
    for (const auto& button : buttons) {
      if (contents[index] != statusContents_[index]) applyButton(*static_cast<StatusBarItem*>(panelButtons_[index]), button);
      ++index;
    }
    animatedItems_.clear();
    const auto update = [&](const std::vector<contracts::ShellStatusItemModel>& items, bool atEnd) {
      for (const auto& model : items) {
        StatusBarItem* item = statusItems_.at(model.id);
        if (contents[index] != statusContents_[index]) applyStatusItem(*item, model, atEnd);
        if (model.icons.size() > 1) animatedItems_.push_back({item, model.icons});
        ++index;
      }
    };
    update(start, false);
    update(end, true);
    statusContents_ = std::move(contents);
    syncAnimationTimer();
    return;
  }
  statusStructure_ = std::move(structure);
  statusContents_ = std::move(contents);

  bar->clear();
  statusItems_.clear();
  panelButtons_.clear();
  animatedItems_.clear();
  for (const auto& button : buttons) {
    auto item = std::make_unique<StatusBarItem>(button.title);
    applyButton(*item, button);
    const std::string id = button.id;
    item->setOnClick([this, id] { model_.togglePanel(id); });
    item->setOnContextMenu([this, id](Point position) { showPanelButtonMenu(id, position); });
    panelButtons_.push_back(bar->addStart(std::move(item)));
  }
  bool popupOwnerFound = false;
  const auto addStatusItem = [this, bar, &popupOwnerFound, &applyStatusItem](const contracts::ShellStatusItemModel& model, bool atEnd) {
    auto item = std::make_unique<StatusBarItem>(model.text);
    applyStatusItem(*item, model, atEnd);
    StatusBarItem* itemPointer = item.get();
    if (model.hasPopup) {
      const std::string id = model.id;
      item->setOnClick([this, id, itemPointer] { toggleStatusPopup(id, *itemPointer); });
    } else if (model.clickable) {
      const std::string id = model.id;
      item->setOnClick([this, id] { model_.clickStatusItem(id); });
    }
    StatusBarItem* added = atEnd ? bar->addEnd(std::move(item)) : bar->addStart(std::move(item));
    statusItems_[model.id] = added;
    if (model.icons.size() > 1) animatedItems_.push_back({added, model.icons});
    // 弹出面板开着：触发它的状态项重建了，换成新的控件
    if (model.id == statusPopupId_) {
      statusPopup_->setOwner(*added);
      popupOwnerFound = true;
    }
  };
  for (const auto& item : start) addStatusItem(item, false);
  // 右侧第一项贴最右：通知先登记，打印机与调试模式依次排在它左边
  auto notificationButton = std::make_unique<NotificationButton>(*center_);
  center_->setToggleWidget(notificationButton.get());
  bar->addEndWidget(std::move(notificationButton));
  for (const auto& item : end) addStatusItem(item, true);
  if (!statusPopupId_.empty() && !popupOwnerFound) closeStatusPopup();
  syncStatusPopupPressed();
  syncAnimationTimer();
}

void ShellView::toggleStatusPopup(const std::string& itemId, Widget& item) {
  const bool same = statusPopup_->isOpen() && statusPopupId_ == itemId;
  closeStatusPopup();
  if (same) return;
  const auto factory = statusPopupFactories_.find(itemId);
  if (factory == statusPopupFactories_.end()) return;
  statusPopup_->setContent(factory->second());
  const auto width = statusPopupWidths_.find(itemId);
  const bool fit = width != statusPopupWidths_.end() && width->second < 0;
  statusPopup_->setFitWidth(fit);
  statusPopup_->setContentWidth(width == statusPopupWidths_.end() || fit ? Flyout::kDefaultContentWidth : width->second);
  statusPopupId_ = itemId;
  statusPopup_->open(item, item.bounds());
  syncStatusPopupPressed();
}

void ShellView::closeStatusPopup() {
  statusPopup_->close();
  statusPopup_->setContent(nullptr);
  statusPopupId_.clear();
  syncStatusPopupPressed();
}

void ShellView::syncStatusPopupPressed() {
  for (const auto& [id, item] : statusItems_) item->setPressed(!statusPopupId_.empty() && id == statusPopupId_);
}

void ShellView::showPanelButtonMenu(const std::string& panelId, Point position) {
  for (const auto& button : model_.panelButtons()) {
    if (button.id != panelId) continue;
    if (button.menu.empty()) return;
    std::vector<MenuItem> items;
    for (const auto& entry : button.menu) items.push_back(toMenuItem(entry));
    contextMenu_->open(position, std::move(items), [this](const std::string& itemId) { model_.selectMenuItem(itemId); });
    return;
  }
}

void ShellView::advanceStatusAnim() {
  ++statusAnimFrame_;
  statusAnimTimer_ = 0;
  // 只换图标：不重建系统栏，鼠标按下、悬停提示都不受影响
  for (const auto& animated : animatedItems_) animated.item->setIcon(iconOf(animated.frames[statusAnimFrame_ % animated.frames.size()]));
  if (!animatedItems_.empty() && view_.host() != nullptr) statusAnimTimer_ = view_.host()->startTimer(&view_, kStatusAnimMilliseconds);
}

void ShellView::rebuildTitleBarItems() {
  const auto items = model_.titleBarItems();
  std::string signature;
  // 进度项只看有没有进度：进度变化时原地更新进度条，不重建（重建会打断悬停提示）
  for (const auto& item : items) {
    signature += item.id + '\x1f' + (item.progress ? std::string("p") : item.text + '\x1f' + item.hint) + '\x1e';
  }
  if (signature == titleSignature_) {
    for (const auto& item : items) {
      const auto bar = titleProgressBars_.find(item.id);
      if (!item.progress || bar == titleProgressBars_.end()) continue;
      bar->second->setValue(*item.progress);
      if (!item.hint.empty()) bar->second->setTooltip(item.hint);
    }
    return;
  }
  titleSignature_ = signature;
  titleProgressBars_.clear();
  TitleBar& titleBar = view_.titleBar();
  titleBar.clearActions();
  for (const auto& item : items) {
    if (item.progress) {
      // 进度项：只显示进度条，百分比写在悬停提示里，不是按钮
      auto bar = std::make_unique<ProgressBar>();
      bar->setValue(*item.progress);
      if (!item.hint.empty()) bar->setTooltip(item.hint);
      titleProgressBars_[item.id] = bar.get();
      titleBar.addAction(std::move(bar));
      continue;
    }
    auto button = std::make_unique<Button>(item.text);
    button->setVariant(ButtonVariant::Primary);
    button->setCompact(true);
    if (!item.hint.empty()) button->setTooltip(item.hint);
    const std::string id = item.id;
    button->setOnClick([this, id] { model_.clickTitleBarItem(id); });
    titleBar.addAction(std::move(button));
  }
}

void ShellView::rebuildPanel() {
  AppFrame& frame = view_.frame();
  const auto open = model_.openPanel();
  const std::string signature = open ? open->id + '\x1f' + (open->autoCollapseOn ? 'a' : '-') : std::string();
  if (signature == panelSignature_) return;
  panelSignature_ = signature;
  if (!open) {
    // 面板收起：先开始高度渐变（收起期间保留内容），空内容延迟到缩完再换
    frame.setBottomPanelOpen(false);
    frame.setBottomPanel(std::make_unique<Widget>());
    return;
  }
  const auto factory = panelFactories_.find(open->id);
  std::unique_ptr<Widget> content = factory != panelFactories_.end() ? factory->second() : std::make_unique<Widget>();
  const std::string id = open->id;
  const bool autoCollapseOn = open->autoCollapseOn;
  auto panel = std::make_unique<BottomPanelView>(*open, [this, id, autoCollapseOn] { model_.setPanelAutoCollapse(id, !autoCollapseOn); }, [this] { model_.closePanel(); }, std::move(content));
  // 面板高度跟着内容走（内容里的控件增减或换行时自动变高）
  frame.setBottomPanel(std::move(panel));
  frame.setBottomPanelMinHeight(0);
  frame.setBottomPanelAutoHeight(true);
  frame.setBottomPanelOpen(!fullScreen_);
}

void ShellView::setFullScreen(bool fullScreen) {
  if (fullScreen_ == fullScreen) return;
  fullScreen_ = fullScreen;
  applyFullScreen();
}

void ShellView::applyFullScreen() {
  AppFrame& frame = view_.frame();
  frame.titleBar()->setVisible(!fullScreen_);
  if (frame.statusBar() != nullptr) frame.statusBar()->setVisible(!fullScreen_);
  frame.setBottomPanelOpen(model_.openPanel().has_value() && !fullScreen_);
  root_.layout(root_.size());
}

bool ShellView::handleKeyDown(int virtualKey, unsigned modifiers, bool repeat) {
  if (center_->handleEscape(virtualKey)) return true;
  if (repeat) return false;
  const auto shortcut = model_.shortcutFromKey(virtualKey, modifiers);
  if (!shortcut) return false;
  if (const auto menu = model_.menuForShortcut(*shortcut)) {
    if (!fullScreen_) menuBar_->openMenu(*menu);
    return true;
  }
  // 焦点在文字输入控件上时，不带 Ctrl、Alt 的快捷键不触发，保证输入框还能打字
  if (!model_.shortcutHasCtrlOrAlt(*shortcut)) {
    const ::win32::ui::Widget* focused = root_.focusedWidget();
    if (focused != nullptr && focused->acceptsText()) return false;
  }
  if (!model_.runShortcut(*shortcut)) return false;
  pressedShortcuts_[virtualKey] = *shortcut;
  return true;
}

bool ShellView::handleKeyUp(int virtualKey) {
  const auto pressed = pressedShortcuts_.find(virtualKey);
  if (pressed == pressedShortcuts_.end()) return false;
  const std::string shortcut = pressed->second;
  pressedShortcuts_.erase(pressed);
  model_.releaseShortcut(shortcut);
  return true;
}

void ShellView::handleMouseDown(Point position) {
  if (!model_.openPanel()) return;
  AppFrame& frame = view_.frame();
  // 不算点在面板之外的：面板本身、标题栏（含菜单）、弹层、系统栏里的面板按钮
  if (frame.bottomRegion()->visible() && frame.bottomRegion()->bounds().contains(position)) return;
  if (frame.titleBar()->visible() && frame.titleBar()->bounds().contains(position)) return;
  // 弹层的区域点击时现查：菜单、时间轴、通知、悬停提示都是独立小窗口弹层，点在上面不算点在面板之外
  std::vector<Rect> rects;
  for (Widget* layer : root_.floatingLayers()) layer->layerRects(rects);
  for (const Rect& rect : rects) {
    if (rect.contains(position)) return;
  }
  for (const Widget* button : panelButtons_) {
    if (button->bounds().contains(position)) return;
  }
  model_.pressedOutsidePanel();
}

void ShellView::handleMouseUp() {
  const auto alive = alive_;
  // 延到点击处理之后，不影响点击本身的效果；菜单打开着时（要用键盘操作）不还，文字输入控件上不还
  post_([this, alive] {
    if (!*alive || !focusScreen_ || !menuBar_->openMenuId().empty() || statusPopup_->isOpen() || contextMenu_->isOpen()) return;
    const Widget* focused = root_.focusedWidget();
    if (focused != nullptr && focused->acceptsText()) return;
    // 打开的下拉依赖触发器的焦点；归还焦点会立即关闭弹层
    if (const auto* select = dynamic_cast<const Select*>(focused); select != nullptr && select->open()) return;
    // 面板内容自己的菜单（如扩展槽的卡菜单）打开时键盘焦点在它上面，还给画面会把它关掉
    const auto* openMenu = dynamic_cast<const ContextMenu*>(focused);
    if (openMenu != nullptr && openMenu->isOpen()) return;
    focusScreen_();
  });
}

}  // namespace ember::win32::ui
