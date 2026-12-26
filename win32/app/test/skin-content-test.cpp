/*
 * ------------------------------------------------------------------------
 * 名称：skin-content-test.cpp
 * 说明：电视皮肤对话框内容的测试：没选皮肤时只有列表与“导入图片…”、
 *       列表与选中项取自模型、点列表选用皮肤、导入与删除按钮、
 *       名称与各项设置的显示与转发（保持 4:3、圆角、四边弯曲、机壳受光、指示灯）、
 *       真实画面颜色照亮机壳、内置皮肤同样可调、只是不能删除、
 *       预览上拖动屏幕方框与指示灯（鼠标位置换成相对图宽图高的比例、
 *       拖动的三步）、预览贴着图没有黑边、列表露出 4 到 8 行、设置都落在默认大小里、
 *       模型变化后刷新、销毁后取消订阅。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-20
 * 备注：用控件库的离屏根容器测试，模型是假的；点击用根容器的鼠标事件，缩放 1.0，内容区 760×660。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "contracts/skins/skin-manager-model.hpp"
#include "win32/ui/offscreen.hpp"
#include "win32/ui/root.hpp"
#include "ui/skins/skin-manager-content.hpp"

namespace ember::win32 {
namespace {

using ::win32::ui::MouseButton;
using ::win32::ui::Point;
using ::win32::ui::Rect;

/** 假的皮肤对话框模型：记下操作，内容由测试直接改。 */
class FakeSkinModel final : public contracts::SkinManagerModel {
 public:
  contracts::SkinManagerView current;
  std::vector<std::string> calls;
  std::map<int, std::function<void()>> handlers;
  contracts::SkinHit nextHit{contracts::SkinTarget::Screen, contracts::SkinGrip::Move};
  double lastTolerance{0};
  std::vector<Point> dragPoints;
  Point beginPoint{};
  std::shared_ptr<const contracts::SkinPreviewBitmap> bitmap;
  std::shared_ptr<const contracts::SkinPreviewBitmap> live;

  [[nodiscard]] contracts::SkinManagerView view() const override { return current; }
  void selectSkin(const std::string& id) override { calls.push_back("select [" + id + "]"); }
  void addSkin() override { calls.push_back("add"); }
  void importSkin() override { calls.push_back("import"); }
  void exportSelected() override { calls.push_back("export"); }
  void removeSelected() override { calls.push_back("remove"); }
  void restoreSelected() override { calls.push_back("restore"); }
  void rename(const std::string& name) override { calls.push_back("rename " + name); }
  void setLockRatio(bool lock) override { calls.push_back(std::string("lock ") + (lock ? "1" : "0")); }
  void setScreenRoundness(int value) override { calls.push_back("roundness " + std::to_string(value)); }
  void setScreenBendX(int value) override { calls.push_back("bendX " + std::to_string(value)); }
  void setScreenBendY(int value) override { calls.push_back("bendY " + std::to_string(value)); }
  void setBezelLightStrength(int value) override { calls.push_back("lightStrength " + std::to_string(value)); }
  void setBezelLightSpread(int value) override { calls.push_back("lightSpread " + std::to_string(value)); }
  void setLedEnabled(bool enabled) override { calls.push_back(std::string("ledEnabled ") + (enabled ? "1" : "0")); }
  void setLedShape(shared::SkinLedShape shape) override { calls.push_back(std::string("shape ") + (shape == shared::SkinLedShape::Square ? "square" : "circle")); }
  void setLedSize(int value) override { calls.push_back("ledSize " + std::to_string(value)); }
  void setLedColor(shared::SkinLedColor color) override { calls.push_back(std::string("color ") + shared::skinLedColorName(color)); }
  [[nodiscard]] contracts::SkinHit hit(double, double, double tolerance) const override {
    const_cast<FakeSkinModel*>(this)->lastTolerance = tolerance;
    return nextHit;
  }
  void beginDrag(const contracts::SkinHit&, double x, double y) override {
    calls.push_back("begin");
    beginPoint = Point{x, y};
  }
  void dragTo(double x, double y) override {
    calls.push_back("drag");
    dragPoints.push_back(Point{x, y});
  }
  void endDrag() override { calls.push_back("end"); }
  [[nodiscard]] std::shared_ptr<const contracts::SkinPreviewBitmap> previewBitmap(int, int) const override { return bitmap; }
  [[nodiscard]] std::shared_ptr<const contracts::SkinPreviewBitmap> liveFrame() const override { return live; }
  [[nodiscard]] std::function<void()> subscribe(std::function<void()> handler) override {
    const int id = static_cast<int>(handlers.size()) + 1;
    handlers[id] = std::move(handler);
    return [this, id] { handlers.erase(id); };
  }
  void notify() {
    const auto copy = handlers;
    for (const auto& [id, handler] : copy) handler();
  }
};

contracts::SkinManagerView noSkinView() {
  contracts::SkinManagerView view;
  view.skins = {{"", "无（不使用皮肤）", false, true}};
  return view;
}

/** 选中了用户皮肤“甲”的内容：图 200×100，屏幕方框在中间，指示灯在右下。 */
contracts::SkinManagerView userSkinView() {
  contracts::SkinManagerView view;
  view.skins = {{"", "无（不使用皮肤）", false, false}, {"demo", "内置演示", true, false}, {"u-a", "甲", false, true}};
  view.hasSkin = true;
  view.name = "甲";
  view.imageWidth = 200;
  view.imageHeight = 100;
  view.screen = contracts::SkinPreviewRect{0.25, 0.1, 0.5, 0.75};
  view.screenRoundness = 20;
  view.screenRadius = 0.05;
  view.screenBendX = 0.024;
  view.screenBendY = -0.036;
  view.screenBendXSlider = 20;
  view.screenBendYSlider = -30;
  view.bezelLightStrength = 0.4;
  view.bezelLightSpread = 0.1;
  view.bezelLightStrengthSlider = 40;
  view.bezelLightSpreadSlider = 47;
  view.lockRatio = true;
  view.ledEnabled = true;
  view.ledShape = shared::SkinLedShape::Circle;
  view.led = contracts::SkinPreviewRect{0.8, 0.8, 0.05, 0.1};
  view.ledSize = 30;
  view.ledColor = shared::SkinLedColor::Orange;
  view.ledOnColor = 0xFFFF8C1Au;
  view.ledOffColor = 0xFF331C05u;
  return view;
}

struct Scene {
  // 模型要比根容器活得久：控件销毁时还要取消订阅
  FakeSkinModel model;
  ::win32::ui::Root root{::win32::ui::ThemeName::Dark, 1.0};
  ui::SkinManagerContent* content{nullptr};

  explicit Scene(contracts::SkinManagerView view = userSkinView()) { model.current = std::move(view); }

  void open() {
    auto created = std::make_unique<ui::SkinManagerContent>(model);
    content = created.get();
    root.setContent(std::move(created));
    root.layout({760, 660});
  }

  void click(const ::win32::ui::Widget& widget, double fractionX = 0.5) {
    const auto& box = widget.bounds();
    const Point at{box.x + box.width * fractionX, box.y + box.height / 2};
    root.mouseMove(at, 0);
    root.mouseDown(at, MouseButton::Left, 0, 0);
    root.mouseUp(at, MouseButton::Left, 0);
  }

  [[nodiscard]] Point imagePoint(double x, double y) const {
    const Rect image = content->preview().imageRect();
    return Point{image.x + x * image.width, image.y + y * image.height};
  }
};

bool contains(const std::vector<std::string>& calls, const std::string& wanted) { return std::find(calls.begin(), calls.end(), wanted) != calls.end(); }

TEST(SkinManagerContent, WithoutASkinOnlyTheListAndTheAddAndImportButtonsAreUsable) {
  Scene s(noSkinView());
  s.open();
  EXPECT_FALSE(s.content->controls().visible());
  EXPECT_FALSE(s.content->nameInput().parent()->visible());
  EXPECT_TRUE(s.content->addButton().enabled());
  EXPECT_TRUE(s.content->importButton().enabled());
  EXPECT_FALSE(s.content->removeButton().enabled());
  EXPECT_EQ(s.content->list().selectedId(), "skin:");
  EXPECT_EQ(s.content->preview().imageRect().width, 0);
}

TEST(SkinManagerContent, ListAndSelectionComeFromTheModel) {
  Scene s;
  s.open();
  EXPECT_EQ(s.content->list().selectedId(), "skin:u-a");
  EXPECT_TRUE(s.content->controls().visible());
  EXPECT_EQ(s.content->nameInput().value(), "甲");
  EXPECT_TRUE(s.content->removeButton().enabled());
  EXPECT_TRUE(s.content->nameInput().enabled());
}

TEST(SkinManagerContent, ClickingAListRowSelectsThatSkin) {
  Scene s;
  s.open();
  const Rect list = s.content->list().bounds();
  const Point firstRow{list.x + 20, list.y + 8};
  s.root.mouseMove(firstRow, 0);
  s.root.mouseDown(firstRow, MouseButton::Left, 0, 0);
  s.root.mouseUp(firstRow, MouseButton::Left, 0);
  EXPECT_TRUE(contains(s.model.calls, "select []")) << "第一项是“无”";
}

TEST(SkinManagerContent, AddImportExportAndRemoveButtonsCallTheModel) {
  Scene s;
  s.open();
  s.click(s.content->addButton());
  s.click(s.content->importButton());
  s.click(s.content->exportButton());
  s.click(s.content->removeButton());
  EXPECT_EQ(s.model.calls, (std::vector<std::string>{"add", "import", "export", "remove"}));
  EXPECT_FALSE(s.content->restoreButton().visible()) << "用户皮肤没有还原按钮";
}

TEST(SkinManagerContent, ExportingNeedsASkinButABuiltInOneCanBeExported) {
  Scene none(noSkinView());
  none.open();
  EXPECT_FALSE(none.content->exportButton().enabled());
  Scene builtIn;
  builtIn.model.current.builtIn = true;
  builtIn.open();
  EXPECT_TRUE(builtIn.content->exportButton().enabled());
  EXPECT_FALSE(builtIn.content->removeButton().enabled());
}

TEST(SkinManagerContent, TheNoticeSaysWhichSettingsStopWorkingWhileASkinIsUsed) {
  Scene s;
  s.open();
  EXPECT_TRUE(s.content->notice().visible());
  for (const char* wanted : {"画面比例", "缩放方式", "拉伸铺满", "画面尺寸"}) EXPECT_NE(s.content->notice().text().find(wanted), std::string::npos) << wanted;
  const Rect hint = s.content->hint().bounds();
  const Rect notice = s.content->notice().bounds();
  EXPECT_GE(notice.y, hint.bottom()) << "说明在提示文字下面";
  EXPECT_LE(notice.bottom(), s.content->bounds().bottom() + 1e-6);
  Scene none(noSkinView());
  none.open();
  EXPECT_FALSE(none.content->notice().visible());
}

TEST(SkinManagerContent, TheNameIsSentWhenTheFieldIsLeft) {
  Scene s;
  s.open();
  s.click(s.content->nameInput());
  s.content->nameInput().setValue("新名字");
  s.click(s.content->importButton());
  ASSERT_GE(s.model.calls.size(), 2U);
  EXPECT_EQ(s.model.calls[0], "rename 新名字") << "名称输入框失去焦点时提交";
  EXPECT_EQ(s.model.calls[1], "import");
}

TEST(SkinManagerContent, SettingsShowTheModelValues) {
  Scene s;
  s.open();
  EXPECT_TRUE(s.content->lockRatio().checked());
  EXPECT_EQ(s.content->roundness().value(), 20);
  EXPECT_EQ(s.content->bendX().value(), 20);
  EXPECT_EQ(s.content->bendY().value(), -30);
  EXPECT_EQ(s.content->lightStrength().value(), 40);
  EXPECT_EQ(s.content->lightSpread().value(), 47);
  EXPECT_TRUE(s.content->ledEnabled().checked());
  EXPECT_EQ(s.content->ledShape().value(), "circle");
  EXPECT_EQ(s.content->ledSize().value(), 30);
  EXPECT_EQ(s.content->ledColor().value(), "orange");
  EXPECT_TRUE(s.content->powerPreview().checked());
  EXPECT_TRUE(s.content->ledShape().enabled());
  EXPECT_TRUE(s.content->ledSize().enabled());
  EXPECT_TRUE(s.content->ledColor().enabled());
}

TEST(SkinManagerContent, TheLedOptionsAreGreyedOutUntilALedIsAdded) {
  Scene s;
  s.model.current.ledEnabled = false;
  s.open();
  EXPECT_FALSE(s.content->ledEnabled().checked());
  EXPECT_TRUE(s.content->ledEnabled().enabled());
  EXPECT_FALSE(s.content->ledShape().enabled());
  EXPECT_FALSE(s.content->ledSize().enabled());
  EXPECT_FALSE(s.content->ledColor().enabled());
  EXPECT_FALSE(s.content->powerPreview().enabled());
}

TEST(SkinManagerContent, ABuiltInSkinCanBeSetUpButNeitherRenamedNorRemoved) {
  Scene s;
  s.model.current.builtIn = true;
  s.open();
  EXPECT_FALSE(s.content->removeButton().enabled());
  EXPECT_FALSE(s.content->nameInput().enabled());
  EXPECT_TRUE(s.content->lockRatio().enabled());
  EXPECT_TRUE(s.content->roundness().enabled());
  EXPECT_TRUE(s.content->bendX().enabled());
  EXPECT_TRUE(s.content->bendY().enabled());
  EXPECT_TRUE(s.content->lightStrength().enabled());
  EXPECT_TRUE(s.content->lightSpread().enabled());
  EXPECT_TRUE(s.content->ledEnabled().enabled());
  EXPECT_EQ(s.content->hint().text().find("内置"), std::string::npos);
}

TEST(SkinManagerContent, TheRestoreButtonIsOnlyForABuiltInSkinAndOnlyUsableOnceItIsChanged) {
  Scene untouched;
  untouched.model.current.builtIn = true;
  untouched.open();
  EXPECT_TRUE(untouched.content->restoreButton().visible());
  EXPECT_FALSE(untouched.content->restoreButton().enabled()) << "没改过时没有可还原的";
  Scene changed;
  changed.model.current.builtIn = true;
  changed.model.current.modified = true;
  changed.open();
  EXPECT_TRUE(changed.content->restoreButton().enabled());
  changed.click(changed.content->restoreButton());
  EXPECT_EQ(changed.model.calls, (std::vector<std::string>{"restore"}));
}

TEST(SkinManagerContent, SettingsForwardTheirChangesToTheModel) {
  Scene s;
  s.open();
  s.click(s.content->lockRatio(), 0.05);
  EXPECT_TRUE(contains(s.model.calls, "lock 0"));
  s.click(s.content->ledEnabled(), 0.05);
  EXPECT_TRUE(contains(s.model.calls, "ledEnabled 0"));
  s.click(s.content->ledShape(), 0.95);
  EXPECT_TRUE(contains(s.model.calls, "shape square"));
  s.click(s.content->ledColor());
  const auto white = s.content->ledColor().optionRect(5);
  ASSERT_TRUE(white.has_value()) << "颜色下拉框展开后六个颜色都在列表里";
  const Point whiteCenter{white->x + white->width / 2, white->y + white->height / 2};
  s.root.mouseMove(whiteCenter, 0);
  s.root.mouseDown(whiteCenter, MouseButton::Left, 0, 0);
  s.root.mouseUp(whiteCenter, MouseButton::Left, 0);
  EXPECT_TRUE(contains(s.model.calls, "color white"));
  s.click(s.content->roundness(), 0.99);
  const auto roundness = std::find_if(s.model.calls.begin(), s.model.calls.end(), [](const std::string& call) { return call.rfind("roundness ", 0) == 0; });
  ASSERT_NE(roundness, s.model.calls.end());
  EXPECT_GE(std::stoi(roundness->substr(10)), 90);
  s.click(s.content->bendX(), 0.99);
  s.click(s.content->bendY(), 0.01);
  s.click(s.content->lightStrength(), 0.99);
  s.click(s.content->lightSpread(), 0.99);
  EXPECT_TRUE(contains(s.model.calls, "bendX 98"));
  EXPECT_TRUE(contains(s.model.calls, "bendY -98"));
  EXPECT_TRUE(contains(s.model.calls, "lightStrength 99"));
  EXPECT_TRUE(contains(s.model.calls, "lightSpread 99"));
}

TEST(SkinManagerContent, ThePowerPreviewOnlyChangesThePreviewNotTheModel) {
  Scene s;
  s.open();
  EXPECT_TRUE(s.content->preview().powered());
  s.click(s.content->powerPreview(), 0.05);
  EXPECT_FALSE(s.content->preview().powered());
  EXPECT_TRUE(s.model.calls.empty());
}

TEST(SkinManagerContent, DraggingOnThePreviewPassesImageRatiosToTheModelInThreeSteps) {
  Scene s;
  s.open();
  const Rect image = s.content->preview().imageRect();
  ASSERT_GT(image.width, 0);
  EXPECT_NEAR(image.width / image.height, 2.0, 0.02);
  s.root.mouseMove(s.imagePoint(0.5, 0.5), 0);
  s.root.mouseDown(s.imagePoint(0.5, 0.5), MouseButton::Left, 0, 0);
  EXPECT_NEAR(s.model.beginPoint.x, 0.5, 1e-9);
  EXPECT_NEAR(s.model.beginPoint.y, 0.5, 1e-9);
  EXPECT_NEAR(s.model.lastTolerance, 9.0 / image.width, 1e-9);
  s.root.mouseMove(s.imagePoint(0.6, 0.4), 0);
  s.root.mouseUp(s.imagePoint(0.6, 0.4), MouseButton::Left, 0);
  ASSERT_GE(s.model.dragPoints.size(), 1U);
  EXPECT_NEAR(s.model.dragPoints.back().x, 0.6, 1e-9);
  EXPECT_NEAR(s.model.dragPoints.back().y, 0.4, 1e-9);
  EXPECT_EQ(s.model.calls.front(), "begin");
  EXPECT_EQ(s.model.calls.back(), "end");
}

TEST(SkinManagerContent, PressingOutsideEveryObjectDoesNotStartADrag) {
  Scene s;
  s.model.nextHit = contracts::SkinHit{};
  s.open();
  s.root.mouseMove(s.imagePoint(0.05, 0.05), 0);
  s.root.mouseDown(s.imagePoint(0.05, 0.05), MouseButton::Left, 0, 0);
  s.root.mouseUp(s.imagePoint(0.05, 0.05), MouseButton::Left, 0);
  EXPECT_FALSE(contains(s.model.calls, "begin"));
  EXPECT_FALSE(contains(s.model.calls, "end"));
}

TEST(SkinManagerContent, ABuiltInSkinCanBeDraggedOnThePreview) {
  Scene s;
  s.model.current.builtIn = true;
  s.open();
  s.root.mouseMove(s.imagePoint(0.5, 0.5), 0);
  s.root.mouseDown(s.imagePoint(0.5, 0.5), MouseButton::Left, 0, 0);
  s.root.mouseUp(s.imagePoint(0.5, 0.5), MouseButton::Left, 0);
  EXPECT_TRUE(contains(s.model.calls, "begin"));
}

TEST(SkinManagerContent, TheImageFitsInsideThePreviewKeepingItsRatio) {
  Scene s;
  s.model.current.imageWidth = 100;
  s.model.current.imageHeight = 100;
  s.open();
  const Rect image = s.content->preview().imageRect();
  const Rect area = s.content->preview().bounds();
  EXPECT_NEAR(image.width, image.height, 1.0);
  EXPECT_GE(image.x, area.x - 1e-9);
  EXPECT_LE(image.right(), area.right() + 1e-9);
  EXPECT_LE(image.bottom(), area.bottom() + 1e-9);
}

TEST(SkinManagerContent, ThePreviewHugsTheImageWithoutBlackBars) {
  Scene s;
  s.model.current.imageWidth = 360;
  s.model.current.imageHeight = 330;
  s.open();
  const Rect image = s.content->preview().imageRect();
  const Rect area = s.content->preview().bounds();
  EXPECT_NEAR(image.x, area.x, 1e-6);
  EXPECT_NEAR(image.width, area.width, 1e-6);
  EXPECT_NEAR(image.height, area.height, 1e-6);
  EXPECT_GT(area.width, 450) << "默认大小下预览要足够大";
}

TEST(SkinManagerContent, TheListShowsFourToEightRowsAndEverythingFitsTheDefaultSize) {
  Scene s;
  s.open();
  const Rect list = s.content->list().bounds();
  const Rect listArea = s.content->list().parent()->bounds();
  EXPECT_LE(listArea.height, 8 * 22.0 + 1e-6);
  EXPECT_GE(listArea.height, 3 * 22.0 - 1e-6);
  EXPECT_GT(list.width, 0);
  const Rect controls = s.content->controls().bounds();
  EXPECT_LE(controls.bottom(), 660.0) << "设置要完整落在默认大小里";
  EXPECT_GE(controls.y, listArea.bottom());
}

TEST(SkinManagerContent, ModelChangesRefreshTheContent) {
  Scene s(noSkinView());
  s.open();
  EXPECT_FALSE(s.content->controls().visible());
  s.model.current = userSkinView();
  s.model.notify();
  EXPECT_TRUE(s.content->controls().visible());
  EXPECT_EQ(s.content->list().selectedId(), "skin:u-a");
  EXPECT_EQ(s.content->nameInput().value(), "甲");
  s.model.current.screenRoundness = 77;
  s.model.current.screenBendXSlider = 33;
  s.model.current.bezelLightStrengthSlider = 55;
  s.model.notify();
  EXPECT_EQ(s.content->roundness().value(), 77);
  EXPECT_EQ(s.content->bendX().value(), 33);
  EXPECT_EQ(s.content->lightStrength().value(), 55);
}

TEST(SkinManagerContent, DestroyingTheContentUnsubscribes) {
  Scene s;
  s.open();
  EXPECT_FALSE(s.model.handlers.empty());
  s.root.setContent(nullptr);
  EXPECT_TRUE(s.model.handlers.empty());
}

TEST(SkinManagerContent, TheMinimumSizeIsGiven) {
  Scene s;
  s.open();
  const ::win32::ui::Size minimum = s.content->minimumSize();
  EXPECT_GT(minimum.width, 0);
  EXPECT_GT(minimum.height, 0);
}

/** 读离屏渲染结果里 (x, y) 处的颜色（预乘透明度的 BGRA）。 */
std::array<int, 3> pixelAt(const std::vector<std::uint8_t>& pixels, int width, int x, int y) {
  const std::size_t offset = (static_cast<std::size_t>(y) * width + x) * 4;
  return {pixels[offset + 2], pixels[offset + 1], pixels[offset]};
}

TEST(SkinManagerContent, ThePreviewDrawsTheLiveFrameInsideTheGlassWithAMargin) {
  Scene s;
  s.model.current.screenBendX = 0;
  s.model.current.screenBendY = 0;
  auto picture = std::make_shared<contracts::SkinPreviewBitmap>();
  picture->width = 20;
  picture->height = 10;
  picture->pixels.assign(200, 0xFF404040u);
  s.model.bitmap = picture;
  auto frame = std::make_shared<contracts::SkinPreviewBitmap>();
  frame->width = 4;
  frame->height = 3;
  frame->pixels.assign(12, 0xFFFF0000u);
  s.model.live = frame;
  s.open();
  ::win32::ui::OffscreenSurface surface({760, 660}, 1.0);
  ASSERT_TRUE(surface.render(s.root, ::win32::ui::Color::rgba(24, 25, 27)));
  const std::vector<std::uint8_t> pixels = surface.pixels();
  const Rect image = s.content->preview().imageRect();
  const auto at = [&](double fx, double fy) { return pixelAt(pixels, surface.pixelWidth(), static_cast<int>(image.x + fx * image.width), static_cast<int>(image.y + fy * image.height)); };
  const auto inside = at(0.5, 0.45);
  EXPECT_GT(inside[0], 200) << "游戏画面区域里画的是真实画面";
  EXPECT_LT(inside[1], 40);
  const auto glass = at(0.26, 0.45);
  EXPECT_LT(glass[0], 40) << "屏幕区域里、游戏画面外面的一圈是黑色的玻璃边";
  EXPECT_LT(glass[1], 40);
  EXPECT_LT(glass[2], 40);
}

TEST(SkinManagerContent, WithoutALiveFrameThePreviewKeepsTheBlackGlass) {
  Scene s;
  auto picture = std::make_shared<contracts::SkinPreviewBitmap>();
  picture->width = 20;
  picture->height = 10;
  picture->pixels.assign(200, 0xFF808080u);
  s.model.bitmap = picture;
  s.open();
  ::win32::ui::OffscreenSurface surface({760, 660}, 1.0);
  ASSERT_TRUE(surface.render(s.root, ::win32::ui::Color::rgba(24, 25, 27)));
  const std::vector<std::uint8_t> pixels = surface.pixels();
  const Rect image = s.content->preview().imageRect();
  const auto corner = pixelAt(pixels, surface.pixelWidth(), static_cast<int>(image.x + 0.3 * image.width), static_cast<int>(image.y + 0.2 * image.height));
  EXPECT_LT(corner[0], 60) << "没有真实画面时屏幕区域仍然是黑底";
}

TEST(SkinManagerContent, TheLiveFrameIlluminatesTheBezelWithItsOwnColor) {
  Scene s;
  auto picture = std::make_shared<contracts::SkinPreviewBitmap>();
  picture->width = 20;
  picture->height = 10;
  picture->pixels.assign(200, 0xFF404040u);
  s.model.bitmap = picture;
  auto frame = std::make_shared<contracts::SkinPreviewBitmap>();
  frame->width = 4;
  frame->height = 3;
  frame->pixels.assign(12, 0xFFFF0000u);
  s.model.live = frame;
  s.model.current.screenBendX = 0;
  s.model.current.screenBendY = 0;
  s.model.current.bezelLightStrength = 1;
  s.model.current.bezelLightSpread = 0.2;
  s.open();
  ::win32::ui::OffscreenSurface surface({760, 660}, 1.0);
  ASSERT_TRUE(surface.render(s.root, ::win32::ui::Color::rgba(24, 25, 27)));
  const std::vector<std::uint8_t> pixels = surface.pixels();
  const Rect image = s.content->preview().imageRect();
  const auto lit = pixelAt(pixels, surface.pixelWidth(), static_cast<int>(image.x + 0.5 * image.width), static_cast<int>(image.y + 0.05 * image.height));
  EXPECT_GT(lit[0], 150) << "机壳上沿被红色画面照亮";
  EXPECT_LT(lit[1], 100);
  EXPECT_LT(lit[2], 100);
}

}  // namespace
}  // namespace ember::win32
