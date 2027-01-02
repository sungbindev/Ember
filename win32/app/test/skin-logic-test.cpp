/*
 * ------------------------------------------------------------------------
 * 名称：skin-logic-test.cpp
 * 说明：电视皮肤逻辑层的测试：点中测试与拖动规则（移动不出图、保持 4:3、
 *       指示灯保持正圆）、滑块换算、保持 4:3 的调整，以及控制器（恢复选用的皮肤、
 *       选用与通知、只有选中的皮肤占着解码后的图片、读不出图片、导入、删除前询问、
 *       各项设置立即保存、内置皮肤也能改但不能删、
 *       拖动结束才保存、改名、预览位图的缩小与缓存）和菜单登记。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-20
 * 备注：存储、解码、文件选择、确认询问与外壳都是假的；
 *       测试用的图片是 200×100（宽高比 2），屏幕区域 4:3 时高度是宽度的 1.5 倍（相对图高）。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <algorithm>
#include <map>

#include "logic/shell/shell-module.hpp"
#include "logic/shell/shell-registry-builder.hpp"
#include "logic/skins/skin-controller.hpp"
#include "logic/skins/skin-module.hpp"
#include "logic/skins/skin-rules.hpp"
#include "support/fakes.hpp"

namespace ember::win32 {
namespace {

constexpr int kImageWidth = 200;
constexpr int kImageHeight = 100;

shared::SkinConfig screenOnly(shared::SkinRect screen) {
  shared::SkinConfig config = shared::defaultSkinConfig("u-1", "x", "image.png", kImageWidth, kImageHeight);
  config.screen = screen;
  return config;
}

// ---- 规则 ----

TEST(SkinRules, HitTestFindsTheScreenCornersAndInside) {
  const shared::SkinConfig config = screenOnly({0.2, 0.2, 0.4, 0.4});
  EXPECT_EQ(logic::hitTestSkin(config, kImageWidth, kImageHeight, 0.4, 0.4, 0.02), (contracts::SkinHit{contracts::SkinTarget::Screen, contracts::SkinGrip::Move}));
  EXPECT_EQ(logic::hitTestSkin(config, kImageWidth, kImageHeight, 0.2, 0.2, 0.02).grip, contracts::SkinGrip::TopLeft);
  EXPECT_EQ(logic::hitTestSkin(config, kImageWidth, kImageHeight, 0.6, 0.2, 0.02).grip, contracts::SkinGrip::TopRight);
  EXPECT_EQ(logic::hitTestSkin(config, kImageWidth, kImageHeight, 0.2, 0.6, 0.02).grip, contracts::SkinGrip::BottomLeft);
  EXPECT_EQ(logic::hitTestSkin(config, kImageWidth, kImageHeight, 0.6, 0.6, 0.02).grip, contracts::SkinGrip::BottomRight);
  EXPECT_EQ(logic::hitTestSkin(config, kImageWidth, kImageHeight, 0.9, 0.9, 0.02).target, contracts::SkinTarget::None);
}

TEST(SkinRules, HitTestFindsTheCurvedEdgeMidpoints) {
  shared::SkinConfig config = screenOnly({0.2, 0.2, 0.4, 0.4});
  config.screenBendX = 0.1;
  config.screenBendY = -0.05;
  EXPECT_EQ(logic::hitTestSkin(config, kImageWidth, kImageHeight, 0.4, 0.22, 0.01).grip, contracts::SkinGrip::TopEdge);
  EXPECT_EQ(logic::hitTestSkin(config, kImageWidth, kImageHeight, 0.4, 0.58, 0.01).grip, contracts::SkinGrip::BottomEdge);
  EXPECT_EQ(logic::hitTestSkin(config, kImageWidth, kImageHeight, 0.16, 0.4, 0.01).grip, contracts::SkinGrip::LeftEdge);
  EXPECT_EQ(logic::hitTestSkin(config, kImageWidth, kImageHeight, 0.64, 0.4, 0.01).grip, contracts::SkinGrip::RightEdge);
}

TEST(SkinRules, DraggingOneEdgeChangesTheSharedBendForItsOppositeEdge) {
  const shared::SkinConfig original = screenOnly({0.2, 0.2, 0.4, 0.4});
  const logic::SkinDragState top{{contracts::SkinTarget::Screen, contracts::SkinGrip::TopEdge}, 0.4, 0.2, original};
  EXPECT_NEAR(logic::dragSkin(top, 0.4, 0.16, kImageWidth, kImageHeight, true).screenBendY, 0.1, 1e-9);
  const logic::SkinDragState right{{contracts::SkinTarget::Screen, contracts::SkinGrip::RightEdge}, 0.6, 0.4, original};
  EXPECT_NEAR(logic::dragSkin(right, 0.56, 0.4, kImageWidth, kImageHeight, true).screenBendX, -0.1, 1e-9);
}

TEST(SkinRules, OnlyTheCurvedScreenInteriorCanBeMoved) {
  shared::SkinConfig config = screenOnly({0.2, 0.2, 0.4, 0.4});
  config.screenBendY = 0.1;
  EXPECT_EQ(logic::hitTestSkin(config, kImageWidth, kImageHeight, 0.4, 0.17, 0.005).grip, contracts::SkinGrip::Move);
  config.screenBendY = -0.1;
  EXPECT_EQ(logic::hitTestSkin(config, kImageWidth, kImageHeight, 0.4, 0.21, 0.005).target, contracts::SkinTarget::None);
}

TEST(SkinRules, HitTestPrefersTheLedOverTheScreenItSitsOn) {
  shared::SkinConfig config = screenOnly({0.2, 0.2, 0.5, 0.5});
  config.led.enabled = true;
  config.led.centerX = 0.4;
  config.led.centerY = 0.4;
  config.led.width = config.led.height = 0.1;
  const contracts::SkinHit center = logic::hitTestSkin(config, kImageWidth, kImageHeight, 0.4, 0.4, 0.02);
  EXPECT_EQ(center.target, contracts::SkinTarget::Led);
  EXPECT_EQ(center.grip, contracts::SkinGrip::Move);
  // 指示灯的矩形在图上是 0.35..0.45 × 0.3..0.5（高度要乘图宽除以图高），右下角可以抓来缩放
  EXPECT_EQ(logic::hitTestSkin(config, kImageWidth, kImageHeight, 0.45, 0.5, 0.02).grip, contracts::SkinGrip::BottomRight);
}

TEST(SkinRules, ATinyLedCanOnlyBeMoved) {
  shared::SkinConfig config = screenOnly({0.2, 0.2, 0.4, 0.4});
  config.led.enabled = true;
  config.led.centerX = 0.8;
  config.led.centerY = 0.8;
  config.led.width = config.led.height = 0.01;
  const contracts::SkinHit hit = logic::hitTestSkin(config, kImageWidth, kImageHeight, 0.805, 0.82, 0.02);
  EXPECT_EQ(hit.target, contracts::SkinTarget::Led);
  EXPECT_EQ(hit.grip, contracts::SkinGrip::Move);
}

TEST(SkinRules, MovingTheScreenKeepsItsSizeAndStaysInsideTheImage) {
  const shared::SkinConfig original = screenOnly({0.1, 0.1, 0.3, 0.3});
  const logic::SkinDragState drag{{contracts::SkinTarget::Screen, contracts::SkinGrip::Move}, 0.2, 0.2, original};
  const shared::SkinConfig moved = logic::dragSkin(drag, 0.3, 0.25, kImageWidth, kImageHeight, true);
  EXPECT_NEAR(moved.screen.x, 0.2, 1e-9);
  EXPECT_NEAR(moved.screen.y, 0.15, 1e-9);
  EXPECT_DOUBLE_EQ(moved.screen.width, 0.3);
  const shared::SkinConfig pushed = logic::dragSkin(drag, 5.0, 5.0, kImageWidth, kImageHeight, true);
  EXPECT_NEAR(pushed.screen.right(), 1.0, 1e-9);
  EXPECT_NEAR(pushed.screen.bottom(), 1.0, 1e-9);
  const shared::SkinConfig pulled = logic::dragSkin(drag, -5.0, -5.0, kImageWidth, kImageHeight, true);
  EXPECT_DOUBLE_EQ(pulled.screen.x, 0.0);
  EXPECT_DOUBLE_EQ(pulled.screen.y, 0.0);
}

TEST(SkinRules, ResizingWithTheRatioLockedKeepsFourByThree) {
  const shared::SkinConfig original = screenOnly({0.1, 0.1, 0.2, 0.3});
  const logic::SkinDragState drag{{contracts::SkinTarget::Screen, contracts::SkinGrip::BottomRight}, 0.3, 0.4, original};
  const shared::SkinConfig locked = logic::dragSkin(drag, 0.5, 0.2, kImageWidth, kImageHeight, true);
  EXPECT_NEAR(locked.screen.width, 0.4, 1e-9);
  EXPECT_NEAR(locked.screen.height, 0.6, 1e-9);
  EXPECT_NEAR(locked.screen.width * kImageWidth / (locked.screen.height * kImageHeight), 4.0 / 3.0, 1e-9);
  EXPECT_DOUBLE_EQ(locked.screen.x, 0.1);
  EXPECT_DOUBLE_EQ(locked.screen.y, 0.1);
  const shared::SkinConfig free = logic::dragSkin(drag, 0.5, 0.2, kImageWidth, kImageHeight, false);
  EXPECT_NEAR(free.screen.width, 0.4, 1e-9);
  EXPECT_NEAR(free.screen.height, 0.1, 1e-9);
}

TEST(SkinRules, ResizingFromTheTopLeftKeepsTheOppositeCornerStill) {
  const shared::SkinConfig original = screenOnly({0.1, 0.1, 0.2, 0.3});
  const logic::SkinDragState drag{{contracts::SkinTarget::Screen, contracts::SkinGrip::TopLeft}, 0.1, 0.1, original};
  const shared::SkinConfig resized = logic::dragSkin(drag, 0.05, 0.05, kImageWidth, kImageHeight, true);
  EXPECT_NEAR(resized.screen.right(), 0.3, 1e-9);
  EXPECT_NEAR(resized.screen.bottom(), 0.4, 1e-9);
}

TEST(SkinRules, ResizingNeverLeavesTheImage) {
  const shared::SkinConfig original = screenOnly({0.1, 0.1, 0.2, 0.3});
  const logic::SkinDragState drag{{contracts::SkinTarget::Screen, contracts::SkinGrip::BottomRight}, 0.3, 0.4, original};
  const shared::SkinConfig huge = logic::dragSkin(drag, 2.0, 2.0, kImageWidth, kImageHeight, true);
  EXPECT_LE(huge.screen.right(), 1.0 + 1e-9);
  EXPECT_LE(huge.screen.bottom(), 1.0 + 1e-9);
  EXPECT_NEAR(huge.screen.width * kImageWidth / (huge.screen.height * kImageHeight), 4.0 / 3.0, 1e-9);
  // 把角拖过对角时不翻转，只缩到最小
  const shared::SkinConfig crossed = logic::dragSkin(drag, 0.0, 0.0, kImageWidth, kImageHeight, false);
  EXPECT_DOUBLE_EQ(crossed.screen.width, shared::kSkinMinScreenExtent);
  EXPECT_DOUBLE_EQ(crossed.screen.height, shared::kSkinMinScreenExtent);
}

TEST(SkinRules, ResizingACircularLedKeepsItRound) {
  shared::SkinConfig original = screenOnly({0.1, 0.1, 0.3, 0.3});
  original.led.enabled = true;
  original.led.shape = shared::SkinLedShape::Circle;
  original.led.centerX = 0.5;
  original.led.centerY = 0.5;
  original.led.width = original.led.height = 0.1;
  const logic::SkinDragState drag{{contracts::SkinTarget::Led, contracts::SkinGrip::BottomRight}, 0.55, 0.6, original};
  const shared::SkinConfig resized = logic::dragSkin(drag, 0.5, 0.56, kImageWidth, kImageHeight, true);
  EXPECT_DOUBLE_EQ(resized.led.width, resized.led.height);
  EXPECT_NEAR(resized.led.width, 0.08, 1e-9);
  // 左上角（0.45, 0.4）不动
  EXPECT_NEAR(resized.led.centerX - resized.led.width / 2, 0.45, 1e-9);
  EXPECT_NEAR(resized.led.centerY - resized.led.height * kImageWidth / kImageHeight / 2, 0.4, 1e-9);
}

TEST(SkinRules, ASquareLedResizesWidthAndHeightIndependently) {
  shared::SkinConfig original = screenOnly({0.1, 0.1, 0.3, 0.3});
  original.led.enabled = true;
  original.led.shape = shared::SkinLedShape::Square;
  original.led.centerX = 0.5;
  original.led.centerY = 0.5;
  original.led.width = original.led.height = 0.1;
  const logic::SkinDragState drag{{contracts::SkinTarget::Led, contracts::SkinGrip::BottomRight}, 0.55, 0.6, original};
  const shared::SkinConfig resized = logic::dragSkin(drag, 0.65, 0.5, kImageWidth, kImageHeight, true);
  // 宽度想拖到 0.2，被限制在最大边长；高度独立，只有 0.05
  EXPECT_NEAR(resized.led.width, shared::kSkinMaxLedExtent, 1e-9);
  EXPECT_NEAR(resized.led.height, 0.05, 1e-9);
}

TEST(SkinRules, MovingTheLedMovesItsCenterAndKeepsItInTheImage) {
  shared::SkinConfig original = screenOnly({0.1, 0.1, 0.3, 0.3});
  original.led.enabled = true;
  original.led.centerX = 0.5;
  original.led.centerY = 0.5;
  const logic::SkinDragState drag{{contracts::SkinTarget::Led, contracts::SkinGrip::Move}, 0.5, 0.5, original};
  const shared::SkinConfig moved = logic::dragSkin(drag, 0.6, 0.45, kImageWidth, kImageHeight, true);
  EXPECT_NEAR(moved.led.centerX, 0.6, 1e-9);
  EXPECT_NEAR(moved.led.centerY, 0.45, 1e-9);
  const shared::SkinConfig away = logic::dragSkin(drag, 9.0, -9.0, kImageWidth, kImageHeight, true);
  EXPECT_DOUBLE_EQ(away.led.centerX, 1.0);
  EXPECT_DOUBLE_EQ(away.led.centerY, 0.0);
}

TEST(SkinRules, LockScreenRatioShrinksTheWidthWhenTheHeightWouldLeaveTheImage) {
  const shared::SkinConfig config = screenOnly({0.1, 0.5, 0.8, 0.1});
  EXPECT_FALSE(logic::isScreenRatioLocked(config, kImageWidth, kImageHeight));
  const shared::SkinConfig locked = logic::lockScreenRatio(config, kImageWidth, kImageHeight);
  EXPECT_TRUE(logic::isScreenRatioLocked(locked, kImageWidth, kImageHeight));
  EXPECT_LE(locked.screen.bottom(), 1.0 + 1e-9);
  EXPECT_NEAR(locked.screen.width, 0.5 / 1.5, 1e-9);
}

TEST(SkinRules, SlidersAndValuesConvertBothWays) {
  for (const int value : {0, 1, 37, 50, 99, 100}) {
    EXPECT_EQ(logic::roundnessToSlider(logic::sliderToRoundness(value)), value);
    EXPECT_EQ(logic::bezelLightStrengthToSlider(logic::sliderToBezelLightStrength(value)), value);
    EXPECT_EQ(logic::bezelLightSpreadToSlider(logic::sliderToBezelLightSpread(value)), value);
    EXPECT_EQ(logic::ledExtentToSlider(logic::sliderToLedExtent(value)), value);
  }
  for (const int value : {-100, -37, 0, 42, 100}) EXPECT_EQ(logic::bendToSlider(logic::sliderToBend(value)), value);
  EXPECT_DOUBLE_EQ(logic::sliderToRoundness(100), logic::kSkinMaxRoundness);
  EXPECT_DOUBLE_EQ(logic::sliderToRoundness(-5), 0.0);
  EXPECT_DOUBLE_EQ(logic::sliderToBend(100), shared::kSkinMaxScreenBend);
  EXPECT_DOUBLE_EQ(logic::sliderToBezelLightStrength(0), 0.0);
  EXPECT_DOUBLE_EQ(logic::sliderToBezelLightSpread(100), shared::kSkinMaxBezelLightSpread);
  EXPECT_DOUBLE_EQ(logic::sliderToLedExtent(0), shared::kSkinMinLedExtent);
  EXPECT_DOUBLE_EQ(logic::sliderToLedExtent(100), logic::kSkinMaxLedSliderExtent);
}

TEST(SkinRules, LedPreviewRectScalesTheHeightByTheImageRatio) {
  shared::SkinLed led;
  led.centerX = 0.5;
  led.centerY = 0.5;
  led.width = led.height = 0.1;
  const contracts::SkinPreviewRect rect = logic::ledPreviewRect(led, kImageWidth, kImageHeight);
  EXPECT_NEAR(rect.x, 0.45, 1e-9);
  EXPECT_NEAR(rect.y, 0.4, 1e-9);
  EXPECT_NEAR(rect.width, 0.1, 1e-9);
  EXPECT_NEAR(rect.height, 0.2, 1e-9);
}

TEST(SkinRules, ColorsPackIntoArgb) {
  EXPECT_EQ(logic::toArgb(shared::SkinRgb{1, 0, 0}, 1.0), 0xFFFF0000u);
  EXPECT_EQ(logic::toArgb(shared::SkinRgb{0, 1, 0}, 0.0), 0x0000FF00u);
}

// ---- 控制器 ----

/** 假的皮肤存储：全部在内存里。 */
class FakeSkinStore final : public contracts::SkinStore {
 public:
  struct Item {
    shared::SkinConfig config;
    bool builtIn{false};
    std::vector<std::uint8_t> image;
    /** 内置皮肤的默认配置，还原时回到它。 */
    shared::SkinConfig original;
    bool modified{false};
  };
  std::vector<Item> items;
  std::string selectedId;
  int saves{0};
  int restores{0};
  std::vector<std::string> removed;
  std::string nextId{"u-new"};
  bool failSave{false};
  std::optional<std::vector<std::uint8_t>> fileBytes;
  std::string readError{"读不出这个图片文件"};
  std::optional<std::vector<std::uint8_t>> packageBytes;
  std::string packageReadError{"读不出这个皮肤包文件"};
  std::vector<std::pair<std::string, std::vector<std::uint8_t>>> writtenPackages;
  bool failWrite{false};

  void addSkin(const std::string& id, const std::string& name, bool builtIn = false) {
    const shared::SkinConfig config = shared::defaultSkinConfig(id, name, "image.png", kImageWidth, kImageHeight);
    items.push_back({config, builtIn, {1, 2, 3}, config, false});
  }
  [[nodiscard]] shared::SkinConfig& config(const std::string& id) {
    return std::find_if(items.begin(), items.end(), [&id](const Item& item) { return item.config.id == id; })->config;
  }

  [[nodiscard]] std::vector<shared::SkinConfig> list() override {
    std::vector<shared::SkinConfig> result;
    for (const Item& item : items) result.push_back(item.config);
    return result;
  }
  [[nodiscard]] bool isBuiltIn(const std::string& id) const override {
    return std::any_of(items.begin(), items.end(), [&id](const Item& item) { return item.builtIn && item.config.id == id; });
  }
  [[nodiscard]] bool isModified(const std::string& id) const override {
    return std::any_of(items.begin(), items.end(), [&id](const Item& item) { return item.builtIn && item.modified && item.config.id == id; });
  }
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> readImage(const std::string& id) override {
    for (const Item& item : items) {
      if (item.config.id == id) return item.image;
    }
    return std::nullopt;
  }
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> readFile(const std::string&, std::string& error) override {
    if (!fileBytes) error = readError;
    return fileBytes;
  }
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> readPackageFile(const std::string&, std::string& error) override {
    if (!packageBytes) error = packageReadError;
    return packageBytes;
  }
  [[nodiscard]] bool writePackageFile(const std::string& path, const std::vector<std::uint8_t>& content, std::string& error) override {
    if (failWrite) {
      error = "磁盘已满";
      return false;
    }
    writtenPackages.emplace_back(path, content);
    return true;
  }
  [[nodiscard]] std::string newId() override { return nextId; }
  [[nodiscard]] bool add(const shared::SkinConfig& config, const std::vector<std::uint8_t>& image, std::string&) override {
    items.push_back({config, false, image, config, false});
    return true;
  }
  [[nodiscard]] bool save(const shared::SkinConfig& config, std::string& error) override {
    if (failSave) {
      error = "磁盘已满";
      return false;
    }
    ++saves;
    this->config(config.id) = config;
    for (Item& item : items) {
      if (item.config.id == config.id) item.modified = true;
    }
    return true;
  }
  [[nodiscard]] bool restore(const std::string& id, std::string&) override {
    ++restores;
    for (Item& item : items) {
      if (item.config.id != id) continue;
      item.config = item.original;
      item.modified = false;
    }
    return true;
  }
  [[nodiscard]] bool remove(const std::string& id, std::string&) override {
    removed.push_back(id);
    items.erase(std::remove_if(items.begin(), items.end(), [&id](const Item& item) { return item.config.id == id; }), items.end());
    return true;
  }
  [[nodiscard]] std::string selected() override { return selectedId; }
  void select(const std::string& id) override { selectedId = id; }
};

/** 假的图片解码：任何非空内容都解成 200×100。 */
class FakeDecoder final : public contracts::ImageDecoder {
 public:
  int calls{0};
  bool fail{false};

  [[nodiscard]] bool decode(const std::uint8_t*, std::size_t size, int, shared::SkinImage& image, std::string& error) override {
    ++calls;
    if (fail || size == 0) {
      error = "无法读取这张图片";
      return false;
    }
    image.width = kImageWidth;
    image.height = kImageHeight;
    image.pixels.assign(static_cast<std::size_t>(kImageWidth) * kImageHeight, 0xFF808080u);
    return true;
  }
};

/** 假的皮肤包编解码：打包记下传入的内容，解包返回测试给定的内容。 */
class FakePackageCodec final : public contracts::SkinPackageCodec {
 public:
  std::optional<contracts::SkinPackageContent> content;
  std::string unpackError{"这不是有效的皮肤包，或文件已损坏"};
  bool failPack{false};
  std::vector<shared::SkinConfig> packedConfigs;
  std::vector<std::vector<std::uint8_t>> packedImages;

  [[nodiscard]] std::optional<std::vector<std::uint8_t>> pack(const shared::SkinConfig& config, const std::vector<std::uint8_t>& image, std::string& error) override {
    packedConfigs.push_back(config);
    packedImages.push_back(image);
    if (failPack) {
      error = "无法创建皮肤包";
      return std::nullopt;
    }
    return std::vector<std::uint8_t>{'P', 'K'};
  }
  [[nodiscard]] bool unpack(const std::uint8_t*, std::size_t, contracts::SkinPackageContent& out, std::string& error) override {
    if (!content) {
      error = unpackError;
      return false;
    }
    out = *content;
    return true;
  }
};

struct Scene {
  FakeSkinStore store;
  FakeDecoder decoder;
  FakePackageCodec codec;
  test::FakeFileDialog dialog;
  test::FakeConfirmation confirmation;
  test::FakeShellApi shell;
  std::unique_ptr<logic::SkinController> controller;
  std::function<void()> detach;
  int notified{0};
  std::function<void()> unsubscribe;

  void open() {
    controller = std::make_unique<logic::SkinController>(store, decoder, codec, dialog, confirmation);
    detach = controller->attach(shell);
    unsubscribe = controller->subscribe([this] { ++notified; });
  }
  ~Scene() {
    if (unsubscribe) unsubscribe();
    if (detach) detach();
  }
  [[nodiscard]] const shared::SkinConfig& current() const { return controller->current()->config; }
};

/** 假的正在运行的画面来源。 */
class FakeFrames final : public contracts::SkinFrameSource {
 public:
  std::shared_ptr<const contracts::SkinPreviewBitmap> frame;
  [[nodiscard]] std::shared_ptr<const contracts::SkinPreviewBitmap> latestFrame() override { return frame; }
};

TEST(SkinController, TheLiveFrameComesFromTheFrameSourceAndIsEmptyWithoutOne) {
  Scene s;
  s.open();
  EXPECT_EQ(s.controller->liveFrame(), nullptr);
  FakeFrames frames;
  s.controller->setFrameSource(frames);
  EXPECT_EQ(s.controller->liveFrame(), nullptr) << "机器没有画面时没有值";
  frames.frame = std::make_shared<contracts::SkinPreviewBitmap>(contracts::SkinPreviewBitmap{2, 1, {0xFF112233u, 0xFF445566u}});
  EXPECT_EQ(s.controller->liveFrame(), frames.frame);
}

TEST(SkinController, TheViewGivesTheCurvatureAndBezelLightValues) {
  Scene s;
  s.store.addSkin("u-a", "甲");
  s.store.selectedId = "u-a";
  s.open();
  s.controller->setScreenBendX(50);
  s.controller->setScreenBendY(-25);
  s.controller->setBezelLightStrength(60);
  s.controller->setBezelLightSpread(40);
  const contracts::SkinManagerView view = s.controller->view();
  EXPECT_DOUBLE_EQ(view.screenBendX, logic::sliderToBend(50));
  EXPECT_DOUBLE_EQ(view.screenBendY, logic::sliderToBend(-25));
  EXPECT_EQ(view.screenBendXSlider, 50);
  EXPECT_EQ(view.screenBendYSlider, -25);
  EXPECT_DOUBLE_EQ(view.bezelLightStrength, 0.6);
  EXPECT_EQ(view.bezelLightSpreadSlider, 40);
}

TEST(SkinController, NoSelectionMeansNoCurrentSkin) {
  Scene s;
  s.store.addSkin("u-a", "甲");
  s.open();
  EXPECT_EQ(s.controller->current(), nullptr);
  const contracts::SkinManagerView view = s.controller->view();
  ASSERT_EQ(view.skins.size(), 2U);
  EXPECT_TRUE(view.skins[0].id.empty());
  EXPECT_TRUE(view.skins[0].selected);
  EXPECT_FALSE(view.hasSkin);
  EXPECT_EQ(s.decoder.calls, 0);
}

TEST(SkinController, RestoresTheRememberedSkinAtStart) {
  Scene s;
  s.store.addSkin("u-a", "甲");
  s.store.selectedId = "u-a";
  s.open();
  ASSERT_NE(s.controller->current(), nullptr);
  EXPECT_EQ(s.current().id, "u-a");
  EXPECT_EQ(s.controller->current()->image->width, kImageWidth);
  EXPECT_EQ(s.decoder.calls, 1);
}

TEST(SkinController, ARememberedSkinThatNoLongerExistsFallsBackToNone) {
  Scene s;
  s.store.selectedId = "u-gone";
  s.open();
  EXPECT_EQ(s.controller->current(), nullptr);
  EXPECT_TRUE(s.controller->view().skins[0].selected);
}

TEST(SkinController, SelectingRemembersNotifiesAndSwitchesTheCurrentSkin) {
  Scene s;
  s.store.addSkin("u-a", "甲");
  s.open();
  s.controller->selectSkin("u-a");
  EXPECT_EQ(s.store.selectedId, "u-a");
  ASSERT_NE(s.controller->current(), nullptr);
  EXPECT_EQ(s.notified, 1);
  EXPECT_TRUE(s.controller->view().hasSkin);
  s.controller->selectSkin("");
  EXPECT_EQ(s.controller->current(), nullptr);
  EXPECT_EQ(s.store.selectedId, "");
  EXPECT_EQ(s.notified, 2);
  s.controller->selectSkin("u-unknown");
  EXPECT_EQ(s.notified, 2);
}

TEST(SkinController, OnlyTheSelectedSkinKeepsItsDecodedImage) {
  Scene s;
  s.store.addSkin("u-a", "甲");
  s.store.addSkin("u-b", "乙");
  s.open();
  s.controller->selectSkin("u-a");
  s.controller->selectSkin("u-b");
  s.controller->selectSkin("u-a");
  EXPECT_EQ(s.decoder.calls, 3);
  s.controller->selectSkin("u-a");
  EXPECT_EQ(s.decoder.calls, 3);
}

TEST(SkinController, AnUnreadableImageIsReportedAndTreatedAsNoSkin) {
  Scene s;
  s.store.addSkin("u-a", "甲");
  s.open();
  s.decoder.fail = true;
  s.controller->selectSkin("u-a");
  EXPECT_EQ(s.controller->current(), nullptr);
  ASSERT_EQ(s.shell.notices.size(), 1U);
  EXPECT_EQ(s.shell.notices[0].second, contracts::NotificationLevel::Error);
  // 选中了但没有图片：对话框仍显示这个皮肤，预览处是“无法显示”
  const contracts::SkinManagerView view = s.controller->view();
  EXPECT_TRUE(view.hasSkin);
  EXPECT_EQ(view.imageWidth, 0);
}

TEST(SkinController, AddingCreatesTheSkinFromTheChosenImageAndSelectsIt) {
  Scene s;
  s.open();
  s.dialog.results = {std::string("C:\\图片\\我的 电视.JPG")};
  s.store.fileBytes = std::vector<std::uint8_t>{9, 9, 9};
  s.controller->addSkin();
  ASSERT_EQ(s.store.items.size(), 1U);
  const FakeSkinStore::Item& item = s.store.items[0];
  EXPECT_EQ(item.config.id, "u-new");
  EXPECT_EQ(item.config.name, "我的 电视");
  EXPECT_EQ(item.config.image, "image.jpg");
  EXPECT_EQ(item.image, (std::vector<std::uint8_t>{9, 9, 9}));
  EXPECT_EQ(s.store.selectedId, "u-new");
  ASSERT_NE(s.controller->current(), nullptr);
  EXPECT_EQ(s.current().id, "u-new");
  // 导入时已解码的图片直接沿用，不再解第二次
  EXPECT_EQ(s.decoder.calls, 1);
  EXPECT_FALSE(s.current().led.enabled);
  EXPECT_TRUE(logic::isScreenRatioLocked(s.current(), kImageWidth, kImageHeight));
  ASSERT_EQ(s.dialog.fileCalls.size(), 1U);
  EXPECT_FALSE(s.dialog.fileCalls[0].purpose.empty());
}

TEST(SkinController, CancellingTheAddOrTheImportDoesNothing) {
  Scene s;
  s.open();
  s.controller->addSkin();
  s.controller->importSkin();
  EXPECT_TRUE(s.store.items.empty());
  EXPECT_TRUE(s.shell.notices.empty());
  EXPECT_EQ(s.notified, 0);
}

TEST(SkinController, FailedAddsAreReportedWithoutCreatingASkin) {
  Scene s;
  s.open();
  s.dialog.results = {std::string("C:\\a.png")};
  s.controller->addSkin();
  ASSERT_EQ(s.shell.notices.size(), 1U);
  EXPECT_EQ(s.shell.notices[0].first, "读不出这个图片文件");
  s.store.fileBytes = std::vector<std::uint8_t>{1};
  s.decoder.fail = true;
  s.dialog.results = {std::string("C:\\b.png")};
  s.controller->addSkin();
  ASSERT_EQ(s.shell.notices.size(), 2U);
  EXPECT_TRUE(s.store.items.empty());
}

TEST(SkinController, TheAddWindowListsPicturesAndTheImportWindowListsSkinPackages) {
  Scene s;
  s.open();
  s.controller->addSkin();
  s.controller->importSkin();
  ASSERT_EQ(s.dialog.fileCalls.size(), 2U);
  const auto has = [](const contracts::FileDialogFilter& filter, const char* extension) { return std::find(filter.extensions.begin(), filter.extensions.end(), extension) != filter.extensions.end(); };
  const auto& pictures = s.dialog.fileCalls[0].filters;
  ASSERT_GE(pictures.size(), 1U);
  EXPECT_TRUE(has(pictures[0], "png"));
  EXPECT_FALSE(has(pictures[0], "emberskin"));
  const auto& packages = s.dialog.fileCalls[1].filters;
  ASSERT_GE(packages.size(), 1U);
  EXPECT_EQ(packages[0].extensions, std::vector<std::string>{"emberskin"});
  EXPECT_NE(s.dialog.fileCalls[0].purpose, s.dialog.fileCalls[1].purpose);
}

TEST(SkinController, ImportingAPackageCreatesAnEditableSkinWithANewIdAndSelectsIt) {
  Scene s;
  s.open();
  shared::SkinConfig packed = shared::defaultSkinConfig("package", "朋友的电视", "image.png", kImageWidth, kImageHeight);
  packed.led.enabled = true;
  packed.led.color = shared::SkinLedColor::Blue;
  s.codec.content = contracts::SkinPackageContent{packed, {4, 5, 6}};
  s.store.packageBytes = std::vector<std::uint8_t>{1};
  s.dialog.results = {std::string("C:\\下载\\朋友的电视.EMBERSKIN")};
  s.controller->importSkin();
  ASSERT_EQ(s.store.items.size(), 1U);
  const FakeSkinStore::Item& item = s.store.items[0];
  EXPECT_EQ(item.config.id, "u-new") << "包里的占位标识要换成新的";
  EXPECT_EQ(item.config.name, "朋友的电视");
  EXPECT_TRUE(item.config.led.enabled);
  EXPECT_EQ(item.config.led.color, shared::SkinLedColor::Blue);
  EXPECT_EQ(item.image, (std::vector<std::uint8_t>{4, 5, 6}));
  EXPECT_FALSE(item.builtIn);
  EXPECT_EQ(s.store.selectedId, "u-new");
  ASSERT_NE(s.controller->current(), nullptr);
  EXPECT_EQ(s.decoder.calls, 1);
  EXPECT_TRUE(s.shell.notices.empty());
}

TEST(SkinController, ABadPackageIsReportedWithoutCreatingASkin) {
  Scene s;
  s.open();
  s.dialog.results = {std::string("C:\\a.emberskin")};
  s.controller->importSkin();
  ASSERT_EQ(s.shell.notices.size(), 1U);
  EXPECT_EQ(s.shell.notices[0].first, "读不出这个皮肤包文件");
  s.store.packageBytes = std::vector<std::uint8_t>{1};
  s.dialog.results = {std::string("C:\\b.emberskin")};
  s.controller->importSkin();
  ASSERT_EQ(s.shell.notices.size(), 2U);
  EXPECT_EQ(s.shell.notices[1].first, "这不是有效的皮肤包，或文件已损坏");
  s.codec.content = contracts::SkinPackageContent{shared::defaultSkinConfig("package", "x", "image.png", kImageWidth, kImageHeight), {7}};
  s.decoder.fail = true;
  s.dialog.results = {std::string("C:\\c.emberskin")};
  s.controller->importSkin();
  ASSERT_EQ(s.shell.notices.size(), 3U) << "包里的图片解不出来也要说明";
  EXPECT_TRUE(s.store.items.empty());
}

TEST(SkinController, ExportingWritesAPackageNamedAfterTheSkinAndTellsTheUser) {
  Scene s;
  s.store.addSkin("u-a", "甲/乙");
  s.store.selectedId = "u-a";
  s.open();
  s.dialog.results = {std::string("D:\\分享\\甲_乙.emberskin")};
  s.controller->exportSelected();
  ASSERT_EQ(s.dialog.saveCalls.size(), 1U);
  ASSERT_TRUE(s.dialog.saveCalls[0].defaultFileName.has_value());
  EXPECT_EQ(*s.dialog.saveCalls[0].defaultFileName, "甲_乙.emberskin") << "文件名里不允许的字符换成下划线";
  EXPECT_EQ(s.dialog.saveCalls[0].filters[0].extensions, std::vector<std::string>{"emberskin"});
  ASSERT_EQ(s.codec.packedConfigs.size(), 1U);
  EXPECT_EQ(s.codec.packedConfigs[0].name, "甲/乙");
  EXPECT_EQ(s.codec.packedImages[0], (std::vector<std::uint8_t>{1, 2, 3}));
  ASSERT_EQ(s.store.writtenPackages.size(), 1U);
  EXPECT_EQ(s.store.writtenPackages[0].first, "D:\\分享\\甲_乙.emberskin");
  EXPECT_EQ(s.store.writtenPackages[0].second, (std::vector<std::uint8_t>{'P', 'K'}));
  ASSERT_EQ(s.shell.notices.size(), 1U);
  EXPECT_EQ(s.shell.notices[0].second, contracts::NotificationLevel::Success);
  EXPECT_NE(s.shell.notices[0].first.find("甲/乙"), std::string::npos);
}

TEST(SkinController, ABuiltInSkinCanBeExportedToo) {
  Scene s;
  s.store.addSkin("trinitron", "内置", true);
  s.store.selectedId = "trinitron";
  s.open();
  s.dialog.results = {std::string("D:\\a.emberskin")};
  s.controller->exportSelected();
  EXPECT_EQ(s.store.writtenPackages.size(), 1U);
}

TEST(SkinController, ExportingDoesNothingWithoutASkinOrWhenTheWindowIsCancelled) {
  Scene s;
  s.store.addSkin("u-a", "甲");
  s.open();
  s.controller->exportSelected();
  EXPECT_TRUE(s.dialog.saveCalls.empty()) << "选的是“无”时不弹窗口";
  s.controller->selectSkin("u-a");
  s.controller->exportSelected();
  EXPECT_EQ(s.dialog.saveCalls.size(), 1U);
  EXPECT_TRUE(s.store.writtenPackages.empty());
  EXPECT_TRUE(s.shell.notices.empty());
}

TEST(SkinController, FailedExportsAreReported) {
  Scene s;
  s.store.addSkin("u-a", "甲");
  s.store.selectedId = "u-a";
  s.open();
  s.store.failWrite = true;
  s.dialog.results = {std::string("D:\\a.emberskin")};
  s.controller->exportSelected();
  ASSERT_EQ(s.shell.notices.size(), 1U);
  EXPECT_EQ(s.shell.notices[0].first, "磁盘已满");
  EXPECT_EQ(s.shell.notices[0].second, contracts::NotificationLevel::Error);
  s.store.failWrite = false;
  s.codec.failPack = true;
  s.dialog.results = {std::string("D:\\b.emberskin")};
  s.controller->exportSelected();
  ASSERT_EQ(s.shell.notices.size(), 2U);
  EXPECT_EQ(s.shell.notices[1].first, "无法创建皮肤包");
  EXPECT_TRUE(s.store.writtenPackages.empty());
}

TEST(SkinController, RemovingAsksFirstAndFallsBackToNone) {
  Scene s;
  s.store.addSkin("u-a", "甲");
  s.store.selectedId = "u-a";
  s.open();
  s.confirmation.answer = false;
  s.controller->removeSelected();
  ASSERT_EQ(s.confirmation.asked.size(), 1U);
  EXPECT_NE(s.confirmation.asked[0].find("甲"), std::string::npos);
  EXPECT_TRUE(s.store.removed.empty());
  s.confirmation.answer = true;
  s.controller->removeSelected();
  EXPECT_EQ(s.store.removed, std::vector<std::string>{"u-a"});
  EXPECT_EQ(s.controller->current(), nullptr);
  EXPECT_EQ(s.store.selectedId, "");
  EXPECT_EQ(s.controller->view().skins.size(), 1U);
}

TEST(SkinController, ABuiltInSkinCannotBeRemoved) {
  Scene s;
  s.store.addSkin("trinitron", "内置", true);
  s.store.selectedId = "trinitron";
  s.open();
  s.controller->removeSelected();
  EXPECT_TRUE(s.confirmation.asked.empty());
  EXPECT_TRUE(s.store.removed.empty());
}

TEST(SkinController, EachSettingIsSavedAtOnceAndAppliedToTheCurrentSkin) {
  Scene s;
  s.store.addSkin("u-a", "甲");
  s.store.selectedId = "u-a";
  s.open();
  s.controller->setScreenRoundness(100);
  EXPECT_DOUBLE_EQ(s.current().screenRadius, logic::kSkinMaxRoundness);
  EXPECT_EQ(s.store.saves, 1);
  EXPECT_DOUBLE_EQ(s.store.config("u-a").screenRadius, logic::kSkinMaxRoundness);
  EXPECT_EQ(s.notified, 1);

  s.controller->setScreenBendX(50);
  s.controller->setScreenBendY(-50);
  s.controller->setBezelLightStrength(40);
  s.controller->setBezelLightSpread(60);
  EXPECT_DOUBLE_EQ(s.store.config("u-a").screenBendX, logic::sliderToBend(50));
  EXPECT_DOUBLE_EQ(s.store.config("u-a").screenBendY, logic::sliderToBend(-50));
  EXPECT_DOUBLE_EQ(s.store.config("u-a").bezelLightStrength, 0.4);
  EXPECT_DOUBLE_EQ(s.store.config("u-a").bezelLightSpread, logic::sliderToBezelLightSpread(60));

  s.controller->setLedEnabled(true);
  EXPECT_TRUE(s.current().led.enabled);
  EXPECT_GT(s.current().led.centerY, s.current().screen.bottom());
  const shared::SkinLed placed = s.current().led;
  s.controller->setLedEnabled(false);
  s.controller->setLedEnabled(true);
  EXPECT_EQ(s.current().led, placed) << "再次启用时保留调过的位置";

  s.controller->setLedShape(shared::SkinLedShape::Square);
  EXPECT_EQ(s.current().led.shape, shared::SkinLedShape::Square);
  s.controller->setLedSize(100);
  EXPECT_DOUBLE_EQ(s.current().led.width, logic::kSkinMaxLedSliderExtent);
  s.controller->setLedColor(shared::SkinLedColor::Blue);
  EXPECT_EQ(s.current().led.color, shared::SkinLedColor::Blue);
  EXPECT_EQ(s.store.config("u-a").led.color, shared::SkinLedColor::Blue);
  EXPECT_EQ(s.controller->view().ledOnColor, logic::toArgb(shared::skinLedOnColor(shared::SkinLedColor::Blue), 1.0));
}

TEST(SkinController, ACircleLedStaysRoundWhenItsSizeChanges) {
  Scene s;
  s.store.addSkin("u-a", "甲");
  s.store.selectedId = "u-a";
  s.open();
  s.controller->setLedEnabled(true);
  s.controller->setLedSize(50);
  EXPECT_DOUBLE_EQ(s.current().led.width, s.current().led.height);
}

TEST(SkinController, ASaveFailureIsReportedButTheChangeStaysOnScreen) {
  Scene s;
  s.store.addSkin("u-a", "甲");
  s.store.selectedId = "u-a";
  s.open();
  s.store.failSave = true;
  s.controller->setScreenRoundness(50);
  ASSERT_EQ(s.shell.notices.size(), 1U);
  EXPECT_EQ(s.shell.notices[0].first, "磁盘已满");
  EXPECT_DOUBLE_EQ(s.current().screenRadius, logic::sliderToRoundness(50));
}

TEST(SkinController, ABuiltInSkinCanBeChangedAndSavedButNotRenamedOrRemoved) {
  Scene s;
  s.store.addSkin("trinitron", "内置", true);
  s.store.selectedId = "trinitron";
  s.open();
  const shared::SkinConfig before = s.current();
  s.controller->setScreenRoundness(80);
  EXPECT_DOUBLE_EQ(s.current().screenRadius, logic::sliderToRoundness(80));
  s.controller->setLedEnabled(true);
  EXPECT_TRUE(s.current().led.enabled);
  s.controller->rename("别名");
  EXPECT_EQ(s.current().name, "内置") << "内置皮肤的名称不能改";
  EXPECT_EQ(s.store.saves, 2);
  EXPECT_TRUE(s.controller->view().builtIn);
  s.controller->beginDrag({contracts::SkinTarget::Screen, contracts::SkinGrip::Move}, 0.5, 0.5);
  s.controller->dragTo(0.6, 0.55);
  s.controller->endDrag();
  EXPECT_NE(s.current().screen.x, before.screen.x) << "拖动能改内置皮肤的屏幕区域";
  EXPECT_EQ(s.store.saves, 3);
}

TEST(SkinController, RestoringABuiltInSkinAsksFirstThenGoesBackToTheDefaultAndStaysSelected) {
  Scene s;
  s.store.addSkin("trinitron", "内置", true);
  s.store.selectedId = "trinitron";
  s.open();
  const shared::SkinConfig before = s.current();
  EXPECT_FALSE(s.controller->view().modified) << "没改过时没有可还原的";
  s.controller->setScreenRoundness(80);
  EXPECT_TRUE(s.controller->view().modified);
  s.confirmation.answer = false;
  s.controller->restoreSelected();
  ASSERT_EQ(s.confirmation.asked.size(), 1U);
  EXPECT_NE(s.confirmation.asked[0].find("内置"), std::string::npos);
  EXPECT_EQ(s.store.restores, 0) << "不同意就什么都不做";
  EXPECT_TRUE(s.controller->view().modified);
  s.confirmation.answer = true;
  s.notified = 0;
  s.controller->restoreSelected();
  EXPECT_EQ(s.store.restores, 1);
  EXPECT_EQ(s.current(), before);
  EXPECT_FALSE(s.controller->view().modified);
  EXPECT_EQ(s.store.selectedId, "trinitron");
  EXPECT_GT(s.notified, 0) << "还原后通知主窗口按默认设置重画";
}

TEST(SkinController, OnlyABuiltInSkinCanBeRestored) {
  Scene s;
  s.store.addSkin("u-a", "甲");
  s.store.selectedId = "u-a";
  s.open();
  s.controller->setScreenRoundness(80);
  s.controller->restoreSelected();
  EXPECT_TRUE(s.confirmation.asked.empty());
  EXPECT_EQ(s.store.restores, 0);
  EXPECT_FALSE(s.controller->view().modified);
}

TEST(SkinController, DraggingUpdatesTheScreenAtOnceButSavesOnlyWhenItEnds) {
  Scene s;
  s.store.addSkin("u-a", "甲");
  s.store.selectedId = "u-a";
  s.open();
  const double x = s.current().screen.x;
  const contracts::SkinHit hit = s.controller->hit(0.5, 0.5, 0.02);
  ASSERT_EQ(hit.target, contracts::SkinTarget::Screen);
  s.controller->beginDrag(hit, 0.5, 0.5);
  s.controller->dragTo(0.55, 0.5);
  s.controller->dragTo(0.6, 0.5);
  EXPECT_NEAR(s.current().screen.x, x + 0.1, 1e-9);
  EXPECT_EQ(s.store.saves, 0);
  s.controller->endDrag();
  EXPECT_EQ(s.store.saves, 1);
  EXPECT_NEAR(s.store.config("u-a").screen.x, x + 0.1, 1e-9);
  // 拖动结束后再拖不起作用
  s.controller->dragTo(0.9, 0.5);
  EXPECT_NEAR(s.current().screen.x, x + 0.1, 1e-9);
}

TEST(SkinController, LockingTheRatioReadjustsAScreenThatIsNotFourByThree) {
  Scene s;
  s.store.addSkin("u-a", "甲");
  s.store.config("u-a").screen = shared::SkinRect{0.1, 0.1, 0.5, 0.2};
  s.store.selectedId = "u-a";
  s.open();
  EXPECT_FALSE(s.controller->view().lockRatio);
  s.controller->setLockRatio(true);
  EXPECT_TRUE(s.controller->view().lockRatio);
  EXPECT_TRUE(logic::isScreenRatioLocked(s.current(), kImageWidth, kImageHeight));
  EXPECT_EQ(s.store.saves, 1);
}

TEST(SkinController, RenameTrimsTheNameAndRejectsAnEmptyOne) {
  Scene s;
  s.store.addSkin("u-a", "甲");
  s.store.selectedId = "u-a";
  s.open();
  s.controller->rename("  新名字 ");
  EXPECT_EQ(s.current().name, "新名字");
  EXPECT_EQ(s.store.config("u-a").name, "新名字");
  EXPECT_EQ(s.store.saves, 1);
  s.controller->rename("   ");
  EXPECT_EQ(s.current().name, "新名字");
  EXPECT_EQ(s.store.saves, 1);
}

TEST(SkinController, PreviewBitmapFitsTheRequestedSizeNeverEnlargesAndIsCached) {
  Scene s;
  s.store.addSkin("u-a", "甲");
  s.store.selectedId = "u-a";
  s.open();
  const auto first = s.controller->previewBitmap(100, 100);
  ASSERT_NE(first, nullptr);
  EXPECT_EQ(first->width, 100);
  EXPECT_EQ(first->height, 50);
  EXPECT_EQ(first->pixels.size(), 5000U);
  EXPECT_EQ(s.controller->previewBitmap(100, 100), first);
  const auto large = s.controller->previewBitmap(1000, 1000);
  EXPECT_EQ(large->width, kImageWidth);
  EXPECT_EQ(large->height, kImageHeight);
  EXPECT_EQ(s.controller->previewBitmap(0, 100), nullptr);
  s.controller->selectSkin("");
  EXPECT_EQ(s.controller->previewBitmap(100, 100), nullptr);
}

TEST(SkinController, UnsubscribedListenersAreNoLongerCalled) {
  Scene s;
  s.store.addSkin("u-a", "甲");
  s.open();
  s.unsubscribe();
  s.unsubscribe = nullptr;
  s.controller->selectSkin("u-a");
  EXPECT_EQ(s.notified, 0);
}

// ---- 登记项 ----

TEST(SkinModule, RegistersTheDialogTheCommandAndTheSettingsSubmenu) {
  Scene s;
  s.store.addSkin("trinitron", "内置皮肤", true);
  s.store.addSkin("u-a", "甲");
  s.store.selectedId = "u-a";
  s.open();
  const contracts::ShellModule module = logic::createSkinModule(*s.controller);
  EXPECT_EQ(module.name, "skins");
  ASSERT_EQ(module.dialogs.size(), 1U);
  EXPECT_EQ(module.dialogs[0].id, logic::kSkinManagerDialogId);
  EXPECT_EQ(module.dialogs[0].width, 780);
  EXPECT_EQ(module.dialogs[0].height, 680);
  EXPECT_EQ(module.dialogs[0].minHeight, 680);
  EXPECT_TRUE(module.dialogs[0].modeless);
  ASSERT_EQ(module.commands.size(), 1U);
  EXPECT_EQ(module.commands[0].id, logic::kSkinManagerOpenCommand);
  EXPECT_TRUE(module.commands[0].defaultShortcut.empty());
  module.commands[0].run(s.shell);
  EXPECT_EQ(s.shell.dialogs, std::vector<std::string>{logic::kSkinManagerDialogId});

  ASSERT_EQ(module.menuItems.size(), 1U);
  const contracts::ShellMenuItemDefinition& item = module.menuItems[0];
  EXPECT_EQ(item.menu, "settings");
  ASSERT_TRUE(item.submenu.has_value());
  EXPECT_EQ(item.submenu->id, logic::kSkinSubmenuId);
  // 排在 shell 里画面相关的四项（排序值 0）之后、全屏与置顶（排序值 2）之前
  EXPECT_EQ(item.order, 1);
  const std::vector<contracts::ShellSubmenuEntry> entries = item.submenu->entries();
  ASSERT_EQ(entries.size(), 4U);
  EXPECT_EQ(entries[0].checked, std::optional<bool>(false));
  EXPECT_EQ(entries[1].label, "内置皮肤");
  EXPECT_EQ(entries[1].checked, std::optional<bool>(false));
  EXPECT_EQ(entries[2].label, "甲");
  EXPECT_EQ(entries[2].checked, std::optional<bool>(true));
  EXPECT_EQ(entries[3].command, logic::kSkinManagerOpenCommand);
  EXPECT_TRUE(entries[3].separatorBefore);

  entries[0].run(s.shell);
  EXPECT_EQ(s.controller->current(), nullptr);
  entries[1].run(s.shell);
  EXPECT_EQ(s.current().id, "trinitron");
  EXPECT_EQ(item.submenu->entries()[0].checked, std::optional<bool>(false));
  EXPECT_EQ(item.submenu->entries()[1].checked, std::optional<bool>(true));
}

TEST(SkinModule, TheNoneEntryIsCheckedWhenNoSkinIsUsed) {
  Scene s;
  s.open();
  const contracts::ShellModule module = logic::createSkinModule(*s.controller);
  const std::vector<contracts::ShellSubmenuEntry> entries = module.menuItems[0].submenu->entries();
  ASSERT_EQ(entries.size(), 2U);
  EXPECT_EQ(entries[0].checked, std::optional<bool>(true));
}

TEST(SkinModule, TheSubmenuSitsBetweenTheTvEffectAndFullScreenInTheSettingsMenu) {
  Scene s;
  s.open();
  test::FakeShellState state;
  // 其他模块的设置菜单项（排序值 0）在真实组装里排在外壳模块前面
  contracts::ShellModule other;
  other.name = "other";
  contracts::ShellCommandDefinition command;
  command.id = "other.open";
  command.title = [] { return std::string("其他"); };
  command.run = [](contracts::ShellApi&) {};
  other.commands.push_back(std::move(command));
  contracts::ShellMenuItemDefinition otherItem;
  otherItem.menu = "settings";
  otherItem.command = "other.open";
  other.menuItems.push_back(std::move(otherItem));
  const auto registry = logic::buildShellRegistry({logic::createShellModule(state), logic::createSkinModule(*s.controller), std::move(other)});
  std::vector<std::string> settings;
  for (const contracts::ShellMenuItemDefinition& item : registry.menuItems) {
    if (item.menu == "settings") settings.push_back(item.submenu ? item.submenu->id : item.command);
  }
  EXPECT_EQ(settings, (std::vector<std::string>{"other.open", "shell.screenAspect", "shell.screenSize", "shell.screenColor", "shell.screenFilter", "shell.tvEffect", "skins.tvSkin", "shell.toggleFullScreen", "shell.toggleAlwaysOnTop"}));
}

}  // namespace
}  // namespace ember::win32
