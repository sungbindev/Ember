/*
 * ------------------------------------------------------------------------
 * 名称：qls-test.cpp
 * 说明：验证声像卡奇老师机型：用假的磁带数据线检查下降沿的计时与中断、RAM 镜像与复位行为；
 *       用真实的 qls.rom 与真实的声像磁带验证整机开机，磁带机放出磁带后右声道的下降沿变成中断与计时，画面随磁带推进。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-31
 * 备注：真实 ROM 在 ember-roms/qls，磁带在 reference/tapes（m4a，由 FFmpeg 库解码）；缺任何一个时对应用例跳过；设置环境变量 EMBER_REAL_ROM_DUMP 为目录时，把关键时刻的画面存成 PPM 供人工查看。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "../support/plugin-test-support.hpp"
#include "../support/real-rom-support.hpp"
#include "bootstrap/machines/avcard/avcard-board.hpp"
#include "contracts/hardware/tape-deck.hpp"
#include "infra/media/disk-tape-store.hpp"

namespace {

namespace hw = ember::contracts::hardware;
using ember::bootstrap::AvcardBoard;
using ember::bootstrap::AvcardVariant;
using ember::test::firstTape;
using ember::test::readMachineRom;
using ember::test::RealRomBench;
using ember::test::FakeTapeLine;
using ember::test::RecordingIrq;

TEST(QlsBoard, FallingEdgesAccumulateTicksAndTheRegisterReadReleasesTheIrq) {
  FakeTapeLine tape;
  RecordingIrq irq;
  std::vector<std::uint8_t> prg(32768, 0xEA);
  prg[0x4000] = 0xA9;  // $C000 起是 PRG 的后 16K
  AvcardBoard board(AvcardVariant::Qls, prg, tape, irq);
  board.reset(true);
  EXPECT_EQ(tape.comparator.low, -1000);
  EXPECT_EQ(tape.comparator.high, -999);
  EXPECT_TRUE(tape.comparator.invert);
  EXPECT_EQ(tape.comparator.adaptiveMs, 0U);

  tape.edge(true, 100 * 8);  // 上升沿只累加时间（通知的单位是 1/8 个采样）
  EXPECT_FALSE(irq.active());
  EXPECT_EQ(board.tickCount(), 0);
  tape.edge(false, 50 * 8);  // 下降沿：(100+50)*1764/960 = 275，按 8 位回绕成 19，并发中断
  EXPECT_TRUE(irq.active());
  EXPECT_EQ(board.tickCount(), 19);
  EXPECT_EQ(board.sampleCount(), 0U);
  EXPECT_EQ(board.cpuSide().peek(0x9000).value, 19) << "调试 peek 不撤销中断";
  EXPECT_TRUE(irq.active());
  EXPECT_EQ(board.cpuSide().read(0x9000).value, 19);
  EXPECT_FALSE(irq.active()) << "读 $9000-$9FFF 撤销中断";

  tape.edge(true, 10 * 8);
  board.reset(false);  // 软复位清计时并撤中断
  EXPECT_EQ(board.tickCount(), 0);
  EXPECT_EQ(board.sampleCount(), 0U);
  EXPECT_FALSE(irq.active());
}

TEST(QlsBoard, TheRamMirrorsEveryKilobyteAndPowerResetClearsIt) {
  FakeTapeLine tape;
  RecordingIrq irq;
  AvcardBoard board(AvcardVariant::Qls, std::vector<std::uint8_t>(32768, 0xEA), tape, irq);
  board.reset(true);
  board.cpuSide().write(0x8000, 0x5A);
  EXPECT_EQ(board.cpuSide().read(0x8400).value, 0x5A) << "$8000-$8FFF 每 1K 镜像一次";
  EXPECT_EQ(board.cpuSide().read(0xA000).value, 0) << "$A000-$B7FF 读 0";
  EXPECT_EQ(board.cpuSide().read(0xB800).drivenMask, 0) << "$B800-$BFFF 没有映射";
  board.reset(false);
  EXPECT_EQ(board.cpuSide().read(0x8000).value, 0x5A) << "软复位保留 RAM";
  board.reset(true);
  EXPECT_EQ(board.cpuSide().read(0x8000).value, 0) << "上电清 RAM";
  board.ppuSide().write(0x0100, 0x3C);
  EXPECT_EQ(board.ppuSide().read(0x0100).value, 0x3C) << "图案区是 CHR RAM";
  EXPECT_TRUE(board.ciramControl(0x2000).enable);
  EXPECT_FALSE(board.ciramControl(0x2000).a10);
  EXPECT_TRUE(board.ciramControl(0x2400).a10) << "水平镜像";
}

TEST(QlsCard, BootsAndTheTapeDrivesTheScreen) {
  const auto rom = readMachineRom("qls.rom");
  const auto tape = firstTape();
  if (rom.empty() || tape.empty()) GTEST_SKIP() << "没有找到 qls.rom 或声像磁带";
  RealRomBench bench;
  bench.bootMachine("qls", rom);
  ASSERT_TRUE(bench.run(300));
  bench.dump("qls-0-boot");
  EXPECT_TRUE(bench.errors->entries.empty());

  ember::infra::media::DiskTapeStore store(nullptr);
  const auto tapePath = tape.u8string();
  auto source = store.open(std::string(tapePath.begin(), tapePath.end()));
  EXPECT_TRUE(source->stereo());
  bench.runtime->useMachine([&](hw::Machine& machine) {
    machine.tape()->load(std::move(source), "tape");
    machine.tape()->play();
  });
  const auto title = bench.runtime->captureFrame();
  for (int second = 1; second <= 8; ++second) {
    ASSERT_TRUE(bench.run(300));
    bench.dump("qls-play-" + std::to_string(second * 5));
  }
  EXPECT_FALSE(ember::test::sameFrame(title, bench.runtime->captureFrame())) << "磁带放出的数据线驱动了声像卡，画面应该从标题换成课文";
  EXPECT_TRUE(bench.errors->entries.empty());
}

}  // namespace