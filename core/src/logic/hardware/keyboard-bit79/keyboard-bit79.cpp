/*
 * ------------------------------------------------------------------------
 * 名称：keyboard-bit79.cpp
 * 说明：普泽 Bit 79 矩阵键盘的实现：扫描协议、键位表与矩阵重建。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-30
 * 备注：无
 * ------------------------------------------------------------------------
 */

#include "logic/hardware/keyboard-bit79/keyboard-bit79.hpp"

#include <algorithm>

namespace ember::logic::hardware {

namespace {

/** 写 $4016 的三个扫描控制位。 */
constexpr std::uint8_t BIT_STROBE = 0x01;
constexpr std::uint8_t BIT_ENABLE = 0x02;
constexpr std::uint8_t BIT_NEXT_ROW = 0x04;

/** 一个键位：PC 的键位名（KeyboardEvent.code）与它在矩阵里的行列。 */
struct KeyPosition {
  const char* code;
  std::uint8_t row;
  std::uint8_t column;
};

/**
 * 键位表：按固件的普通键码表（$C031）逐格对应。
 * 固件把 8 次读出的位攒成一个字节后从最低位开始处理，
 * 所以键码表的列 0 对应第 8 次读出（这里的列 7），列序与读出顺序相反。
 * 四个修饰键占着普通表里的空格，按扫描值选表（$C240 与 $C6DD）：
 * $2C（5 行 3 列）选 BASIC 命令表（用 PC 的 Alt），$24（4 行 3 列）选控制码表（Ctrl），
 * $14（2 行 3 列）与 $0F（1 行 0 列）都选上档表（左右 Shift）。
 * 空格在 0 行 6 列；方向键是控制码 F0-F3（上、下、左、右）。
 */
constexpr KeyPosition KEYS[] = {
    {"Space", 0, 6}, {"ArrowUp", 0, 4}, {"ArrowLeft", 0, 3},
    {"ShiftRight", 1, 0}, {"Slash", 1, 2}, {"NumpadDivide", 1, 2},
    {"Period", 1, 6}, {"NumpadDecimal", 1, 6}, {"Comma", 1, 7},
    {"KeyC", 2, 0}, {"KeyV", 2, 1}, {"KeyB", 2, 2}, {"ShiftLeft", 2, 3},
    {"KeyZ", 2, 4}, {"KeyX", 2, 5}, {"KeyN", 2, 6}, {"KeyM", 2, 7},
    {"Enter", 3, 0}, {"NumpadEnter", 3, 0}, {"Quote", 3, 1}, {"Semicolon", 3, 2},
    {"KeyL", 3, 6}, {"KeyK", 3, 7},
    {"KeyD", 4, 0}, {"KeyF", 4, 1}, {"KeyG", 4, 2},
    {"ControlLeft", 4, 3}, {"ControlRight", 4, 3},
    {"KeyA", 4, 4}, {"KeyS", 4, 5}, {"KeyH", 4, 6}, {"KeyJ", 4, 7},
    {"KeyE", 5, 0}, {"KeyR", 5, 1}, {"KeyT", 5, 2},
    {"AltLeft", 5, 3}, {"AltRight", 5, 3},
    {"KeyQ", 5, 4}, {"KeyW", 5, 5}, {"KeyY", 5, 6}, {"KeyU", 5, 7},
    {"BracketRight", 6, 0}, {"BracketLeft", 6, 1}, {"KeyP", 6, 2},
    {"KeyO", 6, 6}, {"KeyI", 6, 7},
    {"Digit3", 7, 0}, {"Numpad3", 7, 0}, {"Digit4", 7, 1}, {"Numpad4", 7, 1},
    {"Digit5", 7, 2}, {"Numpad5", 7, 2}, {"Backquote", 7, 3},
    {"Digit1", 7, 4}, {"Numpad1", 7, 4}, {"Digit2", 7, 5}, {"Numpad2", 7, 5},
    {"Digit6", 7, 6}, {"Numpad6", 7, 6}, {"Digit7", 7, 7}, {"Numpad7", 7, 7},
    {"Equal", 8, 0}, {"Minus", 8, 1}, {"NumpadSubtract", 8, 1},
    {"Digit0", 8, 2}, {"Numpad0", 8, 2}, {"Digit9", 8, 6}, {"Numpad9", 8, 6},
    {"Digit8", 8, 7}, {"Numpad8", 8, 7},
    {"ArrowRight", 9, 0}, {"ArrowDown", 9, 2}, {"Backslash", 9, 6},
    {"Backspace", 9, 7}, {"Delete", 9, 7}};

}  /* namespace */

KeyboardBit79::KeyboardBit79() : pressed_(std::size(KEYS), false) {
  rebuildMatrix();
}

void KeyboardBit79::write(std::uint8_t value) {
  const std::uint8_t lines = value & (BIT_STROBE | BIT_ENABLE | BIT_NEXT_ROW);
  /* 位 1 为 0：扫描回到第 0 行（固件每轮扫描先写 $00）。 */
  if ((lines & BIT_ENABLE) == 0) row_ = 0;
  /* 位 2 的上升沿：换到下一行，第 9 行之后回到第 0 行。 */
  if ((lines & BIT_NEXT_ROW) != 0 && (lastWrite_ & BIT_NEXT_ROW) == 0) row_ = (row_ + 1) % ROWS;
  /* 位 0 的下降沿：列计数复位（固件读一行的 8 列之前先写 $03 再写 $02）。 */
  if ((lines & BIT_STROBE) == 0 && (lastWrite_ & BIT_STROBE) != 0) column_ = 0;
  lastWrite_ = lines;
}

std::uint8_t KeyboardBit79::read() {
  const std::uint8_t value = matrix_[row_][column_] != 0 ? DATA_MASK : 0;
  column_ = (column_ + 1) % COLUMNS;
  return value;
}

bool KeyboardBit79::setKey(std::string_view code, bool down) {
  bool found = false;
  for (std::size_t index = 0; index < std::size(KEYS); ++index) {
    if (KEYS[index].code == code) {
      pressed_[index] = down;
      found = true;
    }
  }
  if (found) rebuildMatrix();
  return found;
}

void KeyboardBit79::releaseAll() {
  std::fill(pressed_.begin(), pressed_.end(), false);
  rebuildMatrix();
}

void KeyboardBit79::reset() {
  row_ = 0;
  column_ = 0;
  lastWrite_ = 0;
}

/** 共享位置（左右 Ctrl、Enter 与小键盘回车等）在任一宿主键按下时就是按下。 */
void KeyboardBit79::rebuildMatrix() {
  for (auto& row : matrix_) row.fill(0);
  for (std::size_t index = 0; index < std::size(KEYS); ++index) {
    if (pressed_[index]) matrix_[KEYS[index].row][KEYS[index].column] = 1;
  }
}

}  /* namespace ember::logic::hardware */
