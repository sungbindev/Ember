/*
 * ------------------------------------------------------------------------
 * 名称：skin-shared-test.cpp
 * 说明：电视皮肤共享规则的测试：配置与 skin.json 的互相转换与取值修正、
 *       图片文件名与标识的校验、导入后的默认配置、屏幕与指示灯的像素矩形，
 *       以及图片缩小、多级缩小图、转界面位图格式与适应区域。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-20
 * 备注：纯数据测试，不涉及界面与系统。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <cmath>

#include "shared/skin/skin-config.hpp"
#include "shared/skin/skin-image.hpp"

namespace ember::win32 {
namespace {

nlohmann::json validJson() {
  return nlohmann::json{{"version", 1},
                        {"name", "我的电视"},
                        {"image", "image.jpg"},
                        {"screen", {{"x", 0.1}, {"y", 0.2}, {"width", 0.6}, {"height", 0.45}, {"radius", 0.05},
                                    {"bendX", 0.04}, {"bendY", -0.03}, {"lightStrength", 0.4}, {"lightSpread", 0.1}}},
                        {"led", {{"enabled", true}, {"shape", "square"}, {"x", 0.8}, {"y", 0.9}, {"width", 0.03}, {"height", 0.02}, {"color", "red"}}}};
}

shared::SkinImage solid(int width, int height, std::uint32_t pixel) {
  shared::SkinImage image;
  image.width = width;
  image.height = height;
  image.pixels.assign(static_cast<std::size_t>(width) * static_cast<std::size_t>(height), pixel);
  return image;
}

TEST(SkinConfig, ParsesAValidSkinJson) {
  const auto config = shared::parseSkinConfig(validJson(), "u-1");
  ASSERT_TRUE(config.has_value());
  EXPECT_EQ(config->id, "u-1");
  EXPECT_EQ(config->name, "我的电视");
  EXPECT_EQ(config->image, "image.jpg");
  EXPECT_DOUBLE_EQ(config->screen.width, 0.6);
  EXPECT_DOUBLE_EQ(config->screenRadius, 0.05);
  EXPECT_DOUBLE_EQ(config->screenBendX, 0.04);
  EXPECT_DOUBLE_EQ(config->screenBendY, -0.03);
  EXPECT_DOUBLE_EQ(config->bezelLightStrength, 0.4);
  EXPECT_DOUBLE_EQ(config->bezelLightSpread, 0.1);
  EXPECT_TRUE(config->led.enabled);
  EXPECT_EQ(config->led.shape, shared::SkinLedShape::Square);
  EXPECT_EQ(config->led.color, shared::SkinLedColor::Red);
}

TEST(SkinConfig, RoundTripsThroughJson) {
  const auto config = shared::parseSkinConfig(validJson(), "u-1");
  ASSERT_TRUE(config.has_value());
  const auto again = shared::parseSkinConfig(shared::skinConfigToJson(*config), "u-1");
  ASSERT_TRUE(again.has_value());
  EXPECT_EQ(*again, *config);
}

TEST(SkinConfig, MissingCurvatureAndLightFieldsKeepTheOriginalAppearance) {
  nlohmann::json raw = validJson();
  for (const char* key : {"bendX", "bendY", "lightStrength", "lightSpread"}) raw["screen"].erase(key);
  const auto config = shared::parseSkinConfig(raw, "u-1");
  ASSERT_TRUE(config.has_value());
  EXPECT_DOUBLE_EQ(config->screenBendX, 0.0);
  EXPECT_DOUBLE_EQ(config->screenBendY, 0.0);
  EXPECT_DOUBLE_EQ(config->bezelLightStrength, 0.0);
}

TEST(SkinConfig, RejectsBrokenStructure) {
  EXPECT_FALSE(shared::parseSkinConfig(nlohmann::json::array(), "u-1").has_value());
  EXPECT_FALSE(shared::parseSkinConfig(validJson(), "Bad Id").has_value());
  nlohmann::json noScreen = validJson();
  noScreen.erase("screen");
  EXPECT_FALSE(shared::parseSkinConfig(noScreen, "u-1").has_value());
  nlohmann::json badImage = validJson();
  badImage["image"] = "../evil.png";
  EXPECT_FALSE(shared::parseSkinConfig(badImage, "u-1").has_value());
  nlohmann::json emptyName = validJson();
  emptyName["name"] = "   ";
  EXPECT_FALSE(shared::parseSkinConfig(emptyName, "u-1").has_value());
}

TEST(SkinConfig, ClampsOutOfRangeValues) {
  nlohmann::json raw = validJson();
  raw["screen"] = {{"x", 0.9}, {"y", -1}, {"width", 0.5}, {"height", 5}, {"radius", 3},
                   {"bendX", 2}, {"bendY", -2}, {"lightStrength", 4}, {"lightSpread", 3}};
  raw["led"]["width"] = 9;
  const auto config = shared::parseSkinConfig(raw, "u-1");
  ASSERT_TRUE(config.has_value());
  EXPECT_LE(config->screen.right(), 1.0 + 1e-9);
  EXPECT_GE(config->screen.y, 0.0);
  EXPECT_LE(config->screen.bottom(), 1.0 + 1e-9);
  EXPECT_DOUBLE_EQ(config->screenRadius, 0.5);
  EXPECT_DOUBLE_EQ(config->screenBendX, 0.0) << "图片右边没有向外凸的空间";
  EXPECT_DOUBLE_EQ(config->screenBendY, -shared::kSkinMaxScreenBend);
  EXPECT_DOUBLE_EQ(config->bezelLightStrength, 1.0);
  EXPECT_DOUBLE_EQ(config->bezelLightSpread, shared::kSkinMaxBezelLightSpread);
  EXPECT_DOUBLE_EQ(config->led.width, shared::kSkinMaxLedExtent);
}

TEST(SkinConfig, ACircleLedAlwaysHasEqualWidthAndHeight) {
  shared::SkinConfig config = shared::defaultSkinConfig("u-1", "x", "image.png", 1600, 1200);
  config.led.shape = shared::SkinLedShape::Circle;
  config.led.width = 0.02;
  config.led.height = 0.05;
  shared::sanitizeSkinConfig(config);
  EXPECT_DOUBLE_EQ(config.led.width, config.led.height);
  EXPECT_DOUBLE_EQ(config.led.width, 0.05);
}

TEST(SkinConfig, NameIsTrimmedAndLimitedWithoutSplittingACharacter) {
  shared::SkinConfig config = shared::defaultSkinConfig("u-1", "  电视  ", "image.png", 1600, 1200);
  EXPECT_EQ(config.name, "电视");
  config.name = std::string(70, 'a') + "电视";
  shared::sanitizeSkinConfig(config);
  EXPECT_EQ(config.name.size(), shared::kSkinMaxNameLength);
  config.name = std::string(shared::kSkinMaxNameLength - 1, 'a') + "电";
  shared::sanitizeSkinConfig(config);
  EXPECT_EQ(config.name, std::string(shared::kSkinMaxNameLength - 1, 'a'));
}

TEST(SkinConfig, ValidatesIdsAndImageNames) {
  EXPECT_TRUE(shared::isSkinId("trinitron"));
  EXPECT_TRUE(shared::isSkinId("u-1a2b"));
  EXPECT_FALSE(shared::isSkinId(""));
  EXPECT_FALSE(shared::isSkinId("Upper"));
  EXPECT_FALSE(shared::isSkinId("a/b"));
  EXPECT_FALSE(shared::isSkinId(std::string(49, 'a')));
  EXPECT_TRUE(shared::isSkinImageName("image.PNG"));
  EXPECT_TRUE(shared::isSkinImageName("照片.jpeg"));
  EXPECT_FALSE(shared::isSkinImageName("a.webp"));
  EXPECT_FALSE(shared::isSkinImageName("dir/a.png"));
  EXPECT_FALSE(shared::isSkinImageName("dir\\a.png"));
  EXPECT_FALSE(shared::isSkinImageName(".png"));
  EXPECT_FALSE(shared::isSkinImageName("noextension"));
}

TEST(SkinConfig, ValidatesPackageNames) {
  EXPECT_TRUE(shared::isSkinPackageName("朋友的电视.emberskin"));
  EXPECT_TRUE(shared::isSkinPackageName("a.EMBERSKIN"));
  EXPECT_FALSE(shared::isSkinPackageName(".emberskin")) << "扩展名前至少有一个字符";
  EXPECT_FALSE(shared::isSkinPackageName("a.zip"));
  EXPECT_FALSE(shared::isSkinPackageName("a.png"));
  EXPECT_FALSE(shared::isSkinPackageName("dir/a.emberskin"));
  EXPECT_FALSE(shared::isSkinPackageName("dir\\a.emberskin"));
  EXPECT_FALSE(shared::isSkinPackageName(""));
}

TEST(ScreenLayout, NominalSizesUseTheRequestedRatioAndFrameHeight) {
  // 8:7 的像素比，240 行 3 倍的画面是 720 高，四周各加 1.5% 的玻璃边（11 像素）是 742 高
  const shared::ScreenSize plain = shared::nominalScreenSize(shared::ScreenAspect::Ratio8x7, 0, 3);
  EXPECT_EQ(plain.height, 742);
  const shared::ScreenSize byRatio = shared::nominalScreenSizeForRatio(400.0 / 300.0, 0, 3);
  EXPECT_EQ(byRatio.height, 720);
  EXPECT_EQ(byRatio.width, 960);
  // 显示全部 240 行关闭时帧高度是 224
  EXPECT_EQ(shared::nominalScreenSizeForRatio(1.0, 8, 2).height, 448);
  // 不带玻璃边的画面大小与按画面比例算的结果一致
  const shared::ScreenSize viaRatio = shared::nominalScreenSizeForRatio(shared::nominalScreenRatio(shared::ScreenAspect::Ratio8x7, 0), 0, 3);
  EXPECT_EQ(viaRatio.height, 720);
  EXPECT_GT(plain.width, viaRatio.width);
}

TEST(SkinConfig, PresetSizesScaleThePictureAndAddTheSkinAroundIt) {
  shared::SkinConfig config = shared::defaultSkinConfig("built-in", "电视", "image.png", 1600, 1280);
  config.screen = shared::SkinRect{0.12, 0.08125, 0.76, 0.7125};
  config.screenRadius = 0.05263;
  for (const int crop : {0, shared::kCroppedLines}) {
    for (int multiple = 1; multiple <= 5; ++multiple) {
      const shared::ScreenSize box = shared::nominalSkinSize(config, 1600, 1280, crop, multiple);
      const shared::ScreenRect picture = shared::skinPicturePixels(config, box.width, box.height);
      const int expectedHeight = (shared::kNominalFrameHeight - crop * 2) * multiple;
      EXPECT_GE(picture.height, expectedHeight) << "裁剪 " << crop << "，倍数 " << multiple;
      EXPECT_LE(picture.height, expectedHeight + 1) << "只允许像素取整误差";
      EXPECT_GT(box.height, picture.height) << "皮肤机壳与边框额外占用窗口空间";
      EXPECT_NEAR(static_cast<double>(box.width) / box.height, 1600.0 / 1280.0, 0.01);
    }
  }
}

TEST(ScreenLayout, TheGlassMarginKeepsEveryNominalBoxAnIntegerMultipleOfThePicture) {
  for (const shared::ScreenAspect aspect : {shared::ScreenAspect::Ratio4x3, shared::ScreenAspect::Ratio8x7}) {
    for (const int crop : {0, shared::kCroppedLines}) {
      for (int multiple = 1; multiple <= 6; ++multiple) {
        const shared::ScreenSize box = shared::nominalScreenSize(aspect, crop, multiple);
        const shared::ScreenSize picture = shared::nominalScreenSizeForRatio(shared::nominalScreenRatio(aspect, crop), crop, multiple);
        const shared::ScreenRect canvas = shared::glassCanvas(box.width, box.height);
        EXPECT_GE(canvas.width, picture.width) << multiple;
        EXPECT_GE(canvas.height, picture.height) << multiple;
        EXPECT_GT(canvas.x, 0) << "四边都留了玻璃边";
        EXPECT_EQ(canvas.x, canvas.y) << "四边的像素数相同";
        EXPECT_EQ(box.width - (canvas.x + canvas.width), canvas.x);
        EXPECT_EQ(box.height - (canvas.y + canvas.height), canvas.y);
        EXPECT_NEAR(static_cast<double>(box.width) / box.height, shared::nominalBoxRatio(aspect, crop), 0.01);
        const shared::ScreenRect rect = shared::computeScreenRect(canvas.width, canvas.height, 256, 240 - 2 * crop, aspect, shared::ScreenScaling::Integer);
        EXPECT_EQ(rect.height, picture.height) << "按名义大小开窗口时画面刚好是整数倍";
        EXPECT_EQ(rect.width, picture.width);
        EXPECT_LE(canvas.x + canvas.width, box.width);
        EXPECT_LE(canvas.y + canvas.height, box.height);
      }
    }
  }
}

TEST(SkinConfig, ThePicturePixelsAreInsideTheScreenWithTheSameInsetOnAllFourSides) {
  shared::SkinConfig config = shared::defaultSkinConfig("u-1", "x", "image.png", 1600, 1280);
  config.screenRadius = 0.04;
  const shared::ScreenRect screen = shared::skinScreenPixels(config, 1600, 1280);
  const shared::ScreenRect picture = shared::skinPicturePixels(config, 1600, 1280);
  const int left = picture.x - screen.x;
  const int top = picture.y - screen.y;
  const int right = screen.x + screen.width - (picture.x + picture.width);
  const int bottom = screen.y + screen.height - (picture.y + picture.height);
  EXPECT_GT(left, 0);
  EXPECT_EQ(left, top);
  EXPECT_EQ(left, right);
  EXPECT_EQ(left, bottom);
}

TEST(SkinConfig, ARoundedGlassCornerNeverTouchesThePicture) {
  shared::SkinConfig square = shared::defaultSkinConfig("u-1", "x", "image.png", 1600, 1280);
  square.screenRadius = 0;
  shared::SkinConfig round = square;
  round.screenRadius = 0.3;
  const shared::ScreenRect flatScreen = shared::skinScreenPixels(square, 1600, 1280);
  const shared::ScreenRect flat = shared::skinPicturePixels(square, 1600, 1280);
  const shared::ScreenRect curved = shared::skinPicturePixels(round, 1600, 1280);
  EXPECT_GT(curved.x, flat.x) << "圆角越大玻璃边越厚";
  EXPECT_LT(curved.width, flat.width);
  // 没有圆角时只留一圈细边：屏幕短边的 1.5%
  EXPECT_NEAR(flat.x - flatScreen.x, shared::kGlassMargin * std::min(flatScreen.width, flatScreen.height), 1);
}

TEST(SkinConfig, CurvedEdgesMoveTheirMidpointsAndThePictureBounds) {
  shared::SkinConfig config = shared::defaultSkinConfig("u-1", "x", "image.png", 1600, 1280);
  config.screen = shared::SkinRect{0.2, 0.2, 0.5, 0.5};
  config.screenRadius = 0;
  config.screenBendX = 0.1;
  config.screenBendY = -0.08;
  const double centerX = 0.45 * 1600;
  const double centerY = 0.45 * 1280;
  const double top = 0.2 * 1280;
  const double left = 0.2 * 1600;
  EXPECT_LT(shared::skinScreenSignedDistance(config, 1600, 1280, centerX, top + 0.08 * 0.5 * 1280 + 1), 0);
  EXPECT_GT(shared::skinScreenSignedDistance(config, 1600, 1280, centerX, top + 0.08 * 0.5 * 1280 - 1), 0);
  EXPECT_LT(shared::skinScreenSignedDistance(config, 1600, 1280, left - 0.1 * 0.5 * 1600 + 1, centerY), 0);
  EXPECT_GT(shared::skinScreenSignedDistance(config, 1600, 1280, left - 0.1 * 0.5 * 1600 - 1, centerY), 0);
  const shared::ScreenRect screen = shared::skinScreenPixels(config, 1600, 1280);
  const shared::ScreenRect picture = shared::skinPicturePixels(config, 1600, 1280);
  EXPECT_LT(picture.x, screen.x) << "向左凸出的画面外接矩形也更靠左";
  EXPECT_GT(picture.y, screen.y) << "上边向内凹，画面外接矩形向下移";
}

TEST(SkinConfig, PictureTextureCoordinatesFollowTheCurvedScreen) {
  shared::SkinConfig config = shared::defaultSkinConfig("u-1", "x", "image.png", 1600, 1280);
  config.screen = shared::SkinRect{0.2, 0.2, 0.5, 0.5};
  config.screenRadius = 0;
  const double inset = shared::skinGlassInsetPixels(config, 1600, 1280);
  const double left = 0.2 * 1600 + inset;
  const double top = 0.2 * 1280 + inset;
  const auto flat = shared::skinPictureTextureUv(config, 1600, 1280, left, top);
  EXPECT_NEAR(flat.u, 0.0, 1e-9);
  EXPECT_NEAR(flat.v, 0.0, 1e-9);
  config.screenBendX = 0.1;
  config.screenBendY = -0.08;
  const double centerX = 0.45 * 1600;
  const double centerY = 0.45 * 1280;
  const auto center = shared::skinPictureTextureUv(config, 1600, 1280, centerX, centerY);
  EXPECT_NEAR(center.u, 0.5, 1e-9);
  EXPECT_NEAR(center.v, 0.5, 1e-9);
  const auto topEdge = shared::skinPictureTextureUv(config, 1600, 1280, centerX, top + 0.08 * 0.5 * 1280);
  EXPECT_NEAR(topEdge.u, 0.5, 1e-9);
  EXPECT_NEAR(topEdge.v, 0.0, 1e-9);
  const auto leftEdge = shared::skinPictureTextureUv(config, 1600, 1280, left - 0.1 * 0.5 * 1600, centerY);
  EXPECT_NEAR(leftEdge.u, 0.0, 1e-9);
  EXPECT_NEAR(leftEdge.v, 0.5, 1e-9);
  const double innerHalfWidth = 0.5 * 1600 / 2.0 - inset;
  const double innerHalfHeight = 0.5 * 1280 / 2.0 - inset;
  const auto horizontal = shared::skinPictureTextureUv(config, 1600, 1280, centerX + 100, centerY);
  EXPECT_NEAR(horizontal.u, 0.5 + 100 / (2.0 * innerHalfWidth * (1.0 + 0.1 * 0.5 * 1600 / innerHalfWidth)), 1e-9);
  const auto vertical = shared::skinPictureTextureUv(config, 1600, 1280, centerX, centerY + 80);
  EXPECT_NEAR(vertical.v, 0.5 + 80 / (2.0 * innerHalfHeight * (1.0 - 0.08 * 0.5 * 1280 / innerHalfHeight)), 1e-9);
}

TEST(SkinConfig, DefaultScreenIsCenteredAndFourByThreeInPixels) {
  const shared::SkinConfig config = shared::defaultSkinConfig("u-1", "x", "image.png", 1600, 1280);
  const double pixelWidth = config.screen.width * 1600;
  const double pixelHeight = config.screen.height * 1280;
  EXPECT_NEAR(pixelWidth / pixelHeight, 4.0 / 3.0, 1e-6);
  EXPECT_NEAR(config.screen.x + config.screen.width / 2, 0.5, 1e-9);
  EXPECT_NEAR(config.screen.y + config.screen.height / 2, 0.5, 1e-9);
  EXPECT_DOUBLE_EQ(config.bezelLightStrength, 0.35);
  EXPECT_FALSE(config.led.enabled);
}

TEST(SkinConfig, DefaultScreenShrinksWhenTheImageIsVeryWide) {
  // 很扁的图：宽度取六成时高度会超过七成，要缩小
  const shared::SkinConfig config = shared::defaultSkinConfig("u-1", "x", "image.png", 1000, 300);
  EXPECT_LE(config.screen.height, 0.7 + 1e-9);
  EXPECT_NEAR(config.screen.width * 1000 / (config.screen.height * 300), 4.0 / 3.0, 1e-6);
}

TEST(SkinConfig, DefaultLedSitsBelowTheScreenAndInsideTheImage) {
  const shared::SkinConfig config = shared::defaultSkinConfig("u-1", "x", "image.png", 1600, 1280);
  const shared::SkinLed led = shared::defaultSkinLed(config, 1600, 1280);
  EXPECT_TRUE(led.enabled);
  EXPECT_EQ(led.shape, shared::SkinLedShape::Circle);
  EXPECT_GT(led.centerY, config.screen.bottom());
  EXPECT_LE(led.centerY, 1.0);
  EXPECT_GE(led.centerX, 0.0);
}

TEST(SkinConfig, ScreenPixelsRoundTheEdgesAndLedPixelsDoNot) {
  shared::SkinConfig config = shared::defaultSkinConfig("u-1", "x", "image.png", 1600, 1280);
  config.screen = shared::SkinRect{0.25, 0.1, 0.5, 0.5};
  const shared::ScreenRect screen = shared::skinScreenPixels(config, 801, 401);
  EXPECT_EQ(screen.x, 200);
  EXPECT_EQ(screen.y, 40);
  EXPECT_EQ(screen.width, 401);
  EXPECT_EQ(screen.height, 201);
  config.screenRadius = 0.1;
  EXPECT_DOUBLE_EQ(shared::skinScreenRadiusPixels(config, 801, 401), 0.1 * 201);
  shared::SkinLed led;
  led.centerX = 0.5;
  led.centerY = 0.5;
  led.width = 0.1;
  led.height = 0.05;
  const shared::SkinPixelRect rect = shared::skinLedPixels(led, 1000, 500);
  EXPECT_DOUBLE_EQ(rect.width, 100);
  EXPECT_DOUBLE_EQ(rect.height, 50);
  EXPECT_DOUBLE_EQ(rect.x, 450);
  EXPECT_DOUBLE_EQ(rect.y, 225);
}

TEST(SkinConfig, ThePictureIsInsetInsideTheTubeGlassWithTheSamePixelsOnAllSides) {
  shared::SkinConfig config = shared::defaultSkinConfig("u-1", "x", "image.png", 1600, 1200);
  config.screen = shared::SkinRect{0.2, 0.1, 0.6, 0.6};
  const shared::ScreenRect tube = shared::skinScreenPixels(config, 1000, 1000);
  const shared::ScreenRect picture = shared::skinPicturePixels(config, 1000, 1000);
  ASSERT_EQ(tube.width, 600);
  EXPECT_EQ(picture.x - tube.x, 9) << "圆角很小时四边各留屏幕短边的 1.5%";
  EXPECT_EQ(picture.y - tube.y, 9);
  EXPECT_EQ(picture.width, 582);
  EXPECT_EQ(picture.height, 582);
  EXPECT_EQ((tube.x + tube.width) - (picture.x + picture.width), 9);
  EXPECT_EQ((tube.y + tube.height) - (picture.y + picture.height), 9);
  // 屏幕区域小到缩进后没有画面时，画面就是屏幕区域本身
  shared::SkinConfig tiny = config;
  tiny.screen = shared::SkinRect{0.1, 0.1, 0.05, 0.05};
  const shared::ScreenRect tinyTube = shared::skinScreenPixels(tiny, 10, 10);
  EXPECT_EQ(shared::skinPicturePixels(tiny, 10, 10).width, tinyTube.width);
}

TEST(SkinConfig, ALargeScreenRadiusInsetsThePictureUntilItsCornersAreInsideTheRoundCorners) {
  shared::SkinConfig config = shared::defaultSkinConfig("u-1", "x", "image.png", 1600, 1200);
  config.screen = shared::SkinRect{0.2, 0.1, 0.6, 0.6};
  for (const double radius : {0.0, 0.04, 0.1, 0.25}) {
    config.screenRadius = radius;
    const shared::ScreenRect tube = shared::skinScreenPixels(config, 1000, 1000);
    const shared::ScreenRect picture = shared::skinPicturePixels(config, 1000, 1000);
    const double r = shared::skinScreenRadiusPixels(config, 1000, 1000);
    // 画面左上角离圆角圆心的距离不能超过半径（圆心在屏幕区域角里各缩进一个半径处）
    const double dx = r - (picture.x - tube.x);
    const double dy = r - (picture.y - tube.y);
    if (dx > 0 && dy > 0) EXPECT_LE(std::sqrt(dx * dx + dy * dy), r + 1.0) << "圆角 " << radius;
    EXPECT_EQ(picture.x - tube.x, picture.y - tube.y) << "四边等宽";
    EXPECT_EQ((tube.x + tube.width) - (picture.x + picture.width), picture.x - tube.x);
  }
}

TEST(SkinConfig, LedOffColorIsADimmedOnColor) {
  for (const shared::SkinLedColor color : shared::kSkinLedColors) {
    const shared::SkinRgb on = shared::skinLedOnColor(color);
    const shared::SkinRgb off = shared::skinLedOffColor(color);
    EXPECT_LT(off.r + off.g + off.b, on.r + on.g + on.b) << shared::skinLedColorName(color);
  }
}

TEST(SkinImage, ScalingAveragesTheCoveredPixels) {
  shared::SkinImage image = solid(2, 2, 0xFF000000u);
  image.pixels[0] = 0xFF0000FFu;  // 红色
  image.pixels[1] = 0xFF000000u;
  image.pixels[2] = 0xFF000000u;
  image.pixels[3] = 0xFF0000FFu;
  const shared::SkinImage scaled = shared::scaleSkinImage(image, 1, 1);
  ASSERT_TRUE(scaled.valid());
  EXPECT_EQ(scaled.width, 1);
  EXPECT_EQ(scaled.pixels[0] & 0xFFu, 128u);
  EXPECT_EQ(scaled.pixels[0] >> 24, 0xFFu);
}

TEST(SkinImage, ScalingNeverEnlarges) {
  const shared::SkinImage image = solid(4, 4, 0xFF123456u);
  const shared::SkinImage same = shared::scaleSkinImage(image, 10, 10);
  EXPECT_EQ(same.width, 4);
  EXPECT_EQ(same.height, 4);
}

TEST(SkinImage, LimitKeepsTheRatioAndTheLongestSide) {
  const shared::SkinImage image = solid(400, 200, 0xFF000000u);
  const shared::SkinImage limited = shared::limitSkinImage(image, 100);
  EXPECT_EQ(limited.width, 100);
  EXPECT_EQ(limited.height, 50);
  EXPECT_EQ(shared::limitSkinImage(image, 1000).width, 400);
}

TEST(SkinImage, MipChainHalvesDownToOnePixel) {
  const auto chain = shared::buildSkinMipChain(solid(5, 3, 0xFF000000u));
  ASSERT_EQ(chain.size(), 3U);
  EXPECT_EQ(chain[0].width, 5);
  EXPECT_EQ(chain[1].width, 2);
  EXPECT_EQ(chain[1].height, 1);
  EXPECT_EQ(chain[2].width, 1);
  EXPECT_EQ(chain[2].height, 1);
  EXPECT_TRUE(shared::buildSkinMipChain(shared::SkinImage{}).empty());
}

TEST(SkinImage, ConvertsToPremultipliedBgraByOrderingChannels) {
  // 内存顺序 R、G、B、A 的 0xAABBGGRR 转成 0xAARRGGBB
  const shared::SkinImage image = solid(1, 1, 0xFF332211u);
  const auto bgra = shared::toPremultipliedBgra(image);
  ASSERT_EQ(bgra.size(), 1U);
  EXPECT_EQ(bgra[0], 0xFF112233u);
}

TEST(SkinImage, FitsTheImageCenteredInsideTheArea) {
  const shared::ScreenRect rect = shared::fitSkinImage(400, 200, 200, 200);
  EXPECT_EQ(rect.width, 200);
  EXPECT_EQ(rect.height, 200);
  EXPECT_EQ(rect.x, 100);
  EXPECT_EQ(rect.y, 0);
  EXPECT_EQ(shared::fitSkinImage(0, 200, 10, 10).width, 0);
  EXPECT_EQ(shared::fitSkinImage(200, 200, 0, 10).width, 0);
}

}  // namespace
}  // namespace ember::win32
