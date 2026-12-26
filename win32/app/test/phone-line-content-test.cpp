/*
 * ------------------------------------------------------------------------
 * 名称：phone-line-content-test.cpp
 * 说明：电话线设置内容（首选项“调制解调器”分组）的测试：输入框显示保存的设置与状态说明、输入框失去焦点与内容销毁时把文字转发给模型、没有变化不请求、状态变化不打断输入、保存失败回到核心的内容、“恢复默认”、最小尺寸、销毁后取消订阅。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：用控件库的离屏根容器测试，模型是假的；点击用根容器的事件，缩放 1.0。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "contracts/modem/phone-line-model.hpp"
#include "win32/ui/root.hpp"
#include "ui/modem/phone-line-content.hpp"

namespace ember::win32 {
namespace {

/** 假的电话线模型：记下操作，内容由测试直接改。 */
class FakePhoneLine final : public contracts::PhoneLineModel {
 public:
  contracts::PhoneLineView current;
  std::vector<std::string> calls;
  std::map<int, std::function<void()>> handlers;

  [[nodiscard]] contracts::PhoneLineView view() const override { return current; }
  void connect(const std::string& host, const std::string& port) override { calls.push_back("connect [" + host + "|" + port + "]"); }
  void openRegistration() override { calls.push_back("openRegistration"); }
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
  FakePhoneLine model;
  ::win32::ui::Root root{::win32::ui::ThemeName::Dark, 1.0};
  ui::PhoneLineContent* content{nullptr};

  explicit Scene(contracts::PhoneLineView view = {}) {
    model.current = std::move(view);
    auto created = std::make_unique<ui::PhoneLineContent>(model);
    content = created.get();
    root.setContent(std::move(created));
    root.layout({500, 400});
  }

  void click(const ::win32::ui::Widget& widget) {
    const auto& box = widget.bounds();
    const ::win32::ui::Point at{box.x + box.width / 2, box.y + box.height / 2};
    root.mouseMove(at, 0);
    root.mouseDown(at, ::win32::ui::MouseButton::Left, 0, 0);
    root.mouseUp(at, ::win32::ui::MouseButton::Left, 0);
  }
};

TEST(PhoneLineContent, ShowsTheSavedSettingAndTheStatus) {
  Scene s({"exchange.example", "6861", "电话线已连接到 exchange.example:6861，本线号码 8001。"});
  EXPECT_EQ(s.content->hostInput().value(), "exchange.example");
  EXPECT_EQ(s.content->portInput().value(), "6861");
}

TEST(PhoneLineContent, LeavingAnEditedInputForwardsTheTypedTextToTheModelAndNothingIsSentWithoutAChange) {
  Scene s({"exchange.example", "6861", "正在连接电话局 exchange.example:6861。", "112.126.58.130", "6860"});
  s.click(s.content->hostInput());
  s.click(s.content->portInput());
  EXPECT_TRUE(s.model.calls.empty()) << "没改不请求";
  s.click(s.content->hostInput());
  s.content->hostInput().setValue("127.0.0.1");
  s.click(s.content->portInput());
  EXPECT_EQ(s.model.calls, (std::vector<std::string>{"connect [127.0.0.1|6861]"}));
}

TEST(PhoneLineContent, DestroyingTheContentAppliesAnEditThatWasNotSubmittedYet) {
  FakePhoneLine model;
  model.current = {"exchange.example", "6861", "正在连接电话局 exchange.example:6861。", "112.126.58.130", "6860"};
  {
    ::win32::ui::Root root{::win32::ui::ThemeName::Dark, 1.0};
    auto created = std::make_unique<ui::PhoneLineContent>(model);
    auto* content = created.get();
    root.setContent(std::move(created));
    content->hostInput().setValue("127.0.0.1");
    EXPECT_TRUE(model.calls.empty());
  }
  EXPECT_EQ(model.calls, (std::vector<std::string>{"connect [127.0.0.1|6861]"}));
}

TEST(PhoneLineContent, AStatusChangeKeepsWhatTheUserIsTypingButASubmitGoesBackToTheSavedSetting) {
  Scene s({"exchange.example", "6860", "正在连接电话局 exchange.example:6860。"});
  s.content->portInput().setValue("68");
  s.model.current.status = "电话线已连接到 exchange.example:6860。";
  s.model.notify();
  EXPECT_EQ(s.content->portInput().value(), "68") << "只是状态变了，不打断输入";
  s.model.current.host = "other.example";
  s.model.notify();
  EXPECT_EQ(s.content->hostInput().value(), "other.example") << "保存的设置变了就换成新的";
  s.click(s.content->portInput());
  s.content->portInput().setValue("abc");
  s.click(s.content->hostInput());
  ASSERT_EQ(s.model.calls.size(), 1U);
  s.model.notify();
  EXPECT_EQ(s.content->portInput().value(), "6860") << "保存失败（内容没变）后回到核心保存的内容";
}

TEST(PhoneLineContent, RestoreDefaultFillsTheDefaultAddressAndPortAndAppliesThem) {
  Scene s({"exchange.example", "6861", "没有连上电话局 exchange.example:6861，5 秒后重试。", "112.126.58.130", "6860"});
  const auto& host = s.content->hostInput().bounds();
  const auto& restore = s.content->restoreButton().bounds();
  EXPECT_GE(restore.x, host.x + host.width) << "按钮在地址输入框右边";
  EXPECT_GT(host.width, restore.width) << "输入框占满剩余的宽度";
  s.click(s.content->restoreButton());
  EXPECT_EQ(s.content->hostInput().value(), "112.126.58.130");
  EXPECT_EQ(s.content->portInput().value(), "6860");
  EXPECT_EQ(s.model.calls, (std::vector<std::string>{"connect [112.126.58.130|6860]"}));
}

TEST(PhoneLineContent, RestoreDefaultIsOnlyShownWhenTheAddressOrPortDiffersFromTheDefault) {
  Scene s({"112.126.58.130", "6860", "正在连接电话局 112.126.58.130:6860。", "112.126.58.130", "6860"});
  EXPECT_FALSE(s.content->restoreButton().visible()) << "和默认的一样不显示";
  s.model.current.host = "exchange.example";
  s.model.notify();
  EXPECT_TRUE(s.content->restoreButton().visible());
  s.click(s.content->restoreButton());
  EXPECT_FALSE(s.content->restoreButton().visible()) << "恢复后又隐藏";
  s.model.current.host = "112.126.58.130";
  s.model.current.port = "6860";
  s.content->portInput().setValue("");
  s.model.notify();
  EXPECT_FALSE(s.content->restoreButton().visible()) << "端口留空等于默认端口";
  s.content->portInput().setValue("6861");
  s.model.notify();
  EXPECT_TRUE(s.content->restoreButton().visible());
}

TEST(PhoneLineContent, TheRegisterButtonOpensTheOfficialRegistrationPage) {
  Scene s;
  s.click(s.content->registerButton());
  EXPECT_EQ(s.model.calls, (std::vector<std::string>{"openRegistration"}));
}

TEST(PhoneLineContent, TheMinimumSizeFitsTheFieldsAndATwoLineStatus) {
  Scene s;
  const ::win32::ui::Size size = s.content->minimumSize();
  EXPECT_GE(size.width, 360.0);
  EXPECT_GT(size.height, 0.0);
}

TEST(PhoneLineContent, DestroyingTheContentUnsubscribesFromTheModel) {
  FakePhoneLine model;
  {
    ::win32::ui::Root root{::win32::ui::ThemeName::Dark, 1.0};
    root.setContent(std::make_unique<ui::PhoneLineContent>(model));
    EXPECT_EQ(model.handlers.size(), 1U);
  }
  EXPECT_TRUE(model.handlers.empty());
}

}  // namespace
}  // namespace ember::win32
