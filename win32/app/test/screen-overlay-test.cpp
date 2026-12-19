/*
 * ------------------------------------------------------------------------
 * 名称：screen-overlay-test.cpp
 * 说明：画面右下角提示框与右上角帧率框的排版测试：每条提示一个框、上下排列、右边对齐、不重叠，手柄口占用的提示在最上面，帧率框在右上角，没有提示时没有框。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-20
 * 备注：用控件库的离屏根容器排版。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "win32/ui/root.hpp"
#include "ui/runtime/screen-overlay-view.hpp"

namespace ember::win32 {
namespace {

std::vector<::win32::ui::Rect> boxesOf(bool mouse, bool keyboard, std::vector<std::string> padHints = {}) {
  ::win32::ui::Root root(::win32::ui::ThemeName::Dark, 1.0);
  auto view = std::make_unique<ui::ScreenOverlayView>(ui::OverlayState::Hidden, mouse ? std::string("点击捕获鼠标，按下滚轮键释放") : std::string(), keyboard, std::move(padHints));
  const ui::ScreenOverlayView* pointer = view.get();
  root.setContent(std::move(view));
  root.layout(::win32::ui::Size{600, 400});
  return pointer->glassRects();
}

TEST(ScreenOverlayView, EachHintHasItsOwnBoxStackedAtTheBottomRight) {
  const auto boxes = boxesOf(true, true);
  ASSERT_EQ(boxes.size(), 2U);
  // 键盘独占的提示在上，鼠标捕获的在下；右边对齐，上下不重叠
  EXPECT_LT(boxes[0].y, boxes[1].y);
  EXPECT_LE(boxes[0].bottom(), boxes[1].y);
  EXPECT_DOUBLE_EQ(boxes[0].right(), boxes[1].right());
  EXPECT_LE(boxes[1].bottom(), 400.0);
  EXPECT_LE(boxes[0].right(), 600.0);
  EXPECT_GT(boxes[0].x, 0.0);
}

TEST(ScreenOverlayView, OnlyTheActiveHintsHaveBoxes) {
  EXPECT_TRUE(boxesOf(false, false).empty());
  EXPECT_EQ(boxesOf(true, false).size(), 1U);
  EXPECT_EQ(boxesOf(false, true).size(), 1U);
}

TEST(ScreenOverlayView, PadOccupancyHintsAreStackedAboveTheOtherHints) {
  const auto boxes = boxesOf(true, false, {"手柄 1 已被打印机占用", "手柄 2 已被鼠标占用"});
  ASSERT_EQ(boxes.size(), 3U);
  EXPECT_LE(boxes[0].bottom(), boxes[1].y);
  EXPECT_LE(boxes[1].bottom(), boxes[2].y) << "鼠标捕获的提示在最下面";
}

TEST(ScreenOverlayView, TheFpsBoxIsAtTheTopRightAndComesFirst) {
  ::win32::ui::Root root(::win32::ui::ThemeName::Dark, 1.0);
  auto view = std::make_unique<ui::ScreenOverlayView>(ui::OverlayState::Hidden, std::string("点击捕获鼠标，按下滚轮键释放"), false, std::vector<std::string>{}, std::string("60 FPS"));
  const ui::ScreenOverlayView* pointer = view.get();
  root.setContent(std::move(view));
  root.layout(::win32::ui::Size{600, 400});
  const auto boxes = pointer->glassRects();
  ASSERT_EQ(boxes.size(), 2U) << "帧率框与右下角的提示框各一个";
  EXPECT_LT(boxes[0].y, 100.0) << "帧率框在最上面";
  EXPECT_LT(boxes[0].bottom(), boxes[1].y);
  EXPECT_DOUBLE_EQ(boxes[0].right(), boxes[1].right()) << "与右下角的框右边对齐";
  EXPECT_LE(boxes[0].right(), 600.0);
}

TEST(ScreenOverlayView, NoFpsTextMeansNoFpsBox) {
  ::win32::ui::Root root(::win32::ui::ThemeName::Dark, 1.0);
  auto view = std::make_unique<ui::ScreenOverlayView>(ui::OverlayState::Hidden, std::string(), false, std::vector<std::string>{}, std::string());
  const ui::ScreenOverlayView* pointer = view.get();
  root.setContent(std::move(view));
  root.layout(::win32::ui::Size{600, 400});
  EXPECT_TRUE(pointer->glassRects().empty());
}

}  // namespace
}  // namespace ember::win32
