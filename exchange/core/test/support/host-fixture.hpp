/*
 * ------------------------------------------------------------------------
 * 名称：host-fixture.hpp
 * 说明：登录主机测试的公共夹具：像上网软件那样一行一行地发，取回主机送出的字节；带一个用户表、示例数据与一个已连通的会话。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * ------------------------------------------------------------------------
 */

#pragma once

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "host/yuxing-host.hpp"
#include "support/zmodem-receiver.hpp"
#include "users/user-store.hpp"

namespace ember::exchange::test {

inline std::filesystem::path freshDirectory(const std::string& name) {
  static std::atomic<int> counter{0};
  const std::filesystem::path directory = std::filesystem::temp_directory_path() / ("ember-exchange-" + name + "-" + std::to_string(counter++));
  std::error_code code;
  std::filesystem::remove_all(directory, code);
  std::filesystem::create_directories(directory, code);
  return directory;
}

struct Capture final : HostOutput {
  void send(std::span<const std::uint8_t> bytes) override { text.append(reinterpret_cast<const char*>(bytes.data()), bytes.size()); }
  void hangUp() override { hungUp = true; }
  std::string text;
  bool hungUp{false};
};

/** 像上网软件那样一行一行地发，取回主机在这一行之后送出的全部字节。 */
class YuxingHostTest : public ::testing::Test {
 protected:
  void SetUp() override {
    directory_ = freshDirectory("host");
    users_ = std::make_unique<UserStore>(directory_ / "users.json");
    std::string error;
    ASSERT_TRUE(users_->add("8001", "8010", 1000, error)) << error;
    ASSERT_TRUE(users_->add("8002", "pass2", 0, error)) << error;
    YuxingHostFactory::createSamples(directory_);
    factory_ = std::make_unique<YuxingHostFactory>(*users_, directory_);
    factory_->setWebReplyBlocks(0);
    session_ = factory_->open("68571133");
    connectSession();
  }
  /** 连通并走完开机文字的等待时间。 */
  void connectSession() {
    out_.text.clear();
    session_->connected(out_);
    EXPECT_TRUE(out_.text.empty()) << "连通后马上不送开机文字";
    for (unsigned block = 0; block < YUXING_BANNER_BLOCKS; ++block) session_->tick(out_);
  }
  void TearDown() override {
    session_.reset();
    std::error_code code;
    std::filesystem::remove_all(directory_, code);
  }

  /** 逐字节发 text，不带回车，返回这期间主机送出的字节。 */
  std::string type(const std::string& text) {
    out_.text.clear();
    for (const char c : text) {
      const std::uint8_t byte = static_cast<std::uint8_t>(c);
      session_->received({&byte, 1}, out_);
    }
    return out_.text;
  }

  /** 逐字节发 text 加回车，返回这期间主机送出的字节。 */
  std::string line(const std::string& text) { return type(text + "\r"); }

  /** 发一行后按 20 毫秒一块推进主机，等后台线程的结果（口令验证与改口令）出现在回复里。 */
  std::string lineAsync(const std::string& text) {
    line(text);
    for (int block = 0; block < 3000 && !endsWith(out_.text, "~\b"); ++block) {
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
      session_->tick(out_);
    }
    return out_.text;
  }

  std::string loginAs8001() {
    line("8001");
    return lineAsync("8010");
  }

  static bool endsWith(const std::string& text, const std::string& tail) { return text.size() >= tail.size() && text.compare(text.size() - tail.size(), tail.size(), tail) == 0; }

  using ZmodemReceiver = ember::exchange::test::ZmodemReceiver;

  /** 回复文字之后上网软件的接收器开始工作：逐块把主机送出的字节交给接收方，再把它的应答交回主机，直到主机送出最后的文字回复。 */
  void runTransfer(ZmodemReceiver& receiver) {
    std::vector<std::uint8_t> toHost = ZmodemReceiver::initialRequest();
    transferReply_.clear();
    for (int round = 0; round < 20000; ++round) {
      out_.text.clear();
      if (!toHost.empty()) session_->received(toHost, out_);
      toHost.clear();
      session_->tick(out_);
      transferReply_ += out_.text;
      toHost = receiver.feed(std::vector<std::uint8_t>(out_.text.begin(), out_.text.end()));
      if (endsWith(out_.text, "~\b")) break;
    }
  }

  /** runTransfer 期间主机送出的全部字节（收尾回复分两段送，断言用累计）。 */
  std::string transferReply_;

  std::filesystem::path directory_;
  std::unique_ptr<UserStore> users_;
  std::unique_ptr<YuxingHostFactory> factory_;
  std::unique_ptr<HostSession> session_;
  Capture out_;
};

}  // namespace ember::exchange::test
