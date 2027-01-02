/*
 * ------------------------------------------------------------------------
 * 名称：media-panel-content.hpp
 * 说明：底部面板“设备”的内容：紧凑的信息行，每个设备一行，没有边框与表格线，鼠标悬停时整行变底色；只列当前机型支持的设备行：软驱 A、软驱 B 只在机型接了对应软驱时显示，端口行只在机型有端口时显示（只列机型有的端口），扩展槽行只在机型有槽时显示；磁带机对所有机型一直显示。软驱一行依次是名称（带图标）、盘片、状态、行尾的四个图标按钮（媒体库、写保护、载入镜像、取出）；磁带机一行是名称（带图标）、磁带、位置、状态与行尾的四个图标按钮（播放、录音、停止、取出）；端口一行是名称（带图标）与紧跟其后的端口按钮（显示“端口：设备”），点击弹出菜单列出这个端口能接的设备（接着的带勾），被占用的端口显示“被并口占用”一类，不能点；扩展槽一行是名称（带图标）与紧跟其后的内容（左对齐）：每个槽一个按钮（显示“槽名：卡名”，槽名是核心给的显示名（如“扩展芯片”），没有时是“槽 n”，空槽的卡名是“空”），点击弹出菜单：能插进这个槽的卡（插着的带勾）、“导入卡 ROM”（槽接受 ROM 卡时）、“卸载卡”。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-25
 * 备注：规则见 docs/05-界面.md 第 4.3 节；文字与按钮可用状态来自模型；展开期间每 500 毫秒让模型重新读取设备状态，面板收起时内容卸载、定时读取随之停止；
 *       状态列定宽，软驱行有四个按钮、磁带机行也有四个，所以磁带机与软驱的状态左边对齐、取出按钮在同一位置；按钮只有图标，名称在悬停提示里；写保护是按下态的图标按钮（锁）。
 *       磁带机的位置列可点击（里面有磁带且不在录音时）：在这一列上方打开时间轴弹层，弹层里的内容随每次刷新同步，松开鼠标时把定位位置交给模型；面板收起、内容卸载时弹层随之关闭。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "contracts/media/media-model.hpp"
#include "win32/ui/button.hpp"
#include "win32/ui/context-menu.hpp"
#include "win32/ui/layout.hpp"
#include "win32/ui/row-list.hpp"
#include "win32/ui/timeline-popup.hpp"
#include "win32/ui/widget.hpp"

namespace ember::win32::ui {

/** 设备面板的内容。 */
class MediaPanelContent final : public ::win32::ui::Widget {
 public:
  /** @param model 介质模块的模型，必须比本控件活得久。
   *  @param openDiskManager 打开“媒体库”对话框（软驱行的第一个按钮）；不给时这个按钮不可用。 */
  explicit MediaPanelContent(contracts::MediaModel& model, std::function<void()> openDiskManager = {});
  ~MediaPanelContent() override;

  [[nodiscard]] ::win32::ui::Size measure(::win32::ui::Size available) override;
  void arrange(const ::win32::ui::Rect& bounds) override;
  void onTimer(unsigned id) override;

  /** 软驱一行里的控件（测试用）；软驱 A 与软驱 B 两行的控件常驻，按机型支持情况显示或隐藏。 */
  struct FloppyWidgets {
    int drive{0};
    ::win32::ui::RowListItem* item{nullptr};
    ::win32::ui::Button* manager{nullptr};
    ::win32::ui::Button* writeProtect{nullptr};
    ::win32::ui::Button* insert{nullptr};
    ::win32::ui::Button* eject{nullptr};
    /** 行首已设置的名称，变了才重新设置。 */
    std::string label;
  };
  /** 磁带机一行里的控件（测试用）。 */
  struct TapeWidgets {
    ::win32::ui::RowListItem* item{nullptr};
    ::win32::ui::Button* eject{nullptr};
    ::win32::ui::Button* play{nullptr};
    ::win32::ui::Button* record{nullptr};
    ::win32::ui::Button* stop{nullptr};
  };
  [[nodiscard]] const std::vector<FloppyWidgets>& floppies() const { return floppies_; }
  [[nodiscard]] const TapeWidgets& tape() const { return tape_; }
  [[nodiscard]] ::win32::ui::RowListItem& expansionRow() { return *expansion_; }
  [[nodiscard]] ::win32::ui::RowListItem& portsRow() { return *ports_; }
  /** 端口行里的按钮（测试用），按模型给出的端口顺序。 */
  [[nodiscard]] const std::vector<::win32::ui::Button*>& portButtons() const { return portButtons_; }
  /** 端口的设备菜单（测试用）。 */
  [[nodiscard]] ::win32::ui::ContextMenu& portMenu() { return *portMenu_; }
  /** 扩展槽行里每个槽的按钮（测试用），按槽号排列。 */
  [[nodiscard]] const std::vector<::win32::ui::Button*>& slotButtons() const { return slotButtons_; }
  /** 槽的插卡菜单（测试用）。 */
  [[nodiscard]] ::win32::ui::ContextMenu& slotMenu() { return *slotMenu_; }
  /** 磁带时间轴弹层（测试用）；还没有打开过时为空。 */
  [[nodiscard]] ::win32::ui::TimelinePopup* timelinePopup() const { return timeline_.get(); }

 private:
  void refresh();
  /** 按模型里的端口重建或更新四个按钮的文字与可用状态。 */
  void syncPorts(const contracts::MediaPortsRow& ports);
  /** 点击一个端口的按钮：在按钮上方列出能接的设备（接着的带勾）；这个按钮的菜单已打开时关闭它。 */
  void showPortMenu(const std::string& port, const ::win32::ui::Button& button);
  /** 按模型里的槽重建或更新每个槽的按钮文字。 */
  void syncSlots(const contracts::MediaExpansionRow& expansion);
  /** 点击一个槽的按钮：在按钮上方列出能插的卡、“导入卡 ROM”与“卸载卡”；这个按钮的菜单已打开时关闭它。 */
  void showSlotMenu(int slot, const ::win32::ui::Button& button);
  void scheduleRefresh();
  /** 点击磁带位置列：弹层没有打开就打开，已打开就关闭。 */
  void toggleTimeline(const ::win32::ui::Rect& anchor);
  /** 把模型里的时间轴内容同步到已打开的弹层；不再可用（取出磁带、开始录音）时关闭它。 */
  void syncTimeline();

  contracts::MediaModel& model_;
  std::function<void()> openDiskManager_;
  ::win32::ui::RowList* list_{nullptr};
  std::vector<FloppyWidgets> floppies_;
  TapeWidgets tape_;
  ::win32::ui::RowListItem* expansion_{nullptr};
  ::win32::ui::RowListItem* ports_{nullptr};
  ::win32::ui::Wrap* portsWrap_{nullptr};
  std::vector<::win32::ui::Button*> portButtons_;
  /** 端口按钮上次设的文字，变了才重新布局。 */
  std::vector<std::string> portLabels_;
  ::win32::ui::ContextMenu* portMenu_{nullptr};
  ::win32::ui::Wrap* expansionSlots_{nullptr};
  std::vector<::win32::ui::Button*> slotButtons_;
  /** 槽按钮上次设的文字，变了才重新布局。 */
  std::vector<std::string> slotLabels_;
  ::win32::ui::ContextMenu* slotMenu_{nullptr};
  unsigned timer_{0};
  std::function<void()> unsubscribe_;
  std::unique_ptr<::win32::ui::TimelinePopup> timeline_;
  /** 弹层里已设置的包络属于哪盘磁带、是否已分析完：变了才重新设置，不在每次刷新时复制整份包络。 */
  std::int64_t shownSerial_{-1};
  bool shownReady_{false};
};

}  // namespace ember::win32::ui
