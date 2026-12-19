/*
 * ------------------------------------------------------------------------
 * 名称：devices-logic-test.cpp
 * 说明：设备接入模块逻辑的测试：纯规则（接入设置与设备列表的读取、setAttachment 参数、下拉框选项与提示、磁带机一项的内容）、设备接入控制器（读取、刷新设备列表、换接入方式、选声音输入与输出、保存失败的通知、事件、核心重启、断开）与设备接入模块的登记项。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-07
 * 备注：控制器用假核心与假外壳，请求同步回复。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include "logic/devices/device-rules.hpp"
#include "logic/devices/device-settings-controller.hpp"
#include "logic/devices/devices-module.hpp"
#include "support/fakes.hpp"

namespace ember::win32 {
namespace {

using contracts::CoreReply;
using contracts::DeviceSettingsLoad;
using logic::AudioDeviceInfo;
using logic::AudioEndpoint;
using nlohmann::json;

json endpointJson(const std::string& id, const std::string& name) { return {{"id", id}, {"name", name}}; }

json tapeJson(const std::string& source, const json& input = nullptr, const json& output = nullptr, bool inputConnected = false, bool outputConnected = false) {
  json tape = {{"source", source}, {"inputConnected", inputConnected}, {"outputConnected", outputConnected}};
  if (!input.is_null()) tape["input"] = input;
  if (!output.is_null()) tape["output"] = output;
  return tape;
}

json deviceListJson(const std::vector<AudioDeviceInfo>& devices) {
  json list = json::array();
  for (const auto& device : devices) list.push_back({{"id", device.id}, {"name", device.name}, {"isDefault", device.isDefault}, {"available", device.available}});
  return {{"devices", list}};
}

const std::vector<AudioDeviceInfo> kInputs{{"in-1", "麦克风 (集成声卡)", true}, {"in-2", "线路输入 (USB 声卡)", false}};
const std::vector<AudioDeviceInfo> kOutputs{{"out-1", "扬声器 (集成声卡)", true}, {"out-2", "耳机 (USB 声卡)", false}};

TEST(DeviceRules, ParsesTheTapeAttachmentAndIgnoresBadShapes) {
  const auto attachment = logic::parseTapeAttachment(tapeJson("physical", endpointJson("in-1", "麦克风"), nullptr, true, false));
  ASSERT_TRUE(attachment.has_value());
  EXPECT_TRUE(attachment->physical);
  EXPECT_EQ(attachment->input, (AudioEndpoint{"in-1", "麦克风"}));
  EXPECT_FALSE(attachment->output.has_value());
  EXPECT_TRUE(attachment->inputConnected);
  EXPECT_FALSE(attachment->outputConnected);
  EXPECT_FALSE(logic::parseTapeAttachment(tapeJson("virtual"))->physical);
  EXPECT_FALSE(logic::parseTapeAttachment(json::object()).has_value());
  EXPECT_FALSE(logic::parseTapeAttachment(json::array()).has_value());
  EXPECT_FALSE(logic::parseTapeAttachment({{"source", "tape-recorder"}}).has_value());
  const auto unnamed = logic::parseTapeAttachment(tapeJson("physical", endpointJson("", "没有标识")));
  ASSERT_TRUE(unnamed.has_value());
  EXPECT_FALSE(unnamed->input.has_value()) << "标识为空的设备按没有选处理";
}

TEST(DeviceRules, ParsesTheDeviceListInTheCoresOrder) {
  const auto devices = logic::parseDeviceList(deviceListJson(kInputs));
  ASSERT_TRUE(devices.has_value());
  ASSERT_EQ(devices->size(), 2U);
  EXPECT_EQ((*devices)[0], kInputs[0]);
  EXPECT_TRUE((*devices)[0].isDefault);
  EXPECT_EQ((*devices)[1].name, "线路输入 (USB 声卡)");
  EXPECT_TRUE(logic::parseDeviceList(deviceListJson({}))->empty());
  EXPECT_FALSE(logic::parseDeviceList(json::object()).has_value());
  EXPECT_FALSE(logic::parseDeviceList({{"devices", "x"}}).has_value());
  const auto skipped = logic::parseDeviceList({{"devices", json::array({json{{"name", "没有标识"}}, json{{"id", "a"}, {"name", "有标识"}}, 5})}});
  ASSERT_TRUE(skipped.has_value());
  ASSERT_EQ(skipped->size(), 1U);
  EXPECT_EQ((*skipped)[0].id, "a");
}

TEST(DeviceRules, DisabledOrUnpluggedDevicesAreListedWithAMarkAndExplainedWhenSelected) {
  const std::vector<AudioDeviceInfo> devices{{"in-1", "麦克风 (集成声卡)", true, true}, {"in-off", "立体声混音 (集成声卡)", false, false}};
  const auto parsed = logic::parseDeviceList(deviceListJson(devices));
  ASSERT_TRUE(parsed.has_value());
  EXPECT_TRUE((*parsed)[0].available);
  EXPECT_FALSE((*parsed)[1].available);
  EXPECT_TRUE(logic::parseDeviceList({{"devices", json::array({json{{"id", "a"}, {"name", "旧核心没有 available"}}})}})->at(0).available) << "没有这一项按可用处理";
  const auto choices = logic::buildChoices(std::nullopt, devices);
  ASSERT_EQ(choices.size(), 2U);
  EXPECT_EQ(choices[1].label, "立体声混音 (集成声卡)（已禁用或未插入）");
  const AudioEndpoint selected{"in-off", "立体声混音 (集成声卡)"};
  EXPECT_EQ(logic::buildChoices(selected, devices).size(), 2U) << "已选的设备在列表里时不重复";
  EXPECT_EQ(logic::buildHint("声音输入", selected, devices, "", false, true), "所选的声音输入设备已禁用或没有插入，在系统的声音设置里启用或插好后会自动接入。");
  EXPECT_EQ(logic::buildHint("声音输入", std::nullopt, {{"in-off", "x", false, false}}, "", false, true), "没有可用的声音输入设备") << "只有不可用的设备时也算没有可用的";
}

TEST(DeviceRules, ADeviceTheSystemCannotUseIsMarkedWithItsReasonInsteadOfDisabledOrUnplugged) {
  const json list = {{"devices", json::array({json{{"id", "mic"}, {"name", "麦克风"}, {"isDefault", true}, {"available", true}},
                                               json{{"id", "loopback:other-processes"}, {"name", "系统播放声音（不含 Ember 自己的声音）"}, {"isDefault", false}, {"available", false}, {"unavailableReason", "需要 Windows 11"}}})}};
  const auto devices = logic::parseDeviceList(list);
  ASSERT_TRUE(devices.has_value());
  EXPECT_EQ((*devices)[1].unavailableReason, "需要 Windows 11");
  EXPECT_TRUE((*devices)[0].unavailableReason.empty());
  const auto choices = logic::buildChoices(std::nullopt, *devices);
  EXPECT_EQ(choices[1].label, "系统播放声音（不含 Ember 自己的声音）（需要 Windows 11）");
  const AudioEndpoint selected{"loopback:other-processes", "系统播放声音（不含 Ember 自己的声音）"};
  EXPECT_EQ(logic::buildHint("声音输入", selected, *devices, "", false, true), "所选的声音输入设备需要 Windows 11，当前系统用不了。");
}

TEST(DeviceRules, SettingParamsReplaceTheWholeTapeSetting) {
  EXPECT_EQ(logic::tapeSettingParams(false, std::nullopt, std::nullopt), (json{{"tape", {{"source", "virtual"}}}}));
  EXPECT_EQ(logic::tapeSettingParams(true, AudioEndpoint{"in-1", "麦克风"}, AudioEndpoint{"out-1", "扬声器"}),
            (json{{"tape", {{"source", "physical"}, {"input", {{"id", "in-1"}, {"name", "麦克风"}}}, {"output", {{"id", "out-1"}, {"name", "扬声器"}}}}}}));
  EXPECT_FALSE(logic::tapeSettingParams(true, AudioEndpoint{"in-1", "麦克风"}, std::nullopt)["tape"].contains("output"));
}

TEST(DeviceRules, ChoicesListEveryAvailableDeviceAndPutAMissingSelectionFirst) {
  const auto plain = logic::buildChoices(std::nullopt, kInputs);
  ASSERT_EQ(plain.size(), 2U);
  EXPECT_EQ(plain[0].value, "in-1");
  EXPECT_EQ(plain[0].label, "麦克风 (集成声卡)");
  EXPECT_EQ(logic::buildChoices(AudioEndpoint{"in-2", "线路输入 (USB 声卡)"}, kInputs).size(), 2U) << "所选的设备在列表里时不重复";
  const auto missing = logic::buildChoices(AudioEndpoint{"gone", "拔掉的声卡"}, kInputs);
  ASSERT_EQ(missing.size(), 3U);
  EXPECT_EQ(missing[0].value, "gone");
  EXPECT_EQ(missing[0].label, "拔掉的声卡（未连接）");
  EXPECT_EQ(missing[1].value, "in-1");
  EXPECT_TRUE(logic::buildChoices(std::nullopt, {}).empty());
}

TEST(DeviceRules, HintsExplainWhatIsWrongWithTheDeviceList) {
  const AudioEndpoint selected{"in-1", "麦克风 (集成声卡)"};
  EXPECT_EQ(logic::buildHint("声音输入", std::nullopt, {}, "", false, true), "没有可用的声音输入设备");
  EXPECT_TRUE(logic::buildHint("声音输入", std::nullopt, kInputs, "", false, true).empty());
  EXPECT_TRUE(logic::buildHint("声音输入", selected, kInputs, "", true, true).empty());
  EXPECT_EQ(logic::buildHint("声音输出", AudioEndpoint{"gone", "x"}, kOutputs, "", false, true), "所选的声音输出设备没有连接，接上后会自动接入。");
  EXPECT_EQ(logic::buildHint("声音输入", selected, kInputs, "", false, true), "所选的声音输入设备无法打开，可能被其他程序占用。");
  EXPECT_TRUE(logic::buildHint("声音输入", selected, kInputs, "", false, false).empty()) << "虚拟设备时不提示打不开";
  EXPECT_EQ(logic::buildHint("声音输入", selected, kInputs, "系统的声音服务没有响应", true, true), "无法列出声音输入设备：系统的声音服务没有响应");
}

TEST(DeviceRules, TheTapeViewShowsTheModeTheDescriptionAndTheChoices) {
  const auto empty = logic::buildTapeView(std::nullopt, {}, "", {}, "");
  EXPECT_FALSE(empty.physical);
  EXPECT_NE(empty.description.find("声音文件"), std::string::npos) << "还没读到接入设置时按虚拟设备显示";
  logic::TapeAttachment attachment;
  attachment.physical = true;
  attachment.input = AudioEndpoint{"in-2", "线路输入 (USB 声卡)"};
  attachment.inputConnected = true;
  const auto view = logic::buildTapeView(attachment, kInputs, "", kOutputs, "");
  EXPECT_TRUE(view.physical);
  EXPECT_NE(view.description.find("不能载入磁带"), std::string::npos);
  EXPECT_EQ(view.input, "in-2");
  EXPECT_EQ(view.inputs.size(), 2U);
  EXPECT_TRUE(view.output.empty()) << "不接";
  EXPECT_EQ(view.outputs.size(), 2U);
  EXPECT_TRUE(view.inputHint.empty());
  EXPECT_TRUE(view.outputHint.empty());
}

/** 带假核心的设备接入控制器；核心把收到的设置原样存下并回复。 */
struct DeviceFixture {
  test::FakeCoreGateway core;
  test::FakeBroker broker{core};
  test::FakeShellApi shell;
  logic::DeviceSettingsController controller{broker, core};
  std::function<void()> detach;
  std::function<void()> unsubscribe;
  int changes{0};

  DeviceFixture() {
    reply("devices.getAttachments", {{"tape", tapeJson("virtual")}});
    core.replies["devices.setAttachment"] = [this](const json& params) {
      json tape = params["tape"];
      tape["inputConnected"] = tape.contains("input");
      tape["outputConnected"] = tape.contains("output");
      return CoreReply::success({{"tape", tape}});
    };
    core.replies["devices.list"] = [](const json& params) { return CoreReply::success(deviceListJson(params["kind"] == "audioInput" ? kInputs : kOutputs)); };
    unsubscribe = controller.subscribe([this] { ++changes; });
  }

  void attach() { detach = controller.attach(shell); }
  void reply(const std::string& name, const json& result) {
    core.replies[name] = [result](const json&) { return CoreReply::success(result); };
  }
  [[nodiscard]] int count(const std::string& name) const {
    int total = 0;
    for (const auto& call : core.calls) total += call.name == name ? 1 : 0;
    return total;
  }
  [[nodiscard]] const test::FakeCoreGateway::Call* last(const std::string& name) const {
    for (auto it = core.calls.rbegin(); it != core.calls.rend(); ++it) {
      if (it->name == name) return &*it;
    }
    return nullptr;
  }
};

TEST(DeviceSettingsController, LoadsTheAttachmentAndListsBothKindsOfAudioDevices) {
  DeviceFixture f;
  EXPECT_EQ(f.controller.view().load, DeviceSettingsLoad::Loading);
  f.attach();
  const auto view = f.controller.view();
  EXPECT_EQ(view.load, DeviceSettingsLoad::Ready);
  EXPECT_FALSE(view.tape.physical);
  EXPECT_EQ(f.count("devices.getAttachments"), 1);
  ASSERT_EQ(f.count("devices.list"), 2);
  EXPECT_EQ(view.tape.inputs.size(), 2U) << "集成声卡与 USB 声卡都列出";
  EXPECT_EQ(view.tape.outputs.size(), 2U);
  EXPECT_EQ(view.tape.inputs[1].label, "线路输入 (USB 声卡)");
  EXPECT_GE(f.changes, 1);
}

TEST(DeviceSettingsController, ReadFailureShowsTheCoreMessageAndRetriesWhenTheCoreIsReady) {
  DeviceFixture f;
  f.core.replies["devices.getAttachments"] = [](const json&) { return CoreReply::failure("core.unavailable", "核心未启动"); };
  f.attach();
  EXPECT_EQ(f.controller.view().load, DeviceSettingsLoad::Failed);
  EXPECT_EQ(f.controller.view().message, "核心未启动");
  EXPECT_EQ(f.count("devices.list"), 0) << "读不到接入设置时不读设备列表";
  f.reply("devices.getAttachments", {{"tape", tapeJson("virtual")}});
  f.core.setState(contracts::CoreState::Running);
  EXPECT_EQ(f.controller.view().load, DeviceSettingsLoad::Ready);
}

TEST(DeviceSettingsController, SwitchingToPhysicalKeepsTheChosenDevicesAndShowsTheSavedResult) {
  DeviceFixture f;
  f.reply("devices.getAttachments", {{"tape", tapeJson("virtual", endpointJson("in-1", "麦克风 (集成声卡)"))}});
  f.attach();
  f.controller.setTapePhysical(true);
  ASSERT_NE(f.last("devices.setAttachment"), nullptr);
  EXPECT_EQ(f.last("devices.setAttachment")->params, (json{{"tape", {{"source", "physical"}, {"input", {{"id", "in-1"}, {"name", "麦克风 (集成声卡)"}}}}}}));
  const auto view = f.controller.view();
  EXPECT_TRUE(view.tape.physical);
  EXPECT_EQ(view.tape.input, "in-1");
  f.controller.setTapePhysical(false);
  EXPECT_EQ(f.last("devices.setAttachment")->params["tape"]["source"], "virtual");
  EXPECT_EQ(f.last("devices.setAttachment")->params["tape"]["input"]["id"], "in-1") << "切回虚拟时选择原样保留";
  EXPECT_FALSE(f.controller.view().tape.physical);
}

TEST(DeviceSettingsController, ChoosingAnInputOrOutputSendsTheWholeSettingWithTheDeviceName) {
  DeviceFixture f;
  f.reply("devices.getAttachments", {{"tape", tapeJson("physical")}});
  f.attach();
  f.controller.setTapeInput("in-2");
  EXPECT_EQ(f.last("devices.setAttachment")->params, (json{{"tape", {{"source", "physical"}, {"input", {{"id", "in-2"}, {"name", "线路输入 (USB 声卡)"}}}}}}));
  f.controller.setTapeOutput("out-1");
  EXPECT_EQ(f.last("devices.setAttachment")->params["tape"]["input"]["id"], "in-2") << "另一侧的选择保留";
  EXPECT_EQ(f.last("devices.setAttachment")->params["tape"]["output"]["name"], "扬声器 (集成声卡)");
  EXPECT_EQ(f.controller.view().tape.input, "in-2");
  EXPECT_EQ(f.controller.view().tape.output, "out-1");
  f.controller.setTapeInput("");
  EXPECT_FALSE(f.last("devices.setAttachment")->params["tape"].contains("input")) << "选“不接”";
  EXPECT_TRUE(f.controller.view().tape.input.empty());
  const int before = f.count("devices.setAttachment");
  f.controller.setTapeOutput("unknown");
  EXPECT_EQ(f.count("devices.setAttachment"), before) << "列表里与当前选择里都没有的设备不处理";
}

TEST(DeviceSettingsController, ASelectedDeviceThatIsNotListedStaysSelectableAndMarkedNotConnected) {
  DeviceFixture f;
  f.reply("devices.getAttachments", {{"tape", tapeJson("physical", endpointJson("gone", "拔掉的声卡"))}});
  f.attach();
  const auto view = f.controller.view();
  ASSERT_EQ(view.tape.inputs.size(), 3U);
  EXPECT_EQ(view.tape.inputs[0].label, "拔掉的声卡（未连接）");
  EXPECT_EQ(view.tape.input, "gone");
  EXPECT_EQ(view.tape.inputHint, "所选的声音输入设备没有连接，接上后会自动接入。");
  // 再选一次这个设备（用当前选择里的名称）
  f.controller.setTapeOutput("out-2");
  f.controller.setTapeInput("gone");
  EXPECT_EQ(f.last("devices.setAttachment")->params["tape"]["input"]["name"], "拔掉的声卡");
}

TEST(DeviceSettingsController, AFailedSaveKeepsTheOldContentNotifiesAndTellsTheViewToGoBack) {
  DeviceFixture f;
  f.attach();
  f.core.replies["devices.setAttachment"] = [](const json&) { return CoreReply::failure("devices.invalidAttachment", "声音输入的设备标识不合格"); };
  const int before = f.changes;
  f.controller.setTapePhysical(true);
  EXPECT_FALSE(f.controller.view().tape.physical);
  ASSERT_EQ(f.shell.notices.size(), 1U);
  EXPECT_EQ(f.shell.notices[0].first, "设备接入设置失败：声音输入的设备标识不合格");
  EXPECT_EQ(f.shell.notices[0].second, contracts::NotificationLevel::Error);
  EXPECT_EQ(f.changes, before + 1) << "内容没变也要通知，界面上的控件已经换成了用户的选择";
}

TEST(DeviceSettingsController, RefreshingReadsTheListsAgainAndKeepsTheOldOnesWhenTheyCannotBeRead) {
  DeviceFixture f;
  f.attach();
  const int lists = f.count("devices.list");
  f.controller.refreshDevices();
  EXPECT_EQ(f.count("devices.list"), lists + 2);
  f.core.replies["devices.list"] = [](const json& params) {
    return params["kind"] == "audioInput" ? CoreReply::failure("devices.enumerationFailed", "无法列出声音设备：服务没有响应") : CoreReply::success(deviceListJson({{"out-9", "新的输出", false}}));
  };
  f.controller.refreshDevices();
  const auto view = f.controller.view();
  EXPECT_EQ(view.tape.inputs.size(), 2U) << "读不出时保留上一次的列表";
  EXPECT_EQ(view.tape.inputHint, "无法列出声音输入设备：无法列出声音设备：服务没有响应");
  ASSERT_EQ(view.tape.outputs.size(), 1U);
  EXPECT_EQ(view.tape.outputs[0].value, "out-9");
  EXPECT_TRUE(view.tape.outputHint.empty());
}

TEST(DeviceSettingsController, NoDevicesShowTheHint) {
  DeviceFixture f;
  f.core.replies["devices.list"] = [](const json&) { return CoreReply::success(deviceListJson({})); };
  f.attach();
  EXPECT_EQ(f.controller.view().tape.inputHint, "没有可用的声音输入设备");
  EXPECT_EQ(f.controller.view().tape.outputHint, "没有可用的声音输出设备");
}

TEST(DeviceSettingsController, TheAttachmentChangedEventUpdatesTheView) {
  DeviceFixture f;
  f.attach();
  const int before = f.changes;
  f.core.emitEvent("devices.attachmentsChanged", {{"tape", tapeJson("physical", endpointJson("in-1", "麦克风 (集成声卡)"), nullptr, true)}});
  EXPECT_TRUE(f.controller.view().tape.physical);
  EXPECT_EQ(f.controller.view().tape.input, "in-1");
  EXPECT_EQ(f.changes, before + 1);
  f.core.emitEvent("devices.attachmentsChanged", {{"tape", {{"source", "nothing"}}}});
  f.core.emitEvent("devices.attachmentsChanged", json::object());
  f.core.emitEvent("media.changed", {{"tape", tapeJson("virtual")}});
  EXPECT_TRUE(f.controller.view().tape.physical) << "格式不对的事件与别的事件不处理";
}

TEST(DeviceSettingsController, ContentChangesAreOnlyAnnouncedWhenTheViewChanged) {
  DeviceFixture f;
  f.attach();
  const int before = f.changes;
  f.controller.refreshDevices();
  EXPECT_EQ(f.changes, before) << "读到的列表没有变化，不通知";
}

TEST(DeviceSettingsController, CoreRestartClearsAndRereads) {
  DeviceFixture f;
  f.attach();
  f.core.setState(contracts::CoreState::Starting);
  EXPECT_EQ(f.controller.view().load, DeviceSettingsLoad::Loading);
  EXPECT_TRUE(f.controller.view().tape.inputs.empty());
  f.controller.setTapePhysical(true);
  EXPECT_EQ(f.count("devices.setAttachment"), 0) << "没有读到接入设置前不保存";
  f.core.setState(contracts::CoreState::Running);
  EXPECT_EQ(f.controller.view().load, DeviceSettingsLoad::Ready);
  EXPECT_EQ(f.controller.view().tape.inputs.size(), 2U);
}

TEST(DeviceSettingsController, DetachStopsEverything) {
  DeviceFixture f;
  f.attach();
  f.detach();
  EXPECT_EQ(f.core.subscriberCount(), 0U);
  f.core.calls.clear();
  f.controller.setTapePhysical(true);
  f.controller.refreshDevices();
  EXPECT_TRUE(f.core.calls.empty());
}

TEST(DevicesModule, RegistersTheDialogTheCommandWithoutShortcutAndTheMenuItemInTheSettingsMenu) {
  test::FakeCoreGateway core;
  test::FakeBroker broker{core};
  logic::DeviceSettingsController controller(broker, core);
  const auto module = logic::createDevicesModule(controller);
  EXPECT_EQ(module.name, "devices");
  ASSERT_EQ(module.dialogs.size(), 1U);
  EXPECT_EQ(module.dialogs[0].id, "devices.attachments");
  EXPECT_EQ(module.dialogs[0].title, "设备接入");
  EXPECT_TRUE(module.dialogs[0].fitMinWidth);
  EXPECT_TRUE(module.dialogs[0].fitMinHeight);
  ASSERT_EQ(module.commands.size(), 1U);
  EXPECT_EQ(module.commands[0].id, "devices.openAttachments");
  EXPECT_TRUE(module.commands[0].defaultShortcut.empty());
  test::FakeShellApi shell;
  module.commands[0].run(shell);
  EXPECT_EQ(shell.dialogs, (std::vector<std::string>{"devices.attachments"}));
  ASSERT_EQ(module.menuItems.size(), 1U);
  EXPECT_EQ(module.menuItems[0].menu, "settings");
  EXPECT_FALSE(module.menuItems[0].separatorBefore);
  const auto stop = module.attach(shell);
  EXPECT_EQ(core.subscriberCount(), 2U);
  stop();
  EXPECT_EQ(core.subscriberCount(), 0U);
}

}  // namespace
}  // namespace ember::win32
