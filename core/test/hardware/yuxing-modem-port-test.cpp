/*
 * ------------------------------------------------------------------------
 * 名称：yuxing-modem-port-test.cpp
 * 说明：裕兴调制解调器接口的测试：机器逐位发来的字节被还原并交给调制解调器，调制解调器的回应按位送回线上并在起始位拉低 IRQ，
 *       忙线与接收允许线的行为，没有接在手柄口 2 上时什么也不驱动。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：测试里用一个可手动推进的时钟扮演机器：发送按上网软件的节拍（起始位 86、数据位 89、最后一位 83 个周期，之后停止位与间隔 105 个周期），
 *       接收按它的 IRQ 处理程序的节拍（起始位下降沿之后每位 90 个周期，在每位中间取样）。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <cstdint>
#include <string>

#include "bootstrap/machines/yuxing/yuxing-modem-port.hpp"
#include "contracts/hardware/clock.hpp"
#include "contracts/hardware/phone-line.hpp"
#include "logic/hardware/lines/wired-or-line.hpp"
#include "logic/hardware/modem-hayes/modem-hayes.hpp"

namespace {

namespace hw = ember::contracts::hardware;
using ember::bootstrap::YuxingModemPort;
using ember::logic::hardware::ModemHayes;

constexpr hw::MasterTime CYCLE_TICKS = 15;

/** 手动推进的时钟。 */
class TestClock final : public hw::Clock {
 public:
  [[nodiscard]] hw::MasterTime now() const override { return now_; }
  void advance(hw::MasterTime ticks) override { now_ += ticks; }
  void cycles(std::int64_t count) { now_ += count * CYCLE_TICKS; }

 private:
  hw::MasterTime now_{0};
};

/** 一台带调制解调器接口的“机器”。 */
struct Rig {
  TestClock clock;
  ember::logic::hardware::WiredOrIrqLine irq;
  hw::NullPhoneLine line;
  ModemHayes modem{line};
  YuxingModemPort port{clock, irq, modem, CYCLE_TICKS};

  Rig() { port.plug(true); }

  /** 写 $4016。 */
  void write(std::uint8_t value) { port.write(0x4016, value); }

  /** 按上网软件的发送例程送一个字节。 */
  void sendByte(std::uint8_t byte) {
    write(0x02);
    clock.cycles(86);
    for (unsigned bit = 0; bit < 8; ++bit) {
      write(static_cast<std::uint8_t>(((~byte >> bit) & 1U) << 1));
      clock.cycles(bit == 7 ? 83 : 89);
    }
    write(0x00);
    clock.cycles(105);
    port.advance();
  }

  void sendText(const std::string& text) {
    for (const char c : text) sendByte(static_cast<std::uint8_t>(c));
  }

  /** 读 $4017。 */
  [[nodiscard]] std::uint8_t read() { return port.read(0x4017).value; }

  /** 按它的 IRQ 处理程序的节拍收一个字节：等 IRQ，之后每位在中间取样；超时没有 IRQ 返回 -1。 */
  int receiveByte() {
    write(0x01);
    for (unsigned step = 0; step < 4000 && !irq.active(); ++step) {
      clock.cycles(2);
      port.advance();
    }
    if (!irq.active()) return -1;
    const std::int64_t start = clock.now();
    int byte = 0;
    for (unsigned bit = 0; bit < 8; ++bit) {
      while (clock.now() < start + CYCLE_TICKS * (hw::MasterTime{90} * (bit + 1) + 45)) {
        clock.cycles(1);
        port.advance();
      }
      if ((read() & 0x02U) != 0) byte |= 1 << bit;
    }
    while (clock.now() < start + CYCLE_TICKS * 900) {
      clock.cycles(1);
      port.advance();
    }
    return byte;
  }
};

TEST(YuxingModemPort, ABytePulsedOutBitByBitReachesTheModemAsACommand) {
  Rig rig;
  rig.sendText("AT\r");
  std::string reply;
  for (int byte = rig.receiveByte(); byte >= 0 && reply.size() < 6; byte = rig.receiveByte()) reply.push_back(static_cast<char>(byte));
  EXPECT_EQ(reply, "\r\nOK\r\n");
}

TEST(YuxingModemPort, ReceivingAByteDoesNotRaiseTheBusyLine) {
  Rig rig;
  rig.sendText("AT\r");
  EXPECT_EQ(rig.read() & 0x01U, 0U) << "空闲时不忙";
  rig.write(0x01);
  for (unsigned step = 0; step < 4000 && !rig.irq.active(); ++step) {
    rig.clock.cycles(2);
    rig.port.advance();
  }
  ASSERT_TRUE(rig.irq.active());
  EXPECT_EQ(rig.read() & 0x01U, 0U) << "收与发全双工，正在收字节不挡发送";
  EXPECT_EQ(rig.read() & 0x02U, 0U) << "起始位是低电平";
  rig.clock.cycles(100);
  rig.port.advance();
  EXPECT_FALSE(rig.irq.active()) << "IRQ 只在起始位期间有效";
}

TEST(YuxingModemPort, TheBusyLineIsHighWhenTheModemCannotTakeMore) {
  Rig rig;
  // 不取回应，反复发命令把回应队列灌满。
  for (int round = 0; round < 800 && (rig.read() & 0x01U) == 0; ++round) rig.sendText("AT\r");
  EXPECT_EQ(rig.read() & 0x01U, 1U) << "回应队列满时忙";
}

TEST(YuxingModemPort, NothingIsDeliveredWhileTheReceiveEnableLineIsLow) {
  Rig rig;
  rig.sendText("AT\r");
  rig.write(0x00);
  for (unsigned step = 0; step < 4000; ++step) {
    rig.clock.cycles(2);
    rig.port.advance();
  }
  EXPECT_FALSE(rig.irq.active());
  EXPECT_EQ(rig.read() & 0x02U, 0x02U) << "线路空闲是高电平";
}

TEST(YuxingModemPort, UnpluggedItDrivesNothing) {
  Rig rig;
  rig.port.plug(false);
  EXPECT_EQ(rig.port.read(0x4017).drivenMask, 0);
  rig.sendText("AT\r");
  rig.write(0x01);
  rig.clock.cycles(5000);
  rig.port.advance();
  EXPECT_FALSE(rig.irq.active());
}

}  // namespace
