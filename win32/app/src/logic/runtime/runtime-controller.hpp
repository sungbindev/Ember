/*
 * ------------------------------------------------------------------------
 * 名称：runtime-controller.hpp
 * 说明：运行模块的控制器：保存机器状态、最近打开的清单、机型清单与已选机型、音量与画面设置，执行开机、断电、暂停、复位、取出卡带、打开卡带、调音量等操作，订阅核心事件与核心运行状态。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-25
 * 备注：状态变化时调用 setOnChanged 设置的回调与外壳的 refreshCommands，所以面板没有展开、显示区没有显示时状态也是最新的。
 *       “内建机型”里选中整机机型后直接用它的 ROM 开机（selectAndBootMachine，选中的机型保存在界面状态里，下次启动沿用，之后点“开机”直接开这个机型；已选的就是它且正在运行时再点什么都不做），不影响装入的卡带；打开卡带成功（cartridges.loaded）后已选机型跟随核心报告的主机（经典 FC，或卡带插进的整机：通电中的 Bit 79）。
 *       开机与断电是同一个操作（togglePower）：通电时断电；未通电时，已选机型是整机机型（学习机）就用它的 ROM 开机（不需要卡带，当前装的是别的主机也用它重新开机），
 *       已选机型是经典 FC 就要求已经装入 FC 卡带（从“文件→打开卡带”选 nes，选后直接开机），断电后再开机直接上电。
 *       操作失败时用通知提示；核心重启时状态先清成“未读到”，核心就绪后重新读取状态、音量、最近打开的清单与设置。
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
#include "contracts/runtime/runtime-model.hpp"
#include "contracts/shell/request-broker.hpp"
#include "contracts/shell/shell-registry.hpp"
#include "contracts/shell/shell-state-service.hpp"
#include "contracts/skins/skin-source.hpp"
#include "logic/runtime/runtime-rules.hpp"

namespace ember::win32::logic {

/** 运行模块的控制器。 */
class RuntimeController final : public contracts::RuntimeModel {
 public:
  /**
   * @param broker 请求中转：核心的请求与外壳自己处理的请求（打开卡带、最近打开）都经它。
   * @param core 核心网关：订阅核心事件与核心运行状态。
   * @param state 界面状态：保存已选机型。
   */
  RuntimeController(contracts::RequestBroker& broker, contracts::CoreGateway& core, contracts::ShellStateService& state);
  ~RuntimeController() override;
  RuntimeController(const RuntimeController&) = delete;
  RuntimeController& operator=(const RuntimeController&) = delete;

  /**
   * 接上外壳：订阅核心事件与核心运行状态，并读取初始状态。
   * @returns 断开的函数。
   */
  std::function<void()> attach(contracts::ShellApi& shell);

  // ---- 状态 ----
  [[nodiscard]] const std::optional<RuntimeStatus>& status() const { return status_; }
  [[nodiscard]] const std::vector<RecentCartridge>& recent() const { return recent_; }
  [[nodiscard]] const std::vector<MachineEntry>& machines() const { return machines_; }
  [[nodiscard]] const std::string& selectedMachine() const { return selectedMachine_; }
  [[nodiscard]] bool muted() const { return muted_; }
  [[nodiscard]] bool familyKeyboard() const { return familyKeyboard_; }
  /** 当前机器是否有彩色/单色拨动开关（中华学习机）。 */
  [[nodiscard]] bool colorSwitchAvailable() const { return status_ && status_->colorSwitch; }
  /** 拨动开关是否拨在彩色。 */
  [[nodiscard]] bool colorSwitchOn() const { return !status_ || status_->colorSwitchOn; }
  /** 当前机器是否有 BASIC 版本拨动开关（裕兴 BS2in1）。 */
  [[nodiscard]] bool basicVersionSwitchAvailable() const { return status_ && status_->basicVersionSwitch; }
  /** BASIC 版本开关的档位（0 = BS.2A，1 = BS PLUS）；没读到状态时是 0。 */
  [[nodiscard]] int basicVersion() const { return status_ ? status_->basicVersion : 0; }
  /** 手动选的制式：auto、ntsc、pal、dendy；没读到状态时是 auto。 */
  [[nodiscard]] std::string regionSetting() const { return status_ ? status_->regionSetting : std::string("auto"); }
  /** 当前机器是否是通电的中华学习机（“中华学习机按键”分组只在这时可用）。 */
  [[nodiscard]] bool cecComboAvailable() const { return status_ && status_->machine && isCecMachine(*status_->machine) && availability().softReset; }
  [[nodiscard]] contracts::RuntimeControls availability() const;
  /**
   * 调试服务的授权运行每一步都开始、结束一次，机器在运行与暂停之间来回切换；
   * 收到这类事件后的一小段时间内界面按“调试运行中”稳定显示，不跟着来回切换（画面不显示暂停图标，运行按钮保持一个图标）。
   * 用户自己暂停、继续、复位、断电、换卡带时立即结束这个状态。
   */
  [[nodiscard]] bool debugDriven() const;
  /** 界面显示用的机器状态：调试运行中时是运行中，其余取自核心报告的状态。 */
  [[nodiscard]] contracts::MachineState displayState() const;
  /** 暂停或继续按钮与菜单项的名称，随 displayState。 */
  [[nodiscard]] std::string pauseToggleLabel() const;

  // ---- 操作 ----
  /** 选择机型：只改已选机型并保存，不开机；已选机型已经是它时什么都不做。 */
  void selectMachine(const std::string& id);
  /** 设置画面比例并保存到界面状态；取值没有变化时什么都不做。 */
  void setScreenAspect(shared::ScreenAspect aspect);
  /** 设置画面色彩并保存到界面状态；取值没有变化时什么都不做。 */
  void setScreenColor(shared::ScreenColor color);
  /** 设置画面效果并保存到界面状态；取值没有变化时什么都不做。 */
  void setScreenFilter(shared::ScreenFilter filter);
  /** 设置电视效果并保存到界面状态；取值没有变化时什么都不做。 */
  void setTvEffect(shared::TvEffect effect);
  /** 显示或隐藏画面右上角的帧率（设置→显示帧率）并保存到界面状态。 */
  void toggleShowFps();
  /** 现在的运行速度（百分比），以核心报告的为准；状态还没读到时是 100。 */
  [[nodiscard]] int speedPercent() const;
  /** 现在是否正好是 percent 这一档速度（不限速时一档都不算）。 */
  [[nodiscard]] bool speedIs(int percent) const;
  /**
   * 设置运行速度（百分比）：经核心的 runtime.setSpeed，选的档位同时记到外壳设置里，
   * 下次启动与核心重启后沿用；已经是这一档时不再发给核心。
   */
  void setSpeed(int percent);
  /** 加快一档（见 fasterSpeed）；已经最快时什么都不做。 */
  void speedUp();
  /** 减慢一档（见 slowerSpeed）；已经最慢时什么都不做。 */
  void speedDown();
  /** “内建机型”菜单里选中一个整机机型：记住它并直接开机；已选的就是它且正在运行（通电，运行或暂停）时什么都不做，断电时点它则开机。 */
  void selectAndBootMachine(const std::string& id);
  /** 关闭（取出）卡带；没有卡带时什么都不做。 */
  void ejectCartridge();
  /** 弹出系统保存窗口把当前卡带与开机插件导出成 .enes 游戏包；没有卡带时什么都不做，用户取消时什么都不发生。 */
  void exportPackage();
  /** 弹出系统文件选择窗口打开卡带（选中后直接开机）；用户取消时什么都不发生。 */
  void openCartridge();
  /** 打开拖入窗口的卡带（编号来自外壳登记的拖入文件），和“打开卡带”一样选中后直接开机。 */
  void openDroppedCartridge(std::int64_t droppedId);
  /** 重新打开最近打开清单里的卡带。 */
  void openRecent(std::int64_t id);
  /** 清空最近打开的列表。 */
  void clearRecent();
  /** 接入或拔下 Family BASIC 键盘：经核心的 input.setFamilyKeyboard 设置（不保存，每次启动都是未接入），状态以核心的回复与 input.familyKeyboardChanged 事件为准。 */
  void toggleFamilyKeyboard();
  /** 拨动彩色/单色开关：经核心的 runtime.setColorSwitch 设置（不保存，每次启动都是彩色）；当前机器没有这个开关时不做什么。 */
  void toggleColorSwitch();
  /**
   * 拨动 BASIC 版本开关（0 = BS.2A，1 = BS PLUS）：经核心的 runtime.setBasicVersion 设置；
   * 开关参与地址译码，通电时设完接着硬复位让新版本生效，断电时只记下档位；
   * 当前机器没有这个开关或档位没变时不做什么。
   */
  void setBasicVersion(unsigned version);
  /**
   * 选制式（auto、ntsc、pal、dendy）：
   * 记到外壳设置里并经 runtime.setRegion 设给核心，核心在装着卡带时重新装配机器。
   */
  void setRegion(const std::string& region);
  /** 按住 keys 里的键再软复位（真机的“Ctrl+复位+某键”组合），核心在复位后再保持一阵才松开；软复位不可用时什么都不做。action 是失败时通知里的操作名。 */
  void softResetHolding(const std::string& action, const std::vector<std::string>& keys);
  /**
   * 设置把物理键位交给机器的函数（输入端口的 nativeKey）；按键映射的命令用它按下与松开机器上的键。
   * 没有设置时 pressMachineKey 什么也不做。
   */
  void setKeyInput(std::function<void(const std::string& code, bool down)> input) { keyInput_ = std::move(input); }
  /** 按下或松开机器上的一个物理键（键位名如 PageUp、F8）；松开不看机器状态，免得卡键。 */
  void pressMachineKey(const std::string& code, bool down);
  /** 设置读取系统剪贴板文字的函数（没有文字时返回空）；没有设置时“输入剪贴板文字”什么也不做。 */
  void setClipboardReader(std::function<std::optional<std::string>()> reader) { clipboardReader_ = std::move(reader); }
  /** 接上电视皮肤的来源：画面设置里带上当前皮肤，皮肤变化时通知订阅者；来源必须比控制器活得久。 */
  void setSkinSource(contracts::SkinSource& source);
  /** “输入剪贴板文字”现在是否可用：机器通电时才可用。 */
  [[nodiscard]] bool typingAvailable() const { return status_ && status_->machine && status_->powerOn; }
  /**
   * 把剪贴板里的文字当作按键敲进机器：经核心的 input.typeText，
   * 敲完或中断时由 input.typingFinished 事件通知。
   * 正在输入时再调用就停止输入（不再读剪贴板）；剪贴板里没有文字时通知提示；没有通电时什么也不做。
   */
  void typeClipboardText();

  // ---- 即时存档 ----
  /** 现在这台机器（机型与卡带）的 10 个存档槽；还没读到或没有机器时为空（菜单里按空槽显示）。 */
  [[nodiscard]] const std::vector<StateSlotView>& stateSlots() const { return stateSlots_; }
  /** 即时存档现在是否可用：机器通电，且机型与卡带支持。 */
  [[nodiscard]] bool stateAvailable() const { return status_ && status_->machine && status_->powerOn && status_->stateSupported; }
  /**
   * 把现在的状态存进第 slot 号槽（经核心的 states.saveSlot）；
   * 不可用时什么也不做，成功与失败都用通知说明。
   */
  void saveStateSlot(int slot);
  /** 读第 slot 号槽的存档（经核心的 states.loadSlot）；槽是空的或不可用时什么也不做。 */
  void loadStateSlot(int slot);
  /** 弹出保存文件窗口，把现在的状态存成 .es 文件；用户取消时什么也不发生。 */
  void saveStateFile();
  /** 弹出文件选择窗口，读一个 .es 存档文件；用户取消时什么也不发生。 */
  void loadStateFile();

  // ---- 录像、倒带与逐帧 ----
  /** 开始或停止录制；录制起点由核心保存。 */
  void toggleMovieRecording() override;
  /** 回放内存里的录像；回放中调用则停止。 */
  void toggleMoviePlayback() override;
  /** 经系统文件窗口保存或打开 .emov 录像。 */
  void saveMovie() override;
  void loadMovie() override;
  /** 回退约三秒，保持运行或暂停状态。 */
  void rewind() override;
  /** 经现有 runtime.step 播放选定帧数与声音，然后暂停。 */
  void stepForward() override;
  /** 设置逐帧运行按钮一次运行的帧数。 */
  void setStepFrames(int frames) override;

  // ---- RuntimeModel ----
  [[nodiscard]] contracts::RuntimeView view() const override;
  void togglePower() override;
  void togglePause() override;
  void softReset() override;
  void hardReset() override;
  void setVolume(int value) override;
  void toggleMute() override;
  void setScreenFocus(std::function<void()> focus) override { screenFocus_ = std::move(focus); }
  void releaseMouse() override {
    if (mouseRelease_) mouseRelease_();
  }
  void setMouseRelease(std::function<void()> release) override { mouseRelease_ = std::move(release); }
  [[nodiscard]] std::function<void()> subscribe(std::function<void()> handler) override;

  /** 界面语言切换后重新取数据（核心给的文字随语言变）。 */
  void languageChanged() { refreshAll(); }

 private:
  void perform(const std::string& action, const std::string& request, nlohmann::json params, bool refreshRecentAfter = false);
  void report(const std::string& action, const contracts::CoreReply& reply);
  void bootMachine(const std::string& id);
  void adjustSound(nlohmann::json params);
  void handleEvent(const std::string& name, const nlohmann::json& data);
  void handleCoreStatus(const contracts::CoreStatus& status);
  void refreshAll();
  /** 把外壳设置里保存的速度档位送给核心（核心每次启动都是 100，保存的是 100 时不发）。 */
  void applySavedSpeed();
  /** 核心就绪时把保存的制式再送给核心（保存的是自动时不发）。 */
  void applySavedRegion();
  void refreshStatus();
  void refreshRecent();
  void refreshMachines();
  void refreshVolume();
  void refreshFamilyKeyboard();
  void refreshSettings();
  /** 重新读即时存档槽。 */
  void refreshStateSlots();
  /** 读取录像状态，并在录制或回放期间定时刷新。 */
  void refreshMovieStatus();
  void scheduleMovieRefresh();
  /** 执行录像操作并更新面板；saveOrLoad 成功时给出通知。 */
  void movieOperation(const std::string& action, const std::string& request, nlohmann::json params, bool saveOrLoad = false);
  void applySetting(const std::string& id, const nlohmann::json& value);
  void changed();
  /** 开始或延长调试运行中的状态。 */
  void markDebugDriven();
  /** 立即结束调试运行中的状态。 */
  void clearDebugDriven();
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

  std::optional<RuntimeStatus> status_;
  std::vector<RecentCartridge> recent_;
  std::vector<MachineEntry> machines_;
  /** 即时存档槽及它属于哪台机器（见 stateSlotsKey）；机器变了才重新读。 */
  std::vector<StateSlotView> stateSlots_;
  std::string stateKey_;
  std::string selectedMachine_{kClassicMachine};
  int volume_{100};
  bool muted_{false};
  bool familyKeyboard_{false};
  /** 核心报告过的复位次数（最新状态回复到达后才增加，提示用的制式与速度同步更新）。 */
  unsigned resetCount_{0};
  /** 收到重新开始事件后待并入复位次数的条数。 */
  unsigned resetPending_{0};
  /** 核心报告过的调速次数（最新状态回复到达后才增加）。 */
  unsigned speedChangeCount_{0};
  /** 收到调速事件后待并入调速次数的条数。 */
  unsigned speedChangePending_{0};
  /** 读档之后，下一次读到状态时把核心里手动选的制式记到外壳设置里（存档带着存档时选的制式）。 */
  bool adoptRegionSetting_{false};
  contracts::ScreenSettings screen_;
  /** 最近一次读取状态的编号：迟到的旧结果不覆盖新结果。 */
  std::uint64_t statusRequest_{0};
  /** 最近一次调整声音的编号：迟到的旧结果不覆盖新结果。 */
  std::uint64_t soundRequest_{0};
  contracts::MovieView movie_;
  int stepFrames_{1};
  bool movieBusy_{false};
  bool stepping_{false};
  std::uint64_t movieRequest_{0};
  unsigned movieTimer_{0};
  std::function<void()> screenFocus_;
  std::function<void()> mouseRelease_;
  std::function<void(const std::string& code, bool down)> keyInput_;
  std::function<std::optional<std::string>()> clipboardReader_;
  contracts::SkinSource* skinSource_{nullptr};
  std::function<void()> skinUnsubscribe_;
  /** 核心是否正在把剪贴板文字当按键敲进机器。 */
  bool typing_{false};
  /** 是否处于调试运行中（见 debugDriven），以及结束它的定时器编号（0 表示没有）。 */
  bool debugDriven_{false};
  unsigned debugTimer_{0};
  std::map<int, std::function<void()>> listeners_;
  int nextListener_{1};
};

}  // namespace ember::win32::logic
