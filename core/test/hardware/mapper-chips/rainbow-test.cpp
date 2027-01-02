/*
 * ------------------------------------------------------------------------
 * 名称：rainbow-test.cpp
 * 说明：Rainbow 电路的测试：CPU 周期 IRQ 的计数与应答、扫描线 IRQ、OAM 更新代码按 FPGA RAM 填立即数、
 *       NMI/IRQ 向量重定向、$4011 音频输出、换页状态值与存读档。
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
#include "logic/hardware/mapper-chips/rainbow/rainbow.hpp"
#include "logic/hardware/scheduler/master-scheduler.hpp"

namespace {

namespace hw = ember::contracts::hardware;
using ember::logic::hardware::MasterScheduler;
using ember::logic::hardware::WiredOrIrqLine;
using ember::logic::hardware::mapper_chips::Rainbow;

/** 图案与扩展存储的替身：ROM 是可推算的数列，FPGA RAM 按偏移取字节。 */
struct FakeVideo final : hw::VideoSource {
  std::vector<std::uint8_t> rom;
  const std::vector<std::uint8_t>* fpga{nullptr};
  [[nodiscard]] std::uint8_t nametable(std::uint16_t) const override { return 0; }
  [[nodiscard]] std::uint8_t characterRom(std::size_t offset) const override { return rom.empty() ? 0 : rom[offset % rom.size()]; }
  [[nodiscard]] std::size_t characterRomSize() const override { return rom.size(); }
  [[nodiscard]] std::uint8_t characterRam(std::size_t) const override { return 0xE7; }
  [[nodiscard]] std::uint8_t mapperRam(std::size_t offset) const override { return fpga && !fpga->empty() ? (*fpga)[offset % fpga->size()] : 0; }
};

/** 芯片测试台。 */
struct Rig {
  Rig() {
    fpga.assign(8192, 0);
    video.rom.resize(32768);
    for (std::size_t index = 0; index < video.rom.size(); ++index) video.rom[index] = static_cast<std::uint8_t>((index * 7 + 3) & 0xFFU);
    video.fpga = &fpga;
    hw::CircuitOptions options;
    options.scheduler = &scheduler;
    options.cpuClock = {12};
    options.cpuFrequencyHz = 1789773;
    options.sampleRate = 48000;
    options.mapperRamRead = [this](std::size_t offset) { return fpga[offset % fpga.size()]; };
    chip = std::make_unique<Rainbow>(irq, options);
    chip->reset();
  }

  void write(unsigned address, std::uint8_t value) { chip->writeRegister(static_cast<std::uint16_t>(address), value); }
  [[nodiscard]] std::optional<std::uint8_t> read(unsigned address) { return chip->readRegister(static_cast<std::uint16_t>(address)); }
  void videoRead(unsigned address) { chip->onVideoRead(static_cast<std::uint16_t>(address)); }
  void cpuCycle() { chip->onCpuCycle(); }

  /** 连续 3 次同名表读进入帧内（扫描线 0）。 */
  void enterFrame() {
    videoRead(0x2000);
    videoRead(0x2000);
    videoRead(0x2000);
  }

  [[nodiscard]] unsigned stateValue(const std::string& name) const {
    const std::optional<std::uint32_t> value = chip->stateValue(name);
    if (!value) ADD_FAILURE() << "没有这个状态名：" << name;
    return value.value_or(0);
  }

  WiredOrIrqLine irq;
  MasterScheduler scheduler;
  std::vector<std::uint8_t> fpga;
  FakeVideo video;
  std::unique_ptr<Rainbow> chip;
};

TEST(Rainbow, CpuIrqFiresAfterReloadCyclesAndAckClearsIt) {
  Rig rig;
  rig.write(0x4158, 0);
  rig.write(0x4159, 5);
  rig.write(0x415A, 1);
  EXPECT_FALSE(rig.irq.active());
  for (unsigned i = 0; i < 4; ++i) rig.cpuCycle();
  EXPECT_FALSE(rig.irq.active()) << "还没数到重载值";
  rig.cpuCycle();
  EXPECT_TRUE(rig.irq.active()) << "第 5 个 CPU 周期计数到 0 发 IRQ";
  EXPECT_EQ(rig.stateValue("cpuIrqPending"), 1U);
  EXPECT_EQ(rig.read(0x4161).value_or(0) & 0x40, 0x40) << "状态寄存器报告 CPU IRQ 挂起";
  rig.write(0x415B, 0);
  EXPECT_FALSE(rig.irq.active()) << "应答后清除";
  EXPECT_EQ(rig.stateValue("cpuIrqPending"), 0U);
}

TEST(Rainbow, ScanlineIrqFiresAtTargetScanlineAndOffset) {
  Rig rig;
  rig.write(0x4150, 1);
  rig.write(0x4153, 1);
  rig.write(0x4151, 0);
  rig.enterFrame();
  EXPECT_FALSE(rig.irq.active()) << "还在扫描线 0，未到目标行 1";
  rig.videoRead(0x2000);
  rig.videoRead(0x2000);
  rig.videoRead(0x2000);
  EXPECT_TRUE(rig.irq.active()) << "扫描线 1 的第 1 次显存读触发";
  EXPECT_EQ(rig.read(0x4161).value_or(0) & 0x80, 0x80);
  rig.write(0x4152, 0);
  EXPECT_FALSE(rig.irq.active()) << "禁用扫描线 IRQ 后清除";
}

TEST(Rainbow, OamSlowUpdateCodeFillsImmediateFromFpgaRam) {
  Rig rig;
  rig.write(0x4241, 2);
  rig.write(0x4243, 0);
  rig.fpga[0x1800 + 2 * 0x100 + 0] = 0x3C;
  rig.fpga[0x1800 + 2 * 0x100 + 1] = 0x55;
  EXPECT_EQ(rig.read(0x4280).value_or(0), 0xA9) << "读 $4280 生成慢更新代码，首字节 LDA";
  EXPECT_EQ(rig.read(0x4281).value_or(0), 0x3C) << "立即数取 FPGA RAM 页的第 0 字节";
  EXPECT_EQ(rig.read(0x4282).value_or(0), 0x8D) << "接着 STA $2004";
  EXPECT_EQ(rig.read(0x4285).value_or(0), 0xA9) << "第 1 条指令仍是 LDA";
  EXPECT_EQ(rig.read(0x4286).value_or(0), 0x55) << "第 1 个立即数取第 1 字节";
}

TEST(Rainbow, VectorRedirectReturnsConfiguredAddresses) {
  Rig rig;
  rig.write(0x416B, 3);
  rig.write(0x416C, 0x12);
  rig.write(0x416D, 0x34);
  rig.write(0x416E, 0xAB);
  rig.write(0x416F, 0xCD);
  EXPECT_EQ(rig.read(0xFFFA).value_or(0), 0x34) << "NMI 向量低字节";
  EXPECT_EQ(rig.read(0xFFFB).value_or(0), 0x12) << "NMI 向量高字节";
  EXPECT_EQ(rig.read(0xFFFE).value_or(0), 0xCD) << "IRQ 向量低字节";
  EXPECT_EQ(rig.read(0xFFFF).value_or(0), 0xAB) << "IRQ 向量高字节";
  rig.write(0x416B, 0);
  EXPECT_FALSE(rig.read(0xFFFA).has_value()) << "关掉重定向后不驱动总线";
}

TEST(Rainbow, AudioOutputAppearsAt4011WhenEnabled) {
  Rig rig;
  rig.write(0x41A9, 4);
  rig.write(0x41AA, 15);
  rig.write(0x41A0, 0x8F);
  rig.write(0x41A1, 0);
  rig.write(0x41A2, 0x80);
  rig.scheduler.advance(12 * 10);
  const std::optional<std::uint8_t> value = rig.chip->readCpuAddress(0x4011);
  ASSERT_TRUE(value.has_value());
  EXPECT_EQ(*value, 30) << "方波忽略占空比恒输出音量 15，$4011 返回其左移一位";
  EXPECT_FALSE(rig.chip->readCpuAddress(0x4012).has_value()) << "只接管 $4011";
}

TEST(Rainbow, BankingRegistersAppearAsStateValues) {
  Rig rig;
  rig.write(0x4100, 4);
  rig.write(0x4118, 1);
  rig.write(0x4120, 3);
  rig.write(0x4140, 7);
  rig.write(0x4126, 2);
  EXPECT_EQ(rig.stateValue("highMode"), 4U);
  EXPECT_EQ(rig.stateValue("high0"), 1U);
  EXPECT_EQ(rig.stateValue("chrMode"), 3U);
  EXPECT_EQ(rig.stateValue("chr0"), 7U);
  EXPECT_EQ(rig.stateValue("nt0"), 2U);
}

TEST(Rainbow, StateRoundTripRestoresRegisters) {
  Rig saver;
  saver.write(0x4100, 4);
  saver.write(0x4118, 1);
  saver.write(0x4120, 3);
  saver.write(0x4140, 7);
  saver.write(0x4158, 0);
  saver.write(0x4159, 9);
  saver.write(0x415A, 1);
  saver.write(0x416B, 1);
  saver.write(0x416C, 0x12);
  saver.write(0x416D, 0x34);
  hw::StateWriter out;
  saver.chip->saveState(out);

  Rig loader;
  const std::vector<std::uint8_t> data = out.data();
  hw::StateReader in(data);
  loader.chip->loadState(in);
  in.finish();
  const auto saverState = saver.chip->state();
  const auto loaderState = loader.chip->state();
  ASSERT_EQ(saverState.size(), loaderState.size());
  for (std::size_t index = 0; index < saverState.size(); ++index) {
    EXPECT_EQ(loaderState[index].value, saverState[index].value) << "状态项 " << saverState[index].name;
  }
  EXPECT_EQ(loader.read(0xFFFA).value_or(0), 0x34);
}

}  // namespace