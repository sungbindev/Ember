/*
 * ------------------------------------------------------------------------
 * 名称：rom-version-content.cpp
 * 说明：“选择 ROM 版本”小对话框内容的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-05
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "ui/machines/rom-version-content.hpp"

#include <algorithm>

#include "win32/ui/list.hpp"
#include "win32/ui/panel.hpp"
#include "win32/ui/setting-row.hpp"
#include "shared/i18n/i18n.hpp"

namespace ember::win32::ui {

using ::ember::i18n::tr;

using ::ember::i18n::trNoop;

namespace {

using namespace ::win32::ui;

/** 用户可见的文字。 */
constexpr const char* kUse = trNoop("使用");
constexpr const char* kCurrent = trNoop("当前使用");
constexpr const char* kManualButton = trNoop("手动添加文件");

/** 滚动区内容右边的留白（滚动条贴着对话框的右边，内容自己空出来）。 */
constexpr double kPaneRightPadding = 10;
/** 对话框内容的最小宽度：版本名与说明文字不挤成一条。 */
constexpr double kMinWidth = 380;

std::unique_ptr<Button> compactButton(const char* label) {
  auto button = std::make_unique<Button>(label);
  button->setCompact(true);
  return button;
}

}  // namespace

RomVersionContent::RomVersionContent(contracts::RomModel& rom) : rom_(rom) {
  auto pane = std::make_unique<ScrollArea>();
  pane_ = static_cast<ScrollArea*>(addChild(std::move(pane)));
  refresh();
  unsubscribe_ = rom_.subscribe([this] { refresh(); });
}

RomVersionContent::~RomVersionContent() {
  if (unsubscribe_) unsubscribe_();
}

Size RomVersionContent::measure(Size available) { return pane_->measure(available); }

Size RomVersionContent::minimumSize() {
  if (host() == nullptr || stack_ == nullptr) return Size{};
  const Size natural = stack_->measure(Size{});
  return Size{std::max(natural.width, kMinWidth), natural.height};
}

void RomVersionContent::arrange(const Rect& bounds) {
  setBounds(bounds);
  pane_->arrange(bounds);
}

std::string RomVersionContent::signatureOf(const contracts::RomChoiceView& view) {
  std::string signature = view.machine + '\x1f' + view.name + '\x1e';
  for (const contracts::RomChoice& choice : view.choices) signature += choice.fileName + '\x1f' + choice.label + '\x1f' + choice.detail + '\x1f' + (choice.selected ? 's' : '-') + '\x1e';
  return signature;
}

void RomVersionContent::refresh() {
  const contracts::RomChoiceView view = rom_.choiceView();
  const std::string signature = signatureOf(view);
  if (signature == signature_) return;
  signature_ = signature;
  rebuild(view);
}

void RomVersionContent::rebuild(const contracts::RomChoiceView& view) {
  choices_.clear();
  file_ = nullptr;

  auto stack = std::make_unique<Stack>();
  stack->setPadding(Insets{0, kPaneRightPadding, 0, 0});

  auto list = std::make_unique<List>();
  for (const contracts::RomChoice& choice : view.choices) {
    auto row = std::make_unique<SettingRow>();
    row->setSideBySide(true);
    row->setLabel(choice.label);
    row->setDescription(choice.detail);
    auto pick = compactButton(choice.selected ? tr(kCurrent) : tr(kUse));
    pick->setEnabled(!choice.selected);
    const std::string fileName = choice.fileName;
    pick->setOnClick([this, fileName] { rom_.pickVersion(fileName); });
    ChoiceWidgets widgets;
    widgets.fileName = choice.fileName;
    widgets.pick = pick.get();
    row->setControl(std::move(pick));
    list->addRow(std::move(row));
    choices_.push_back(widgets);
  }
  auto file = compactButton(tr(kManualButton));
  file->setOnClick([this] { rom_.pickFile(); });
  file_ = file.get();

  auto panel = std::make_unique<Panel>();
  panel->setTitle(view.name);
  panel->setAside(std::move(file));
  panel->addContent(std::move(list));
  stack->addChild(std::move(panel));

  stack_ = stack.get();
  pane_->setContent(std::move(stack));
  requestLayout();
}

}  // namespace ember::win32::ui
