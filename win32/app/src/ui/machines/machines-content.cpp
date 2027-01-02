/*
 * ------------------------------------------------------------------------
 * 名称：machines-content.cpp
 * 说明：“机型与 ROM”对话框内容的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-21
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "ui/machines/machines-content.hpp"

#include <algorithm>

#include "win32/ui/callout.hpp"
#include "win32/ui/list.hpp"
#include "win32/ui/panel.hpp"
#include "win32/ui/progress-bar.hpp"
#include "win32/ui/setting-row.hpp"
#include "win32/ui/state.hpp"
#include "shared/i18n/i18n.hpp"

namespace ember::win32::ui {

using ::ember::i18n::tr;

using ::ember::i18n::trNoop;

namespace {

using namespace ::win32::ui;

/** 用户可见的文字。 */
constexpr const char* kRomIntro = trNoop("点“下载 ROM”自动获取，或点“从目录添加 ROM”选择电脑里已有的 ROM 文件。已添加的机型点“替换”可以换版本。");
constexpr const char* kRomAdd = trNoop("添加 ROM 文件");
constexpr const char* kRomReplace = trNoop("替换");
constexpr const char* kRomRemove = trNoop("移除");
constexpr const char* kRomOpenDirectory = trNoop("打开 ROM 目录");
constexpr const char* kRomAddFromDirectory = trNoop("从目录添加 ROM");
constexpr const char* kRomDownload = trNoop("下载 ROM");

/** 下载进度条的宽度。 */
constexpr double kDownloadBarWidth = 160;

/** 滚动区内容右边的留白（滚动条贴着对话框的右边，内容自己空出来）。 */
constexpr double kPaneRightPadding = 10;
/** 顶部说明段落的最小宽度：段落可以折行，但不窄到文字挤成一条（文字宽度至少约 420，再加上说明框的边框与内边距）。 */
constexpr double kIntroMinWidth = 460;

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

MachinesContent::MachinesContent(contracts::RomModel& rom) : rom_(rom) {
  auto pane = std::make_unique<ScrollArea>();
  pane_ = static_cast<ScrollArea*>(addChild(std::move(pane)));
  refresh();
  unsubscribe_ = rom_.subscribe([this] { refresh(); });
}

MachinesContent::~MachinesContent() {
  if (unsubscribe_) unsubscribe_();
}

Size MachinesContent::measure(Size available) { return pane_->measure(available); }

Size MachinesContent::minimumSize() {
  if (host() == nullptr) return Size{};
  const double list = listPanel_ != nullptr ? listPanel_->measure(Size{}).width : 0.0;
  return Size{std::max(list, kIntroMinWidth) + kPaneRightPadding, 0.0};
}

void MachinesContent::arrange(const Rect& bounds) {
  setBounds(bounds);
  pane_->arrange(bounds);
}

std::string MachinesContent::signatureOf(const contracts::RomView& view) {
  std::string signature = std::to_string(static_cast<int>(view.load)) + '\x1f' + view.message + '\x1f' + (view.downloading ? 'd' : '-') + '\x1e';
  for (const contracts::RomRow& row : view.rows) signature += row.machine + '\x1f' + row.name + '\x1f' + row.status + '\x1f' + (row.hasRom ? 'b' : '-') + (row.supported ? 's' : '-') + '\x1e';
  return signature;
}

void MachinesContent::refresh() {
  const contracts::RomView view = rom_.view();
  const std::string signature = signatureOf(view);
  if (signature == signature_) {
    // 下载进度变化只原地更新进度条，不重建列表
    if (downloadBar_ != nullptr) downloadBar_->setValue(view.downloadProgress);
    return;
  }
  signature_ = signature;
  rebuild(view);
}

void MachinesContent::rebuild(const contracts::RomView& view) {
  romRows_.clear();
  openDirectory_ = nullptr;
  addFromDirectory_ = nullptr;
  download_ = nullptr;
  downloadBar_ = nullptr;
  listPanel_ = nullptr;

  auto stack = std::make_unique<Stack>();
  stack->setPadding(Insets{0, kPaneRightPadding, 0, 0});

  auto callout = std::make_unique<Callout>();
  callout->setText(tr(kRomIntro));
  auto link = std::make_unique<Button>(tr(kRomOpenDirectory));
  link->setVariant(ButtonVariant::Link);
  link->setOnClick([this] { rom_.openDirectory(); });
  openDirectory_ = static_cast<Button*>(callout->addContent(std::move(link)));
  stack->addChild(std::move(callout));
  auto toolbar = std::make_unique<::win32::ui::Row>();
  auto addFromDirectory = std::make_unique<Button>(tr(kRomAddFromDirectory));
  addFromDirectory->setOnClick([this] { rom_.chooseDirectory(); });
  addFromDirectory_ = static_cast<Button*>(toolbar->addChild(std::move(addFromDirectory)));
  auto download = std::make_unique<Button>(tr(kRomDownload));
  download->setEnabled(!view.downloading);
  download->setOnClick([this] { rom_.download(); });
  download_ = static_cast<Button*>(toolbar->addChild(std::move(download)));
  if (view.downloading) {
    auto bar = std::make_unique<ProgressBar>();
    bar->setPreferredWidth(kDownloadBarWidth);
    bar->setValue(view.downloadProgress);
    downloadBar_ = static_cast<ProgressBar*>(toolbar->addChild(std::move(bar)));
  }
  stack->addChild(std::move(toolbar));
  if (view.load == contracts::MachinesLoad::Failed) stack->addChild(errorState(view.message));
  if (!view.rows.empty()) {
    auto list = std::make_unique<List>();
    for (const contracts::RomRow& spec : view.rows) {
      auto row = std::make_unique<SettingRow>();
      row->setSideBySide(true);
      row->setLabel(spec.name);
      row->setDescription(spec.status);
      auto controls = std::make_unique<::win32::ui::Row>();
      RomWidgets widgets;
      widgets.machine = spec.machine;
      const std::string machine = spec.machine;
      if (!spec.hasRom) {
        auto add = compactButton(tr(kRomAdd));
        add->setEnabled(spec.supported);
        add->setOnClick([this, machine] { rom_.choose(machine); });
        widgets.add = static_cast<Button*>(controls->addChild(std::move(add)));
      } else {
        auto replace = compactButton(tr(kRomReplace));
        replace->setEnabled(spec.supported);
        replace->setOnClick([this, machine] { rom_.choose(machine); });
        widgets.replace = static_cast<Button*>(controls->addChild(std::move(replace)));
        auto remove = compactButton(tr(kRomRemove));
        remove->setEnabled(spec.supported);
        remove->setOnClick([this, machine] { rom_.remove(machine); });
        widgets.remove = static_cast<Button*>(controls->addChild(std::move(remove)));
      }
      row->setControl(std::move(controls));
      list->addRow(std::move(row));
      romRows_.push_back(widgets);
    }
    auto panel = std::make_unique<Panel>();
    panel->addContent(std::move(list));
    listPanel_ = stack->addChild(std::move(panel));
  }

  pane_->setContent(std::move(stack));
  requestLayout();
}

}  // namespace ember::win32::ui
