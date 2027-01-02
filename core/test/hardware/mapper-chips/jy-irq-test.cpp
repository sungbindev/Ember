/*
 * ------------------------------------------------------------------------
 * 名称：jy-irq-test.cpp
 * 说明：JY 公司 ASIC 的 IRQ 计数器的测试：四种计数源、预分频（8 位与低 3 位）、
 *       递增与递减方向、异或初值、允许与撤销、复位与存读档。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-30
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <cstdint>

#include "contracts/hardware/state-stream.hpp"
#include "logic/hardware/lines/wired-or-line.hpp"
#include "logic/hardware/mapper-chips/jy-irq/jy-irq.hpp"

namespace {

using ember::contracts::hardware::MapperCircuit;
using ember::contracts::hardware::StateReader;
using ember::contracts::hardware::StateWriter;
using ember::logic::hardware::WiredOrIrqLine;
using ember::logic::hardware::mapper_chips::JyIrq;

/** 芯片测试台。 */
struct Rig {
  Rig() : chip(irq) {}

  void write(unsigned index, std::uint8_t value) { chip.writeRegister(static_cast<std::uint16_t>(0xC000 + index), value); }

  /** 递减方向、CPU 周期计数源：预分频 1、计数器 0，一个周期后计数器到 $FF 发 IRQ。 */
  void armCpuDown() {
    write(4, 1);
    write(5, 0);
    write(1, 0x80);
    write(0, 1);
  }

  WiredOrIrqLine irq;
  JyIrq chip;
};

TEST(JyIrq, CpuCycleSourceCountsDownAndRaisesIrqAtFF) {
  Rig rig;
  rig.armCpuDown();
  rig.chip.onCpuCycle();
  EXPECT_TRUE(rig.irq.active());
  rig.write(2, 0);
  EXPECT_FALSE(rig.irq.active());
  // 预分频回到 0 后要走满 256 个周期才再计数。
  rig.write(0, 1);
  for (int i = 0; i < 255; ++i) rig.chip.onCpuCycle();
  EXPECT_FALSE(rig.irq.active());
  rig.chip.onCpuCycle();
  EXPECT_TRUE(rig.irq.active());
}

TEST(JyIrq, OnlyTheSelectedSourceTicks) {
  Rig rig;
  rig.armCpuDown();
  rig.chip.onCpuWrite(0x8000);
  rig.chip.onVideoRead(0x0000);
  rig.chip.onVideoAddress(0x1000);
  EXPECT_FALSE(rig.irq.active()) << "计数源是 CPU 周期，其他事件不计数";
  rig.write(1, 0x83);  // 递减、CPU 写
  rig.chip.onCpuCycle();
  EXPECT_FALSE(rig.irq.active());
  rig.chip.onCpuWrite(0x2002);
  EXPECT_TRUE(rig.irq.active());
}

TEST(JyIrq, A12SourceCountsUnfilteredRises) {
  Rig rig;
  rig.write(4, 1);
  rig.write(5, 0);
  rig.write(1, 0x81);  // 递减、A12 上升沿
  rig.write(0, 1);
  rig.chip.onVideoAddress(0x0000);
  EXPECT_FALSE(rig.irq.active());
  rig.chip.onVideoAddress(0x1000);  // 一次低后变高也计数（不滤波）
  EXPECT_TRUE(rig.irq.active());
}

TEST(JyIrq, PpuReadSourceCountsEveryRead) {
  Rig rig;
  rig.write(4, 1);
  rig.write(5, 0);
  rig.write(1, 0x82);  // 递减、PPU 读
  rig.write(3, 0);
  rig.chip.onVideoRead(0x2000);
  EXPECT_TRUE(rig.irq.active());
}

TEST(JyIrq, SmallPrescalerWrapsAtEightAndXorAppliesToLoadedValues) {
  Rig rig;
  rig.write(6, 0xFF);  // 异或寄存器
  rig.write(4, 0xFE);  // 预分频 = $FE ^ $FF = 1
  rig.write(5, 0xFF);  // 计数器 = 0
  rig.write(1, 0x84);  // 递减、CPU 周期、预分频只取低 3 位
  rig.write(0, 1);
  rig.chip.onCpuCycle();  // 预分频 1 -> 0：计数器到 $FF，发 IRQ
  EXPECT_TRUE(rig.irq.active());
  rig.write(2, 0);
  rig.write(0, 1);
  for (int i = 0; i < 7; ++i) rig.chip.onCpuCycle();
  EXPECT_FALSE(rig.irq.active()) << "低 3 位预分频从 0 回绕到 7，7 个周期后还没到 0";
  rig.chip.onCpuCycle();
  EXPECT_TRUE(rig.irq.active());
}

TEST(JyIrq, CountingUpRaisesIrqWhenTheCounterWrapsToZero) {
  Rig rig;
  rig.write(4, 0xFF);  // 预分频 $FF：下一个周期回绕到 0
  rig.write(5, 0xFE);  // 计数器 $FE
  rig.write(1, 0x40);  // 递增、CPU 周期
  rig.write(0, 1);
  rig.chip.onCpuCycle();  // $FF
  EXPECT_FALSE(rig.irq.active());
  for (int i = 0; i < 256; ++i) rig.chip.onCpuCycle();
  EXPECT_TRUE(rig.irq.active());
}

TEST(JyIrq, DisabledCounterDoesNotRaiseIrqAndResetClearsEverything) {
  Rig rig;
  rig.armCpuDown();
  rig.write(0, 0);  // 关闭
  rig.chip.onCpuCycle();
  EXPECT_FALSE(rig.irq.active());
  rig.write(5, 0);  // 计数器回到 0
  rig.write(3, 0);  // 允许
  for (int i = 0; i < 256; ++i) rig.chip.onCpuCycle();
  EXPECT_TRUE(rig.irq.active());
  rig.chip.reset();
  EXPECT_FALSE(rig.irq.active());
  rig.chip.onCpuCycle();
  EXPECT_FALSE(rig.irq.active()) << "复位后计数源与方向回到 0，不计数";
}

TEST(JyIrq, StateSavesAndRestores) {
  Rig saver;
  saver.armCpuDown();
  saver.chip.onCpuCycle();
  StateWriter out;
  static_cast<const MapperCircuit&>(saver.chip).saveState(out);
  Rig loader;
  StateReader in(out.data());
  static_cast<MapperCircuit&>(loader.chip).loadState(in);
  EXPECT_NO_THROW(in.finish());
  const auto expected = static_cast<MapperCircuit&>(saver.chip).state();
  const auto restored = static_cast<MapperCircuit&>(loader.chip).state();
  ASSERT_EQ(restored.size(), expected.size());
  for (std::size_t index = 0; index < expected.size(); ++index) EXPECT_EQ(restored[index].value, expected[index].value) << expected[index].name;
}

}  // namespace