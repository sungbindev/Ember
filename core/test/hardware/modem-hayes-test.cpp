/*
 * ------------------------------------------------------------------------
 * 名称：modem-hayes-test.cpp
 * 说明：Hayes 调制解调器的测试：AT 命令与结果码、没有电话线时的拨号、经一台最小交换机的呼叫（拨号音、按键拨号、回铃、应答、握手、数据、转义、挂机、忙音、没有拨号音）。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：最小交换机在测试里：两个用户，摘机给拨号音，收一位按键拨号音的号码，“2”呼叫对方（对方振铃、主叫听回铃），“9”是空号（忙音）；通话时两条线的声音互相接通。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <deque>
#include <string>
#include <string_view>
#include <vector>

#include "contracts/hardware/phone-line.hpp"
#include "logic/hardware/modem-hayes/line-modem.hpp"
#include "logic/hardware/modem-hayes/modem-hayes.hpp"

namespace {

using ember::contracts::hardware::NullPhoneLine;
using ember::contracts::hardware::PhoneLine;
using ember::logic::hardware::LineModem;
using ember::logic::hardware::ModemHayes;

constexpr std::size_t BLOCK = 160;

/** 向调制解调器送一串字节，像机器一样。 */
void send(ModemHayes& modem, std::string_view text) {
  for (const char c : text) modem.receiveFromDte(static_cast<std::uint8_t>(c));
}

/** 取走调制解调器给机器的全部字节。 */
std::string drain(ModemHayes& modem) {
  std::string text;
  std::uint8_t byte = 0;
  while (modem.popToDte(byte)) text.push_back(static_cast<char>(byte));
  return text;
}

TEST(ModemHayes, FactorySettingsAnswerOkWithoutEcho) {
  NullPhoneLine line;
  ModemHayes modem(line);
  send(modem, "AT&F\r");
  EXPECT_EQ(drain(modem), "\r\nOK\r\n");
  send(modem, "ATX4W1\r");
  EXPECT_EQ(drain(modem), "\r\nOK\r\n");
  send(modem, "ATS6=4\r");
  EXPECT_EQ(drain(modem), "\r\nOK\r\n");
  EXPECT_EQ(modem.reg(6), 4);
}

TEST(ModemHayes, EchoAndNumericResultsFollowTheirCommands) {
  NullPhoneLine line;
  ModemHayes modem(line);
  send(modem, "ATE1\r");
  EXPECT_EQ(drain(modem), "\r\nOK\r\n");
  send(modem, "AT\r");
  EXPECT_EQ(drain(modem), "AT\r\r\nOK\r\n");
  send(modem, "ATE0V0\r");
  EXPECT_EQ(drain(modem), "ATE0V0\r0\r") << "命令行本身按执行前的回显设置回显";
  send(modem, "ATK\r");
  EXPECT_EQ(drain(modem), "4\r") << "未知命令是 ERROR（数字 4）";
  send(modem, "ATZ\r");
  EXPECT_EQ(drain(modem), "\r\nOK\r\n") << "ATZ 回到文字结果";
}

TEST(ModemHayes, UnknownCommandsAndBadRegistersAreErrors) {
  NullPhoneLine line;
  ModemHayes modem(line);
  send(modem, "ATK\r");
  EXPECT_EQ(drain(modem), "\r\nERROR\r\n");
  send(modem, "ATS300=1\r");
  EXPECT_EQ(drain(modem), "\r\nERROR\r\n");
  send(modem, "hello\r");
  EXPECT_EQ(drain(modem), "") << "不是 AT 开头的行不回应";
}

TEST(ModemHayes, ARegisterCanBeReadBack) {
  NullPhoneLine line;
  ModemHayes modem(line);
  send(modem, "ATS7?\r");
  EXPECT_EQ(drain(modem), "\r\n050\r\n\r\nOK\r\n");
}

TEST(ModemHayes, DialingWithoutAPhoneLineEndsWithNoCarrierAndTheExtraBytesAreDiscarded) {
  NullPhoneLine line;
  ModemHayes modem(line);
  send(modem, "ATDT 68571133\r");
  send(modem, std::string_view("\0\0\0\0\0\r8", 7));
  EXPECT_EQ(drain(modem), "") << "呼叫建立期间的字节被丢弃";
  modem.run(8000 * 2);
  EXPECT_EQ(drain(modem), "\r\nNO CARRIER\r\n");
  EXPECT_EQ(modem.dialedNumber(), "68571133");
  EXPECT_FALSE(modem.offHook());
  EXPECT_EQ(modem.status(), ModemHayes::Status::NoLine);
}

/** 一个用户的电话线（测试用）。 */
class TestLine final : public PhoneLine {
 public:
  bool linkUp{true};
  bool hook{false};
  bool ring{false};
  std::deque<std::int16_t> toModem;
  std::deque<std::int16_t> fromModem;
  std::vector<std::pair<bool, std::uint64_t>> hookEvents;
  bool repeated{false};

  [[nodiscard]] bool available() const override { return linkUp; }
  void setHook(bool offHook, std::uint64_t position) override {
    hook = offHook;
    hookEvents.emplace_back(offHook, position);
  }
  void write(std::span<const std::int16_t> samples) override { fromModem.insert(fromModem.end(), samples.begin(), samples.end()); }
  std::size_t read(std::span<std::int16_t> out) override {
    const std::size_t count = std::min(out.size(), toModem.size());
    for (std::size_t index = 0; index < count; ++index) {
      out[index] = toModem.front();
      toModem.pop_front();
    }
    return count;
  }
  [[nodiscard]] bool ringing() const override { return ring; }
  [[nodiscard]] bool lastReadRepeated() const override { return repeated; }
};

/** 两个用户的最小交换机。 */
class MiniExchange {
 public:
  TestLine lineA;
  TestLine lineB;
  bool dialTone{true};

  /** 推进一个块：从两条线取声音，按各自的状态送回信号音或对方的声音。 */
  void step() {
    std::array<std::int16_t, BLOCK> fromA = take(lineA);
    std::array<std::int16_t, BLOCK> fromB = take(lineB);
    std::array<std::int16_t, BLOCK> toA{};
    std::array<std::int16_t, BLOCK> toB{};
    advance(a_, b_, lineA, lineB, fromA, toA);
    advance(b_, a_, lineB, lineA, fromB, toB);
    if (a_.state == State::Talking && b_.state == State::Talking) {
      toA = fromB;
      toB = fromA;
    }
    push(lineA, toA);
    push(lineB, toB);
  }

  void run(unsigned blocks) {
    for (unsigned index = 0; index < blocks; ++index) step();
  }

 private:
  enum class State : std::uint8_t { Idle, DialTone, Collect, Ringback, Ringing, Busy, Talking, Silent };
  struct Party {
    State state{State::Idle};
    std::string digits;
    unsigned ticks{0};
    LineModem detector;
  };

  static std::array<std::int16_t, BLOCK> take(TestLine& line) {
    std::array<std::int16_t, BLOCK> block{};
    for (std::size_t index = 0; index < BLOCK && !line.fromModem.empty(); ++index) {
      block[index] = line.fromModem.front();
      line.fromModem.pop_front();
    }
    return block;
  }

  static void push(TestLine& line, const std::array<std::int16_t, BLOCK>& block) { line.toModem.insert(line.toModem.end(), block.begin(), block.end()); }

  /** 在 out 里放 450 Hz 的信号音。 */
  void tone(std::array<std::int16_t, BLOCK>& out) {
    for (std::size_t index = 0; index < BLOCK; ++index) {
      out[index] = static_cast<std::int16_t>(4000.0 * std::sin(phase_));
      phase_ += 2.0 * 3.14159265358979323846 * 450.0 / 8000.0;
    }
  }

  void advance(Party& self, Party& peer, TestLine& line, TestLine& peerLine, const std::array<std::int16_t, BLOCK>& in, std::array<std::int16_t, BLOCK>& out) {
    if (!line.hook) {
      if (self.state == State::Ringing && peer.state != State::Ringback) {
        line.ring = false;
        self.state = State::Idle;
      } else if (self.state != State::Ringing) {
        /* 挂机：正在振铃的对方停止振铃，通话中的对方只剩静默。 */
        if ((self.state == State::Talking || self.state == State::Ringback) && peer.state == State::Ringing) {
          peer.state = State::Idle;
          peerLine.ring = false;
        } else if (self.state == State::Talking) {
          peer.state = State::Silent;
        }
        self.state = State::Idle;
      }
      self.digits.clear();
      self.ticks = 0;
      return;
    }
    switch (self.state) {
      case State::Idle:
        self.state = State::DialTone;
        self.detector.resetDetectors();
        break;
      case State::Ringing:
        line.ring = false;
        self.state = State::Talking;
        peer.state = State::Talking;
        break;
      case State::DialTone:
      case State::Collect: {
        if (self.state == State::DialTone && dialTone) tone(out);
        std::array<std::int16_t, BLOCK> unused{};
        self.detector.process(in, unused);
        char digit = 0;
        while (self.detector.takeDigit(digit)) {
          self.digits.push_back(digit);
          self.state = State::Collect;
        }
        if (self.digits == "2") {
          if (peer.state == State::Idle && !peerLine.hook) {
            self.state = State::Ringback;
            peer.state = State::Ringing;
            peerLine.ring = true;
          } else {
            self.state = State::Busy;
          }
          self.ticks = 0;
        } else if (!self.digits.empty()) {
          self.state = State::Busy;
          self.ticks = 0;
        }
        break;
      }
      case State::Ringback:
        if (self.ticks++ % 250 < 50) tone(out);
        break;
      case State::Busy:
        if (self.ticks++ % 35 < 17) tone(out);
        break;
      case State::Talking:
      case State::Silent:
        break;
    }
  }
  Party a_;
  Party b_;
  double phase_{0.0};
};

/** 推进两台调制解调器与交换机。 */
void runAll(MiniExchange& exchange, ModemHayes& a, ModemHayes& b, unsigned blocks) {
  for (unsigned index = 0; index < blocks; ++index) {
    a.run(BLOCK);
    b.run(BLOCK);
    exchange.step();
  }
}

TEST(ModemHayes, ACallConnectsTransfersDataEscapesAndHangsUp) {
  MiniExchange exchange;
  ModemHayes a(exchange.lineA);
  ModemHayes b(exchange.lineB);
  send(a, "ATX4W1\r");
  send(b, "ATS0=1\r");
  static_cast<void>(drain(a));
  static_cast<void>(drain(b));

  send(a, "ATDT2\r");
  EXPECT_EQ(a.status(), ModemHayes::Status::Dialing);
  unsigned blocks = 0;
  for (; blocks < 3000 && !(a.online() && b.online()); ++blocks) runAll(exchange, a, b, 1);
  ASSERT_TRUE(a.online()) << "呼叫方 " << blocks << " 个块后仍没连上";
  ASSERT_TRUE(b.online());
  EXPECT_EQ(a.rate(), 2400U);
  EXPECT_EQ(drain(a), "\r\nCARRIER 2400\r\n\r\nCONNECT 2400\r\n");
  const std::string answered = drain(b);
  EXPECT_NE(answered.find("RING"), std::string::npos);
  EXPECT_NE(answered.find("CONNECT 2400"), std::string::npos);
  EXPECT_EQ(a.status(), ModemHayes::Status::Connected);
  ASSERT_FALSE(exchange.lineA.hookEvents.empty());
  EXPECT_TRUE(exchange.lineA.hookEvents.front().first) << "摘机";

  std::string fromA;
  std::string fromB;
  for (unsigned index = 0; index < 40; ++index) {
    fromA.push_back(static_cast<char>('a' + index % 26));
    fromB.push_back(static_cast<char>('A' + index % 26));
  }
  std::size_t sentA = 0;
  std::size_t sentB = 0;
  std::string heardByA;
  std::string heardByB;
  for (unsigned block = 0; block < 600 && (heardByA.size() < fromB.size() || heardByB.size() < fromA.size()); ++block) {
    while (sentA < fromA.size() && a.canAccept()) a.receiveFromDte(static_cast<std::uint8_t>(fromA[sentA++]));
    while (sentB < fromB.size() && b.canAccept()) b.receiveFromDte(static_cast<std::uint8_t>(fromB[sentB++]));
    runAll(exchange, a, b, 1);
    heardByA += drain(a);
    heardByB += drain(b);
  }
  EXPECT_EQ(heardByB, fromA);
  EXPECT_EQ(heardByA, fromB);

  send(a, "+++");
  runAll(exchange, a, b, 100);
  EXPECT_EQ(drain(a), "\r\nOK\r\n");
  EXPECT_FALSE(a.online());
  EXPECT_EQ(a.status(), ModemHayes::Status::Connected) << "转义之后线路仍接着";
  send(a, "ATH\r");
  EXPECT_EQ(drain(a), "\r\nOK\r\n");
  EXPECT_FALSE(a.offHook());
  runAll(exchange, a, b, 300);
  const std::string afterHangUp = drain(b);
  EXPECT_NE(afterHangUp.find("\r\nNO CARRIER\r\n"), std::string::npos) << "对方挂机后载波消失，按 S10 挂机";
  EXPECT_FALSE(b.offHook());
}

TEST(ModemHayes, RepeatedBlocksKeepTheCarrierButDeliverNoBytes) {
  MiniExchange exchange;
  ModemHayes a(exchange.lineA);
  ModemHayes b(exchange.lineB);
  send(a, "ATX4W1\r");
  send(b, "ATS0=1\r");
  static_cast<void>(drain(a));
  static_cast<void>(drain(b));
  send(a, "ATDT2\r");
  for (unsigned blocks = 0; blocks < 3000 && !(a.online() && b.online()); ++blocks) runAll(exchange, a, b, 1);
  ASSERT_TRUE(a.online() && b.online());
  static_cast<void>(drain(a));
  static_cast<void>(drain(b));
  /* 欠载重复块：载波还在，但这段解调出的字节是假数据，不能给机器。 */
  exchange.lineB.repeated = true;
  for (const char byte : std::string("junk\r")) a.receiveFromDte(static_cast<std::uint8_t>(byte));
  runAll(exchange, a, b, 120);
  EXPECT_TRUE(drain(b).empty()) << "重复块不该解调出字节";
  EXPECT_TRUE(b.online()) << "重复块维持载波";
  exchange.lineB.repeated = false;
  for (const char byte : std::string("after\r")) a.receiveFromDte(static_cast<std::uint8_t>(byte));
  std::string heard;
  for (unsigned block = 0; block < 300 && heard.find("after") == std::string::npos; ++block) {
    runAll(exchange, a, b, 1);
    heard += drain(b);
  }
  EXPECT_NE(heard.find("after"), std::string::npos) << "恢复后数据照常：" << heard;
}

TEST(ModemHayes, ADialedBusyLineEndsWithBusy) {
  MiniExchange exchange;
  ModemHayes a(exchange.lineA);
  ModemHayes b(exchange.lineB);
  send(a, "ATDT9\r");
  static_cast<void>(drain(a));
  runAll(exchange, a, b, 800);
  EXPECT_EQ(drain(a), "\r\nBUSY\r\n");
  EXPECT_FALSE(a.offHook());
}

TEST(ModemHayes, NoDialToneEndsWithNoDialtone) {
  MiniExchange exchange;
  exchange.dialTone = false;
  ModemHayes a(exchange.lineA);
  ModemHayes b(exchange.lineB);
  send(a, "ATDT2\r");
  runAll(exchange, a, b, 300);
  EXPECT_EQ(drain(a), "\r\nNO DIALTONE\r\n");
  EXPECT_FALSE(a.offHook());
}

TEST(ModemHayes, SavedCommandSettingsSurviveALoadSoDialingStillAnswersCarrier) {
  MiniExchange exchange;
  ModemHayes configured(exchange.lineA);
  send(configured, "ATX4W1\r");
  send(configured, "ATS6=4\r");
  static_cast<void>(drain(configured));
  ember::contracts::hardware::StateWriter out;
  configured.saveState(out);

  // 像读档那样：新的调制解调器没有收到初始化命令，只恢复存档里的设置
  ModemHayes restored(exchange.lineA);
  ember::contracts::hardware::StateReader in(out.data());
  restored.loadState(in);
  in.finish();
  EXPECT_EQ(restored.reg(6), 4);

  ModemHayes b(exchange.lineB);
  send(b, "ATS0=1\r");
  static_cast<void>(drain(b));
  send(restored, "ATDT2\r");
  unsigned blocks = 0;
  for (; blocks < 3000 && !(restored.online() && b.online()); ++blocks) runAll(exchange, restored, b, 1);
  ASSERT_TRUE(restored.online()) << "呼叫方 " << blocks << " 个块后仍没连上";
  EXPECT_EQ(drain(restored), "\r\nCARRIER 2400\r\n\r\nCONNECT 2400\r\n") << "W1 保留：先 CARRIER，上网软件靠它判定拨通";
}

TEST(ModemHayes, PulseDialingDrivesTheHookWithTheDigitsAsPulses) {
  MiniExchange exchange;
  ModemHayes a(exchange.lineA);
  ModemHayes b(exchange.lineB);
  send(a, "ATDP2\r");
  runAll(exchange, a, b, 300);
  const auto& events = exchange.lineA.hookEvents;
  /* 摘机一次，数字 2 是两次断开与接通。 */
  ASSERT_GE(events.size(), 5U);
  EXPECT_TRUE(events[0].first);
  EXPECT_FALSE(events[1].first);
  EXPECT_TRUE(events[2].first);
  EXPECT_FALSE(events[3].first);
  EXPECT_TRUE(events[4].first);
  EXPECT_EQ(events[2].second - events[1].second, 480U) << "断开 60 毫秒";
  EXPECT_EQ(events[3].second - events[2].second, 320U) << "接通 40 毫秒";
}

}  // namespace
