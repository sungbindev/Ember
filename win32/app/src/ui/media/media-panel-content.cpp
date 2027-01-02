/*
 * ------------------------------------------------------------------------
 * 名称：media-panel-content.cpp
 * 说明：设备面板内容的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-25
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "ui/media/media-panel-content.hpp"

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "win32/ui/layout.hpp"
#include "shared/i18n/i18n.hpp"

namespace ember::win32::ui {

using ::ember::i18n::tr;
using ::ember::i18n::trf;
using ::ember::i18n::trNoop;

namespace {

/** 槽菜单里“导入卡 ROM”与“卸载卡”两项的标识。 */
constexpr const char* kChooseRomId = "choose-rom";
constexpr const char* kRemoveCardId = "remove-card";

/** 定时读取状态的间隔（毫秒）。 */
constexpr unsigned kPollMilliseconds = 500;
/** 设备名列的宽度（逻辑像素，含图标）；刚好放下图标与“磁带机”“打印机”三个字。 */
constexpr double kLeadingWidth = 60;
/** 磁带位置列的宽度（逻辑像素）；能放下“28:09 / 28:09”（约 68）。 */
constexpr double kPositionWidth = 72;
/** 状态列的宽度（逻辑像素）；能放下最长的“读写中（磁道 79）”（约 100）。 */
constexpr double kStateWidth = 108;
/** 磁带机四个按钮的名称（悬停提示）。 */
constexpr const char* kPlayLabel = trNoop("播放");
constexpr const char* kRecordLabel = trNoop("录音");
constexpr const char* kStopLabel = trNoop("停止");
constexpr const char* kEjectLabel = trNoop("取出");
/** 接入物理设备且可用时，录音与停止按钮的悬停提示。 */
constexpr const char* kPhysicalRecordLabel = trNoop("录音：把声音输入保存成 WAV 文件");
constexpr const char* kPhysicalStopLabel = trNoop("停止录音并保存文件");
/** 菜单里目录行的最大字符数（含省略号）；超出时中间省略，保留开头与末尾的目录名。 */
constexpr std::size_t kDirectoryLineLimit = 48;

/** UTF-8 文本里每个字符的字节偏移，末尾补上文本长度。 */
std::vector<std::size_t> characterOffsets(const std::string& text) {
  std::vector<std::size_t> offsets;
  for (std::size_t i = 0; i < text.size(); ++i) {
    if ((static_cast<unsigned char>(text[i]) & 0xC0) != 0x80) offsets.push_back(i);
  }
  offsets.push_back(text.size());
  return offsets;
}

/** 超过限定字符数的文字中间省略：保留开头与末尾，中间换成省略号，不断开 UTF-8 字符。 */
std::string shortenMiddle(const std::string& text) {
  const std::vector<std::size_t> offsets = characterOffsets(text);
  const std::size_t count = offsets.size() - 1;
  if (count <= kDirectoryLineLimit) return text;
  const std::size_t head = (kDirectoryLineLimit - 1) / 2;
  const std::size_t tail = kDirectoryLineLimit - 1 - head;
  return text.substr(0, offsets[head]) + "…" + text.substr(offsets[count - tail]);
}

/** 行尾的只有图标的按钮：名称在悬停提示里。 */
::win32::ui::Button* addIconButton(::win32::ui::Widget& parent, const char* label, ::win32::ui::IconId icon, std::function<void()> onClick) {
  auto button = std::make_unique<::win32::ui::Button>(label);
  button->setVariant(::win32::ui::ButtonVariant::Ghost);
  button->setIconOnly(true);
  button->setCompact(true);
  button->setIcon(icon);
  button->setTooltip(label);
  button->setOnClick(std::move(onClick));
  return static_cast<::win32::ui::Button*>(parent.addChild(std::move(button)));
}

}  // namespace

MediaPanelContent::MediaPanelContent(contracts::MediaModel& model, std::function<void()> openDiskManager)
    : model_(model), openDiskManager_(std::move(openDiskManager)) {
  using ::win32::ui::IconId;
  auto list = std::make_unique<::win32::ui::RowList>();
  const contracts::MediaView view = model_.view();
  // 软驱 A 与软驱 B 两行的控件常驻，refresh 按机型支持情况显示或隐藏
  for (int drive = 0; drive < 2; ++drive) {
    auto item = std::make_unique<::win32::ui::RowListItem>();
    item->setLeading({"", IconId::DeviceFloppy, kLeadingWidth, true});
    item->setTitle("");
    item->addCell({"", kStateWidth, true});
    auto actions = std::make_unique<::win32::ui::Actions>();
    FloppyWidgets widgets;
    widgets.drive = drive;
    // 软驱行和磁带机行都有四个按钮，状态列才左边对齐
    widgets.manager = addIconButton(*actions, tr("媒体库"), IconId::Folder, [this] {
      if (openDiskManager_) openDiskManager_();
    });
    widgets.manager->setEnabled(static_cast<bool>(openDiskManager_));
    widgets.writeProtect = addIconButton(*actions, tr("写保护"), IconId::LockOpen, [this, drive] {
      for (const auto& floppy : model_.view().floppies) {
        if (floppy.drive == drive) model_.setWriteProtected(drive, !floppy.writeProtected);
      }
    });
    widgets.insert = addIconButton(*actions, tr("载入镜像"), IconId::FolderOpen, [this, drive] { model_.insertFloppy(drive); });
    widgets.eject = addIconButton(*actions, tr("取出"), IconId::PlayerEject, [this, drive] { model_.ejectFloppy(drive); });
    item->setActions(std::move(actions));
    widgets.item = static_cast<::win32::ui::RowListItem*>(list->addChild(std::move(item)));
    floppies_.push_back(widgets);
  }

  auto tape = std::make_unique<::win32::ui::RowListItem>();
  tape->setLeading({tr("磁带机"), IconId::DeviceAudioTape, kLeadingWidth, true});
  tape->setTitle(view.tape.disk);
  tape->addCell({view.tape.position, kPositionWidth, true});
  tape->addCell({view.tape.state, kStateWidth, true});
  auto tapeActions = std::make_unique<::win32::ui::Actions>();
  tape_.play = addIconButton(*tapeActions, tr(kPlayLabel), IconId::PlayerPlay, [this] { model_.playTape(); });
  tape_.record = addIconButton(*tapeActions, tr(kRecordLabel), IconId::PlayerRecord, [this] { model_.recordTape(); });
  tape_.stop = addIconButton(*tapeActions, tr(kStopLabel), IconId::PlayerStop, [this] { model_.stopTape(); });
  tape_.eject = addIconButton(*tapeActions, tr(kEjectLabel), IconId::PlayerEject, [this] { model_.ejectTape(); });
  tape->setActions(std::move(tapeActions));
  tape_.item = static_cast<::win32::ui::RowListItem*>(list->addChild(std::move(tape)));
  // 位置列（第 0 个信息列）可点击，打开时间轴弹层
  tape_.item->setCellAction(0, [this](const ::win32::ui::Rect& anchor) { toggleTimeline(anchor); });

  auto ports = std::make_unique<::win32::ui::RowListItem>();
  ports->setLeading({tr("端口"), IconId::Category, kLeadingWidth, true});
  auto portButtons = std::make_unique<::win32::ui::Wrap>();
  portsWrap_ = portButtons.get();
  ports->setMainWidget(std::move(portButtons));
  ports_ = static_cast<::win32::ui::RowListItem*>(list->addChild(std::move(ports)));

  auto expansion = std::make_unique<::win32::ui::RowListItem>();
  expansion->setLeading({tr("扩展槽"), IconId::Cpu, kLeadingWidth, true});
  auto slots = std::make_unique<::win32::ui::Wrap>();
  expansionSlots_ = slots.get();
  expansion->setMainWidget(std::move(slots));
  expansion_ = static_cast<::win32::ui::RowListItem*>(list->addChild(std::move(expansion)));

  list_ = static_cast<::win32::ui::RowList*>(addChild(std::move(list)));
  slotMenu_ = static_cast<::win32::ui::ContextMenu*>(addChild(std::make_unique<::win32::ui::ContextMenu>()));
  portMenu_ = static_cast<::win32::ui::ContextMenu*>(addChild(std::make_unique<::win32::ui::ContextMenu>()));
  refresh();
  unsubscribe_ = model_.subscribe([this] { refresh(); });
  // 展开时立刻读一次，之后定时读
  model_.refresh();
}

MediaPanelContent::~MediaPanelContent() {
  if (unsubscribe_) unsubscribe_();
}

::win32::ui::Size MediaPanelContent::measure(::win32::ui::Size available) { return list_->measure(available); }

void MediaPanelContent::arrange(const ::win32::ui::Rect& bounds) {
  Widget::arrange(bounds);
  scheduleRefresh();
}

void MediaPanelContent::scheduleRefresh() {
  if (timer_ == 0 && host() != nullptr) timer_ = host()->startTimer(this, kPollMilliseconds);
}

void MediaPanelContent::onTimer(unsigned id) {
  if (id != timer_) return;
  timer_ = 0;
  model_.refresh();
  scheduleRefresh();
}

void MediaPanelContent::refresh() {
  using ::win32::ui::IconId;
  const contracts::MediaView view = model_.view();
  bool layoutChanged = false;
  for (FloppyWidgets& widgets : floppies_) {
    const auto found = std::find_if(view.floppies.begin(), view.floppies.end(), [drive = widgets.drive](const contracts::MediaFloppyRow& row) { return row.drive == drive; });
    const bool visible = found != view.floppies.end();
    if (widgets.item->visible() != visible) {
      widgets.item->setVisible(visible);
      layoutChanged = true;
    }
    if (!visible) continue;
    const contracts::MediaFloppyRow& row = *found;
    if (widgets.label != row.label) {
      widgets.label = row.label;
      widgets.item->setLeading({row.label, IconId::DeviceFloppy, kLeadingWidth, true});
    }
    widgets.item->setTitle(row.disk);
    widgets.item->setCellText(0, row.state);
    widgets.writeProtect->setIcon(row.writeProtected ? IconId::Lock : IconId::LockOpen);
    widgets.writeProtect->setToggled(row.writeProtected);
    widgets.writeProtect->setEnabled(row.canWriteProtect);
    widgets.insert->setEnabled(row.canInsert);
    widgets.eject->setEnabled(row.canEject);
  }
  if (ports_->visible() != !view.ports.ports.empty()) {
    ports_->setVisible(!view.ports.ports.empty());
    layoutChanged = true;
  }
  if (expansion_->visible() != !view.expansion.slots.empty()) {
    expansion_->setVisible(!view.expansion.slots.empty());
    layoutChanged = true;
  }
  if (layoutChanged) requestLayout();
  tape_.item->setTitle(view.tape.disk);
  tape_.item->setCellText(0, view.tape.position);
  tape_.item->setCellText(1, view.tape.state);
  tape_.eject->setEnabled(view.tape.canEject);
  tape_.play->setEnabled(view.tape.canPlay);
  tape_.record->setEnabled(view.tape.canRecord);
  tape_.stop->setEnabled(view.tape.canStop);
  tape_.item->setCellActionEnabled(0, view.tape.canOpenTimeline);
  // 接入物理设备时载入、取出置灰，悬停提示改成原因；录音与停止可用时说明它们在物理设备下做什么；平时是按钮自己的名称
  const bool physical = !view.tape.physicalTip.empty();
  tape_.play->setTooltip(physical ? view.tape.physicalTip : tr(kPlayLabel));
  tape_.record->setTooltip(!physical ? tr(kRecordLabel) : view.tape.canRecord ? tr(kPhysicalRecordLabel) : view.tape.physicalTip);
  tape_.stop->setTooltip(!physical ? tr(kStopLabel) : view.tape.canStop ? tr(kPhysicalStopLabel) : view.tape.physicalTip);
  tape_.eject->setTooltip(physical ? view.tape.physicalTip : tr(kEjectLabel));
  syncPorts(view.ports);
  syncSlots(view.expansion);
  syncTimeline();
}

void MediaPanelContent::syncPorts(const contracts::MediaPortsRow& ports) {
  if (portButtons_.size() != ports.ports.size()) {
    while (!portButtons_.empty()) {
      portsWrap_->removeChild(portButtons_.back());
      portButtons_.pop_back();
    }
    portLabels_.clear();
    for (const contracts::MediaPortRow& port : ports.ports) {
      auto button = std::make_unique<::win32::ui::Button>("");
      button->setCompact(true);
      button->setAutoIcon(false);
      button->setIcon(::win32::ui::IconId::ChevronDown);
      button->setIconAtEnd(true);
      auto* added = static_cast<::win32::ui::Button*>(portsWrap_->addChild(std::move(button)));
      const std::string name = port.port;
      added->setOnClick([this, name, added] { showPortMenu(name, *added); });
      portButtons_.push_back(added);
    }
    requestLayout();
  }
  portLabels_.resize(portButtons_.size());
  bool labelsChanged = false;
  for (std::size_t i = 0; i < portButtons_.size(); ++i) {
    const contracts::MediaPortRow& port = ports.ports[i];
    const std::string label = trf("{port}：{device}", {{"port", port.label}, {"device", port.deviceText}});
    if (portLabels_[i] != label) labelsChanged = true;
    portLabels_[i] = label;
    portButtons_[i]->setLabel(label);
    portButtons_[i]->setEnabled(port.canChange);
  }
  if (labelsChanged) requestLayout();
}

void MediaPanelContent::showPortMenu(const std::string& port, const ::win32::ui::Button& button) {
  if (portMenu_->isOpen() && portMenu_->trigger() == &button) {
    portMenu_->close();
    return;
  }
  const contracts::MediaView view = model_.view();
  const auto found = std::find_if(view.ports.ports.begin(), view.ports.ports.end(), [&port](const contracts::MediaPortRow& row) { return row.port == port; });
  if (found == view.ports.ports.end() || !found->canChange) return;
  const contracts::MediaPortRow row = *found;
  std::vector<::win32::ui::MenuItem> items;
  for (const contracts::MediaPortChoice& choice : row.choices) {
    ::win32::ui::MenuItem item;
    item.id = "device:" + choice.device;
    item.label = choice.name;
    item.checked = row.device == choice.device;
    item.radio = true;
    /* PC 通讯电缆项：行尾按钮选共享目录并把并口换成它；
       名称下面的说明行写当前共享目录，没设置过写“未设置”，与名称是同一项。 */
    if (port == "parallel" && choice.device == "pclink") {
      item.actionLabel = tr("设置目录");
      item.actionId = "pclink-directory";
      item.detail = view.pcLinkDirectory.empty() ? std::string(tr("未设置")) : shortenMiddle(view.pcLinkDirectory);
    }
    items.push_back(std::move(item));
  }
  portMenu_->openAbove(button.bounds(), std::move(items), [this, port](const std::string& id) {
    if (id == "pclink-directory") {
      model_.choosePcLinkDirectory();
      return;
    }
    if (id.rfind("device:", 0) != 0) return;
    model_.setPortDevice(port, id.substr(7));
  }, false, &button);
}

void MediaPanelContent::syncSlots(const contracts::MediaExpansionRow& expansion) {
  if (slotButtons_.size() != expansion.slots.size()) {
    while (!slotButtons_.empty()) {
      expansionSlots_->removeChild(slotButtons_.back());
      slotButtons_.pop_back();
    }
    slotLabels_.clear();
    for (const contracts::MediaSlotRow& slot : expansion.slots) {
      auto button = std::make_unique<::win32::ui::Button>("");
      button->setCompact(true);
      button->setAutoIcon(false);
      button->setIcon(::win32::ui::IconId::ChevronDown);
      button->setIconAtEnd(true);
      auto* added = static_cast<::win32::ui::Button*>(expansionSlots_->addChild(std::move(button)));
      const int number = slot.slot;
      added->setOnClick([this, number, added] { showSlotMenu(number, *added); });
      slotButtons_.push_back(added);
    }
    // 槽数量改变会改变行内的布局占用，按控件库约定由使用方请求重新布局
    requestLayout();
  }
  slotLabels_.resize(slotButtons_.size());
  bool labelsChanged = false;
  for (std::size_t i = 0; i < slotButtons_.size(); ++i) {
    const contracts::MediaSlotRow& slot = expansion.slots[i];
    const std::string label = trf("{slot}：{card}", {{"slot", slot.label}, {"card", slot.cardText}});
    if (slotLabels_[i] != label) labelsChanged = true;
    slotLabels_[i] = label;
    slotButtons_[i]->setLabel(label);
  }
  // 按钮变宽后换行会变，行高与面板高度要跟着变
  if (labelsChanged) requestLayout();
}

void MediaPanelContent::showSlotMenu(int slot, const ::win32::ui::Button& button) {
  if (slotMenu_->isOpen() && slotMenu_->trigger() == &button) {
    slotMenu_->close();
    return;
  }
  const ::win32::ui::Rect anchor = button.bounds();
  const contracts::MediaView view = model_.view();
  const auto found = std::find_if(view.expansion.slots.begin(), view.expansion.slots.end(), [slot](const contracts::MediaSlotRow& row) { return row.slot == slot; });
  if (found == view.expansion.slots.end()) return;
  const contracts::MediaSlotRow row = *found;
  std::vector<::win32::ui::MenuItem> items;
  for (std::size_t i = 0; i < row.choices.size(); ++i) {
    ::win32::ui::MenuItem item;
    item.id = "card:" + std::to_string(i);
    item.label = row.choices[i].name;
    item.checked = row.card == row.choices[i];
    item.radio = true;
    items.push_back(std::move(item));
  }
  if (row.acceptsRomCards) {
    ::win32::ui::MenuItem choose;
    choose.id = kChooseRomId;
    choose.label = tr("导入卡 ROM");
    choose.separatorBefore = !items.empty();
    items.push_back(std::move(choose));
  }
  ::win32::ui::MenuItem remove;
  remove.id = kRemoveCardId;
  remove.label = tr("卸载卡");
  remove.disabled = !row.card;
  remove.separatorBefore = !items.empty() && !row.acceptsRomCards;
  items.push_back(std::move(remove));
  slotMenu_->openAbove(anchor, std::move(items), [this, slot, row](const std::string& id) {
    if (id == kChooseRomId) {
      model_.chooseCardRom(slot);
    } else if (id == kRemoveCardId) {
      model_.removeCard(slot);
    } else if (id.rfind("card:", 0) == 0) {
      const std::size_t index = static_cast<std::size_t>(std::stoul(id.substr(5)));
      if (index < row.choices.size()) model_.insertCard(slot, row.choices[index]);
    }
  }, false, &button);
}

void MediaPanelContent::toggleTimeline(const ::win32::ui::Rect& anchor) {
  if (timeline_ != nullptr && timeline_->isOpen()) {
    timeline_->close();
    return;
  }
  if (!model_.timelineView().available) return;
  if (timeline_ == nullptr) {
    timeline_ = std::make_unique<::win32::ui::TimelinePopup>();
    timeline_->setOnSeek([this](double seconds) { model_.seekTape(seconds); });
  }
  // 每次打开都重新设置包络
  shownSerial_ = -1;
  shownReady_ = false;
  timeline_->open(*tape_.item, anchor);
  syncTimeline();
}

void MediaPanelContent::syncTimeline() {
  if (timeline_ == nullptr || !timeline_->isOpen()) return;
  const contracts::MediaTimelineView view = model_.timelineView();
  if (!view.available) {
    timeline_->close();
    return;
  }
  timeline_->setDuration(view.duration);
  timeline_->setPosition(view.position);
  timeline_->setNotice(view.notice);
  if (view.serial == shownSerial_ && view.ready == shownReady_) return;
  shownSerial_ = view.serial;
  shownReady_ = view.ready;
  if (!view.ready) {
    timeline_->clearEnvelope();
    return;
  }
  std::vector<::win32::ui::TimelineRange> blanks;
  blanks.reserve(view.blanks.size());
  for (const contracts::MediaTimelineBlank& blank : view.blanks) blanks.push_back({blank.start, blank.end});
  timeline_->setEnvelope(view.peaks, view.step, std::move(blanks));
}

}  // namespace ember::win32::ui
