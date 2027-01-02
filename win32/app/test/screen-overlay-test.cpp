/*
 * ------------------------------------------------------------------------
 * 名称：screen-overlay-test.cpp
 * 说明：画面状态纯图标、左上角回放与速度提示、毛玻璃层次和各角提示框的测试。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-25
 * 备注：状态绘制用记录调用的 Canvas；提示框排版用控件库的离屏根容器。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "win32/ui/root.hpp"
#include "ui/runtime/screen-overlay-view.hpp"

namespace ember::win32 {
namespace {

/** 记录状态图标和文字调用，其余绘制操作为空。 */
class StateCanvas final : public ::win32::ui::Canvas {
 public:
  double scale() const override { return 1; }
  void clear(::win32::ui::Color) override {}
  void pushClip(const ::win32::ui::Rect&, double) override {}
  void popClip() override {}
  void fillRect(const ::win32::ui::Rect&, ::win32::ui::Color) override {}
  void fillRectSmooth(const ::win32::ui::Rect&, ::win32::ui::Color) override {}
  void drawBox(const ::win32::ui::Rect& rect, const ::win32::ui::BoxStyle& style) override { boxesDrawn.emplace_back(rect, style); }
  void strokeOutline(const ::win32::ui::Rect&, double, double, double, ::win32::ui::Color) override {}
  void strokeLine(::win32::ui::Point, ::win32::ui::Point, double, ::win32::ui::Color) override {}
  void fillPolygon(const std::vector<::win32::ui::Point>& points, ::win32::ui::Color) override { polygons.push_back(points); }
  void fillRotatedCorner(double, double, double, double, double, double, double, ::win32::ui::Color) override {}
  void fillInsetShadow(const ::win32::ui::Rect&, double, const ::win32::ui::Insets&, ::win32::ui::Point, ::win32::ui::Color) override {}
  void drawShadow(const ::win32::ui::Rect& rect, double, const ::win32::ui::ShadowList& shadows) override { shadowsDrawn.emplace_back(rect, shadows); }
  void drawLine(const ::win32::ui::Rect&, ::win32::ui::Color) override {}
  void drawText(std::string_view, const ::win32::ui::Rect&, const ::win32::ui::TextStyle&, ::win32::ui::VerticalAlign) override { ++textCalls; }
  void drawText16(std::u16string_view, const ::win32::ui::Rect&, const ::win32::ui::TextStyle&, ::win32::ui::VerticalAlign) override { ++textCalls; }
  ::win32::ui::TextMetrics measureText(std::string_view, const ::win32::ui::TextStyle&, double) override { return {}; }
  void drawIcon(::win32::ui::IconId id, const ::win32::ui::Rect& rect, ::win32::ui::Color, double, ::win32::ui::Color) override { icons.emplace_back(id, rect); }
  void drawBitmap(const std::uint32_t*, int, int, const ::win32::ui::Rect&) override {}

  std::vector<std::pair<::win32::ui::IconId, ::win32::ui::Rect>> icons;
  std::vector<std::vector<::win32::ui::Point>> polygons;
  std::vector<std::pair<::win32::ui::Rect, ::win32::ui::ShadowList>> shadowsDrawn;
  std::vector<std::pair<::win32::ui::Rect, ::win32::ui::BoxStyle>> boxesDrawn;
  int textCalls = 0;
};

std::vector<::win32::ui::Rect> boxesOf(bool mouse, bool keyboard, std::vector<std::string> padHints = {}) {
  ::win32::ui::Root root(::win32::ui::ThemeName::Dark, 1.0);
  auto view = std::make_unique<ui::ScreenOverlayView>(ui::OverlayState::Hidden, mouse ? std::string("点击捕获鼠标，按下滚轮键释放") : std::string(), keyboard, std::move(padHints));
  const ui::ScreenOverlayView* pointer = view.get();
  root.setContent(std::move(view));
  root.layout(::win32::ui::Size{600, 400});
  return pointer->glassRects();
}

TEST(ScreenOverlayView, PowerStatesDrawOnlyACenteredIcon) {
  struct Case {
    ui::OverlayState state;
    ::win32::ui::IconId icon;
  };
  const Case cases[] = {{ui::OverlayState::NotPoweredOn, ::win32::ui::IconId::Power},
                        {ui::OverlayState::PoweredOff, ::win32::ui::IconId::Power},
                        {ui::OverlayState::Paused, ::win32::ui::IconId::PlayerPause}};
  for (const Case& item : cases) {
    ui::ScreenOverlayView view(item.state, std::string(), false);
    view.arrange(::win32::ui::Rect{0, 0, 400, 300});
    StateCanvas canvas;
    view.paint(canvas);
    ASSERT_EQ(canvas.icons.size(), 1U);
    EXPECT_EQ(canvas.icons[0].first, item.icon);
    EXPECT_DOUBLE_EQ(canvas.icons[0].second.x, 176);
    EXPECT_DOUBLE_EQ(canvas.icons[0].second.y, 126);
    EXPECT_EQ(canvas.textCalls, 0);
  }
}

TEST(ScreenOverlayView, PlaybackShowsASolidTriangleAtTheTopLeft) {
  ui::ScreenOverlayView view(ui::OverlayState::Hidden, std::string(), false, {}, std::string(), true);
  view.arrange(::win32::ui::Rect{0, 0, 400, 300});
  StateCanvas canvas;
  view.paint(canvas);
  ASSERT_EQ(canvas.polygons.size(), 1U) << "实心三角用填充多边形画";
  EXPECT_EQ(canvas.polygons[0].size(), 3U);
  EXPECT_EQ(canvas.icons.size(), 0U) << "不用描边的 PlayerPlay 图标";
  const auto glass = view.glassRects();
  ASSERT_EQ(glass.size(), 1U);
  EXPECT_DOUBLE_EQ(glass[0].x, 8);
  EXPECT_DOUBLE_EQ(glass[0].y, 8);
}

TEST(ScreenOverlayView, TopLeftPanelsStackWithoutOverlap) {
  ::win32::ui::Root root(::win32::ui::ThemeName::Dark, 1.0);
  auto view = std::make_unique<ui::ScreenOverlayView>(ui::OverlayState::Hidden, std::string(), false, std::vector<std::string>{}, std::string(), true, std::string("NTSC（60 Hz） · 200%"), std::string("200%"));
  const ui::ScreenOverlayView* pointer = view.get();
  root.setContent(std::move(view));
  root.layout(::win32::ui::Size{600, 400});
  const auto glass = pointer->glassRects();
  ASSERT_EQ(glass.size(), 3U) << "三角、启动摘要、常驻速度各一个框";
  for (std::size_t i = 1; i < glass.size(); ++i) {
    EXPECT_DOUBLE_EQ(glass[i].x, 8);
    EXPECT_GT(glass[i].y, glass[i - 1].bottom());
  }
}

TEST(ScreenOverlayView, EveryPanelUsesShadowsAndNoBorder) {
  ::win32::ui::Root root(::win32::ui::ThemeName::Dark, 1.0);
  auto view = std::make_unique<ui::ScreenOverlayView>(ui::OverlayState::Hidden, std::string("点击捕获鼠标，按下滚轮键释放"), true, std::vector<std::string>{}, std::string("60 FPS"), true);
  ui::ScreenOverlayView* pointer = view.get();
  root.setContent(std::move(view));
  root.layout(::win32::ui::Size{600, 400});
  StateCanvas canvas;
  pointer->paint(canvas);
  ASSERT_EQ(canvas.boxesDrawn.size(), 4U) << "三角、帧率、键盘、鼠标各一个框";
  EXPECT_EQ(canvas.shadowsDrawn.size(), canvas.boxesDrawn.size()) << "每个框都有扩散阴影";
  for (const auto& drawn : canvas.boxesDrawn) {
    const auto& style = drawn.second;
    EXPECT_DOUBLE_EQ(style.borderWidth, 0) << "没有边框线";
    EXPECT_GE(style.fill.a(), 160) << "底色够实，黑画面上也分得清";
  }
  for (const auto& drawn : canvas.shadowsDrawn) {
    const auto& shadows = drawn.second;
    ASSERT_EQ(shadows.count, 2);
    bool hasLight = false;
    bool hasDark = false;
    for (int i = 0; i < shadows.count; ++i) {
      const auto& shadow = shadows.items[static_cast<std::size_t>(i)];
      if (shadow.color.r() > 200) hasLight = true;
      if (shadow.color.a() >= 64 && shadow.color.r() == 0) hasDark = true;
    }
    EXPECT_TRUE(hasLight) << "亮色柔光应付黑画面";
    EXPECT_TRUE(hasDark) << "暗色柔影应付亮画面";
  }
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
