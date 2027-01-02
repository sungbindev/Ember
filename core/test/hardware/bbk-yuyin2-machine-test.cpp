/*
 * ------------------------------------------------------------------------
 * 名称：bbk-yuyin2-machine-test.cpp
 * 说明：步步高语音二号整机的公开接口与真实主 ROM 开机主流程测试。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-29
 * 备注：真实主 ROM 在 ember-roms/bbkyuyin2/bbkyuyin2.rom，不存在时跳过主流程。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "../support/real-rom-support.hpp"
#include "bootstrap/machines/bbk-yuyin2/bbk-yuyin2.hpp"
#include "contracts/hardware/printer-output.hpp"

namespace {

namespace hw = ember::contracts::hardware;
using ember::bootstrap::BbkYuyin2Board;
using ember::bootstrap::BbkYuyin2Machine;

std::vector<std::uint8_t> mainRom() {
  return std::vector<std::uint8_t>(BbkYuyin2Board::MAIN_ROM_SIZE, 0xEA);
}

hw::SlotCardConfig withCard(const std::string& file) {
  hw::SlotCard card;
  card.slot = 1;
  card.card = std::string(hw::CARD_ROM);
  card.file = file;
  card.rom.resize(BbkYuyin2Board::CARD_ROM_SIZE, 0xA5);
  hw::SlotCardConfig config;
  config.cards.push_back(std::move(card));
  return config;
}

/** 给整机接一台针式打印机，不保存输出页。 */
class TestPrinterOutput final : public hw::PrinterOutput {
 public:
  void outputPage(hw::PrintedPage /*page*/) override {}
  [[nodiscard]] hw::PrinterModel model() const override { return hw::PrinterModel::NinePin; }
  [[nodiscard]] hw::PrinterPaper paper() const override { return hw::PrinterPaper::Narrow; }
};

TEST(BbkYuyin2Machine, HasNoFloppyDriveTapeOrMouse) {
  BbkYuyin2Machine machine(mainRom());
  EXPECT_EQ(machine.floppyDriveCount(), 0U);
  EXPECT_EQ(machine.floppyDrive(0), nullptr);
  EXPECT_EQ(machine.tape(), nullptr);
  EXPECT_FALSE(machine.hasMouse());
}

TEST(BbkYuyin2Machine, UsesDendyTimingAndTheMachineKeyboard) {
  BbkYuyin2Machine machine(mainRom());
  EXPECT_EQ(machine.fixedRegion(), hw::Region::Dendy);
  EXPECT_NEAR(machine.framesPerSecond(),
              BbkYuyin2Machine::MASTER_CLOCK_HZ / (5.0 * 341.0 * 312.0), 0.0001);
  EXPECT_EQ(machine.padPortCount(), 2U);
  EXPECT_TRUE(machine.keyboardIsMachineInput());
}

TEST(BbkYuyin2Machine, SlotCardsReportTheRomCardIdentityWithoutCopyingItsContents) {
  BbkYuyin2Machine machine(mainRom(), nullptr, withCard("english.rom"));
  const std::vector<hw::SlotCard> cards = machine.slotCards();
  ASSERT_EQ(cards.size(), 1U);
  EXPECT_EQ(cards[0].slot, 1U);
  EXPECT_EQ(cards[0].card, hw::CARD_ROM);
  EXPECT_EQ(cards[0].file, "english.rom");
  EXPECT_TRUE(cards[0].rom.empty());
  EXPECT_NE(machine.board().slotCard().crc, 0U);
}

TEST(BbkYuyin2Machine, PrinterOccupiesTheFirstPadOnlyWhileAttached) {
  TestPrinterOutput output;
  BbkYuyin2Machine machine(mainRom(), &output);
  const std::vector<hw::PadOccupancy> occupied{{0, hw::PadOccupant::Printer}};
  EXPECT_EQ(machine.padOccupancies(), occupied);
  ASSERT_NE(machine.printer(), nullptr);
  machine.setPortDevice(hw::PORT_PARALLEL, hw::DEVICE_NONE);
  EXPECT_TRUE(machine.padOccupancies().empty());
  EXPECT_FALSE(machine.printer()->connected());
  machine.setPortDevice(hw::PORT_PARALLEL, hw::DEVICE_PRINTER);
  EXPECT_EQ(machine.padOccupancies(), occupied);
  EXPECT_TRUE(machine.printer()->connected());
}

TEST(BbkYuyin2Machine, RealRomPowersOnAndDisplaysTheMainScreen) {
  std::vector<std::uint8_t> rom = ember::test::readMachineRom("bbkyuyin2.rom");
  if (rom.size() != BbkYuyin2Board::MAIN_ROM_SIZE) {
    GTEST_SKIP() << "没有找到 ember-roms/bbkyuyin2/bbkyuyin2.rom";
  }
  BbkYuyin2Machine machine(std::move(rom));
  machine.powerOn();
  for (unsigned frame = 0; frame < 300; ++frame) machine.runFrame();
  const hw::FrameBuffer picture = machine.frame();
  ASSERT_EQ(picture.width, 256U);
  ASSERT_EQ(picture.height, 240U);
  const auto lit = std::count_if(picture.pixels.begin(), picture.pixels.end(),
                                 [](std::uint32_t pixel) { return (pixel & 0xFFFFFFU) != 0; });
  EXPECT_GT(lit, 1000) << "开机后显示主画面";
}

}  /* namespace */
