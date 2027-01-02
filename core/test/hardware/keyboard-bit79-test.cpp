/*
 * ------------------------------------------------------------------------
 * 名称：keyboard-bit79-test.cpp
 * 说明：普泽 Bit 79 矩阵键盘的扫描协议、键位映射、共享位置与存读档测试。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-30
 * 备注：扫描序列按固件的写法：写 $00、$02 回到第 0 行；
 *       每行先写 $03、$02 复位列计数，读 8 次，再写 $06、$02 换行。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <vector>

#include "contracts/hardware/state-stream.hpp"
#include "logic/hardware/keyboard-bit79/keyboard-bit79.hpp"

namespace {

namespace hw = ember::contracts::hardware;
using ember::logic::hardware::KeyboardBit79;

/** 按固件的扫描序列读一遍整个矩阵：每行 8 次读，先读出的位在字节高位。 */
std::array<std::uint8_t, KeyboardBit79::ROWS> scanAll(KeyboardBit79& keyboard) {
  std::array<std::uint8_t, KeyboardBit79::ROWS> rows{};
  keyboard.write(0x00);
  keyboard.write(0x02);
  for (unsigned row = 0; row < KeyboardBit79::ROWS; ++row) {
    keyboard.write(0x03);
    keyboard.write(0x02);
    std::uint8_t value = 0;
    for (unsigned column = 0; column < KeyboardBit79::COLUMNS; ++column) {
      value = static_cast<std::uint8_t>((value << 1) | (keyboard.read() >> 1));
    }
    rows[row] = value;
    keyboard.write(0x06);
    keyboard.write(0x02);
  }
  return rows;
}

/** 只有指定行列按下的矩阵。 */
std::array<std::uint8_t, KeyboardBit79::ROWS> only(unsigned row, unsigned column) {
  std::array<std::uint8_t, KeyboardBit79::ROWS> rows{};
  rows[row] = static_cast<std::uint8_t>(0x80U >> column);
  return rows;
}

TEST(KeyboardBit79, ScansLettersAtTheirFirmwarePositions) {
  KeyboardBit79 keyboard;
  EXPECT_TRUE(keyboard.setKey("KeyA", true));
  EXPECT_EQ(scanAll(keyboard), only(4, 4));
  keyboard.setKey("KeyA", false);
  EXPECT_TRUE(keyboard.setKey("Enter", true));
  EXPECT_EQ(scanAll(keyboard), only(3, 0));
  keyboard.setKey("Enter", false);
  EXPECT_TRUE(keyboard.setKey("Digit1", true));
  EXPECT_EQ(scanAll(keyboard), only(7, 4));
}

TEST(KeyboardBit79, SpaceAndArrowsScanAtTheirFirmwarePositions) {
  KeyboardBit79 keyboard;
  EXPECT_TRUE(keyboard.setKey("Space", true));
  EXPECT_EQ(scanAll(keyboard), only(0, 6));
  keyboard.releaseAll();
  keyboard.setKey("ArrowUp", true);
  EXPECT_EQ(scanAll(keyboard), only(0, 4));
  keyboard.releaseAll();
  keyboard.setKey("ArrowLeft", true);
  EXPECT_EQ(scanAll(keyboard), only(0, 3));
  keyboard.releaseAll();
  keyboard.setKey("ArrowDown", true);
  EXPECT_EQ(scanAll(keyboard), only(9, 2));
  keyboard.releaseAll();
  keyboard.setKey("ArrowRight", true);
  EXPECT_EQ(scanAll(keyboard), only(9, 0));
}

TEST(KeyboardBit79, ModifierKeysOccupyTheirOwnCells) {
  KeyboardBit79 keyboard;
  keyboard.setKey("ShiftLeft", true);
  EXPECT_EQ(scanAll(keyboard), only(2, 3));
  keyboard.releaseAll();
  keyboard.setKey("ShiftRight", true);
  EXPECT_EQ(scanAll(keyboard), only(1, 0));
  keyboard.releaseAll();
  keyboard.setKey("ControlRight", true);
  EXPECT_EQ(scanAll(keyboard), only(4, 3));
  keyboard.releaseAll();
  keyboard.setKey("AltLeft", true);
  EXPECT_EQ(scanAll(keyboard), only(5, 3)) << "PC 的 Alt 是机器上的 BASIC 命令键";
}

TEST(KeyboardBit79, SharedPositionsStayPressedUntilEveryHostKeyIsReleased) {
  KeyboardBit79 keyboard;
  keyboard.setKey("Enter", true);
  keyboard.setKey("NumpadEnter", true);
  keyboard.setKey("Enter", false);
  EXPECT_EQ(scanAll(keyboard), only(3, 0));
  keyboard.setKey("NumpadEnter", false);
  EXPECT_EQ(scanAll(keyboard), (std::array<std::uint8_t, KeyboardBit79::ROWS>{}));
}

TEST(KeyboardBit79, UnknownKeysAreIgnoredAndReleaseAllClearsTheMatrix) {
  KeyboardBit79 keyboard;
  EXPECT_FALSE(keyboard.setKey("F13", true));
  keyboard.setKey("KeyM", true);
  keyboard.setKey("KeyN", true);
  keyboard.releaseAll();
  EXPECT_EQ(scanAll(keyboard), (std::array<std::uint8_t, KeyboardBit79::ROWS>{}));
}

TEST(KeyboardBit79, ResetRestartsTheScanButKeepsPressedKeys) {
  KeyboardBit79 keyboard;
  keyboard.setKey("KeyZ", true);
  keyboard.write(0x00);
  keyboard.write(0x02);
  keyboard.write(0x06);
  keyboard.write(0x02);
  keyboard.reset();
  EXPECT_EQ(scanAll(keyboard), only(2, 4));
}

TEST(KeyboardBit79, SaveAndLoadRoundTripKeepsKeysAndScanPosition) {
  KeyboardBit79 keyboard;
  keyboard.setKey("KeyQ", true);
  keyboard.setKey("ShiftLeft", true);
  keyboard.write(0x00);
  keyboard.write(0x02);
  keyboard.write(0x06);
  keyboard.write(0x02);
  hw::StateWriter out;
  keyboard.saveState(out);
  const std::vector<std::uint8_t> saved = out.take();

  KeyboardBit79 restored;
  hw::StateReader in(saved);
  restored.loadState(in);
  in.finish();
  hw::StateWriter again;
  restored.saveState(again);
  EXPECT_EQ(again.take(), saved);
  EXPECT_EQ(scanAll(restored), scanAll(keyboard));
}

}  /* namespace */
