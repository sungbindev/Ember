/*
 * ------------------------------------------------------------------------
 * 名称：devices-content-test.cpp
 * 说明：设备接入对话框内容的测试：读取前没有内容、读取失败显示说明、虚拟设备时只有接入方式、物理设备时出现声音输入与声音输出两个下拉框并取自模型、点单选与选下拉项转发给模型、显示时与展开下拉框之前读设备列表、展开着时设备列表变了原地换选项、模型变回（保存失败）时控件跟着回去、最小尺寸、销毁后取消订阅。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-07
 * 备注：用控件库的离屏根容器测试，模型是假的；点击用根容器的事件，缩放 1.0。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "contracts/devices/device-settings-model.hpp"
#include "win32/ui/root.hpp"
#include "ui/devices/device-settings-content.hpp"

namespace ember::win32 {
namespace {

/** 假的设备接入模型：记下操作，内容由测试直接改。 */
class FakeDeviceSettings final : public contracts::DeviceSettingsModel {
 public:
  contracts::DeviceSettingsView current;
  std::vector<std::string> calls;
  std::map<int, std::function<void()>> handlers;
  int refreshes{0};

  [[nodiscard]] contracts::DeviceSettingsView view() const override { return current; }
  void setTapePhysical(bool physical) override { calls.push_back(physical ? "physical" : "virtual"); }
  void setTapeInput(const std::string& deviceId) override { calls.push_back("input [" + deviceId + "]"); }
  void setTapeOutput(const std::string& deviceId) override { calls.push_back("output [" + deviceId + "]"); }
  void refreshDevices() override { ++refreshes; }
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

contracts::DeviceSettingsView readyView(bool physical) {
  contracts::DeviceSettingsView view;
  view.load = contracts::DeviceSettingsLoad::Ready;
  view.tape.physical = physical;
  view.tape.description = physical ? "物理设备的说明" : "虚拟设备的说明";
  view.tape.inputs = {{"in-1", "麦克风 (集成声卡)"}, {"in-2", "线路输入 (USB 声卡)"}};
  view.tape.outputs = {{"out-1", "扬声器 (集成声卡)"}, {"out-2", "耳机 (USB 声卡)"}};
  return view;
}

struct Scene {
  // 模型要比根容器活得久：控件销毁时还要取消订阅
  FakeDeviceSettings model;
  ::win32::ui::Root root{::win32::ui::ThemeName::Dark, 1.0};
  ui::DeviceSettingsContent* content{nullptr};

  explicit Scene(contracts::DeviceSettingsView view = readyView(false)) {
    model.current = std::move(view);
    auto created = std::make_unique<ui::DeviceSettingsContent>(model);
    content = created.get();
    root.setContent(std::move(created));
    root.layout({500, 400});
  }

  void clickAt(::win32::ui::Point at) {
    root.mouseMove(at, 0);
    root.mouseDown(at, ::win32::ui::MouseButton::Left, 0, 0);
    root.mouseUp(at, ::win32::ui::MouseButton::Left, 0);
  }

  void click(const ::win32::ui::Widget& widget) {
    const auto& box = widget.bounds();
    clickAt({box.x + box.width / 2, box.y + box.height / 2});
  }

  /** 单选组里的第 index 项（0 虚拟设备、1 物理设备）：上下排列，每行 24 高、行距 6。 */
  void clickSource(int index) {
    const auto& box = content->tapeSource().bounds();
    clickAt({box.x + 20, box.y + index * 30.0 + 12});
  }

  void relayout() { root.layout({500, 400}); }

  [[nodiscard]] ::win32::ui::Point optionCenter(const ::win32::ui::Select& select, std::size_t index) const {
    const auto row = select.optionRect(index);
    EXPECT_TRUE(row.has_value());
    return row ? ::win32::ui::Point{row->x + row->width / 2, row->y + row->height / 2} : ::win32::ui::Point{};
  }
};

TEST(DeviceSettingsContent, ShowsNothingBeforeTheDataIsRead) {
  contracts::DeviceSettingsView loading;
  Scene s(loading);
  EXPECT_FALSE(s.content->tapeField().visible());
  EXPECT_FALSE(s.content->inputField().visible());
  EXPECT_FALSE(s.content->outputField().visible());
  EXPECT_FALSE(s.content->failedState().visible());
}

TEST(DeviceSettingsContent, AReadFailureShowsTheMessageOnly) {
  contracts::DeviceSettingsView failed;
  failed.load = contracts::DeviceSettingsLoad::Failed;
  failed.message = "核心未启动";
  Scene s(failed);
  EXPECT_TRUE(s.content->failedState().visible());
  EXPECT_FALSE(s.content->tapeField().visible());
  s.model.current = readyView(false);
  s.model.notify();
  EXPECT_FALSE(s.content->failedState().visible());
  EXPECT_TRUE(s.content->tapeField().visible());
}

TEST(DeviceSettingsContent, AVirtualDeckShowsOnlyTheSourceChoice) {
  Scene s;
  EXPECT_TRUE(s.content->tapeField().visible());
  EXPECT_EQ(s.content->tapeSource().value(), "virtual");
  EXPECT_FALSE(s.content->inputField().visible());
  EXPECT_FALSE(s.content->outputField().visible());
}

TEST(DeviceSettingsContent, APhysicalDeckShowsTheTwoDropdownsWithTheModelsSelection) {
  auto view = readyView(true);
  view.tape.input = "in-2";
  Scene s(view);
  EXPECT_EQ(s.content->tapeSource().value(), "physical");
  EXPECT_TRUE(s.content->inputField().visible());
  EXPECT_TRUE(s.content->outputField().visible());
  EXPECT_EQ(s.content->input().value(), "in-2");
  EXPECT_EQ(s.content->output().value(), "") << "不接";
  s.click(s.content->input());
  ASSERT_TRUE(s.content->input().open());
  EXPECT_TRUE(s.content->input().optionRect(2).has_value()) << "“不接”加两个设备";
  EXPECT_FALSE(s.content->input().optionRect(3).has_value());
}

TEST(DeviceSettingsContent, TheModelChangingTheModeShowsOrHidesTheDropdowns) {
  Scene s;
  s.model.current = readyView(true);
  s.model.notify();
  EXPECT_TRUE(s.content->inputField().visible());
  EXPECT_EQ(s.content->tapeSource().value(), "physical");
  s.model.current = readyView(false);
  s.model.notify();
  EXPECT_FALSE(s.content->inputField().visible());
  EXPECT_EQ(s.content->tapeSource().value(), "virtual");
}

TEST(DeviceSettingsContent, ClickingTheSourceChoiceIsForwardedToTheModel) {
  Scene s;
  s.relayout();
  s.clickSource(1);
  EXPECT_EQ(s.model.calls, (std::vector<std::string>{"physical"}));
  s.model.current = readyView(true);
  s.model.notify();
  s.relayout();
  s.clickSource(0);
  EXPECT_EQ(s.model.calls.back(), "virtual");
}

TEST(DeviceSettingsContent, ChoosingADeviceIsForwardedToTheModel) {
  Scene s(readyView(true));
  s.click(s.content->input());
  ASSERT_TRUE(s.content->input().open());
  s.clickAt(s.optionCenter(s.content->input(), 2));
  EXPECT_EQ(s.model.calls, (std::vector<std::string>{"input [in-2]"}));
  s.click(s.content->output());
  ASSERT_TRUE(s.content->output().open());
  s.clickAt(s.optionCenter(s.content->output(), 1));
  EXPECT_EQ(s.model.calls.back(), "output [out-1]");
  // 选“不接”
  s.model.current.tape.output = "out-1";
  s.model.notify();
  s.click(s.content->output());
  ASSERT_TRUE(s.content->output().open());
  s.clickAt(s.optionCenter(s.content->output(), 0));
  EXPECT_EQ(s.model.calls.back(), "output []");
}

TEST(DeviceSettingsContent, TheDeviceListIsReadWhenShownAndBeforeEveryExpand) {
  Scene s(readyView(true));
  EXPECT_EQ(s.model.refreshes, 1) << "对话框显示时读一次";
  s.click(s.content->input());
  EXPECT_EQ(s.model.refreshes, 2);
  ASSERT_TRUE(s.content->input().open());
  s.click(s.content->input());
  EXPECT_FALSE(s.content->input().open());
  s.click(s.content->output());
  EXPECT_EQ(s.model.refreshes, 3);
}

TEST(DeviceSettingsContent, ANewDeviceListWhileADropdownIsOpenReplacesTheOptionsInPlace) {
  Scene s(readyView(true));
  s.click(s.content->input());
  ASSERT_TRUE(s.content->input().open());
  s.model.current.tape.inputs.push_back({"in-3", "新插上的声卡"});
  s.model.notify();
  ASSERT_TRUE(s.content->input().open()) << "列表是展开之后才读到的，弹层继续展开";
  EXPECT_TRUE(s.content->input().optionRect(3).has_value()) << "“不接”加三个设备";
}

TEST(DeviceSettingsContent, ASavedSettingThatFailedGoesBackToTheCoresContent) {
  Scene s(readyView(true));
  s.model.current.tape.input = "in-1";
  s.model.notify();
  EXPECT_EQ(s.content->input().value(), "in-1");
  // 用户选了另一项，保存失败后模型通知（内容没变），控件回到核心的内容
  s.click(s.content->input());
  s.clickAt(s.optionCenter(s.content->input(), 2));
  EXPECT_EQ(s.content->input().value(), "in-2");
  s.model.notify();
  EXPECT_EQ(s.content->input().value(), "in-1");
}

TEST(DeviceSettingsContent, TheMinimumSizeFitsEverythingEvenWhileTheDropdownsAreHidden) {
  Scene s;
  const ::win32::ui::Size hidden = s.content->minimumSize();
  EXPECT_GE(hidden.width, 420.0);
  EXPECT_GT(hidden.height, 0.0);
  EXPECT_FALSE(s.content->inputField().visible()) << "只是估算，不改变显示";
  Scene shown(readyView(true));
  const ::win32::ui::Size full = shown.content->minimumSize();
  EXPECT_DOUBLE_EQ(full.width, hidden.width);
  EXPECT_NEAR(full.height, hidden.height, 0.5) << "高度按下拉框都显示算，两种状态一样";
}

TEST(DeviceSettingsContent, DestroyingTheContentUnsubscribesFromTheModel) {
  FakeDeviceSettings model;
  model.current = readyView(false);
  {
    ::win32::ui::Root root{::win32::ui::ThemeName::Dark, 1.0};
    root.setContent(std::make_unique<ui::DeviceSettingsContent>(model));
    root.layout({500, 400});
    EXPECT_EQ(model.handlers.size(), 1U);
  }
  EXPECT_TRUE(model.handlers.empty());
}

}  // namespace
}  // namespace ember::win32
