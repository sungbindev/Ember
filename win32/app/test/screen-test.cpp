/*
 * ------------------------------------------------------------------------
 * 名称：screen-test.cpp
 * 说明：画面规则的测试：版面计算、指针位置换算、
 *       扫描码对照与独占键盘时的按键分流，位置的原点在左上角。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-19
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <cmath>
#include <utility>
#include <vector>

#include "shared/input/scan-code-table.hpp"
#include "shared/input/shell-key-filter.hpp"
#include "shared/screen/crt-geometry.hpp"
#include "shared/screen/pointer-mapping.hpp"
#include "shared/screen/screen-layout.hpp"
#include "shared/shortcut/shortcut.hpp"

namespace ember::win32::shared {
namespace {

TEST(CrtGeometry, TheStretchOfAnUntiltedScreenIsFiniteAndCentered) {
  for (const double height : {0.75, 0.875, 1.0}) {
    const CrtStretch stretch = crtStretchFor(1.0, height);
    EXPECT_TRUE(std::isfinite(stretch.x) && std::isfinite(stretch.y) && std::isfinite(stretch.scale)) << height;
    EXPECT_NEAR(stretch.x, 0.0, 0.01) << "不倾斜时左右对称";
    EXPECT_NEAR(stretch.y, 0.0, 0.01) << "不倾斜时上下对称";
    EXPECT_GT(stretch.scale, 0.0);
  }
}

TEST(CrtGeometry, TheScaleFillsTheFrameWidthAndCropsASliverOfTheHeight) {
  for (const double height : {0.75, 1.0}) {
    const double scale = crtStretchFor(1.0, height).scale;
    EXPECT_GT(scale, 0.95) << height;
    EXPECT_LT(scale, 1.0) << height;
  }
}

TEST(CrtGeometry, ShowAllKeepsTheWholePictureInsideTheFrame) {
  for (const double height : {0.75, 1.0}) {
    const CrtStretch fill = crtStretchFor(1.0, height);
    const CrtStretch showAll = crtStretchFor(1.0, height, true);
    EXPECT_GT(showAll.scale, fill.scale) << "整幅都看得见要比填满画面框放得小一点：" << height;
    EXPECT_NEAR(showAll.scale, 1.0, 1e-9) << "上下边缘正好在画面框上，不再被裁掉";
    EXPECT_NEAR(showAll.x, fill.x, 1e-12);
    EXPECT_NEAR(showAll.y, fill.y, 1e-12);
  }
}

TEST(ScreenLayout, DisplayAspectRatioFollowsTheAspect) {
  EXPECT_NEAR(displayAspectRatio(ScreenAspect::Ratio4x3, 256, 240), 4.0 / 3.0, 1e-10);
  EXPECT_NEAR(displayAspectRatio(ScreenAspect::Ratio8x7, 256, 240), 256.0 * 8 / 7 / 240, 1e-10);
  EXPECT_NEAR(displayAspectRatio(ScreenAspect::Ratio8x7, 256, 224), 256.0 * 8 / 7 / 224, 1e-10);
}

TEST(ScreenLayout, NominalRatioOfTheDefaultAspectIs128To105) {
  EXPECT_EQ(kDefaultScreenAspect, ScreenAspect::Ratio8x7);
  EXPECT_NEAR(nominalScreenRatio(kDefaultScreenAspect), 128.0 / 105.0, 1e-10);
  EXPECT_NEAR(nominalScreenRatio(ScreenAspect::Ratio4x3), 4.0 / 3.0, 1e-10);
  EXPECT_NEAR(nominalScreenRatio(ScreenAspect::Ratio8x7, 8), 256.0 * 8 / 7 / 224, 1e-10);
  EXPECT_NEAR(nominalScreenRatio(ScreenAspect::Ratio4x3, 8), 4.0 / 3.0, 1e-10);
}

TEST(ScreenLayout, CropLinesAreZeroWhenShowingAllLinesAndEightOtherwise) {
  EXPECT_EQ(cropLinesFor(true), 0);
  EXPECT_EQ(cropLinesFor(false), 8);
}

TEST(ScreenLayout, FitCentersTheScreenAndLeavesBlackBarsOnTheLongSide) {
  EXPECT_EQ(computeScreenRect(1600, 600, 256, 240, ScreenAspect::Ratio4x3, ScreenScaling::Fit), (ScreenRect{400, 0, 800, 600}));
  EXPECT_EQ(computeScreenRect(800, 900, 256, 240, ScreenAspect::Ratio4x3, ScreenScaling::Fit), (ScreenRect{0, 150, 800, 600}));
  const ScreenRect wide = computeScreenRect(2000, 480, 256, 240, ScreenAspect::Ratio8x7, ScreenScaling::Fit);
  EXPECT_EQ(wide.height, 480);
  EXPECT_EQ(wide.width, static_cast<int>(std::floor(480.0 * 256 * 8 / 7 / 240 + 0.5)));
  EXPECT_EQ(wide.x, (2000 - wide.width) / 2);
}

TEST(ScreenLayout, SmallerCanvasShrinksWithoutLeavingTheCanvas) {
  // 网页版的左下角原点给出 y=12，换成左上角原点是 100-(12+75)=13
  EXPECT_EQ(computeScreenRect(100, 100, 256, 240, ScreenAspect::Ratio4x3, ScreenScaling::Fit), (ScreenRect{0, 13, 100, 75}));
}

TEST(ScreenLayout, IntegerScalingTakesTheLargestWholeMultipleOfTheHeight) {
  EXPECT_EQ(computeScreenRect(1920, 1080, 256, 240, ScreenAspect::Ratio4x3, ScreenScaling::Integer), (ScreenRect{320, 60, 1280, 960}));
  const ScreenRect narrow = computeScreenRect(700, 2000, 256, 240, ScreenAspect::Ratio4x3, ScreenScaling::Integer);
  EXPECT_EQ(narrow.height, 480);
  EXPECT_EQ(narrow.width, 640);
  EXPECT_EQ(computeScreenRect(1280, 960, 256, 240, ScreenAspect::Ratio4x3, ScreenScaling::Integer), (ScreenRect{0, 0, 1280, 960}));
}

TEST(ScreenLayout, IntegerScalingFallsBackToFitWhenOneTimesDoesNotFit) {
  EXPECT_EQ(computeScreenRect(200, 150, 256, 240, ScreenAspect::Ratio4x3, ScreenScaling::Integer), computeScreenRect(200, 150, 256, 240, ScreenAspect::Ratio4x3, ScreenScaling::Fit));
}

TEST(ScreenLayout, InvalidSizesGiveAnEmptyRect) {
  EXPECT_EQ(computeScreenRect(0, 100, 256, 240, ScreenAspect::Ratio4x3, ScreenScaling::Fit), ScreenRect{});
  EXPECT_EQ(computeScreenRect(100, 0, 256, 240, ScreenAspect::Ratio4x3, ScreenScaling::Fit), ScreenRect{});
  EXPECT_EQ(computeScreenRect(100, 100, 0, 240, ScreenAspect::Ratio4x3, ScreenScaling::Integer), ScreenRect{});
  EXPECT_EQ(computeScreenRect(-1, 100, 256, 240, ScreenAspect::Ratio4x3, ScreenScaling::Fit), ScreenRect{});
  EXPECT_EQ(computeScreenRect(std::nan(""), 100, 256, 240, ScreenAspect::Ratio4x3, ScreenScaling::Fit), ScreenRect{});
}

TEST(PointerMapping, CenterOfTheCanvasIsTheCenterOfTheFrame) {
  PointerView view;
  view.canvasWidth = 1280;
  view.canvasHeight = 960;
  view.aspect = ScreenAspect::Ratio4x3;
  const auto point = toFramePoint(640, 480, view);
  ASSERT_TRUE(point.has_value());
  EXPECT_NEAR(point->x, 128, 0.01);
  EXPECT_NEAR(point->y, 120, 0.01);
}

TEST(PointerMapping, OutsideTheScreenGivesCoordinatesBeyondTheFrame) {
  PointerView view;
  view.canvasWidth = 1600;
  view.canvasHeight = 600;
  view.aspect = ScreenAspect::Ratio4x3;
  // 画面在 x=400..1200：画布左边缘在画面左边 400 像素外，换成帧坐标是 -128
  const auto left = toFramePoint(0, 0, view);
  ASSERT_TRUE(left.has_value());
  EXPECT_NEAR(left->x, -128, 0.01);
  EXPECT_NEAR(left->y, 0, 0.01);
}

TEST(PointerMapping, CroppedLinesAreAddedToTheRowNumber) {
  PointerView view;
  view.canvasWidth = 1280;
  view.canvasHeight = 960;
  view.aspect = ScreenAspect::Ratio4x3;
  view.cropLines = 8;
  const auto top = toFramePoint(0, 0, view);
  ASSERT_TRUE(top.has_value());
  EXPECT_NEAR(top->y, 8, 0.01);
  const auto bottom = toFramePoint(0, 960, view);
  ASSERT_TRUE(bottom.has_value());
  EXPECT_NEAR(bottom->y, 232, 0.01);
}

TEST(PointerMapping, NoCanvasGivesNothing) {
  PointerView view;
  EXPECT_FALSE(toFramePoint(10, 10, view).has_value());
  EXPECT_FALSE(frameUnitsPerPixel(view).has_value());
}

TEST(PointerMapping, UnitsPerPixelFollowTheScreenRect) {
  PointerView view;
  view.canvasWidth = 1280;
  view.canvasHeight = 960;
  view.aspect = ScreenAspect::Ratio4x3;
  const auto scale = frameUnitsPerPixel(view);
  ASSERT_TRUE(scale.has_value());
  EXPECT_NEAR(scale->x, 256.0 / 1280.0, 1e-10);
  EXPECT_NEAR(scale->y, 240.0 / 960.0, 1e-10);
}

TEST(ScanCodeTable, MapsPlainExtendedAndRejectsTheRest) {
  EXPECT_EQ(scanCodeToKeyCode(0x01, false, false), "Escape");
  EXPECT_EQ(scanCodeToKeyCode(0x1e, false, false), "KeyA");
  EXPECT_EQ(scanCodeToKeyCode(0x39, false, false), "Space");
  EXPECT_EQ(scanCodeToKeyCode(0x53, false, false), "NumpadDecimal");
  EXPECT_EQ(scanCodeToKeyCode(0x43, false, false), "F9");
  EXPECT_EQ(scanCodeToKeyCode(0x57, false, false), "F11");
  EXPECT_EQ(scanCodeToKeyCode(0x56, false, false), "IntlBackslash");
  EXPECT_EQ(scanCodeToKeyCode(0x1c, true, false), "NumpadEnter");
  EXPECT_EQ(scanCodeToKeyCode(0x48, true, false), "ArrowUp");
  EXPECT_EQ(scanCodeToKeyCode(0x5b, true, false), "MetaLeft");
  // 假 Shift、E1 前缀的 Pause、没有收录的扫描码
  EXPECT_FALSE(scanCodeToKeyCode(0x2a, true, false).has_value());
  EXPECT_FALSE(scanCodeToKeyCode(0x1d, false, true).has_value());
  EXPECT_FALSE(scanCodeToKeyCode(0x54, false, false).has_value());
  EXPECT_FALSE(scanCodeToKeyCode(0x00, false, false).has_value());
  EXPECT_FALSE(scanCodeToKeyCode(0x7f, false, false).has_value());
}

TEST(ScanCodeTable, EveryLetterAndDigitKeyHasItsOwnName) {
  EXPECT_EQ(scanCodeToKeyCode(0x10, false, false), "KeyQ");
  EXPECT_EQ(scanCodeToKeyCode(0x19, false, false), "KeyP");
  EXPECT_EQ(scanCodeToKeyCode(0x2c, false, false), "KeyZ");
  EXPECT_EQ(scanCodeToKeyCode(0x32, false, false), "KeyM");
  EXPECT_EQ(scanCodeToKeyCode(0x02, false, false), "Digit1");
  EXPECT_EQ(scanCodeToKeyCode(0x0b, false, false), "Digit0");
}

TEST(ScanCodeTable, SharedKeyboardLeavesFunctionKeysTabEscapeAndModifiedKeysToTheShell) {
  // 不独占时：F 键、Tab、Escape 留给外壳
  for (const char* key : {"F1", "F7", "F8", "F9", "F11", "F12", "F24", "Tab", "Escape"}) EXPECT_TRUE(isShellKey(key, 0)) << key;
  // 普通键、方向键、Shift 照常上报
  for (const char* key : {"KeyA", "Space", "Enter", "ArrowUp", "Digit1", "ShiftLeft", "ShiftRight", "Fn", "F"}) EXPECT_FALSE(isShellKey(key, 0)) << key;
  // 按着 Ctrl、Alt、Meta 时的其他键留给外壳，修饰键本身照常上报
  const unsigned held = commandModifierBit("ControlLeft") | commandModifierBit("AltRight");
  EXPECT_TRUE(isShellKey("KeyO", held));
  EXPECT_TRUE(isShellKey("Comma", held));
  for (const char* key : {"ControlLeft", "ControlRight", "AltLeft", "AltRight", "MetaLeft", "MetaRight", "ShiftLeft"}) EXPECT_FALSE(isShellKey(key, held)) << key;
}

TEST(ScanCodeTable, ShortcutModifiersCombineCtrlAltAndShiftAndIgnoreMeta) {
  EXPECT_EQ(shortcutModifiers(0, false), 0U);
  EXPECT_EQ(shortcutModifiers(commandModifierBit("ControlRight"), false), kShortcutCtrl);
  EXPECT_EQ(shortcutModifiers(commandModifierBit("AltLeft"), true), kShortcutAlt | kShortcutShift);
  EXPECT_EQ(shortcutModifiers(commandModifierBit("ControlLeft") | commandModifierBit("AltRight"), true), kShortcutCtrl | kShortcutAlt | kShortcutShift);
  EXPECT_EQ(shortcutModifiers(commandModifierBit("MetaLeft"), false), 0U);
}

/** 外壳认 Ctrl+F9 与单键 F9 两个快捷键，记下被问到的组合与松开的快捷键。 */
struct FilterScene {
  ShellKeyFilter filter;
  std::vector<std::pair<int, unsigned>> asked;
  std::vector<std::string> released;
  ShellKeyFilter::Handler handler = [this](int virtualKey, unsigned modifiers) {
    asked.emplace_back(virtualKey, modifiers);
    return virtualKey == 0x78 && (modifiers == kShortcutCtrl || modifiers == 0);
  };
  ShellKeyFilter::ReleaseHandler onRelease = [this](const std::string& shortcut) { released.push_back(shortcut); };
  unsigned ctrl{commandModifierBit("ControlLeft")};

  bool press(const char* code, int virtualKey, unsigned held, bool up = false) { return filter.takes(code, up, virtualKey, held, handler, onRelease); }
};

TEST(ShellKeyFilter, RegisteredKeysGoToTheShellAndEverythingElseToTheMachine) {
  FilterScene s;
  EXPECT_TRUE(s.press("F9", 0x78, s.ctrl));
  EXPECT_TRUE(s.press("F9", 0x78, s.ctrl, true));
  EXPECT_EQ(s.released, std::vector<std::string>{"Ctrl+F9"}) << "松开时通知按下时命中的快捷键";
  // 不带修饰键的单键也可以是快捷键
  EXPECT_TRUE(s.press("F9", 0x78, 0));
  EXPECT_TRUE(s.press("F9", 0x78, 0, true));
  EXPECT_EQ(s.released.back(), "F9");
  // 没登记的按键问过外壳后照常交给机器
  EXPECT_FALSE(s.press("KeyA", 'A', 0));
  EXPECT_FALSE(s.press("KeyC", 'C', s.ctrl));
  EXPECT_EQ(s.asked.size(), 4U);
}

TEST(ShellKeyFilter, HeldKeyRepeatsAndTheReleaseStayWithTheShell) {
  FilterScene s;
  EXPECT_TRUE(s.press("F9", 0x78, s.ctrl));
  EXPECT_TRUE(s.press("F9", 0x78, s.ctrl)) << "按住不放的重复按下不上报";
  EXPECT_TRUE(s.released.empty());
  // Ctrl 先松开再松开 F9：松开仍留给外壳，按按下时命中的快捷键通知
  EXPECT_TRUE(s.press("F9", 0x78, 0, true));
  EXPECT_EQ(s.released, std::vector<std::string>{"Ctrl+F9"});
  EXPECT_EQ(s.asked.size(), 1U);
  // 松开后再按重新问外壳
  EXPECT_TRUE(s.press("F9", 0x78, s.ctrl));
  EXPECT_EQ(s.asked.size(), 2U);
}

TEST(ShellKeyFilter, ShiftIsPartOfTheCombinationButAloneItIsNotOne) {
  FilterScene s;
  EXPECT_FALSE(s.press("ShiftLeft", 0x10, 0));
  EXPECT_FALSE(s.press("F9", 0x78, s.ctrl)) << "Ctrl+Shift+F9 没有登记";
  ASSERT_EQ(s.asked.size(), 1U);
  EXPECT_EQ(s.asked[0].second, kShortcutCtrl | kShortcutShift);
  EXPECT_FALSE(s.press("ShiftLeft", 0x10, s.ctrl, true));
  EXPECT_TRUE(s.press("F9", 0x78, s.ctrl));
}

TEST(ShellKeyFilter, ModifierKeysAreNeverTakenAndMissingHandlerOrVirtualKeyDoesNotAsk) {
  FilterScene s;
  EXPECT_FALSE(s.press("ControlLeft", 0x11, s.ctrl));
  EXPECT_TRUE(s.asked.empty());
  // 没有外壳可问时不拦；虚拟键码为 0 时不问
  EXPECT_FALSE(s.filter.takes("F9", false, 0x78, s.ctrl, {}, s.onRelease));
  EXPECT_FALSE(s.press("F9", 0, s.ctrl));
  EXPECT_TRUE(s.asked.empty());
}

TEST(ShellKeyFilter, ReleaseHeldNotifiesTheHeldShortcutsAndForgetsThem) {
  FilterScene s;
  EXPECT_TRUE(s.press("F9", 0x78, s.ctrl));
  s.filter.releaseHeld(s.onRelease);
  EXPECT_EQ(s.released, std::vector<std::string>{"Ctrl+F9"});
  EXPECT_FALSE(s.press("F9", 0x78, s.ctrl, true)) << "已忘掉，松开照常上报";
  EXPECT_EQ(s.released.size(), 1U);
}

TEST(ShellKeyFilter, ResetForgetsHeldKeysAndShiftWithoutNotifying) {
  FilterScene s;
  EXPECT_FALSE(s.press("ShiftRight", 0x10, 0));
  EXPECT_FALSE(s.press("F9", 0x78, s.ctrl));
  s.filter.reset();
  EXPECT_TRUE(s.press("F9", 0x78, s.ctrl));
  s.filter.reset();
  EXPECT_FALSE(s.press("F9", 0x78, 0, true));
  EXPECT_TRUE(s.released.empty());
}

TEST(ScanCodeTable, EachCommandModifierHasItsOwnBit) {
  unsigned all = 0;
  for (const char* key : {"ControlLeft", "ControlRight", "AltLeft", "AltRight", "MetaLeft", "MetaRight"}) {
    const unsigned bit = commandModifierBit(key);
    EXPECT_NE(bit, 0U) << key;
    EXPECT_EQ(all & bit, 0U) << key;
    all |= bit;
  }
  EXPECT_EQ(commandModifierBit("ShiftLeft"), 0U);
  EXPECT_EQ(commandModifierBit("KeyA"), 0U);
}

}  // namespace
}  // namespace ember::win32::shared
