/*
 * ------------------------------------------------------------------------
 * 名称：screen-overlay-view.cpp
 * 说明：画面提示的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-25
 * 备注：状态图标 48；提示框间距 8，文字 16（行高 1.1 倍），内边距四边 6；毛玻璃用亮色光晕、暗色柔影与轻微内光分层。
 * ------------------------------------------------------------------------
 */

#include "ui/runtime/screen-overlay-view.hpp"

#include <algorithm>
#include <string>
#include <vector>

#include "win32/ui/canvas.hpp"
#include "shared/i18n/i18n.hpp"

namespace ember::win32::ui {

using ::ember::i18n::tr;
using ::ember::i18n::trNoop;

namespace {

using ::win32::ui::Color;
using ::win32::ui::Point;
using ::win32::ui::Rect;
using ::win32::ui::Shadow;
using ::win32::ui::ShadowList;
using ::win32::ui::TextStyle;
using ::win32::ui::VerticalAlign;

constexpr double kIconSize = 48;
constexpr double kPlaybackIconSize = 16;
constexpr double kGapMd = 8;
constexpr double kGapSm = 6;
constexpr double kDisplayFontSize = 16;
constexpr double kIconStroke = 1.0;
/** 提示框的内边距：四边都是 6。 */
constexpr double kPanelPaddingX = 6;
constexpr double kPanelPaddingY = 6;

const Color kText = Color::rgba(235, 235, 235);
const Color kBlack = Color::rgba(0, 0, 0);
const Color kPausedFill = Color::rgba(0, 0, 0, 140);
const Color kGlassFill = Color::rgba(18, 18, 18, 176);
/** 亮色柔光应付黑画面，暗色柔影应付亮画面；没有边框线。 */
const ShadowList kGlassShadow{2,
    {{Shadow{0, 0, 8, 1, Color::rgba(255, 255, 255, 28), false},
      Shadow{0, 2, 12, 2, Color::rgba(0, 0, 0, 96), false},
      Shadow{}}}};
/** 顶部轻内光只占一个逻辑像素，向下的柔光与底色自然过渡。 */
const Color kTopLight = Color::rgba(255, 255, 255, 30);
const Color kSoftLight = Color::rgba(255, 255, 255, 10);
const Color kSofterLight = Color::rgba(255, 255, 255, 4);

constexpr const char* kKeyboardHint = trNoop("键盘被机器独占");

TextStyle textStyle(double size, int weight) {
  TextStyle style;
  style.fontSize = size;
  style.fontWeight = weight;
  style.color = kText;
  // 行高收紧到 1.1 倍字号：字体默认行高给下延部与重音留的空隙大，上下视觉边距会明显宽于左右
  style.lineHeight = 1.1;
  style.wrap = false;
  return style;
}

void paintGlass(::win32::ui::Canvas& canvas, const Rect& box) {
  canvas.drawShadow(box, ScreenOverlayView::kCornerRadius, kGlassShadow);
  canvas.drawBox(box, ::win32::ui::BoxStyle{.fill = kGlassFill,
                                           .radius = ScreenOverlayView::kCornerRadius});
  const ::win32::ui::Insets inset = ::win32::ui::Insets::all(1);
  canvas.fillInsetShadow(box, ScreenOverlayView::kCornerRadius, inset, {0, 1}, kTopLight);
  canvas.fillInsetShadow(box, ScreenOverlayView::kCornerRadius, inset, {0, 2}, kSoftLight);
  canvas.fillInsetShadow(box, ScreenOverlayView::kCornerRadius, inset, {0, 3}, kSofterLight);
}

}  // namespace

void ScreenOverlayView::paint(::win32::ui::Canvas& canvas) {
  if (state_ != OverlayState::Hidden) paintState(canvas);
  paintPanels(canvas);
}

void ScreenOverlayView::paintState(::win32::ui::Canvas& canvas) const {
  const Rect area = bounds();
  canvas.fillRect(area, state_ == OverlayState::Paused ? kPausedFill : kBlack);
  const auto icon = state_ == OverlayState::Paused ? ::win32::ui::IconId::PlayerPause
                                                  : ::win32::ui::IconId::Power;
  canvas.drawIcon(icon,
      Rect{area.x + (area.width - kIconSize) / 2,
           area.y + (area.height - kIconSize) / 2, kIconSize, kIconSize},
      kText, kIconStroke);
}

std::vector<ScreenOverlayView::PanelBox> ScreenOverlayView::layoutPanels() const {
  const Rect area = bounds();
  std::vector<PanelBox> boxes;
  double leftTop = area.y + kGapMd;
  const auto addLeft = [this, &boxes, &area, &leftTop](const std::string& text, bool playIcon) {
    const double width = playIcon
        ? kPlaybackIconSize + 2 * kPanelPaddingX
        : host()->measureText(text, textStyle(kDisplayFontSize, 400), 0).width + 2 * kPanelPaddingX;
    const double height = playIcon
        ? kPlaybackIconSize + 2 * kPanelPaddingY
        : host()->measureText(text, textStyle(kDisplayFontSize, 400), 0).height + 2 * kPanelPaddingY;
    boxes.push_back({Rect{area.x + kGapMd, leftTop, width, height}, text, {width - 2 * kPanelPaddingX, height - 2 * kPanelPaddingY}, playIcon});
    leftTop += height + kGapSm;
  };
  if (playingMovie_) addLeft(std::string(), true);
  if (!startupText_.empty()) addLeft(startupText_, false);
  if (!speedText_.empty()) addLeft(speedText_, false);

  if (!fpsText_.empty()) {
    const auto size = host()->measureText(fpsText_, textStyle(kDisplayFontSize, 400), 0);
    const double width = size.width + 2 * kPanelPaddingX;
    const double height = size.height + 2 * kPanelPaddingY;
    boxes.push_back({Rect{area.right() - kGapMd - width, area.y + kGapMd, width, height},
                     fpsText_, size, false});
  }

  std::vector<std::string> texts = padHints_;
  if (keyboardHint_) texts.push_back(tr(kKeyboardHint));
  if (!mouseHint_.empty()) texts.push_back(mouseHint_);
  TextStyle style = textStyle(kDisplayFontSize, 400);
  style.wrap = true;
  const double maxWidth = std::max(0.0,
      area.width - 2 * (kGapMd + kPanelPaddingX));
  double bottom = area.bottom() - kGapMd;
  std::vector<PanelBox> bottomBoxes;
  for (auto it = texts.rbegin(); it != texts.rend(); ++it) {
    const auto size = host()->measureText(*it, style, maxWidth);
    const double width = size.width + 2 * kPanelPaddingX;
    const double height = size.height + 2 * kPanelPaddingY;
    bottomBoxes.push_back({Rect{area.right() - kGapMd - width, bottom - height, width, height},
                           *it, size, false});
    bottom -= height + kGapSm;
  }
  std::reverse(bottomBoxes.begin(), bottomBoxes.end());
  boxes.insert(boxes.end(), bottomBoxes.begin(), bottomBoxes.end());
  return boxes;
}

std::vector<Rect> ScreenOverlayView::glassRects() const {
  std::vector<Rect> rects;
  for (const PanelBox& panel : layoutPanels()) rects.push_back(panel.box);
  return rects;
}

void ScreenOverlayView::paintPanels(::win32::ui::Canvas& canvas) const {
  for (const PanelBox& panel : layoutPanels()) {
    paintGlass(canvas, panel.box);
    const Rect content{panel.box.x + kPanelPaddingX, panel.box.y + kPanelPaddingY,
                       panel.size.width, panel.size.height};
    if (panel.playIcon) {
      canvas.fillPolygon({Point{content.x, content.y},
                          Point{content.x, content.bottom()},
                          Point{content.right(), content.y + content.height / 2}}, kText);
    } else {
      TextStyle style = textStyle(kDisplayFontSize, 400);
      style.wrap = true;
      canvas.drawText(panel.text, Rect{content.x, content.y, content.width + 1, content.height},
                      style, VerticalAlign::Top);
    }
  }
}

}  // namespace ember::win32::ui
