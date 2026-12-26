/*
 * ------------------------------------------------------------------------
 * 名称：main-window-view.cpp
 * 说明：主窗口内容的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-19
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "ui/shell/main-window-view.hpp"

#include "win32/ui/canvas.hpp"
#include "win32/ui/host.hpp"
#include "win32/ui/theme.hpp"

namespace ember::win32::ui {

MainWindowView::MainWindowView() {
  auto frame = std::make_unique<::win32::ui::AppFrame>();
  frame_ = frame.get();
  auto titleBar = std::make_unique<::win32::ui::TitleBar>();
  titleBar->setWindowButtons(true);
  titleBar_ = frame_->setTitleBar(std::move(titleBar));
  frame_->setStatusBarLarge(true);
  frame_->setStatusBar(std::make_unique<::win32::ui::StatusBar>());
  frame_->setPage(std::make_unique<::win32::ui::Widget>());
  // 底部面板收起；展开的高度由面板内容决定，最小高度为 0
  frame_->setBottomPanel(std::make_unique<::win32::ui::Widget>());
  frame_->setBottomPanelMinHeight(0);
  frame_->setBottomPanelOpen(false);
  addChild(std::move(frame));
}

::win32::ui::TitleBarHit MainWindowView::hitTestWindow(::win32::ui::Point point) const { return titleBar_->hitTestWindow(point); }

void MainWindowView::setSystemButtonState(::win32::ui::TitleBarHit hover, ::win32::ui::TitleBarHit pressed) { titleBar_->setSystemButtonState(hover, pressed); }

void MainWindowView::setMaximized(bool maximized) {
  maximized_ = maximized;
  titleBar_->setMaximized(maximized);
  invalidate();
  if (onBorderChanged_) onBorderChanged_();
}

void MainWindowView::setWindowActive(bool active) {
  frame_->setWindowInactive(!active);
  titleBar_->setWindowActive(active);
}

void MainWindowView::setBorderVisible(bool visible) {
  if (borderVisible_ == visible) return;
  borderVisible_ = visible;
  invalidate();
}

void MainWindowView::paintChildren(::win32::ui::Canvas& canvas) {
  Widget::paintChildren(canvas);
  if (borderVisible_ && !maximized_) canvas.strokeOutline(bounds(), 0, -kBorderWidth, kBorderWidth, ::win32::ui::windowBorderColor(host()->theme()));
}

void MainWindowView::onTimer(unsigned id) {
  if (onTimer_) onTimer_(id);
}

}  // namespace ember::win32::ui
