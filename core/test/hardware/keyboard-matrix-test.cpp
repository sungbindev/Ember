/*
 * ------------------------------------------------------------------------
 * 名称：keyboard-matrix-test.cpp
 * 说明：小霸王式半边矩阵键盘的测试：扫描控制、
 *       矩阵的位置与半边、两张键位表、几种接线方式、复位与全部松开。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-24
 * 备注：扫描位置与半边只经读出的键观察；固件的流程是每个位置先写 $04 读前半边、再写 $06 读后半边，
 *       再写 $04 进入下一个位置的前半边。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <cstdint>

#include "logic/hardware/keyboard-matrix/keyboard-matrix.hpp"

namespace {

using ember::logic::hardware::KeyboardMatrix;
using KeyTable = KeyboardMatrix::KeyTable;
using Layout = KeyboardMatrix::Layout;

constexpr std::uint8_t RELEASED = 0x1E;

/** 前进到某个位置的前半边。 */
void goToFront(KeyboardMatrix& keyboard, unsigned position) {
  keyboard.write(0x05);
  for (unsigned step = 1; step <= position; ++step) {
    keyboard.write(0x04);
    if (step < position) keyboard.write(0x06);
  }
}

/** 读某个位置某个半边的 4 个键（位 1-4，按下为 0）。 */
std::uint8_t readAt(KeyboardMatrix& keyboard, unsigned position, bool front) {
  goToFront(keyboard, position);
  if (!front) keyboard.write(0x06);
  return keyboard.read();
}

/** 读到的 4 个键里按下的键序号集合：位 n 对应第 n 个键。 */
unsigned downKeys(std::uint8_t value) { return (~value >> 1) & 0x0FU; }

TEST(KeyboardMatrix, NoKeyReadsAllOnesInTheDataBits) {
  KeyboardMatrix keyboard;
  EXPECT_EQ(keyboard.read(), RELEASED) << "位置 0 没有键";
  for (unsigned position = 1; position <= 13; ++position) {
    if (position == 10) continue;
    EXPECT_EQ(readAt(keyboard, position, true), RELEASED) << position;
    EXPECT_EQ(readAt(keyboard, position, false), RELEASED) << position;
  }
}

TEST(KeyboardMatrix, FourMoveToTheNextPositionAndSixFlipsTheHalf) {
  KeyboardMatrix keyboard;
  keyboard.setKey("Digit4", true); /* 位置 1 前半边第 1 个键 */
  keyboard.setKey("F2", true);     /* 位置 1 后半边第 1 个键 */
  keyboard.setKey("KeyD", true);   /* 位置 2 前半边第 2 个键 */
  keyboard.write(0x05);
  keyboard.write(0x04);
  EXPECT_EQ(downKeys(keyboard.read()), 0b0001U) << "$04 进入位置 1 的前半边";
  keyboard.write(0x06);
  EXPECT_EQ(downKeys(keyboard.read()), 0b0001U) << "$06 翻到后半边";
  keyboard.write(0x01);
  keyboard.write(0x03);
  EXPECT_EQ(downKeys(keyboard.read()), 0b0001U) << "位 2 为 0 的写入不是扫描控制";
  keyboard.write(0x04);
  EXPECT_EQ(downKeys(keyboard.read()), 0b0010U) << "位置 2 的前半边";
}

TEST(KeyboardMatrix, ThePositionWrapsToPositionOneAfterThirteen) {
  KeyboardMatrix keyboard;
  keyboard.setKey("Backquote", true); /* 位置 13 前半边第 1 个键 */
  keyboard.setKey("Digit4", true);    /* 位置 1 前半边第 1 个键 */
  EXPECT_EQ(downKeys(readAt(keyboard, 13, true)), 0b0001U);
  keyboard.write(0x06);
  keyboard.write(0x04);
  EXPECT_EQ(downKeys(keyboard.read()), 0b0001U) << "位置 13 的后半边之后，$04 回到位置 1 的前半边";
}

TEST(KeyboardMatrix, WritingSixBeforeFourStillStepsOnTheFallingEdgeOfBitOne) {
  KeyboardMatrix keyboard;
  keyboard.setKey("Space", true); /* 位置 9 前半边第 4 个键 */
  keyboard.write(0x05);
  for (int step = 0; step < 8; ++step) {
    keyboard.write(0x06);
    keyboard.write(0x04);
  }
  EXPECT_EQ(downKeys(keyboard.read()), 0b1000U) << "先 $06 再 $04，每一对让位置加 1，回到前半边";
  keyboard.write(0x06);
  keyboard.write(0x04);
  EXPECT_EQ(downKeys(keyboard.read()), 0b0000U) << "再一对到位置 10 的前半边";
}

TEST(KeyboardMatrix, APressedKeyClearsItsBitInThePositionAndHalfItSitsIn) {
  KeyboardMatrix keyboard;
  EXPECT_TRUE(keyboard.setKey("Digit4", true));
  EXPECT_EQ(readAt(keyboard, 1, true), 0x1C);
  EXPECT_EQ(readAt(keyboard, 1, false), RELEASED);
  EXPECT_TRUE(keyboard.setKey("KeyC", true));
  EXPECT_EQ(readAt(keyboard, 1, true), 0x0C);
  keyboard.setKey("Digit4", false);
  EXPECT_EQ(readAt(keyboard, 1, true), 0x0E);
  EXPECT_TRUE(keyboard.setKey("F2", true));
  EXPECT_EQ(readAt(keyboard, 1, false), 0x1C);
  keyboard.releaseAll();
  EXPECT_EQ(readAt(keyboard, 1, true), RELEASED);
  EXPECT_EQ(readAt(keyboard, 1, false), RELEASED);
}

TEST(KeyboardMatrix, PositionTenHasOnlyTheExtendedKeyboardFlagInTheSecondHalf) {
  KeyboardMatrix keyboard;
  EXPECT_EQ(readAt(keyboard, 10, true), RELEASED);
  EXPECT_EQ(readAt(keyboard, 10, false), 0x1C);
}

TEST(KeyboardMatrix, TheSuborTableWiresTabAltPauseAndControlWhereTheMachineReadsThem) {
  KeyboardMatrix keyboard;
  keyboard.setKey("Tab", true);
  EXPECT_EQ(downKeys(readAt(keyboard, 6, true)), 0b1000U);
  keyboard.setKey("AltLeft", true);
  EXPECT_EQ(downKeys(readAt(keyboard, 11, true)), 0b0001U);
  keyboard.setKey("Pause", true);
  EXPECT_EQ(downKeys(readAt(keyboard, 13, true)), 0b0100U);
  keyboard.setKey("ControlLeft", true);
  EXPECT_EQ(downKeys(readAt(keyboard, 6, false)), 0b1000U);
  EXPECT_FALSE(keyboard.setKey("ControlRight", true)) << "右边的 Ctrl 没有接";
  EXPECT_FALSE(keyboard.setKey("AltRight", true)) << "右边的 Alt 没有接";
}

TEST(KeyboardMatrix, TheSpaceBarIsWiredToPositionNineAndPositionThirteen) {
  KeyboardMatrix keyboard;
  keyboard.setKey("Space", true);
  EXPECT_EQ(readAt(keyboard, 9, true), 0x0E);
  EXPECT_EQ(readAt(keyboard, 13, true), 0x0E);
  EXPECT_EQ(readAt(keyboard, 9, false), RELEASED);
}

TEST(KeyboardMatrix, BothShiftKeysAreTheSameKey) {
  KeyboardMatrix keyboard;
  EXPECT_TRUE(keyboard.setKey("ShiftLeft", true));
  EXPECT_EQ(readAt(keyboard, 8, false), 0x0E);
  keyboard.setKey("ShiftLeft", false);
  EXPECT_TRUE(keyboard.setKey("ShiftRight", true));
  EXPECT_EQ(readAt(keyboard, 8, false), 0x0E);
}

TEST(KeyboardMatrix, SuborNumpadEnterSharesReturnWithoutReleasingItEarly) {
  KeyboardMatrix keyboard;
  keyboard.setKey("Enter", true);
  keyboard.setKey("NumpadEnter", true);
  keyboard.setKey("Enter", false);
  EXPECT_EQ(downKeys(readAt(keyboard, 5, true)), 0b0010U) << "小键盘回车仍按住";
  keyboard.setKey("NumpadEnter", false);
  EXPECT_EQ(readAt(keyboard, 5, true), RELEASED);
}

TEST(KeyboardMatrix, UnknownKeysAreRejected) {
  KeyboardMatrix keyboard;
  EXPECT_FALSE(keyboard.setKey("F13", true));
  EXPECT_FALSE(keyboard.setKey("", true));
}

TEST(KeyboardMatrix, ResetKeepsTheKeysButMovesTheScanBackToTheStart) {
  KeyboardMatrix keyboard;
  keyboard.setKey("KeyA", true);
  goToFront(keyboard, 6);
  keyboard.write(0x06);
  EXPECT_EQ(keyboard.read(), 0x1A);
  keyboard.reset();
  EXPECT_EQ(keyboard.read(), RELEASED) << "回到位置 0";
  EXPECT_EQ(readAt(keyboard, 6, false), 0x1A) << "按键保持";
}

TEST(KeyboardMatrix, TheReducedLayoutWrapsAfterPositionNine) {
  KeyboardMatrix keyboard;
  keyboard.setLayout(Layout::Reduced);
  keyboard.setKey("KeyT", true); /* 位置 9 前半边第 1 个键 */
  keyboard.write(0x05);
  for (int step = 0; step < 9; ++step) keyboard.write(0x04);
  EXPECT_EQ(downKeys(keyboard.read()), 0b0001U);
  keyboard.write(0x04);
  EXPECT_EQ(keyboard.read(), RELEASED) << "过了位置 9 回到位置 0";
}

TEST(KeyboardMatrix, TheReducedLayoutCanAlsoWireAltToTheEndKey) {
  KeyboardMatrix keyboard;
  keyboard.setLayout(Layout::Reduced, true);
  keyboard.setKey("AltLeft", true);
  EXPECT_EQ(downKeys(readAt(keyboard, 2, true)), 0b1000U) << "End 那一位为按下";
  keyboard.setLayout(Layout::Reduced, false);
  EXPECT_EQ(readAt(keyboard, 2, true), RELEASED);
}

TEST(KeyboardMatrix, TheExtendedLayoutSwapsAltAndPauseAndDropsTheSecondSpace) {
  KeyboardMatrix keyboard;
  keyboard.setLayout(Layout::Extended);
  keyboard.setKey("AltLeft", true);
  EXPECT_EQ(downKeys(readAt(keyboard, 13, true)), 0b0100U) << "Alt 在 Pause 的位置";
  EXPECT_EQ(readAt(keyboard, 11, true), RELEASED);
  keyboard.releaseAll();
  keyboard.setKey("Pause", true);
  EXPECT_EQ(downKeys(readAt(keyboard, 11, true)), 0b0001U) << "Pause 在 Alt 的位置";
  keyboard.releaseAll();
  keyboard.setKey("Space", true);
  EXPECT_EQ(downKeys(readAt(keyboard, 9, true)), 0b1000U);
  EXPECT_EQ(readAt(keyboard, 13, true), RELEASED) << "位置 13 的第二个空格没有接";
  EXPECT_EQ(readAt(keyboard, 10, false), 0x1C) << "有扩展键盘标志";
}

TEST(KeyboardMatrix, TheAltAtPauseLayoutSwapsAltAndPauseWithoutTheExtendedFlag) {
  KeyboardMatrix keyboard;
  keyboard.setLayout(Layout::FullAltAtPause);
  keyboard.setKey("AltLeft", true);
  EXPECT_EQ(downKeys(readAt(keyboard, 13, true)), 0b0100U);
  keyboard.releaseAll();
  keyboard.setKey("Space", true);
  EXPECT_EQ(downKeys(readAt(keyboard, 13, true)), 0b1000U) << "第二个空格仍然接着";
  EXPECT_EQ(readAt(keyboard, 10, false), RELEASED) << "没有扩展键盘标志";
}

TEST(KeyboardMatrix, TheBbgTableHasItsOwnWiring) {
  KeyboardMatrix keyboard(KeyTable::Bbg);
  keyboard.setKey("Pause", true);
  EXPECT_EQ(downKeys(readAt(keyboard, 6, true)), 0b1000U) << "Pause 在位置 6 前半边第 4 个键";
  keyboard.releaseAll();
  keyboard.setKey("AltRight", true);
  EXPECT_EQ(downKeys(readAt(keyboard, 13, true)), 0b0100U) << "左右 Alt 都接在位置 13";
  keyboard.releaseAll();
  keyboard.setKey("NumpadEnter", true);
  EXPECT_EQ(downKeys(readAt(keyboard, 5, true)), 0b0010U) << "小键盘的 Enter 与 Enter 是同一个键";
  keyboard.releaseAll();
  keyboard.setKey("Space", true);
  EXPECT_EQ(readAt(keyboard, 13, true), RELEASED) << "空格只接在位置 9";
}

TEST(KeyboardMatrix, BbgModifiersStayDownUntilBothSidesAreReleased) {
  KeyboardMatrix keyboard(KeyTable::Bbg);
  keyboard.setKey("ShiftLeft", true);
  keyboard.setKey("ShiftRight", true);
  keyboard.setKey("ShiftLeft", false);
  EXPECT_EQ(downKeys(readAt(keyboard, 8, false)), 0b1000U) << "右 Shift 还按着";
  keyboard.setKey("ShiftRight", false);
  EXPECT_EQ(readAt(keyboard, 8, false), RELEASED);
}

TEST(KeyboardMatrix, Bs2TablePlacesKeysWhereTheBiosKeyTableReadsThem) {
  KeyboardMatrix keyboard(KeyTable::Bs2);
  keyboard.setKey("KeyA", true);
  EXPECT_EQ(downKeys(readAt(keyboard, 7, true)), 0b1000U) << "A 在位置 7 前半边位 4";
  keyboard.releaseAll();
  keyboard.setKey("Digit1", true);
  EXPECT_EQ(downKeys(readAt(keyboard, 8, false)), 0b0100U) << "1 在位置 8 后半边位 3";
  keyboard.releaseAll();
  keyboard.setKey("Enter", true);
  EXPECT_EQ(downKeys(readAt(keyboard, 1, true)), 0b0010U);
  keyboard.releaseAll();
  keyboard.setKey("ArrowUp", true);
  EXPECT_EQ(downKeys(readAt(keyboard, 9, true)), 0b0010U);
  keyboard.releaseAll();
  keyboard.setKey("F1", true);
  EXPECT_EQ(downKeys(readAt(keyboard, 8, true)), 0b0001U) << "F1 在位置 8 前半边位 1（键码 F0）";
  keyboard.releaseAll();
  keyboard.setKey("F2", true);
  EXPECT_EQ(downKeys(readAt(keyboard, 7, true)), 0b0001U) << "F2 在位置 7 前半边位 1（键码 F1）";
  keyboard.releaseAll();
  keyboard.setKey("F8", true);
  EXPECT_EQ(downKeys(readAt(keyboard, 1, true)), 0b0001U) << "F8 在位置 1 前半边位 1（键码 F7，RUN 槽）";
}

TEST(KeyboardMatrix, Bs2ShiftLettersKeepShiftAndUppercase) {
  KeyboardMatrix keyboard(KeyTable::Bs2);
  keyboard.setKey("ShiftLeft", true);
  keyboard.setKey("KeyA", true);
  EXPECT_EQ(downKeys(readAt(keyboard, 8, true)), 0b1000U) << "Shift 按下";
  EXPECT_EQ(downKeys(readAt(keyboard, 7, true)), 0b1000U) << "A 按下，机器 Shift 路径转大写";
}

TEST(KeyboardMatrix, Bs2ShiftDigitsBecomeTheMachinesCtrlCombosOrSpareSymbolKeys) {
  KeyboardMatrix keyboard(KeyTable::Bs2);
  keyboard.setKey("ShiftLeft", true);
  keyboard.setKey("Digit1", true); /* ! = Ctrl+1 */
  EXPECT_EQ(downKeys(readAt(keyboard, 8, false)), 0b0101U) << "Ctrl 与 1，不带 Shift";
  EXPECT_EQ(readAt(keyboard, 8, true), RELEASED) << "Shift 不按下";
  keyboard.releaseAll();
  keyboard.setKey("ShiftLeft", true);
  keyboard.setKey("Digit2", true); /* @ 是独立键 */
  EXPECT_EQ(downKeys(readAt(keyboard, 2, true)), 0b0010U);
  EXPECT_EQ(readAt(keyboard, 8, true), RELEASED);
  EXPECT_EQ(readAt(keyboard, 8, false), RELEASED) << "不带 Ctrl";
  keyboard.releaseAll();
  keyboard.setKey("ShiftLeft", true);
  keyboard.setKey("Semicolon", true); /* : 是独立键 */
  EXPECT_EQ(downKeys(readAt(keyboard, 2, true)), 0b0100U);
}

TEST(KeyboardMatrix, Bs2PlainEqualAndQuoteBecomeCtrlCombos) {
  KeyboardMatrix keyboard(KeyTable::Bs2);
  keyboard.setKey("Equal", true); /* = = Ctrl+- */
  EXPECT_EQ(downKeys(readAt(keyboard, 8, false)), 0b0001U) << "Ctrl";
  EXPECT_EQ(downKeys(readAt(keyboard, 2, false)), 0b0100U) << "-";
  keyboard.releaseAll();
  keyboard.setKey("Quote", true); /* ' = Ctrl+7 */
  EXPECT_EQ(downKeys(readAt(keyboard, 8, false)), 0b0001U);
  EXPECT_EQ(downKeys(readAt(keyboard, 5, false)), 0b0100U) << "7";
}

TEST(KeyboardMatrix, Bs2NumpadSharesTheMainKeysAndOperatorsBecomeCtrlCombos) {
  KeyboardMatrix keyboard(KeyTable::Bs2);
  keyboard.setKey("Numpad5", true);
  EXPECT_EQ(downKeys(readAt(keyboard, 6, false)), 0b0100U) << "小键盘 5 与主键 5 同位";
  keyboard.releaseAll();
  keyboard.setKey("NumpadEnter", true);
  EXPECT_EQ(downKeys(readAt(keyboard, 1, true)), 0b0010U) << "小键盘回车与回车同位";
  keyboard.releaseAll();
  keyboard.setKey("NumpadAdd", true); /* + = Ctrl+; */
  EXPECT_EQ(downKeys(readAt(keyboard, 8, false)), 0b0001U);
  EXPECT_EQ(downKeys(readAt(keyboard, 2, true)), 0b1000U);
  keyboard.releaseAll();
  keyboard.setKey("NumpadMultiply", true); /* * = Ctrl+: */
  EXPECT_EQ(downKeys(readAt(keyboard, 8, false)), 0b0001U);
  EXPECT_EQ(downKeys(readAt(keyboard, 2, true)), 0b0100U);
}

TEST(KeyboardMatrix, Bs2ShiftPunctuationFollowsTheMachinesCtrlTable) {
  KeyboardMatrix keyboard(KeyTable::Bs2);
  keyboard.setKey("ShiftLeft", true);
  keyboard.setKey("Minus", true); /* _ = Ctrl+无键码位 */
  EXPECT_EQ(downKeys(readAt(keyboard, 8, false)), 0b0001U) << "Ctrl";
  EXPECT_EQ(downKeys(readAt(keyboard, 2, false)), 0b0001U) << "_ 的位置";
  EXPECT_EQ(readAt(keyboard, 8, true), RELEASED);
  keyboard.releaseAll();
  keyboard.setKey("ShiftLeft", true);
  keyboard.setKey("BracketLeft", true); /* { = Ctrl+[ */
  EXPECT_EQ(downKeys(readAt(keyboard, 8, false)), 0b0001U);
  EXPECT_EQ(downKeys(readAt(keyboard, 1, true)), 0b0100U);
  keyboard.releaseAll();
  keyboard.setKey("ShiftLeft", true);
  keyboard.setKey("Digit7", true); /* & = Ctrl+6 */
  EXPECT_EQ(downKeys(readAt(keyboard, 8, false)), 0b0001U);
  EXPECT_EQ(downKeys(readAt(keyboard, 5, false)), 0b1000U) << "6";
  keyboard.releaseAll();
  keyboard.setKey("ShiftLeft", true);
  keyboard.setKey("Digit8", true); /* * = Ctrl+: */
  EXPECT_EQ(downKeys(readAt(keyboard, 8, false)), 0b0001U);
  EXPECT_EQ(downKeys(readAt(keyboard, 2, true)), 0b0100U);
  EXPECT_EQ(readAt(keyboard, 8, true), RELEASED);
}

TEST(KeyboardMatrix, Bs2BackslashAndDeleteReachTheirMachineKeys) {
  KeyboardMatrix keyboard(KeyTable::Bs2);
  keyboard.setKey("Backslash", true); /* \ 是真实键位 */
  EXPECT_EQ(downKeys(readAt(keyboard, 1, false)), 0b0100U) << "\\ 在位置 1 后半边位 3";
  EXPECT_EQ(readAt(keyboard, 8, false), RELEASED) << "不带 Ctrl";
  keyboard.releaseAll();
  keyboard.setKey("ShiftLeft", true);
  keyboard.setKey("Backslash", true); /* Shift+\ = Ctrl+^ 得 | */
  EXPECT_EQ(downKeys(readAt(keyboard, 8, false)), 0b0001U) << "Ctrl";
  EXPECT_EQ(downKeys(readAt(keyboard, 2, false)), 0b1000U) << "^ 的位置";
  EXPECT_EQ(readAt(keyboard, 8, true), RELEASED) << "不带 Shift";
  keyboard.releaseAll();
  keyboard.setKey("Delete", true); /* 机器没有 DEL，按退格 */
  EXPECT_EQ(downKeys(readAt(keyboard, 9, false)), 0b0100U);
}

}  /* namespace */
