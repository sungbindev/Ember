/*
 * ------------------------------------------------------------------------
 * 名称：realtime-test.cpp
 * 说明：按真实时间的联调测试：一边是像 Ember 那样每 1/60 秒推进一帧的调制解调器（用核心里真实的 TCP 电话线），一边是电话局的线路服务与裕兴登录主机；拨号、握手、登录到口令通过。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：用系统的真实定时器与 TCP（系统定时器的抖动、消息的成批到达都会出现），一次约十几秒；失败时输出收到的文字，便于判断声音有没有被打乱。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <string>
#include <thread>

#include "config/config.hpp"
#include "host/yuxing-host.hpp"
#include "phone/line-server.hpp"
#include "users/user-store.hpp"
#include "infra/modem/tcp-phone-line.hpp"
#include "logic/hardware/modem-hayes/modem-hayes.hpp"
#include "platform/network/tcp-socket.hpp"

namespace {

using namespace ember::exchange;
using ember::infra::phoneline::TcpPhoneLine;
using ember::logic::hardware::ModemHayes;
using ember::platform::TcpListener;

constexpr double FRAMES_PER_SECOND = 60.0;
constexpr double SAMPLES_PER_SECOND = 8000.0;

std::uint16_t freeLoopbackPort() {
  std::string error;
  auto listener = TcpListener::listenLoopback(0, error);
  return listener ? listener->port() : 0;
}

/** 像上网软件那样：拨号、等 CARRIER、等 login:、发用户名、等 Password:、发口令、等到登录成功的提示、发 /p off 并保持通话 4 秒而没有 NO CARRIER。 */
struct Outcome {
  bool success{false};
  std::string text;
  int stage{0};
};

Outcome runSoftware(std::uint16_t port, std::chrono::seconds limit) {
  TcpPhoneLine line;
  ModemHayes modem(line);
  line.start({"127.0.0.1", port});

  Outcome outcome;
  std::string text;
  std::chrono::steady_clock::time_point holdUntil;
  double remainder = 0.0;
  const auto start = std::chrono::steady_clock::now();
  const auto send = [&modem](const std::string& bytes) {
    for (const char c : bytes) modem.receiveFromDte(static_cast<std::uint8_t>(c));
  };
  for (long frame = 0; std::chrono::steady_clock::now() - start < limit; ++frame) {
    std::this_thread::sleep_until(start + std::chrono::microseconds(static_cast<long long>(std::llround(static_cast<double>(frame) * 1e6 / FRAMES_PER_SECOND))));
    remainder += SAMPLES_PER_SECOND / FRAMES_PER_SECOND;
    const auto whole = static_cast<std::size_t>(remainder);
    remainder -= static_cast<double>(whole);
    modem.run(whole);
    std::uint8_t byte = 0;
    while (modem.popToDte(byte)) text.push_back(static_cast<char>(byte));
    const auto has = [&text](const char* word) { return text.find(word) != std::string::npos; };
    switch (outcome.stage) {
      case 0:
        if (line.status().state == TcpPhoneLine::State::Registered) {
          send("ATDT68571133\r");
          text.clear();
          outcome.stage = 1;
        }
        break;
      case 1:
        if (has("CARRIER") || has("CONNECT")) outcome.stage = 2;
        break;
      case 2:
        if (has("login:")) {
          text.clear();
          send("8001\r");
          outcome.stage = 3;
        }
        break;
      case 3:
        if (has("Password:")) {
          text.clear();
          send("8001\r");
          outcome.stage = 4;
        }
        break;
      case 4:
        if (has("(default):")) {
          text.clear();
          send("/p off\r");
          outcome.stage = 5;
        }
        break;
      case 5:
        if (has("Paging off")) {
          holdUntil = std::chrono::steady_clock::now() + std::chrono::seconds(4);
          outcome.stage = 6;
        }
        break;
      case 6:
        if (std::chrono::steady_clock::now() >= holdUntil) {
          outcome.success = !has("NO CARRIER");
          outcome.text = text;
          line.stop();
          return outcome;
        }
        break;
      default:
        break;
    }
  }
  outcome.text = text;
  line.stop();
  return outcome;
}

TEST(RealTime, ADialAndLoginThroughTheRealTcpLineAndTimersReachesTheMainMenuPrompt) {
  const std::filesystem::path directory = std::filesystem::temp_directory_path() / "ember-exchange-realtime";
  std::error_code code;
  std::filesystem::remove_all(directory, code);
  UserStore users(directory / "users.json");
  std::string error;
  ASSERT_TRUE(users.add("8001", "8001", 100, error)) << error;
  YuxingHostFactory hosts(users, directory);
  std::string loginLog;
  hosts.setLogger([&loginLog](const std::string& text) { loginLog += text + "\n"; });

  Config config;
  config.listenAddress = "127.0.0.1";
  config.port = freeLoopbackPort();
  config.services = {{"68571133", 1}};
  LineServer server(config, hosts);
  ASSERT_TRUE(server.start(error)) << error;

  const Outcome outcome = runSoftware(config.port, std::chrono::seconds(60));
  server.stop();
  std::string shown;
  for (const char c : outcome.text) shown += (c >= 0x20 && c < 0x7F) ? std::string(1, c) : std::string("<") + std::to_string(static_cast<int>(static_cast<unsigned char>(c))) + ">";
  EXPECT_TRUE(outcome.success) << "停在第 " << outcome.stage << " 步，收到：" << shown << "\n主机日志：" << loginLog;
  std::filesystem::remove_all(directory, code);
}

}  // namespace
