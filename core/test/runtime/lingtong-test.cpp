/*
 * ------------------------------------------------------------------------
 * 名称：lingtong-test.cpp
 * 说明：验证灵童 SMART-128B 内建机型（lingtong 2M 电子盘版与 lingtong32k 32K 引导版）：真实闪存 ROM 开机从电子盘引导 SY-DOS；
 *       两个版本放入 WOZ 位流软盘后都从软盘引导 SY-DOS；PEC-586 矩阵键盘经 $4016-$4017 送键；
 *       程序 RAM 2MB，$50 布局按 2MB 折回。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-25
 * 备注：真实 ROM 在仓库的 ember-roms/lingtong/lingtong.rom（2MB 纯闪存）与 ember-roms/lingtong32k/lingtong32k.rom（32K 引导 BIOS），都没有文件头；
 *       软盘在 reference/floppy-images/灵童/DOS6.2磁盘操作系统.woz；
 *       缺它们时对应用例跳过；画面只做结构判断（有没有内容），不比较整幅像素。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <vector>

#include "../support/real-rom-support.hpp"
#include "bootstrap/machines/lingtong/lingtong.hpp"

namespace {

namespace hw = ember::contracts::hardware;
namespace rt = ember::contracts::runtime;
using ember::test::readMachineRom;
using ember::test::readReferenceFile;
using ember::test::RealRomBench;

/** 与左上角像素颜色不同的像素个数（画面上有没有内容）。 */
unsigned contentPixels(const rt::FrameImage& image) {
  unsigned total = 0;
  for (std::size_t index = 4; index + 3 < image.rgba.size(); index += 4) {
    if (!std::equal(image.rgba.begin(), image.rgba.begin() + 3, image.rgba.begin() + static_cast<std::ptrdiff_t>(index))) ++total;
  }
  return total;
}

void bootLingtong(RealRomBench& bench, std::vector<std::uint8_t> rom, const char* machine = "lingtong") {
  rt::MachineBoot boot;
  boot.machine = machine;
  boot.rom = std::move(rom);
  boot.powerOn = true;
  boot.resume = true;
  bench.runtime->bootMachine(std::move(boot));
}

TEST(Lingtong, TheRomDiskBootsSyDosFromFlash) {
  const auto rom = readMachineRom("lingtong.rom");
  if (rom.empty()) GTEST_SKIP() << "没有找到 ember-roms/lingtong/lingtong.rom";
  RealRomBench bench;
  bootLingtong(bench, rom);
  ASSERT_TRUE(bench.run(1800));
  bench.dump("lingtong-rom-dos");
  EXPECT_TRUE(bench.errors->entries.empty());
  EXPECT_EQ(bench.runtime->status().machine, "lingtong");
  EXPECT_GT(contentPixels(bench.runtime->captureFrame()), 500U) << "电子盘引导的 SY-DOS 画面上应该有内容";
}

TEST(Lingtong, TheFloppyBootsSyDos) {
  const auto rom = readMachineRom("lingtong.rom");
  const auto disk = readReferenceFile("floppy-images/灵童/DOS6.2磁盘操作系统.woz");
  if (rom.empty() || disk.empty()) GTEST_SKIP() << "没有找到 lingtong.rom 或 DOS6.2 软盘";
  RealRomBench bench;
  bootLingtong(bench, rom);
  bench.runtime->useMachine([&](hw::Machine& machine) { machine.floppyDrive(0)->insertImage(disk, false, "DOS6.2.woz"); });
  ASSERT_TRUE(bench.run(2400));
  bench.dump("lingtong-floppy-dos");
  EXPECT_TRUE(bench.errors->entries.empty());
  EXPECT_GT(contentPixels(bench.runtime->captureFrame()), 500U) << "SY-DOS 的画面上应该有内容";
}

TEST(Lingtong, TheBootBiosBootsSyDosFromTheFloppy) {
  const auto rom = readMachineRom("lingtong32k.rom");
  const auto disk = readReferenceFile("floppy-images/灵童/DOS6.2磁盘操作系统.woz");
  if (rom.empty() || disk.empty()) GTEST_SKIP() << "没有找到 lingtong32k.rom 或 DOS6.2 软盘";
  RealRomBench bench;
  bootLingtong(bench, rom, "lingtong32k");
  bench.runtime->useMachine([&](hw::Machine& machine) { machine.floppyDrive(0)->insertImage(disk, false, "DOS6.2.woz"); });
  ASSERT_TRUE(bench.run(2400));
  bench.dump("lingtong32k-floppy-dos");
  EXPECT_TRUE(bench.errors->entries.empty());
  EXPECT_EQ(bench.runtime->status().machine, "lingtong32k");
  EXPECT_GT(contentPixels(bench.runtime->captureFrame()), 500U) << "SY-DOS 的画面上应该有内容";
}

TEST(Lingtong, TheProgramRamWrapsAtTwoMegabytesNotOne) {
  ember::bootstrap::LingtongMachine machine(std::vector<std::uint8_t>(2 * 1024 * 1024, 0));
  auto& board = machine.board();
  EXPECT_EQ(board.dram().size(), 2U * 1024 * 1024);
  auto& cpu = board.cpuSide();
  /* $50 布局：$5400 选 32K 页切成四个 8K 窗口；页 32 在偏移 1MB，页 63 是最后一页，页 64 折回页 0。 */
  cpu.write(0x5000, 0x40);
  cpu.write(0x5400, 32);
  cpu.write(0x8000, 0xA5);
  cpu.write(0x5400, 63);
  cpu.write(0xE000, 0x5A);
  cpu.write(0x5400, 0);
  EXPECT_EQ(cpu.peek(0x8000).value, 0) << "偏移 1MB 不折回 0";
  cpu.write(0x5400, 64);
  EXPECT_EQ(cpu.peek(0x8000).value, 0xA5) << "页 64 按 2MB 折回页 0";
  cpu.write(0x5400, 63);
  EXPECT_EQ(cpu.peek(0xE000).value, 0x5A) << "最后一个 8K 在 2MB 顶部";
}

TEST(Lingtong, TheKeyboardMatrixResetsOnWriteFive) {
  ember::bootstrap::LingtongMachine machine(std::vector<std::uint8_t>(2 * 1024 * 1024, 0));
  auto& keyboard = machine.keyboard();
  keyboard.setKey("Enter", true);
  /* 写 5 回到第 0 行第 0 列，写 2 回列，写 7 换行；Enter 在第 2 行第 3 列。 */
  keyboard.write(0x05);
  keyboard.write(0x02);
  keyboard.write(0x07);
  keyboard.write(0x02);
  keyboard.write(0x07);
  keyboard.write(0x02);
  for (unsigned column = 0; column < 3; ++column) static_cast<void>(keyboard.read());
  EXPECT_NE(keyboard.read() & 0x02U, 0U) << "第 2 行第 3 列读得到 Enter";
}

}  /* namespace */