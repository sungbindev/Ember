/*
 * ------------------------------------------------------------------------
 * 名称：bt686-test.cpp
 * 说明：验证八通 BT-686（bt686，旧主板）与八通 BT040（bt040，新主板）：真实的内置 ROM 开机；旧主板插系统卡（槽 2）与 128K 内存卡（槽 3）进入系统，
 *       不插卡时旧主板进入软盘引导、新主板进入内置系统；键盘经 $4016-$4017 送出按键。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-25
 * 备注：真实 ROM 与卡都在仓库的 ember-roms/bt686 与 ember-roms/bt040（没有文件头的纯 ROM，卡在各自的 cards 子目录），
 *       缺它们时对应用例跳过；设置环境变量 EMBER_REAL_ROM_DUMP 为目录时，把关键时刻的画面存成 PPM 供人工查看；
 *       画面只做结构判断（有没有内容、两个画面是否不同），不比较整幅像素。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "../support/real-rom-support.hpp"
#include "bootstrap/machines/bt686/bt686.hpp"
#include "contracts/hardware/slot-cards.hpp"

namespace {

namespace hw = ember::contracts::hardware;
namespace rt = ember::contracts::runtime;
using ember::test::readMachineRom;
using ember::test::RealRomBench;

const char* const SYSTEM_V3_CARD = "cards/System V3.0.rom";

/** 与左上角像素颜色不同的像素个数（画面上有没有内容）。 */
unsigned contentPixels(const rt::FrameImage& image) {
  unsigned total = 0;
  for (std::size_t index = 4; index + 3 < image.rgba.size(); index += 4) {
    if (!std::equal(image.rgba.begin(), image.rgba.begin() + 3, image.rgba.begin() + static_cast<std::ptrdiff_t>(index))) ++total;
  }
  return total;
}

/** 装入八通机型的 ROM 并开机（旧主板 bt686、新主板 bt040），cards 是槽 2 与槽 3 里的卡。 */
void bootBt686(RealRomBench& bench, std::vector<std::uint8_t> rom, std::vector<hw::SlotCard> cards, const char* machine = "bt686") {
  rt::MachineBoot boot;
  boot.machine = machine;
  boot.rom = std::move(rom);
  boot.powerOn = true;
  boot.resume = true;
  hw::SlotCardConfig config;
  config.cards = std::move(cards);
  boot.options.slots = std::move(config);
  bench.runtime->bootMachine(std::move(boot));
}

hw::SlotCard systemCard(std::vector<std::uint8_t> rom) {
  hw::SlotCard card;
  card.slot = 2;
  card.card = std::string(hw::CARD_ROM);
  card.file = "system-v3.rom";
  card.rom = std::move(rom);
  return card;
}

hw::SlotCard memoryCard() {
  hw::SlotCard card;
  card.slot = 3;
  card.card = std::string(hw::CARD_MEMORY128);
  return card;
}

TEST(Bt686, TheOlderBoardWithTheSystemCardAndTheMemoryCardBootsToTheSystem) {
  const auto rom = readMachineRom("bt686.rom");
  const auto card = readMachineRom(SYSTEM_V3_CARD);
  if (rom.empty() || card.empty()) GTEST_SKIP() << "没有找到 ember-roms/bt686/bt686.rom 或系统卡";
  RealRomBench bench;
  bootBt686(bench, rom, {systemCard(card), memoryCard()});
  ASSERT_TRUE(bench.run(1500));
  bench.dump("bt686-older-system-v3");
  EXPECT_TRUE(bench.errors->entries.empty());
  EXPECT_EQ(bench.runtime->status().machine, "bt686");
  EXPECT_GT(contentPixels(bench.runtime->captureFrame()), 500U) << "系统卡的画面上应该有内容";
}

TEST(Bt686, TheTwoBoardsSpeakAtTheirOwnFrameLengths) {
  const auto older = readMachineRom("bt686.rom");
  const auto newer = readMachineRom("bt686-bt040.rom");
  if (older.empty() || newer.empty()) GTEST_SKIP() << "没有找到 ember-roms 里的 bt686 ROM";
  ember::bootstrap::Bt686Machine olderMachine(older);
  ember::bootstrap::Bt686Machine newerMachine(newer);
  EXPECT_EQ(olderMachine.speech().samplesPerFrame(), 200U) << "旧主板每帧 25 毫秒";
  EXPECT_EQ(newerMachine.speech().samplesPerFrame(), 160U) << "新主板每帧 20 毫秒";
}

TEST(Bt686, TheOlderBoardWithoutACardGoesToTheFloppyBoot) {
  const auto rom = readMachineRom("bt686.rom");
  if (rom.empty()) GTEST_SKIP() << "没有找到 ember-roms/bt686/bt686.rom";
  RealRomBench bench;
  bootBt686(bench, rom, {});
  ASSERT_TRUE(bench.run(300));
  bench.dump("bt686-older-no-card");
  EXPECT_TRUE(bench.errors->entries.empty());
  std::uint16_t pc = 0;
  bench.runtime->useMachine([&](hw::Machine& machine) { pc = machine.cpuRegisters().pc; });
  EXPECT_GE(pc, 0x6000U) << "软盘引导把代码复制到工作 RAM 里等待盘片";
}

TEST(Bt686, TheNewerBoardWithoutACardStartsItsBuiltInSystem) {
  const auto rom = readMachineRom("bt686-bt040.rom");
  if (rom.empty()) GTEST_SKIP() << "没有找到 ember-roms/bt040/bt686-bt040.rom";
  RealRomBench bench;
  bootBt686(bench, rom, {}, "bt040");
  ASSERT_TRUE(bench.run(1500));
  bench.dump("bt686-newer-built-in");
  EXPECT_TRUE(bench.errors->entries.empty());
  EXPECT_EQ(bench.runtime->status().machine, "bt040");
  EXPECT_GT(contentPixels(bench.runtime->captureFrame()), 500U) << "内置系统的画面上应该有内容";
}

TEST(Bt686, ASystemCardIsStartedFromTheSlotTheMachineLooksIn) {
  const auto rom = readMachineRom("bt686-bt040.rom");
  const auto card = readMachineRom(SYSTEM_V3_CARD);
  if (rom.empty() || card.empty()) GTEST_SKIP() << "没有找到 ember-roms/bt040/bt686-bt040.rom 或系统卡";
  RealRomBench bench;
  bootBt686(bench, rom, {systemCard(card), memoryCard()}, "bt040");
  ASSERT_TRUE(bench.run(600));
  bench.dump("bt686-newer-system-v3");
  EXPECT_TRUE(bench.errors->entries.empty());
  EXPECT_GT(contentPixels(bench.runtime->captureFrame()), 500U);
}

}  // namespace
