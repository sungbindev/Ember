/*
 * ------------------------------------------------------------------------
 * 名称：screen-widget.hpp
 * 说明：显示区里的运行画面：在显示区里居中放一个按显示比例缩放的画面框（不变形，剩余的地方是页面底色），画面框里是 Direct3D 画面子窗口；可聚焦，持有焦点（且窗口在前台）时采集键盘（学习机与接入 Family BASIC 键盘时独占，经典 FC 不独占）；采集鼠标并交给输入端口；按状态叠上提示位图。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-25
 * 备注：规则见 docs/05-界面.md 第 2、7 节：
 *       画面框的显示宽高比固定为标准帧（256x240）在当前画面比例下的显示宽高比（默认 128:105；关闭“显示全部 240 行”时按 256x224 计算），尽量放大；窗口最外圈的边框（自绘的或系统画的）盖在客户区上面，非全屏时画面框左右各避开一个边框宽度；全屏且首选项“全屏时的画面”为“拉伸铺满”时，画面框铺满整个显示区、不保持比例；
 *       点击画面捕获鼠标（首选项“点击画面捕获鼠标”，且机器带鼠标）：
 *       只有左键触发捕获，第一次点击只用来捕获，不把这次按下送给机器；没有捕获时鼠标不进画面；
 *       捕获期间核心确认机器没有鼠标光标（程序换成 DOS、游戏）就自动释放；
 *       按下滚轮键释放；机器断电时释放，且不能重新捕获；
 *       捕获时送一次没有位移的移动、释放时送“离开”，核心据此知道鼠标是否接通
 *       （插在手柄插座上的鼠标只在接通期间占用插座）；
 *       开启且机器在运行或暂停时，画面右下角显示“点击捕获鼠标，按下滚轮键释放”提示框；
 *       键盘独占时另有一个“键盘被机器独占”提示框；
 *       两个提示 4 秒后一起消失，机器断电、重新开机、复位或换了机型、卡带后再次显示；
 *       手柄口被设备占用时，最上面另有提示框（如“手柄 1 已被打印机占用”），
 *       只在占用情况变化时显示一阵；
 *       设置→显示帧率打开时，右上角有帧率框（如“60 FPS”“60.1 FPS”，非整数保留一位小数，每秒按核心送来的帧数算一次，常驻，调速后的帧率也在这里看）；
 *       左上角：录像回放时显示实心三角；开机或复位后显示制式与速度 4 秒（首选项“开机与复位后显示制式与速度”，默认开）；
 *       速度不是 100%（含不限速）时常驻显示速度；调速（含调回 100%）时速度显示 4 秒，到时后非 100% 才留下常驻；启动摘要显示期间不重复画；三者竖排、各有毛玻璃框；
 *       有电视皮肤时（设置→电视皮肤，见 4.10）画面框是整张皮肤图，
 *       按皮肤图的宽高比适应显示区，不拉伸铺满，
 *       不画“未开机”“已断电”“已暂停”提示，电源指示灯在机器通电（运行或暂停）时亮；
 *       不画键盘焦点框（画面区持有焦点才能把按键转给机器）。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "contracts/input/screen-input.hpp"
#include "contracts/runtime/runtime-model.hpp"
#include "contracts/runtime/screen-host.hpp"
#include "win32/ui/widget.hpp"
#include "ui/runtime/screen-overlay-view.hpp"

namespace ember::win32::ui {

/** 运行画面。 */
class ScreenWidget final : public ::win32::ui::Widget {
 public:
  /** 三者都必须比本控件活得久。 */
  ScreenWidget(contracts::RuntimeModel& model, contracts::ScreenHost& host, contracts::ScreenInput& input);
  ~ScreenWidget() override;

  /** 窗口是否在前台：不在前台时关闭键盘采集与鼠标捕获。 */
  void setWindowActive(bool active);
  /** 窗口是否全屏：全屏且首选项选了“拉伸铺满”时，画面框铺满整个显示区。 */
  void setFullScreen(bool fullScreen);
  /** 窗口最外圈边框的宽度（逻辑像素，0 表示没有）：画面框左右避开它，不压在边框下面。 */
  void setEdgeBorder(double width);
  /**
   * 画面框左右避开的宽度（逻辑像素）：边框宽度向上取整到设备像素。系统画的边框随显示缩放四舍五入（1.5 倍是 2 像素），
   * 自绘的向下取整，向上取整在两种情况下都盖不到画面。
   */
  [[nodiscard]] static double edgeInset(double border, double scale);
  /** 把键盘焦点交给画面区（操作结束后键盘才能继续控制游戏）。 */
  void focusScreen();
  /**
   * 捕获鼠标提示的文字（如“点击捕获鼠标，按下滚轮键释放”）：
   * 每次提示开始显示时取一次，没有设置时用默认的“点击捕获鼠标，按下滚轮键释放”。
   */
  void setMouseHintText(std::function<std::string()> text) { mouseHintText_ = std::move(text); }
  /** 帧率统计用的时钟（返回秒，单调递增）；没有设置时用系统的单调时钟，测试用它固定时间。 */
  void setFpsClock(std::function<double()> clock) { fpsClock_ = std::move(clock); }
  /** 帧率框此刻显示的文字；没有显示时为空（测试用）。 */
  [[nodiscard]] const std::string& fpsText() const { return fpsText_; }
  /** 画面子窗口此刻的矩形（设备像素，测试用）。 */
  [[nodiscard]] const shared::ScreenRect& deviceRect() const { return deviceRect_; }
  /** 鼠标捕获与键盘独占的提示此刻是否显示（测试用）。 */
  [[nodiscard]] bool captureHintShown() const { return mouseHintShown_; }
  [[nodiscard]] bool keyboardHintShown() const { return keyboardHintShown_; }
  [[nodiscard]] bool padHintsShown() const { return padHintsShown_; }
  /** 左上角的启动摘要（制式与速度）此刻是否显示（测试用）。 */
  [[nodiscard]] bool startupStatusShown() const { return startupStatusShown_; }
  [[nodiscard]] bool mouseCaptured() const { return mouseCaptured_; }

  [[nodiscard]] ::win32::ui::Size measure(::win32::ui::Size available) override { return available; }
  void arrange(const ::win32::ui::Rect& bounds) override;
  void paint(::win32::ui::Canvas& canvas) override;
  [[nodiscard]] bool focusable() const override { return true; }
  bool onMouseDown(const ::win32::ui::MouseEvent& event) override;
  bool onMouseUp(const ::win32::ui::MouseEvent& event) override;
  bool onMouseMove(const ::win32::ui::MouseEvent& event) override;
  bool onMouseWheel(const ::win32::ui::MouseEvent& event) override;
  void onStateChanged() override;
  void onTimer(unsigned id) override;

 private:
  void refresh();
  void applyView();
  [[nodiscard]] bool stretching() const;
  void updateBox();
  void updateKeyboard();
  void updateOverlay();
  void releaseMouse();
  void updateHints();
  /** 启动摘要：机器重新开始时显示 4 秒；首选项关掉时立即隐藏。 */
  void updateStartupStatus();
  /** 调速时把速度提示显示 4 秒（含调回 100%）；到时后非 100% 才留下常驻。 */
  void updateSpeedHint();
  /** 按“显示帧率”开或关计时；开着时每秒算一次。 */
  void updateFps();
  [[nodiscard]] double fpsNow() const;
  /** 窗口坐标（逻辑像素）换算成画面子窗口里的设备像素。 */
  [[nodiscard]] ::win32::ui::Point toDevice(::win32::ui::Point position) const;
  [[nodiscard]] static int buttonBit(::win32::ui::MouseButton button);

  contracts::RuntimeModel& model_;
  contracts::ScreenHost& host_;
  contracts::ScreenInput& input_;
  std::function<void()> unsubscribe_;
  contracts::RuntimeView view_;
  /** 画面框（逻辑像素，窗口坐标）与对应的设备像素矩形。 */
  ::win32::ui::Rect box_;
  shared::ScreenRect deviceRect_;
  bool windowActive_{true};
  bool fullScreen_{false};
  /** 窗口边框的宽度（逻辑像素）。 */
  double edgeBorder_{0};
  contracts::KeyboardMode keyboardMode_{contracts::KeyboardMode::Off};
  bool mouseCaptured_{false};
  /** 鼠标捕获与键盘独占的提示：是否显示、上一次是否满足显示条件，以及共用的计时器（两个提示一起消失）。 */
  bool mouseHintShown_{false};
  bool mouseHintEligible_{false};
  /** 手柄口占用提示：上次看到的内容和是否正在显示（只在内容变化时显示一阵）。 */
  std::vector<std::string> padHintsSeen_;
  bool padHintsShown_{false};
  /** 现在显示着的捕获鼠标提示的文字，以及取它的函数。 */
  std::string mouseHintCurrent_;
  std::function<std::string()> mouseHintText_;
  bool keyboardHintShown_{false};
  bool keyboardHintEligible_{false};
  unsigned hintTimer_{0};
  /** 帧率统计：计时器、上次统计时的帧数与时刻、显示的文字、时钟。 */
  unsigned fpsTimer_{0};
  std::uint64_t fpsFrames_{0};
  double fpsTime_{0};
  std::string fpsText_;
  std::function<double()> fpsClock_;
  /** 已处理过的复位次数：增加了说明机器刚复位过，提示重新显示。 */
  unsigned resetCountSeen_{0};
  /** 左上角启动摘要：是否显示与独立的计时器（时长同右下角提示，重新计时的规则各自独立）。 */
  bool startupStatusShown_{false};
  unsigned startupStatusTimer_{0};
  /** 调速后的限时速度提示：是否显示、独立计时器与已处理过的调速次数。 */
  bool speedHintShown_{false};
  unsigned speedHintTimer_{0};
  unsigned speedChangeCountSeen_{0};
  /** 鼠标现在按住的按键位，以及指针是否在画面里。 */
  int buttons_{0};
  bool inside_{false};
  /** 上一次画出的提示位图的内容，没变就不重画。 */
  struct OverlayKey {
    OverlayState state{OverlayState::Hidden};
    std::string mouseHint;
    bool keyboardHint{false};
    std::vector<std::string> padHints;
    std::string fpsText;
    /** 左上角：回放三角、启动摘要与常驻速度。 */
    bool playingMovie{false};
    std::string startupText;
    std::string speedText;
    int width{0};
    int height{0};
    double scale{0};
    /** 画的时候的界面语言：换语言后文字不同，要重画。 */
    int language{0};
    [[nodiscard]] bool operator==(const OverlayKey&) const = default;
  };
  OverlayKey overlayKey_;
  bool overlayDrawn_{false};
};

}  // namespace ember::win32::ui
