/*
 * ------------------------------------------------------------------------
 * 名称：cheat-editor-content.cpp
 * 说明：“添加金手指”“编辑金手指”对话框内容的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-10
 * 备注：对话框的最小大小按几种情形里最大的算（金手指码、冻结、补丁、编辑冻结、编辑补丁），
 *       用户切换输入方式时对话框不用再变大。
 * ------------------------------------------------------------------------
 */

#include "ui/cheats/cheat-editor-content.hpp"

#include <algorithm>

#include "ui/cheats/cheats-widgets.hpp"

namespace ember::win32::ui {

using namespace cheats;

namespace {

using namespace ::win32::ui;

/** 用户可见的文字。 */
constexpr const char* kSave = trNoop("保存");
constexpr const char* kCancel = trNoop("取消");
constexpr const char* kModeLabel = trNoop("输入方式");
constexpr const char* kModeCode = trNoop("金手指码");
constexpr const char* kModeFields = trNoop("地址与值");
constexpr const char* kCodeLabel = trNoop("金手指码");
constexpr const char* kCodeHint = trNoop("Game Genie 码（6 或 8 个字母），或写成 AAAA:VV、AAAA:VVVV、AAAA?CC:VV（十六进制）");
constexpr const char* kNameLabel = trNoop("名称（可选）");
constexpr const char* kKindLabel = trNoop("种类");
constexpr const char* kKindFreeze = trNoop("冻结");
constexpr const char* kKindPatch = trNoop("补丁");
constexpr const char* kAddressLabel = trNoop("地址（十六进制）");
constexpr const char* kWidthLabel = trNoop("字节数");
constexpr const char* kValueLabel = trNoop("值");
constexpr const char* kCompareLabel = trNoop("比较值（可选）");
constexpr const char* kNumberHint = trNoop("十进制；十六进制写成 $63");

/** 输入项的宽度（逻辑像素），竖着排成一列，对话框也据此取宽。 */
constexpr double kContentWidth = 360;

}  // namespace

CheatEditorContent::CheatEditorContent(contracts::CheatsModel& model) : model_(model) {
  auto stack = std::make_unique<Stack>();

  // 从上到下：输入方式、（编辑时的信息行）、名称、种类，然后是金手指码，或地址、字节数、值、比较值
  auto mode = std::make_unique<RadioGroup>();
  mode->setHorizontal(true);
  mode->setOptions({{"code", tr(kModeCode), false}, {"fields", tr(kModeFields), false}});
  mode->setValue("code");
  mode->setOnChange([this](const std::string&) {
    if (!syncing_) applyVisibility(currentSituation());
  });
  mode_ = mode.get();
  modeBox_ = stack->addChild(fieldOf(kModeLabel, std::move(mode)));

  auto info = std::make_unique<Label>();
  info->setMuted(true);
  info_ = static_cast<Label*>(stack->addChild(std::move(info)));

  auto name = std::make_unique<TextInput>();
  name->setOnEnter([this] { saveEditor(); });
  name_ = name.get();
  nameBox_ = stack->addChild(fieldOf(kNameLabel, std::move(name)));

  auto kind = std::make_unique<RadioGroup>();
  kind->setHorizontal(true);
  kind->setOptions({{"freeze", tr(kKindFreeze), false}, {"patch", tr(kKindPatch), false}});
  kind->setValue("freeze");
  kind->setOnChange([this](const std::string&) {
    if (!syncing_) applyVisibility(currentSituation());
  });
  kind_ = kind.get();
  kindBox_ = stack->addChild(fieldOf(kKindLabel, std::move(kind)));

  auto code = std::make_unique<TextInput>();
  code->setOnChange([raw = code.get()](const std::string&) { raw->setInvalid(false); });
  code->setOnEnter([this] { saveEditor(); });
  code_ = code.get();
  codeField_ = static_cast<Field*>(stack->addChild(fieldOf(kCodeLabel, std::move(code), kCodeHint)));

  auto address = std::make_unique<TextInput>();
  address->setPlaceholder("$0075");
  address->setOnChange([raw = address.get()](const std::string&) { raw->setInvalid(false); });
  address->setOnEnter([this] { saveEditor(); });
  address_ = address.get();
  addressBox_ = stack->addChild(fieldOf(kAddressLabel, std::move(address)));

  auto width = std::make_unique<Select>();
  width->setAllowEmpty(false);
  width->setOptions(widthOptions());
  width->setValue("1");
  width_ = width.get();
  widthBox_ = stack->addChild(fieldOf(kWidthLabel, std::move(width)));

  auto value = std::make_unique<TextInput>();
  value->setPlaceholder(tr(kNumberHint));
  value->setOnChange([raw = value.get()](const std::string&) { raw->setInvalid(false); });
  value->setOnEnter([this] { saveEditor(); });
  value_ = value.get();
  valueBox_ = stack->addChild(fieldOf(kValueLabel, std::move(value)));

  auto compare = std::make_unique<TextInput>();
  compare->setPlaceholder(tr(kNumberHint));
  compare->setOnChange([raw = compare.get()](const std::string&) { raw->setInvalid(false); });
  compare->setOnEnter([this] { saveEditor(); });
  compare_ = compare.get();
  compareBox_ = stack->addChild(fieldOf(kCompareLabel, std::move(compare)));

  auto actions = std::make_unique<Actions>();
  actions->setJustifyEnd(true);
  auto save = std::make_unique<Button>(tr(kSave));
  save->setVariant(ButtonVariant::Primary);
  save->setAutoIcon(false);
  save->setOnClick([this] { saveEditor(); });
  save_ = static_cast<Button*>(actions->addChild(std::move(save)));
  auto cancel = std::make_unique<Button>(tr(kCancel));
  cancel->setAutoIcon(false);
  cancel->setOnClick([this] { model_.cancelEditor(); });
  cancel_ = static_cast<Button*>(actions->addChild(std::move(cancel)));
  stack->addChild(std::move(actions));

  stack_ = static_cast<Stack*>(addChild(std::move(stack)));
  refresh();
  unsubscribe_ = model_.subscribe([this] { refresh(); });
}

CheatEditorContent::~CheatEditorContent() {
  if (unsubscribe_) unsubscribe_();
}

Size CheatEditorContent::measure(Size available) { return stack_->measure(available); }

void CheatEditorContent::arrange(const Rect& bounds) {
  setBounds(bounds);
  stack_->arrange(bounds);
}

Size CheatEditorContent::minimumSize() {
  if (host() == nullptr) return Size{};
  const Situation actual = currentSituation();
  // 宽度固定；高度取各种情形里最高的
  const double width = kContentWidth;
  double height = 0;
  const Situation situations[] = {{true, true, false}, {true, false, false}, {true, false, true}, {false, false, false}, {false, false, true}};
  for (const Situation& situation : situations) {
    applyVisibility(situation);
    height = std::max(height, stack_->measure(Size{width, 0}).height);
  }
  applyVisibility(actual);
  return Size{width, height};
}

CheatEditorContent::Situation CheatEditorContent::currentSituation() const {
  Situation situation;
  situation.adding = adding_;
  situation.useCode = adding_ && mode_->value() == "code";
  situation.patch = adding_ ? kind_->value() == "patch" : editingPatch_;
  return situation;
}

void CheatEditorContent::applyVisibility(const Situation& situation) {
  const bool adding = situation.adding;
  const bool fields = adding && !situation.useCode;
  const bool editFreeze = !adding && !situation.patch;
  modeBox_->setVisible(adding);
  kindBox_->setVisible(fields);
  codeField_->setVisible(adding && situation.useCode);
  info_->setVisible(!adding);
  addressBox_->setVisible(fields);
  widthBox_->setVisible((fields && !situation.patch) || editFreeze);
  valueBox_->setVisible(fields || editFreeze);
  compareBox_->setVisible(fields && situation.patch);
  stack_->requestLayout();
}

contracts::CheatDraft CheatEditorContent::currentDraft() const {
  contracts::CheatDraft draft;
  draft.useCode = adding_ && mode_->value() == "code";
  draft.code = code_->value();
  draft.name = name_->value();
  draft.patch = adding_ ? kind_->value() == "patch" : editingPatch_;
  draft.address = address_->value();
  draft.value = value_->value();
  draft.compare = compare_->value();
  draft.width = widthOf(width_->value());
  return draft;
}

void CheatEditorContent::saveEditor() {
  const contracts::CheatDraftCheck check = model_.save(currentDraft());
  code_->setInvalid(check.code);
  address_->setInvalid(check.address);
  value_->setInvalid(check.value);
  compare_->setInvalid(check.compare);
}

void CheatEditorContent::clearInvalid() {
  code_->setInvalid(false);
  address_->setInvalid(false);
  value_->setInvalid(false);
  compare_->setInvalid(false);
}

void CheatEditorContent::refresh() {
  const contracts::CheatsView view = model_.view();
  const contracts::CheatEditor& editor = view.editor;
  adding_ = editor.editId == 0;
  editingPatch_ = editor.editingPatch;
  if (editor.revision != shownRevision_) {
    shownRevision_ = editor.revision;
    syncing_ = true;
    mode_->setValue(editor.draft.useCode ? "code" : "fields");
    code_->setValue(editor.draft.code);
    name_->setValue(editor.draft.name);
    kind_->setValue(editor.draft.patch ? "patch" : "freeze");
    address_->setValue(editor.draft.address);
    value_->setValue(editor.draft.value);
    compare_->setValue(editor.draft.compare);
    width_->setValue(std::to_string(editor.draft.width));
    syncing_ = false;
    clearInvalid();
  }
  infoText_.clear();
  if (!adding_) {
    for (const contracts::CheatRow& row : view.rows) {
      if (row.id == editor.editId) infoText_ = row.address + " · " + row.kind + (row.code.empty() ? "" : " · " + row.code);
    }
  }
  info_->setText(infoText_);
  applyVisibility(currentSituation());
}

}  // namespace ember::win32::ui
