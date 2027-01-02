/*
 * ------------------------------------------------------------------------
 * 名称：keyboard-xt-test.cpp
 * 说明：XT 键盘的测试：按键事件按发生顺序每帧报一个（组合键里修饰键与功能键都报）、松开码只报一次、
 *       上电后不报多余的松开码、两个半字节的命令与读出值、扩展键与原键共用扫描码；
 *       就绪位（$4016 位 1）在一个码被取走后清 0，按住与快读都不会把一次按键当成多次。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-04
 * 备注：报告只经程序看得到的读口观察：
 *       写 $05 后读 $4017 得到高半字节，写 $07 后读 $4017 得到低半字节；
 *       期望值是按头文件写明的编码算出的读数。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <cstdint>
#include <utility>
#include <vector>

#include "logic/hardware/keyboard-xt/keyboard-xt.hpp"

namespace {

using ember::logic::hardware::KeyboardXt;
using Reading = std::pair<std::uint8_t, std::uint8_t>;

/** 按程序的做法取一次报告：两个半字节的读数，取完回到空闲。 */
Reading readReport(KeyboardXt& keyboard) {
  keyboard.write(0x05);
  const std::uint8_t high = keyboard.read4017();
  keyboard.write(0x07);
  const std::uint8_t low = keyboard.read4017();
  keyboard.write(0x06);
  return {high, low};
}

/** 没有报告时两个半字节都读出 0。 */
constexpr Reading NOTHING{0x00, 0x00};
/** 几个扫描码的读数。 */
constexpr Reading DIGIT_1{0x1F, 0x1A};
constexpr Reading KEY_A{0x1D, 0x02};
constexpr Reading KEY_A_RELEASED{0x0D, 0x02};
constexpr Reading KEY_B{0x19, 0x1E};
constexpr Reading NUMPAD_8{0x17, 0x0E};
constexpr Reading ALT{0x19, 0x0E};
constexpr Reading ALT_RELEASED{0x09, 0x0E};
constexpr Reading F1{0x19, 0x08};
constexpr Reading F1_RELEASED{0x09, 0x08};

TEST(KeyboardXt, EachKeyPressedIsReportedInOrderNotOnlyTheSmallest) {
  KeyboardXt keyboard;
  keyboard.setKey("KeyA", true);
  keyboard.setKey("Digit1", true);
  keyboard.sync();
  EXPECT_EQ(readReport(keyboard), KEY_A) << "先按的先报";
  keyboard.sync();
  EXPECT_EQ(readReport(keyboard), DIGIT_1) << "后按的接着报，不被小扫描码顶掉";
}

/* 输入法切换等组合键：按住 Alt 再按 F1，两个键的按下码都要报出，BIOS 才认 Alt+F1。 */
TEST(KeyboardXt, HoldingAltThenPressingF1ReportsBothMakeCodes) {
  KeyboardXt keyboard;
  keyboard.setKey("AltLeft", true);
  keyboard.sync();
  EXPECT_EQ(readReport(keyboard), ALT);
  keyboard.setKey("F1", true);
  keyboard.sync();
  EXPECT_EQ(readReport(keyboard), F1) << "Alt 按住期间 F1 的按下码也要报";
  keyboard.setKey("F1", false);
  keyboard.sync();
  EXPECT_EQ(readReport(keyboard), F1_RELEASED);
  keyboard.sync(); /* 松开码后的空帧 */
  keyboard.setKey("AltLeft", false);
  keyboard.sync();
  EXPECT_EQ(readReport(keyboard), ALT_RELEASED);
}

TEST(KeyboardXt, ReleasingTheKeysReportsTheBreakCodeOnce) {
  KeyboardXt keyboard;
  keyboard.setKey("KeyA", true);
  keyboard.sync();
  EXPECT_EQ(readReport(keyboard), KEY_A);
  keyboard.setKey("KeyA", false);
  keyboard.sync();
  EXPECT_EQ(readReport(keyboard), KEY_A_RELEASED) << "松开码是扫描码加位 7";
  keyboard.sync();
  EXPECT_EQ(readReport(keyboard), NOTHING) << "松开码只报一次";
}

TEST(KeyboardXt, AKeyPressRightAfterABreakIsStillReportedNextFrame) {
  KeyboardXt keyboard;
  keyboard.setKey("KeyA", true);
  keyboard.sync();
  keyboard.setKey("KeyA", false);
  keyboard.sync();
  EXPECT_EQ(readReport(keyboard), KEY_A_RELEASED);
  keyboard.setKey("KeyB", true);
  keyboard.sync();
  EXPECT_EQ(readReport(keyboard), KEY_B) << "松开码后的下一帧照常报新按下的键，不丢键";
}

TEST(KeyboardXt, AKeyPressedAfterSomeIdleFramesIsReportedAtOnce) {
  KeyboardXt keyboard;
  keyboard.setKey("KeyA", true);
  keyboard.sync();
  keyboard.setKey("KeyA", false);
  keyboard.sync();
  keyboard.sync();
  keyboard.sync();
  keyboard.setKey("KeyB", true);
  keyboard.sync();
  EXPECT_EQ(readReport(keyboard), KEY_B);
}

TEST(KeyboardXt, NothingIsReportedAfterPowerOnUntilAKeyIsPressed) {
  KeyboardXt keyboard;
  keyboard.reset();
  keyboard.sync();
  EXPECT_EQ(readReport(keyboard), NOTHING) << "上电后没有按过的键，不报松开码";
}

TEST(KeyboardXt, TheHandshakeBitIsSetOnlyAfterBothNibblesWereAskedFor) {
  KeyboardXt keyboard;
  keyboard.setKey("KeyA", true);
  keyboard.sync();
  keyboard.write(0x05);
  EXPECT_EQ(keyboard.read4016(), 0x00);
  keyboard.write(0x07);
  EXPECT_EQ(keyboard.read4016(), 0x02);
  keyboard.write(0x06);
  EXPECT_EQ(keyboard.read4016(), 0x00);
  EXPECT_EQ(keyboard.read4017(), 0x00) << "空闲时读不到半字节";
}

/* 方向键报双码序列：$E0 前缀取走后下一帧报基码（BIOS 据此查光标表）；小键盘仍是裸码。 */
TEST(KeyboardXt, ArrowKeysSendTheE0PrefixThenTheBaseScanCode) {
  KeyboardXt keyboard;
  EXPECT_TRUE(keyboard.setKey("ArrowUp", true));
  keyboard.sync();
  EXPECT_EQ(readReport(keyboard), (Reading{0x03, 0x1E})) << "$E0 前缀（高半字节 $E0）";
  keyboard.sync();
  EXPECT_EQ(readReport(keyboard), NUMPAD_8) << "第二码是基码 $48，BIOS 按光标表译";
  keyboard.setKey("ArrowUp", false);
  keyboard.sync();
  EXPECT_EQ(readReport(keyboard), (Reading{0x03, 0x1E})) << "松开也先报 $E0";
  keyboard.sync();
  EXPECT_EQ(readReport(keyboard), (Reading{0x07, 0x0E})) << "再报基码的松开码 $C8";
  EXPECT_FALSE(keyboard.setKey("MediaPlay", true));
  EXPECT_FALSE(keyboard.setKey("PrintScreen", true)) << "发特别序列的键不在 XT 键盘上";
}

TEST(KeyboardXt, NumpadKeysStillSendBareScanCodes) {
  KeyboardXt keyboard;
  keyboard.setKey("Numpad8", true);
  keyboard.sync();
  EXPECT_EQ(readReport(keyboard), NUMPAD_8) << "小键盘 8 不带 $E0，BIOS 按 NumLock 选数字或光标";
}

/* 单击只报一次 make：按住的前若干帧（typematic 延迟内）不再置就绪位，
   快读的程序（如 WPS 编辑器）不会把一次按键当成连发；延迟到后按周期重报。 */
TEST(KeyboardXt, AHeldKeyReportsMakeOnceThenRepeatsAfterTheTypematicDelay) {
  KeyboardXt keyboard;
  keyboard.setKey("KeyA", true);
  keyboard.sync();
  keyboard.write(0x05);
  keyboard.write(0x07);
  EXPECT_EQ(keyboard.read4016(), 0x02) << "按下那一帧新码待取";
  EXPECT_EQ(readReport(keyboard), KEY_A);
  for (unsigned frame = 0; frame < 24; ++frame) {
    keyboard.sync();
    keyboard.write(0x05);
    keyboard.write(0x07);
    EXPECT_EQ(keyboard.read4016(), 0x00) << "延迟内不连发，第 " << frame << " 帧";
  }
  keyboard.sync(); /* 第 25 帧达到延迟，重报 make */
  keyboard.write(0x05);
  keyboard.write(0x07);
  EXPECT_EQ(keyboard.read4016(), 0x02) << "延迟到后开始连发";
  EXPECT_EQ(readReport(keyboard), KEY_A);
  /* 之后每 5 帧重报一次，中间的帧不置就绪位。 */
  for (unsigned frame = 0; frame < 4; ++frame) {
    keyboard.sync();
    keyboard.write(0x05);
    keyboard.write(0x07);
    EXPECT_EQ(keyboard.read4016(), 0x00) << "两次重报之间不连发，第 " << frame << " 帧";
  }
  keyboard.sync();
  keyboard.write(0x05);
  keyboard.write(0x07);
  EXPECT_EQ(keyboard.read4016(), 0x02) << "隔 5 帧重报下一次";
  keyboard.setKey("KeyA", false);
  keyboard.sync();
  EXPECT_EQ(readReport(keyboard), KEY_A_RELEASED) << "松开发 break";
}

/* 方向键按住的 typematic 重报也走 $E0 前缀序列：BIOS 每次都按光标表译，不会变成小键盘数字。 */
TEST(KeyboardXt, TypematicRepeatsOfArrowKeysAlsoSendTheE0Prefix) {
  KeyboardXt keyboard;
  keyboard.setKey("ArrowUp", true);
  keyboard.sync();
  EXPECT_EQ(readReport(keyboard), (Reading{0x03, 0x1E})) << "首次按下先报 $E0";
  keyboard.sync();
  EXPECT_EQ(readReport(keyboard), NUMPAD_8) << "再报基码 $48";
  for (unsigned frame = 0; frame < 24; ++frame) {
    keyboard.sync();
    keyboard.write(0x05);
    keyboard.write(0x07);
    EXPECT_EQ(keyboard.read4016(), 0x00) << "延迟内不连发，第 " << frame << " 帧";
  }
  keyboard.sync(); /* 达到延迟：重报也从 $E0 开始 */
  EXPECT_EQ(readReport(keyboard), (Reading{0x03, 0x1E})) << "重报先报 $E0 前缀";
  keyboard.sync();
  EXPECT_EQ(readReport(keyboard), NUMPAD_8) << "再报基码 $48，BIOS 按光标表译成光标移动";
  keyboard.setKey("ArrowUp", false);
  keyboard.sync();
  EXPECT_EQ(readReport(keyboard), (Reading{0x03, 0x1E})) << "松开也先报 $E0";
  keyboard.sync();
  EXPECT_EQ(readReport(keyboard), (Reading{0x07, 0x0E})) << "再报基码的松开码 $C8";
}

/* 读档补报的松开码之后，新按下的键正常报告。 */
TEST(KeyboardXt, LoadingAStateReportsTheBreakOfTheKeyHeldAtSaveTimeFirst) {
  namespace hw = ember::contracts::hardware;
  KeyboardXt saved;
  saved.setKey("KeyA", true);
  saved.sync();
  EXPECT_EQ(readReport(saved), KEY_A);
  hw::StateWriter out;
  saved.saveState(out);
  const std::vector<std::uint8_t> bytes = out.take();

  KeyboardXt loaded;
  hw::StateReader in(bytes);
  loaded.loadState(in);
  loaded.releaseAll();
  loaded.setKey("KeyB", true);
  loaded.sync();
  EXPECT_EQ(readReport(loaded), KEY_A_RELEASED) << "先补报存档时按着的键的松开码";
  loaded.sync();
  EXPECT_EQ(readReport(loaded), KEY_B) << "下一帧才报新按下的键";
}

}  // namespace