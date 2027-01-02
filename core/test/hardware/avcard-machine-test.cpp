/*
 * ------------------------------------------------------------------------
 * 名称：avcard-machine-test.cpp
 * 说明：声像卡整机（普里奇 / 奇老师）的装配测试：ROM 大小校验、NTSC 时序与外设、
 *       上电与软复位对 RAM 和逻辑状态的处理、存读档往返与卡种校验、调试存储空间。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-31
 * 备注：用合成 ROM（复位向量指向 $E000/$C000 的原地跳转）；真实 ROM 的开机与磁带用例在 core/test/runtime/plq-test.cpp、qls-test.cpp。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <cstdint>
#include <span>
#include <vector>

#include "bootstrap/machines/avcard/avcard.hpp"
#include "contracts/hardware/hardware-error.hpp"
#include "shared/errors/core-error.hpp"

namespace {

namespace hw = ember::contracts::hardware;
using ember::bootstrap::AvcardBoard;
using ember::bootstrap::AvcardMachine;
using ember::bootstrap::AvcardVariant;

/** 合成的 ROM：全是 NOP，程序窗口起点是原地跳转，三个向量都指向它。 */
std::vector<std::uint8_t> syntheticRom(AvcardVariant variant) {
  const bool plq = variant == AvcardVariant::Plq;
  std::vector<std::uint8_t> rom(plq ? AvcardBoard::PLQ_ROM_SIZE : AvcardBoard::QLS_ROM_SIZE, 0xEA);
  const std::size_t start = plq ? 0x2000 : 0x4000;  /* $E000 / $C000 在 PRG 里的偏移 */
  const std::uint8_t high = plq ? 0xE0 : 0xC0;
  rom[start] = 0x4C;  /* JMP $E000 / $C000 */
  rom[start + 1] = 0x00;
  rom[start + 2] = high;
  for (std::size_t index = rom.size() - 6; index < rom.size(); ++index) rom[index] = (index & 1) == 0 ? 0x00 : high;
  return rom;
}

/** 经调试接口无副作用地读 CPU 总线一个字节。 */
std::uint8_t peek(AvcardMachine& machine, std::uint16_t address) {
  std::uint8_t bytes[1] = {};
  machine.debugger()->readMemory("cpu", address, bytes);
  return bytes[0];
}

/** 经真实总线写一个字节（调试写入走总线，不触发断点）。 */
void poke(AvcardMachine& machine, std::uint16_t address, std::uint8_t value) {
  const std::uint8_t bytes[1] = {value};
  machine.debugger()->writeMemory("cpu", address, bytes);
}

TEST(AvcardMachine, RejectsARomOfTheWrongSize) {
  EXPECT_THROW(AvcardMachine(AvcardVariant::Plq, std::vector<std::uint8_t>(32768, 0)), ember::shared::CoreError);
  EXPECT_THROW(AvcardMachine(AvcardVariant::Qls, std::vector<std::uint8_t>(16384, 0)), ember::shared::CoreError);
}

TEST(AvcardMachine, UsesNtscTimingTwoPadsAndTapeWithoutKeyboardOrDrives) {
  AvcardMachine machine(AvcardVariant::Plq, syntheticRom(AvcardVariant::Plq));
  EXPECT_EQ(machine.fixedRegion(), hw::Region::Ntsc);
  EXPECT_NEAR(machine.framesPerSecond(), AvcardMachine::MASTER_CLOCK_HZ / (4.0 * (341.0 * 262.0 - 0.5)), 0.0001);
  EXPECT_EQ(machine.padPortCount(), 2U);
  EXPECT_FALSE(machine.keyboardIsMachineInput());
  EXPECT_FALSE(machine.hasMouse());
  EXPECT_EQ(machine.floppyDriveCount(), 0U);
  EXPECT_NE(machine.tape(), nullptr);
  EXPECT_EQ(machine.printer(), nullptr);
  EXPECT_TRUE(machine.supportsState());
  EXPECT_TRUE(machine.cartridgeSlot().occupied()) << "内置声像卡一直插在卡槽里";
}

TEST(AvcardMachine, PowerOnClearsTheCardRamAndSoftResetKeepsItWhileTheLogicResets) {
  AvcardMachine machine(AvcardVariant::Plq, syntheticRom(AvcardVariant::Plq));
  machine.powerOn();
  EXPECT_EQ(peek(machine, 0xE000), 0x4C);
  poke(machine, 0xC123, 0x5A);
  poke(machine, 0x8000, 0x0A);  /* PAL 锁存：低 4 位直接锁存 */
  EXPECT_EQ(peek(machine, 0xA000), 0xFA);
  machine.softReset();
  EXPECT_EQ(peek(machine, 0xC123), 0x5A) << "软复位保留卡上 RAM";
  EXPECT_EQ(peek(machine, 0xA000), 0xFF) << "软复位把 PAL 锁存回初始值";
  machine.powerOn();
  EXPECT_EQ(peek(machine, 0xC123), 0x00) << "上电清卡上 RAM";
}

TEST(AvcardMachine, SaveLoadRoundTripRestoresTheCardAndWorkRam) {
  AvcardMachine machine(AvcardVariant::Plq, syntheticRom(AvcardVariant::Plq));
  machine.powerOn();
  for (unsigned frame = 0; frame < 4; ++frame) machine.runFrame();
  poke(machine, 0xC100, 0x3C);
  poke(machine, 0x0100, 0x77);
  poke(machine, 0x8000, 0x05);
  const std::vector<std::uint8_t> saved = machine.saveState();
  poke(machine, 0xC100, 0x00);
  poke(machine, 0x0100, 0x00);
  machine.powerOn();
  machine.loadState(saved);
  EXPECT_TRUE(machine.isPoweredOn());
  EXPECT_EQ(peek(machine, 0xC100), 0x3C);
  EXPECT_EQ(peek(machine, 0x0100), 0x77);
  EXPECT_EQ(peek(machine, 0xA000), 0xF5);
}

TEST(AvcardMachine, LoadingTheOtherCardsStateIsRejected) {
  AvcardMachine plq(AvcardVariant::Plq, syntheticRom(AvcardVariant::Plq));
  plq.powerOn();
  const std::vector<std::uint8_t> saved = plq.saveState();
  AvcardMachine qls(AvcardVariant::Qls, syntheticRom(AvcardVariant::Qls));
  qls.powerOn();
  EXPECT_THROW(qls.loadState(saved), ember::shared::CoreError);
}

TEST(AvcardMachine, DebugSpacesExposeTheCardRamChrRamAndReadOnlyRom) {
  AvcardMachine machine(AvcardVariant::Qls, syntheticRom(AvcardVariant::Qls));
  machine.powerOn();
  auto* debug = machine.debugger();
  const std::uint8_t write[1] = {0x66};
  debug->writeMemory("card.ram", 0x0000, write);
  EXPECT_EQ(peek(machine, 0x8000), 0x66);
  EXPECT_EQ(peek(machine, 0x8400), 0x66) << "1K RAM 镜像";
  debug->writeMemory("card.chr", 0x0010, write);
  std::uint8_t read[1] = {};
  debug->readMemory("card.chr", 0x0010, read);
  EXPECT_EQ(read[0], 0x66);
  debug->readMemory("card.rom", 0x4000, read);
  EXPECT_EQ(read[0], 0x4C);
  EXPECT_THROW(debug->writeMemory("card.rom", 0x4000, write), ember::shared::CoreError);
}

}  // namespace