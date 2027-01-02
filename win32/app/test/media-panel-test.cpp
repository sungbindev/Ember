/*
 * ------------------------------------------------------------------------
 * 名称：media-panel-test.cpp
 * 说明：设备面板内容的测试：只列当前机型支持的设备行（软驱按机型、磁带机一直有、端口与扩展槽按内容显示或隐藏）、
 *       文字与按钮可用状态取自模型、点击按钮调用模型的对应操作、
 *       写保护是按下态的按钮、展开后立即读取并每 500 毫秒读取一次、销毁后取消订阅；
 *       打印机弹出面板的内容：选项与文字取自模型、宽行纸与退纸的可用状态、操作交给模型。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-25
 * 备注：用控件库的离屏根容器测试，模型是假的；点击用根容器的鼠标事件，缩放 1.0。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "contracts/media/media-model.hpp"
#include "win32/ui/menu.hpp"
#include "win32/ui/root.hpp"
#include "ui/media/media-panel-content.hpp"
#include "ui/media/printer-popup-content.hpp"

namespace ember::win32 {
namespace {

contracts::MediaSlotCard builtinCard(const std::string& id, const std::string& name) { return {"builtin", id, name}; }

/** 一个扩展槽：槽的名称与卡名文字按规则里的写法给出。 */
contracts::MediaSlotRow slotRow(int slot, std::optional<contracts::MediaSlotCard> card, std::vector<contracts::MediaSlotCard> choices, bool acceptsRomCards) {
  contracts::MediaSlotRow row;
  row.slot = slot;
  row.card = card;
  row.choices = std::move(choices);
  row.acceptsRomCards = acceptsRomCards;
  row.label = "槽 " + std::to_string(slot);
  row.cardText = card ? card->name : std::string("空");
  return row;
}

::win32::ui::Point centerOf(const ::win32::ui::Rect& box) { return {box.x + box.width / 2, box.y + box.height / 2}; }
::win32::ui::Point centerOf(const ::win32::ui::Widget& widget) { return centerOf(widget.bounds()); }

/** 假模型：记下收到的操作，内容由测试直接改。 */
class FakeMediaModel final : public contracts::MediaModel {
 public:
  contracts::MediaView current;
  contracts::MediaTimelineView timeline;
  std::vector<double> seeks;
  std::vector<std::string> calls;
  std::map<int, std::function<void()>> handlers;
  int refreshes{0};

  FakeMediaModel() {
    contracts::MediaFloppyRow row;
    row.drive = 0;
    row.label = "软驱 A";
    row.disk = "空";
    row.state = "无盘片";
    row.canInsert = true;
    current.floppies.push_back(row);
    current.tape = {"空", "—", "无磁带", false, true, false, false};
    current.printer = {"pins9", "png", false, false, "未接", "还没有输出", "最近一页：—", false};
  }

  [[nodiscard]] contracts::MediaView view() const override { return current; }
  void insertFloppy(int drive) override { calls.push_back("insert " + std::to_string(drive)); }
  void ejectFloppy(int drive) override { calls.push_back("eject " + std::to_string(drive)); }
  void setWriteProtected(int drive, bool on) override { calls.push_back("protect " + std::to_string(drive) + (on ? " on" : " off")); }
  void ejectTape() override { calls.push_back("tapeEject"); }
  void playTape() override { calls.push_back("tapePlay"); }
  void recordTape() override { calls.push_back("tapeRecord"); }
  void stopTape() override { calls.push_back("tapeStop"); }
  void seekTape(double seconds) override { seeks.push_back(seconds); }
  void insertCard(int slot, const contracts::MediaSlotCard& card) override { calls.push_back("card " + std::to_string(slot) + " " + card.kind + ":" + card.name); }
  void chooseCardRom(int slot) override { calls.push_back("chooseRom " + std::to_string(slot)); }
  void removeCard(int slot) override { calls.push_back("removeCard " + std::to_string(slot)); }
  void setPortDevice(const std::string& port, const std::string& device) override { calls.push_back("port " + port + " " + device); }
  void choosePcLinkDirectory() override { calls.push_back("pcLinkDirectory"); }
  [[nodiscard]] contracts::MediaTimelineView timelineView() const override { return timeline; }
  void setPrinterModel(const std::string& model) override { calls.push_back("printer " + model); }
  void setPrinterWide(bool wide) override { calls.push_back(wide ? "wide on" : "wide off"); }
  void setPrinterFormat(const std::string& format) override { calls.push_back("format " + format); }
  void ejectPaper() override { calls.push_back("ejectPaper"); }
  void openPrinterDirectory() override { calls.push_back("printerDirectory"); }
  void refresh() override { ++refreshes; }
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

struct Scene {
  // 模型要比根容器活得久：控件销毁时还要取消订阅
  FakeMediaModel model;
  ::win32::ui::Root root{::win32::ui::ThemeName::Dark, 1.0};
  ui::MediaPanelContent* content{nullptr};

  Scene() {
    auto created = std::make_unique<ui::MediaPanelContent>(model);
    content = created.get();
    root.setContent(std::move(created));
    root.layout({524, 140});
  }

  void click(const ::win32::ui::Button& button) {
    const auto& box = button.bounds();
    const ::win32::ui::Point at{box.x + box.width / 2, box.y + box.height / 2};
    root.mouseDown(at, ::win32::ui::MouseButton::Left, 0, 0);
    root.mouseUp(at, ::win32::ui::MouseButton::Left, 0);
  }

  /** 磁带机一行里的位置列（子控件顺序：前导、主文字、位置、状态）中心。 */
  [[nodiscard]] ::win32::ui::Point positionCell() const {
    const auto& box = content->tape().item->children()[2]->bounds();
    return {box.x + box.width / 2, box.y + box.height / 2};
  }

  void clickAt(::win32::ui::Point at) {
    root.mouseMove(at, 0);
    root.mouseDown(at, ::win32::ui::MouseButton::Left, 0, 0);
    root.mouseUp(at, ::win32::ui::MouseButton::Left, 0);
  }

  /** 点击最后打开的菜单弹层里的第 index 项。 */
  void chooseMenuItem(std::size_t index) {
    auto* popup = dynamic_cast<::win32::ui::MenuPopup*>(root.floatingLayers().back());
    ASSERT_NE(popup, nullptr);
    clickAt(centerOf(popup->itemRect(index)));
  }

  /** 磁带里有磁带、可以定位、时间轴分析完成。 */
  void loadAnalyzedTape() {
    model.current.tape = {"t.wav", "0:03 / 1:40", "已停止", true, true, true, false, true};
    model.timeline.available = true;
    model.timeline.duration = 100;
    model.timeline.position = 3;
    model.timeline.ready = true;
    model.timeline.serial = 1;
    model.timeline.step = 0.1;
    model.timeline.peaks.assign(1000, 50);
    model.timeline.blanks = {{10, 20}};
    model.notify();
  }
};

TEST(MediaPanelContent, ListsOnlyTheSupportedRowsAndReadsStatusAtOnce) {
  Scene s;
  ASSERT_EQ(s.content->floppies().size(), 2U) << "软驱 A 与软驱 B 的控件常驻";
  EXPECT_TRUE(s.content->floppies()[0].item->visible());
  EXPECT_FALSE(s.content->floppies()[1].item->visible()) << "模型里没有软驱 B 时整行隐藏";
  EXPECT_NE(s.content->tape().item, nullptr);
  EXPECT_TRUE(s.content->tape().item->visible()) << "磁带机一直显示";
  EXPECT_GE(s.model.refreshes, 1);
  EXPECT_FALSE(s.content->portsRow().visible()) << "没有端口时端口行隐藏";
  EXPECT_FALSE(s.content->expansionRow().visible()) << "没有槽时扩展槽行隐藏";
  // 给出端口与槽后四行从上到下排列：软驱、磁带机、端口、扩展槽
  contracts::MediaPortRow port;
  port.port = "pad1";
  port.label = "手柄口 1";
  port.deviceText = "手柄";
  s.model.current.ports.ports = {port};
  s.model.current.expansion.slots = {slotRow(1, std::nullopt, {}, false)};
  s.model.notify();
  s.root.layout({524, 200});
  EXPECT_TRUE(s.content->portsRow().visible());
  EXPECT_TRUE(s.content->expansionRow().visible());
  const double first = s.content->floppies()[0].item->bounds().y;
  const double second = s.content->tape().item->bounds().y;
  const double third = s.content->portsRow().bounds().y;
  const double fourth = s.content->expansionRow().bounds().y;
  EXPECT_LT(first, second);
  EXPECT_LT(second, third);
  EXPECT_LT(third, fourth);
}

/** 端口行里的一个端口：设备、能接的设备与是否能换。 */
contracts::MediaPortRow portRow(const std::string& port, const std::string& label, const std::string& device, std::vector<contracts::MediaPortChoice> choices) {
  contracts::MediaPortRow row;
  row.port = port;
  row.device = device;
  row.label = label;
  row.deviceText = device;
  row.canChange = choices.size() > 1;
  row.choices = std::move(choices);
  return row;
}

TEST(MediaPanelContent, PortRowHasOneButtonPerPortAndOnlyPortsWithSeveralDevicesCanBeChanged) {
  Scene s;
  EXPECT_TRUE(s.content->portButtons().empty());
  s.model.current.ports.ports = {portRow("pad1", "手柄口 1", "手柄", {{"joypad", "手柄"}}), portRow("pad2", "手柄口 2", "手柄", {{"joypad", "手柄"}, {"mouse", "鼠标"}})};
  s.model.notify();
  ASSERT_EQ(s.content->portButtons().size(), 2U);
  EXPECT_FALSE(s.content->portButtons()[0]->enabled());
  EXPECT_TRUE(s.content->portButtons()[1]->enabled());
}

TEST(MediaPanelContent, ThePcLinkDirectoryActionIsOnTheCableItemOfTheParallelMenu) {
  Scene s;
  s.model.current.ports.ports = {portRow("parallel", "并口", "printer", {{"printer", "打印机"}, {"none", "不接"}})};
  s.model.notify();
  s.root.layout({524, 400});
  s.clickAt(centerOf(*s.content->portButtons()[0]));
  ASSERT_TRUE(s.content->portMenu().isOpen());
  // 没有 PC 通讯电缆时行尾没有按钮：点行的右端选中的是设备项本身
  const ::win32::ui::Rect plain = s.content->portMenu().popup()->itemRect(0);
  s.clickAt({plain.right() - 12, plain.y + plain.height / 2});
  ASSERT_EQ(s.model.calls.size(), 1U);
  EXPECT_EQ(s.model.calls[0], "port parallel printer");
  s.model.calls.clear();
  s.model.current.ports.ports = {portRow("parallel", "并口", "printer", {{"printer", "打印机"}, {"pclink", "PC 通讯电缆"}, {"none", "不接"}})};
  s.model.notify();
  s.clickAt(centerOf(*s.content->portButtons()[0]));
  ASSERT_TRUE(s.content->portMenu().isOpen());
  // PC 通讯电缆项的行尾按钮：点它选目录，不换设备
  const ::win32::ui::Rect cable = s.content->portMenu().popup()->itemRect(1);
  s.clickAt({cable.right() - 12, cable.y + cable.height / 2});
  ASSERT_EQ(s.model.calls.size(), 1U);
  EXPECT_EQ(s.model.calls[0], "pcLinkDirectory");
}

TEST(MediaPanelContent, ThePcLinkDirectoryIsTheSecondLineOfTheCableItem) {
  Scene s;
  s.model.current.ports.ports = {portRow("parallel", "并口", "pclink", {{"printer", "打印机"}, {"pclink", "PC 通讯电缆"}, {"none", "不接"}})};
  s.model.current.pcLinkDirectory = "D:\\share\\bbg";
  s.model.notify();
  s.root.layout({524, 400});
  s.clickAt(centerOf(*s.content->portButtons()[0]));
  ASSERT_TRUE(s.content->portMenu().isOpen());
  const auto* popup = s.content->portMenu().popup();
  ASSERT_EQ(popup->itemCount(), 3U) << "目录不是单独的菜单项";
  EXPECT_EQ(popup->items()[1].detail, "D:\\share\\bbg");
  const auto cable = popup->itemRect(1);
  EXPECT_GT(cable.height, popup->itemRect(0).height) << "说明行与名称同一项，项高增加";
  // 点名称下面的目录区域，选中的也是 PC 通讯电缆
  s.clickAt({cable.x + 30, cable.bottom() - 4});
  ASSERT_EQ(s.model.calls.size(), 1U);
  EXPECT_EQ(s.model.calls[0], "port parallel pclink");
}

TEST(MediaPanelContent, ThePcLinkDirectoryLineReadsNotSetUntilADirectoryIsChosen) {
  Scene s;
  s.model.current.ports.ports = {portRow("parallel", "并口", "printer", {{"printer", "打印机"}, {"pclink", "PC 通讯电缆"}, {"none", "不接"}})};
  s.model.notify();
  s.root.layout({524, 400});
  s.clickAt(centerOf(*s.content->portButtons()[0]));
  ASSERT_TRUE(s.content->portMenu().isOpen());
  const auto* popup = s.content->portMenu().popup();
  ASSERT_EQ(popup->itemCount(), 3U);
  EXPECT_EQ(popup->items()[1].detail, "未设置");
}

TEST(MediaPanelContent, ALongPcLinkDirectoryIsShortenedInTheMiddle) {
  Scene s;
  s.model.current.ports.ports = {portRow("parallel", "并口", "pclink", {{"printer", "打印机"}, {"pclink", "PC 通讯电缆"}, {"none", "不接"}})};
  const std::string path = "D:\\" + std::string(60, 'a') + "\\bbg";
  s.model.current.pcLinkDirectory = path;
  s.model.notify();
  s.root.layout({524, 400});
  s.clickAt(centerOf(*s.content->portButtons()[0]));
  ASSERT_TRUE(s.content->portMenu().isOpen());
  const std::string detail = s.content->portMenu().popup()->items()[1].detail;
  EXPECT_EQ(detail.rfind("D:\\", 0), 0U) << "开头保留盘符";
  EXPECT_NE(detail.find("…"), std::string::npos);
  EXPECT_EQ(detail.substr(detail.size() - 4), "\\bbg") << "末尾保留最后的目录名";
  EXPECT_LT(detail.size(), path.size());
}

TEST(MediaPanelContent, ChoosingADeviceInThePortMenuSwitchesThatPort) {
  Scene s;
  s.model.current.ports.ports = {portRow("pad2", "手柄口 2", "joypad", {{"joypad", "手柄"}, {"mouse", "鼠标"}})};
  s.model.notify();
  s.root.layout({524, 400});
  s.clickAt(centerOf(*s.content->portButtons()[0]));
  ASSERT_TRUE(s.content->portMenu().isOpen());
  s.chooseMenuItem(1);
  ASSERT_EQ(s.model.calls.size(), 1U);
  EXPECT_EQ(s.model.calls[0], "port pad2 mouse");
}

TEST(MediaPanelContent, ChoosingTheModemItemOnlySwitchesThePortWithoutAnySetupButton) {
  FakeMediaModel model;
  ::win32::ui::Root root{::win32::ui::ThemeName::Dark, 1.0};
  root.setContent(std::make_unique<ui::MediaPanelContent>(model));
  model.current.ports.ports = {portRow("pad2", "手柄口 2", "joypad", {{"joypad", "手柄"}, {"modem", "调制解调器"}, {"none", "不接"}})};
  model.notify();
  root.layout({524, 400});
  const auto& ports = static_cast<ui::MediaPanelContent*>(root.content())->portButtons();
  const auto at = centerOf(*ports[0]);
  root.mouseMove(at, 0);
  root.mouseDown(at, ::win32::ui::MouseButton::Left, 0, 0);
  root.mouseUp(at, ::win32::ui::MouseButton::Left, 0);
  auto* popup = dynamic_cast<::win32::ui::MenuPopup*>(root.floatingLayers().back());
  ASSERT_NE(popup, nullptr);
  // 调制解调器一项没有行尾按钮（电话线设置在首选项里），点这一行的右端也是选中
  const ::win32::ui::Rect row = popup->itemRect(1);
  const ::win32::ui::Point item{row.right() - 12, row.y + row.height / 2};
  root.mouseMove(item, 0);
  root.mouseDown(item, ::win32::ui::MouseButton::Left, 0, 0);
  root.mouseUp(item, ::win32::ui::MouseButton::Left, 0);
  ASSERT_EQ(model.calls.size(), 1U);
  EXPECT_EQ(model.calls[0], "port pad2 modem");
}

TEST(MediaPanelContent, ExpansionSlotRowIsHiddenWithoutSlots) {
  Scene s;
  EXPECT_TRUE(s.content->slotButtons().empty());
  EXPECT_FALSE(s.content->expansionRow().visible());
  s.model.current.expansion.slots = {slotRow(1, std::nullopt, {}, false)};
  s.model.notify();
  EXPECT_EQ(s.content->slotButtons().size(), 1U);
  EXPECT_TRUE(s.content->expansionRow().visible());
  s.model.current.expansion.slots.clear();
  s.model.notify();
  EXPECT_TRUE(s.content->slotButtons().empty());
  EXPECT_FALSE(s.content->expansionRow().visible()) << "没有槽时整行隐藏";
}

TEST(MediaPanelContent, ExpansionSlotRowHasOneButtonPerSlotNextToTheDeviceName) {
  Scene s;
  s.model.current.expansion.slots = {slotRow(1, std::nullopt, {}, false), slotRow(2, std::nullopt, {}, false)};
  s.model.notify();
  ASSERT_EQ(s.content->slotButtons().size(), 2U);
  const auto& first = s.content->slotButtons()[0]->bounds();
  const auto& second = s.content->slotButtons()[1]->bounds();
  // 按钮紧跟在设备名后面（左对齐），不在行尾；槽按号从左到右
  EXPECT_LT(first.x, s.content->tape().item->bounds().x + s.content->tape().item->bounds().width / 2);
  EXPECT_GT(second.x, first.x);
}

TEST(MediaPanelContent, ChoosingACardInTheSlotMenuInsertsItIntoThatSlot) {
  Scene s;
  s.model.current.expansion.slots = {slotRow(1, std::nullopt, {builtinCard("printer", "打印机接口卡"), builtinCard("z80", "Z80 卡")}, false)};
  s.model.notify();
  s.clickAt(centerOf(*s.content->slotButtons()[0]));
  ASSERT_TRUE(s.content->slotMenu().isOpen());
  s.chooseMenuItem(1);
  ASSERT_EQ(s.model.calls.size(), 1U);
  EXPECT_EQ(s.model.calls[0], "card 1 builtin:Z80 卡");
}

TEST(MediaPanelContent, TheSlotMenuOffersChoosingARomFileOnlyWhereRomCardsAreAcceptedAndUnplugsTheCard) {
  Scene s;
  const contracts::MediaSlotCard inserted{"rom", "rom", "a.rom"};
  s.model.current.expansion.slots = {slotRow(2, inserted, {inserted, {"rom", "rom", "b.rom"}}, true)};
  s.model.notify();
  s.root.layout({524, 400});
  // 菜单项：两张 ROM 卡、“导入卡 ROM”、“卸载卡”
  s.clickAt(centerOf(*s.content->slotButtons()[0]));
  s.chooseMenuItem(2);
  s.clickAt(centerOf(*s.content->slotButtons()[0]));
  s.chooseMenuItem(3);
  ASSERT_EQ(s.model.calls.size(), 2U);
  EXPECT_EQ(s.model.calls[0], "chooseRom 2");
  EXPECT_EQ(s.model.calls[1], "removeCard 2");
}

TEST(MediaPanelContent, ClickingTheSlotButtonAgainClosesItsMenuAndAnotherSlotButtonSwitchesMenus) {
  Scene s;
  s.model.current.expansion.slots = {slotRow(1, std::nullopt, {builtinCard("printer", "打印机接口卡")}, false), slotRow(2, std::nullopt, {builtinCard("z80", "Z80 卡")}, false)};
  s.model.notify();
  s.root.layout({524, 400});
  s.clickAt(centerOf(*s.content->slotButtons()[0]));
  ASSERT_TRUE(s.content->slotMenu().isOpen());
  s.clickAt(centerOf(*s.content->slotButtons()[0]));
  EXPECT_FALSE(s.content->slotMenu().isOpen()) << "再点同一个按钮关闭菜单";
  s.clickAt(centerOf(*s.content->slotButtons()[0]));
  ASSERT_TRUE(s.content->slotMenu().isOpen());
  s.clickAt(centerOf(*s.content->slotButtons()[1]));
  ASSERT_TRUE(s.content->slotMenu().isOpen()) << "点另一个槽的按钮换成它的菜单";
  EXPECT_EQ(s.content->slotMenu().trigger(), s.content->slotButtons()[1]);
}

TEST(MediaPanelContent, UnpluggingAnEmptySlotIsNotOffered) {
  Scene s;
  s.model.current.expansion.slots = {slotRow(1, std::nullopt, {builtinCard("printer", "打印机接口卡")}, false)};
  s.model.notify();
  s.clickAt(centerOf(*s.content->slotButtons()[0]));
  // 菜单项：打印机接口卡、卸载卡（空槽里置灰）
  s.chooseMenuItem(1);
  EXPECT_TRUE(s.model.calls.empty());
}

TEST(MediaPanelContent, EjectButtonsShareTheRightmostPositionAndButtonColumnsAlign) {
  Scene s;
  const auto& floppyEject = s.content->floppies()[0].eject->bounds();
  const auto& tapeEject = s.content->tape().eject->bounds();
  EXPECT_DOUBLE_EQ(floppyEject.x, tapeEject.x);
  // 磁带机的取出在四个按钮的最右
  EXPECT_GT(tapeEject.x, s.content->tape().stop->bounds().x);
  // 软驱最左的按钮与磁带机的录音按钮同位置（软驱前面有一个按钮宽的空白）
  EXPECT_DOUBLE_EQ(s.content->floppies()[0].writeProtect->bounds().x, s.content->tape().record->bounds().x);
}

TEST(MediaPanelContent, StateColumnsStartAtTheSameLeftEdgeAndTheNameColumnsAreNarrow) {
  Scene s;
  // 子控件顺序：前导、主文字、信息列、操作；软驱一个信息列（状态），磁带机两个（位置、状态）
  const auto& floppyRow = s.content->floppies()[0].item->children();
  const auto& tapeRow = s.content->tape().item->children();
  EXPECT_DOUBLE_EQ(floppyRow[2]->bounds().x, tapeRow[3]->bounds().x);
  EXPECT_DOUBLE_EQ(floppyRow[2]->bounds().width, tapeRow[3]->bounds().width);
  // 三行的设备名列同宽、文件名列左边对齐；设备名列比默认的前导窄
  EXPECT_DOUBLE_EQ(floppyRow[0]->bounds().x + floppyRow[0]->bounds().width, tapeRow[0]->bounds().x + tapeRow[0]->bounds().width);
  EXPECT_DOUBLE_EQ(floppyRow[1]->bounds().x, tapeRow[1]->bounds().x);
  EXPECT_LT(floppyRow[1]->bounds().x, 10 + 96);
  // 磁带机多一个位置列，文件名列比软驱的窄一个位置列加列间距
  EXPECT_DOUBLE_EQ(floppyRow[1]->bounds().width - tapeRow[1]->bounds().width, 72 + 10);
}

TEST(MediaPanelContent, ButtonsFollowTheModel) {
  Scene s;
  const auto& floppy = s.content->floppies()[0];
  EXPECT_TRUE(floppy.insert->enabled());
  EXPECT_FALSE(floppy.eject->enabled());
  EXPECT_FALSE(floppy.writeProtect->enabled());
  EXPECT_TRUE(s.content->tape().play->enabled());
  EXPECT_FALSE(s.content->tape().eject->enabled() || s.content->tape().record->enabled() || s.content->tape().stop->enabled());
  s.model.current.floppies[0].disk = "a.img";
  s.model.current.floppies[0].state = "空闲";
  s.model.current.floppies[0].canEject = true;
  s.model.current.floppies[0].canWriteProtect = true;
  s.model.current.floppies[0].writeProtected = true;
  s.model.current.tape = {"t.wav", "0:03 / 0:10", "播放中", true, false, false, true};
  s.model.notify();
  EXPECT_TRUE(floppy.eject->enabled());
  EXPECT_TRUE(floppy.writeProtect->enabled());
  EXPECT_TRUE(s.content->tape().stop->enabled());
  EXPECT_FALSE(s.content->tape().play->enabled());
}

TEST(MediaPanelContent, APhysicalTapeDeckDisablesItsButtonsAndExplainsWhyInTheirTooltips) {
  Scene s;
  const auto& tape = s.content->tape();
  ASSERT_TRUE(tape.play->tooltip().has_value());
  EXPECT_EQ(tape.play->tooltip()->text, "播放");
  EXPECT_EQ(tape.eject->tooltip()->text, "取出");
  const std::string tip = "磁带机已接入物理设备，磁带功能不可用；在“设置→设备接入”里改回虚拟磁带机后使用";
  s.model.current.tape = {"已接入物理设备：输入 麦克风，输出 不接", "—", "物理设备", false, false, false, false, false, tip};
  s.model.notify();
  EXPECT_FALSE(tape.play->enabled() || tape.record->enabled() || tape.stop->enabled() || tape.eject->enabled());
  for (const auto* button : {tape.play, tape.record, tape.stop, tape.eject}) {
    ASSERT_TRUE(button->tooltip().has_value());
    EXPECT_EQ(button->tooltip()->text, tip);
  }
  s.model.current.tape = {"空", "—", "无磁带", false, true, false, false};
  s.model.notify();
  EXPECT_EQ(tape.play->tooltip()->text, "播放") << "改回虚拟磁带机后恢复按钮自己的名称";
  EXPECT_EQ(tape.stop->tooltip()->text, "停止");
}

TEST(MediaPanelContent, APhysicalTapeDeckLetsYouRecordTheSoundInputAndStopIt) {
  Scene s;
  const auto& tape = s.content->tape();
  const std::string tip = "磁带机已接入物理设备：载入、取出、播放和定位不可用";
  s.model.current.tape = {"已接入物理设备：输入 麦克风，输出 不接", "—", "物理设备", false, false, true, false, false, tip};
  s.model.notify();
  EXPECT_FALSE(tape.play->enabled() || tape.stop->enabled() || tape.eject->enabled());
  EXPECT_TRUE(tape.record->enabled());
  EXPECT_EQ(tape.record->tooltip()->text, "录音：把声音输入保存成 WAV 文件");
  EXPECT_EQ(tape.stop->tooltip()->text, tip) << "没在录时停止置灰，提示是原因";
  s.click(*tape.record);
  EXPECT_EQ(s.model.calls.back(), "tapeRecord");

  s.model.current.tape = {"已接入物理设备：输入 麦克风，输出 不接", "0:12", "录音中", false, false, false, true, false, tip};
  s.model.notify();
  EXPECT_FALSE(tape.record->enabled());
  EXPECT_TRUE(tape.stop->enabled());
  EXPECT_EQ(tape.stop->tooltip()->text, "停止录音并保存文件");
  s.click(*tape.stop);
  EXPECT_EQ(s.model.calls.back(), "tapeStop");
}

TEST(MediaPanelContent, ClickingButtonsCallsTheModel) {
  Scene s;
  s.model.current.floppies[0].canEject = true;
  s.model.current.floppies[0].canWriteProtect = true;
  s.model.current.tape = {"t.wav", "0:00", "已停止", true, true, true, false};
  s.model.notify();
  const auto& floppy = s.content->floppies()[0];
  s.click(*floppy.insert);
  s.click(*floppy.eject);
  s.click(*floppy.writeProtect);
  s.click(*s.content->tape().eject);
  s.click(*s.content->tape().play);
  s.click(*s.content->tape().record);
  EXPECT_EQ(s.model.calls, (std::vector<std::string>{"insert 0", "eject 0", "protect 0 on", "tapeEject", "tapePlay", "tapeRecord"}));
  // 已经写保护时再点就是取消
  s.model.current.floppies[0].writeProtected = true;
  s.model.notify();
  s.click(*floppy.writeProtect);
  EXPECT_EQ(s.model.calls.back(), "protect 0 off");
}

TEST(MediaPanelContent, ReadsEvery500MillisecondsWhileShown) {
  Scene s;
  const int before = s.model.refreshes;
  const auto pending = s.root.pendingTimers();
  ASSERT_EQ(pending.size(), 1U);
  s.root.fireTimer(pending[0]);
  EXPECT_EQ(s.model.refreshes, before + 1);
  // 读完立刻排下一次
  EXPECT_EQ(s.root.pendingTimers().size(), 1U);
}

TEST(MediaPanelContent, UnsubscribesWhenDestroyed) {
  Scene s;
  EXPECT_EQ(s.model.handlers.size(), 1U);
  s.root.setContent(std::make_unique<::win32::ui::Widget>());
  EXPECT_TRUE(s.model.handlers.empty());
  EXPECT_TRUE(s.root.pendingTimers().empty());
}

TEST(MediaPanelContent, ThePositionColumnOpensTheTimelineOnlyWhileTheModelAllowsIt) {
  Scene s;
  s.clickAt(s.positionCell());
  EXPECT_EQ(s.content->timelinePopup(), nullptr) << "没有磁带时位置列不可点击";
  s.loadAnalyzedTape();
  s.clickAt(s.positionCell());
  ASSERT_NE(s.content->timelinePopup(), nullptr);
  EXPECT_TRUE(s.content->timelinePopup()->isOpen());
  const ::win32::ui::Rect popupBox = s.content->timelinePopup()->bounds();
  const ::win32::ui::Rect row = s.content->tape().item->bounds();
  EXPECT_TRUE(popupBox.bottom() <= row.y || popupBox.y >= row.bottom()) << "弹层不盖住这一行（上方放不下时翻到下方）";
  s.clickAt(s.positionCell());
  EXPECT_FALSE(s.content->timelinePopup()->isOpen()) << "再点一次位置列关闭";
}

TEST(MediaPanelContent, ReleasingOnTheTimelineSeeksTheTapeAndEscapeCloses) {
  Scene s;
  s.loadAnalyzedTape();
  s.clickAt(s.positionCell());
  ::win32::ui::TimelinePopup* popup = s.content->timelinePopup();
  ASSERT_TRUE(popup != nullptr && popup->isOpen());
  const ::win32::ui::Rect plot = popup->plotRect();
  const ::win32::ui::Point at{plot.x + plot.width / 4, plot.y + plot.height / 2};
  s.root.mouseMove(at, 0);
  s.root.mouseDown(at, ::win32::ui::MouseButton::Left, 0, 0);
  EXPECT_TRUE(s.model.seeks.empty());
  s.root.mouseUp(at, ::win32::ui::MouseButton::Left, 0);
  ASSERT_EQ(s.model.seeks.size(), 1U);
  EXPECT_NEAR(s.model.seeks[0], 25.0, 0.2);
  s.root.keyDown(0x1B, 0, false);
  EXPECT_FALSE(popup->isOpen());
}

TEST(MediaPanelContent, TheTimelineFollowsTheModelAndClosesWhenTheTapeCannotBeSoughtAnymore) {
  Scene s;
  s.loadAnalyzedTape();
  s.clickAt(s.positionCell());
  ::win32::ui::TimelinePopup* popup = s.content->timelinePopup();
  ASSERT_TRUE(popup != nullptr && popup->isOpen());
  // 分析中：只有说明文字，播放头与时长仍然有
  s.model.timeline.ready = false;
  s.model.timeline.notice = "分析中 40%";
  s.model.timeline.position = 50;
  s.model.notify();
  EXPECT_TRUE(popup->isOpen());
  // 开始录音（或取出磁带）后不能定位：弹层关闭
  s.model.timeline.available = false;
  s.model.current.tape.canOpenTimeline = false;
  s.model.notify();
  EXPECT_FALSE(popup->isOpen());
}

TEST(MediaPanelContent, TheTimelineClosesWithThePanel) {
  Scene s;
  s.loadAnalyzedTape();
  s.clickAt(s.positionCell());
  ASSERT_TRUE(s.content->timelinePopup()->isOpen());
  s.root.setContent(std::make_unique<::win32::ui::Widget>());
  EXPECT_TRUE(s.model.handlers.empty());
  // 面板内容卸载后弹层不再留在窗口上：点击任意处不会崩溃
  s.root.mouseDown({300, 100}, ::win32::ui::MouseButton::Left, 0, 0);
  s.root.mouseUp({300, 100}, ::win32::ui::MouseButton::Left, 0);
}

/** 打印机弹出面板的内容，直接放在根容器里（宽 320）。 */
struct PrinterScene {
  FakeMediaModel model;
  ::win32::ui::Root root{::win32::ui::ThemeName::Dark, 1.0};
  ui::PrinterPopupContent* content{nullptr};

  PrinterScene() {
    auto created = std::make_unique<ui::PrinterPopupContent>(model);
    content = created.get();
    root.setContent(std::move(created));
    root.layout({320, 260});
  }

  void click(const ::win32::ui::Widget& widget) {
    const auto& box = widget.bounds();
    const ::win32::ui::Point at{box.x + box.width / 2, box.y + box.height / 2};
    root.mouseMove(at, 0);
    root.mouseDown(at, ::win32::ui::MouseButton::Left, 0, 0);
    root.mouseUp(at, ::win32::ui::MouseButton::Left, 0);
  }
};

TEST(PrinterPopupContent, ShowsTheChoicesAndTheStateFromTheModel) {
  PrinterScene s;
  EXPECT_EQ(s.content->modelChoice().value(), "pins9");
  EXPECT_EQ(s.content->formatChoice().value(), "png");
  EXPECT_FALSE(s.content->wideSwitch().enabled()) << "没接 24 针打印机时不能选宽行纸";
  EXPECT_FALSE(s.content->ejectButton().enabled());
  EXPECT_EQ(s.content->stateText().text(), "状态：未接");
  EXPECT_EQ(s.content->pagesText().text(), "还没有输出");
  s.model.current.printer = {"pins24", "pdf", true, true, "停在撕纸位置", "已输出 2 页", "最近一页：p.png", true};
  s.model.notify();
  EXPECT_EQ(s.content->modelChoice().value(), "pins24");
  EXPECT_EQ(s.content->formatChoice().value(), "pdf");
  EXPECT_TRUE(s.content->wideSwitch().enabled());
  EXPECT_TRUE(s.content->wideSwitch().checked());
  EXPECT_TRUE(s.content->ejectButton().enabled());
  EXPECT_EQ(s.content->stateText().text(), "状态：停在撕纸位置");
  EXPECT_EQ(s.content->lastFileText().text(), "最近一页：p.png");
}

TEST(PrinterPopupContent, TheNaturalWidthFollowsTheFixedPartsAndNotTheChangingFileName) {
  PrinterScene s;
  const double before = s.content->measure({0, 0}).width;
  EXPECT_GT(before, 100);
  EXPECT_LT(before, 260);
  s.model.current.printer = {"pins24", "png", true, true, "打印中", "已输出 2 页", "最近一页：一个非常非常非常非常长的文件名.png", true};
  s.model.notify();
  EXPECT_DOUBLE_EQ(s.content->measure({0, 0}).width, before);
}

TEST(PrinterPopupContent, OperationsGoToTheModel) {
  PrinterScene s;
  s.model.current.printer = {"pins24", "png", false, true, "打印中", "已输出 1 页", "最近一页：p.png", true};
  s.model.notify();
  s.click(s.content->wideSwitch());
  s.click(s.content->ejectButton());
  s.click(s.content->directoryButton());
  EXPECT_EQ(s.model.calls, (std::vector<std::string>{"wide on", "ejectPaper", "printerDirectory"}));
}

TEST(PrinterPopupContent, TheModelChoiceFillsThePanelWidth) {
  PrinterScene s;
  EXPECT_DOUBLE_EQ(s.content->modelChoice().bounds().width, s.content->bounds().width) << "型号分段单选自适应面板宽度";
}

TEST(PrinterPopupContent, ChoosingPdfGoesToTheModel) {
  PrinterScene s;
  // 圆点横排单选按内容定宽：点最右端里面就是第二项（PDF 文件）的行
  const auto& box = s.content->formatChoice().bounds();
  const ::win32::ui::Point at{box.x + box.width - 4, box.y + box.height / 2};
  s.root.mouseMove(at, 0);
  s.root.mouseDown(at, ::win32::ui::MouseButton::Left, 0);
  s.root.mouseUp(at, ::win32::ui::MouseButton::Left, 0);
  EXPECT_EQ(s.model.calls, (std::vector<std::string>{"format pdf"}));
}

TEST(PrinterPopupContent, UnsubscribesWhenDestroyed) {
  PrinterScene s;
  EXPECT_FALSE(s.model.handlers.empty());
  s.root.setContent(std::make_unique<::win32::ui::Widget>());
  EXPECT_TRUE(s.model.handlers.empty());
}

}  // namespace
}  // namespace ember::win32
