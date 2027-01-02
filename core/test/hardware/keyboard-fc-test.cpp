/*
 * ------------------------------------------------------------------------
 * 名称：keyboard-fc-test.cpp
 * 说明：Family BASIC 键盘的测试：矩阵扫描、行列计数器、美式符号与 Shift 转换、
 *       小键盘、共享位置、复位、全部松开与存档。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-25
 * 备注：扫描流程是 Family BASIC 用的：写 $05 复位，随后每行写 $04 读列 0、写 $06 读列 1。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <array>
#include <cstdint>

#include "logic/hardware/keyboard-fc/keyboard-fc.hpp"

namespace {

using ember::logic::hardware::KeyboardFc;

/** 按 Family BASIC 的流程读整个矩阵：scan[行][列] 是 $4017 位 1-4（按下为 0）。 */
std::array<std::array<std::uint8_t, 2>, 9> scan(KeyboardFc& keyboard) {
  std::array<std::array<std::uint8_t, 2>, 9> result{};
  keyboard.write(0x05);
  for (unsigned row = 0; row < 9; ++row) {
    keyboard.write(0x04);
    result[row][0] = keyboard.read();
    keyboard.write(0x06);
    result[row][1] = keyboard.read();
  }
  return result;
}

constexpr std::uint8_t RELEASED = 0x1E;

/** 一个宿主键组合及其唯一的矩阵目标；matrixShift 表示还要按下左 Shift。 */
struct KeyCase {
  const char* code;
  bool hostShift;
  unsigned row;
  unsigned column;
  unsigned bit;
  bool matrixShift;
};

/** 核对一个键组合只产生目标矩阵键及指定的左 Shift。 */
void expectKeyCase(const KeyCase& keyCase) {
  KeyboardFc keyboard;
  if (keyCase.hostShift) ASSERT_TRUE(keyboard.setKey("ShiftLeft", true)) << keyCase.code;
  ASSERT_TRUE(keyboard.setKey(keyCase.code, true));
  std::array<std::array<std::uint8_t, 2>, 9> expected{};
  for (auto& row : expected) row.fill(RELEASED);
  expected[keyCase.row][keyCase.column] = static_cast<std::uint8_t>(expected[keyCase.row][keyCase.column] & ~(1U << keyCase.bit));
  if (keyCase.matrixShift) expected[7][1] = static_cast<std::uint8_t>(expected[7][1] & ~(1U << 1));
  EXPECT_EQ(scan(keyboard), expected) << keyCase.code << "，宿主 Shift：" << keyCase.hostShift;
}

TEST(KeyboardFc, WithNoKeyPressedEveryPositionReadsOne) {
  KeyboardFc keyboard;
  for (const auto& row : scan(keyboard)) {
    EXPECT_EQ(row[0], RELEASED);
    EXPECT_EQ(row[1], RELEASED);
  }
}

TEST(KeyboardFc, ReadsZeroUntilEnabled) {
  KeyboardFc keyboard;
  keyboard.setKey("KeyA", true);
  EXPECT_EQ(keyboard.read(), 0) << "上电后没有使能";
  keyboard.write(0x05);
  keyboard.write(0x00);
  EXPECT_EQ(keyboard.read(), 0) << "位 2 为 0 时读出恒为 0";
}

TEST(KeyboardFc, APressedKeyShowsUpAtItsRowColumnAndBit) {
  KeyboardFc keyboard;
  // 第 6 行列 0 的位 4 是 A；第 6 行列 1 的位 1 是 X；第 8 行列 1 的位 2 是空格。
  keyboard.setKey("KeyA", true);
  keyboard.setKey("KeyX", true);
  keyboard.setKey("Space", true);
  const auto matrix = scan(keyboard);
  EXPECT_EQ(matrix[6][0], 0x0E);
  EXPECT_EQ(matrix[6][1], 0x1C);
  EXPECT_EQ(matrix[8][1], 0x1A);
  EXPECT_EQ(matrix[0][0], RELEASED);
  EXPECT_EQ(matrix[7][1], RELEASED);
}

TEST(KeyboardFc, ReleasingAKeyOrAllKeysRestoresTheMatrix) {
  KeyboardFc keyboard;
  keyboard.setKey("KeyQ", true);
  keyboard.setKey("F1", true);
  EXPECT_EQ(scan(keyboard)[7][0], 0x14) << "Q 在位 3，F1 在位 1";
  keyboard.setKey("KeyQ", false);
  EXPECT_EQ(scan(keyboard)[7][0], 0x1C);
  keyboard.releaseAll();
  EXPECT_EQ(scan(keyboard)[7][0], RELEASED);
}

TEST(KeyboardFc, TheRowCounterOnlyAdvancesWhenTheColumnLineFalls) {
  KeyboardFc keyboard;
  keyboard.write(0x05);
  EXPECT_EQ(keyboard.row(), 0U);
  keyboard.write(0x04);
  EXPECT_EQ(keyboard.row(), 0U) << "列线本来就是低，没有下降沿";
  keyboard.write(0x06);
  EXPECT_EQ(keyboard.row(), 0U);
  keyboard.write(0x04);
  EXPECT_EQ(keyboard.row(), 1U);
  keyboard.write(0x06);
  keyboard.write(0x06);
  keyboard.write(0x04);
  EXPECT_EQ(keyboard.row(), 2U);
}

TEST(KeyboardFc, TheResetBitReturnsToRowZeroAndTheTenthRowWrapsAround) {
  KeyboardFc keyboard;
  keyboard.write(0x05);
  for (unsigned step = 0; step < 4; ++step) {
    keyboard.write(0x06);
    keyboard.write(0x04);
  }
  EXPECT_EQ(keyboard.row(), 4U);
  keyboard.write(0x05);
  EXPECT_EQ(keyboard.row(), 0U);
  for (unsigned step = 0; step < 9; ++step) {
    keyboard.write(0x06);
    keyboard.write(0x04);
  }
  EXPECT_EQ(keyboard.row(), 9U);
  EXPECT_EQ(keyboard.read(), RELEASED) << "第 10 行没有键，使能时读出全 1（游戏用它检测键盘是否存在）";
  keyboard.write(0x06);
  keyboard.write(0x04);
  EXPECT_EQ(keyboard.row(), 0U) << "从第 10 行再加 1 回到第 0 行";
}

TEST(KeyboardFc, ResetClearsTheCountersAndTheEnableButKeepsTheKeys) {
  KeyboardFc keyboard;
  keyboard.setKey("KeyA", true);
  keyboard.write(0x05);
  keyboard.write(0x06);
  keyboard.write(0x04);
  ASSERT_EQ(keyboard.row(), 1U);
  keyboard.reset();
  EXPECT_EQ(keyboard.row(), 0U);
  EXPECT_EQ(keyboard.read(), 0);
  EXPECT_EQ(scan(keyboard)[6][0], 0x0E) << "按键保持";
}

TEST(KeyboardFc, UsSymbolsSelectTheRequiredMatrixKeyAndShift) {
  const KeyCase cases[] = {
      {"Backquote", false, 1, 0, 2, true}, {"Backquote", true, 1, 1, 4, true},
      {"BracketLeft", false, 0, 0, 3, false}, {"BracketLeft", true, 0, 0, 3, true},
      {"BracketRight", false, 0, 0, 4, false}, {"BracketRight", true, 0, 0, 4, true},
      {"Backslash", false, 0, 1, 3, false}, {"Backslash", true, 0, 1, 3, true},
      {"Minus", false, 1, 1, 3, false}, {"Minus", true, 1, 1, 1, true},
      {"Equal", false, 1, 1, 3, true}, {"Equal", true, 1, 0, 4, true},
      {"Semicolon", false, 1, 0, 4, false}, {"Semicolon", true, 1, 0, 3, false},
      {"Quote", false, 4, 1, 3, true}, {"Quote", true, 7, 1, 4, true},
      {"KeyA", true, 6, 0, 4, false},
      {"Digit1", true, 7, 1, 3, true}, {"Digit2", true, 1, 0, 2, false},
      {"Digit3", true, 6, 1, 4, true}, {"Digit4", true, 5, 1, 4, true},
      {"Digit5", true, 5, 1, 3, true}, {"Digit6", true, 1, 1, 4, false},
      {"Digit7", true, 4, 1, 4, true}, {"Digit8", true, 1, 0, 3, true},
      {"Digit9", true, 3, 1, 4, true}, {"Digit0", true, 3, 1, 3, true},
      {"Comma", true, 2, 1, 2, true}, {"Period", true, 2, 1, 1, true},
      {"Slash", true, 1, 1, 2, true}};
  for (const KeyCase& keyCase : cases) expectKeyCase(keyCase);
}

TEST(KeyboardFc, NumpadKeysTypeTheirCharactersRegardlessOfShift) {
  const KeyCase cases[] = {
      {"Numpad0", false, 2, 1, 4, false}, {"Numpad1", false, 7, 1, 3, false},
      {"Numpad2", false, 7, 1, 4, false}, {"Numpad3", false, 6, 1, 4, false},
      {"Numpad4", false, 5, 1, 4, false}, {"Numpad5", false, 5, 1, 3, false},
      {"Numpad6", false, 4, 1, 4, false}, {"Numpad7", false, 4, 1, 3, false},
      {"Numpad8", false, 3, 1, 4, false}, {"Numpad9", false, 3, 1, 3, false},
      {"NumpadDecimal", false, 2, 1, 1, false}, {"NumpadSubtract", false, 1, 1, 3, false},
      {"NumpadAdd", false, 1, 0, 4, true}, {"NumpadMultiply", false, 1, 0, 3, true},
      {"NumpadDivide", false, 1, 1, 2, false}, {"NumpadEnter", false, 0, 0, 2, false},
      {"Numpad2", true, 7, 1, 4, false}, {"NumpadAdd", true, 1, 0, 4, true}};
  for (const KeyCase& keyCase : cases) expectKeyCase(keyCase);
}

TEST(KeyboardFc, ChangingShiftRecalculatesKeysThatAreStillHeld) {
  KeyboardFc keyboard;
  keyboard.setKey("Digit2", true);
  EXPECT_EQ(scan(keyboard)[7][1], 0x0E) << "未按 Shift 时是 2";
  keyboard.setKey("ShiftLeft", true);
  EXPECT_EQ(scan(keyboard)[1][0], 0x1A) << "按住 2 再按 Shift 时是 @";
  EXPECT_EQ(scan(keyboard)[7][1], RELEASED) << "@ 不按矩阵 Shift";
  keyboard.setKey("ShiftRight", true);
  keyboard.setKey("ShiftLeft", false);
  EXPECT_EQ(scan(keyboard)[1][0], 0x1A) << "另一个 Shift 仍按住";
  keyboard.setKey("ShiftRight", false);
  EXPECT_EQ(scan(keyboard)[7][1], 0x0E) << "两个 Shift 都松开后恢复 2";
  keyboard.setKey("Digit2", false);
  for (const auto& row : scan(keyboard)) {
    EXPECT_EQ(row[0], RELEASED);
    EXPECT_EQ(row[1], RELEASED);
  }
}

TEST(KeyboardFc, ReleasingOneHostKeyDoesNotReleaseASharedMatrixPosition) {
  KeyboardFc keyboard;
  keyboard.setKey("Enter", true);
  keyboard.setKey("NumpadEnter", true);
  keyboard.setKey("Enter", false);
  EXPECT_EQ(scan(keyboard)[0][0], 0x1A);
  keyboard.setKey("NumpadEnter", false);
  EXPECT_EQ(scan(keyboard)[0][0], RELEASED);

  keyboard.setKey("Backspace", true);
  keyboard.setKey("Delete", true);
  keyboard.setKey("Delete", false);
  EXPECT_EQ(scan(keyboard)[8][1], 0x16);
  keyboard.setKey("Backspace", false);
  EXPECT_EQ(scan(keyboard)[8][1], RELEASED);
}

TEST(KeyboardFc, LoadingStateRestoresHostKeysAndTheirOrder) {
  KeyboardFc original;
  original.setKey("ShiftLeft", true);
  original.setKey("Digit8", true);
  ember::contracts::hardware::StateWriter writer;
  original.saveState(writer);
  ember::contracts::hardware::StateReader reader(writer.data());
  KeyboardFc restored;
  restored.loadState(reader);
  reader.finish();
  EXPECT_EQ(scan(restored), scan(original));
  restored.setKey("Digit8", false);
  restored.setKey("ShiftLeft", false);
  for (const auto& row : scan(restored)) {
    EXPECT_EQ(row[0], RELEASED);
    EXPECT_EQ(row[1], RELEASED);
  }
}

TEST(KeyboardFc, SomeKeysAnswerToMoreThanOneKeyName) {
  KeyboardFc keyboard;
  for (const char* code : {"Enter", "NumpadEnter"}) {
    keyboard.setKey(code, true);
    EXPECT_EQ(scan(keyboard)[0][0], 0x1A) << code;
    keyboard.setKey(code, false);
  }
  for (const char* code : {"Backspace", "Delete"}) {
    keyboard.setKey(code, true);
    EXPECT_EQ(scan(keyboard)[8][1], 0x16) << code << "：DEL 在第 8 行列 1 的位 3";
    keyboard.setKey(code, false);
  }
}

TEST(KeyboardFc, ShiftAloneDoesNotSetTheRomModifierLatch) {
  KeyboardFc keyboard;
  keyboard.setKey("ShiftLeft", true);
  EXPECT_EQ(scan(keyboard)[7][1], RELEASED);
  keyboard.setKey("Home", true);
  EXPECT_EQ(scan(keyboard)[7][1], 0x1C) << "Shift+Home 需要左 Shift";
  EXPECT_EQ(scan(keyboard)[8][0], 0x1C) << "Home";
  keyboard.setKey("ShiftLeft", false);
  keyboard.setKey("Home", false);
  keyboard.setKey("ShiftRight", true);
  EXPECT_EQ(scan(keyboard)[0][1], RELEASED);
  keyboard.setKey("Home", true);
  EXPECT_EQ(scan(keyboard)[0][1], 0x1A) << "Shift+Home 需要右 Shift";
}

TEST(KeyboardFc, AnUnknownKeyIsIgnored) {
  KeyboardFc keyboard;
  EXPECT_FALSE(keyboard.setKey("MediaPlayPause", true));
  EXPECT_TRUE(keyboard.setKey("KeyA", true));
  for (const auto& row : scan(keyboard)) {
    EXPECT_TRUE(row[0] == RELEASED || row[0] == 0x0E);
  }
}

TEST(KeyboardFc, EveryKeyOfTheMatrixCanBeReached) {
  struct MatrixCase {
    const char* code;
    bool hostShift;
    const char* extraCode = nullptr;
  };
  // 72 个位置各选一个美式宿主键组合；@、^、:、_ 由其他键位的上档字符到达。
  const MatrixCase cases[9][2][4] = {
      {{{"BracketRight", false}, {"BracketLeft", false}, {"Enter", false}, {"F8", false}},
       {{"Pause", false}, {"Backslash", false}, {"ShiftRight", false, "Home"}, {"AltRight", false}}},
      {{{"Semicolon", false}, {"Semicolon", true}, {"Digit2", true}, {"F7", false}},
       {{"Digit6", true}, {"Minus", false}, {"Slash", false}, {"IntlRo", false}}},
      {{{"KeyK", false}, {"KeyL", false}, {"KeyO", false}, {"F6", false}},
       {{"Digit0", false}, {"KeyP", false}, {"Comma", false}, {"Period", false}}},
      {{{"KeyJ", false}, {"KeyU", false}, {"KeyI", false}, {"F5", false}},
       {{"Digit8", false}, {"Digit9", false}, {"KeyN", false}, {"KeyM", false}}},
      {{{"KeyH", false}, {"KeyG", false}, {"KeyY", false}, {"F4", false}},
       {{"Digit6", false}, {"Digit7", false}, {"KeyV", false}, {"KeyB", false}}},
      {{{"KeyD", false}, {"KeyR", false}, {"KeyT", false}, {"F3", false}},
       {{"Digit4", false}, {"Digit5", false}, {"KeyC", false}, {"KeyF", false}}},
      {{{"KeyA", false}, {"KeyS", false}, {"KeyW", false}, {"F2", false}},
       {{"Digit3", false}, {"KeyE", false}, {"KeyZ", false}, {"KeyX", false}}},
      {{{"ControlLeft", false}, {"KeyQ", false}, {"Escape", false}, {"F1", false}},
       {{"Digit2", false}, {"Digit1", false}, {"AltLeft", false}, {"ShiftLeft", false, "Home"}}},
      {{{"ArrowLeft", false}, {"ArrowRight", false}, {"ArrowUp", false}, {"Home", false}},
       {{"Insert", false}, {"Backspace", false}, {"Space", false}, {"ArrowDown", false}}}};
  for (unsigned row = 0; row < 9; ++row) {
    for (unsigned column = 0; column < 2; ++column) {
      for (unsigned index = 0; index < 4; ++index) {
        const MatrixCase& keyCase = cases[row][column][index];
        KeyboardFc keyboard;
        if (keyCase.hostShift) ASSERT_TRUE(keyboard.setKey("ShiftLeft", true)) << keyCase.code;
        ASSERT_TRUE(keyboard.setKey(keyCase.code, true)) << keyCase.code;
        if (keyCase.extraCode != nullptr) ASSERT_TRUE(keyboard.setKey(keyCase.extraCode, true)) << keyCase.extraCode;
        const auto matrix = scan(keyboard);
        for (unsigned r = 0; r < 9; ++r) {
          for (unsigned c = 0; c < 2; ++c) {
            std::uint8_t expected = RELEASED;
            if (r == row && c == column) expected = static_cast<std::uint8_t>(expected & ~(1U << (4 - index)));
            if (keyCase.extraCode != nullptr && r == 8 && c == 0) expected = static_cast<std::uint8_t>(expected & ~(1U << 1));
            EXPECT_EQ(matrix[r][c], expected) << keyCase.code << " 行 " << r << " 列 " << c;
          }
        }
      }
    }
  }
}

}  // namespace
