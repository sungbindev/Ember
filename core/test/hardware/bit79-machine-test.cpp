/*
 * ------------------------------------------------------------------------
 * 名称：bit79-machine-test.cpp
 * 说明：普泽 Bit 79 整机的装配、存储译码、打印接口、卡带切换与真实 ROM 开机测试。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-30
 * 备注：真实 ROM 在 ember-roms/bit79/bit79.rom，不存在时跳过对应用例；
 *       卡带经 iNES 解析与官方 nrom 插件装配，不用替身。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "../hardware/fc-test-support.hpp"
#include "../support/real-rom-support.hpp"
#include "bootstrap/machines/bit79/bit79.hpp"
#include "contracts/hardware/printer-output.hpp"

namespace {

namespace hw = ember::contracts::hardware;
using ember::bootstrap::Bit79Board;
using ember::bootstrap::Bit79Machine;

/**
 * 合成的 ROM：程序区全是 NOP，$C000 是原地跳转，三个向量都指向它；
 * 图案区第一个字节是 $3C，便于认出内置图案 ROM。
 */
std::vector<std::uint8_t> syntheticRom() {
  std::vector<std::uint8_t> rom(Bit79Board::ROM_SIZE, 0xEA);
  rom[0] = 0x4C;  /* JMP $C000 */
  rom[1] = 0x00;
  rom[2] = 0xC0;
  for (std::size_t index = 0x3FFA; index < 0x4000; ++index) rom[index] = (index & 1) == 0 ? 0x00 : 0xC0;
  rom[Bit79Board::PROGRAM_ROM_SIZE] = 0x3C;
  return rom;
}

/** 经真实总线写一个字节（调试写入走总线，不触发断点）。 */
void poke(Bit79Machine& machine, std::uint16_t address, std::uint8_t value) {
  const std::uint8_t bytes[1] = {value};
  machine.debugger()->writeMemory("cpu", address, bytes);
}

/** 数出打印输出的页数。 */
class CountingPrinterOutput final : public hw::PrinterOutput {
 public:
  int pages{0};
  void outputPage(hw::PrintedPage /*page*/) override { ++pages; }
  [[nodiscard]] hw::PrinterModel model() const override { return hw::PrinterModel::NinePin; }
  [[nodiscard]] hw::PrinterPaper paper() const override { return hw::PrinterPaper::Narrow; }
};

/** 在 nametable 里找一段 ASCII（图块号就是字符码）。 */
bool nametableContains(const Bit79Machine& machine, const std::string& text) {
  const auto& bytes = machine.board().nametable();
  return std::search(bytes.begin(), bytes.end(), text.begin(), text.end()) != bytes.end();
}

/** 按下一个键再松开，中间与之后各运行几帧。 */
void tap(Bit79Machine& machine, const char* code) {
  machine.input(hw::KeyInput{code, true});
  for (unsigned frame = 0; frame < 4; ++frame) machine.runFrame();
  machine.input(hw::KeyInput{code, false});
  for (unsigned frame = 0; frame < 4; ++frame) machine.runFrame();
}

/** 装一张真实装配的 nrom 卡带；卡带要先于主机销毁，由调用方持有。 */
std::unique_ptr<ember::contracts::mappers::MapperCartridge> assembleCartridge(const std::vector<std::uint8_t>& file, Bit79Machine& machine) {
  auto registry = std::make_shared<ember::infra::mappers::PluginRegistry>(ember::test::fcRegistryOptions());
  registry->installPackage(ember::test::officialPluginPackage("nrom"));
  const ember::logic::cartridges::InesCartridgeLoader loader(registry);
  return loader.assemble(loader.plan(file), machine.cartridgeIrq(), machine);
}

/** 空转的卡带（复位向量 $8000，原地跳转）。 */
std::vector<std::uint8_t> idleCartridge() {
  ember::test::Assembler main(0x8000);
  main.jmpSelf();
  return ember::test::makeInesFile(main.bytes());
}

TEST(Bit79Machine, RejectsARomOfTheWrongSize) {
  EXPECT_THROW(Bit79Machine(std::vector<std::uint8_t>(1024, 0)), ember::shared::CoreError);
}

TEST(Bit79Machine, UsesPalTimingTwoPadsTheBuiltInKeyboardAndTape) {
  Bit79Machine machine(syntheticRom());
  EXPECT_EQ(machine.fixedRegion(), hw::Region::Pal);
  EXPECT_NEAR(machine.framesPerSecond(), Bit79Machine::MASTER_CLOCK_HZ / (5.0 * 341.0 * 312.0), 0.0001);
  EXPECT_EQ(machine.padPortCount(), 2U);
  EXPECT_TRUE(machine.keyboardIsMachineInput());
  EXPECT_FALSE(machine.hasMouse());
  EXPECT_EQ(machine.floppyDriveCount(), 0U);
  EXPECT_NE(machine.tape(), nullptr);
  EXPECT_EQ(machine.printer(), nullptr);
}

TEST(Bit79Machine, WorkRamIsEightKilobytesWithoutMirroring) {
  Bit79Machine machine(syntheticRom());
  machine.powerOn();
  poke(machine, 0x1FFF, 0x5A);
  poke(machine, 0x0FFF, 0xA5);
  EXPECT_EQ(machine.peekCpuBus(0x1FFF), 0x5A);
  EXPECT_EQ(machine.peekCpuBus(0x0FFF), 0xA5) << "8K RAM 不镜像";
  EXPECT_EQ(machine.ram().size(), 8U * 1024U);
}

TEST(Bit79Machine, InternalRomAndPatternRomRespondAfterPowerOn) {
  const std::vector<std::uint8_t> rom = syntheticRom();
  Bit79Machine machine(syntheticRom());
  machine.powerOn();
  EXPECT_EQ(machine.peekCpuBus(0xC000), 0x4C);
  EXPECT_EQ(machine.peekCpuBus(0xFFFF), rom[0x3FFF]);
  EXPECT_EQ(machine.peekPpuBus(0x0000), 0x3C);
  EXPECT_EQ(machine.peekPpuBus(0x1000), 0x3C) << "4K 图案 ROM 在 8K 空间里镜像一次";
  EXPECT_FALSE(machine.board().cartridgeMode());
}

TEST(Bit79Machine, BankLatchSwitchesTheUpperRomAndPatternsToTheCartridge) {
  ember::test::Assembler main(0x8000);
  main.ldaImm(0xA9).jmpSelf();
  Bit79Machine machine(syntheticRom());
  const auto cartridge = assembleCartridge(ember::test::makeNromFile(main), machine);
  machine.cartridgeSlot().insert(*cartridge);
  machine.powerOn();
  EXPECT_EQ(machine.peekCpuBus(0xC000), 0x4C) << "复位后 $C000 是内置 ROM";
  EXPECT_EQ(machine.peekCpuBus(0x8000), 0xA9) << "$8000 始终属于卡带";
  poke(machine, 0x3800, 0x02);
  EXPECT_TRUE(machine.board().cartridgeMode());
  EXPECT_FALSE(machine.keyboardIsMachineInput()) << "卡带模式键盘可以当手柄用";
  EXPECT_EQ(machine.peekCpuBus(0xC000), 0xA9);
  EXPECT_EQ(machine.peekPpuBus(0x0000), 0x00) << "卡带模式图案区是卡带的 CHR RAM";
  poke(machine, 0x3800, 0x00);
  EXPECT_FALSE(machine.board().cartridgeMode());
  EXPECT_EQ(machine.peekCpuBus(0xC000), 0x4C);
  EXPECT_EQ(machine.peekPpuBus(0x0000), 0x3C);
  EXPECT_EQ(machine.peekCpuBus(0x3800), 0x00) << "$3800 读回锁存器";
}

TEST(Bit79Machine, NametablesUseTwoPagesWithoutACartridge) {
  Bit79Machine machine(syntheticRom());
  machine.powerOn();
  const std::uint8_t first[1] = {0x11};
  const std::uint8_t second[1] = {0x22};
  machine.debugger()->writeMemory("ppu", 0x2000, first);
  machine.debugger()->writeMemory("ppu", 0x2800, second);
  EXPECT_EQ(machine.peekPpuBus(0x2000), 0x11);
  EXPECT_EQ(machine.peekPpuBus(0x2800), 0x22);
  EXPECT_EQ(machine.peekPpuBus(0x2400), 0x11);
  EXPECT_EQ(machine.peekPpuBus(0x2C00), 0x22);
}

TEST(Bit79Machine, PrinterReceivesBytesOnTheStrobeFallingEdge) {
  CountingPrinterOutput output;
  Bit79Machine machine(syntheticRom(), nullptr, &output);
  machine.powerOn();
  poke(machine, 0x3000, 0x41);
  poke(machine, 0x3C00, 0x03);
  EXPECT_FALSE(machine.board().printerBusy());
  poke(machine, 0x3C00, 0x02);
  EXPECT_TRUE(machine.board().printerBusy()) << "选通后打印机忙一小段时间";
  machine.run(Bit79Machine::CPU_TICKS_PER_CYCLE * (Bit79Board::PRINTER_BUSY_CYCLES + 8));
  EXPECT_FALSE(machine.board().printerBusy());
  machine.printer()->flushPage();
  EXPECT_EQ(output.pages, 1);
  machine.setPortDevice(hw::PORT_PARALLEL, hw::DEVICE_NONE);
  poke(machine, 0x3000, 0x42);
  poke(machine, 0x3C00, 0x03);
  poke(machine, 0x3C00, 0x02);
  EXPECT_FALSE(machine.board().printerBusy()) << "没接打印机就没有忙期";
}

TEST(Bit79Machine, SaveAndLoadRoundTripRestoresTheWholeMachine) {
  Bit79Machine machine(syntheticRom());
  machine.powerOn();
  for (unsigned frame = 0; frame < 30; ++frame) machine.runFrame();
  machine.input(hw::KeyInput{"KeyA", true});
  const std::vector<std::uint8_t> saved = machine.saveState();
  for (unsigned frame = 0; frame < 20; ++frame) machine.runFrame();
  machine.input(hw::KeyInput{"KeyA", false});
  machine.loadState(saved);
  EXPECT_EQ(machine.saveState(), saved);
}

TEST(Bit79Machine, RealRomPowersOnToTheBootMenu) {
  std::vector<std::uint8_t> rom = ember::test::readMachineRom("bit79.rom");
  if (rom.size() != Bit79Board::ROM_SIZE) GTEST_SKIP() << "没有找到 ember-roms/bit79/bit79.rom";
  Bit79Machine machine(std::move(rom));
  machine.powerOn();
  for (unsigned frame = 0; frame < 300; ++frame) machine.runFrame();
  const hw::FrameBuffer picture = machine.frame();
  ASSERT_EQ(picture.width, 256U);
  ASSERT_EQ(picture.height, 240U);
  const auto lit = std::count_if(picture.pixels.begin(), picture.pixels.end(), [](std::uint32_t pixel) { return (pixel & 0xFFFFFFU) != 0; });
  EXPECT_GT(lit, 500) << "开机后显示引导菜单";
  EXPECT_TRUE(nametableContains(machine, "BASIC"));
  EXPECT_TRUE(nametableContains(machine, "CARTRIDGE"));
  EXPECT_FALSE(machine.board().cartridgeMode());
}

TEST(Bit79Machine, RealRomPressingOneEntersBasicAndEchoesTypedLetters) {
  std::vector<std::uint8_t> rom = ember::test::readMachineRom("bit79.rom");
  if (rom.size() != Bit79Board::ROM_SIZE) GTEST_SKIP() << "没有找到 ember-roms/bit79/bit79.rom";
  Bit79Machine machine(std::move(rom));
  machine.powerOn();
  for (unsigned frame = 0; frame < 300; ++frame) machine.runFrame();
  tap(machine, "Digit1");
  for (unsigned frame = 0; frame < 300; ++frame) machine.runFrame();
  EXPECT_FALSE(nametableContains(machine, "CARTRIDGE")) << "进 BASIC 后菜单清掉";
  EXPECT_FALSE(machine.board().cartridgeMode());
  EXPECT_TRUE(machine.keyboardIsMachineInput());
  tap(machine, "KeyA");
  for (unsigned frame = 0; frame < 30; ++frame) machine.runFrame();
  EXPECT_TRUE(nametableContains(machine, "A")) << "敲的字母回显在屏幕上";
}

TEST(Bit79Machine, RealRomPressingTwoBootsTheCartridgeThroughItsResetVector) {
  std::vector<std::uint8_t> rom = ember::test::readMachineRom("bit79.rom");
  if (rom.size() != Bit79Board::ROM_SIZE) GTEST_SKIP() << "没有找到 ember-roms/bit79/bit79.rom";
  Bit79Machine machine(std::move(rom));
  const auto cartridge = assembleCartridge(idleCartridge(), machine);
  machine.cartridgeSlot().insert(*cartridge);
  machine.powerOn();
  for (unsigned frame = 0; frame < 300; ++frame) machine.runFrame();
  tap(machine, "Digit2");
  for (unsigned frame = 0; frame < 60; ++frame) machine.runFrame();
  EXPECT_TRUE(machine.board().cartridgeMode());
  EXPECT_EQ(machine.cpuRegisters().pc, 0x8000) << "经卡带自己的复位向量启动";
  EXPECT_FALSE(machine.keyboardIsMachineInput());
}

TEST(Bit79Machine, RealRomCartridgeWithTheSignatureBootsDirectly) {
  std::vector<std::uint8_t> rom = ember::test::readMachineRom("bit79.rom");
  if (rom.size() != Bit79Board::ROM_SIZE) GTEST_SKIP() << "没有找到 ember-roms/bit79/bit79.rom";
  Bit79Machine machine(std::move(rom));
  /* $8000/$8001 是 $AA/$55 签名，$8002 原地跳转。 */
  const std::vector<std::uint8_t> program{0xAA, 0x55, 0x4C, 0x02, 0x80};
  const auto cartridge = assembleCartridge(ember::test::makeInesFile(program), machine);
  machine.cartridgeSlot().insert(*cartridge);
  machine.powerOn();
  /* NMI 每帧都会打断原地跳转，逐帧等到 PC 停在签名后的入口上。 */
  bool reached = false;
  for (unsigned frame = 0; frame < 300 && !reached; ++frame) {
    machine.runFrame();
    reached = machine.cpuRegisters().pc == 0x8002;
  }
  EXPECT_TRUE(reached);
}

}  /* namespace */
