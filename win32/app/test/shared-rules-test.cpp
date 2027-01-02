/*
 * ------------------------------------------------------------------------
 * 名称：shared-rules-test.cpp
 * 说明：共用规则的测试：最近打开的卡带清单、界面状态、记住上次目录。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-19
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <utility>

#include "shared/last-directories/last-directories.hpp"
#include "shared/preferences/allow-multiple-instances.hpp"
#include "shared/preferences/appearance-choice.hpp"
#include "shared/preferences/language-choice.hpp"
#include "shared/recent-cartridges/recent-cartridges.hpp"
#include "shared/shell-state/shell-state.hpp"
#include "shared/window/window-fit.hpp"
#include "shared/window/window-shadow-image.hpp"

namespace {

using nlohmann::json;
using namespace ember::win32::shared;

TEST(RecentCartridges, AddMovesToFrontAndKeepsAtMostTen) {
  std::vector<std::string> list;
  for (int i = 0; i < 12; ++i) list = addRecentCartridge(list, "D:\\roms\\" + std::to_string(i) + ".nes");
  ASSERT_EQ(list.size(), kMaxRecentCartridges);
  EXPECT_EQ(list.front(), "D:\\roms\\11.nes");
  EXPECT_EQ(list.back(), "D:\\roms\\2.nes");
  list = addRecentCartridge(list, "D:\\roms\\5.nes");
  EXPECT_EQ(list.front(), "D:\\roms\\5.nes");
  EXPECT_EQ(list.size(), kMaxRecentCartridges);
}

TEST(RecentCartridges, AddIgnoresPathsThatAreNeitherNesNorEnes) {
  const std::vector<std::string> list{"a.nes"};
  EXPECT_EQ(addRecentCartridge(list, "b.zip"), list);
  EXPECT_EQ(addRecentCartridge(list, ""), list);
  EXPECT_EQ(addRecentCartridge(list, "C.NES").front(), "C.NES");
  EXPECT_EQ(addRecentCartridge(list, "pack.enes").front(), "pack.enes");
  EXPECT_EQ(addRecentCartridge(list, "PACK.ENES").front(), "PACK.ENES");
}

TEST(RecentCartridges, RemoveTakesOutOnlyThatPath) {
  EXPECT_EQ(removeRecentCartridge({"a.nes", "b.nes"}, "a.nes"), std::vector<std::string>{"b.nes"});
  const std::vector<std::string> list{"a.nes"};
  EXPECT_EQ(removeRecentCartridge(list, "x.nes"), list);
}

TEST(RecentCartridges, ParseKeepsValidDistinctItemsAndSurvivesGarbage) {
  const json file = {{"version", 1}, {"items", {{{"path", "a.nes"}}, {{"path", "a.nes"}}, {{"path", "b.zip"}}, {{"path", 5}}, 7, {{"path", "c.NES"}}, {{"path", "d.enes"}}}}};
  EXPECT_EQ(parseRecentCartridges(file), (std::vector<std::string>{"a.nes", "c.NES", "d.enes"}));
  EXPECT_TRUE(parseRecentCartridges(json(nullptr)).empty());
  EXPECT_TRUE(parseRecentCartridges(json::array()).empty());
  EXPECT_TRUE(parseRecentCartridges({{"items", "x"}}).empty());
}

TEST(RecentCartridges, FileFormatRoundTripsAndNameIsTheFileName) {
  const std::vector<std::string> list{"D:\\roms\\mario.nes", "C:/a/b.nes"};
  EXPECT_EQ(parseRecentCartridges(toRecentCartridgesFile(list)), list);
  EXPECT_EQ(toRecentCartridgesFile(list)["version"], 1);
  EXPECT_EQ(recentCartridgeName("D:\\roms\\mario.nes"), "mario.nes");
  EXPECT_EQ(recentCartridgeName("C:/a/b.nes"), "b.nes");
  EXPECT_EQ(recentCartridgeName("plain.nes"), "plain.nes");
}

TEST(ShellState, DefaultsWhenMissingOrBroken) {
  for (const json& raw : {json(nullptr), json::array(), json("x"), json(5)}) {
    const ShellState state = parseShellState(raw);
    EXPECT_FALSE(state.layout.selectedMachine);
    EXPECT_TRUE(state.layout.autoCollapseOffPanels.empty());
    EXPECT_FALSE(state.releaseNotesVersion);
  }
}

TEST(ShellState, ReadsEachValidItemAndReplacesOnlyTheBrokenOnes) {
  const ShellState state = parseShellState({{"layout", {{"selectedMachine", "sb2000"}, {"autoCollapseOffPanels", {"runtime.panel", "bad id"}}}},
                                            {"releaseNotesVersion", "0.2.2"}});
  EXPECT_EQ(state.layout.selectedMachine, "sb2000");
  // 清单里有一项不合格，整个清单不用
  EXPECT_TRUE(state.layout.autoCollapseOffPanels.empty());
  EXPECT_EQ(state.releaseNotesVersion, "0.2.2");
}

TEST(ShellState, RejectsMalformedFields) {
  EXPECT_FALSE(parseShellState({{"layout", {{"selectedMachine", "Bad Machine"}}}}).layout.selectedMachine);
  EXPECT_FALSE(parseShellState({{"releaseNotesVersion", "v1"}}).releaseNotesVersion);
  const auto dup = parseShellState({{"layout", {{"autoCollapseOffPanels", {"runtime.panel", "runtime.panel"}}}}});
  EXPECT_TRUE(dup.layout.autoCollapseOffPanels.empty());
  const auto ok = parseShellState({{"layout", {{"autoCollapseOffPanels", {"runtime.panel", "media.devices"}}}}});
  EXPECT_EQ(ok.layout.autoCollapseOffPanels.size(), 2u);
}

TEST(ShellState, ScreenColorIsSavedAsAWordAndAnythingElseMeansColor) {
  EXPECT_EQ(parseShellState(json::object()).layout.screenColor, ScreenColor::Color);
  EXPECT_EQ(parseShellState({{"layout", {{"screenColor", "green"}}}}).layout.screenColor, ScreenColor::Green);
  EXPECT_EQ(parseShellState({{"layout", {{"screenColor", "gray"}}}}).layout.screenColor, ScreenColor::Gray);
  EXPECT_EQ(parseShellState({{"layout", {{"screenColor", "color"}}}}).layout.screenColor, ScreenColor::Color);
  for (const json& broken : {json("amber"), json(1), json(nullptr)}) EXPECT_EQ(parseShellState({{"layout", {{"screenColor", broken}}}}).layout.screenColor, ScreenColor::Color);
  ShellState state;
  state.layout.screenColor = ScreenColor::Green;
  EXPECT_EQ(toJson(state)["layout"]["screenColor"], "green");
  EXPECT_EQ(parseShellState(toJson(state)).layout.screenColor, ScreenColor::Green);
  state.layout.screenColor = ScreenColor::Gray;
  EXPECT_EQ(toJson(state)["layout"]["screenColor"], "gray");
  EXPECT_EQ(parseShellState(toJson(state)).layout.screenColor, ScreenColor::Gray);
}

TEST(ShellState, ScreenAspectIsSavedAsAWordAndAnythingElseMeans8x7) {
  EXPECT_EQ(parseShellState(json::object()).layout.screenAspect, ScreenAspect::Ratio8x7);
  EXPECT_EQ(parseShellState({{"layout", {{"screenAspect", "4:3"}}}}).layout.screenAspect, ScreenAspect::Ratio4x3);
  EXPECT_EQ(parseShellState({{"layout", {{"screenAspect", "8:7"}}}}).layout.screenAspect, ScreenAspect::Ratio8x7);
  for (const json& broken : {json("16:9"), json(1), json(nullptr)}) EXPECT_EQ(parseShellState({{"layout", {{"screenAspect", broken}}}}).layout.screenAspect, ScreenAspect::Ratio8x7);
  ShellState state;
  state.layout.screenAspect = ScreenAspect::Ratio4x3;
  EXPECT_EQ(toJson(state)["layout"]["screenAspect"], "4:3");
  EXPECT_EQ(parseShellState(toJson(state)).layout.screenAspect, ScreenAspect::Ratio4x3);
}

TEST(ShellState, ScreenFilterAndTvEffectAreSavedAsWordsAndAnythingElseMeansTheDefault) {
  EXPECT_EQ(parseShellState(json::object()).layout.screenFilter, ScreenFilter::Pixel);
  EXPECT_EQ(parseShellState(json::object()).layout.tvEffect, TvEffect::Off);
  EXPECT_EQ(parseShellState({{"layout", {{"screenFilter", "smooth"}}}}).layout.screenFilter, ScreenFilter::Smooth);
  for (const json& broken : {json("blur"), json(1), json(nullptr)}) {
    EXPECT_EQ(parseShellState({{"layout", {{"screenFilter", broken}}}}).layout.screenFilter, ScreenFilter::Pixel);
    EXPECT_EQ(parseShellState({{"layout", {{"tvEffect", broken}}}}).layout.tvEffect, TvEffect::Off);
  }
  // 每种电视效果都能原样存回读出
  for (const TvEffect effect : kTvEffects) {
    ShellState state;
    state.layout.tvEffect = effect;
    state.layout.screenFilter = ScreenFilter::Smooth;
    EXPECT_EQ(toJson(state)["layout"]["tvEffect"], tvEffectName(effect));
    EXPECT_EQ(parseShellState(toJson(state)).layout.tvEffect, effect);
    EXPECT_EQ(parseShellState(toJson(state)).layout.screenFilter, ScreenFilter::Smooth);
  }
}

TEST(LanguageChoice, ComesFromThePreferencesFileAndIsSystemWhenMissingOrBroken) {
  EXPECT_EQ(readLanguageChoice({{"version", 1}, {"values", {{"appearance.language", "fr"}}}}), "fr");
  EXPECT_EQ(readLanguageChoice({{"version", 1}, {"values", {{"appearance.language", "system"}}}}), "system");
  EXPECT_EQ(readLanguageChoice({{"version", 1}, {"values", {{"appearance.language", 1}}}}), "system");
  EXPECT_EQ(readLanguageChoice({{"version", 2}, {"values", {{"appearance.language", "fr"}}}}), "system");
  EXPECT_EQ(readLanguageChoice({{"version", 1}, {"values", {{"other", "fr"}}}}), "system");
  EXPECT_EQ(readLanguageChoice({{"version", 1}}), "system");
  EXPECT_EQ(readLanguageChoice(json(nullptr)), "system");
}

TEST(AppearanceChoice, ThemeAndZoomComeFromThePreferencesFileAndDefaultToSystem) {
  EXPECT_EQ(readThemeChoice({{"version", 1}, {"values", {{"appearance.theme", "dark"}}}}), "dark");
  EXPECT_EQ(readThemeChoice({{"version", 1}, {"values", {{"appearance.theme", "light"}}}}), "light");
  EXPECT_EQ(readZoomFactor({{"version", 1}, {"values", {{"appearance.zoom", "large"}}}}), 1.25);
  EXPECT_EQ(readZoomFactor({{"version", 1}, {"values", {{"appearance.zoom", "larger"}}}}), 1.5);
  // 没保存、取值不认识、文件版本不对或不是字符串时都按跟随系统
  for (const json& broken : {json("purple"), json(1), json(nullptr)}) {
    EXPECT_EQ(readThemeChoice({{"version", 1}, {"values", {{"appearance.theme", broken}}}}), "system");
    EXPECT_EQ(readZoomFactor({{"version", 1}, {"values", {{"appearance.zoom", broken}}}}), 1.0);
  }
  EXPECT_EQ(readThemeChoice({{"version", 2}, {"values", {{"appearance.theme", "dark"}}}}), "system");
  EXPECT_EQ(readZoomFactor({{"version", 2}, {"values", {{"appearance.zoom", "large"}}}}), 1.0);
  EXPECT_EQ(readThemeChoice(json(nullptr)), "system");
  EXPECT_EQ(readZoomFactor(json(nullptr)), 1.0);
}

TEST(ShellState, ShowFpsIsOffByDefaultAndSavedAsABoolean) {
  EXPECT_FALSE(parseShellState(json::object()).layout.showFps);
  EXPECT_TRUE(parseShellState({{"layout", {{"showFps", true}}}}).layout.showFps);
  for (const json& broken : {json("yes"), json(1), json(nullptr)}) EXPECT_FALSE(parseShellState({{"layout", {{"showFps", broken}}}}).layout.showFps);
  ShellState state;
  state.layout.showFps = true;
  EXPECT_EQ(toJson(state)["layout"]["showFps"], true);
  EXPECT_TRUE(parseShellState(toJson(state)).layout.showFps);
}

TEST(ShellState, CheatsEnabledIsOnByDefaultAndSavedAsABoolean) {
  EXPECT_TRUE(parseShellState(json::object()).layout.cheatsEnabled);
  EXPECT_FALSE(parseShellState({{"layout", {{"cheatsEnabled", false}}}}).layout.cheatsEnabled);
  for (const json& broken : {json("no"), json(0), json(nullptr)}) EXPECT_TRUE(parseShellState({{"layout", {{"cheatsEnabled", broken}}}}).layout.cheatsEnabled);
  ShellState state;
  EXPECT_EQ(toJson(state)["layout"]["cheatsEnabled"], true);
  state.layout.cheatsEnabled = false;
  EXPECT_EQ(toJson(state)["layout"]["cheatsEnabled"], false);
  EXPECT_FALSE(parseShellState(toJson(state)).layout.cheatsEnabled);
}

TEST(ShellState, ScreenSizeIsAMultipleFromOneToFiveAndAnythingElseMeansNone) {
  EXPECT_FALSE(parseShellState(json::object()).layout.screenSize);
  EXPECT_EQ(parseShellState({{"layout", {{"screenSize", 4}}}}).layout.screenSize, 4);
  for (const json& broken : {json(0), json(6), json(-1), json(2.5), json("3"), json(nullptr)}) EXPECT_FALSE(parseShellState({{"layout", {{"screenSize", broken}}}}).layout.screenSize);
  ShellState state;
  EXPECT_TRUE(toJson(state)["layout"]["screenSize"].is_null());
  state.layout.screenSize = 2;
  EXPECT_EQ(toJson(state)["layout"]["screenSize"], 2);
  EXPECT_EQ(parseShellState(toJson(state)).layout.screenSize, 2);
}

TEST(ShellState, TheSpeedDefaultsTo100AndOnlyTheOfferedStepsAreKept) {
  EXPECT_EQ(parseShellState(json::object()).layout.speedPercent, 100);
  for (const int percent : {10, 25, 50, 75, 100, 200, 300, 400, 500, 600}) EXPECT_EQ(parseShellState({{"layout", {{"speedPercent", percent}}}}).layout.speedPercent, percent);
  for (const json& broken : {json(0), json(15), json(90), json(150), json(700), json(1000), json(-100), json(250.5), json("300"), json(nullptr)}) {
    EXPECT_EQ(parseShellState({{"layout", {{"speedPercent", broken}}}}).layout.speedPercent, 100);
  }
  ShellState state;
  EXPECT_EQ(toJson(state)["layout"]["speedPercent"], 100);
  state.layout.speedPercent = 25;
  EXPECT_EQ(parseShellState(toJson(state)).layout.speedPercent, 25);
}

TEST(ShellState, TheRegionDefaultsToAutoAndOnlyTheFourKnownValuesAreKept) {
  EXPECT_EQ(parseShellState(json::object()).layout.regionSetting, "auto");
  for (const char* region : {"auto", "ntsc", "pal", "dendy"}) EXPECT_EQ(parseShellState({{"layout", {{"regionSetting", region}}}}).layout.regionSetting, region);
  for (const json& broken : {json("secam"), json(""), json(1), json(nullptr)}) EXPECT_EQ(parseShellState({{"layout", {{"regionSetting", broken}}}}).layout.regionSetting, "auto");
  ShellState state;
  state.layout.regionSetting = "pal";
  EXPECT_EQ(parseShellState(toJson(state)).layout.regionSetting, "pal");
}

TEST(ShellState, TheWindowSizeIsKeptOnlyWhenBothSidesAreFiniteNumbersInRange) {
  EXPECT_FALSE(parseShellState(json::object()).layout.windowSize);
  const auto parsed = parseShellState({{"layout", {{"windowSize", {{"width", 700.5}, {"height", 560}}}}}}).layout.windowSize;
  ASSERT_TRUE(parsed);
  EXPECT_EQ(parsed->width, 700.5);
  EXPECT_EQ(parsed->height, 560);
  for (const json& broken : {json(nullptr), json(5), json("big"), json::object(), json({{"width", 700}}), json({{"width", 700}, {"height", "560"}}), json({{"width", 99}, {"height", 560}}), json({{"width", 700}, {"height", 16385}}),
                             json({{"width", -700}, {"height", 560}})}) {
    EXPECT_FALSE(parseShellState({{"layout", {{"windowSize", broken}}}}).layout.windowSize) << broken.dump();
  }
  ShellState state;
  EXPECT_TRUE(toJson(state)["layout"]["windowSize"].is_null());
  state.layout.windowSize = WindowSize{524, 431.5};
  EXPECT_EQ(parseShellState(toJson(state)).layout.windowSize, state.layout.windowSize);
}

TEST(ShellState, TheWindowPositionIsKeptOnlyWhenBothCoordinatesAreIntegersInRange) {
  EXPECT_FALSE(parseShellState(json::object()).layout.windowPosition);
  const auto parsed = parseShellState({{"layout", {{"windowPosition", {{"x", -1920}, {"y", 40}}}}}}).layout.windowPosition;
  ASSERT_TRUE(parsed);
  EXPECT_EQ(parsed->x, -1920);
  EXPECT_EQ(parsed->y, 40);
  for (const json& broken : {json(nullptr), json(5), json::object(), json({{"x", 10}}), json({{"x", 10}, {"y", 1.5}}), json({{"x", 10}, {"y", "20"}}), json({{"x", 100001}, {"y", 0}}), json({{"x", 0}, {"y", -100001}})}) {
    EXPECT_FALSE(parseShellState({{"layout", {{"windowPosition", broken}}}}).layout.windowPosition) << broken.dump();
  }
  ShellState state;
  EXPECT_TRUE(toJson(state)["layout"]["windowPosition"].is_null());
  state.layout.windowPosition = WindowPosition{-300, 120};
  EXPECT_EQ(parseShellState(toJson(state)).layout.windowPosition, state.layout.windowPosition);
}

TEST(WindowFit, ARememberedPositionIsPulledBackIntoTheWorkArea) {
  const WindowArea area{0, 0, 1920, 1040};
  EXPECT_EQ(fitWindowInArea(100, 200, 480, 520, area), std::make_pair(100, 200)) << "已经在工作区内不动";
  EXPECT_EQ(fitWindowInArea(1800, 900, 480, 520, area), std::make_pair(1440, 520)) << "右下超出时整个窗口拉回到工作区内";
  EXPECT_EQ(fitWindowInArea(-500, -30, 480, 520, area), std::make_pair(0, 0)) << "左上超出时贴着工作区的边";
  EXPECT_EQ(fitWindowInArea(300, 300, 2000, 1200, area), std::make_pair(0, 0)) << "窗口比工作区大时贴着左上角";
  const WindowArea second{1920, 0, 3840, 1040};
  EXPECT_EQ(fitWindowInArea(1900, 10, 480, 520, second), std::make_pair(1920, 10)) << "第二个显示器的坐标从 1920 起";
}

TEST(ShellState, TheFileManagerWidthIsKeptOnlyAsAFiniteNumberInRange) {
  EXPECT_FALSE(parseShellState(json::object()).layout.fileManagerWidth);
  EXPECT_EQ(parseShellState({{"layout", {{"fileManagerWidth", 320.5}}}}).layout.fileManagerWidth, 320.5);
  for (const json& broken : {json(nullptr), json(99), json(16385), json(-300), json("300"), json::object()}) EXPECT_FALSE(parseShellState({{"layout", {{"fileManagerWidth", broken}}}}).layout.fileManagerWidth) << broken.dump();
  ShellState state;
  EXPECT_TRUE(toJson(state)["layout"]["fileManagerWidth"].is_null());
  state.layout.fileManagerWidth = 288.0;
  EXPECT_EQ(parseShellState(toJson(state)).layout.fileManagerWidth, 288.0);
}

TEST(ShellState, ThePrinterChoiceDefaultsToNoneAndOnlyKnownModelsAreKept) {
  EXPECT_EQ(parseShellState(json::object()).layout.printerModel, kNinePinPrinter);
  EXPECT_EQ(parseShellState({{"layout", {{"printerModel", "pins24"}}}}).layout.printerModel, kTwentyFourPinPrinter);
  for (const json& broken : {json("pins12"), json("none"), json(9), json(nullptr)}) EXPECT_EQ(parseShellState({{"layout", {{"printerModel", broken}}}}).layout.printerModel, kNinePinPrinter);
  ShellState state;
  state.layout.printerModel = kNinePinPrinter;
  EXPECT_EQ(toJson(state)["layout"]["printerModel"], "pins9");
  EXPECT_EQ(parseShellState(toJson(state)).layout.printerModel, kNinePinPrinter);
}

TEST(ShellState, ThePaperChoiceDefaultsToNarrowAndOnlyKnownPapersAreKept) {
  EXPECT_EQ(parseShellState(json::object()).layout.printerPaper, kNarrowPaper);
  EXPECT_EQ(parseShellState({{"layout", {{"printerPaper", "wide"}}}}).layout.printerPaper, kWidePaper);
  for (const json& broken : {json("a4"), json(1), json(nullptr)}) EXPECT_EQ(parseShellState({{"layout", {{"printerPaper", broken}}}}).layout.printerPaper, kNarrowPaper);
  ShellState state;
  state.layout.printerPaper = kWidePaper;
  EXPECT_EQ(toJson(state)["layout"]["printerPaper"], "wide");
}

TEST(ShellState, ThePrinterFormatDefaultsToPngAndOnlyKnownFormatsAreKept) {
  EXPECT_EQ(parseShellState(json::object()).layout.printerFormat, kPngFormat);
  EXPECT_EQ(parseShellState({{"layout", {{"printerFormat", "pdf"}}}}).layout.printerFormat, kPdfFormat);
  for (const json& broken : {json("txt"), json("png "), json(1), json(nullptr)}) EXPECT_EQ(parseShellState({{"layout", {{"printerFormat", broken}}}}).layout.printerFormat, kPngFormat);
  ShellState state;
  state.layout.printerFormat = kPdfFormat;
  EXPECT_EQ(toJson(state)["layout"]["printerFormat"], "pdf");
  EXPECT_EQ(parseShellState(toJson(state)).layout.printerFormat, kPdfFormat);
}

TEST(ShellState, SerialisesToTheSameFormat) {
  ShellState state;
  state.layout.selectedMachine = "fc";
  state.layout.autoCollapseOffPanels = {"runtime.panel"};
  state.releaseNotesVersion = "1.0.0";
  const json written = toJson(state);
  EXPECT_EQ(written["layout"]["selectedMachine"], "fc");
  const ShellState back = parseShellState(written);
  EXPECT_EQ(back.layout, state.layout);
  EXPECT_EQ(back.releaseNotesVersion, state.releaseNotesVersion);
}

TEST(AllowMultipleInstances, OnlyAnExplicitTrueInAVersionOneFileCounts) {
  EXPECT_TRUE(readAllowMultipleInstances({{"version", 1}, {"values", {{"app.allowMultipleInstances", true}}}}));
  EXPECT_FALSE(readAllowMultipleInstances({{"version", 1}, {"values", {{"app.allowMultipleInstances", false}}}}));
  EXPECT_FALSE(readAllowMultipleInstances({{"version", 1}, {"values", {{"app.allowMultipleInstances", "true"}}}}));
  EXPECT_FALSE(readAllowMultipleInstances({{"version", 2}, {"values", {{"app.allowMultipleInstances", true}}}}));
  EXPECT_FALSE(readAllowMultipleInstances({{"version", 1}, {"values", {{"other", true}}}}));
  EXPECT_FALSE(readAllowMultipleInstances({{"version", 1}}));
  EXPECT_FALSE(readAllowMultipleInstances(json(nullptr)));
  EXPECT_FALSE(readAllowMultipleInstances(json::array()));
}

TEST(LastDirectories, PurposeAndDirectoryRules) {
  EXPECT_TRUE(isValidDirectoryPurpose("cartridge"));
  EXPECT_TRUE(isValidDirectoryPurpose("tapeRecording2"));
  EXPECT_FALSE(isValidDirectoryPurpose("1abc"));
  EXPECT_FALSE(isValidDirectoryPurpose("a-b"));
  EXPECT_FALSE(isValidDirectoryPurpose(""));
  EXPECT_FALSE(isValidDirectoryPurpose(std::string(65, 'a')));
  EXPECT_TRUE(isValidRememberedDirectory("D:\\roms"));
  EXPECT_FALSE(isValidRememberedDirectory(""));
  EXPECT_FALSE(isValidRememberedDirectory(std::string(1025, 'x')));
}

TEST(LastDirectories, ParseSkipsBadItemsAndChecksTheVersion) {
  const auto items = parseLastDirectories({{"version", 1}, {"directories", {{"cartridge", "D:\\roms"}, {"bad-purpose", "x"}, {"floppy", ""}, {"tape", 5}}}});
  EXPECT_EQ(items, (std::map<std::string, std::string>{{"cartridge", "D:\\roms"}}));
  EXPECT_TRUE(parseLastDirectories({{"version", 2}, {"directories", {{"a", "b"}}}}).empty());
  EXPECT_TRUE(parseLastDirectories(json(nullptr)).empty());
  EXPECT_EQ(parseLastDirectories(toLastDirectoriesFile({{"rom", "C:\\b"}})), (std::map<std::string, std::string>{{"rom", "C:\\b"}}));
}

/** 阴影图像在 (x, y) 处的透明度。 */
unsigned shadowAlpha(const WindowShadowImage& image, int x, int y) {
  return image.pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(image.width) + static_cast<std::size_t>(x)] >> 24;
}

TEST(WindowShadowImage, IsTheWindowPlusAMarginOnEverySide) {
  const auto image = renderWindowShadow(520, 480, 1.0, true);
  EXPECT_EQ(image.margin, shadowMargin(1.0));
  EXPECT_EQ(image.width, 520 + 2 * image.margin);
  EXPECT_EQ(image.height, 480 + 2 * image.margin);
  EXPECT_EQ(image.pixels.size(), static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height));
  EXPECT_EQ(shadowMargin(1.5), 54);
}

TEST(WindowShadowImage, IsEmptyForANonPositiveSize) {
  EXPECT_TRUE(renderWindowShadow(0, 480, 1.0, true).pixels.empty());
  EXPECT_TRUE(renderWindowShadow(520, -1, 1.0, true).pixels.empty());
  EXPECT_TRUE(renderWindowShadow(520, 480, 0, true).pixels.empty());
}

TEST(WindowShadowImage, FadesFromTheWindowEdgeToNothingAtTheFarEdge) {
  const auto image = renderWindowShadow(520, 480, 1.0, true);
  const int middleY = image.height / 2;
  const int edge = image.margin - 1;
  // 紧贴窗口的一圈有明显的阴影，越远越淡，最外一圈几乎透明
  EXPECT_GT(shadowAlpha(image, edge, middleY), 40u);
  EXPECT_LT(shadowAlpha(image, edge - 10, middleY), shadowAlpha(image, edge, middleY));
  EXPECT_LE(shadowAlpha(image, 0, middleY), 2u);
  EXPECT_LE(shadowAlpha(image, image.width / 2, image.height - 1), 2u);
  // 窗口里面（被窗口盖住）最深
  EXPECT_GE(shadowAlpha(image, image.width / 2, image.height / 2), shadowAlpha(image, edge, middleY));
}

TEST(WindowShadowImage, ShadowIsShiftedDownAndLeftRightSymmetric) {
  const auto image = renderWindowShadow(520, 480, 1.0, true);
  const int middleX = image.width / 2;
  const int middleY = image.height / 2;
  EXPECT_GT(shadowAlpha(image, middleX, image.height - image.margin + 2), shadowAlpha(image, middleX, image.margin - 3));
  for (int offset = 1; offset < image.margin; ++offset) EXPECT_EQ(shadowAlpha(image, offset, middleY), shadowAlpha(image, image.width - 1 - offset, middleY));
}

TEST(WindowShadowImage, InactiveWindowsHaveALighterShadow) {
  const auto active = renderWindowShadow(520, 480, 1.0, true);
  const auto inactive = renderWindowShadow(520, 480, 1.0, false);
  const int x = active.margin - 1;
  const int y = active.height / 2;
  EXPECT_LT(shadowAlpha(inactive, x, y), shadowAlpha(active, x, y));
  EXPECT_GT(shadowAlpha(inactive, x, y), 0u);
}

}  // namespace
