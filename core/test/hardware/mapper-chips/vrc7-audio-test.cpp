/*
 * ------------------------------------------------------------------------
 * 名称：vrc7-audio-test.cpp
 * 说明：VRC7 扩展音源的测试：按键后产出采样、静音期间写入被忽略且输出电平冻结、
 *       存读档后声音继续、复位清空寄存器并静音。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-30
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <vector>

#include "contracts/hardware/mapper-circuit-catalog.hpp"
#include "contracts/hardware/state-stream.hpp"
#include "logic/hardware/mapper-chips/vrc7-audio/vrc7-audio.hpp"
#include "logic/hardware/scheduler/master-scheduler.hpp"

namespace {

namespace hw = ember::contracts::hardware;
using ember::logic::hardware::MasterScheduler;
using ember::logic::hardware::mapper_chips::Vrc7Audio;

/** 芯片测试台：NTSC 的主时钟与 CPU 分频。 */
struct Rig {
  Rig() : chip(makeOptions(&scheduler)) {}

  static hw::CircuitOptions makeOptions(hw::Scheduler* clock) {
    hw::CircuitOptions options;
    options.scheduler = clock;
    options.cpuClock = {12};
    options.cpuFrequencyHz = 1789773;
    options.sampleRate = 48000;
    return options;
  }

  /** 写一个音源寄存器：$9010 选号、$9030 写数据。 */
  void write(unsigned reg, std::uint8_t value) {
    chip.writeRegister(0x9010, static_cast<std::uint8_t>(reg));
    chip.writeRegister(0x9030, value);
  }

  /** 声道 0 选乐器 1（小提琴）并按键。 */
  void keyOn() {
    write(0x30, 0x11);
    write(0x10, 0x80);
    write(0x20, 0x34);
  }

  /** 推进 CPU 周期并取一段混音。 */
  std::vector<float> mix(std::int64_t cycles, std::size_t count) {
    scheduler.advance(12 * cycles);
    std::vector<float> buffer(count, 0.0F);
    chip.mixAudio(buffer);
    return buffer;
  }

  /** 电路公开的一项状态值。 */
  unsigned stateValue(const std::string& name) const {
    for (const hw::CircuitStateField& field : chip.state()) {
      if (field.name == name) return field.value;
    }
    ADD_FAILURE() << "没有这个状态名：" << name;
    return 0;
  }

  MasterScheduler scheduler;
  Vrc7Audio chip;
};

TEST(Vrc7Audio, KeyedOnChannelProducesSound) {
  Rig rig;
  rig.keyOn();
  const std::vector<float> samples = rig.mix(80000, 2048);
  bool anyNonZero = false;
  for (const float sample : samples) anyNonZero = anyNonZero || sample != 0.0F;
  EXPECT_TRUE(anyNonZero) << "按键后应当产出非零的采样";
}

TEST(Vrc7Audio, MuteIgnoresRegisterWritesAndFreezesTheOutputLevel) {
  Rig rig;
  rig.keyOn();
  static_cast<void>(rig.mix(20000, 256));
  rig.chip.writeRegister(0xE000, 0x40);
  EXPECT_EQ(rig.stateValue("muted"), 1U);
  rig.write(0x30, 0x22);
  EXPECT_EQ(rig.stateValue("currentReg"), 0x20U) << "静音期间 $9010 的写入被忽略";
  const std::vector<float> frozen = rig.mix(40000, 1024);
  for (std::size_t index = 512; index < frozen.size(); ++index) {
    EXPECT_NEAR(frozen[index], frozen[512], 1e-6F) << "静音期间输出电平冻结，采样是常数";
  }
  rig.chip.writeRegister(0xE000, 0x00);
  EXPECT_EQ(rig.stateValue("muted"), 0U);
  rig.keyOn();
  const std::vector<float> resumed = rig.mix(40000, 1024);
  bool changed = false;
  for (std::size_t index = 1; index < resumed.size(); ++index) changed = changed || resumed[index] != resumed[0];
  EXPECT_TRUE(changed) << "解除静音后声音继续变化";
}

TEST(Vrc7Audio, StateRoundTripContinuesTheSound) {
  Rig saver;
  saver.keyOn();
  static_cast<void>(saver.mix(20000, 256));
  hw::StateWriter out;
  saver.chip.saveState(out);

  Rig loader;
  const std::vector<std::uint8_t> data = out.data();
  hw::StateReader in(data);
  loader.chip.loadState(in);
  in.finish();
  EXPECT_EQ(loader.stateValue("currentReg"), saver.stateValue("currentReg"));
  EXPECT_EQ(loader.stateValue("muted"), saver.stateValue("muted"));
  EXPECT_EQ(loader.stateValue("output"), saver.stateValue("output"));

  const std::vector<float> expected = saver.mix(20000, 512);
  const std::vector<float> actual = loader.mix(20000, 512);
  for (std::size_t index = 0; index < expected.size(); ++index) {
    EXPECT_NEAR(actual[index], expected[index], 1e-5F) << "读档后的声音与继续运行的原芯片一致，采样 " << index;
  }
}

TEST(Vrc7Audio, ResetClearsRegistersAndSilencesTheChip) {
  Rig rig;
  rig.keyOn();
  rig.chip.writeRegister(0xE000, 0x40);
  static_cast<void>(rig.mix(20000, 256));
  rig.chip.reset();
  EXPECT_EQ(rig.stateValue("currentReg"), 0U);
  EXPECT_EQ(rig.stateValue("muted"), 0U);
  EXPECT_EQ(rig.stateValue("output"), 0U);
  const std::vector<float> samples = rig.mix(40000, 1024);
  for (const float sample : samples) EXPECT_EQ(sample, 0.0F) << "复位后没有按键，输出静音";
}

}  // namespace