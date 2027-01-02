/*
 * ------------------------------------------------------------------------
 * 名称：media-controller.hpp
 * 说明：介质模块的控制器：保存各软驱、磁带机与打印机的状态，执行载入镜像、取出、写保护、磁带的取出、播放（没有磁带时先选磁带）、录音与停止等操作，订阅核心事件与核心运行状态。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-25
 * 备注：状态变化时通知订阅者并让外壳重算命令与重画状态栏（软驱读写灯与软盘名取自这里的状态），所以设备面板没有展开时状态也是最新的；
 *       学习机写盘后核心会自动把镜像写回文件，界面没有保存操作；自动写回失败（media.floppySaveFailed）时用通知给出原因；
 *       软驱的读写状态与磁道、磁带的位置随机器运行不断变化，核心不推送，所以设备面板展开期间由界面经 refresh 定时读取，面板没有展开时不读取；
 *       打印机的状态在系统栏显示，运行期间由控制器经外壳定时器周期读取（打印中图标动画的帧由界面层推进）；
 *       失败时用通知提示；打印机每输出一页，用通知告知文件名，通知里带“打开输出目录”链接（规则见 docs/05-界面.md 第 4.3 节）。
 *       磁带的时间轴（声音大小与空白段）由核心在后台分析：读到磁带后、磁带的序号变了或还在分析中（读进度）时读取，收到 media.tapeAnalyzed 时立即再读；没有磁带时清空。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "contracts/core-gateway/core-gateway.hpp"
#include "contracts/media/media-model.hpp"
#include "contracts/shell/request-broker.hpp"
#include "contracts/shell/shell-registry.hpp"
#include "contracts/shell/shell-state-service.hpp"
#include "logic/media/media-rules.hpp"

namespace ember::win32::logic {

/** 介质模块的控制器。 */
class MediaController final : public contracts::MediaModel {
 public:
  /**
   * @param broker 请求中转：核心的请求与外壳自己处理的请求（载入镜像、载入磁带、选择录音文件）都经它。
   * @param core 核心网关：订阅核心事件与核心运行状态。
   * @param state 界面状态：主机还没有开机时，扩展槽按里面记住的已选机型显示。
   */
  MediaController(contracts::RequestBroker& broker, contracts::CoreGateway& core, contracts::ShellStateService& state);
  ~MediaController() override;
  MediaController(const MediaController&) = delete;
  MediaController& operator=(const MediaController&) = delete;

  /**
   * 接上外壳：订阅核心事件与核心运行状态，并读取初始状态。
   * @returns 断开的函数。
   */
  std::function<void()> attach(contracts::ShellApi& shell);

  // ---- 状态 ----
  /** 各软驱的状态，按编号排列；还没读到、核心不可用或主机没有软驱时为空。 */
  [[nodiscard]] const std::vector<FloppyState>& floppies() const { return floppies_; }
  /** 磁带机的状态；还没读到时没有值。 */
  [[nodiscard]] const std::optional<TapeState>& tape() const { return tape_; }
  /** 打印机的状态；主机没有打印机或还没读到时没有值。 */
  [[nodiscard]] const std::optional<PrinterState>& printer() const { return printer_; }
  /** 用户选的打印机（shared::kNoPrinter 等），取自界面状态。 */
  [[nodiscard]] const std::string& printerModel() const;
  /** 用户选的纸（shared::kNarrowPaper 或 kWidePaper），取自界面状态。 */
  [[nodiscard]] const std::string& printerPaper() const;
  /** 用户选的输出格式（shared::kPngFormat 或 kPdfFormat），取自界面状态。 */
  [[nodiscard]] const std::string& printerFormat() const;

  // ---- 操作 ----
  /** 把拖入窗口的软盘镜像载入软驱（编号来自外壳登记的拖入文件），不弹文件选择窗口。 */
  void insertDroppedFloppy(int drive, std::int64_t droppedId);
  /** 把拖入窗口的声音文件载入磁带机（只载入，不自动播放）。 */
  void loadDroppedTape(std::int64_t droppedId);

  // ---- MediaModel ----
  [[nodiscard]] contracts::MediaView view() const override;
  void insertFloppy(int drive) override;
  void ejectFloppy(int drive) override;
  void setWriteProtected(int drive, bool writeProtected) override;
  void ejectTape() override;
  void playTape() override;
  void recordTape() override;
  void stopTape() override;
  void seekTape(double seconds) override;
  [[nodiscard]] contracts::MediaTimelineView timelineView() const override;
  /** 保存到界面状态（下次启动沿用），并经 media.printerSetModel 告诉核心；失败时用通知提示。 */
  void setPrinterModel(const std::string& model) override;
  /** 保存到界面状态（下次启动沿用），并经 media.printerSetPaper 告诉核心；失败时用通知提示。 */
  void setPrinterWide(bool wide) override;
  /** 保存到界面状态（下次启动沿用），并经 media.printerSetFormat 告诉核心；失败时用通知提示。 */
  void setPrinterFormat(const std::string& format) override;
  /** 经 media.printerFlush 退纸；失败时用通知提示。 */
  void ejectPaper() override;
  /** 失败时用通知提示。 */
  void openPrinterDirectory() override;
  /** 插卡、导入卡 ROM、卸载都经核心的 machines.insertCard、machines.openCardRom、machines.removeCard；正在运行这个机型时接着重新开机生效，失败时用通知提示。 */
  void insertCard(int slot, const contracts::MediaSlotCard& card) override;
  void chooseCardRom(int slot) override;
  void removeCard(int slot) override;
  /** 经 machines.setPortDevice 换端口上的设备，立即生效；失败时用通知提示。 */
  void setPortDevice(const std::string& port, const std::string& device) override;
  /** 选 PC 通讯电缆共享目录：记住目录、送核心并把并口换成 PC 通讯电缆。 */
  void choosePcLinkDirectory() override;
  void refresh() override { refreshAll(); }
  [[nodiscard]] std::function<void()> subscribe(std::function<void()> handler) override;

 private:
  /** 执行一个请求：失败时用通知提示；结束后重新读取状态。 */
  void perform(const std::string& action, const std::string& request, nlohmann::json params);
  void report(const std::string& action, const std::string& reason);
  void handleEvent(const std::string& name, const nlohmann::json& data);
  void handleCoreStatus(const contracts::CoreStatus& status);
  void refreshAll();
  void refreshFloppies();
  void refreshPrinter();
  /** 接着调制解调器时读它的状态（modem.status），端口行用。 */
  void refreshModem();
  /** 把保存的打印机选择送给核心（核心每次启动都是 9 针），再读打印机状态。 */
  void sendPrinterModel();
  /** 把保存的纸送给核心（核心每次启动都是窄行）。 */
  void sendPrinterPaper();
  /** 把保存的输出格式送给核心（核心每次启动都是 PNG）。 */
  void sendPrinterFormat();
  /** 把保存的 PC 通讯共享目录送给核心（核心每次启动都不共享）。 */
  void sendPcLinkDirectory();
  /** 读当前主机的扩展槽（先 runtime.status 拿机型，还没有主机时取已记住的已选机型，再 machines.list 与 machines.listSlots）。 */
  void refreshExpansion();
  /** 读到机型的扩展槽后记下；读的过程中又发起了新的读取时丢弃这次结果。 */
  void applyExpansion(std::uint64_t request, const std::string& machine, bool firstFloppy, bool secondFloppy, std::vector<contracts::MediaSlotRow> slots);
  /** 读到机型的端口后记下；与扩展槽共用读取编号，读的过程中又发起了新的读取时丢弃这次结果。 */
  void applyPorts(std::uint64_t request, std::vector<contracts::MediaPortRow> ports);
  /** 槽位请求成功后：正在运行这个机型时重新开机让槽位生效，否则只重读状态。 */
  void applySlots(const std::string& machine);
  void refreshTape();
  /** 读取磁带的时间轴（分析结果由核心在后台算出，结果出来时核心发 media.tapeAnalyzed）。 */
  void refreshTimeline();
  void clear();
  void changed();
  /** 运行期间周期读取打印机状态（系统栏的打印机项用）；每次到点后再登记下一次。 */
  void startPrinterPoll();
  void stopPrinterPoll();
  /** 请求：回复只在仍接着外壳时处理。 */
  void ask(const std::string& name, nlohmann::json params, std::function<void(const contracts::CoreReply&)> done);

  contracts::RequestBroker& broker_;
  contracts::CoreGateway& core_;
  contracts::ShellStateService& state_;
  contracts::ShellApi* shell_{nullptr};
  std::vector<std::function<void()>> stops_;
  /** 控制器存在期间为 true：回复到达时控制器已经销毁就不处理。 */
  std::shared_ptr<bool> alive_{std::make_shared<bool>(true)};
  /** 每次接上外壳加一：上一次接上时发出的请求，回复到了也不处理。 */
  std::uint64_t generation_{0};

  std::vector<FloppyState> floppies_;
  std::optional<PrinterState> printer_;
  /** 当前主机的扩展槽与槽里的卡。 */
  contracts::MediaExpansionRow expansion_;
  /** 当前主机的端口与端口上接的设备（machines.listPorts 的结果）。 */
  std::vector<contracts::MediaPortRow> ports_;
  /** 调制解调器的状态文字；主机没有接调制解调器时为空。 */
  std::string modemStatus_;
  std::uint64_t modemRequest_{0};
  /** 扩展槽对应的机型标识：有主机时是主机型号，没有时是已记住的已选机型；都没有时为空。 */
  std::string currentMachine_;
  /** 正在运行的主机型号；还没有开机时为空。 */
  std::string runningMachine_;
  std::optional<TapeState> tape_;
  /** 磁带的时间轴；没有磁带、还没读到时没有值，内容里的序号与磁带的序号不同时说明是上一盘的。 */
  std::optional<TimelineState> timeline_;
  /** 最近一次读取的编号：迟到的旧结果不覆盖新结果。 */
  std::uint64_t floppyRequest_{0};
  std::uint64_t printerRequest_{0};
  std::uint64_t expansionRequest_{0};
  std::uint64_t tapeRequest_{0};
  std::uint64_t timelineRequest_{0};
  std::map<int, std::function<void()>> listeners_;
  int nextListener_{1};
  /** 打印机状态的轮询定时器编号；0 表示没有登记。 */
  unsigned printerPollTimer_{0};
};

}  // namespace ember::win32::logic
