/*
 * ------------------------------------------------------------------------
 * 名称：yuxing-early-test.cpp
 * 说明：验证裕兴早期学习机（486 的 V4.0C 卡、586 的 V5 卡、BS2in1 卡）：三个机型的真实 ROM 开机出现菜单画面；
 *       BS2in1 的 BASIC 版本开关两档各进对应系统，BS PLUS 显示完整中英文开机文字；
 *       486 插“打字专家”卡后 DIR 列文件、EXEC\DZ 运行芯片程序；586 五笔卡的词组、学习、竞赛与三字练习。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-28
 * 备注：真实 ROM 在仓库的 ember-roms（没有文件头的纯 ROM），缺它们时对应用例跳过；
 *       设置环境变量 EMBER_REAL_ROM_DUMP 为目录时把画面存成 PPM 供人工查看；画面只做结构判断。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "../support/real-rom-support.hpp"
#include "bootstrap/machines/yuxing-early/yuxing-early-board.hpp"
#include "logic/hardware/floppy-drive/standard-floppy-drive.hpp"
#include "logic/hardware/scheduler/master-scheduler.hpp"
#include "shared/errors/core-error.hpp"

namespace {

namespace rt = ember::contracts::runtime;
namespace hw = ember::contracts::hardware;
using ember::test::readMachineRom;
using ember::test::RealRomBench;

/** 与左上角像素颜色不同的像素个数（画面上有没有内容）。 */
unsigned contentPixels(const rt::FrameImage& image) {
  unsigned total = 0;
  for (std::size_t index = 4; index + 3 < image.rgba.size(); index += 4) {
    if (image.rgba[index] != image.rgba[0] || image.rgba[index + 1] != image.rgba[1] || image.rgba[index + 2] != image.rgba[2]) ++total;
  }
  return total;
}

/** 三个早期机型的 ROM 文件、机型标识与开机画面最少内容像素。
 *  真机行为：486/BS2 开机直接进 BASIC（横幅+版权+剩余字节+提示符，内容较少）；
 *  586 开机动画后是功能网格简介页（整屏网格，内容多，任意键进 BASIC）。
 *  BS2 的 BS.2A 档开机是 COMPUTER/OPERATOR 面板画面（框线+彩色网格+功能键行）。 */
class YuxingEarlyRoms : public ::testing::TestWithParam<std::tuple<const char*, const char*, unsigned>> {};

TEST_P(YuxingEarlyRoms, BootsToAScreenWithContentAndNoErrors) {
  const auto [file, machine, minPixels] = GetParam();
  const auto rom = readMachineRom(file);
  if (rom.empty()) GTEST_SKIP() << "没有找到 ember-roms/" << file;
  RealRomBench bench;
  bench.bootMachine(machine, rom);
  ASSERT_TRUE(bench.run(600));
  bench.dump(std::string(file) + "-0-boot");
  EXPECT_TRUE(bench.errors->entries.empty());
  EXPECT_EQ(bench.runtime->status().machine, machine);
  if (minPixels > 0) EXPECT_GT(contentPixels(bench.runtime->captureFrame()), minPixels);
}

INSTANTIATE_TEST_SUITE_P(Roms, YuxingEarlyRoms,
                         ::testing::Values(std::make_tuple("yuxing486.rom", "yuxing486", 100U), std::make_tuple("yuxing586.rom", "yuxing586", 1000U), std::make_tuple("yuxingbs2.rom", "yuxingbs2", 1000U)));

/** BS PLUS 开机中文“裕兴机械电子研究所”和“字节剩余”的 16x16 点阵，位 15 是最左像素。 */
static constexpr std::array<std::array<std::uint16_t, 16>, 13> kExpectedGlyphs{{
    {  /* 裕 */
        0x2110, 0x1110, 0x1208, 0xFC44, 0x0840, 0x10A0, 0x10A0, 0x3510, 0x5A08, 0x97FC, 0x1208, 0x1208, 0x1208, 0x1208, 0x13F8, 0x1208},
    {  /* 兴 */
        0x0200, 0x0208, 0x2108, 0x1110, 0x1910, 0x0920, 0x0020, 0x0044, 0xFFFE, 0x0000, 0x0000, 0x0440, 0x0C20, 0x1018, 0x200C, 0x4004},
    {  /* 机 */
        0x1000, 0x1010, 0x11F8, 0x1110, 0xFD10, 0x1110, 0x3110, 0x3910, 0x5510, 0x5110, 0x9110, 0x1110, 0x1112, 0x1212, 0x140E, 0x1800},
    {  /* 械 */
        0x1020, 0x1028, 0x1024, 0x17FE, 0xFC20, 0x12A0, 0x32A0, 0x3AA4, 0x57E4, 0x52A8, 0x92A8, 0x1290, 0x14B0, 0x1852, 0x108A, 0x1306},
    {  /* 电 */
        0x0200, 0x0200, 0x0210, 0x7FF8, 0x4210, 0x4210, 0x7FF0, 0x4210, 0x4210, 0x7FF0, 0x4210, 0x0200, 0x0204, 0x0204, 0x01FC, 0x0000},
    {  /* 子 */
        0x0000, 0x3FF0, 0x0010, 0x0020, 0x0040, 0x0180, 0x0104, 0xFFFE, 0x0100, 0x0100, 0x0100, 0x0100, 0x0100, 0x0100, 0x0500, 0x0200},
    {  /* 研 */
        0x0808, 0xFDFC, 0x1088, 0x1088, 0x2088, 0x2088, 0x7C88, 0xA7FE, 0x2488, 0x2488, 0x2488, 0x2508, 0x3D08, 0x2208, 0x0408, 0x0008},
    {  /* 究 */
        0x0200, 0x0100, 0x7FFE, 0x4442, 0x8834, 0x1210, 0x0220, 0x3FF0, 0x0220, 0x0220, 0x0420, 0x0420, 0x0822, 0x0822, 0x101E, 0x6000},
    {  /* 所 */
        0x0208, 0x071C, 0x38E0, 0x2080, 0x2080, 0x3E84, 0x22FE, 0x2288, 0x2288, 0x3E88, 0x2288, 0x2088, 0x2108, 0x4208, 0x8408, 0x0008},
    {  /* 字 */
        0x0200, 0x0100, 0x3FFC, 0x2004, 0x4008, 0x1FE0, 0x0040, 0x0080, 0x0104, 0xFFFE, 0x0100, 0x0100, 0x0100, 0x0100, 0x0500, 0x0200},
    {  /* 节 */
        0x0440, 0x0444, 0xFFFE, 0x0440, 0x0448, 0x7FFC, 0x0208, 0x0208, 0x0208, 0x0208, 0x0248, 0x0228, 0x0210, 0x0200, 0x0200, 0x0200},
    {  /* 剩 */
        0x0384, 0x3C04, 0x0484, 0xFFD4, 0x0414, 0x1514, 0x75D4, 0x1514, 0x75D4, 0x0C14, 0x1614, 0x2594, 0x4484, 0x0404, 0x0414, 0x0408},
    {  /* 余 */
        0x0100, 0x0100, 0x0280, 0x0440, 0x0820, 0x1010, 0x2FEE, 0xC104, 0x0110, 0x3FF8, 0x0100, 0x0920, 0x1918, 0x210C, 0x4504, 0x0200},
}};

/* BS2 的 BS PLUS 档（BASIC 版本开关=1）：开机直接进 F BASIC。
   画面逐像素包含“裕兴机械电子研究所”和“字节剩余”，不能只检查内容像素数量。 */
TEST(YuxingEarlyCardExec, YuxingBs2PlusBootsToBasicBanner) {
  const auto rom = readMachineRom("yuxingbs2.rom");
  if (rom.empty()) GTEST_SKIP() << "没有找到 ember-roms/yuxingbs2.rom";
  RealRomBench bench;
  rt::MachineBoot boot;
  boot.machine = "yuxingbs2";
  boot.rom = rom;
  boot.powerOn = true;
  boot.resume = true;
  boot.options.basicVersion = 1;
  bench.runtime->bootMachine(std::move(boot));
  ASSERT_TRUE(bench.run(600));
  bench.dump("yuxingbs2-plus-boot");
  EXPECT_TRUE(bench.errors->entries.empty());
  const auto frame = bench.runtime->captureFrame();
  EXPECT_GT(contentPixels(frame), 100U);
  const std::size_t background = 0;
  const std::size_t asciiForeground = (32U * frame.width + 16U) * 4;
  auto checkGlyph = [&](unsigned glyph, unsigned left, unsigned top) {
    for (unsigned y = 0; y < 16; ++y) {
      for (unsigned x = 0; x < 16; ++x) {
        const std::size_t pixel = (static_cast<std::size_t>(top + y) * frame.width + left + x) * 4;
        const bool foreground = frame.rgba[pixel] != frame.rgba[background] || frame.rgba[pixel + 1] != frame.rgba[background + 1] || frame.rgba[pixel + 2] != frame.rgba[background + 2];
        const bool expected = (kExpectedGlyphs[glyph][y] & (0x8000U >> x)) != 0;
        EXPECT_EQ(foreground, expected) << "字模 " << glyph << "，像素 " << x << "," << y;
        if (foreground && expected) {
          EXPECT_EQ(frame.rgba[pixel], frame.rgba[asciiForeground]) << "中文与 ASCII 前景色一致";
          EXPECT_EQ(frame.rgba[pixel + 1], frame.rgba[asciiForeground + 1]) << "中文与 ASCII 前景色一致";
          EXPECT_EQ(frame.rgba[pixel + 2], frame.rgba[asciiForeground + 2]) << "中文与 ASCII 前景色一致";
        }
      }
    }
  };
  for (unsigned index = 0; index < 9; ++index) checkGlyph(index, 16 + index * 16, 40);
  for (unsigned index = 0; index < 4; ++index) checkGlyph(9 + index, 56 + index * 16, 56);
}

/* 中文名称表页 1 位 5 选择字库低/高位平面，字模只送 PPU 低位平面；
   ASCII 不受该位影响，仍分别读取标准低位和高位平面。 */
TEST(YuxingEarlyCardExec, YuxingBs2PlusSelectsTheChinesePlaneFromTheNameTableCode) {
  using ember::bootstrap::YuxingEarlyBoard;
  std::vector<std::uint8_t> rom(YuxingEarlyBoard::ROM_SIZE_V486, 0);
  const std::size_t fontBase = rom.size() - YuxingEarlyBoard::FONT_SIZE;
  rom[fontBase + 0x1460] = 0xA0;
  rom[fontBase + 0x1468] = 0xA1;
  rom[fontBase + 0x16E90] = 0x11;
  rom[fontBase + 0x16E98] = 0xE9;
  rom[fontBase + 0x138D0] = 0x93;
  rom[fontBase + 0x138D8] = 0x22;
  YuxingEarlyBoard board(std::move(rom), YuxingEarlyBoard::Variant::BS2, 1);
  auto readPlanes = [&board](std::uint16_t address, std::uint8_t low, std::uint8_t high, std::uint16_t pattern) {
    board.videoSide().write(address, low);
    board.videoSide().write(address + 0x400U, high);
    board.videoSide().read(address);
    board.videoSide().read(0x23C0);
    const std::uint8_t first = board.videoSide().read(pattern).value;
    const std::uint8_t second = board.videoSide().read(pattern + 8U).value;
    return std::array<std::uint8_t, 2>{first, second};
  };
  EXPECT_EQ(readPlanes(0x2082, 0x46, 0x01, 0x1460), (std::array<std::uint8_t, 2>{0xA0, 0xA1}));
  EXPECT_EQ(readPlanes(0x20A2, 0xE9, 0xB6, 0x1E90), (std::array<std::uint8_t, 2>{0xE9, 0x00}));
  EXPECT_EQ(readPlanes(0x20C2, 0x8D, 0x93, 0x18D0), (std::array<std::uint8_t, 2>{0x93, 0x00}));
}

/* 拨动 BS2 的 BASIC 版本开关：通电时设完档位硬复位，画面从 BS.2A 的 COMPUTER/OPERATOR
   面板变成 BS PLUS 的 F BASIC 横幅；状态里的开关有无与档位跟着变。 */
TEST(YuxingEarlyCardExec, YuxingBs2SwitchChangesBasicAfterHardReset) {
  const auto rom = readMachineRom("yuxingbs2.rom");
  if (rom.empty()) GTEST_SKIP() << "没有找到 ember-roms/yuxingbs2.rom";
  RealRomBench bench;
  bench.bootMachine("yuxingbs2", rom);
  ASSERT_TRUE(bench.run(300));
  EXPECT_TRUE(bench.runtime->status().basicVersionSwitch);
  EXPECT_EQ(bench.runtime->status().basicVersion, 0);
  const auto bs2a = bench.runtime->captureFrame();
  bench.runtime->setBasicVersion(1);
  EXPECT_EQ(bench.runtime->status().basicVersion, 1);
  bench.runtime->reset(rt::ResetKind::Hard);
  ASSERT_TRUE(bench.run(600));
  bench.dump("yuxingbs2-switched-plus");
  const auto plus = bench.runtime->captureFrame();
  EXPECT_TRUE(bench.errors->entries.empty());
  EXPECT_FALSE(ember::test::sameFrame(bs2a, plus)) << "断电重开后按新半区取复位向量，进另一档 BASIC";
  EXPECT_GT(contentPixels(plus), 100U);
}

/* 486 插上“打字专家”卡：开机进 BASIC，DIR 列出卡上文件，EXEC\DZ 运行芯片程序。
   EXEC 的命令名是 “EXEC\”（反斜杠是命令的一部分，无空格），后面跟文件名。
   程序跑起来的判据：画面从 DIR 列表变成程序主菜单（内容像素显著增多），且全程无错误。 */
TEST(YuxingEarlyCardExec, Yuxing486DirThenExecRunsTheCardProgram) {
  const auto rom = readMachineRom("yuxing486.rom");
  const auto card = readMachineRom("cards/打字专家.rom");
  if (rom.empty() || card.empty()) GTEST_SKIP() << "没有找到 ember-roms 的 yuxing486.rom 或 cards/打字专家.rom";
  RealRomBench bench;
  bench.bootMachineWithCard("yuxing486", rom, 1, card);
  ASSERT_TRUE(bench.run(120));
  for (const char* key : {"KeyD", "KeyI", "KeyR", "Enter"}) bench.tap(key, 6, 20);
  ASSERT_TRUE(bench.run(240));
  bench.dump("yuxing486-card-dir");
  const auto listing = bench.runtime->captureFrame();
  EXPECT_GT(contentPixels(listing), 100U);
  for (const char* key : {"KeyE", "KeyX", "KeyE", "KeyC", "Backslash", "KeyD", "KeyZ", "Enter"}) bench.tap(key, 6, 12);
  ASSERT_TRUE(bench.run(300));
  bench.dump("yuxing486-card-exec");
  const auto program = bench.runtime->captureFrame();
  EXPECT_TRUE(bench.errors->entries.empty());
  EXPECT_FALSE(ember::test::sameFrame(listing, program));
  EXPECT_GT(contentPixels(program), 1500U);
}

/* 486 开机进 BASIC 后按 F5 切到 BG GRAPHIC 环境（bank0 的 COMPUTER/OPERATOR 面板）：
   画面从 BASIC 横幅变成整屏面板（内容像素显著增多），主板切到 bank0（reg4800=0），全程无错误。
   F5 路径在 vblank 同步后走一段固定周期数到 $C436 开 NMI，NTSC 帧长让它落在渲染区，
   中断向量装好后才进 NMI；PAL 帧长会让它在 vblank 里提前触发 NMI 跑飞复位回 BASIC。 */
TEST(YuxingEarlyCardExec, Yuxing486F5EntersTheBgGraphicEnvironment) {
  const auto rom = readMachineRom("yuxing486.rom");
  if (rom.empty()) GTEST_SKIP() << "没有找到 ember-roms/yuxing486.rom";
  RealRomBench bench;
  bench.bootMachine("yuxing486", rom);
  ASSERT_TRUE(bench.run(600));
  const auto basic = bench.runtime->captureFrame();
  bench.tap("F5", 6, 20);
  ASSERT_TRUE(bench.run(300));
  bench.dump("yuxing486-f5-bg");
  const auto bg = bench.runtime->captureFrame();
  EXPECT_TRUE(bench.errors->entries.empty());
  EXPECT_FALSE(ember::test::sameFrame(basic, bg));
  EXPECT_GT(contentPixels(bg), 5000U);
  bench.runtime->inspect([](rt::DebugContext& context) {
    for (const auto& field : context.debugger.readState("board")) {
      if (field.name == "reg4800") EXPECT_EQ(field.value, 0) << "F5 后应切到 bank0 的 BG 环境";
    }
  });
}

/* 586 的多功能菜单：开机网格简介页按空格进 BASIC，BASIC 里按 F5 调出
   “多种功能菜单”（1.FBASIC … 9.扩展功能），画面从提示符变成整屏菜单。 */
TEST(YuxingEarlyCardExec, Yuxing586F5OpensTheFunctionMenu) {
  const auto rom = readMachineRom("yuxing586.rom");
  if (rom.empty()) GTEST_SKIP() << "没有找到 ember-roms 的 yuxing586.rom";
  RealRomBench bench;
  bench.bootMachine("yuxing586", rom);
  ASSERT_TRUE(bench.run(600));
  bench.tap("Space", 6, 30);
  ASSERT_TRUE(bench.run(120));
  bench.dump("yuxing586-basic");
  const auto basic = bench.runtime->captureFrame();
  bench.tap("F5", 6, 30);
  ASSERT_TRUE(bench.run(240));
  bench.dump("yuxing586-f5-menu");
  const auto menu = bench.runtime->captureFrame();
  EXPECT_TRUE(bench.errors->entries.empty());
  EXPECT_FALSE(ember::test::sameFrame(basic, menu));
  EXPECT_GT(contentPixels(menu), 2000U);
}

/* 586 插“五笔大赛3合1”卡：BASIC 里按 F5 出菜单，第 7 项（打字游戏）检测卡末页 $FA90='F'
   后进卡上的 LETTERS INVADE 选关画面，按 1 选第一关开始下落字母的游戏。 */
TEST(YuxingEarlyCardExec, Yuxing586TypingGameCardRunsFromTheMenu) {
  const auto rom = readMachineRom("yuxing586.rom");
  const auto card = readMachineRom("cards/五笔大赛3合1.rom");
  if (rom.empty() || card.empty()) GTEST_SKIP() << "没有找到 ember-roms 的 yuxing586.rom 或 cards/五笔大赛3合1.rom";
  RealRomBench bench;
  bench.bootMachineWithCard("yuxing586", rom, 1, card);
  ASSERT_TRUE(bench.run(600));
  bench.tap("Space", 6, 30);
  ASSERT_TRUE(bench.run(120));
  bench.tap("F5", 6, 30);
  ASSERT_TRUE(bench.run(240));
  const auto menu = bench.runtime->captureFrame();
  bench.tap("Digit7", 6, 30);
  ASSERT_TRUE(bench.run(300));
  bench.dump("yuxing586-card-levels");
  const auto levels = bench.runtime->captureFrame();
  EXPECT_FALSE(ember::test::sameFrame(menu, levels));
  EXPECT_GT(contentPixels(levels), 5000U) << "选关画面（边框、标题、关卡列表）";
  bench.tap("Digit1", 6, 30);
  ASSERT_TRUE(bench.run(300));
  bench.dump("yuxing586-card-play");
  const auto play = bench.runtime->captureFrame();
  EXPECT_TRUE(bench.errors->entries.empty());
  EXPECT_FALSE(ember::test::sameFrame(levels, play));
  EXPECT_GT(contentPixels(play), 5000U) << "游戏画面（计分栏、下落字母、底部字块）";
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

/* 插着扩展芯片存档，之后不带芯片开机再读档：芯片按存档插回插座（内容从卡目录读回），
   slotCards 报告文件名；卡目录里没有这张卡时读档被拒绝。 */
TEST(YuxingEarlyCardExec, LoadingAStatePutsTheChipBackFromTheCardSource) {
  const auto rom = readMachineRom("yuxing586.rom");
  const auto card = readMachineRom("cards/五笔大赛3合1.rom");
  if (rom.empty() || card.empty()) GTEST_SKIP() << "没有找到 ember-roms 的 yuxing586.rom 或 cards/五笔大赛3合1.rom";
  RealRomBench bench;
  bench.bootMachineWithCard("yuxing586", rom, 1, card);
  ASSERT_TRUE(bench.run(120));
  const auto saved = bench.runtime->exportState();

  auto source = std::make_shared<FakeCardSource>();
  source->files["card.rom"] = card;
  rt::MachineBoot boot;
  boot.machine = "yuxing586";
  boot.rom = rom;
  boot.powerOn = true;
  boot.resume = true;
  hw::SlotCardConfig slots;
  slots.source = source;
  boot.options.slots = std::move(slots);
  bench.runtime->bootMachine(std::move(boot));
  ASSERT_TRUE(bench.run(60));
  bench.runtime->useMachine([](hw::Machine& machine) { EXPECT_TRUE(machine.slotCards().empty()) << "这次开机没有插芯片"; });
  bench.runtime->importState(saved);
  bench.runtime->useMachine([&](hw::Machine& machine) {
    const auto cards = machine.slotCards();
    ASSERT_EQ(cards.size(), 1U) << "读档把芯片插回插座";
    EXPECT_EQ(cards[0].slot, 1U);
    EXPECT_EQ(cards[0].file, "card.rom");
    EXPECT_EQ(cards[0].rom, card);
  });

  /* 卡目录里没有这张卡：读档被拒绝。 */
  rt::MachineBoot bare;
  bare.machine = "yuxing586";
  bare.rom = rom;
  bare.powerOn = true;
  bare.resume = true;
  bare.options.slots = hw::SlotCardConfig{};
  bench.runtime->bootMachine(std::move(bare));
  ASSERT_TRUE(bench.run(60));
  EXPECT_THROW(bench.runtime->importState(saved), ember::shared::CoreError);
}

/* BS2in1 真机没有扩展芯片插座：即便开机配置里带了槽 1 的 ROM 卡也忽略，slotCards 为空。 */
TEST(YuxingEarlyCardExec, YuxingBs2HasNoChipSocketAndIgnoresChipCards) {
  const auto rom = readMachineRom("yuxingbs2.rom");
  if (rom.empty()) GTEST_SKIP() << "没有找到 ember-roms/yuxingbs2.rom";
  RealRomBench bench;
  bench.bootMachineWithCard("yuxingbs2", rom, 1, std::vector<std::uint8_t>(128 * 1024, 0x5A));
  ASSERT_TRUE(bench.run(120));
  bench.runtime->useMachine([](hw::Machine& machine) { EXPECT_TRUE(machine.slotCards().empty()) << "BS2in1 没有扩展芯片插座，芯片卡被忽略"; });
}

/* 486/586 读档后键盘仍能输入：进 BASIC 存档，读档后敲一个键，画面要有变化（输入生效）。 */
TEST(YuxingEarlyCardExec, KeyboardStillWorksAfterLoadingAState) {
  for (const char* machine : {"yuxing486", "yuxing586"}) {
    const auto rom = readMachineRom(std::string(machine) + ".rom");
    if (rom.empty()) GTEST_SKIP() << "没有找到 ember-roms/" << machine << ".rom";
    RealRomBench bench;
    bench.bootMachine(machine, rom);
    ASSERT_TRUE(bench.run(2400));
    bench.tap("Enter", 8, 24);
    ASSERT_TRUE(bench.run(600));
    if (std::string(machine) == "yuxing586") { bench.tap("Space", 8, 30); ASSERT_TRUE(bench.run(300)); }
    bench.runtime->saveState("a");
    bench.runtime->loadState("a");
    ASSERT_TRUE(bench.run(60));
    const auto before = bench.runtime->captureFrame();
    bench.tap("KeyA", 8, 24);
    ASSERT_TRUE(bench.run(120));
    const auto after = bench.runtime->captureFrame();
    EXPECT_TRUE(bench.errors->entries.empty()) << machine;
    EXPECT_FALSE(ember::test::sameFrame(before, after)) << machine << " 读档后敲 A 应出现在画面上";
  }
}

/* 按着 Ctrl 存档（Ctrl+1）、松开后按着 Alt 读档（Alt+1）：读档恢复的 BIOS 状态里 Ctrl 按着，
   硬件要先补报 Ctrl 的松开码再报 Alt，否则 Ctrl 在 BIOS 里卡住，之后的字母全变成控制码。
   用 586（XT 键盘、名称表存字符码）核对：读档后敲 HI 回车，画面上要真有 “HI”。 */
TEST(YuxingEarlyCardExec, ModifierHeldAtSaveTimeDoesNotStickAfterLoading) {
  const auto rom = readMachineRom("yuxing586.rom");
  if (rom.empty()) GTEST_SKIP() << "没有找到 ember-roms/yuxing586.rom";
  RealRomBench bench;
  bench.bootMachine("yuxing586", rom);
  ASSERT_TRUE(bench.run(600));
  bench.tap("Space", 8, 30);
  ASSERT_TRUE(bench.run(300));
  bench.runtime->sendInput(hw::KeyInput{"ControlLeft", true});
  ASSERT_TRUE(bench.run(30));
  bench.runtime->saveState("a");
  bench.runtime->sendInput(hw::KeyInput{"ControlLeft", false});
  ASSERT_TRUE(bench.run(60));
  bench.runtime->sendInput(hw::KeyInput{"AltLeft", true});
  ASSERT_TRUE(bench.run(10));
  bench.runtime->loadState("a");
  ASSERT_TRUE(bench.run(60));
  bench.runtime->sendInput(hw::KeyInput{"AltLeft", false});
  ASSERT_TRUE(bench.run(60));
  for (const char* code : {"KeyH", "KeyI", "Enter"}) bench.tap(code, 8, 24);
  ASSERT_TRUE(bench.run(120));
  std::string screen;
  bench.runtime->inspect([&](rt::DebugContext& ctx) {
    std::uint8_t nt[2048] = {};
    ctx.debugger.readMemory("board.nametable", 0, nt);
    for (unsigned i = 0; i < 0x3c0; ++i) screen += nt[i] >= 0x20 && nt[i] < 0x7f ? static_cast<char>(nt[i]) : ' ';
  });
  EXPECT_TRUE(bench.errors->entries.empty());
  EXPECT_NE(screen.find("HI"), std::string::npos) << "读档松开 Alt 后敲的 HI 应上屏，而不是变成 Ctrl 组合控制码";
}

/* V586 的工作 RAM 与 C 型主板同规则但接 16K：页号取 reg5500 位 0-1 按容量回绕（0/2、1/3 镜像），
   写非 $00 值更新页锁存（$04 选第 0 页），写 $00（NMI 取字模借用窗口）保持上页。
   菜单初始化 $8D 与方向键 $07 同页（B010）；WPS 编辑/存盘/读盘 $04 同第 0 页、
   清文档 $05 在第 1 页互不清掉（B014）。 */
TEST(YuxingEarlyCardExec, Yuxing586WorkRamPageLatchSelectsZeroPageOn04) {
  using ember::bootstrap::YuxingEarlyBoard;
  YuxingEarlyBoard board(std::vector<std::uint8_t>(YuxingEarlyBoard::ROM_SIZE_V586, 0), YuxingEarlyBoard::Variant::V586);
  board.cpuSide().write(0x5500, 0x04);
  board.cpuSide().write(0x6000, 0x5A);
  EXPECT_EQ(board.registers().workPage, 0U) << "$04 选第 0 页";
  board.cpuSide().write(0x5500, 0x05);
  EXPECT_EQ(board.cpuSide().read(0x6000).value, 0x00) << "$04 与 $05 是不同页";
  board.cpuSide().write(0x6000, 0xA6);
  board.cpuSide().write(0x5500, 0x07);
  EXPECT_EQ(board.cpuSide().read(0x6000).value, 0xA6) << "$05 与 $07 同页（16K 位 1 回绕）";
  board.cpuSide().write(0x5500, 0x8D);
  EXPECT_EQ(board.cpuSide().read(0x6000).value, 0xA6) << "$8D 与 $07 同页（菜单初始化与方向键）";
  board.cpuSide().write(0x5500, 0x00);
  EXPECT_EQ(board.cpuSide().read(0x6000).value, 0xA6) << "写 $00 保持上页（NMI 取字模）";
  board.cpuSide().write(0x5500, 0x04);
  EXPECT_EQ(board.cpuSide().read(0x6000).value, 0x5A) << "再写 $04 回第 0 页";

  YuxingEarlyBoard board486(std::vector<std::uint8_t>(YuxingEarlyBoard::ROM_SIZE_V486, 0), YuxingEarlyBoard::Variant::V486);
  board486.cpuSide().write(0x5500, 0x01);
  board486.cpuSide().write(0x6000, 0x5A);
  board486.cpuSide().write(0x5500, 0x03);
  EXPECT_EQ(board486.cpuSide().read(0x6000).value, 0x00) << "V486 的第 1 页与第 3 页不镜像";
}

/* $5555 是 reg5500 的别名（$5000-$57FF 全段）：WPS 存盘恢复与五笔交接都写 $5555。 */
TEST(YuxingEarlyCardExec, Yuxing586Register5555IsAnAliasOfRegister5500) {
  using ember::bootstrap::YuxingEarlyBoard;
  YuxingEarlyBoard board(std::vector<std::uint8_t>(YuxingEarlyBoard::ROM_SIZE_V586, 0), YuxingEarlyBoard::Variant::V586);
  board.cpuSide().write(0x5555, 0x07);
  EXPECT_EQ(board.registers().reg5500, 0x07) << "$5555 写入 reg5500";
  EXPECT_TRUE(board.registers().chipWindow);
  EXPECT_EQ(board.registers().workPage, 3U);
}

/* V586 的软驱口（WPS 芯片使用，与后期裕兴同接法）：$4201 写 DOR（位 4 开马达），
   $4304 读主状态；别名组 $4254 是 DOR、$4364 是主状态；486 不接软驱，写 $4201 无效。 */
TEST(YuxingEarlyCardExec, Yuxing586FloppyPortsDriveTheMotorAndStatus) {
  using ember::bootstrap::YuxingEarlyBoard;
  namespace lh = ember::logic::hardware;
  class NoInterrupts final : public ember::contracts::hardware::InterruptSink {
   public:
    void raise(std::uint8_t) override {}
  };
  lh::MasterScheduler scheduler;
  NoInterrupts interrupts;
  lh::StandardFloppyDrive drive;
  lh::FdcUpd765 fdc(scheduler, interrupts, 0, 64, 91);
  fdc.attachDrive(0, &drive);
  fdc.reset(true);
  YuxingEarlyBoard board(std::vector<std::uint8_t>(YuxingEarlyBoard::ROM_SIZE_V586, 0), YuxingEarlyBoard::Variant::V586, 0, &fdc);
  board.cpuSide().write(0x4201, 0x1C);
  EXPECT_EQ(fdc.peekRegister(2), 0x1C) << "写 $4201 进 DOR";
  EXPECT_TRUE(drive.motorRunning()) << "DOR 位 4 开马达";
  EXPECT_EQ(board.cpuSide().read(0x4304).value & 0x80U, 0x80U) << "主状态就绪";
  EXPECT_EQ(board.cpuSide().read(0x4254).value, 0x1C) << "别名 $4254 读回 DOR";
  EXPECT_EQ(board.cpuSide().read(0x4364).value & 0x80U, 0x80U) << "别名 $4364 读主状态";
  board.cpuSide().write(0x4254, 0x0C);
  EXPECT_EQ(fdc.peekRegister(2), 0x0C) << "别名 $4254 写 DOR";
  /* 486 不接软驱：写 $4201 不进 DOR。 */
  YuxingEarlyBoard board486(std::vector<std::uint8_t>(YuxingEarlyBoard::ROM_SIZE_V486, 0), YuxingEarlyBoard::Variant::V486, 0, &fdc);
  board486.cpuSide().write(0x4201, 0x1C);
  EXPECT_EQ(fdc.peekRegister(2), 0x0C) << "486 写 $4201 无效，DOR 不变";
}

/* 每 30 帧检查一次，画面连续 90 帧不变才算这一页加载完成。 */
bool waitForStableFrame(RealRomBench& bench, unsigned maxFrames = 1800) {
  auto previous = bench.runtime->captureFrame();
  unsigned stable = 0;
  for (unsigned elapsed = 0; elapsed < maxFrames; elapsed += 30) {
    EXPECT_TRUE(bench.run(30));
    auto current = bench.runtime->captureFrame();
    stable = ember::test::sameFrame(previous, current) ? stable + 30 : 0;
    if (stable >= 90) return true;
    previous = std::move(current);
  }
  return false;
}

/* 五笔卡（芯片备份 五笔大赛3in1.rom 原样转换）：F9 词组、F10 学习、F11 竞赛都应进入各自的程序。 */
TEST(YuxingEarlyCardExec, Yuxing586WubiCardRunsExpansionPrograms) {
  const auto rom = readMachineRom("yuxing586.rom");
  const auto card = readMachineRom("cards/五笔大赛3合1.rom");
  if (rom.empty() || card.empty()) GTEST_SKIP() << "没有找到 ember-roms 的 yuxing586.rom 或 cards/五笔大赛3合1.rom";
  RealRomBench bench;
  bench.bootMachineWithCard("yuxing586", rom, 1, card);
  ASSERT_TRUE(bench.run(600));
  bench.tap("Space", 6, 30);
  ASSERT_TRUE(bench.run(120));
  bench.tap("F8", 6, 30);
  ASSERT_TRUE(waitForStableFrame(bench));
  bench.tap("Space", 6, 30);
  ASSERT_TRUE(waitForStableFrame(bench));
  bench.tap("F8", 6, 30);
  ASSERT_TRUE(waitForStableFrame(bench));
  const auto basic = bench.runtime->captureFrame();
  const auto saved = bench.runtime->exportState();

  const std::array<const char*, 3> keys{"F9", "F10", "F11"};
  std::array<rt::FrameImage, 3> frames;
  std::array<hw::CpuRegisters, 3> cpus;
  for (std::size_t index = 0; index < keys.size(); ++index) {
    bench.runtime->importState(saved);
    bench.tap(keys[index], 6, 30);
    ASSERT_TRUE(waitForStableFrame(bench)) << keys[index] << " 的扩展程序没有加载完成";
    frames[index] = bench.runtime->captureFrame();
    bench.runtime->useMachine([&](hw::Machine& machine) { cpus[index] = machine.cpuRegisters(); });
    bench.dump(std::string("yuxing586-wubi-") + keys[index]);
    EXPECT_GT(contentPixels(frames[index]), index == 0 ? 100U : 1000U) << keys[index] << " 的扩展程序不能是空画面，PC=" << cpus[index].pc;
    EXPECT_NE(cpus[index].pc, 0xA23CU) << keys[index] << " 不能停在 vblank 等待循环";
    EXPECT_NE(cpus[index].pc, 0xA23FU) << keys[index] << " 不能停在 vblank 等待循环";
    EXPECT_FALSE(ember::test::sameFrame(basic, frames[index])) << keys[index] << " 应进入扩展程序，PC=" << cpus[index].pc;
  }
  EXPECT_NE(cpus[0].pc, 0x08F0U) << "词组不能跳进空的 RAM 跳板";
  EXPECT_NE(cpus[0].pc, 0x08F2U) << "词组不能跳进空的 RAM 跳板";
  EXPECT_FALSE(ember::test::sameFrame(frames[0], frames[1])) << "词组与学习是两个程序";
  EXPECT_FALSE(ember::test::sameFrame(frames[0], frames[2])) << "词组与竞赛是两个程序";
  EXPECT_FALSE(ember::test::sameFrame(frames[1], frames[2])) << "学习与竞赛是两个程序";
  EXPECT_TRUE(bench.errors->entries.empty());
}

/* F10 学习选三字词组（C）回车、设定时间回车后进入练习画面，不能跳进数据区 BRK 卡死。 */
TEST(YuxingEarlyCardExec, Yuxing586WubiLearningPracticeRunsAfterSelectingThreeCharMode) {
  const auto rom = readMachineRom("yuxing586.rom");
  const auto card = readMachineRom("cards/五笔大赛3合1.rom");
  if (rom.empty() || card.empty()) GTEST_SKIP() << "没有找到 ember-roms 的 yuxing586.rom 或 cards/五笔大赛3合1.rom";
  RealRomBench bench;
  bench.bootMachineWithCard("yuxing586", rom, 1, card);
  ASSERT_TRUE(bench.run(600));
  bench.tap("Space", 6, 30);
  ASSERT_TRUE(bench.run(300));
  bench.tap("F10", 6, 30);
  ASSERT_TRUE(waitForStableFrame(bench));
  const auto menu = bench.runtime->captureFrame();
  bench.tap("KeyC", 6, 30);
  ASSERT_TRUE(bench.run(60));
  bench.tap("Enter", 6, 30);
  ASSERT_TRUE(bench.run(240));
  bench.tap("Enter", 6, 30);
  /* 练习画面有闪烁光标与倒计时，画面一直变化，按固定帧数运行后取画面。 */
  ASSERT_TRUE(bench.run(300));
  const auto practice = bench.runtime->captureFrame();
  hw::CpuRegisters cpu{};
  bench.runtime->useMachine([&](hw::Machine& machine) { cpu = machine.cpuRegisters(); });
  bench.dump("yuxing586-wubi-practice");
  EXPECT_GT(contentPixels(practice), 1000U) << "练习画面不能是空画面，PC=" << cpu.pc;
  EXPECT_FALSE(ember::test::sameFrame(menu, practice)) << "应进入练习画面，PC=" << cpu.pc;
  EXPECT_TRUE(cpu.pc < 0x08F0U || cpu.pc > 0x08F4U) << "不能跳进空 RAM 的 BRK 循环，PC=" << cpu.pc;
  EXPECT_TRUE(bench.errors->entries.empty());
}

/* 游戏芯片（突然、迷宫组曲）插上开机不进入系统，直接进游戏标题画面，手柄 Start 开始游戏。 */
TEST(YuxingEarlyCardExec, Yuxing586GameCardsBootStraightIntoTheGame) {
  const auto rom = readMachineRom("yuxing586.rom");
  if (rom.empty()) GTEST_SKIP() << "没有找到 ember-roms/yuxing586.rom";
  /* 对照：不插芯片开机是功能网格简介页。 */
  RealRomBench plain;
  plain.bootMachine("yuxing586", rom);
  ASSERT_TRUE(plain.run(600));
  const auto intro = plain.runtime->captureFrame();
  for (const char* file : {"cards/突然.rom", "cards/迷宫组曲.rom"}) {
    const auto card = readMachineRom(file);
    if (card.empty()) GTEST_SKIP() << "没有找到 ember-roms/yuxing586/" << file;
    RealRomBench bench;
    bench.bootMachineWithCard("yuxing586", rom, 1, card);
    ASSERT_TRUE(bench.run(600)) << file;
    bench.dump(std::string("yuxing586-game-") + file);
    const auto title = bench.runtime->captureFrame();
    EXPECT_GT(contentPixels(title), 1000U) << file << " 的游戏标题画面不能是空画面";
    EXPECT_FALSE(ember::test::sameFrame(intro, title)) << file << " 应直接进游戏，不是系统简介页";
    bench.runtime->setPadButtons(0, 8);
    ASSERT_TRUE(bench.run(8));
    bench.runtime->setPadButtons(0, 0);
    ASSERT_TRUE(bench.run(300));
    const auto playing = bench.runtime->captureFrame();
    EXPECT_FALSE(ember::test::sameFrame(title, playing)) << file << " 按 Start 后画面应变化";
    EXPECT_TRUE(bench.errors->entries.empty()) << file;
  }
}

/* WPS 芯片：BASIC 里 F9 进文字处理主菜单，F10 进磁盘操作菜单（两个画面不同）。 */
TEST(YuxingEarlyCardExec, Yuxing586WpsCardEntersWordProcessorAndDiskUtilities) {
  const auto rom = readMachineRom("yuxing586.rom");
  const auto card = readMachineRom("cards/WPS.rom");
  if (rom.empty() || card.empty()) GTEST_SKIP() << "没有找到 ember-roms 的 yuxing586.rom 或 cards/WPS.rom";
  RealRomBench bench;
  bench.bootMachineWithCard("yuxing586", rom, 1, card);
  ASSERT_TRUE(bench.run(600));
  bench.tap("Space", 6, 30);
  ASSERT_TRUE(bench.run(300));
  const auto basic = bench.runtime->captureFrame();
  bench.tap("F9", 6, 30);
  /* 文字处理主菜单有闪烁光标，画面一直变化，按固定帧数运行后取画面。 */
  ASSERT_TRUE(bench.run(600));
  bench.dump("yuxing586-wps-main");
  const auto main = bench.runtime->captureFrame();
  EXPECT_GT(contentPixels(main), 1000U) << "文字处理主菜单不能是空画面";
  EXPECT_FALSE(ember::test::sameFrame(basic, main)) << "F9 应进入文字处理主菜单";
  /* 重新启动进磁盘操作菜单。 */
  bench.bootMachineWithCard("yuxing586", rom, 1, card);
  ASSERT_TRUE(bench.run(600));
  bench.tap("Space", 6, 30);
  ASSERT_TRUE(bench.run(300));
  bench.tap("F10", 6, 30);
  ASSERT_TRUE(waitForStableFrame(bench));
  bench.dump("yuxing586-wps-diskmenu");
  const auto diskMenu = bench.runtime->captureFrame();
  EXPECT_GT(contentPixels(diskMenu), 1000U) << "磁盘操作菜单不能是空画面";
  EXPECT_FALSE(ember::test::sameFrame(main, diskMenu)) << "F10 应进入磁盘操作菜单，不是文字处理";
  EXPECT_TRUE(bench.errors->entries.empty());
}

/* WPS 磁盘格式化：空白 720K 盘选“磁盘格式化”回车确认后能跑完，不卡在写 FAT，盘片出现 FAT 签名。 */
TEST(YuxingEarlyCardExec, Yuxing586WpsFormatsA720KDiskWithoutStalling) {
  const auto rom = readMachineRom("yuxing586.rom");
  const auto card = readMachineRom("cards/WPS.rom");
  if (rom.empty() || card.empty()) GTEST_SKIP() << "没有找到 ember-roms 的 yuxing586.rom 或 cards/WPS.rom";
  RealRomBench bench;
  bench.bootMachineWithCard("yuxing586", rom, 1, card);
  ASSERT_TRUE(bench.run(600));
  bench.tap("Space", 6, 30);
  ASSERT_TRUE(bench.run(300));
  bench.runtime->useMachine([&](hw::Machine& machine) {
    machine.floppyDrive(0)->insertImage(std::vector<std::uint8_t>(720 * 1024, 0), false, "blank.img");
  });
  bench.tap("F10", 6, 30);
  ASSERT_TRUE(waitForStableFrame(bench));
  /* 菜单默认在第一项，向下四项到“磁盘格式化”，回车进入格式选择，再回车按 720K 标准格式开始。 */
  for (unsigned index = 0; index < 4; ++index) bench.tap("ArrowDown", 6, 20);
  bench.tap("Enter", 6, 60);
  ASSERT_TRUE(waitForStableFrame(bench));
  bench.dump("yuxing586-wps-format-spec");
  bench.tap("Enter", 6, 60);
  /* 格式化 80 道×2 面再写两份 FAT，留足帧数；卡在写 FAT 时画面会一直停在“正在格式化”。 */
  ASSERT_TRUE(bench.run(6000));
  bench.dump("yuxing586-wps-format-done");
  hw::CpuRegisters cpu{};
  std::vector<std::uint8_t> image;
  bench.runtime->useMachine([&](hw::Machine& machine) {
    cpu = machine.cpuRegisters();
    image = machine.floppyDrive(0)->image();
  });
  ASSERT_EQ(image.size(), 720U * 1024U);
  /* 第 2 扇区（偏移 512）是第一份 FAT 的首扇区，前三字节是介质描述 F9 FF FF。 */
  EXPECT_EQ(image[512], 0xF9U) << "格式化应写入 FAT 介质描述，PC=" << cpu.pc;
  EXPECT_EQ(image[513], 0xFFU);
  EXPECT_EQ(image[514], 0xFFU);
  EXPECT_TRUE(bench.errors->entries.empty());
}

/* WPS 存盘→读盘（单行文件，用户场景）：行记录落盘、读回后仍在第 0 页工作 RAM，
   不被清文档连带清掉（缺陷 B014）。显示层另经实测验收（读后直接显示、键入不连发）。 */
TEST(YuxingEarlyCardExec, Yuxing586WpsSaveThenLoadKeepsTextInWorkRamPage0) {
  const auto rom = readMachineRom("yuxing586.rom");
  const auto card = readMachineRom("cards/WPS.rom");
  if (rom.empty() || card.empty()) GTEST_SKIP() << "没有找到 ember-roms 的 yuxing586.rom 或 cards/WPS.rom";
  RealRomBench bench;
  bench.bootMachineWithCard("yuxing586", rom, 1, card);
  ASSERT_TRUE(bench.run(600));
  bench.tap("Space", 6, 30);
  ASSERT_TRUE(bench.run(300));
  bench.runtime->useMachine([&](hw::Machine& machine) {
    machine.floppyDrive(0)->insertImage(std::vector<std::uint8_t>(720 * 1024, 0), false, "blank.img");
  });
  /* 格式化空白盘。 */
  bench.tap("F10", 6, 30);
  ASSERT_TRUE(waitForStableFrame(bench));
  for (unsigned index = 0; index < 4; ++index) bench.tap("ArrowDown", 6, 20);
  bench.tap("Enter", 6, 60);
  ASSERT_TRUE(waitForStableFrame(bench));
  bench.tap("Enter", 6, 60);
  ASSERT_TRUE(bench.run(6000));
  /* 格式化后重新开机回 BASIC（盘片留在驱动器里），再进 WPS。 */
  bench.bootMachineWithCard("yuxing586", rom, 1, card);
  ASSERT_TRUE(bench.run(600));
  bench.tap("Space", 6, 30);
  ASSERT_TRUE(bench.run(300));
  /* 新文件输入 abc（不按回车，单行文件）后存盘为 test。 */
  bench.tap("F9", 6, 30);
  ASSERT_TRUE(bench.run(900));
  bench.tap("Enter", 6, 40);
  ASSERT_TRUE(bench.run(600));
  bench.tap("Digit1", 6, 30);
  ASSERT_TRUE(bench.run(300));
  bench.tap("KeyT", 6, 30);
  bench.tap("Enter", 6, 40);
  ASSERT_TRUE(bench.run(600));
  for (const char* code : {"KeyA", "KeyB", "KeyC"}) bench.tap(code, 6, 20);
  ASSERT_TRUE(bench.run(240));
  bench.tap("Escape", 6, 30);
  ASSERT_TRUE(bench.run(240));
  bench.tap("Enter", 6, 40);
  ASSERT_TRUE(bench.run(300));
  for (const char* code : {"KeyT", "KeyE", "KeyS", "KeyT"}) bench.tap(code, 6, 20);
  bench.tap("Enter", 6, 40);
  ASSERT_TRUE(bench.run(1500));
  std::vector<std::uint8_t> image;
  bench.runtime->useMachine([&](hw::Machine& machine) { image = machine.floppyDrive(0)->image(); });
  /* 文件头行记录：长度 3 + "abc" + 回车，在簇 2（镜像偏移 $1C00）。 */
  ASSERT_GE(image.size(), 0x1C05U);
  EXPECT_EQ(image[0x1C00], 0x03U) << "存盘应写入行记录长度";
  EXPECT_EQ(image[0x1C01], 0x61U);
  EXPECT_EQ(image[0x1C02], 0x62U);
  EXPECT_EQ(image[0x1C03], 0x63U);
  EXPECT_EQ(image[0x1C04], 0x0DU);
  /* 读盘：主菜单→编辑→2 编辑磁盘文件→test→回车。 */
  bench.tap("Escape", 6, 30);
  bench.tap("Escape", 6, 30);
  bench.tap("F9", 6, 30);
  ASSERT_TRUE(bench.run(900));
  bench.tap("Enter", 6, 40);
  ASSERT_TRUE(bench.run(600));
  bench.tap("Digit2", 6, 30);
  ASSERT_TRUE(bench.run(300));
  for (const char* code : {"KeyT", "KeyE", "KeyS", "KeyT"}) bench.tap(code, 6, 20);
  bench.tap("Enter", 6, 40);
  ASSERT_TRUE(bench.run(1500));
  std::array<std::uint8_t, 5> head{};
  bench.runtime->useMachine([&](hw::Machine& machine) {
    machine.debugger()->readMemory("board.workRam", 0, head);
  });
  EXPECT_EQ(head[0], 0x03U) << "读盘后行记录应在第 0 页工作 RAM，不被清文档清掉";
  EXPECT_EQ(head[1], 0x61U);
  EXPECT_EQ(head[2], 0x62U);
  EXPECT_EQ(head[3], 0x63U);
  EXPECT_EQ(head[4], 0x0DU);
  /* 显示层已实测验收（单行文件读后编辑区直接显示 abc、键入不连发，与 C 型对照一致）；
     显示缓存 $0400 会被重绘的最后一行覆盖，不作断言。 */
  EXPECT_TRUE(bench.errors->entries.empty());
}

/* WPS 编辑器里按住方向键：typematic 重报也带 $E0 前缀，只移动光标，不往文档里插小键盘数字。 */
TEST(YuxingEarlyCardExec, Yuxing586WpsHeldArrowRepeatsAsCursorNotDigits) {
  const auto rom = readMachineRom("yuxing586.rom");
  const auto card = readMachineRom("cards/WPS.rom");
  if (rom.empty() || card.empty()) GTEST_SKIP() << "没有找到 ember-roms 的 yuxing586.rom 或 cards/WPS.rom";
  RealRomBench bench;
  bench.bootMachineWithCard("yuxing586", rom, 1, card);
  ASSERT_TRUE(bench.run(600));
  bench.tap("Space", 6, 30);
  ASSERT_TRUE(bench.run(300));
  bench.tap("F9", 6, 30);
  ASSERT_TRUE(bench.run(900));
  bench.tap("Enter", 6, 40);
  ASSERT_TRUE(bench.run(600));
  bench.tap("Digit1", 6, 30);
  ASSERT_TRUE(bench.run(300));
  for (const char* code : {"KeyS", "KeyS", "KeyS"}) bench.tap(code, 6, 20);
  bench.tap("Enter", 6, 40);
  ASSERT_TRUE(bench.run(600));
  for (const char* code : {"KeyG", "KeyG", "KeyG"}) bench.tap(code, 6, 20);
  ASSERT_TRUE(bench.run(240));
  /* 按住上箭头超过 typematic 延迟（25 帧）再松开。 */
  bench.runtime->sendInput(hw::KeyInput{"ArrowUp", true});
  ASSERT_TRUE(bench.run(40));
  bench.runtime->sendInput(hw::KeyInput{"ArrowUp", false});
  ASSERT_TRUE(bench.run(120));
  std::array<std::uint8_t, 8> head{};
  bench.runtime->useMachine([&](hw::Machine& machine) {
    machine.debugger()->readMemory("board.workRam", 0, head);
  });
  const std::array<std::uint8_t, 8> expected{0x03, 'g', 'g', 'g', 0x0D, 0, 0, 0};
  EXPECT_EQ(head, expected) << "按住方向键只重复光标移动，不插入小键盘数字";
  EXPECT_TRUE(bench.errors->entries.empty());
}

/* WPS 编辑器里 Alt 的送达：按下 Alt 置零页 $12 位 2，松开清除（外壳不把 Alt 吞掉）。 */
TEST(YuxingEarlyCardExec, Yuxing586WpsReceivesTheAltModifier) {
  const auto rom = readMachineRom("yuxing586.rom");
  const auto card = readMachineRom("cards/WPS.rom");
  if (rom.empty() || card.empty()) GTEST_SKIP() << "没有找到 ember-roms 的 yuxing586.rom 或 cards/WPS.rom";
  RealRomBench bench;
  bench.bootMachineWithCard("yuxing586", rom, 1, card);
  ASSERT_TRUE(bench.run(600));
  bench.tap("Space", 6, 30);
  ASSERT_TRUE(bench.run(300));
  bench.tap("F9", 6, 30);
  /* 编辑器有闪烁光标，画面一直变化，按固定帧数运行。 */
  ASSERT_TRUE(bench.run(600));
  const auto altFlag = [&] {
    std::uint8_t value = 0;
    bench.runtime->useMachine([&](hw::Machine& machine) {
      machine.debugger()->readMemory("cpu", 0x12, std::span<std::uint8_t>(&value, 1));
    });
    return value;
  };
  bench.runtime->sendInput(hw::KeyInput{"AltLeft", true});
  ASSERT_TRUE(bench.run(20));
  EXPECT_NE(altFlag() & 0x04U, 0U) << "按下 Alt 应置 $12 位 2";
  bench.runtime->sendInput(hw::KeyInput{"AltLeft", false});
  ASSERT_TRUE(bench.run(20));
  EXPECT_EQ(altFlag() & 0x04U, 0U) << "松开 Alt 应清 $12 位 2";
  EXPECT_TRUE(bench.errors->entries.empty());
}

/* WPS 编辑器里的组合键：Ctrl+F9 切全角/半角、Alt+F1 切输入法，状态栏文字都要变。
   状态栏在画面底部，输入法与全角/半角文字在左侧，计时器在右下角，只比较底部左侧区域。 */
TEST(YuxingEarlyCardExec, Yuxing586WpsEditorRespondsToCtrlAndAltFunctionKeyCombos) {
  const auto rom = readMachineRom("yuxing586.rom");
  const auto card = readMachineRom("cards/WPS.rom");
  if (rom.empty() || card.empty()) GTEST_SKIP() << "没有找到 ember-roms 的 yuxing586.rom 或 cards/WPS.rom";
  RealRomBench bench;
  bench.bootMachineWithCard("yuxing586", rom, 1, card);
  ASSERT_TRUE(bench.run(600));
  bench.tap("Space", 6, 30);
  ASSERT_TRUE(bench.run(300));
  bench.tap("F9", 6, 30);
  ASSERT_TRUE(bench.run(900));
  bench.tap("Enter", 8, 40);
  ASSERT_TRUE(bench.run(600));
  bench.tap("Digit1", 8, 40);
  ASSERT_TRUE(bench.run(300));
  /* “新文件:”提示要文件名，输入后回车进编辑界面。 */
  bench.tap("KeyT", 6, 30);
  bench.tap("Enter", 8, 40);
  ASSERT_TRUE(bench.run(600));
  bench.dump("yuxing586-wps-editor");
  /* 状态栏（底部 16 行的左 3/5）不同的像素数。 */
  const auto statusChange = [](const rt::FrameImage& first, const rt::FrameImage& second) {
    std::size_t total = 0;
    const std::size_t cols = first.width * 3 / 5;
    for (std::size_t y = first.height >= 16 ? first.height - 16 : 0; y < first.height && y < second.height; ++y) {
      for (std::size_t x = 0; x < cols && x < second.width; ++x) {
        const std::size_t index = (y * first.width + x) * 4;
        if (index + 2 >= first.rgba.size() || index + 2 >= second.rgba.size()) continue;
        if (!std::equal(first.rgba.begin() + static_cast<std::ptrdiff_t>(index), first.rgba.begin() + static_cast<std::ptrdiff_t>(index) + 3,
                        second.rgba.begin() + static_cast<std::ptrdiff_t>(index))) ++total;
      }
    }
    return total;
  };
  const auto plain = bench.runtime->captureFrame();
  /* Ctrl+F9：全角/半角。 */
  bench.runtime->sendInput(hw::KeyInput{"ControlLeft", true});
  ASSERT_TRUE(bench.run(12));
  bench.tap("F9", 8, 40);
  ASSERT_TRUE(bench.run(240));
  bench.runtime->sendInput(hw::KeyInput{"ControlLeft", false});
  ASSERT_TRUE(bench.run(120));
  const auto fullWidth = bench.runtime->captureFrame();
  bench.dump("yuxing586-wps-ctrl-f9");
  EXPECT_GT(statusChange(plain, fullWidth), 20U) << "Ctrl+F9 应切换全角/半角，状态栏文字变化";
  /* Alt+F1：输入法。 */
  bench.runtime->sendInput(hw::KeyInput{"AltLeft", true});
  ASSERT_TRUE(bench.run(12));
  bench.tap("F1", 8, 40);
  ASSERT_TRUE(bench.run(240));
  bench.runtime->sendInput(hw::KeyInput{"AltLeft", false});
  ASSERT_TRUE(bench.run(120));
  const auto quwei = bench.runtime->captureFrame();
  bench.dump("yuxing586-wps-alt-f1");
  EXPECT_GT(statusChange(fullWidth, quwei), 20U) << "Alt+F1 应切换输入法，状态栏文字变化";
  EXPECT_TRUE(bench.errors->entries.empty());
}

}  // namespace