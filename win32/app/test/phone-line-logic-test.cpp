/*
 * ------------------------------------------------------------------------
 * 名称：phone-line-logic-test.cpp
 * 说明：电话线模块逻辑的测试：纯规则（读出电话线状态、输入框文字写成 modem.setLine 的参数、各状态的说明）、控制器（读取、事件、连接、不合格的文字、保存失败、核心重启）与电话线模块的登记项。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：控制器用假核心与假外壳，请求同步回复。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include "logic/modem/modem-module.hpp"
#include "logic/modem/phone-line-controller.hpp"
#include "logic/modem/phone-line-rules.hpp"
#include "support/fakes.hpp"

namespace ember::win32 {
namespace {

using contracts::CoreReply;
using nlohmann::json;

json lineJson(const std::string& state, const std::string& reason = "", bool configured = true, const std::string& number = "") {
  json result = {{"status", {{"state", state}}}};
  if (!reason.empty()) result["status"]["reason"] = reason;
  if (!number.empty()) result["status"]["number"] = number;
  if (configured) result["line"] = {{"host", "exchange.example"}, {"port", 6861}};
  return result;
}

TEST(PhoneLineRules, ParsesTheStateAndIgnoresBadShapes) {
  const auto state = logic::parsePhoneLine(lineJson("registered", "", true, "8001"));
  ASSERT_TRUE(state.has_value());
  EXPECT_TRUE(state->configured);
  EXPECT_EQ(state->host, "exchange.example");
  EXPECT_EQ(state->port, 6861);
  EXPECT_EQ(state->number, "8001");
  EXPECT_FALSE(logic::parsePhoneLine(lineJson("stopped", "", false))->configured);
  EXPECT_FALSE(logic::parsePhoneLine(json::object()).has_value());
  EXPECT_FALSE(logic::parsePhoneLine({{"status", {{"reason", "x"}}}}).has_value());
  EXPECT_FALSE(logic::parsePhoneLine(json::array()).has_value());
}

TEST(PhoneLineRules, TheViewDescribesEachConnectionState) {
  EXPECT_TRUE(logic::buildPhoneLineView(std::nullopt).status.empty());
  const auto view = logic::buildPhoneLineView(logic::parsePhoneLine(lineJson("registered", "", true, "8001")));
  EXPECT_EQ(view.host, "exchange.example");
  EXPECT_EQ(view.port, "6861");
  EXPECT_EQ(view.status, "电话线已连接到 exchange.example:6861，本线号码 8001。");
  EXPECT_EQ(logic::buildPhoneLineView(logic::parsePhoneLine(lineJson("registered"))).status, "电话线已连接到 exchange.example:6861。");
  EXPECT_EQ(logic::buildPhoneLineView(logic::parsePhoneLine(lineJson("connecting"))).status, "正在连接电话局 exchange.example:6861。");
  EXPECT_EQ(logic::buildPhoneLineView(logic::parsePhoneLine(lineJson("rejected", "电话局已满"))).status, "电话局 exchange.example:6861 拒绝了连接：电话局已满");
  EXPECT_EQ(logic::buildPhoneLineView(logic::parsePhoneLine(lineJson("rejected"))).status, "电话局 exchange.example:6861 拒绝了连接。");
  EXPECT_EQ(logic::buildPhoneLineView(logic::parsePhoneLine(lineJson("disconnected", "无法连接"))).status, "没有连上电话局 exchange.example:6861：无法连接，5 秒后重试。");
  EXPECT_EQ(logic::buildPhoneLineView(logic::parsePhoneLine(lineJson("disconnected"))).status, "没有连上电话局 exchange.example:6861，5 秒后重试。");
  const auto none = logic::buildPhoneLineView(logic::parsePhoneLine(lineJson("stopped", "", false)));
  EXPECT_TRUE(none.host.empty() && none.port.empty());
  EXPECT_EQ(none.status, "没有设置电话线。");
}

TEST(PhoneLineRules, TheViewTellsTheDefaultLine) {
  json reply = lineJson("registered", "", true, "8001");
  reply["defaultLine"] = {{"host", "112.126.58.130"}, {"port", 6860}};
  const auto view = logic::buildPhoneLineView(logic::parsePhoneLine(reply));
  EXPECT_EQ(view.defaultHost, "112.126.58.130");
  EXPECT_EQ(view.defaultPort, "6860");
  EXPECT_TRUE(logic::buildPhoneLineView(logic::parsePhoneLine(lineJson("registered"))).defaultHost.empty()) << "没有默认设置时为空";
}

TEST(PhoneLineRules, ParamsFromTheTextBoxes) {
  std::string problem;
  EXPECT_EQ(logic::phoneLineParams(" exchange.example ", "6861", problem), (json{{"line", {{"host", "exchange.example"}, {"port", 6861}}}}));
  EXPECT_EQ(logic::phoneLineParams("127.0.0.1", "", problem), (json{{"line", {{"host", "127.0.0.1"}, {"port", 6860}}}})) << "端口留空用默认端口";
  EXPECT_EQ(logic::phoneLineParams("", "", problem), json::object()) << "地址与端口都空是不接电话线";
  EXPECT_TRUE(problem.empty());
  EXPECT_FALSE(logic::phoneLineParams("", "6860", problem).has_value());
  EXPECT_EQ(problem, "电话局的地址不能为空，也不能含有空格");
  EXPECT_FALSE(logic::phoneLineParams("a b", "", problem).has_value());
  for (const char* port : {"0", "65536", "12a", "123456", "-1"}) {
    problem.clear();
    EXPECT_FALSE(logic::phoneLineParams("host", port, problem).has_value()) << port;
    EXPECT_EQ(problem, "电话局的端口要写 1 到 65535 之间的数字");
  }
}

/** 带假核心的电话线控制器。 */
struct PhoneLineFixture {
  test::FakeCoreGateway core;
  test::FakeBroker broker{core};
  test::FakeShellApi shell;
  test::FakeExternalLinks links;
  logic::PhoneLineController controller{broker, core, links};
  std::function<void()> detach;
  std::function<void()> unsubscribe;
  int changes{0};

  PhoneLineFixture() {
    core.replies["modem.getLine"] = [](const json&) { return CoreReply::success(lineJson("stopped", "", false)); };
    core.replies["modem.setLine"] = [](const json& params) {
      json result = {{"status", {{"state", "connecting"}}}};
      if (params.contains("line")) result["line"] = params["line"];
      return CoreReply::success(result);
    };
    unsubscribe = controller.subscribe([this] { ++changes; });
  }

  void attach() { detach = controller.attach(shell); }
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

TEST(PhoneLineController, ReadsTheLineWhenAttachedAndFollowsTheEvent) {
  PhoneLineFixture f;
  EXPECT_TRUE(f.controller.view().status.empty());
  f.core.replies["modem.getLine"] = [](const json&) { return CoreReply::success(lineJson("registered", "", true, "8001")); };
  f.attach();
  EXPECT_EQ(f.controller.view().host, "exchange.example");
  EXPECT_EQ(f.controller.view().status, "电话线已连接到 exchange.example:6861，本线号码 8001。");
  const int before = f.changes;
  f.core.emitEvent("modem.lineChanged", lineJson("disconnected", "无法连接"));
  EXPECT_EQ(f.controller.view().status, "没有连上电话局 exchange.example:6861：无法连接，5 秒后重试。");
  EXPECT_EQ(f.changes, before + 1);
  f.core.emitEvent("devices.attachmentsChanged", lineJson("stopped"));
  EXPECT_EQ(f.changes, before + 1) << "别的事件不处理";
}

TEST(PhoneLineController, TheDefaultLineSurvivesEventsAndSavedResults) {
  PhoneLineFixture f;
  f.core.replies["modem.getLine"] = [](const json&) {
    json result = lineJson("connecting");
    result["defaultLine"] = {{"host", "112.126.58.130"}, {"port", 6860}};
    return CoreReply::success(result);
  };
  f.attach();
  EXPECT_EQ(f.controller.view().defaultHost, "112.126.58.130");
  f.core.emitEvent("modem.lineChanged", lineJson("registered", "", true, "8001"));
  EXPECT_EQ(f.controller.view().status, "电话线已连接到 exchange.example:6861，本线号码 8001。");
  EXPECT_EQ(f.controller.view().defaultHost, "112.126.58.130") << "事件里没有默认设置，沿用读到的";
  f.controller.connect("exchange.example", "");
  EXPECT_EQ(f.controller.view().defaultPort, "6860");
}

TEST(PhoneLineController, CoreRestartClearsAndRereads) {
  PhoneLineFixture f;
  f.attach();
  f.core.setState(contracts::CoreState::Starting);
  EXPECT_TRUE(f.controller.view().status.empty());
  f.core.setState(contracts::CoreState::Running);
  EXPECT_EQ(f.controller.view().status, "没有设置电话线。");
}

TEST(PhoneLineController, ConnectSendsTheWholeSettingAndShowsTheSavedResult) {
  PhoneLineFixture f;
  f.attach();
  f.controller.connect("exchange.example", "");
  ASSERT_NE(f.last("modem.setLine"), nullptr);
  EXPECT_EQ(f.last("modem.setLine")->params, (json{{"line", {{"host", "exchange.example"}, {"port", 6860}}}}));
  EXPECT_EQ(f.controller.view().port, "6860");
  EXPECT_EQ(f.controller.view().status, "正在连接电话局 exchange.example:6860。");
  f.controller.connect("", "");
  EXPECT_EQ(f.last("modem.setLine")->params, json::object());
  EXPECT_TRUE(f.controller.view().host.empty());
  EXPECT_TRUE(f.shell.notices.empty());
}

TEST(PhoneLineController, AnInvalidTextIsNotSentAndAFailedSaveNotifiesAndTellsTheViewToGoBack) {
  PhoneLineFixture f;
  f.attach();
  const int before = f.changes;
  f.controller.connect("host", "99999");
  EXPECT_EQ(f.count("modem.setLine"), 0);
  ASSERT_EQ(f.shell.notices.size(), 1U);
  EXPECT_EQ(f.shell.notices[0].first, "电话线设置失败：电话局的端口要写 1 到 65535 之间的数字");
  EXPECT_EQ(f.shell.notices[0].second, contracts::NotificationLevel::Error);
  EXPECT_EQ(f.changes, before + 1) << "内容没变也要通知，输入框要回到核心保存的内容";
  f.core.replies["modem.setLine"] = [](const json&) { return CoreReply::failure("modem.invalidLine", "电话局的地址不能为空，也不能含有空格"); };
  f.controller.connect("host", "");
  EXPECT_EQ(f.count("modem.setLine"), 1);
  ASSERT_EQ(f.shell.notices.size(), 2U);
  EXPECT_EQ(f.changes, before + 2);
}

TEST(PhoneLineController, DetachStopsEverything) {
  PhoneLineFixture f;
  f.attach();
  f.detach();
  EXPECT_EQ(f.core.subscriberCount(), 0U);
  f.core.calls.clear();
  f.controller.connect("host", "");
  EXPECT_TRUE(f.core.calls.empty());
}

TEST(ModemModule, RegistersOnlyTheResidentPartWithoutDialogsCommandsOrMenuItems) {
  PhoneLineFixture f;
  const contracts::ShellModule module = logic::createModemModule(f.controller);
  EXPECT_EQ(module.name, "modem");
  // 电话线设置在首选项的“调制解调器”分组里，模块不再登记对话框
  EXPECT_TRUE(module.dialogs.empty());
  EXPECT_TRUE(module.commands.empty());
  EXPECT_TRUE(module.menuItems.empty());
  EXPECT_TRUE(static_cast<bool>(module.attach));
}

}  // namespace
}  // namespace ember::win32
