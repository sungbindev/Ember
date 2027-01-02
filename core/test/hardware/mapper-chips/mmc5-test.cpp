/*
 * ------------------------------------------------------------------------
 * 名称：mmc5-test.cpp
 * 说明：MMC5 电路的测试：扫描线 IRQ 与状态读、帧内状态的退出、扩展 RAM 的写限制、
 *       扩展属性与垂直分屏的取指替换、大精灵的图案组切换、填充名称表与名称表写拦截、存读档。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-31
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

#include "contracts/hardware/state-stream.hpp"
#include "logic/hardware/lines/wired-or-line.hpp"
#include "logic/hardware/mapper-chips/mmc5/mmc5.hpp"

namespace {

namespace hw = ember::contracts::hardware;
using ember::logic::hardware::WiredOrIrqLine;
using ember::logic::hardware::mapper_chips::Mmc5;

/** 图案存储的替身：ROM 内容是可推算的数列；没有 ROM 时读图案 RAM 得到固定字节。 */
struct FakeVideo final : hw::VideoSource {
  std::vector<std::uint8_t> rom;
  [[nodiscard]] std::uint8_t nametable(std::uint16_t) const override { return 0; }
  [[nodiscard]] std::uint8_t characterRom(std::size_t offset) const override { return rom.empty() ? 0 : rom[offset % rom.size()]; }
  [[nodiscard]] std::size_t characterRomSize() const override { return rom.size(); }
  [[nodiscard]] std::uint8_t characterRam(std::size_t) const override { return 0xE7; }
};

/** 芯片测试台。 */
struct Rig {
  Rig() : chip(irq) {
    chip.reset();
    video.rom.resize(32768);
    for (std::size_t index = 0; index < video.rom.size(); ++index) video.rom[index] = static_cast<std::uint8_t>((index * 7 + 3) & 0xFFU);
  }

  void write(unsigned address, std::uint8_t value) { chip.writeRegister(static_cast<std::uint16_t>(address), value); }
  [[nodiscard]] std::optional<std::uint8_t> read(unsigned address) { return chip.readRegister(static_cast<std::uint16_t>(address)); }
  void videoRead(unsigned address) { chip.onVideoRead(static_cast<std::uint16_t>(address)); }

  /** 建立帧内状态：3 次同名表读 + 触发读 + 一次名称表取指。IRQ 目标调大避免干扰。 */
  void establishFrame() {
    write(0x5203, 200);
    videoRead(0x2000);
    videoRead(0x2000);
    videoRead(0x2000);
    videoRead(0x2000);
    videoRead(0x2004);
  }

  /** 电路公开的一项状态值。 */
  [[nodiscard]] unsigned stateValue(const std::string& name) const {
    for (const hw::CircuitStateField& field : chip.state()) {
      if (field.name == name) return field.value;
    }
    ADD_FAILURE() << "没有这个状态名：" << name;
    return 0;
  }

  WiredOrIrqLine irq;
  Mmc5 chip;
  FakeVideo video;
};

TEST(Mmc5, ScanlineIrqFiresAtTargetAndStatusReadClearsIt) {
  Rig rig;
  rig.write(0x5203, 1);
  rig.write(0x5204, 0x80);
  rig.videoRead(0x2000);
  rig.videoRead(0x2000);
  rig.videoRead(0x2000);
  rig.videoRead(0x2000);
  EXPECT_FALSE(rig.irq.active());
  rig.videoRead(0x2004);
  EXPECT_TRUE(rig.irq.active()) << "进入帧内的第一次行计数到达目标行";
  const std::optional<std::uint8_t> status = rig.read(0x5204);
  ASSERT_TRUE(status.has_value());
  EXPECT_EQ(*status, 0xC0) << "帧内标志与 IRQ 挂起";
  EXPECT_FALSE(rig.irq.active());
  EXPECT_EQ(rig.read(0x5204).value_or(0), 0x40) << "挂起位读后清除";
}

TEST(Mmc5, InFrameClearsAfterThreeIdleCyclesAndOnVectorRead) {
  Rig rig;
  rig.establishFrame();
  EXPECT_EQ(rig.stateValue("inFrame"), 1U);
  rig.chip.onCpuCycle();
  rig.chip.onCpuCycle();
  EXPECT_EQ(rig.stateValue("inFrame"), 1U);
  rig.chip.onCpuCycle();
  EXPECT_EQ(rig.stateValue("inFrame"), 0U) << "3 个 CPU 周期没有显存读就退出帧内";
  rig.establishFrame();
  EXPECT_EQ(rig.stateValue("inFrame"), 1U);
  EXPECT_FALSE(rig.read(0xFFFA).has_value()) << "读 NMI 向量不驱动总线";
  EXPECT_EQ(rig.stateValue("inFrame"), 0U);
}

TEST(Mmc5, ExRamWritesOutsideTheFrameStoreZeroAndMode3IsReadOnly) {
  Rig rig;
  rig.write(0x5C00, 0x55);
  rig.write(0x5104, 2);
  EXPECT_EQ(rig.read(0x5C00).value_or(0xFF), 0U) << "模式 0 帧外写入落 0";
  rig.write(0x5104, 0);
  rig.establishFrame();
  rig.write(0x5C00, 0x55);
  rig.write(0x5104, 2);
  EXPECT_EQ(rig.read(0x5C00).value_or(0), 0x55) << "帧内写入生效";
  rig.write(0x5104, 3);
  rig.write(0x5C00, 0x11);
  EXPECT_EQ(rig.read(0x5C00).value_or(0), 0x55) << "模式 3 只读";
  rig.write(0x5104, 0);
  EXPECT_FALSE(rig.read(0x5C00).has_value()) << "模式 0/1 CPU 读不到扩展 RAM";
}

TEST(Mmc5, ExtendedAttributesReplaceTheAttributeAndPatternFetches) {
  Rig rig;
  rig.write(0x5104, 2);
  rig.write(0x5C10, 0x8A);
  rig.write(0x5104, 1);
  rig.establishFrame();
  rig.videoRead(0x2010);
  rig.videoRead(0x23C0);
  EXPECT_EQ(rig.chip.readNametable(0x23C0, rig.video).value_or(0), 0xAA) << "调色板 2 复制到全部位";
  rig.videoRead(0x0005);
  const std::size_t offset = (10U << 12U) + 5U;
  EXPECT_EQ(rig.chip.readVideo(0x0005, rig.video).value_or(0), rig.video.rom[offset % rig.video.rom.size()]);
  rig.videoRead(0x000D);
  EXPECT_EQ(rig.chip.readVideo(0x000D, rig.video).value_or(0), rig.video.rom[((10U << 12U) + 13U) % rig.video.rom.size()]);
  EXPECT_FALSE(rig.chip.readVideo(0x0020, rig.video).has_value()) << "没被替换的地址不驱动";
}

TEST(Mmc5, VerticalSplitOverridesNametableAttributeAndPattern) {
  Rig rig;
  rig.write(0x5104, 2);
  rig.write(0x5C04, 0x5C);
  rig.write(0x5104, 0);
  rig.write(0x5200, 0x84);
  rig.write(0x5202, 3);
  rig.write(0x5203, 200);
  rig.videoRead(0x2000);
  rig.videoRead(0x2000);
  rig.videoRead(0x2000);
  rig.videoRead(0x2000);
  rig.videoRead(0x2000);
  EXPECT_EQ(rig.chip.readNametable(0x2000, rig.video).value_or(0), 0x5C) << "分屏区的名称表字节取自扩展 RAM";
  rig.videoRead(0x0003);
  const std::size_t offset = (3U << 12U) + 1U;
  EXPECT_EQ(rig.chip.readVideo(0x0003, rig.video).value_or(0), rig.video.rom[offset % rig.video.rom.size()]) << "分屏区的图案取 $5202 的 4K 页加纵向细滚动";
}

TEST(Mmc5, LargeSpritesUseTheSecondChrSetOutsideTheBackgroundFetches) {
  Rig rig;
  rig.chip.onPpuRegisterWrite(0x2000, 0x20);
  rig.write(0x5101, 3);
  rig.write(0x5128, 9);
  EXPECT_TRUE(rig.chip.takeBankChange());
  EXPECT_EQ(rig.chip.bank(hw::BankSpace::Character, 0x0000), 9U);
  rig.write(0x5120, 2);
  EXPECT_EQ(rig.chip.bank(hw::BankSpace::Character, 0x0000), 2U) << "帧外且最后写的是第一组时用第一组";
  rig.chip.onPpuRegisterWrite(0x2000, 0x00);
  rig.write(0x5128, 7);
  EXPECT_EQ(rig.chip.bank(hw::BankSpace::Character, 0x0000), 2U) << "8x8 精灵恒用第一组";
}

TEST(Mmc5, FillNametableReadsAndWritesAreTakenByTheCircuit) {
  Rig rig;
  rig.write(0x5105, 0xFF);
  rig.write(0x5106, 0x2A);
  rig.write(0x5107, 1);
  EXPECT_EQ(rig.chip.readNametable(0x2000, rig.video).value_or(0), 0x2A);
  EXPECT_EQ(rig.chip.readNametable(0x23C0, rig.video).value_or(0), 0x55);
  EXPECT_TRUE(rig.chip.writeNametable(0x2000, 0x11)) << "填充名称表只读，写入被丢弃";
  EXPECT_EQ(rig.chip.readNametable(0x2000, rig.video).value_or(0), 0x2A);
  rig.write(0x5105, 0x00);
  EXPECT_FALSE(rig.chip.writeNametable(0x2000, 0x11)) << "主板显存象限不拦截";
  EXPECT_FALSE(rig.chip.readNametable(0x2000, rig.video).has_value());
}

TEST(Mmc5, ExRamIsBatteryDataWithADirtyFlag) {
  Rig rig;
  EXPECT_EQ(rig.chip.batteryData().size(), 1024U);
  EXPECT_FALSE(rig.chip.batteryDirty());
  rig.write(0x5C21, 0x39);
  EXPECT_TRUE(rig.chip.batteryDirty());
  const std::vector<std::uint8_t> data = rig.chip.batteryData();
  EXPECT_EQ(data[0x21], 0x39);
  rig.chip.clearBatteryDirty();
  EXPECT_FALSE(rig.chip.batteryDirty());

  Rig loader;
  loader.chip.loadBatteryData(data);
  loader.write(0x5104, 2);
  EXPECT_EQ(loader.read(0x5C21).value_or(0), 0x39);
  loader.chip.reset();
  EXPECT_EQ(loader.chip.batteryData()[0x21], 0x39) << "上电保持扩展 RAM";
  const std::vector<std::uint8_t> wrong(16, 0);
  loader.chip.loadBatteryData(wrong);
  EXPECT_EQ(loader.chip.batteryData()[0x21], 0x39) << "长度对不上不改内容";
}

TEST(Mmc5, StateRoundTripRestoresRegistersAndExRam) {
  Rig saver;
  saver.write(0x5104, 2);
  saver.write(0x5C21, 0x39);
  saver.write(0x5100, 2);
  saver.write(0x5115, 0x83);
  saver.write(0x5101, 2);
  saver.write(0x5123, 0x11);
  saver.write(0x5205, 12);
  saver.write(0x5206, 13);
  saver.write(0x5200, 0xC5);
  saver.establishFrame();
  hw::StateWriter out;
  saver.chip.saveState(out);

  Rig loader;
  const std::vector<std::uint8_t> data = out.data();
  hw::StateReader in(data);
  loader.chip.loadState(in);
  in.finish();
  const auto saverState = saver.chip.state();
  const auto loaderState = loader.chip.state();
  ASSERT_EQ(saverState.size(), loaderState.size());
  for (std::size_t index = 0; index < saverState.size(); ++index) {
    EXPECT_EQ(loaderState[index].value, saverState[index].value) << "状态项 " << saverState[index].name;
  }
  EXPECT_EQ(loader.read(0x5C21).value_or(0), 0x39);
  EXPECT_EQ(loader.read(0x5205).value_or(0), 156);
}

}  // namespace