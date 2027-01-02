/*
 * ------------------------------------------------------------------------
 * 名称：pyramid-board-test.cpp
 * 说明：金字塔学习机主板的测试：PEC-9588、PEC-586 与 PEC-686F 的程序窗口规则、启动映像的拼法、
 *       镜像、汉字模式、$5100 与 $5500 的磁带线、686F 共用的保护芯片、工作 RAM、字符 RAM 与名称表。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-21
 * 备注：测试用的 ROM 每个 8K 页的所有字节都等于页号（0 到 63），所以读到的值就是窗口当前指向的页号。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "bootstrap/machines/pyramid/pyramid-board.hpp"
#include "contracts/hardware/hardware-error.hpp"
#include "contracts/hardware/state-stream.hpp"
#include "shared/errors/core-error.hpp"

namespace {

using ember::bootstrap::PyramidBoard;
namespace hw = ember::contracts::hardware;

/** 记录写入、给定读回电平的磁带线。 */
class FakeTapeLine final : public hw::TapeLine {
 public:
  bool level() override { return level_; }
  void drive(bool high) override { driven.push_back(high); }
  void setComparator(const hw::TapeComparator&) override {}
  void setEdgeListener(std::function<void(bool, std::uint32_t)>) override {}

  bool level_{false};
  std::vector<bool> driven;
};

/** 每个 8K 页的字节都等于页号的 512K ROM。 */
std::vector<std::uint8_t> pagedRom() {
  std::vector<std::uint8_t> rom(PyramidBoard::ROM_SIZE);
  for (std::size_t index = 0; index < rom.size(); ++index) rom[index] = static_cast<std::uint8_t>(index / PyramidBoard::PAGE_SIZE);
  return rom;
}

struct Rig {
  explicit Rig(PyramidBoard::Model model, hw::SlotCardConfig cards = {}) : board(model, pagedRom(), tape, nullptr, nullptr, cards) {}
  std::uint8_t peek(std::uint16_t address) { return board.cpuSide().peek(address).value; }
  void write(std::uint16_t address, std::uint8_t value) { board.cpuSide().write(address, value); }
  FakeTapeLine tape;
  PyramidBoard board;
};

/** 一张插在槽 slot 的 ROM 卡：共 pages 个 32K 页，第 n 页的字节都等于 base + n。 */
hw::SlotCard romCard(unsigned slot, const std::string& file, std::size_t pages, std::uint8_t base) {
  hw::SlotCard card;
  card.slot = slot;
  card.card = std::string(hw::CARD_ROM);
  card.file = file;
  card.rom.resize(pages * PyramidBoard::CARD_BANK_SIZE);
  for (std::size_t index = 0; index < card.rom.size(); ++index) card.rom[index] = static_cast<std::uint8_t>(base + index / PyramidBoard::CARD_BANK_SIZE);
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

TEST(PyramidBoard, TheRomMustBe512Kilobytes) {
  FakeTapeLine tape;
  EXPECT_THROW(PyramidBoard(PyramidBoard::Model::Pec9588, std::vector<std::uint8_t>(1024), tape), ember::shared::CoreError);
}

TEST(PyramidBoard, Pec9388AlsoTakesA256KilobyteMainCardWhichRepeatsInTheUpperHalf) {
  FakeTapeLine tape;
  std::vector<std::uint8_t> half(PyramidBoard::ROM_SIZE / 2);
  for (std::size_t index = 0; index < half.size(); ++index) half[index] = static_cast<std::uint8_t>(index / PyramidBoard::PAGE_SIZE);
  PyramidBoard board(PyramidBoard::Model::Pec9388, half, tape);
  board.cpuSide().write(0x5000, 0x13);
  EXPECT_EQ(board.cpuSide().peek(0x8000).value, 12) << "位 4 为 1 时整块 32K 页取自下半部分";
  EXPECT_THROW(PyramidBoard(PyramidBoard::Model::Pec9588, half, tape), ember::shared::CoreError) << "其他型号仍然只收 512K";
}

TEST(PyramidBoard, Pec9588StartsWithBlockZeroAndTheLastBlock) {
  Rig rig(PyramidBoard::Model::Pec9588);
  EXPECT_EQ(rig.peek(0x8000), 0);
  EXPECT_EQ(rig.peek(0xA000), 1);
  EXPECT_EQ(rig.peek(0xC000), 62);
  EXPECT_EQ(rig.peek(0xE000), 63);
}

TEST(PyramidBoard, Pec9588SelectsTheLowWindowFromRegisterZero) {
  Rig rig(PyramidBoard::Model::Pec9588);
  rig.write(0x5000, 0x03);
  EXPECT_EQ(rig.peek(0x8000), 6);
  EXPECT_EQ(rig.peek(0xBFFF), 7);
  EXPECT_EQ(rig.peek(0xC000), 62);
  rig.write(0x5000, 0x23);
  EXPECT_EQ(rig.peek(0x8000), 38) << "块 $13：第二个 256K";
  EXPECT_EQ(rig.peek(0xC000), 62);
  rig.write(0x5000, 0x43);
  EXPECT_EQ(rig.peek(0x8000), 6);
  EXPECT_EQ(rig.peek(0xC000), 60) << "$C000 换成块 30";
  rig.write(0x5000, 0x63);
  EXPECT_EQ(rig.peek(0x8000), 38);
  EXPECT_EQ(rig.peek(0xC000), 60);
  rig.write(0x5000, 0x6C);
  EXPECT_EQ(rig.peek(0x8000), 56);
  EXPECT_EQ(rig.peek(0xC000), 56) << "reg0 不小于 $6C 时 $C000 是块 28";
}

TEST(PyramidBoard, Pec9588KeepsTheWindowsWhenBitFourIsSetWithoutPickingASlot) {
  Rig rig(PyramidBoard::Model::Pec9588);
  rig.write(0x5000, 0x43);
  rig.write(0x5000, 0x13);
  EXPECT_EQ(rig.peek(0x8000), 6);
  EXPECT_EQ(rig.peek(0xC000), 60);
}

TEST(PyramidBoard, Pec9388BootsFromTheBootImageLikeThe586AndMapsAWholeBankWhenBitFourIsSet) {
  Rig rig(PyramidBoard::Model::Pec9388);
  EXPECT_EQ(rig.peek(0x8000), rig.board.bootImage()[0]);
  rig.write(0x5000, 0x13);
  EXPECT_EQ(rig.peek(0x8000), 12);
  EXPECT_EQ(rig.peek(0xE000), 15);
  rig.board.reset(false);
  EXPECT_EQ(rig.peek(0x8000), 12) << "软复位窗口保持";
  rig.board.reset(true);
  EXPECT_EQ(rig.peek(0x8000), rig.board.bootImage()[0]) << "上电回启动映像";
}

TEST(PyramidBoard, OnlyPec9388AndPec9588HaveExpansionSlots) {
  EXPECT_TRUE(Rig(PyramidBoard::Model::Pec9388).board.hasSlots());
  EXPECT_TRUE(Rig(PyramidBoard::Model::Pec9588).board.hasSlots());
  EXPECT_FALSE(Rig(PyramidBoard::Model::Pec686f).board.hasSlots());
  Rig plain(PyramidBoard::Model::Pec586, withCards({romCard(2, "a.rom", 2, 0x80)}));
  EXPECT_FALSE(plain.board.hasSlots());
  plain.write(0x5000, 0x30);
  EXPECT_FALSE(plain.board.cardActive());
}

TEST(PyramidBoard, RegisterZeroBitFourWithBitFiveOrSixGivesTheWholeWindowToTheCardInSlotTwoOrThree) {
  for (const auto model : {PyramidBoard::Model::Pec9388, PyramidBoard::Model::Pec9588}) {
    Rig rig(model, withCards({romCard(2, "two.rom", 4, 0x20), romCard(3, "three.rom", 4, 0x40)}));
    rig.write(0x5000, 0x32);
    EXPECT_TRUE(rig.board.cardActive());
    EXPECT_EQ(rig.peek(0x8000), 0x22) << "槽 2 的第 2 页";
    EXPECT_EQ(rig.peek(0xFFFF), 0x22) << "整个 $8000-$FFFF";
    rig.write(0x5000, 0x51);
    EXPECT_EQ(rig.peek(0x8000), 0x41) << "槽 3 的第 1 页";
    EXPECT_EQ(rig.peek(0xA000), 0x41);
    rig.write(0x5000, 0x01);
    EXPECT_FALSE(rig.board.cardActive()) << "位 4 为 0 回到主板";
  }
}

TEST(PyramidBoard, ACardBankPastItsEndWrapsAtTheCardSizeWhenThatIsAPowerOfTwoAndReadsTheLastBankOtherwise) {
  Rig rig(PyramidBoard::Model::Pec9388, withCards({romCard(2, "two.rom", 2, 0x10), romCard(3, "three.rom", 3, 0x30)}));
  rig.write(0x5000, 0x33);
  EXPECT_EQ(rig.peek(0x8000), 0x11) << "64K 的卡：页 3 回绕成页 1";
  rig.write(0x5000, 0x55);
  EXPECT_EQ(rig.peek(0x8000), 0x32) << "96K 的卡：页 5 超出读最后一页";
  rig.write(0x5000, 0x50);
  EXPECT_EQ(rig.peek(0x8000), 0x30);
}

TEST(PyramidBoard, AShortCardIsFilledOutToWholeBanksWithFF) {
  hw::SlotCard card = romCard(2, "short.rom", 1, 0x70);
  card.rom.resize(PyramidBoard::CARD_BANK_SIZE + 10, 0x11);
  Rig rig(PyramidBoard::Model::Pec9388, withCards({card}));
  EXPECT_EQ(rig.board.slotCard(0).rom.size(), 2 * PyramidBoard::CARD_BANK_SIZE);
  rig.write(0x5000, 0x31);
  EXPECT_EQ(rig.peek(0x8009), 0x11);
  EXPECT_EQ(rig.peek(0x800A), 0xFF);
}

TEST(PyramidBoard, AnEmptySelectedSlotReadsTheOpenBus) {
  Rig rig(PyramidBoard::Model::Pec9388, withCards({romCard(2, "two.rom", 2, 0x20)}));
  rig.write(0x5000, 0x51);
  EXPECT_FALSE(rig.board.cardActive());
  EXPECT_EQ(rig.board.cpuSide().read(0x8000).drivenMask, 0);
  EXPECT_EQ(rig.board.cpuSide().read(0xFFFC).drivenMask, 0);
  EXPECT_EQ(rig.board.locate(0x9000).kind, PyramidBoard::CpuLocation::Kind::OpenBus);
}

TEST(PyramidBoard, Pec9588WithACardTakesItsNametableMirroringFromBitThreeTheOtherWayRound) {
  Rig rig(PyramidBoard::Model::Pec9588, withCards({romCard(2, "two.rom", 2, 0x20)}));
  rig.write(0x5000, 0x30);
  EXPECT_TRUE(rig.board.horizontalMirroring());
  rig.write(0x5000, 0x38);
  EXPECT_FALSE(rig.board.horizontalMirroring());
  Rig other(PyramidBoard::Model::Pec9388, withCards({romCard(2, "two.rom", 2, 0x20)}));
  other.write(0x5000, 0x38);
  EXPECT_TRUE(other.board.horizontalMirroring()) << "9388 仍然是位 3 与位 4 同为 1 时水平镜像";
}

TEST(PyramidBoard, SoftResetKeepsTheSelectedSlotAndPowerOnClearsIt) {
  Rig rig(PyramidBoard::Model::Pec9388, withCards({romCard(2, "two.rom", 2, 0x20)}));
  rig.write(0x5000, 0x31);
  rig.board.reset(false);
  EXPECT_EQ(rig.board.registers()[0], 0x31);
  EXPECT_TRUE(rig.board.cardActive());
  EXPECT_EQ(rig.peek(0x8000), 0x21);
  rig.board.reset(true);
  EXPECT_EQ(rig.board.registers()[0], 0);
  EXPECT_FALSE(rig.board.cardActive());
  Rig nine(PyramidBoard::Model::Pec9588, withCards({romCard(2, "two.rom", 2, 0x20)}));
  nine.write(0x5000, 0x31);
  nine.board.reset(false);
  EXPECT_EQ(nine.board.registers()[0], 0x31) << "9588 的软复位同样保持选槽";
  EXPECT_EQ(nine.peek(0x8000), 0x21);
}

TEST(PyramidBoard, TheProtectionChipAnswersTheStepsOfItsStateMachine) {
  Rig rig(PyramidBoard::Model::Pec9388);
  const auto answer = [&] { return rig.board.cpuSide().read(0x5000).value & 0x07; };
  rig.write(0x5400, 0x00);
  EXPECT_EQ(answer(), 0) << "从静止状态：其他的值应答 0";
  rig.write(0x5400, 0x10);
  EXPECT_EQ(answer(), 1);
  rig.write(0x5400, 0x30);
  EXPECT_EQ(answer(), 1) << "1x 与 3x 再应答 1";
  rig.write(0x5400, 0xD0);
  EXPECT_EQ(answer(), 2);
  rig.write(0x5400, 0xA0);
  EXPECT_EQ(answer(), 4);
  rig.write(0x5400, 0x00);
  EXPECT_EQ(answer(), 0) << "然后回到静止状态";
  rig.write(0x5400, 0x10);
  rig.write(0x5400, 0xF0);
  rig.write(0x5400, 0x00);
  EXPECT_EQ(answer(), 0) << "8x/Ax 以外的值应答 0";
}

TEST(PyramidBoard, TheProtectionChipDrivesBitsFiveThreeAndTheAnswerAndLeavesTheOthersOpen) {
  Rig rig(PyramidBoard::Model::Pec9388);
  const hw::BusRead read = rig.board.cpuSide().read(0x5123);
  EXPECT_EQ(read.drivenMask, 0x2F);
  EXPECT_EQ(read.value & 0x2F, 0x28) << "上电时位 5 与位 3 都是 1";
  EXPECT_EQ(rig.board.cpuSide().read(0x4100).drivenMask, 0) << "$5000 以下不是保护芯片";
}

TEST(PyramidBoard, TheProtectionChipLatchesBitThreeAndBitFive) {
  Rig rig(PyramidBoard::Model::Pec9388);
  rig.write(0x5000, 0x10);
  rig.write(0x5400, 0x00);
  EXPECT_FALSE(rig.board.chipBit3());
  rig.write(0x5400, 0x10);
  EXPECT_TRUE(rig.board.chipBit3());
  rig.write(0x5400, 0xD0);
  rig.write(0x5400, 0x80);
  rig.write(0x5400, 0xC0);
  EXPECT_FALSE(rig.board.chipBit5()) << "4 之后的 Cx 写把位 5 清零";
  rig.write(0x5700, 0x00);
  EXPECT_TRUE(rig.board.chipBit5());
}

TEST(PyramidBoard, Pec9388DoesNotDriveTheTapeFrom5100AndThePec9588HasNoChip) {
  Rig rig(PyramidBoard::Model::Pec9388);
  rig.write(0x5100, 0x01);
  rig.write(0x5100, 0x04);
  EXPECT_TRUE(rig.tape.driven.empty());
  Rig other(PyramidBoard::Model::Pec9588);
  other.write(0x5400, 0x10);
  EXPECT_EQ(other.board.cpuSide().read(0x5000).drivenMask, 0);
}

TEST(PyramidBoard, StateKeepsTheCardsAndLoadingPutsTheSavedCardBackFromTheCardSource) {
  const hw::SlotCard saved = romCard(2, "saved.rom", 2, 0x60);
  Rig rig(PyramidBoard::Model::Pec9388, withCards({saved}));
  rig.write(0x5000, 0x31);
  hw::StateWriter out;
  rig.board.saveState(out);
  const std::vector<std::uint8_t> bytes = out.take();

  auto source = std::make_shared<FakeCardSource>();
  source->files["saved.rom"] = saved.rom;
  hw::SlotCardConfig config = withCards({romCard(2, "other.rom", 2, 0x10), romCard(3, "extra.rom", 2, 0x50)});
  config.source = source;
  Rig target(PyramidBoard::Model::Pec9388, config);
  hw::StateReader in(bytes);
  target.board.loadState(in);
  EXPECT_EQ(target.board.slotCard(0).file, "saved.rom");
  EXPECT_FALSE(target.board.slotCard(1).present) << "存档时槽 3 是空的";
  EXPECT_EQ(target.peek(0x8000), 0x61);
}

TEST(PyramidBoard, LoadingAStateWhoseCardIsMissingOrChangedIsRefused) {
  const hw::SlotCard saved = romCard(2, "saved.rom", 2, 0x60);
  Rig rig(PyramidBoard::Model::Pec9388, withCards({saved}));
  hw::StateWriter out;
  rig.board.saveState(out);
  const std::vector<std::uint8_t> bytes = out.take();

  Rig missing(PyramidBoard::Model::Pec9388);
  hw::StateReader first(bytes);
  EXPECT_THROW(missing.board.loadState(first), ember::shared::CoreError);

  auto source = std::make_shared<FakeCardSource>();
  source->files["saved.rom"] = romCard(2, "saved.rom", 2, 0x61).rom;
  hw::SlotCardConfig config;
  config.source = source;
  Rig changed(PyramidBoard::Model::Pec9388, config);
  hw::StateReader second(bytes);
  EXPECT_THROW(changed.board.loadState(second), ember::shared::CoreError);
}

TEST(PyramidBoard, AnyRegisterWriteRecomputesFromRegisterZero) {
  Rig rig(PyramidBoard::Model::Pec9588);
  rig.write(0x5000, 0x02);
  rig.write(0x4200, 0xFF);
  EXPECT_EQ(rig.board.registers()[2], 0xFF);
  EXPECT_EQ(rig.board.registers()[0], 0x02);
  EXPECT_EQ(rig.peek(0x8000), 4);
}

TEST(PyramidBoard, Pec586StartsWithTheBootImageMadeOfTheBlockTails) {
  Rig rig(PyramidBoard::Model::Pec586);
  const auto& image = rig.board.bootImage();
  for (std::size_t k = 0; k < 16; ++k) {
    EXPECT_EQ(image[k * 0x800], 32 + 2 * k) << "块 " << 16 + k << " 偏移 $1C00 的 1K";
    EXPECT_EQ(image[k * 0x800 + 0x3FF], 32 + 2 * k);
    EXPECT_EQ(image[k * 0x800 + 0x400], 33 + 2 * k) << "块 " << 16 + k << " 偏移 $3C00 的 1K";
    EXPECT_EQ(image[k * 0x800 + 0x7FF], 33 + 2 * k);
  }
  EXPECT_EQ(rig.peek(0x8000), image[0]);
  EXPECT_EQ(rig.peek(0xA030), 40) << "复位向量 $A030 落在启动映像里";
  EXPECT_EQ(rig.peek(0xFFFA), 63);
}

TEST(PyramidBoard, Pec586WholeBankModeMapsA32KilobyteRomBank) {
  Rig rig(PyramidBoard::Model::Pec586);
  rig.write(0x5000, 0x13);
  EXPECT_EQ(rig.peek(0x8000), 12);
  EXPECT_EQ(rig.peek(0xA000), 13);
  EXPECT_EQ(rig.peek(0xC000), 14);
  EXPECT_EQ(rig.peek(0xE000), 15);
}

TEST(PyramidBoard, Pec586SwapsOnlyTheFirstEightKilobytesAndKeepsTheBootImageAbove) {
  Rig rig(PyramidBoard::Model::Pec586);
  rig.write(0x5000, 0x45);
  EXPECT_EQ(rig.peek(0x8000), 37);
  EXPECT_EQ(rig.peek(0xA000), 40);
  EXPECT_EQ(rig.peek(0xFFFA), 63);
  rig.write(0x5000, 0x6A);
  EXPECT_EQ(rig.peek(0x8000), 58);
  EXPECT_EQ(rig.peek(0xA000), 40);
  rig.write(0x5000, 0x20);
  EXPECT_EQ(rig.peek(0x8000), rig.board.bootImage()[0]) << "其余的值回到整块启动映像";
  rig.write(0x5000, 0x00);
  EXPECT_EQ(rig.peek(0xA000), 40);
}

TEST(PyramidBoard, Pec586SoftResetKeepsTheWindowAndPowerOnGoesBackToTheBootImage) {
  Rig rig(PyramidBoard::Model::Pec586);
  rig.write(0x5000, 0x13);
  rig.board.reset(false);
  EXPECT_EQ(rig.board.registers()[0], 0x13) << "软复位寄存器保持";
  EXPECT_EQ(rig.peek(0x8000), 12) << "软复位窗口保持";
  rig.board.reset(true);
  EXPECT_EQ(rig.board.registers()[0], 0);
  EXPECT_EQ(rig.peek(0x8000), rig.board.bootImage()[0]) << "上电回启动映像";
}

TEST(PyramidBoard, Pec686fWholeBankModeUsesTheLowThreeBitsOfRegisterZero) {
  Rig rig(PyramidBoard::Model::Pec686f);
  rig.write(0x5400, 0xF0);
  rig.write(0x5000, 0x50);
  EXPECT_EQ(rig.peek(0x8000), 0) << "reg4 不参与整块页选择";
  EXPECT_EQ(rig.peek(0xE000), 3);
  rig.write(0x5000, 0x5E);
  EXPECT_EQ(rig.peek(0x8000), 24);
  EXPECT_EQ(rig.peek(0xFFFF), 27);
  rig.write(0x5000, 0x70);
  EXPECT_EQ(rig.peek(0x8000), 0) << "位 4 优先于位 6：仍是整块页 0";
}

TEST(PyramidBoard, Pec686fPartialWindowFollowsBitSixAndBitFiveSelectsTheUpperHalf) {
  Rig rig(PyramidBoard::Model::Pec686f);
  rig.write(0x5000, 0x45);
  EXPECT_EQ(rig.peek(0x8000), 37);
  EXPECT_EQ(rig.peek(0x9FFF), 37);
  EXPECT_EQ(rig.peek(0xA000), rig.board.bootImage()[0x2000]);
  EXPECT_EQ(rig.peek(0xFFFA), 63);
  rig.write(0x5000, 0x6A);
  EXPECT_EQ(rig.peek(0x8000), 58) << "位 5 为 1 时页号加 16";
  EXPECT_EQ(rig.peek(0xA000), rig.board.bootImage()[0x2000]);
  rig.write(0x5000, 0xE5);
  EXPECT_EQ(rig.peek(0x8000), 53);
  rig.write(0x5000, 0x20);
  EXPECT_EQ(rig.peek(0x8000), rig.board.bootImage()[0]) << "位 6 为 0 回到启动映像";
}

TEST(PyramidBoard, Pec686fSharesTheProtectionChipOfThePec9388) {
  Rig rig(PyramidBoard::Model::Pec686f);
  const hw::BusRead powerOn = rig.board.cpuSide().read(0x5000);
  EXPECT_EQ(powerOn.drivenMask, 0x2F);
  EXPECT_EQ(powerOn.value & 0x2F, 0x28) << "上电时位 5 与位 3 都是 1";
  const auto answer = [&] { return rig.board.cpuSide().read(0x5000).value & 0x07; };
  rig.write(0x5400, 0x10);
  EXPECT_EQ(answer(), 1);
  rig.write(0x5400, 0xD0);
  EXPECT_EQ(answer(), 2);
  rig.write(0x5400, 0xA0);
  EXPECT_EQ(answer(), 4);
  rig.write(0x5400, 0x00);
  EXPECT_EQ(answer(), 0) << "然后回到静止状态";
  rig.write(0x5700, 0x00);
  EXPECT_TRUE(rig.board.chipBit5());
  EXPECT_EQ(rig.board.cpuSide().read(0x4100).drivenMask, 0) << "$5000 以下不是保护芯片";
  rig.tape.level_ = true;
  const hw::BusRead tapeRead = rig.board.cpuSide().read(0x5300);
  EXPECT_EQ(tapeRead.value & 0x04, 0x04) << "$5300 位 2 是磁带输入";
  EXPECT_EQ(rig.board.cpuSide().peek(0x5300).value & 0x04, 0) << "调试读不碰磁带机";
}

TEST(PyramidBoard, WritesToTheProgramWindowAreIgnored) {
  Rig rig(PyramidBoard::Model::Pec9588);
  rig.write(0x8000, 0x77);
  EXPECT_EQ(rig.peek(0x8000), 0);
  Rig boot(PyramidBoard::Model::Pec586);
  const std::uint8_t before = boot.peek(0x8000);
  boot.write(0x8000, 0x77);
  EXPECT_EQ(boot.peek(0x8000), before);
}

TEST(PyramidBoard, RegisterZeroBitsThreeAndFourBothSetMeanHorizontalMirroring) {
  Rig rig(PyramidBoard::Model::Pec9588);
  EXPECT_FALSE(rig.board.horizontalMirroring());
  rig.write(0x5000, 0x18);
  EXPECT_TRUE(rig.board.horizontalMirroring());
  rig.write(0x5000, 0x08);
  EXPECT_FALSE(rig.board.horizontalMirroring());
  rig.write(0x5000, 0x10);
  EXPECT_FALSE(rig.board.horizontalMirroring());
}

TEST(PyramidBoard, TheNametableFollowsTheMirroring) {
  Rig rig(PyramidBoard::Model::Pec9588);
  rig.board.videoSide().write(0x2000, 0xA1);
  EXPECT_EQ(rig.board.videoSide().peek(0x2800).value, 0xA1) << "垂直镜像：$2000 与 $2800 同页";
  EXPECT_NE(rig.board.videoSide().peek(0x2400).value, 0xA1);
  rig.write(0x5000, 0x18);
  rig.board.videoSide().write(0x2000, 0xB2);
  EXPECT_EQ(rig.board.videoSide().peek(0x2400).value, 0xB2) << "水平镜像：$2000 与 $2400 同页";
  EXPECT_EQ(rig.board.videoSide().peek(0x3000).value, 0xB2) << "$3000 起是名称表的镜像";
}

TEST(PyramidBoard, TextModeFollowsBitSevenAndRewritesBackgroundPatternReads) {
  Rig rig(PyramidBoard::Model::Pec9588);
  rig.board.videoSide().write(0x0123, 0xAA);
  rig.board.videoSide().write(0x012B, 0xBB);
  const auto fetch = [&] {
    static_cast<void>(rig.board.videoSide().read(0x2021));
    static_cast<void>(rig.board.videoSide().read(0x23C0));
    return rig.board.videoSide().read(0x0123).value;
  };
  EXPECT_EQ(fetch(), 0xAA);
  rig.write(0x5000, 0x80);
  EXPECT_TRUE(rig.board.textMode());
  EXPECT_EQ(fetch(), 0xBB) << "奇数列取每格的后 8 字节";
  rig.write(0x5000, 0x00);
  EXPECT_FALSE(rig.board.textMode());
  EXPECT_EQ(fetch(), 0xAA);
}

TEST(PyramidBoard, StatusRegisterReadsTenAndTheTapeLineInBitTwo) {
  Rig rig(PyramidBoard::Model::Pec9588);
  EXPECT_EQ(rig.board.cpuSide().read(0x5500).value, 0x10);
  rig.tape.level_ = true;
  EXPECT_EQ(rig.board.cpuSide().read(0x5500).value, 0x14);
  EXPECT_EQ(rig.board.cpuSide().peek(0x5500).value, 0x10) << "调试读不碰磁带机";
  EXPECT_EQ(rig.board.cpuSide().read(0x5500).drivenMask, 0xFF);
}

TEST(PyramidBoard, Pec586ReadsTheTapeInBitTwoOfRegister5300InsteadOf5500) {
  Rig rig(PyramidBoard::Model::Pec586);
  rig.tape.level_ = true;
  const hw::BusRead tapeRead = rig.board.cpuSide().read(0x5300);
  // $5300 驱动两位：位 2 是磁带信号，位 0 是打印机就绪（没接打印机时为 0）
  EXPECT_EQ(tapeRead.drivenMask, 0x05);
  EXPECT_EQ(tapeRead.value & 0x04, 0x04);
  rig.tape.level_ = false;
  EXPECT_EQ(rig.board.cpuSide().read(0x5300).value & 0x04, 0);
  rig.tape.level_ = true;
  EXPECT_EQ(rig.board.cpuSide().read(0x5500).value, 0x10) << "586 的 $5500 不带磁带信号";
  EXPECT_EQ(rig.board.cpuSide().peek(0x5300).value & 0x04, 0) << "调试读不碰磁带机";
  Rig other(PyramidBoard::Model::Pec9588);
  other.tape.level_ = true;
  EXPECT_EQ(other.board.cpuSide().read(0x5300).drivenMask, 0) << "9588 的 $5300 是开放总线";
}

TEST(PyramidBoard, OtherLowAddressesReadTheOpenBus) {
  Rig rig(PyramidBoard::Model::Pec9588);
  EXPECT_EQ(rig.board.cpuSide().read(0x5000).drivenMask, 0);
  EXPECT_EQ(rig.board.cpuSide().read(0x4020).drivenMask, 0);
}

TEST(PyramidBoard, WritingBitZeroOfRegister5100DrivesTheTape) {
  Rig rig(PyramidBoard::Model::Pec9588);
  rig.write(0x5100, 0x01);
  rig.write(0x5100, 0x02);
  rig.write(0x5000, 0x01);
  EXPECT_EQ(rig.tape.driven, (std::vector<bool>{true, false}));
}

TEST(PyramidBoard, Pec586DrivesTheTapeWithBitTwoOfRegister5100) {
  Rig rig(PyramidBoard::Model::Pec586);
  rig.write(0x5100, 0x04);
  rig.write(0x5100, 0x01);
  rig.write(0x5100, 0x03);
  rig.write(0x5100, 0x00);
  EXPECT_EQ(rig.tape.driven, (std::vector<bool>{true, false, false, false}));
}

TEST(PyramidBoard, WorkRamIsReadableAndWritableAtSixThousand) {
  Rig rig(PyramidBoard::Model::Pec9588);
  rig.write(0x6000, 0x5A);
  rig.write(0x7FFF, 0xA5);
  EXPECT_EQ(rig.peek(0x6000), 0x5A);
  EXPECT_EQ(rig.peek(0x7FFF), 0xA5);
  rig.board.reset(false);
  EXPECT_EQ(rig.peek(0x6000), 0x5A) << "软复位不清工作 RAM";
  rig.board.reset(true);
  EXPECT_EQ(rig.peek(0x6000), 0) << "上电清零";
}

}  // namespace
