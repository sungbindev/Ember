/*
 * ------------------------------------------------------------------------
 * 名称：printer-popup-content.cpp
 * 说明：打印机面板内容的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-04
 * 备注：标题的字号与字重同底部面板的标题（13 号半粗）。
 * ------------------------------------------------------------------------
 */

#include "ui/media/printer-popup-content.hpp"

#include <algorithm>
#include <memory>
#include <string>

#include "win32/ui/layout.hpp"
#include "shared/i18n/i18n.hpp"

namespace ember::win32::ui {

using ::ember::i18n::tr;
using ::ember::i18n::trf;

namespace {

constexpr double kTitleFontSize = 13;
constexpr int kTitleFontWeight = 600;
/** 各行之间的间距（控件库的小间距），比默认的区块间距紧凑。 */
constexpr double kRowGap = 6;

/** 分段单选的两个选项，值与核心 media.printerSetModel 的 model 一致。 */
constexpr const char* kNinePin = "pins9";
constexpr const char* kTwentyFourPin = "pins24";

}  // namespace

PrinterPopupContent::PrinterPopupContent(contracts::MediaModel& model) : model_(model) {
  auto stack = std::make_unique<::win32::ui::Stack>();
  stack->setGap(kRowGap);

  auto title = std::make_unique<::win32::ui::Label>(tr("打印机"));
  title->setFontSize(kTitleFontSize);
  title->setFontWeight(kTitleFontWeight);
  title->setWrap(false);
  stack->addChild(std::move(title));

  auto choice = std::make_unique<::win32::ui::RadioGroup>();
  choice->setOptions({{kNinePin, tr("9 针")}, {kTwentyFourPin, tr("24 针")}});
  choice->setOnChange([this](const std::string& value) { model_.setPrinterModel(value); });
  choice_ = static_cast<::win32::ui::RadioGroup*>(stack->addChild(std::move(choice)));

  auto wide = std::make_unique<::win32::ui::Checkbox>(tr("宽行纸（136 列）"));
  wide->setTooltip(tr("只有 24 针打印机认宽行纸；从下一张纸起生效"));
  wide->setOnChange([this](bool on) { model_.setPrinterWide(on); });
  wide_ = static_cast<::win32::ui::Checkbox*>(stack->addChild(std::move(wide)));

  // 文字都不换行，内容变化时面板高度不变
  auto state = std::make_unique<::win32::ui::Label>("");
  state->setWrap(false);
  state_ = static_cast<::win32::ui::Label*>(stack->addChild(std::move(state)));
  auto pages = std::make_unique<::win32::ui::Label>("");
  pages->setWrap(false);
  pages->setMuted(true);
  pages_ = static_cast<::win32::ui::Label*>(stack->addChild(std::move(pages)));
  auto lastFile = std::make_unique<::win32::ui::Label>("");
  lastFile->setWrap(false);
  lastFile->setMuted(true);
  lastFile_ = static_cast<::win32::ui::Label*>(stack->addChild(std::move(lastFile)));

  auto actions = std::make_unique<::win32::ui::Actions>();
  auto eject = std::make_unique<::win32::ui::Button>(tr("退纸"));
  eject->setVariant(::win32::ui::ButtonVariant::Primary);
  eject->setCompact(true);
  eject->setTooltip(tr("输出纸上的全部内容，之后从新的一张纸开始打印"));
  eject->setOnClick([this] { model_.ejectPaper(); });
  eject_ = static_cast<::win32::ui::Button*>(actions->addChild(std::move(eject)));
  auto directory = std::make_unique<::win32::ui::Button>(tr("打开图片目录"));
  directory->setCompact(true);
  directory->setOnClick([this] { model_.openPrinterDirectory(); });
  directory_ = static_cast<::win32::ui::Button*>(actions->addChild(std::move(directory)));
  actions_ = stack->addChild(std::move(actions));

  stack_ = addChild(std::move(stack));
  refresh();
  unsubscribe_ = model_.subscribe([this] { refresh(); });
}

PrinterPopupContent::~PrinterPopupContent() {
  if (unsubscribe_) unsubscribe_();
}

::win32::ui::Size PrinterPopupContent::measure(::win32::ui::Size available) {
  if (available.width > 0) return stack_->measure(available);
  // 没有给定宽度时取固定部分（选项、宽行纸开关、按钮行）
  // 里最宽的；文件名这类随状态变的文字不计，免得面板宽度跳动
  double width = 0;
  for (::win32::ui::Widget* fixed : {static_cast<::win32::ui::Widget*>(choice_), static_cast<::win32::ui::Widget*>(wide_), actions_}) width = std::max(width, fixed->measure(::win32::ui::Size{}).width);
  return ::win32::ui::Size{width, stack_->measure(::win32::ui::Size{width, 0}).height};
}

void PrinterPopupContent::arrange(const ::win32::ui::Rect& bounds) {
  setBounds(bounds);
  stack_->arrange(bounds);
}

void PrinterPopupContent::refresh() {
  const contracts::MediaPrinterView view = model_.view().printer;
  choice_->setValue(view.model);
  wide_->setChecked(view.wide);
  wide_->setEnabled(view.canChooseWide);
  state_->setText(trf("状态：{state}", {{"state", view.state}}));
  pages_->setText(view.pages);
  lastFile_->setText(view.lastFile);
  eject_->setEnabled(view.canEject);
}

}  // namespace ember::win32::ui
