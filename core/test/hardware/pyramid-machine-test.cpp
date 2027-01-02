/*
 * ------------------------------------------------------------------------
 * 名称：pyramid-machine-test.cpp
 * 说明：主机型号 pec586 的精灵取色：汉字模式下精灵颜色整体后移 2 项；关闭汉字模式时照常取色；
 *       金字塔的制式：Dendy 时序（50 Hz，vblank 从第 291 行起）。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-21
 * 备注：ROM 全部是 NOP，复位后 CPU 在里面空转；颜色不写死，用同一台机器关闭渲染时输出的背景色取得。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "bootstrap/machines/pyramid/pyramid.hpp"

namespace {

namespace hw = ember::contracts::hardware;
using ember::bootstrap::PyramidBoard;
using ember::bootstrap::PyramidMachine;

constexpr std::uint8_t NOP = 0xEA;
/** 精灵 0 的位置：屏幕第 10 行的下一行开始显示，左边第 40 列。 */
constexpr std::uint8_t SPRITE_Y = 10;
constexpr std::uint8_t SPRITE_X = 40;
constexpr std::uint32_t SHOWN_ROW = SPRITE_Y + 1U;
constexpr std::uint32_t SHOWN_COLUMN = SPRITE_X;
constexpr std::uint8_t SHOW_SPRITES = 0x14;
constexpr std::uint8_t TEXT_MODE = 0x80;
constexpr std::uint16_t REGISTER_ZERO = 0x5000;

void pokeByte(PyramidMachine& machine, std::string_view space, std::uint32_t address, std::uint8_t value) {
  const std::array<std::uint8_t, 1> bytes{value};
  machine.debugger()->writeMemory(space, address, bytes);
}

/** 画面 (x, y) 的像素。 */
std::uint32_t pixelAt(const hw::FrameBuffer& frame, std::uint32_t x, std::uint32_t y) { return frame.pixels[static_cast<std::size_t>(y) * frame.width + x]; }

/** 运行两帧，让最新的设置出现在已完成的画面里。 */
void runTwoFrames(PyramidMachine& machine) {
  machine.runFrame();
  machine.runFrame();
}

/** 关闭渲染、把背景色设成 entry 后的画面左上角颜色，作为这个颜色号的参照。 */
std::uint32_t backdropColor(PyramidMachine& machine, std::uint8_t entry) {
  pokeByte(machine, "ppu", 0x3F00, entry);
  pokeByte(machine, "cpu", 0x2001, 0x00);
  runTwoFrames(machine);
  return pixelAt(machine.frame(), 0, 0);
}

/** 上电后的 pec586：字符 RAM 的 1 号图块是实心的颜色 1，精灵 0 用它，调色板 0 的颜色 1 是 $3F11，颜色 3 是 $3F13。 */
struct SpriteRig {
  SpriteRig() : machine(PyramidBoard::Model::Pec586, std::vector<std::uint8_t>(PyramidBoard::ROM_SIZE, NOP)) {
    machine.powerOn();
    constexpr std::uint32_t TILE_ONE = 16;
    for (std::uint32_t plane0 = 0; plane0 < 8; ++plane0) pokeByte(machine, "board.characterRam", TILE_ONE + plane0, 0xFF);
    const std::array<std::uint8_t, 4> sprite{SPRITE_Y, 1, 0, SPRITE_X};
    machine.debugger()->writeMemory("chip.oam", 0, sprite);
    pokeByte(machine, "ppu", 0x3F00, 0x0F);
    pokeByte(machine, "ppu", 0x3F11, 0x16);
    pokeByte(machine, "ppu", 0x3F13, 0x12);
  }

  PyramidMachine machine;
};

TEST(PyramidMachine, SpriteColorOneIsTheFirstEntryOfSpritePaletteZeroWhenTextModeIsOff) {
  SpriteRig rig;
  const std::uint32_t red = backdropColor(rig.machine, 0x16);
  const std::uint32_t blue = backdropColor(rig.machine, 0x12);
  ASSERT_NE(red, blue);
  pokeByte(rig.machine, "ppu", 0x3F00, 0x0F);
  pokeByte(rig.machine, "cpu", 0x2001, SHOW_SPRITES);
  runTwoFrames(rig.machine);
  EXPECT_FALSE(rig.machine.board().textMode());
  EXPECT_EQ(pixelAt(rig.machine.frame(), SHOWN_COLUMN, SHOWN_ROW), red);
}

TEST(PyramidMachine, TextModeMovesTheSpriteColorsByTwoEntries) {
  SpriteRig rig;
  const std::uint32_t red = backdropColor(rig.machine, 0x16);
  const std::uint32_t blue = backdropColor(rig.machine, 0x12);
  pokeByte(rig.machine, "ppu", 0x3F00, 0x0F);
  pokeByte(rig.machine, "cpu", 0x2001, SHOW_SPRITES);
  pokeByte(rig.machine, "cpu", REGISTER_ZERO, TEXT_MODE);
  runTwoFrames(rig.machine);
  ASSERT_TRUE(rig.machine.board().textMode());
  EXPECT_EQ(pixelAt(rig.machine.frame(), SHOWN_COLUMN, SHOWN_ROW), blue) << "颜色 1 取调色板第 2 + 1 项，即 $3F13";
  EXPECT_NE(pixelAt(rig.machine.frame(), SHOWN_COLUMN, SHOWN_ROW), red);
}

/** 单步到 PPU 走到指定行。 */
void stepToLine(PyramidMachine& machine, int line) {
  for (int guard = 0; guard < 400000 && machine.ppu().scanline() != line; ++guard) machine.debugger()->step(hw::StepUnit::Instruction, 1);
}

TEST(PyramidMachine, VblankStartsAtLine291LikeADendyConsole) {
  PyramidMachine machine(PyramidBoard::Model::Pec9588, std::vector<std::uint8_t>(PyramidBoard::ROM_SIZE, NOP));
  machine.powerOn();
  stepToLine(machine, 250);
  ASSERT_EQ(machine.ppu().scanline(), 250);
  EXPECT_FALSE(machine.ppu().vblankFlag()) << "第 241 行之后还没有进入垂直消隐";
  stepToLine(machine, 292);
  ASSERT_EQ(machine.ppu().scanline(), 292);
  EXPECT_TRUE(machine.ppu().vblankFlag());
}

TEST(PyramidMachine, TheFrameRateIsFiftyHertzAndTheRegionIsDendyForAllModels) {
  for (const auto model : {PyramidBoard::Model::Pec9588, PyramidBoard::Model::Pec586, PyramidBoard::Model::Pec686f}) {
    PyramidMachine machine(model, std::vector<std::uint8_t>(PyramidBoard::ROM_SIZE, NOP));
    EXPECT_NEAR(machine.framesPerSecond(), 50.007, 0.001);
    EXPECT_EQ(machine.fixedRegion(), hw::Region::Dendy);
  }
}

TEST(PyramidMachine, PollingTheVblankFlagInATightLoopMakesProgress) {
  PyramidMachine machine(PyramidBoard::Model::Pec686f, std::vector<std::uint8_t>(PyramidBoard::ROM_SIZE, NOP));
  machine.powerOn();
  /* $0300：LDA $2002（4 周期）；BPL $0300（3 周期）；跳出后 JMP 自己。
     686F 的程序用这样的 7 周期循环等 vblank，压制竞争会让它一直等不到。 */
  pokeByte(machine, "cpu", 0x0300, 0xAD);
  pokeByte(machine, "cpu", 0x0301, 0x02);
  pokeByte(machine, "cpu", 0x0302, 0x20);
  pokeByte(machine, "cpu", 0x0303, 0x10);
  pokeByte(machine, "cpu", 0x0304, 0xFB);
  pokeByte(machine, "cpu", 0x0305, 0x4C);
  pokeByte(machine, "cpu", 0x0306, 0x05);
  pokeByte(machine, "cpu", 0x0307, 0x03);
  const std::array<hw::StateField, 1> fields{hw::StateField{"pc", 0x0300, ""}};
  machine.debugger()->writeState("cpu", fields);
  machine.runFrame();
  machine.runFrame();
  EXPECT_EQ(machine.cpuRegisters().pc, 0x0305) << "两帧内应当等到 vblank 跳出循环";
}

TEST(PyramidMachine, TheDiskByteTakesSixtyFourCpuCyclesLikeTheRwtsWriteLoop) {
  EXPECT_EQ(PyramidMachine::DISK_BIT_TICKS * 8.0, 64.0 * static_cast<double>(PyramidMachine::CPU_TICKS_PER_CYCLE));
}

/** 在内部 RAM 的 $0300 放 LXA #$FF（A 先设成 0），单步一条，返回执行后的 A 与 X。 */
std::pair<std::uint8_t, std::uint8_t> runLxa(PyramidBoard::Model model) {
  PyramidMachine machine(model, std::vector<std::uint8_t>(PyramidBoard::ROM_SIZE, NOP));
  machine.powerOn();
  pokeByte(machine, "cpu", 0x0300, 0xAB);
  pokeByte(machine, "cpu", 0x0301, 0xFF);
  const std::array<hw::StateField, 2> fields{hw::StateField{"pc", 0x0300, ""}, hw::StateField{"a", 0x00, ""}};
  machine.debugger()->writeState("cpu", fields);
  machine.debugger()->step(hw::StepUnit::Instruction, 1);
  const hw::CpuRegisters registers = machine.cpuRegisters();
  return {registers.a, registers.x};
}

TEST(PyramidMachine, LxaImmediateUsesTheConstantOfThePec9388sCpuAndTheImmediateValueElsewhere) {
  EXPECT_EQ(runLxa(PyramidBoard::Model::Pec9388), (std::pair<std::uint8_t, std::uint8_t>{0xEE, 0xEE}));
  EXPECT_EQ(runLxa(PyramidBoard::Model::Pec586), (std::pair<std::uint8_t, std::uint8_t>{0xFF, 0xFF}));
  EXPECT_EQ(runLxa(PyramidBoard::Model::Pec9588), (std::pair<std::uint8_t, std::uint8_t>{0xFF, 0xFF}));
}

TEST(PyramidMachine, TheSlotCardsAreDebugSpacesAndOnlyThePec9388AndPec9588HaveThem) {
  hw::SlotCardConfig cards;
  hw::SlotCard card;
  card.slot = 3;
  card.card = std::string(hw::CARD_ROM);
  card.file = "c.rom";
  card.rom.assign(40000, 0x5A);
  cards.cards.push_back(card);
  PyramidMachine machine(PyramidBoard::Model::Pec9388, std::vector<std::uint8_t>(PyramidBoard::ROM_SIZE, NOP), nullptr, nullptr, nullptr, nullptr, cards);
  machine.powerOn();
  bool found = false;
  for (const hw::MemorySpace& space : machine.debugger()->memorySpaces()) {
    EXPECT_NE(space.id, "board.slot2") << "槽 2 是空的";
    if (space.id == "board.slot3") {
      found = true;
      EXPECT_EQ(space.size, 2 * PyramidBoard::CARD_BANK_SIZE) << "40000 字节补 $FF 到 64K";
      EXPECT_FALSE(space.writable);
    }
  }
  EXPECT_TRUE(found);
  std::array<std::uint8_t, 2> bytes{};
  machine.debugger()->readMemory("board.slot3", 39999, bytes);
  EXPECT_EQ(bytes[0], 0x5A);
  EXPECT_EQ(bytes[1], 0xFF);
  PyramidMachine plain(PyramidBoard::Model::Pec586, std::vector<std::uint8_t>(PyramidBoard::ROM_SIZE, NOP), nullptr, nullptr, nullptr, nullptr, cards);
  for (const hw::MemorySpace& space : plain.debugger()->memorySpaces()) EXPECT_NE(space.id, "board.slot3");
  const std::vector<hw::SlotCard> reported = machine.slotCards();
  ASSERT_EQ(reported.size(), 1U) << "slotCards 报告插着的卡";
  EXPECT_EQ(reported[0].slot, 3U);
  EXPECT_EQ(reported[0].card, hw::CARD_ROM);
  EXPECT_EQ(reported[0].file, "c.rom");
  EXPECT_TRUE(reported[0].rom.empty()) << "只带文件名，不带内容";
  EXPECT_TRUE(plain.slotCards().empty()) << "PEC-586 没有扩展槽";
}

TEST(PyramidMachine, Pec686fCpuResolutionDistinguishesTheBootImageFromTheProgramRom) {
  std::vector<std::uint8_t> rom(PyramidBoard::ROM_SIZE);
  for (std::size_t index = 0; index < rom.size(); ++index) rom[index] = static_cast<std::uint8_t>(index / PyramidBoard::PAGE_SIZE);
  PyramidMachine machine(PyramidBoard::Model::Pec686f, std::move(rom));
  hw::MachineDebugger* debugger = machine.debugger();
  ASSERT_NE(debugger, nullptr);
  EXPECT_EQ(machine.floppyDriveCount(), 0U);
  EXPECT_TRUE(machine.slotCards().empty());

  hw::AddressTarget target = debugger->resolve("cpu", 0x8000);
  EXPECT_EQ(target.kind, "rom");
  EXPECT_EQ(target.region, "board.bootImage");
  EXPECT_EQ(target.offset, 0U);

  machine.board().cpuSide().write(0x5000, 0x53);
  target = debugger->resolve("cpu", 0x8123);
  EXPECT_EQ(target.kind, "rom");
  EXPECT_EQ(target.region, "board.rom");
  EXPECT_EQ(target.offset, 12 * PyramidBoard::PAGE_SIZE + 0x123);
}

}  // namespace
