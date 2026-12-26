/*
 * ------------------------------------------------------------------------
 * 名称：tcp-phone-line-test.cpp
 * 说明：经 TCP 连电话局的电话线的测试：在本机起一个假电话局，检查登记、被拒绝、声音与钩键的收发、振铃、断开后状态。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：假电话局是测试里的一个线程：接受连接、读登记、按设置回复接受或拒绝，接受后按需送声音与振铃，并记下收到的钩键与声音；
 *       用轮询等待状态变化，每次最多等 5 秒。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "infra/modem/tcp-phone-line.hpp"
#include "platform/network/tcp-socket.hpp"
#include "shared/phone-line/line-protocol.hpp"

namespace {

namespace proto = ember::shared::phoneline;
using ember::infra::phoneline::TcpPhoneLine;
using ember::platform::TcpListener;
using ember::platform::TcpSocket;

/** 在本机的一个假电话局：一次只服务一个连接。 */
class FakeExchange {
 public:
  explicit FakeExchange(bool accept) : accept_(accept) {
    std::string error;
    listener_ = TcpListener::listenLoopback(0, error);
    thread_ = std::thread([this] { serve(); });
  }

  ~FakeExchange() {
    stopping_ = true;
    if (thread_.joinable()) thread_.join();
  }

  [[nodiscard]] std::uint16_t port() const { return listener_->port(); }

  /** 让假电话局在下一轮对已连接的线路送一段声音与振铃。 */
  void sendAudioAndRing() { send_ = true; }
  /** 断开连接。 */
  void hangUpConnection() { drop_ = true; }

  [[nodiscard]] std::vector<proto::HookInfo> hooks() {
    std::lock_guard lock(mutex_);
    return hooks_;
  }
  [[nodiscard]] std::size_t samplesReceived() {
    std::lock_guard lock(mutex_);
    return samples_;
  }

 private:
  void serve() {
    while (!stopping_) {
      auto socket = listener_->accept(50);
      if (!socket) continue;
      proto::FrameReader reader;
      bool registered = false;
      std::vector<std::uint8_t> buffer(2048);
      while (!stopping_ && !drop_) {
        const auto result = socket->read(buffer.data(), buffer.size(), 20);
        if (result.kind == TcpSocket::ReadResult::Kind::Closed || result.kind == TcpSocket::ReadResult::Kind::Error) break;
        if (result.kind == TcpSocket::ReadResult::Kind::Data) reader.feed(std::span<const std::uint8_t>(buffer.data(), result.size));
        while (const auto message = reader.next()) {
          if (message->type == proto::MessageType::Register) {
            const auto reply = proto::makeRegisterResult(accept_, accept_ ? "8001" : "", accept_ ? "" : "电话局不收这根线");
            static_cast<void>(socket->writeAll(reply.data(), reply.size()));
            registered = accept_;
          } else if (message->type == proto::MessageType::Hook) {
            if (const auto hook = proto::parseHook(message->payload)) {
              std::lock_guard lock(mutex_);
              hooks_.push_back(*hook);
            }
          } else if (message->type == proto::MessageType::Audio) {
            if (const auto audio = proto::parseAudio(message->payload)) {
              std::lock_guard lock(mutex_);
              samples_ += audio->samples.size();
            }
          }
        }
        if (registered && send_.exchange(false)) {
          const auto ring = proto::makeRing(true);
          static_cast<void>(socket->writeAll(ring.data(), ring.size()));
          const std::vector<std::int16_t> block(160, 1000);
          for (unsigned count = 0; count < 5; ++count) {
            const auto audio = proto::makeAudio(block);
            static_cast<void>(socket->writeAll(audio.data(), audio.size()));
          }
        }
      }
      drop_ = false;
    }
  }

  bool accept_;
  std::unique_ptr<TcpListener> listener_;
  std::thread thread_;
  std::atomic<bool> stopping_{false};
  std::atomic<bool> send_{false};
  std::atomic<bool> drop_{false};
  std::mutex mutex_;
  std::vector<proto::HookInfo> hooks_;
  std::size_t samples_{0};
};

/** 等条件成立，最多 5 秒。 */
template <typename Condition>
bool waitFor(Condition condition) {
  for (int index = 0; index < 500; ++index) {
    if (condition()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  return condition();
}

TEST(TcpPhoneLine, ARegisteredLineIsAvailableAndCarriesHookAudioAndRing) {
  FakeExchange exchange(true);
  TcpPhoneLine line;
  line.start({"127.0.0.1", exchange.port()});
  ASSERT_TRUE(waitFor([&] { return line.available(); }));
  EXPECT_EQ(line.status().number, "8001") << "号码是电话局分配的";
  EXPECT_EQ(line.status().state, TcpPhoneLine::State::Registered);

  line.setHook(true, 0);
  const std::vector<std::int16_t> out(160, 5);
  line.write(out);
  ASSERT_TRUE(waitFor([&] { return !exchange.hooks().empty() && exchange.samplesReceived() >= 160; }));
  EXPECT_TRUE(exchange.hooks().front().offHook);

  exchange.sendAudioAndRing();
  ASSERT_TRUE(waitFor([&] { return line.ringing(); }));
  std::vector<std::int16_t> in(160);
  std::size_t got = 0;
  ASSERT_TRUE(waitFor([&] {
    got = line.read(in);
    return got > 0;
  })) << "攒够 60 毫秒的缓冲后开始送出声音";
  EXPECT_EQ(in[0], 1000);
  line.stop();
  EXPECT_EQ(line.status().state, TcpPhoneLine::State::Stopped);
  EXPECT_FALSE(line.available());
}

TEST(TcpPhoneLine, ARejectedRegistrationShowsTheReasonAndIsNotAvailable) {
  FakeExchange exchange(false);
  TcpPhoneLine line;
  line.start({"127.0.0.1", exchange.port()});
  ASSERT_TRUE(waitFor([&] { return line.status().state == TcpPhoneLine::State::Rejected; }));
  EXPECT_EQ(line.status().reason, "电话局不收这根线");
  EXPECT_FALSE(line.available());
}

TEST(TcpPhoneLine, ANoListenerMeansDisconnectedWithAReason) {
  std::string error;
  auto listener = TcpListener::listenLoopback(0, error);
  const std::uint16_t port = listener->port();
  listener.reset();
  TcpPhoneLine line;
  line.start({"127.0.0.1", port});
  ASSERT_TRUE(waitFor([&] { return line.status().state == TcpPhoneLine::State::Disconnected; }));
  EXPECT_FALSE(line.status().reason.empty());
}

TEST(TcpPhoneLine, TheStatusHandlerIsCalledWhenTheStateChanges) {
  FakeExchange exchange(true);
  TcpPhoneLine line;
  std::atomic<int> calls{0};
  line.setStatusHandler([&] { ++calls; });
  line.start({"127.0.0.1", exchange.port()});
  ASSERT_TRUE(waitFor([&] { return line.available(); }));
  EXPECT_GE(calls.load(), 2) << "连接中与已登记各通知一次";
}

TEST(TcpPhoneLine, AnUnderrunRepeatsTheLastAudioInsteadOfSilence) {
  FakeExchange exchange(true);
  TcpPhoneLine line;
  line.start({"127.0.0.1", exchange.port()});
  ASSERT_TRUE(waitFor([&] { return line.available(); }));
  line.setHook(true, 0);
  exchange.sendAudioAndRing();
  // 假电话局送 5 块共 800 个有效采样；攒够预填后把它们全部读出
  std::vector<std::int16_t> in(160);
  std::size_t total = 0;
  ASSERT_TRUE(waitFor([&] {
    total += line.read(in);
    return total >= 800;
  }));
  EXPECT_FALSE(line.lastReadRepeated());
  // 缓冲放空后继续读：重复最近有效块维持载波，而不是返回 0（静音会让调制解调器判载波消失）
  std::vector<std::int16_t> again(160, 0);
  const std::size_t got = line.read(again);
  EXPECT_GT(got, 0u) << "下行欠载时重复上一块";
  EXPECT_TRUE(line.lastReadRepeated());
  EXPECT_EQ(again[0], 1000);
  line.stop();
}

}  // namespace
