/*
 * ------------------------------------------------------------------------
 * 名称：bbk-yuyin2-board-test.cpp
 * 说明：步步高语音二号主板的程序分页、扩展卡、存储、镜像、语音、打印与存读档测试。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-29
 * 备注：主 ROM 每页的字节等于页号，卡 ROM 从 $80 起标记，便于区分两个存储区。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "bootstrap/machines/bbk-yuyin2/bbk-yuyin2-board.hpp"
#include "bootstrap/machines/bbk-yuyin2/bbk-yuyin2.hpp"
#include "shared/errors/core-error.hpp"

namespace {

namespace hw = ember::contracts::hardware;
using ember::bootstrap::BbkYuyin2Board;
using ember::bootstrap::BbkYuyin2Machine;
using ember::logic::hardware::MasterScheduler;
using ember::logic::hardware::SpeechLpc;

/** 每个 8K 页的字节都等于 base 加页号。 */
std::vector<std::uint8_t> pagedRom(std::size_t pages, std::uint8_t base) {
  std::vector<std::uint8_t> rom(pages * BbkYuyin2Board::PAGE_SIZE);
  for (std::size_t index = 0; index < rom.size(); ++index) {
    rom[index] = static_cast<std::uint8_t>(base + index / BbkYuyin2Board::PAGE_SIZE);
  }
  return rom;
}

hw::SlotCard romCard(const std::string& file, std::uint8_t base = 0x80) {
  hw::SlotCard card;
  card.slot = 1;
  card.card = std::string(hw::CARD_ROM);
  card.file = file;
  card.rom = pagedRom(BbkYuyin2Board::CARD_PAGE_COUNT, base);
  return card;
}

hw::SlotCardConfig withCards(std::vector<hw::SlotCard> cards) {
  hw::SlotCardConfig config;
  config.cards = std::move(cards);
  return config;
}

/** 记录主机送来的打印字节。 */
class RecordingParallelPort final : public hw::ParallelPort {
 public:
  void writeData(std::uint8_t value) override { bytes.push_back(value); }
  void setStrobeN(bool /*high*/) override {}
  void setSelectPrinterN(bool /*high*/) override {}
  void setLineFeedN(bool /*high*/) override {}
  void setReset(bool /*high*/) override {}
  [[nodiscard]] bool ack() const override { return true; }
  [[nodiscard]] bool paperOut() const override { return false; }
  [[nodiscard]] bool select() const override { return true; }
  [[nodiscard]] bool error() const override { return false; }
  [[nodiscard]] bool busyN() const override { return true; }
  void reset() override {}

  std::vector<std::uint8_t> bytes;
};

/** 按文件名提供卡内容的假卡目录。 */
class FakeCardSource final : public hw::CardRomSource {
 public:
  std::optional<std::vector<std::uint8_t>> load(const std::string& file) const override {
    const auto found = files.find(file);
    if (found == files.end()) return std::nullopt;
    return found->second;
  }

  std::map<std::string, std::vector<std::uint8_t>> files;
};

struct Rig {
  explicit Rig(hw::SlotCardConfig cards = {})
      : speech(scheduler, BbkYuyin2Machine::MASTER_CLOCK_HZ, SpeechLpc::Variant::Bbg),
        board(pagedRom(BbkYuyin2Board::MAIN_PAGE_COUNT, 0), speech, printer, cards) {}

  std::uint8_t peek(std::uint16_t address) { return board.cpuSide().peek(address).value; }
  void write(std::uint16_t address, std::uint8_t value) { board.cpuSide().write(address, value); }

  MasterScheduler scheduler;
  SpeechLpc speech;
  RecordingParallelPort printer;
  BbkYuyin2Board board;
};

/** 送进命令与足够的静音帧，让语音芯片开始合成。 */
void startSpeech(Rig& rig) {
  rig.write(0x5007, 0xD6);
  for (unsigned index = 0; index < 8; ++index) rig.write(0x5007, 0x00);
}

TEST(BbkYuyin2Board, PowerOnSelectsPagesZeroZeroZeroAndTheLastMainRomPage) {
  Rig rig;
  EXPECT_EQ(rig.board.page(0), 0);
  EXPECT_EQ(rig.board.page(1), 0);
  EXPECT_EQ(rig.board.page(2), 0);
  EXPECT_EQ(rig.board.page(3), BbkYuyin2Board::MAIN_PAGE_COUNT - 1);
  EXPECT_EQ(rig.peek(0x8000), 0);
  EXPECT_EQ(rig.peek(0xA000), 0);
  EXPECT_EQ(rig.peek(0xC000), 0);
  EXPECT_EQ(rig.peek(0xE000), 0x7F);
}

TEST(BbkYuyin2Board, FourWindowRegistersSelectIndependentMainRomPages) {
  Rig rig(withCards({romCard("card.rom")}));
  for (unsigned window = 0; window < BbkYuyin2Board::WINDOW_COUNT; ++window) {
    rig.write(static_cast<std::uint16_t>(0x5000 + window), static_cast<std::uint8_t>(window + 1));
  }
  EXPECT_EQ(rig.peek(0x8000), 1);
  EXPECT_EQ(rig.peek(0xA000), 2);
  EXPECT_EQ(rig.peek(0xC000), 3);
  EXPECT_EQ(rig.peek(0xE000), 4);
  EXPECT_EQ(rig.board.locate(0x8000).kind, BbkYuyin2Board::CpuLocation::Kind::MainRom);
}

TEST(BbkYuyin2Board, CardPagesEightyToFfSelectTheIndependent512KilobyteCard) {
  Rig rig(withCards({romCard("card.rom")}));
  for (const auto [page, expected] : {std::pair<std::uint8_t, std::uint8_t>{0x80, 0x80},
                                      {0xBF, 0xBF}, {0xC0, 0x80}, {0xFF, 0xBF}}) {
    rig.write(0x5000, page);
    EXPECT_EQ(rig.peek(0x8000), expected) << "页号 " << page;
    EXPECT_EQ(rig.board.locate(0x8000).kind, BbkYuyin2Board::CpuLocation::Kind::CardRom);
  }
}

TEST(BbkYuyin2Board, AnEmptyCardSlotReleasesTheProgramWindow) {
  Rig rig;
  rig.write(0x5000, 0x80);
  EXPECT_EQ(rig.board.cpuSide().read(0x8000).drivenMask, 0);
  EXPECT_EQ(rig.board.cpuSide().peek(0x8000).drivenMask, 0);
  EXPECT_EQ(rig.board.locate(0x8000).kind, BbkYuyin2Board::CpuLocation::Kind::OpenBus);
}

TEST(BbkYuyin2Board, WorkRamIsEightKilobytesAtSixThousand) {
  Rig rig;
  rig.write(0x6000, 0x12);
  rig.write(0x7FFF, 0x34);
  EXPECT_EQ(rig.peek(0x6000), 0x12);
  EXPECT_EQ(rig.peek(0x7FFF), 0x34);
  EXPECT_EQ(rig.board.workRam()[0], 0x12);
  EXPECT_EQ(rig.board.workRam()[BbkYuyin2Board::WORK_RAM_SIZE - 1], 0x34);
}

TEST(BbkYuyin2Board, CharacterRamIsEightKilobytesAtTheBottomOfThePpuSpace) {
  Rig rig;
  rig.board.videoSide().write(0x0000, 0xAA);
  rig.board.videoSide().write(0x1FFF, 0xBB);
  EXPECT_EQ(rig.board.videoSide().peek(0x0000).value, 0xAA);
  EXPECT_EQ(rig.board.videoSide().peek(0x1FFF).value, 0xBB);
  EXPECT_EQ(rig.board.characterRam()[0], 0xAA);
  EXPECT_EQ(rig.board.characterRam()[BbkYuyin2Board::CHARACTER_RAM_SIZE - 1], 0xBB);
}

TEST(BbkYuyin2Board, ControlBitOneSelectsHorizontalOrVerticalNametableMirroring) {
  Rig rig;
  rig.board.videoSide().write(0x2000, 0x11);
  rig.board.videoSide().write(0x2400, 0x22);
  EXPECT_EQ(rig.board.videoSide().peek(0x2800).value, 0x11) << "垂直镜像";
  EXPECT_EQ(rig.board.videoSide().peek(0x2C00).value, 0x22);
  EXPECT_EQ(rig.board.videoSide().peek(0x3000).value, 0x11) << "$3000 起镜像 $2000";
  rig.write(0x5027, 0x02);
  rig.board.videoSide().write(0x2000, 0x33);
  rig.board.videoSide().write(0x2800, 0x44);
  EXPECT_EQ(rig.board.videoSide().peek(0x2400).value, 0x33) << "水平镜像";
  EXPECT_EQ(rig.board.videoSide().peek(0x2C00).value, 0x44);
}

TEST(BbkYuyin2Board, MainRomAndCardSizesAreCheckedAtTheirExactBoundaries) {
  MasterScheduler scheduler;
  SpeechLpc speech(scheduler, BbkYuyin2Machine::MASTER_CLOCK_HZ, SpeechLpc::Variant::Bbg);
  RecordingParallelPort printer;
  EXPECT_THROW(BbkYuyin2Board(std::vector<std::uint8_t>(BbkYuyin2Board::MAIN_ROM_SIZE - 1),
                              speech, printer), ember::shared::CoreError);
  EXPECT_THROW(BbkYuyin2Board(std::vector<std::uint8_t>(BbkYuyin2Board::MAIN_ROM_SIZE + 1),
                              speech, printer), ember::shared::CoreError);
  hw::SlotCardConfig shortCard = withCards({romCard("short.rom")});
  shortCard.cards[0].rom.pop_back();
  EXPECT_THROW(BbkYuyin2Board(pagedRom(BbkYuyin2Board::MAIN_PAGE_COUNT, 0), speech,
                              printer, shortCard), ember::shared::CoreError);
  hw::SlotCardConfig longCard = withCards({romCard("long.rom")});
  longCard.cards[0].rom.push_back(0);
  EXPECT_THROW(BbkYuyin2Board(pagedRom(BbkYuyin2Board::MAIN_PAGE_COUNT, 0), speech,
                              printer, longCard), ember::shared::CoreError);
}

TEST(BbkYuyin2Board, StateRestoresTheSavedCardIdentityAndContentFromTheCardSource) {
  const hw::SlotCard saved = romCard("saved.rom");
  Rig rig(withCards({saved}));
  rig.write(0x5000, 0x80);
  rig.write(0x6000, 0x5A);
  hw::StateWriter writer;
  rig.board.saveState(writer);
  const std::vector<std::uint8_t> bytes = writer.take();

  auto source = std::make_shared<FakeCardSource>();
  source->files["saved.rom"] = saved.rom;
  hw::SlotCardConfig config = withCards({romCard("other.rom", 0x40)});
  config.source = source;
  Rig target(config);
  hw::StateReader reader(bytes);
  target.board.loadState(reader);
  reader.finish();
  EXPECT_TRUE(target.board.slotCard().present);
  EXPECT_EQ(target.board.slotCard().file, "saved.rom");
  EXPECT_EQ(target.board.slotCard().crc, rig.board.slotCard().crc);
  EXPECT_EQ(target.peek(0x8000), 0x80);
  EXPECT_EQ(target.peek(0x6000), 0x5A);
}

TEST(BbkYuyin2Board, StateRejectsAMissingCardOrOneWithADifferentCrc) {
  const hw::SlotCard saved = romCard("saved.rom");
  Rig rig(withCards({saved}));
  hw::StateWriter writer;
  rig.board.saveState(writer);
  const std::vector<std::uint8_t> bytes = writer.take();

  hw::SlotCardConfig missingConfig;
  missingConfig.source = std::make_shared<FakeCardSource>();
  Rig missing(missingConfig);
  hw::StateReader missingReader(bytes);
  EXPECT_THROW(missing.board.loadState(missingReader), ember::shared::CoreError);

  auto changedSource = std::make_shared<FakeCardSource>();
  changedSource->files["saved.rom"] = pagedRom(BbkYuyin2Board::CARD_PAGE_COUNT, 0x40);
  hw::SlotCardConfig changedConfig;
  changedConfig.source = changedSource;
  Rig changed(changedConfig);
  hw::StateReader changedReader(bytes);
  EXPECT_THROW(changed.board.loadState(changedReader), ember::shared::CoreError);
}

TEST(BbkYuyin2Board, SoftResetKeepsPagesStorageAndControl) {
  Rig rig;
  rig.write(0x5000, 5);
  rig.write(0x5027, 2);
  rig.write(0x6000, 0x66);
  rig.board.videoSide().write(0x0000, 0x77);
  rig.board.videoSide().write(0x2000, 0x88);
  rig.board.reset(false);
  EXPECT_EQ(rig.board.page(0), 5);
  EXPECT_EQ(rig.board.control(), 2);
  EXPECT_EQ(rig.peek(0x6000), 0x66);
  EXPECT_EQ(rig.board.videoSide().peek(0x0000).value, 0x77);
  EXPECT_EQ(rig.board.videoSide().peek(0x2000).value, 0x88);
}

TEST(BbkYuyin2Board, PrinterDataRegisterSendsEachByteToTheParallelPort) {
  Rig rig;
  rig.write(0x480F, 0x41);
  rig.write(0x480F, 0x0C);
  EXPECT_EQ(rig.printer.bytes, (std::vector<std::uint8_t>{0x41, 0x0C}));
}

TEST(BbkYuyin2Board, SpeechRegisterExchangesStatusAndDataWithTheChip) {
  Rig rig;
  EXPECT_EQ(rig.board.cpuSide().read(0x5007).value, 0x8F);
  startSpeech(rig);
  EXPECT_TRUE(rig.speech.playing());
}

TEST(BbkYuyin2Board, ControlBitZeroResetsSpeechOnlyOnARisingEdge) {
  Rig rig;
  startSpeech(rig);
  ASSERT_TRUE(rig.speech.playing());
  rig.write(0x5027, 1);
  EXPECT_FALSE(rig.speech.playing());
  EXPECT_EQ(rig.speech.pendingBytes(), 0U);

  startSpeech(rig);
  ASSERT_TRUE(rig.speech.playing());
  rig.write(0x5027, 1);
  EXPECT_TRUE(rig.speech.playing()) << "保持高电平不复位";
  rig.write(0x5027, 0);
  EXPECT_TRUE(rig.speech.playing()) << "下降沿不复位";
  rig.write(0x5027, 1);
  EXPECT_FALSE(rig.speech.playing()) << "下一个上升沿再次复位";
}

}  /* namespace */
