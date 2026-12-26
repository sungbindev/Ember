/*
 * ------------------------------------------------------------------------
 * 名称：main-window-view.hpp
 * 说明：主窗口的内容：窗口框架（标题栏、显示区、底部面板、系统栏）的空壳，以及系统不画阴影时自绘的 1 像素窗口边框。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-19
 * 备注：布局与 docs/05-界面.md 第 2 节一致：标题栏高 36、显示区铺满剩余空间、底部面板默认收起、系统栏用大尺寸（高 32）；
 *       标题栏里的图标、菜单与“更新”按钮，系统栏里的各项，显示区里的运行画面都由外壳模块与运行模块往里登记（阶段 7 起）；
 *       窗口的非客户区消息（缩放边框、拖动、系统按钮）由平台层处理，这里只回答“某个位置是标题栏的什么”并接收系统按钮的悬停、最大化与激活状态。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <functional>
#include <memory>

#include "win32/ui/app-frame.hpp"
#include "win32/ui/title-bar.hpp"
#include "win32/ui/widget.hpp"

namespace ember::win32::ui {

/** 主窗口的内容。 */
class MainWindowView : public ::win32::ui::Widget {
 public:
  /** 创建主窗口内容。 */
  MainWindowView();

  /** 窗口框架。 */
  [[nodiscard]] ::win32::ui::AppFrame& frame() { return *frame_; }

  /** 标题栏。 */
  [[nodiscard]] ::win32::ui::TitleBar& titleBar() { return *titleBar_; }

  /** 窗口里一个位置（逻辑像素）是标题栏的什么：控件、空白或系统按钮。 */
  [[nodiscard]] ::win32::ui::TitleBarHit hitTestWindow(::win32::ui::Point point) const;

  /** 系统按钮的悬停与按下状态。 */
  void setSystemButtonState(::win32::ui::TitleBarHit hover, ::win32::ui::TitleBarHit pressed);

  /** 窗口是否最大化：最大化时“还原”图形替换“最大化”图形，也不画窗口边框。 */
  void setMaximized(bool maximized);

  /** 窗口是否是活动窗口：不活动时标题栏与系统栏换成失焦的底色。 */
  void setWindowActive(bool active);

  /** 是否自绘 1 像素窗口边框（系统关闭窗口合成、没有阴影时）。 */
  void setBorderVisible(bool visible);

  /** 窗口边框的宽度（逻辑像素）。 */
  static constexpr double kBorderWidth = 1.0;

  /** 此刻窗口最外圈的边框宽度（逻辑像素）：不论是自绘的还是系统画的都在客户区最外圈，窗口最大化时没有。 */
  [[nodiscard]] double visibleBorderWidth() const { return maximized_ ? 0.0 : kBorderWidth; }

  /** 窗口最大化与还原使边框显示发生变化时的通知。 */
  void setOnBorderChanged(std::function<void()> handler) { onBorderChanged_ = std::move(handler); }

  /** 定时器到点的转发（外壳界面的状态项动画用）。 */
  void setOnTimer(std::function<void(unsigned)> handler) { onTimer_ = std::move(handler); }

  void paintChildren(::win32::ui::Canvas& canvas) override;
  void onTimer(unsigned id) override;

 private:
  ::win32::ui::AppFrame* frame_{nullptr};
  ::win32::ui::TitleBar* titleBar_{nullptr};
  bool maximized_{false};
  bool borderVisible_{false};
  std::function<void(unsigned)> onTimer_;
  std::function<void()> onBorderChanged_;
};

}  // namespace ember::win32::ui
