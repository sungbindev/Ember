/*
 * ------------------------------------------------------------------------
 * 名称：line-modem-test.cpp
 * 说明：调制解调器线路一侧（LineModem）的测试：按键拨号音的收发、拨号音、忙音与回铃音的识别、应答音、V.22bis 握手与字节双向传送。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：两台 LineModem 背靠背相连，一台的输出就是另一台的输入（延迟一个块）；块长 160 个采样（20 毫秒）。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "logic/hardware/modem-hayes/line-modem.hpp"

namespace {

using ember::logic::hardware::LineModem;

constexpr std::size_t BLOCK = 160;

/** 两台调制解调器背靠背相连。 */
struct BackToBack {
  LineModem a;
  LineModem b;
  std::array<std::int16_t, BLOCK> toA{};
  std::array<std::int16_t, BLOCK> toB{};

  /** 推进一个块。 */
  void step() {
    std::array<std::int16_t, BLOCK> fromA{};
    std::array<std::int16_t, BLOCK> fromB{};
    a.process(toA, fromA);
    b.process(toB, fromB);
    toA = fromB;
    toB = fromA;
  }

  void run(unsigned blocks) {
    for (unsigned index = 0; index < blocks; ++index) step();
  }
};

/** 向一台调制解调器送 450 Hz 的信号 on 个块、静默 off 个块，重复 times 次。 */
void feedCadence(LineModem& modem, unsigned on, unsigned off, unsigned times) {
  std::array<std::int16_t, BLOCK> in{};
  std::array<std::int16_t, BLOCK> out{};
  double phase = 0.0;
  for (unsigned cycle = 0; cycle < times; ++cycle) {
    for (unsigned block = 0; block < on + off; ++block) {
      for (std::size_t index = 0; index < BLOCK; ++index) {
        in[index] = block < on ? static_cast<std::int16_t>(4000.0 * std::sin(phase)) : std::int16_t{0};
        phase += 2.0 * 3.14159265358979323846 * 450.0 / 8000.0;
      }
      modem.process(in, out);
    }
  }
}

TEST(LineModem, DtmfDigitsSentByOneModemAreHeardByTheOther) {
  BackToBack line;
  line.a.sendDtmf("68571133");
  line.run(120);
  EXPECT_FALSE(line.a.sendingDtmf());
  std::string heard;
  char digit = 0;
  while (line.b.takeDigit(digit)) heard.push_back(digit);
  EXPECT_EQ(heard, "68571133");
}

TEST(LineModem, ADialToneIsRecognizedAfterOnePointTwoSecondsOfContinuousTone) {
  LineModem modem;
  feedCadence(modem, 40, 0, 1);
  EXPECT_EQ(modem.progressTone(), LineModem::Tone::None) << "0.8 秒还不能断定";
  feedCadence(modem, 30, 0, 1);
  EXPECT_EQ(modem.progressTone(), LineModem::Tone::Dial);
}

TEST(LineModem, TheBusyToneIsRecognizedFromItsCadence) {
  LineModem modem;
  feedCadence(modem, 17, 17, 4);
  EXPECT_EQ(modem.progressTone(), LineModem::Tone::Busy);
}

TEST(LineModem, TheRingbackToneIsRecognizedFromItsLongBurst) {
  LineModem modem;
  feedCadence(modem, 50, 100, 1);
  EXPECT_EQ(modem.progressTone(), LineModem::Tone::Ringback);
}

TEST(LineModem, TheAnswerToneIsHeardAndItsEndIsReported) {
  BackToBack line;
  line.b.setAnswerTone(true);
  line.run(100);
  EXPECT_TRUE(line.a.answerToneActive());
  EXPECT_FALSE(line.a.takeAnswerToneEnded());
  line.b.setAnswerTone(false);
  line.run(30);
  EXPECT_FALSE(line.a.answerToneActive());
  EXPECT_TRUE(line.a.takeAnswerToneEnded());
}

TEST(LineModem, TwoModemsConnectAtTwoThousandFourHundredAndCarryBytesBothWays) {
  BackToBack line;
  line.a.startData(true);
  line.b.startData(false);
  for (unsigned block = 0; block < 600 && !(line.a.dataState() == LineModem::DataState::Connected && line.b.dataState() == LineModem::DataState::Connected); ++block) line.step();
  ASSERT_EQ(line.a.dataState(), LineModem::DataState::Connected);
  ASSERT_EQ(line.b.dataState(), LineModem::DataState::Connected);
  EXPECT_EQ(line.a.dataRate(), 2400U);
  EXPECT_EQ(line.b.dataRate(), 2400U);

  /* 双方都训练成功之后再送数据。 */
  line.run(40);
  std::vector<std::uint8_t> sentByA;
  std::vector<std::uint8_t> sentByB;
  std::vector<std::uint8_t> heardByA;
  std::vector<std::uint8_t> heardByB;
  for (unsigned index = 0; index < 64; ++index) {
    sentByA.push_back(static_cast<std::uint8_t>(index * 3 + 1));
    sentByB.push_back(static_cast<std::uint8_t>(255 - index));
  }
  std::size_t nextA = 0;
  std::size_t nextB = 0;
  for (unsigned block = 0; block < 400 && (heardByA.size() < sentByB.size() || heardByB.size() < sentByA.size()); ++block) {
    while (nextA < sentByA.size() && line.a.writeByte(sentByA[nextA])) ++nextA;
    while (nextB < sentByB.size() && line.b.writeByte(sentByB[nextB])) ++nextB;
    line.step();
    std::uint8_t byte = 0;
    while (line.a.readByte(byte)) heardByA.push_back(byte);
    while (line.b.readByte(byte)) heardByB.push_back(byte);
  }
  EXPECT_EQ(heardByB, sentByA);
  EXPECT_EQ(heardByA, sentByB);
}

TEST(LineModem, ThePeerHangingUpIsReportedAsALostCarrier) {
  BackToBack line;
  line.a.startData(true);
  line.b.startData(false);
  line.run(300);
  ASSERT_EQ(line.a.dataState(), LineModem::DataState::Connected);
  line.b.stopData();
  line.run(100);
  EXPECT_TRUE(line.a.carrierLost());
}

}  // namespace
