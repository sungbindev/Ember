/*
 * ------------------------------------------------------------------------
 * 名称：bt686-board-test.cpp
 * 说明：八通 BT-686 主板的测试：锁存器、$4500 页号、$8000-$FFFF 的来源（内置 ROM、槽 2、槽 3、卡带口、内置系统）、
 *       ROM 卡与 128K 内存卡、分带与镜像、打印字节的移位、存档里的卡与读档换卡。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：测试用的 ROM 每个 32K 页的所有字节都等于页号（内置 ROM 0 到 15，内置系统 $80 到 $8F），
 *       所以读到的值就是窗口当前指向的页号。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "bootstrap/machines/bt686/bt686.hpp"
#include "contracts/hardware/hardware-error.hpp"
#include "contracts/hardware/slot-cards.hpp"
#include "shared/errors/core-error.hpp"

namespace {

namespace hw = ember::contracts::hardware;
using ember::bootstrap::Bt686Board;
using ember::bootstrap::Bt686Machine;

/** 每个 32K 页的字节都等于 base + 页号的 pages 页 ROM。 */
std::vector<std::uint8_t> pagedRom(std::size_t pages, std::uint8_t base) {
  std::vector<std::uint8_t> rom(pages * Bt686Board::PAGE_SIZE);
  for (std::size_t index = 0; index < rom.size(); ++index) rom[index] = static_cast<std::uint8_t>(base + index / Bt686Board::PAGE_SIZE);
  return rom;
}

hw::SlotCard romCard(unsigned slot, const std::string& file, std::size_t pages, std::uint8_t base) {
  hw::SlotCard card;
  card.slot = slot;
  card.card = std::string(hw::CARD_ROM);
  card.file = file;
  card.rom = pagedRom(pages, base);
  return card;
}

hw::SlotCard memoryCard(unsigned slot) {
  hw::SlotCard card;
  card.slot = slot;
  card.card = std::string(hw::CARD_MEMORY128);
  return card;
}

hw::SlotCardConfig withCards(std::vector<hw::SlotCard> cards) {
  hw::SlotCardConfig config;
  config.cards = std::move(cards);
  return config;
}

/** 卡目录的假来源：按文件名给出内容。 */
class FakeCardSource final : public hw::CardRomSource {
 public:
  std::optional<std::vector<std::uint8_t>> load(const std::string& file) const override {
    const auto found = files.find(file);
    if (found == files.end()) return std::nullopt;
    return found->second;
  }
  std::map<std::string, std::vector<std::uint8_t>> files;
};

/** 内置 ROM 是 16 页（每页的字节等于页号）、新主板的内置系统是 $80 起的 16 页。 */
struct Rig {
  explicit Rig(hw::SlotCardConfig cards = {}, bool builtInSystem = false) : machine(builtInSystem ? [] {
    auto rom = pagedRom(16, 0);
    const auto system = pagedRom(16, 0x80);
    rom.insert(rom.end(), system.begin(), system.end());
    return rom;
  }() : pagedRom(16, 0), nullptr, nullptr, nullptr, nullptr, cards) {}

  std::uint8_t peek(std::uint16_t address) { return machine.board().cpuSide().peek(address).value; }
  void write(std::uint16_t address, std::uint8_t value) { machine.board().cpuSide().write(address, value); }
  /** 访问锁存器 number：on 为真置位，否则清零（地址位 3-1 选锁存器，位 4 选第二组，位 0 是值）。 */
  void setLatch(unsigned number, bool on) {
    const std::uint16_t group = number >= 8 ? 0x10 : 0x00;
    write(static_cast<std::uint16_t>(0x4100 | group | ((number & 7U) << 1) | (on ? 1U : 0U)), 0);
  }
  Bt686Board& board() { return machine.board(); }

  Bt686Machine machine;
};

TEST(Bt686Board, TheRomMustBe512KilobytesOrTheWhole1MegabyteBt040) {
  EXPECT_THROW(Bt686Machine(std::vector<std::uint8_t>(1024)), ember::shared::CoreError);
  EXPECT_NO_THROW(Bt686Machine(pagedRom(16, 0)));
  EXPECT_NO_THROW(Bt686Machine(pagedRom(32, 0)));
}

TEST(Bt686Board, EveryLatchIsSetByAnAccessWhoseBitOneToThreePickItAndBitZeroIsTheValue) {
  Rig rig;
  for (unsigned number = 0; number < 16; ++number) {
    EXPECT_FALSE(rig.board().latch(number)) << number << "：上电为 0";
    rig.setLatch(number, true);
    EXPECT_TRUE(rig.board().latch(number)) << number;
    for (unsigned other = 0; other < 16; ++other) {
      if (other != number) EXPECT_FALSE(rig.board().latch(other)) << number << " 置位不影响 " << other;
    }
    rig.setLatch(number, false);
    EXPECT_FALSE(rig.board().latch(number)) << number;
  }
  rig.write(0x41F3, 0);
  EXPECT_TRUE(rig.board().latch(9)) << "$4100-$41FF 里重复";
  rig.board().reset(false);
  EXPECT_TRUE(rig.board().latch(9)) << "软复位不动主板，锁存器保持";
  rig.board().reset(true);
  EXPECT_FALSE(rig.board().latch(9)) << "上电清零";
}

TEST(Bt686Board, SoftResetKeepsTheWindowAndThePageRegister) {
  Rig rig;
  rig.write(0x4500, 5);
  EXPECT_EQ(rig.peek(0x8000), 5);
  rig.board().reset(false);
  EXPECT_EQ(rig.peek(0x8000), 5) << "软复位窗口与页号保持";
  rig.board().reset(true);
  EXPECT_EQ(rig.peek(0x8000), 0) << "上电页号回 0";
}

TEST(Bt686Board, ReadingALatchAddressSetsItToo) {
  Rig rig;
  static_cast<void>(rig.machine.board().cpuSide().read(0x4105));
  EXPECT_TRUE(rig.board().latch(2));
  static_cast<void>(rig.machine.board().cpuSide().peek(0x4107));
  EXPECT_FALSE(rig.board().latch(3)) << "调试读不设置锁存器";
}

TEST(Bt686Board, TheBuiltInRomIsMappedByThePageRegisterAtStartup) {
  Rig rig;
  EXPECT_EQ(rig.peek(0x8000), 0);
  EXPECT_EQ(rig.peek(0xFFFF), 0);
  rig.write(0x4500, 5);
  EXPECT_EQ(rig.peek(0x8000), 5);
  EXPECT_EQ(rig.peek(0xFFFF), 5);
  rig.write(0x4500, 0x13);
  EXPECT_EQ(rig.peek(0x9000), 3) << "页号只取低 4 位";
}

TEST(Bt686Board, LatchesOneAndZeroPickTheSourceOfTheWindow) {
  Rig rig(withCards({romCard(2, "two.rom", 4, 0x20), romCard(3, "three.rom", 2, 0x30)}));
  rig.write(0x4500, 1);
  rig.setLatch(1, true);
  EXPECT_EQ(rig.peek(0x8000), 0x21) << "槽 2";
  rig.setLatch(1, false);
  rig.setLatch(0, true);
  EXPECT_EQ(rig.peek(0x8000), 0x31) << "槽 3";
  rig.setLatch(1, true);
  EXPECT_EQ(rig.board().cpuSide().read(0x8000).drivenMask, 0) << "卡带口读开放总线";
  rig.setLatch(1, false);
  rig.setLatch(0, false);
  EXPECT_EQ(rig.peek(0x8000), 1) << "回到内置 ROM";
}

TEST(Bt686Board, ACardPageWrapsAtTheCardSizeAndAShortCardIsFilledWithFF) {
  Rig rig(withCards({romCard(2, "two.rom", 2, 0x20)}));
  rig.setLatch(1, true);
  rig.write(0x4500, 3);
  EXPECT_EQ(rig.peek(0x8000), 0x21) << "64K 的卡：页 3 回绕成页 1";
  hw::SlotCard small = romCard(2, "small.rom", 1, 0x40);
  small.rom.resize(Bt686Board::PAGE_SIZE + 5, 0x44);
  Rig padded(withCards({small}));
  padded.setLatch(1, true);
  padded.write(0x4500, 1);
  EXPECT_EQ(padded.peek(0x8004), 0x44);
  EXPECT_EQ(padded.peek(0x8005), 0xFF);
  EXPECT_EQ(padded.board().slotCard(0).rom.size(), 2 * Bt686Board::PAGE_SIZE);
}

TEST(Bt686Board, AnEmptySlotReadsTheOpenBus) {
  Rig rig;
  rig.setLatch(1, true);
  EXPECT_EQ(rig.board().cpuSide().read(0x8000).drivenMask, 0);
  EXPECT_EQ(rig.board().locate(0xC000).kind, Bt686Board::CpuLocation::Kind::OpenBus);
}

TEST(Bt686Board, LatchFourMakesAWriteToTheWindowLoadThePageRegister) {
  Rig rig;
  rig.write(0x8000, 6);
  EXPECT_EQ(rig.board().pageRegister(), 0) << "锁存器 4 为 0 时写 ROM 窗口没有效果";
  rig.setLatch(4, true);
  rig.write(0x9000, 6);
  EXPECT_EQ(rig.board().pageRegister(), 6);
  EXPECT_EQ(rig.peek(0x8000), 6);
}

TEST(Bt686Board, The128KMemoryCardIsReadAndWrittenInTheHalfWindowsThePageRegisterPicks) {
  Rig rig(withCards({memoryCard(3)}));
  rig.setLatch(0, true);
  rig.write(0x8000, 0xA1);
  EXPECT_EQ(rig.board().memoryCard()[0], 0xA1) << "页 0：$8000 是卡的开头";
  rig.write(0xC000, 0xB2);
  EXPECT_EQ(rig.board().memoryCard()[0x4000], 0xB2) << "页 0：$C000 是卡的第二个 16K";
  EXPECT_EQ(rig.peek(0x8000), 0xA1);
  rig.write(0x4500, 2);
  rig.write(0x8000, 0xC3);
  EXPECT_EQ(rig.board().memoryCard()[0x10000], 0xC3) << "页 2：$8000 是第 3 个 32K 的下半";
  rig.write(0x4500, 4);
  rig.write(0x8000, 0xD4);
  EXPECT_EQ(rig.board().memoryCard()[0x4000], 0xD4) << "页号位 2 为 1 取块的上半";
}

TEST(Bt686Board, LatchFiveKeepsTheHighHalfOfTheMemoryCardOnItsLastSixteenKilobytes) {
  Rig rig(withCards({memoryCard(3)}));
  rig.setLatch(0, true);
  rig.write(0x4500, 1);
  rig.write(0xC000, 0x11);
  EXPECT_EQ(rig.board().memoryCard()[0x8000 + 0x4000], 0x11);
  rig.setLatch(5, true);
  rig.write(0xC000, 0x22);
  EXPECT_EQ(rig.board().memoryCard()[0x1C000], 0x22) << "锁存器 5 为 1：$C000 起固定是卡的最后 16K";
  rig.write(0x4500, 2);
  EXPECT_EQ(rig.peek(0xC000), 0x22);
}

TEST(Bt686Board, TheNewerBoardsBuiltInSystemAnswersInSlotTwoWhileLatchTenIsClear) {
  Rig rig(withCards({romCard(2, "two.rom", 2, 0x20)}), true);
  EXPECT_FALSE(rig.board().builtInSystem().empty());
  rig.write(0x4500, 3);
  rig.setLatch(1, true);
  EXPECT_EQ(rig.peek(0x8000), 0x83) << "锁存器 10 为 0：槽 2 是内置系统";
  rig.setLatch(10, true);
  EXPECT_EQ(rig.peek(0x8000), 0x21) << "锁存器 10 为 1：槽 2 是卡";
  Rig older(withCards({romCard(2, "two.rom", 2, 0x20)}));
  older.setLatch(1, true);
  EXPECT_EQ(older.peek(0x8000), 0x20) << "没有内置系统时锁存器 10 不起作用";
}

TEST(Bt686Board, LatchThreeMakesTheNametableHorizontalAndTheOtherLatchesLeaveItVertical) {
  Rig rig;
  rig.board().videoSide().write(0x2000, 0xA1);
  EXPECT_EQ(rig.board().videoSide().peek(0x2800).value, 0xA1) << "垂直镜像：$2000 与 $2800 同页";
  rig.setLatch(3, true);
  rig.board().videoSide().write(0x2000, 0xB2);
  EXPECT_EQ(rig.board().videoSide().peek(0x2400).value, 0xB2) << "水平镜像：$2000 与 $2400 同页";
}

TEST(Bt686Board, LatchTwoBandsTheScreenAndTheBandIsTheLastNametableRowOnTheBus) {
  Rig rig;
  for (std::size_t page = 0; page < 8; ++page) rig.board().characterRam()[page * 0x1000 + 0x10] = static_cast<std::uint8_t>(0x70 + page);
  EXPECT_EQ(rig.board().videoSide().peek(0x1010).value, 0x71) << "不分带时 $1000 是第 1 个 4K";
  rig.setLatch(2, true);
  static_cast<void>(rig.board().videoSide().read(0x2200));
  EXPECT_EQ(rig.board().band(), 2);
  EXPECT_EQ(rig.board().videoSide().peek(0x1010).value, 0x75) << "带 2：第 5 个 4K";
  static_cast<void>(rig.board().videoSide().read(0x23C0));
  EXPECT_EQ(rig.board().band(), 2) << "属性字节的地址不改变带";
  rig.board().onVideoAddressLoaded(0x2300);
  EXPECT_EQ(rig.board().band(), 3);
  EXPECT_EQ(rig.board().videoSide().peek(0x0010).value, 0x70) << "$0000-$0FFF 总是第 0 个 4K";
}

TEST(Bt686Board, LatchElevenBandsTheScreenOnlyOnTheOlderBoard) {
  Rig rig;
  rig.setLatch(11, true);
  EXPECT_FALSE(rig.board().banded()) << "新主板（和不认识的 ROM）的锁存器 11 不分带";
}

TEST(Bt686Board, TheFourHundredAndSevenHundredPortsShiftThePrintByteInBitSevenFirst) {
  Rig rig;
  for (const int bit : {1, 0, 1, 1, 0, 0, 1, 0}) rig.write(0x4700, bit != 0 ? 0x80 : 0x00);
  EXPECT_EQ(rig.board().printShift(), 0xB2);
}

TEST(Bt686Board, TheSpeechPortReportsReadyInBitSevenAtPowerOn) {
  Rig rig;
  rig.machine.powerOn();
  EXPECT_EQ(rig.board().cpuSide().read(0x4600).value & 0x80, 0x80);
}

TEST(Bt686Board, TheNewerBoardSpeaksAFrameEveryTwentyMilliseconds) {
  Rig rig;
  EXPECT_EQ(rig.machine.speech().samplesPerFrame(), 160U) << "8 kHz 的 160 个采样是 20 毫秒";
}

TEST(Bt686Board, StateKeepsTheCardsAndLoadingPutsTheSavedRomCardBackFromTheCardSource) {
  const hw::SlotCard saved = romCard(2, "saved.rom", 2, 0x60);
  Rig rig(withCards({saved, memoryCard(3)}));
  rig.machine.powerOn();
  rig.setLatch(1, true);
  rig.write(0x4500, 1);
  const std::vector<std::uint8_t> bytes = rig.machine.saveState();

  auto source = std::make_shared<FakeCardSource>();
  source->files["saved.rom"] = saved.rom;
  hw::SlotCardConfig config = withCards({romCard(2, "other.rom", 2, 0x10)});
  config.source = source;
  Rig target(config);
  target.machine.powerOn();
  target.machine.loadState(bytes);
  EXPECT_EQ(target.board().slotCard(0).file, "saved.rom");
  EXPECT_EQ(target.board().slotCard(1).kind, Bt686Board::Slot::Kind::Memory);
  EXPECT_EQ(target.peek(0x8000), 0x61);
  const std::vector<hw::SlotCard> cards = target.machine.slotCards();
  ASSERT_EQ(cards.size(), 2U) << "slotCards 报告读档换回来的卡";
  EXPECT_EQ(cards[0].slot, 2U);
  EXPECT_EQ(cards[0].card, hw::CARD_ROM);
  EXPECT_EQ(cards[0].file, "saved.rom");
  EXPECT_TRUE(cards[0].rom.empty()) << "只带文件名，不带内容";
  EXPECT_EQ(cards[1].slot, 3U);
  EXPECT_EQ(cards[1].card, hw::CARD_MEMORY128);
}

TEST(Bt686Board, LoadingAStateWhoseRomCardIsMissingOrChangedIsRefused) {
  const hw::SlotCard saved = romCard(2, "saved.rom", 2, 0x60);
  Rig rig(withCards({saved}));
  rig.machine.powerOn();
  const std::vector<std::uint8_t> bytes = rig.machine.saveState();

  Rig missing;
  missing.machine.powerOn();
  EXPECT_THROW(missing.machine.loadState(bytes), ember::shared::CoreError);

  auto source = std::make_shared<FakeCardSource>();
  source->files["saved.rom"] = pagedRom(2, 0x61);
  hw::SlotCardConfig config;
  config.source = source;
  Rig changed(config);
  changed.machine.powerOn();
  EXPECT_THROW(changed.machine.loadState(bytes), ember::shared::CoreError);
}

TEST(Bt686Machine, HasTheDendyTimingOf313Lines) {
  Rig rig;
  EXPECT_EQ(rig.machine.fixedRegion(), hw::Region::Dendy);
  EXPECT_NEAR(rig.machine.framesPerSecond(), 26'601'712.0 / (5.0 * 341.0 * 313.0), 0.0001);
  EXPECT_EQ(rig.machine.padPortCount(), 2U);
  EXPECT_TRUE(rig.machine.keyboardIsMachineInput());
}

TEST(Bt686Machine, TheSlotCardsAreDebugSpaces) {
  Rig rig(withCards({romCard(3, "three.rom", 2, 0x30)}));
  bool found = false;
  for (const hw::MemorySpace& space : rig.machine.debugger()->memorySpaces()) {
    EXPECT_NE(space.id, "board.slot2") << "槽 2 是空的";
    if (space.id == "board.slot3") found = true;
  }
  EXPECT_TRUE(found);
  std::array<std::uint8_t, 1> byte{};
  rig.machine.debugger()->readMemory("board.slot3", Bt686Board::PAGE_SIZE, byte);
  EXPECT_EQ(byte[0], 0x31);
}

}  // namespace
