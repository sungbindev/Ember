/*
 * ------------------------------------------------------------------------
 * 名称：mmc5-audio-test.cpp
 * 说明：MMC5 扩展音源的测试：PCM 的读模式与写模式、方波发声与长度计数器静音、
 *       $5015 状态、存读档后声音继续。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-31
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <vector>

#include "contracts/hardware/mapper-circuit-catalog.hpp"
#include "contracts/hardware/state-stream.hpp"
#include "logic/hardware/mapper-chips/mmc5-audio/mmc5-audio.hpp"
#include "logic/hardware/scheduler/master-scheduler.hpp"

namespace {

namespace hw = ember::contracts::hardware;
using ember::logic::hardware::MasterScheduler;
using ember::logic::hardware::mapper_chips::Mmc5Audio;

/** 芯片测试台：NTSC 的主时钟与 CPU 分频。 */
struct Rig {
  Rig() : chip(makeOptions(&scheduler)) { chip.reset(); }

  static hw::CircuitOptions makeOptions(hw::Scheduler* clock) {
    hw::CircuitOptions options;
    options.scheduler = clock;
    options.cpuClock = {12};
    options.cpuFrequencyHz = 1789773;
    options.sampleRate = 48000;
    return options;
  }

  void write(unsigned address, std::uint8_t value) { chip.writeRegister(static_cast<std::uint16_t>(address), value); }

  /** 推进 CPU 周期并取一段混音。 */
  std::vector<float> mix(std::int64_t cycles, std::size_t count) {
    scheduler.advance(12 * cycles);
    std::vector<float> buffer(count, 0.0F);
    chip.mixAudio(buffer);
    return buffer;
  }

  /** 电路公开的一项状态值。 */
  [[nodiscard]] unsigned stateValue(const std::string& name) const {
    for (const hw::CircuitStateField& field : chip.state()) {
      if (field.name == name) return field.value;
    }
    ADD_FAILURE() << "没有这个状态名：" << name;
    return 0;
  }

  MasterScheduler scheduler;
  Mmc5Audio chip;
};

TEST(Mmc5Audio, PcmReadModeTakesNonZeroBytesFromProgramReads) {
  Rig rig;
  rig.write(0x5010, 1);
  rig.chip.onCpuRead(0x8000, 0x40);
  EXPECT_EQ(rig.stateValue("pcmOutput"), 0x40U);
  rig.write(0x5011, 0x20);
  EXPECT_EQ(rig.stateValue("pcmOutput"), 0x40U) << "读模式下写 $5011 无效";
  rig.chip.onCpuRead(0xC000, 0x30);
  EXPECT_EQ(rig.stateValue("pcmOutput"), 0x40U) << "只取 $8000-$BFFF 的读";
  rig.chip.onCpuRead(0x8000, 0);
  EXPECT_EQ(rig.stateValue("pcmOutput"), 0x40U) << "读到 0 不改变输出";
}

TEST(Mmc5Audio, PcmWriteModeIgnoresZero) {
  Rig rig;
  rig.write(0x5011, 0x30);
  EXPECT_EQ(rig.stateValue("pcmOutput"), 0x30U);
  rig.write(0x5011, 0);
  EXPECT_EQ(rig.stateValue("pcmOutput"), 0x30U);
  rig.write(0x5010, 1);
  rig.write(0x5011, 0x20);
  EXPECT_EQ(rig.stateValue("pcmOutput"), 0x30U);
}

TEST(Mmc5Audio, EnabledPulseProducesSound) {
  Rig rig;
  rig.write(0x5000, 0xBF);
  rig.write(0x5002, 0x40);
  rig.write(0x5015, 1);
  rig.write(0x5003, 0x08);
  const std::vector<float> samples = rig.mix(80000, 2048);
  bool anyNonZero = false;
  for (const float sample : samples) anyNonZero = anyNonZero || sample != 0.0F;
  EXPECT_TRUE(anyNonZero);
  EXPECT_EQ(rig.chip.readRegister(0x5015).value_or(0), 1U);
}

TEST(Mmc5Audio, LengthCounterSilencesThePulse) {
  Rig rig;
  rig.write(0x5000, 0xBF);
  rig.write(0x5002, 0x40);
  rig.write(0x5015, 1);
  rig.write(0x5003, 0x00);
  EXPECT_EQ(rig.chip.readRegister(0x5015).value_or(0), 1U) << "长度装入 10";
  static_cast<void>(rig.mix(7457 * 12, 64));
  EXPECT_EQ(rig.chip.readRegister(0x5015).value_or(1), 0U) << "长度到 0";
  const std::vector<float> samples = rig.mix(40000, 1024);
  for (std::size_t index = 512; index < samples.size(); ++index) EXPECT_EQ(samples[index], 0.0F) << "长度到 0 后静音";
}

TEST(Mmc5Audio, StateRoundTripContinuesTheSound) {
  Rig saver;
  saver.write(0x5000, 0xBF);
  saver.write(0x5002, 0x40);
  saver.write(0x5015, 1);
  saver.write(0x5003, 0x08);
  saver.write(0x5011, 0x21);
  static_cast<void>(saver.mix(20000, 256));
  hw::StateWriter out;
  saver.chip.saveState(out);

  Rig loader;
  const std::vector<std::uint8_t> data = out.data();
  hw::StateReader in(data);
  loader.chip.loadState(in);
  in.finish();
  const std::vector<float> expected = saver.mix(20000, 512);
  const std::vector<float> actual = loader.mix(20000, 512);
  for (std::size_t index = 0; index < expected.size(); ++index) {
    EXPECT_NEAR(actual[index], expected[index], 1e-5F) << "读档后的声音与继续运行的原芯片一致，采样 " << index;
  }
}

}  // namespace