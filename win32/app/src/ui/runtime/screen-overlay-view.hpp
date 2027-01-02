/*
 * ------------------------------------------------------------------------
 * 名称：screen-overlay-view.hpp
 * 说明：画面上的提示：中央状态图标，左上角的回放、制式与速度提示，右下角输入提示和右上角帧率。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-25
 * 备注：提示框没有边框，使用半透明底色、扩散阴影和柔光；框内画面的毛玻璃由画面子窗口完成，
 *       框的矩形由 glassRects 给出；本控件只绘制预乘透明度位图。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <string>
#include <utility>
#include <vector>

#include "win32/ui/widget.hpp"

namespace ember::win32::ui {

/** 要显示的中央状态。 */
enum class OverlayState {
  /** 不显示状态提示。 */
  Hidden,
  /** 没有开机。 */
  NotPoweredOn,
  /** 已断电。 */
  PoweredOff,
  /** 已暂停。 */
  Paused
};

/** 画面提示。 */
class ScreenOverlayView final : public ::win32::ui::Widget {
 public:
  /**
   * @param state 中央状态。
   * @param mouseHint 右下角的捕获鼠标提示；空表示不显示。
   * @param keyboardHint 是否显示键盘独占提示。
   * @param padHints 手柄口占用提示，每条一个框。
   * @param fpsText 右上角帧率文字；空表示不显示。
   * @param playingMovie 是否显示左上角的录像回放实心三角。
   * @param startupText 左上角限时显示的制式与速度；空表示不显示。
   * @param speedText 左上角常驻的非正常速度；空表示不显示。
   */
  ScreenOverlayView(OverlayState state, std::string mouseHint, bool keyboardHint,
                    std::vector<std::string> padHints = {}, std::string fpsText = {},
                    bool playingMovie = false, std::string startupText = {},
                    std::string speedText = {})
      : state_(state), mouseHint_(std::move(mouseHint)), keyboardHint_(keyboardHint),
        padHints_(std::move(padHints)), fpsText_(std::move(fpsText)),
        playingMovie_(playingMovie), startupText_(std::move(startupText)),
        speedText_(std::move(speedText)) {}

  /** 提示框的圆角半径（逻辑像素）。 */
  static constexpr double kCornerRadius = 6;

  /** 各个毛玻璃框的矩形，先左上角，再右上角和右下角。 */
  [[nodiscard]] std::vector<::win32::ui::Rect> glassRects() const;

  void paint(::win32::ui::Canvas& canvas) override;

 private:
  /** 一个提示框的内容与排版结果。 */
  struct PanelBox {
    ::win32::ui::Rect box;
    std::string text;
    ::win32::ui::TextMetrics size;
    bool playIcon{false};
  };

  [[nodiscard]] std::vector<PanelBox> layoutPanels() const;
  void paintState(::win32::ui::Canvas& canvas) const;
  void paintPanels(::win32::ui::Canvas& canvas) const;

  OverlayState state_;
  std::string mouseHint_;
  bool keyboardHint_;
  std::vector<std::string> padHints_;
  std::string fpsText_;
  bool playingMovie_;
  std::string startupText_;
  std::string speedText_;
};

}  // namespace ember::win32::ui
