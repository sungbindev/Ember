/*
 * ------------------------------------------------------------------------
 * 名称：preferences-content.cpp
 * 说明：“首选项”对话框内容的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-20
 * 备注：左栏宽度：默认就是最小宽度 140，可拖到 320。
 * ------------------------------------------------------------------------
 */

#include "ui/preferences/preferences-content.hpp"

#include <algorithm>
#include <optional>

#include "win32/ui/callout.hpp"
#include "win32/ui/list.hpp"
#include "win32/ui/panel.hpp"
#include "win32/ui/state.hpp"
#include "shared/i18n/i18n.hpp"

namespace ember::win32::ui {

using ::ember::i18n::tr;

using ::ember::i18n::trNoop;

namespace {

using namespace ::win32::ui;

/** 用户可见的文字。 */
constexpr const char* kSwitchOn = trNoop("开启");
constexpr const char* kReset = trNoop("恢复默认");
constexpr const char* kPick = trNoop("选择");
/** “调制解调器”分组（页面自己提供，不是核心登记的设置项）的标识与文字。 */
constexpr const char* kModemGroupId = "modem";
constexpr const char* kModemLabel = trNoop("调制解调器");
/** “快捷键”分组（页面自己提供，不是核心登记的设置项）的标识与文字。 */
constexpr const char* kKeybindingsGroupId = "keybindings";
constexpr const char* kKeybindingsLabel = trNoop("快捷键");
constexpr const char* kKeybindingsIntro = trNoop("点快捷键按钮后按下新的快捷键，Esc 取消。可以是单个按键，也可以带 Ctrl、Shift、Alt，不能与别的命令重复。“释放鼠标”还可以按下滚轮键（默认）或双击右键，点它的按钮后直接做这个鼠标动作即可。学习机与接入 Family BASIC 键盘时键盘由机器独占，设置过的快捷键优先、仍然有效，其余按键都交给机器；焦点在输入框里时，不带 Ctrl、Alt 的快捷键不触发。");
constexpr const char* kNoShortcut = trNoop("未设置");
constexpr const char* kPressShortcut = trNoop("请按下快捷键");
constexpr const char* kClear = trNoop("清除");
constexpr const char* kResetAllKeybindings = trNoop("全部恢复默认");
/** “应用”分组的标识（核心登记）与其中“用户数据目录”一行的文字。 */
constexpr const char* kAppGroupId = "app";
constexpr const char* kUserDataLabel = trNoop("用户数据目录");
constexpr const char* kUserDataDescription = trNoop("设置、ROM、日志等都保存在这里；点路径用文件管理器打开。软件所在目录旁有 ember-data 目录时使用它，否则使用当前用户的应用数据目录。");

/** 左栏的默认、最小与最大宽度（逻辑像素）。 */
constexpr double kSideWidthInitial = 140;
constexpr double kSideWidthMinimum = 140;
constexpr double kSideWidthMaximum = 400;
/** 右侧滚动区内容右边的留白（滚动条贴着对话框的右边，内容自己空出来）。 */
constexpr double kPaneRightPadding = 10;
/** 用户数据目录的路径链接的最大宽度：不另限制，放不下这一行的可用宽度时才在链接里换行。 */
constexpr double kPathLinkMaxWidth = 100000;
/** 快捷键按钮的最小宽度：常见的组合不会因为文字不同让所有行的控件列跟着变宽。 */
constexpr double kShortcutButtonMinWidth = 132;
/** “用户数据目录”一行里路径链接与按钮上下两行之间的间距。 */
constexpr double kUserDataControlsGap = 6;

/** 限制最大宽度的容器：子控件自然宽度不超过最大宽度时取自然宽度，超过时按最大宽度排版（文字换行）。 */
class MaxWidth final : public Widget {
 public:
  MaxWidth(std::unique_ptr<Widget> child, double maxWidth) : maxWidth_(maxWidth) { child_ = addChild(std::move(child)); }

  [[nodiscard]] Size measure(Size available) override {
    const double limit = available.width > 0 ? std::min(available.width, maxWidth_) : maxWidth_;
    const Size natural = child_->measure(Size{});
    return natural.width <= limit ? natural : child_->measure(Size{limit, 0});
  }
  void arrange(const Rect& bounds) override {
    setBounds(bounds);
    child_->arrange(bounds);
  }
  [[nodiscard]] bool stretchesWidth() const override { return false; }

 private:
  double maxWidth_;
  Widget* child_{nullptr};
};

std::unique_ptr<Button> compactButton(const char* label) {
  auto button = std::make_unique<Button>(label);
  button->setCompact(true);
  return button;
}

std::unique_ptr<State> errorState(const std::string& message) {
  auto state = std::make_unique<State>();
  state->setText(message);
  state->setError(true);
  return state;
}

}  // namespace

PreferencesContent::PreferencesContent(contracts::PreferencesModel& preferences, contracts::UserDataModel& userData, contracts::KeybindingsModel* keybindings,
                                       std::function<std::unique_ptr<Widget>()> modemPane)
    : preferences_(preferences), userData_(userData), keybindings_(keybindings), modemPane_(std::move(modemPane)) {
  auto split = std::make_unique<SplitView>();
  split->setSideWidthRange(kSideWidthMinimum, kSideWidthMaximum);
  split->setSideWidth(kSideWidthInitial);
  auto tree = std::make_unique<Tree>();
  tree_ = tree.get();
  tree_->setOnSelect([this](const std::string& id) {
    // 离开页面时取消正在等的快捷键设置
    if (keybindings_ != nullptr) keybindings_->cancelCapture();
    selected_ = id;
    refresh();
  });
  split->setSide(std::move(tree));
  auto pane = std::make_unique<ScrollArea>();
  pane->setHorizontalScroll(true);
  pane_ = pane.get();
  split->setMain(std::move(pane));
  split_ = static_cast<SplitView*>(addChild(std::move(split)));

  refresh();
  unsubscribePreferences_ = preferences_.subscribe([this] { refresh(); });
  if (keybindings_ != nullptr) unsubscribeKeybindings_ = keybindings_->subscribe([this] { refresh(); });
}

PreferencesContent::~PreferencesContent() {
  if (unsubscribePreferences_) unsubscribePreferences_();
  if (unsubscribeKeybindings_) {
    unsubscribeKeybindings_();
    // 对话框关闭时还在等按键的设置不再等
    keybindings_->cancelCapture();
  }
}

Size PreferencesContent::measure(Size available) { return split_->measure(available); }

Size PreferencesContent::minimumSize() {
  // 还没有挂到窗口上时量不出文字，不缓存
  if (host() == nullptr) return Size{};
  const contracts::PreferencesView view = preferences_.view();
  const contracts::UserDataView userData = userData_.view();
  const contracts::KeybindingsView keys = keybindings_ != nullptr ? keybindings_->view() : contracts::KeybindingsView{};
  std::string signature;
  for (const contracts::PreferenceGroupView& group : view.groups) signature += signatureOf(view, &group, userData) + '\x1c';
  if (keybindings_ != nullptr) signature += keybindingsSignature(keys);
  if (signature != minimumSignature_) {
    // 各分组的右边内容都临时挂到本控件上量一遍：宽度取最宽的一页，高度取在这个宽度下最高的一页；“调制解调器”与“快捷键”页有滚动，只算宽度、不算高度
    std::vector<std::unique_ptr<RowWidgets>> scratch;
    std::vector<std::unique_ptr<KeybindingWidgets>> scratchKeys;
    std::pair<Button*, Button*> userDataButtons{nullptr, nullptr};
    Button* scratchResetAll = nullptr;
    std::vector<Widget*> panes;
    double width = 0;
    for (const contracts::PreferenceGroupView& group : view.groups) {
      Widget* pane = addChild(buildPane(view, &group, userData, scratch, userDataButtons, true));
      panes.push_back(pane);
      width = std::max(width, pane->measure(Size{}).width);
    }
    if (modemPane_ != nullptr) {
      Widget* scratchPhoneLine = nullptr;
      Widget* modemPane = addChild(buildModemPane(scratchPhoneLine));
      width = std::max(width, modemPane->measure(Size{}).width);
      removeChild(modemPane);
    }
    Widget* keysPane = nullptr;
    if (keybindings_ != nullptr) {
      keysPane = addChild(buildKeybindingsPane(keys, scratchKeys, scratchResetAll, true));
      width = std::max(width, keysPane->measure(Size{}).width);
    }
    double height = 0;
    for (Widget* pane : panes) height = std::max(height, pane->measure(Size{width, 0}).height);
    for (Widget* pane : panes) removeChild(pane);
    if (keysPane != nullptr) removeChild(keysPane);
    minimumSignature_ = signature;
    paneMinimum_ = Size{width, height};
  }
  return Size{split_->sideExtent() + paneMinimum_.width, std::max(paneMinimum_.height, tree_->measure(Size{}).height)};
}

void PreferencesContent::arrange(const Rect& bounds) {
  setBounds(bounds);
  // 左栏最宽不超过窗口宽度的一半，右边内容放不下时出滚动条
  const double sideMaximum = std::clamp(bounds.width / 2.0, kSideWidthMinimum, kSideWidthMaximum);
  if (sideMaximum != appliedSideMaximum_) {
    appliedSideMaximum_ = sideMaximum;
    split_->setSideWidthRange(kSideWidthMinimum, sideMaximum);
  }
  split_->arrange(bounds);
}

std::string PreferencesContent::signatureOf(const contracts::PreferencesView& view, const contracts::PreferenceGroupView* group, const contracts::UserDataView& userData) {
  std::string signature = std::to_string(static_cast<int>(view.load)) + '\x1f' + view.message + '\x1f' + (group != nullptr ? group->id : std::string()) + '\x1d';
  if (group == nullptr) return signature;
  for (const contracts::PreferenceRow& row : group->rows) {
    signature += row.id + '\x1f' + std::to_string(static_cast<int>(row.control)) + '\x1f' + row.label + '\x1f' + row.description + '\x1f' + (row.directoryPicker ? 'p' : '-');
    for (const contracts::PreferenceChoice& option : row.options) signature += '\x1f' + option.value + '\x1f' + option.label;
    signature += '\x1e';
  }
  if (group->id == kAppGroupId) signature += userData.directory + '\x1f' + userData.switchLabel + '\x1f' + userData.unavailableReason + '\x1e';
  return signature;
}

void PreferencesContent::refresh() {
  const contracts::PreferencesView view = preferences_.view();
  const contracts::UserDataView userDataView = userData_.view();
  const contracts::KeybindingsView keys = keybindings_ != nullptr ? keybindings_->view() : contracts::KeybindingsView{};

  std::string treeSignature;
  for (const contracts::PreferenceGroupView& group : view.groups) treeSignature += group.id + '\x1f' + group.label + '\x1e';
  if (modemPane_ != nullptr) treeSignature += std::string(kModemGroupId) + '\x1f' + tr(kModemLabel) + '\x1e';
  if (keybindings_ != nullptr) treeSignature += std::string(kKeybindingsGroupId) + '\x1f' + tr(kKeybindingsLabel) + '\x1e';
  if (treeSignature != treeSignature_) {
    treeSignature_ = treeSignature;
    std::vector<TreeItem> items;
    for (const contracts::PreferenceGroupView& group : view.groups) items.push_back({group.id, group.label});
    if (modemPane_ != nullptr) items.push_back({kModemGroupId, tr(kModemLabel)});
    if (keybindings_ != nullptr) items.push_back({kKeybindingsGroupId, tr(kKeybindingsLabel)});
    tree_->setItems(std::move(items));
  }

  // 选中的分组不在清单里（还没读到、核心重启）时取第一个；“调制解调器”与“快捷键”分组不依赖核心，一直可选
  const bool onModem = modemPane_ != nullptr && selected_ == kModemGroupId;
  const bool onKeybindings = keybindings_ != nullptr && selected_ == kKeybindingsGroupId;
  const contracts::PreferenceGroupView* current = nullptr;
  if (!onModem && !onKeybindings) {
    const auto found = std::find_if(view.groups.begin(), view.groups.end(), [this](const contracts::PreferenceGroupView& group) { return group.id == selected_; });
    current = found != view.groups.end() ? &*found : (view.groups.empty() ? nullptr : &view.groups.front());
    selected_ = current != nullptr ? current->id : std::string();
  }
  tree_->setSelectedId(selected_);

  const std::string signature = onModem ? std::string("modem\x1d") : (onKeybindings ? keybindingsSignature(keys) : signatureOf(view, current, userDataView));
  if (signature != paneSignature_) {
    paneSignature_ = signature;
    if (onModem) {
      rows_.clear();
      keybindingRows_.clear();
      resetAllKeybindings_ = nullptr;
      userDataLink_ = nullptr;
      userDataSwitch_ = nullptr;
      pane_->setContent(buildModemPane(phoneLineContent_));
      requestLayout();
    } else if (onKeybindings) {
      rebuildKeybindingsPane(keys);
    } else {
      rebuildPane(view, current, userDataView);
    }
  } else if (onKeybindings) {
    updateKeybindingRows(keys);
  } else if (!onModem && current != nullptr) {
    updateRows(*current);
  }
}

std::unique_ptr<Widget> PreferencesContent::buildModemPane(Widget*& phoneLineContent) {
  auto stack = std::make_unique<Stack>();
  stack->setPadding(Insets{0, kPaneRightPadding, 0, 0});
  auto panel = std::make_unique<Panel>();
  auto content = modemPane_();
  phoneLineContent = content.get();
  panel->addContent(std::move(content));
  stack->addChild(std::move(panel));
  return stack;
}

void PreferencesContent::rebuildPane(const contracts::PreferencesView& view, const contracts::PreferenceGroupView* group, const contracts::UserDataView& userData) {
  rows_.clear();
  keybindingRows_.clear();
  resetAllKeybindings_ = nullptr;
  phoneLineContent_ = nullptr;
  std::pair<Button*, Button*> userDataButtons{nullptr, nullptr};
  auto stack = buildPane(view, group, userData, rows_, userDataButtons, false);
  userDataLink_ = userDataButtons.first;
  userDataSwitch_ = userDataButtons.second;
  pane_->setContent(std::move(stack));
  requestLayout();
}

void PreferencesContent::rebuildKeybindingsPane(const contracts::KeybindingsView& view) {
  rows_.clear();
  userDataLink_ = nullptr;
  userDataSwitch_ = nullptr;
  phoneLineContent_ = nullptr;
  keybindingRows_.clear();
  resetAllKeybindings_ = nullptr;
  pane_->setContent(buildKeybindingsPane(view, keybindingRows_, resetAllKeybindings_, false));
  requestLayout();
}

std::unique_ptr<Stack> PreferencesContent::buildPane(const contracts::PreferencesView& view, const contracts::PreferenceGroupView* group, const contracts::UserDataView& userData, std::vector<std::unique_ptr<RowWidgets>>& rows,
                                                      std::pair<Button*, Button*>& userDataButtons, bool measuring) {
  auto stack = std::make_unique<Stack>();
  stack->setPadding(Insets{0, kPaneRightPadding, 0, 0});
  if (!measuring && view.load == contracts::PreferencesLoad::Failed) stack->addChild(errorState(view.message));

  if (group != nullptr && (!group->rows.empty() || group->id == kAppGroupId)) {
    auto list = std::make_unique<List>();
    for (const contracts::PreferenceRow& spec : group->rows) rows.push_back(makeRow(spec, *list));
    if (group->id == kAppGroupId) userDataButtons = addUserDataRow(*list, userData);
    if (measuring) {
      for (const auto& state : rows) state->reset->setVisible(true);
    }
    auto panel = std::make_unique<Panel>();
    panel->addContent(std::move(list));
    stack->addChild(std::move(panel));
  }
  return stack;
}

std::pair<Button*, Button*> PreferencesContent::addUserDataRow(List& list, const contracts::UserDataView& userData) {
  auto row = std::make_unique<SettingRow>();
  row->setStacked(true);
  row->setStackedControlMaxWidth(0);
  row->setLabel(tr(kUserDataLabel));
  row->setDescription(userData.unavailableReason.empty() ? std::string(tr(kUserDataDescription)) : std::string(tr(kUserDataDescription)) + "\n" + userData.unavailableReason);
  auto controls = std::make_unique<FlexBox>(FlexDirection::Column, false, kUserDataControlsGap, FlexAlign::Start);
  auto link = std::make_unique<Button>(userData.directory);
  link->setVariant(ButtonVariant::Link);
  link->setOnClick([this] { userData_.openDirectory(); });
  Button* linkRaw = link.get();
  controls->addChild(std::make_unique<MaxWidth>(std::move(link), kPathLinkMaxWidth));
  auto change = compactButton(userData.switchLabel.c_str());
  change->setEnabled(userData.unavailableReason.empty());
  change->setOnClick([this] { userData_.switchPlace(); });
  auto* changeRaw = static_cast<Button*>(controls->addChild(std::move(change)));
  row->setControl(std::move(controls));
  list.addRow(std::move(row));
  return {linkRaw, changeRaw};
}

std::unique_ptr<PreferencesContent::RowWidgets> PreferencesContent::makeRow(const contracts::PreferenceRow& spec, List& list) {
  auto state = std::make_unique<RowWidgets>();
  RowWidgets* raw = state.get();
  state->id = spec.id;
  state->control = spec.control;
  state->shownText = spec.text;
  const std::string id = spec.id;

  auto row = std::make_unique<SettingRow>();
  row->setStacked(true);
  row->setLabel(spec.label);
  row->setDescription(spec.description);
  auto controls = std::make_unique<::win32::ui::Row>();

  switch (spec.control) {
    case contracts::PreferenceControl::Choice: {
      auto select = std::make_unique<Select>();
      select->setAllowEmpty(false);
      std::vector<SelectOption> options;
      for (const contracts::PreferenceChoice& option : spec.options) options.push_back({option.value, option.label});
      select->setOptions(std::move(options));
      select->setValue(spec.text);
      select->setOnChange([this, id](const std::string& value) { preferences_.setChoice(id, value); });
      raw->select = static_cast<Select*>(controls->addChild(std::move(select)));
      break;
    }
    case contracts::PreferenceControl::Switch: {
      auto checkbox = std::make_unique<Checkbox>(tr(kSwitchOn));
      checkbox->setChecked(spec.checked);
      checkbox->setOnChange([this, id](bool checked) { preferences_.setSwitch(id, checked); });
      raw->checkbox = static_cast<Checkbox*>(controls->addChild(std::move(checkbox)));
      break;
    }
    case contracts::PreferenceControl::Integer:
    case contracts::PreferenceControl::Text: {
      auto input = std::make_unique<TextInput>();
      input->setValue(spec.text);
      input->setOnChange([raw](const std::string&) {
        raw->dirty = true;
        raw->resync = false;
        raw->input->setInvalid(false);
        if (!raw->error.empty()) {
          raw->error.clear();
          raw->row->setError({});
          raw->row->requestLayout();
        }
      });
      input->setOnBlur([this, raw] { submit(*raw); });
      input->setOnEnter([this, raw] { submit(*raw); });
      raw->input = static_cast<TextInput*>(controls->addChild(std::move(input)));
      break;
    }
  }

  if (spec.directoryPicker) {
    auto pick = compactButton(tr(kPick));
    pick->setOnClick([this, id] { preferences_.pickDirectory(id); });
    raw->pick = static_cast<Button*>(controls->addChild(std::move(pick)));
  }
  auto reset = compactButton(tr(kReset));
  reset->setVisible(spec.changed);
  reset->setOnClick([this, id] { preferences_.reset(id); });
  raw->reset = static_cast<Button*>(controls->addChild(std::move(reset)));

  row->setControl(std::move(controls));
  raw->row = static_cast<SettingRow*>(list.addRow(std::move(row)));
  return state;
}

std::string PreferencesContent::keybindingsSignature(const contracts::KeybindingsView& view) {
  std::string signature = "keybindings\x1d";
  for (const contracts::KeybindingGroupView& group : view.groups) {
    signature += group.id + '\x1f' + group.label + '\x1c';
    for (const contracts::KeybindingRowView& row : group.rows) signature += row.id + '\x1f' + row.label + '\x1e';
  }
  return signature;
}

std::unique_ptr<Stack> PreferencesContent::buildKeybindingsPane(const contracts::KeybindingsView& view, std::vector<std::unique_ptr<KeybindingWidgets>>& rows, Button*& resetAll, bool measuring) {
  auto stack = std::make_unique<Stack>();
  stack->setPadding(Insets{0, kPaneRightPadding, 0, 0});
  if (!measuring) {
    // 说明与“全部恢复默认”：说明是段落文字，量最小宽度时不计入
    auto callout = std::make_unique<Callout>();
    callout->setText(tr(kKeybindingsIntro));
    auto actions = std::make_unique<::win32::ui::Row>();
    auto all = compactButton(tr(kResetAllKeybindings));
    all->setEnabled(view.anyChanged);
    all->setOnClick([this] { keybindings_->resetAll(); });
    resetAll = static_cast<Button*>(actions->addChild(std::move(all)));
    callout->addContent(std::move(actions));
    stack->addChild(std::move(callout));
  }
  for (const contracts::KeybindingGroupView& group : view.groups) {
    auto list = std::make_unique<List>();
    for (const contracts::KeybindingRowView& spec : group.rows) rows.push_back(makeKeybindingRow(spec, *list, measuring));
    auto panel = std::make_unique<Panel>();
    panel->setTitle(group.label);
    panel->addContent(std::move(list));
    stack->addChild(std::move(panel));
  }
  return stack;
}

std::unique_ptr<PreferencesContent::KeybindingWidgets> PreferencesContent::makeKeybindingRow(const contracts::KeybindingRowView& spec, List& list, bool measuring) {
  auto widgets = std::make_unique<KeybindingWidgets>();
  KeybindingWidgets* raw = widgets.get();
  widgets->id = spec.id;

  auto row = std::make_unique<SettingRow>();
  row->setSideBySide(true);
  row->setLabel(spec.label);
  auto controls = std::make_unique<::win32::ui::Row>();

  auto shortcut = compactButton("");
  shortcut->setAutoIcon(false);
  shortcut->setMinWidth(kShortcutButtonMinWidth);
  // 正在等按键时再点同一个按钮就是取消
  shortcut->setOnClick([this, raw] {
    if (raw->capturing) keybindings_->cancelCapture();
    else keybindings_->startCapture(raw->id);
  });
  widgets->shortcut = static_cast<Button*>(controls->addChild(std::move(shortcut)));
  auto clear = compactButton(tr(kClear));
  clear->setOnClick([this, raw] { keybindings_->clear(raw->id); });
  widgets->clear = static_cast<Button*>(controls->addChild(std::move(clear)));
  auto reset = compactButton(tr(kReset));
  reset->setOnClick([this, raw] { keybindings_->reset(raw->id); });
  widgets->reset = static_cast<Button*>(controls->addChild(std::move(reset)));

  row->setControl(std::move(controls));
  widgets->row = static_cast<SettingRow*>(list.addRow(std::move(row)));
  applyKeybinding(*widgets, spec, measuring);
  return widgets;
}

bool PreferencesContent::applyKeybinding(KeybindingWidgets& widgets, const contracts::KeybindingRowView& spec, bool measuring) {
  bool layoutChanged = false;
  const std::string text = spec.capturing ? std::string(tr(kPressShortcut)) : (spec.shortcut.empty() ? std::string(tr(kNoShortcut)) : spec.shortcutText);
  if (text != widgets.shownText) {
    widgets.shownText = text;
    widgets.shortcut->setLabel(text);
    layoutChanged = true;
  }
  widgets.capturing = spec.capturing;
  widgets.shortcut->setToggled(spec.capturing ? std::optional<bool>(true) : std::nullopt);
  // 量尺寸时两个按钮都显示，控件列按最宽的情况算
  const bool clearShown = measuring || !spec.shortcut.empty();
  if (widgets.clear->visible() != clearShown) {
    widgets.clear->setVisible(clearShown);
    layoutChanged = true;
  }
  const bool resetShown = measuring || spec.changed;
  if (widgets.reset->visible() != resetShown) {
    widgets.reset->setVisible(resetShown);
    layoutChanged = true;
  }
  if (widgets.error != spec.error) {
    widgets.error = spec.error;
    widgets.row->setError(spec.error);
    layoutChanged = true;
  }
  return layoutChanged;
}

void PreferencesContent::updateKeybindingRows(const contracts::KeybindingsView& view) {
  bool layoutChanged = false;
  for (const contracts::KeybindingGroupView& group : view.groups) {
    for (const contracts::KeybindingRowView& spec : group.rows) {
      const auto widgets = std::find_if(keybindingRows_.begin(), keybindingRows_.end(), [&spec](const std::unique_ptr<KeybindingWidgets>& item) { return item->id == spec.id; });
      if (widgets != keybindingRows_.end() && applyKeybinding(**widgets, spec, false)) layoutChanged = true;
    }
  }
  if (resetAllKeybindings_ != nullptr) resetAllKeybindings_->setEnabled(view.anyChanged);
  if (layoutChanged) requestLayout();
}

void PreferencesContent::submit(RowWidgets& state) {
  if (!state.dirty) return;
  // 提交后输入框回到模型里的值（成功时是新值，失败或无变化时是原值）
  state.resync = true;
  const std::string message = preferences_.submitText(state.id, state.input->value());
  if (message.empty()) {
    // 已提交：到模型通知时输入框回到模型里的值，在此之前失焦等不再重复提交
    state.dirty = false;
    return;
  }
  state.resync = false;
  state.error = message;
  state.input->setInvalid(true);
  state.row->setError(message);
  state.row->requestLayout();
}

void PreferencesContent::updateRows(const contracts::PreferenceGroupView& group) {
  bool layoutChanged = false;
  for (const auto& state : rows_) {
    const auto spec = std::find_if(group.rows.begin(), group.rows.end(), [&state](const contracts::PreferenceRow& row) { return row.id == state->id; });
    if (spec == group.rows.end()) continue;
    switch (state->control) {
      case contracts::PreferenceControl::Choice: state->select->setValue(spec->text); break;
      case contracts::PreferenceControl::Switch: state->checkbox->setChecked(spec->checked); break;
      case contracts::PreferenceControl::Integer:
      case contracts::PreferenceControl::Text:
        // 输入中的内容只在模型里的值变了、或刚提交过时才被冲掉
        if (state->resync || spec->text != state->shownText) {
          state->input->setValue(spec->text);
          state->shownText = spec->text;
          state->dirty = false;
          state->resync = false;
          state->input->setInvalid(false);
          if (!state->error.empty()) {
            state->error.clear();
            state->row->setError({});
            layoutChanged = true;
          }
        }
        break;
    }
    if (state->reset->visible() != spec->changed) {
      state->reset->setVisible(spec->changed);
      layoutChanged = true;
    }
  }
  if (layoutChanged) requestLayout();
}

}  // namespace ember::win32::ui
