/*
 * ------------------------------------------------------------------------
 * 名称：cheats-content.cpp
 * 说明：“金手指”对话框内容的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-10
 * 备注：模型变化后不在当前的鼠标事件里重建表格（点击表格行与按钮就是表格自己的事件），
 *       而是用零毫秒的定时器延后到事件之外。
 * ------------------------------------------------------------------------
 */

#include "ui/cheats/cheats-content.hpp"

#include <algorithm>

#include "win32/ui/icon-id.hpp"
#include "ui/cheats/cheats-widgets.hpp"

namespace ember::win32::ui {

using ::ember::i18n::trf;
using namespace cheats;

namespace {

using namespace ::win32::ui;

/** 用户可见的文字。 */
constexpr const char* kMasterLabel = trNoop("启用金手指");
constexpr const char* kMasterHint = trNoop("关闭后，所有游戏的金手指都不起作用；已添加的金手指和它们各自的启用状态保持不变。");
constexpr const char* kTabList = trNoop("金手指");
constexpr const char* kTabSearch = trNoop("搜索");
constexpr const char* kAdd = trNoop("添加");
constexpr const char* kImport = trNoop("导入");
constexpr const char* kExport = trNoop("导出");
constexpr const char* kClear = trNoop("清空");
constexpr const char* kEdit = trNoop("编辑");
constexpr const char* kRemove = trNoop("删除");
constexpr const char* kUnpoweredTip = trNoop("机器没有通电时不能添加金手指");
constexpr const char* kLoading = trNoop("正在读取…");
constexpr const char* kNoMachine = trNoop("还没有开机。打开卡带，或在“机器”菜单里选择机型开机后，才能添加金手指。");
constexpr const char* kUnpowered = trNoop("机器没有通电：可以启用、停用、编辑和删除已有的金手指，添加与搜索要先开机。");
constexpr const char* kEmptyList = trNoop("这个游戏还没有金手指。点“添加”输入金手指码或地址与值，也可以到“搜索”页签里找地址。");
constexpr const char* kColumnEnabled = trNoop("启用");
constexpr const char* kColumnName = trNoop("名称");
constexpr const char* kColumnKind = trNoop("种类");
constexpr const char* kColumnAddress = trNoop("地址");
constexpr const char* kColumnValue = trNoop("值");
constexpr const char* kColumnCompare = trNoop("比较值");
constexpr const char* kColumnCode = trNoop("码");
constexpr const char* kColumnCurrent = trNoop("现值");
constexpr const char* kColumnPrevious = trNoop("上次");
constexpr const char* kEnabledTip = trNoop("启用或停用这一项");
constexpr const char* kCountText = trNoop("共 {count} 项，最多 {limit} 项");

constexpr const char* kSearchStart = trNoop("开始搜索");
constexpr const char* kSearchRestart = trNoop("重新开始");
constexpr const char* kSearchFilter = trNoop("筛选");
constexpr const char* kSearchClear = trNoop("清除");
constexpr const char* kSearchSigned = trNoop("有符号数");
constexpr const char* kSearchCompareLabel = trNoop("条件");
constexpr const char* kSearchValueLabel = trNoop("值");
constexpr const char* kSearchWidthLabel = trNoop("字节数");
constexpr const char* kNumberHint = trNoop("十进制；十六进制写成 $63");
constexpr const char* kCompareAny = trNoop("全部地址（不比较）");
constexpr const char* kCompareEqual = trNoop("等于");
constexpr const char* kCompareNotEqual = trNoop("不等于");
constexpr const char* kCompareGreater = trNoop("大于");
constexpr const char* kCompareLess = trNoop("小于");
constexpr const char* kCompareChanged = trNoop("变了");
constexpr const char* kCompareUnchanged = trNoop("没变");
constexpr const char* kCompareIncreased = trNoop("变大");
constexpr const char* kCompareDecreased = trNoop("变小");
constexpr const char* kSearchHint = trNoop("找“生命、金钱存在哪个地址”：先记下游戏里现在的数值，选“等于”填上它，点“开始搜索”；让数值变化后再选条件点“筛选”，重复到只剩几个地址，再点“添加金手指”。");
constexpr const char* kSearchResultsHere = trNoop("搜索结果显示在这里。");
constexpr const char* kSearchNoMatch = trNoop("没有符合条件的地址。");
constexpr const char* kSearchNoMachine = trNoop("还没有开机，不能搜索。");
constexpr const char* kSearchUnpowered = trNoop("机器没有通电，不能搜索。先开机。");
constexpr const char* kSearchLeft = trNoop("还剩 {count} 个地址。");
constexpr const char* kSearchLeftMore = trNoop("还剩 {count} 个地址，只列出前 {shown} 个，继续筛选缩小范围。");
constexpr const char* kAddFromMatch = trNoop("添加金手指");

/** 滚动区内容右边的留白（滚动条贴着对话框的右边，内容自己空出来）。 */
constexpr double kContentRightPadding = 10;
/** 总开关与页签之间的间距。 */
constexpr double kSectionGap = 16;
/** 搜索页签里左栏与右边表格离分隔线的距离。 */
constexpr double kPaneGap = 12;
/** 搜索页签左栏的初始宽度与范围。 */
constexpr double kSideWidth = 250;
constexpr double kSideMinWidth = 200;
constexpr double kSideMaxWidth = 360;

std::vector<SelectOption> startCompareOptions() {
  return {{"any", tr(kCompareAny)}, {"equal", tr(kCompareEqual)}, {"notEqual", tr(kCompareNotEqual)}, {"greater", tr(kCompareGreater)}, {"less", tr(kCompareLess)}};
}

std::vector<SelectOption> filterCompareOptions() {
  return {{"equal", tr(kCompareEqual)},     {"notEqual", tr(kCompareNotEqual)},     {"greater", tr(kCompareGreater)},       {"less", tr(kCompareLess)},
          {"changed", tr(kCompareChanged)}, {"unchanged", tr(kCompareUnchanged)}, {"increased", tr(kCompareIncreased)}, {"decreased", tr(kCompareDecreased)}};
}

}  // namespace

CheatsContent::CheatsContent(contracts::CheatsModel& model) : model_(model) {
  // 总开关
  auto master = std::make_unique<Checkbox>(tr(kMasterLabel));
  master->setOnChange([this](bool on) {
    if (!syncing_) model_.setMasterEnabled(on);
  });
  master_ = master.get();
  auto masterField = std::make_unique<Field>();
  masterField->setDescription(tr(kMasterHint));
  masterField->setControl(std::move(master));
  masterField_ = addChild(std::move(masterField));

  // 金手指页签
  auto listPane = std::make_unique<Stack>();
  listPane->setPadding(Insets{0, kContentRightPadding, 0, 0});
  auto toolbar = std::make_unique<Toolbar>();
  auto actions = std::make_unique<Actions>();
  auto add = std::make_unique<Button>(tr(kAdd));
  add->setVariant(ButtonVariant::Primary);
  add->setIcon(IconId::Plus);
  add->setOnClick([this] { model_.beginAdd(); });
  add_ = static_cast<Button*>(actions->addChild(std::move(add)));
  auto importButton = std::make_unique<Button>(tr(kImport));
  importButton->setIcon(IconId::FileUpload);
  importButton->setOnClick([this] { model_.importFile(); });
  import_ = static_cast<Button*>(actions->addChild(std::move(importButton)));
  auto exportButton = std::make_unique<Button>(tr(kExport));
  exportButton->setIcon(IconId::FileExport);
  exportButton->setOnClick([this] { model_.exportFile(); });
  export_ = static_cast<Button*>(actions->addChild(std::move(exportButton)));
  auto clear = std::make_unique<Button>(tr(kClear));
  clear->setVariant(ButtonVariant::Danger);
  clear->setIcon(IconId::Trash);
  clear->setOnClick([this] { model_.clearAll(); });
  clear_ = static_cast<Button*>(actions->addChild(std::move(clear)));
  toolbar->setActions(std::move(actions));
  toolbar_ = static_cast<Toolbar*>(listPane->addChild(std::move(toolbar)));

  auto notice = std::make_unique<State>();
  notice->setVisible(false);
  notice_ = static_cast<State*>(listPane->addChild(std::move(notice)));
  body_ = static_cast<Stack*>(listPane->addChild(std::make_unique<Stack>()));

  // 搜索页签：左边竖着排输入项与按钮，右边是结果表格（只有表格滚动）
  auto searchPane = std::make_unique<Stack>();
  searchPane->setPadding(Insets{0, kPaneGap, 0, 0});
  auto searchNotice = std::make_unique<State>();
  searchNotice->setVisible(false);
  searchNotice_ = static_cast<State*>(searchPane->addChild(std::move(searchNotice)));

  auto searchWidth = std::make_unique<Select>();
  searchWidth->setAllowEmpty(false);
  searchWidth->setOptions(widthOptions());
  searchWidth->setValue("1");
  searchWidth_ = searchWidth.get();
  searchPane->addChild(fieldOf(kSearchWidthLabel, std::move(searchWidth)));
  auto searchSigned = std::make_unique<Checkbox>(tr(kSearchSigned));
  searchSigned_ = searchSigned.get();
  searchPane->addChild(std::move(searchSigned));
  auto searchCompare = std::make_unique<Select>();
  searchCompare->setAllowEmpty(false);
  searchCompare->setOptions(startCompareOptions());
  searchCompare->setValue("equal");
  searchCompare_ = searchCompare.get();
  searchPane->addChild(fieldOf(kSearchCompareLabel, std::move(searchCompare)));
  auto searchValue = std::make_unique<TextInput>();
  searchValue->setOnChange([raw = searchValue.get()](const std::string&) { raw->setInvalid(false); });
  searchValue->setOnEnter([this] {
    if (searchStartedShown_) {
      searchValue_->setInvalid(!model_.searchFilter(currentSearch()).ok);
    } else {
      searchValue_->setInvalid(!model_.searchStart(currentSearch()).ok);
    }
  });
  searchValue_ = searchValue.get();
  searchValue->setPlaceholder(tr(kNumberHint));
  searchPane->addChild(fieldOf(kSearchValueLabel, std::move(searchValue)));

  auto searchActions = std::make_unique<Actions>();
  auto searchStart = std::make_unique<Button>(tr(kSearchStart));
  searchStart->setVariant(ButtonVariant::Primary);
  searchStart->setAutoIcon(false);
  searchStart->setOnClick([this] { searchValue_->setInvalid(!model_.searchStart(currentSearch()).ok); });
  searchStart_ = static_cast<Button*>(searchActions->addChild(std::move(searchStart)));
  auto searchFilter = std::make_unique<Button>(tr(kSearchFilter));
  searchFilter->setAutoIcon(false);
  searchFilter->setOnClick([this] { searchValue_->setInvalid(!model_.searchFilter(currentSearch()).ok); });
  searchFilter_ = static_cast<Button*>(searchActions->addChild(std::move(searchFilter)));
  auto searchClear = std::make_unique<Button>(tr(kSearchClear));
  searchClear->setAutoIcon(false);
  searchClear->setOnClick([this] { model_.searchClose(); });
  searchClear_ = static_cast<Button*>(searchActions->addChild(std::move(searchClear)));
  searchPane->addChild(std::move(searchActions));

  auto searchStatus = std::make_unique<Label>();
  searchStatus->setMuted(true);
  searchStatus->setWrap(true);
  searchStatus_ = static_cast<Label*>(searchPane->addChild(std::move(searchStatus)));

  auto matchBody = std::make_unique<Stack>();
  matchBody->setPadding(Insets{0, kContentRightPadding, 0, kPaneGap});
  matchBody_ = matchBody.get();
  auto matchScroll = std::make_unique<ScrollArea>();
  matchScroll->setContent(std::move(matchBody));
  auto split = std::make_unique<SplitView>();
  split->setSideWidthRange(kSideMinWidth, kSideMaxWidth);
  split->setSideWidth(kSideWidth);
  split->setSide(std::move(searchPane));
  split->setMain(std::move(matchScroll));

  auto listScroll = std::make_unique<ScrollArea>();
  listScroll->setContent(std::move(listPane));

  auto tabs = std::make_unique<Tabs>();
  tabs->setFillHeight(true);
  tabs->addTab("list", tr(kTabList), std::move(listScroll));
  tabs->addTab("search", tr(kTabSearch), std::move(split));
  tabs_ = static_cast<Tabs*>(addChild(std::move(tabs)));

  refresh();
  unsubscribe_ = model_.subscribe([this] {
    if (host() == nullptr) {
      refresh();
      return;
    }
    if (refreshTimer_ == 0) refreshTimer_ = host()->startTimer(this, 0);
  });
}

CheatsContent::~CheatsContent() {
  if (unsubscribe_) unsubscribe_();
  if (refreshTimer_ != 0 && host() != nullptr) host()->stopTimer(refreshTimer_);
}

void CheatsContent::onTimer(unsigned id) {
  if (id != refreshTimer_) return;
  refreshTimer_ = 0;
  refresh();
}

Size CheatsContent::measure(Size available) {
  const Size master = masterField_->measure(Size{available.width, 0});
  const Size tabs = tabs_->measure(Size{available.width, 0});
  return Size{available.width, master.height + kSectionGap + tabs.height};
}

void CheatsContent::arrange(const Rect& bounds) {
  setBounds(bounds);
  const Size master = masterField_->measure(Size{bounds.width, 0});
  masterField_->arrange(Rect{bounds.x, bounds.y, bounds.width, master.height});
  const double top = master.height + kSectionGap;
  tabs_->arrange(Rect{bounds.x, bounds.y + top, bounds.width, std::max(0.0, bounds.height - top)});
}

contracts::CheatSearchInput CheatsContent::currentSearch() const {
  contracts::CheatSearchInput input;
  input.width = widthOf(searchWidth_->value());
  input.isSigned = searchSigned_->checked();
  input.compare = searchCompare_->value();
  input.value = searchValue_->value();
  return input;
}

/* ---------------------------------------------------------------- 刷新 */

std::string CheatsContent::listSignatureOf(const contracts::CheatsView& view) {
  std::string signature = std::to_string(static_cast<int>(view.load)) + '\x1f' + view.message + '\x1f' + (view.available ? 'a' : '-') + (view.powered ? 'p' : '-') + '\x1d';
  for (const contracts::CheatRow& row : view.rows) {
    signature += std::to_string(row.id) + '\x1f' + (row.enabled ? 'e' : '-') + (row.patch ? 'p' : '-') + '\x1f' + row.name + '\x1f' + row.kind + '\x1f' + row.address + '\x1f' + row.value + '\x1f' + row.compare + '\x1f' + row.code + '\x1e';
  }
  return signature;
}

std::string CheatsContent::matchSignatureOf(const contracts::CheatsView& view) {
  std::string signature = std::string(view.search.started ? "s" : "-") + std::to_string(view.search.width) + '\x1d';
  for (const contracts::CheatMatchRow& match : view.search.matches) signature += match.addressText + '\x1f' + match.value + '\x1f' + match.previous + '\x1e';
  return signature;
}

void CheatsContent::refresh() {
  const contracts::CheatsView view = model_.view();

  syncing_ = true;
  master_->setChecked(view.enabled);
  syncing_ = false;

  syncToolbar(view);
  syncSearch(view);

  const std::string list = listSignatureOf(view);
  if (list != listSignature_) {
    listSignature_ = list;
    rebuildList(view);
  }
  const std::string matches = matchSignatureOf(view);
  if (matches != matchSignature_) {
    matchSignature_ = matches;
    rebuildMatches(view);
  }
}

void CheatsContent::syncToolbar(const contracts::CheatsView& view) {
  const bool ready = view.load == contracts::CheatsLoad::Ready;
  add_->setEnabled(ready && view.available && view.powered && static_cast<int>(view.rows.size()) < view.limit);
  if (ready && view.available && !view.powered) add_->setTooltip(tr(kUnpoweredTip));
  else add_->clearTooltip();
  import_->setEnabled(ready && view.available);
  export_->setEnabled(ready && !view.rows.empty());
  clear_->setEnabled(ready && !view.rows.empty());
  const std::string description = ready && view.available ? trf(kCountText, {{"count", view.rows.size()}, {"limit", view.limit}}) : std::string();
  if (description != shownDescription_) {
    shownDescription_ = description;
    toolbar_->setDescription(description);
    toolbar_->requestLayout();
  }
}

void CheatsContent::syncSearch(const contracts::CheatsView& view) {
  const bool ready = view.load == contracts::CheatsLoad::Ready;
  const bool started = view.search.started;
  const bool usable = ready && view.available && view.powered;
  if (started != searchStartedShown_) {
    searchStartedShown_ = started;
    searchCompare_->setOptions(started ? filterCompareOptions() : startCompareOptions());
    searchCompare_->setValue(started ? "changed" : "equal");
  }
  if (started) {
    searchWidth_->setValue(std::to_string(view.search.width));
    syncing_ = true;
    searchSigned_->setChecked(view.search.isSigned);
    syncing_ = false;
  }
  searchWidth_->setEnabled(!started);
  searchSigned_->setEnabled(!started);
  searchStart_->setLabel(tr(started ? kSearchRestart : kSearchStart));
  searchStart_->setEnabled(usable);
  searchFilter_->setEnabled(usable && started);
  searchClear_->setEnabled(started);

  std::string notice;
  if (ready && !view.available) notice = tr(kSearchNoMachine);
  else if (ready && !view.powered) notice = tr(kSearchUnpowered);
  searchNotice_->setText(notice);
  searchNotice_->setVisible(!notice.empty());

  std::string status;
  if (!started) status = tr(kSearchHint);
  else if (view.search.count > static_cast<std::int64_t>(view.search.matches.size())) status = trf(kSearchLeftMore, {{"count", view.search.count}, {"shown", view.search.matches.size()}});
  else status = trf(kSearchLeft, {{"count", view.search.count}});
  if (status != searchStatusText_) {
    searchStatusText_ = status;
    searchStatus_->setText(status);
    searchStatus_->setVisible(!status.empty());
    searchStatus_->requestLayout();
  }
}

/* ---------------------------------------------------------------- 表格 */

void CheatsContent::rebuildList(const contracts::CheatsView& view) {
  while (!body_->children().empty()) body_->removeChild(body_->children().front().get());
  table_ = nullptr;
  rowIds_.clear();
  rowChecks_.clear();
  rowEdits_.clear();
  rowRemoves_.clear();

  const bool ready = view.load == contracts::CheatsLoad::Ready;
  bool error = false;
  if (view.load == contracts::CheatsLoad::Failed) {
    noticeText_ = view.message;
    error = true;
  } else if (!ready) {
    noticeText_ = tr(kLoading);
  } else if (!view.available) {
    noticeText_ = tr(kNoMachine);
  } else if (!view.powered) {
    noticeText_ = tr(kUnpowered);
  } else if (view.rows.empty()) {
    noticeText_ = tr(kEmptyList);
  } else {
    noticeText_.clear();
  }
  notice_->setText(noticeText_);
  notice_->setError(error);
  notice_->setVisible(!noticeText_.empty());

  if (ready && !view.rows.empty()) {
    auto table = std::make_unique<Table>();
    table->addColumn({tr(kColumnEnabled), 0, true, false});
    table->addColumn({tr(kColumnName), 100, false, false, 0, true});
    table->addColumn({tr(kColumnKind), 0, true, true});
    table->addColumn({tr(kColumnAddress), 0, true, true});
    table->addColumn({tr(kColumnValue), 0, true, false});
    table->addColumn({tr(kColumnCompare), 0, true, true});
    table->addColumn({tr(kColumnCode), 0, true, true});
    table->addColumn({std::string(), 0, true, false});
    for (const contracts::CheatRow& row : view.rows) {
      std::vector<std::unique_ptr<Widget>> cells;
      const int id = row.id;
      auto check = std::make_unique<Checkbox>(std::string());
      check->setChecked(row.enabled);
      check->setTooltip(tr(kEnabledTip));
      check->setOnChange([this, id](bool on) { model_.setEnabled(id, on); });
      rowChecks_.push_back(check.get());
      cells.push_back(std::move(check));
      cells.push_back(Table::makeText(row.name));
      cells.push_back(Table::makeText(row.kind));
      cells.push_back(Table::makeText(row.address));
      cells.push_back(Table::makeText(row.value));
      cells.push_back(Table::makeText(row.compare));
      cells.push_back(Table::makeText(row.code));

      auto actions = std::make_unique<Actions>();
      auto edit = std::make_unique<Button>(tr(kEdit));
      edit->setCompact(true);
      edit->setAutoIcon(false);
      edit->setOnClick([this, id] { model_.beginEdit(id); });
      rowEdits_.push_back(static_cast<Button*>(actions->addChild(std::move(edit))));
      auto remove = std::make_unique<Button>(tr(kRemove));
      remove->setVariant(ButtonVariant::Danger);
      remove->setCompact(true);
      remove->setAutoIcon(false);
      remove->setOnClick([this, id] { model_.remove(id); });
      rowRemoves_.push_back(static_cast<Button*>(actions->addChild(std::move(remove))));
      cells.push_back(std::move(actions));

      table->addRow(std::move(cells));
      rowIds_.push_back(row.id);
    }
    table_ = static_cast<Table*>(body_->addChild(std::move(table)));
  }
  requestLayout();
}

void CheatsContent::rebuildMatches(const contracts::CheatsView& view) {
  while (!matchBody_->children().empty()) matchBody_->removeChild(matchBody_->children().front().get());
  matchTable_ = nullptr;
  matchButtons_.clear();
  if (view.search.matches.empty()) {
    auto empty = std::make_unique<State>();
    empty->setText(tr(view.search.started ? kSearchNoMatch : kSearchResultsHere));
    matchBody_->addChild(std::move(empty));
    requestLayout();
    return;
  }
  auto table = std::make_unique<Table>();
  table->addColumn({tr(kColumnAddress), 0, true, false});
  table->addColumn({tr(kColumnCurrent), 0, true, false, 0, true});
  table->addColumn({tr(kColumnPrevious), 0, true, true});
  table->addColumn({std::string(), 0, true, false});
  const int width = view.search.width;
  for (const contracts::CheatMatchRow& match : view.search.matches) {
    std::vector<std::unique_ptr<Widget>> cells;
    cells.push_back(Table::makeText(match.addressText));
    cells.push_back(Table::makeText(match.value));
    cells.push_back(Table::makeText(match.previous));
    auto add = std::make_unique<Button>(tr(kAddFromMatch));
    add->setCompact(true);
    add->setIcon(IconId::Plus);
    const int address = match.address;
    add->setOnClick([this, address, width] { model_.beginAddFromMatch(address, width); });
    matchButtons_.push_back(add.get());
    cells.push_back(std::move(add));
    table->addRow(std::move(cells));
  }
  matchTable_ = static_cast<Table*>(matchBody_->addChild(std::move(table)));
  requestLayout();
}

}  // namespace ember::win32::ui
