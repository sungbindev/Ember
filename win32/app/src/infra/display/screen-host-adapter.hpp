/*
 * ------------------------------------------------------------------------
 * 名称：screen-host-adapter.hpp
 * 说明：运行画面宿主的实现：持有平台层的画面子窗口、原始输入采集与手柄读取，把核心送来的帧交给画面子窗口显示，把独占键盘的按键、捕获鼠标的位移与手柄的状态转成输入端口的调用。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-16
 * 备注：规则见 docs/08-Win32原生外壳.md 第 5.5 节与 docs/05-界面.md 第 7 节：帧到界面线程后只取最新一帧上传并显示，旧帧丢弃；
 *       键盘独占期间的物理按键经扫描码对照表转成键位名，上报给机器；
 *       按下先经 setOnShellKey 问外壳，是已登记的快捷键就不上报，
 *       没登记的（含直接按的 F 键）上报给机器；
 *       不独占的“共享”采集时，F 键、Tab、Esc 与带 Ctrl、Alt、Meta 的组合留给外壳，不上报，
 *       已登记的快捷键也吞下（setIsShellShortcut 只查不执行，执行走窗口的键盘消息）；
 *       捕获鼠标期间指针的相对位移按画面的显示比例换算成标准帧的位移，
 *       按下滚轮键、双击右键（400 毫秒内两次右键按下）经 setOnMouseGesture 问外壳，
 *       是已登记的快捷键（默认按下滚轮键释放鼠标）就不送给机器；
 *       手柄每个画面帧（约 16 毫秒）读一次，状态变化时上报；窗口消息经 handleMessage 交给原始输入采集（WM_INPUT）。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "contracts/core-gateway/frame-source.hpp"
#include "contracts/input/screen-input.hpp"
#include "contracts/runtime/screen-host.hpp"
#include "contracts/skins/skin-frame-source.hpp"
#include "shared/input/shell-key-filter.hpp"

namespace ember::win32::platform {
class RawInputCapture;
class ScreenWindow;
class UiThread;
class Gamepads;
}  // namespace ember::win32::platform

namespace ember::win32::infra {

/** 画面延迟的摘要（毫秒）：核心发布一帧到它被画出。 */
struct DisplayLatency {
  /** 记录到的帧数。 */
  std::uint64_t count{0};
  double average{0};
  double p95{0};
  double max{0};
};

/** 运行画面宿主。 */
class ScreenHostAdapter final : public contracts::ScreenHost {
 public:
  /**
   * @param parentWindow 主窗口句柄（HWND）。
   * @param frames 核心的画面帧来源。
   * @param input 输入端口，独占键盘、捕获鼠标与手柄的事件都交给它。
   * @param ui 界面线程，手柄的定时读取用它。
   * @param onError 出错的记录（开启键盘独占失败等）。
   * @throws std::runtime_error 创建不出 Direct3D 11 设备（硬件与 WARP 都不行）时。
   */
  ScreenHostAdapter(void* parentWindow, contracts::FrameSource& frames, contracts::ScreenInput& input, platform::UiThread& ui, std::function<void(const std::string&)> onError);
  ~ScreenHostAdapter() override;
  ScreenHostAdapter(const ScreenHostAdapter&) = delete;
  ScreenHostAdapter& operator=(const ScreenHostAdapter&) = delete;

  /** 处理窗口消息，作为窗口宿主的消息钩子之一使用；只处理 WM_INPUT。 */
  bool handleMessage(unsigned message, std::uintptr_t wParam, std::intptr_t lParam, std::intptr_t& result);

  /** 开始记录每一帧从核心发布到画出的延迟（仅开发期的诊断用）。 */
  void enableLatencyRecording() { recordLatency_ = true; }
  /** 到现在记录到的延迟摘要；没有记录时全是 0。 */
  [[nodiscard]] DisplayLatency latency() const;

  // ---- ScreenHost ----
  void setBounds(const shared::ScreenRect& rect) override;
  void setView(shared::ScreenAspect aspect, shared::ScreenScaling scaling, shared::ScreenFilter filter, shared::ScreenColor color, bool showAllLines) override;
  void setTvEffect(shared::TvEffect effect) override;
  void setSkin(const std::shared_ptr<const shared::SkinPackage>& skin) override;
  void setSkinPowered(bool powered) override;
  [[nodiscard]] double nominalRatio() const override;
  void setFrameVisible(bool visible) override;
  /**
   * 最近显示的一帧（已按“显示全部 240 行”裁好，转成预览位图的格式），机器没有画面时为空；
   * 同一帧重复取到同一个对象。给皮肤对话框的预览用。
   */
  [[nodiscard]] std::shared_ptr<const contracts::SkinPreviewBitmap> previewFrame();
  [[nodiscard]] std::uint64_t publishedFrames() const override { return frames_.stats().published; }
  void setOverlay(const std::uint8_t* pixels, int width, int height, const std::vector<shared::ScreenRect>& glass, int glassRadius) override;
  [[nodiscard]] std::optional<shared::FramePoint> toFramePoint(double x, double y) const override;
  void setKeyboardMode(contracts::KeyboardMode mode) override;
  bool setMouseCaptured(bool captured) override;
  void setOnMouseGesture(std::function<bool(const std::string& gesture)> handler) override { onMouseGesture_ = std::move(handler); }
  void setOnMachineCursorLost(std::function<void()> handler) override { onCursorLost_ = std::move(handler); }

  /**
   * 键盘独占期间按下按键时调用（参数是虚拟键码与 shared 快捷键修饰键的位和，按住不放只调用一次）。
   * 返回真表示这个按键是外壳的快捷键，不上报给机器；返回假时照常上报给机器。
   * 不独占时快捷键经窗口的键盘消息到达外壳。
   */
  void setOnShellKey(shared::ShellKeyFilter::Handler handler) { onShellKey_ = std::move(handler); }

  /**
   * 留给外壳的快捷键松开时调用（参数是按下时命中的快捷键文字），
   * 按键映射的命令据此松开机器上的键。
   */
  void setOnShellKeyRelease(shared::ShellKeyFilter::ReleaseHandler handler) { onShellKeyRelease_ = std::move(handler); }

  /** 共享采集时查一个按键是不是已登记的快捷键（只查不执行），是就不上报给机器。 */
  void setIsShellShortcut(std::function<bool(const std::string& shortcut)> query) { isShellShortcut_ = std::move(query); }

 private:
  void showLatestFrame();
  void pollGamepads();
  void schedulePoll();
  void handleRawKey(std::uint16_t make, bool extended, bool prefixE1, bool up, int virtualKey);
  void handleRawMouse(int dx, int dy, int buttons, int pressed, int released, double wheel);
  /**
   * 指针换算的依据：有皮肤时画布是皮肤里的屏幕区域（拉伸铺满），
   * origin 是这个区域在子窗口里的左上角；
   * 没有皮肤时画布就是整个子窗口，origin 是 0。
   */
  [[nodiscard]] shared::PointerView pointerView(shared::ScreenRect& origin) const;

  contracts::FrameSource& frames_;
  contracts::ScreenInput& input_;
  platform::UiThread& ui_;
  std::function<void(const std::string&)> onError_;
  std::unique_ptr<platform::ScreenWindow> window_;
  std::unique_ptr<platform::RawInputCapture> rawInput_;
  std::unique_ptr<platform::Gamepads> gamepads_;
  contracts::FrameImage frame_;
  bool frameVisible_{false};
  std::shared_ptr<const contracts::SkinPreviewBitmap> previewFrame_;
  std::uint64_t previewFrameNumber_{0};
  int previewCropLines_{-1};
  shared::ScreenAspect aspect_{shared::kDefaultScreenAspect};
  shared::ScreenScaling scaling_{shared::kDefaultScreenScaling};
  int cropLines_{0};
  std::shared_ptr<const shared::SkinPackage> skin_;
  /** 不独占键盘时跟踪的 Ctrl、Alt、Meta 按键状态（commandModifierBit 的位或）。 */
  unsigned commandModifiers_{0};
  std::function<bool(const std::string&)> onMouseGesture_;
  std::function<void()> onCursorLost_;
  /** 机器光标连续没有出现的帧数，到达上限时通知一次。 */
  unsigned cursorMissingFrames_{0};
  shared::ShellKeyFilter::Handler onShellKey_;
  shared::ShellKeyFilter::ReleaseHandler onShellKeyRelease_;
  std::function<bool(const std::string& shortcut)> isShellShortcut_;
  /** 按键分流：哪些按键留给外壳。 */
  shared::ShellKeyFilter shellKeys_;
  /** 捕获期间上一次右键按下的时刻，用来判断双击右键。 */
  std::chrono::steady_clock::time_point lastRightDown_{};
  bool haveRightDown_{false};
  /** 被外壳拿去做手势的按键（RawMouse 位），按住期间不送给机器，抬起时解除。 */
  int swallowedButtons_{0};
  unsigned pollTimer_{0};
  bool destroyed_{false};
  bool recordLatency_{false};
  std::vector<double> latencies_;
};

}  // namespace ember::win32::infra
