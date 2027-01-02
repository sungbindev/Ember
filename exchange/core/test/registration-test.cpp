/*
 * ------------------------------------------------------------------------
 * 名称：registration-test.cpp
 * 说明：测试账号网页注册的测试：注册页的字段与转义、提交的校验（信用点上限、重名、口令规则）、每个地址的提交次数限制、人数上限，以及经站点的 HTTP 服务提交表单。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-15
 * 备注：用户表是临时目录里的文件；HTTP 部分在本机回环上起站点服务。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <filesystem>
#include <memory>
#include <string>

#include "platform/network/tcp-socket.hpp"
#include "users/user-store.hpp"
#include "web/registration.hpp"
#include "web/site-directory.hpp"
#include "web/site-server.hpp"

namespace {

namespace fs = std::filesystem;
using namespace ember::exchange;

bool contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

std::string bodyOf(const SiteResponse& response) { return std::string(response.body.begin(), response.body.end()); }

class RegistrationTest : public ::testing::Test {
 protected:
  void SetUp() override {
    directory_ = fs::temp_directory_path() / ("ember-registration-test-" + std::to_string(reinterpret_cast<std::uintptr_t>(this)));
    fs::remove_all(directory_);
    fs::create_directories(directory_);
    users_ = std::make_unique<UserStore>(directory_ / "users.json");
    std::string error;
    ASSERT_TRUE(users_->load(error)) << error;
    registration_ = std::make_unique<Registration>(*users_, [this](const std::string& line) { log_ += line + "\n"; });
  }
  void TearDown() override {
    registration_.reset();
    users_.reset();
    std::error_code code;
    fs::remove_all(directory_, code);
  }

  fs::path directory_;
  std::unique_ptr<UserStore> users_;
  std::unique_ptr<Registration> registration_;
  std::string log_;
};

TEST_F(RegistrationTest, ThePageHasTheThreeFieldsAndEscapesTheMessage) {
  const std::string page = registrationPage("<b>x</b> & \"y\"", false);
  EXPECT_TRUE(contains(page, "name=\"name\""));
  EXPECT_TRUE(contains(page, "name=\"password\""));
  EXPECT_TRUE(contains(page, "name=\"credits\""));
  EXPECT_TRUE(contains(page, "action=\"/register\""));
  EXPECT_TRUE(contains(page, "&lt;b&gt;x&lt;/b&gt; &amp; &quot;y&quot;")) << "提示文字要转义";
  EXPECT_FALSE(contains(page, "<b>x</b>"));
  EXPECT_FALSE(contains(registrationPage(), "class=\"msg")) << "没有提示时不显示提示框";
}

TEST_F(RegistrationTest, ASubmissionCreatesAnAccountThatCanLogIn) {
  const SiteResponse response = registration_->submit({{"name", "alice"}, {"password", "pw-1"}, {"credits", "500"}}, "1.2.3.4");
  EXPECT_EQ(response.status, 200);
  EXPECT_TRUE(contains(bodyOf(response), "注册成功"));
  EXPECT_TRUE(users_->authenticate("alice", "pw-1"));
  ASSERT_TRUE(users_->find("alice").has_value());
  EXPECT_EQ(users_->find("alice")->credits, 500);
  EXPECT_TRUE(contains(log_, "网页注册用户 alice"));
}

TEST_F(RegistrationTest, EmptyCreditsGetTheDefaultAndTheLimitIsEnforced) {
  EXPECT_EQ(registration_->submit({{"name", "bob"}, {"password", "x"}, {"credits", ""}}, "1.2.3.4").status, 200);
  EXPECT_EQ(users_->find("bob")->credits, REGISTER_CREDITS_LIMIT);
  EXPECT_EQ(registration_->submit({{"name", "rich"}, {"password", "x"}, {"credits", "1001"}}, "1.2.3.4").status, 400);
  EXPECT_FALSE(users_->find("rich").has_value()) << "超过上限不创建账号";
  for (const char* bad : {"abc", "-5", "1e3", "12345", "99999999999999999999"}) {
    EXPECT_EQ(registration_->submit({{"name", "bad"}, {"password", "x"}, {"credits", bad}}, "1.2.3.4").status, 400) << bad;
  }
  EXPECT_FALSE(users_->find("bad").has_value());
}

TEST_F(RegistrationTest, InvalidNamesPasswordsAndDuplicatesAreRefusedWithAnExplanation) {
  const SiteResponse bad = registration_->submit({{"name", "a b"}, {"password", "x"}, {"credits", "1"}}, "1.2.3.4");
  EXPECT_EQ(bad.status, 400);
  EXPECT_TRUE(contains(bodyOf(bad), "用户名要写 1 到 15 个字符"));
  EXPECT_EQ(registration_->submit({{"name", "ok"}, {"password", ""}, {"credits", "1"}}, "1.2.3.4").status, 400) << "口令不能为空";
  EXPECT_EQ(registration_->submit({{"name", "dup"}, {"password", "x"}}, "1.2.3.4").status, 200);
  const SiteResponse again = registration_->submit({{"name", "dup"}, {"password", "y"}}, "1.2.3.4");
  EXPECT_EQ(again.status, 400);
  EXPECT_TRUE(contains(bodyOf(again), "已经存在"));
  EXPECT_TRUE(users_->authenticate("dup", "x")) << "重名提交不改已有账号";
  const SiteResponse script = registration_->submit({{"name", "<script>"}, {"password", "x"}}, "1.2.3.4");
  EXPECT_FALSE(contains(bodyOf(script), "<script>")) << "回显的内容要转义";
}

TEST_F(RegistrationTest, EachAddressIsLimitedPerHourAndOthersAreNotAffected) {
  for (std::size_t index = 0; index < REGISTER_PER_ADDRESS_PER_HOUR; ++index) {
    EXPECT_EQ(registration_->submit({{"name", "u" + std::to_string(index)}, {"password", "x"}}, "9.9.9.9").status, 200) << index;
  }
  EXPECT_EQ(registration_->submit({{"name", "late"}, {"password", "x"}}, "9.9.9.9").status, 429);
  EXPECT_FALSE(users_->find("late").has_value());
  EXPECT_EQ(registration_->submit({{"name", "other"}, {"password", "x"}}, "8.8.8.8").status, 200);
}

TEST_F(RegistrationTest, TheHttpServerTakesTheFormOnlyOnTheRegisteredPath) {
  fs::create_directories(directory_ / "site");
  SiteDirectory site(directory_ / "site");
  SiteServer server(site, "127.0.0.1", 0);
  server.setPostHandler("/register", [this](const FormFields& fields, const std::string& peer) { return registration_->submit(fields, peer); });
  std::string error;
  ASSERT_TRUE(server.start(error)) << error;
  const auto request = [&](const std::string& text) {
    auto socket = ember::platform::TcpSocket::connectLoopback(server.port(), error);
    EXPECT_TRUE(socket.has_value()) << error;
    std::string response;
    if (!socket) return response;
    EXPECT_TRUE(socket->writeAll(reinterpret_cast<const std::uint8_t*>(text.data()), text.size()));
    std::uint8_t buffer[4096];
    for (int round = 0; round < 50; ++round) {
      const auto result = socket->read(buffer, sizeof buffer, 100);
      if (result.kind == ember::platform::TcpSocket::ReadResult::Kind::Data) response.append(reinterpret_cast<const char*>(buffer), result.size);
      else if (result.kind != ember::platform::TcpSocket::ReadResult::Kind::Timeout) break;
    }
    return response;
  };
  const auto post = [&](const std::string& path, const std::string& body, const std::string& lengthOverride = {}) {
    return request("POST " + path + " HTTP/1.1\r\nHost: x\r\nContent-Type: application/x-www-form-urlencoded\r\nContent-Length: " + (lengthOverride.empty() ? std::to_string(body.size()) : lengthOverride) + "\r\n\r\n" + body);
  };

  const std::string ok = post("/register", "name=carol&password=p%40ss%2B1&credits=300");
  EXPECT_EQ(ok.rfind("HTTP/1.1 200 OK\r\n", 0), 0U) << ok;
  EXPECT_TRUE(contains(ok, "text/html; charset=utf-8"));
  EXPECT_TRUE(contains(ok, "注册成功"));
  EXPECT_TRUE(users_->authenticate("carol", "p@ss+1")) << "百分号转义要解码";
  EXPECT_EQ(users_->find("carol")->credits, 300);

  EXPECT_TRUE(contains(post("/other", "name=x&password=y"), "405 Method Not Allowed")) << "别的路径不接收表单";
  EXPECT_TRUE(contains(post("/register", "name=x", "99999"), "413 Payload Too Large"));
  EXPECT_TRUE(contains(post("/register", "name=x", "abc"), "400 Bad Request"));
  EXPECT_FALSE(users_->find("x").has_value());
  server.stop();
}

}  // namespace
