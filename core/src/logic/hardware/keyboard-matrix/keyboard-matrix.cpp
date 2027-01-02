/*
 * ------------------------------------------------------------------------
 * 名称：keyboard-matrix.cpp
 * 说明：半边矩阵键盘的实现：扫描控制、三张键位表与接线换算。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-24
 * 备注：无
 * ------------------------------------------------------------------------
 */

#include "logic/hardware/keyboard-matrix/keyboard-matrix.hpp"

#include <span>

namespace ember::logic::hardware {

namespace {

/* 写 $4016 的值：位 2 为 1 才是扫描控制。 */
constexpr std::uint8_t BIT_SCAN = 0x04;constexpr std::uint8_t BIT_STROBE = 0x01;
constexpr std::uint8_t BIT_HALF = 0x02;constexpr std::uint8_t SCAN_RESET = 0x05;
constexpr std::uint8_t SCAN_NEXT_POSITION = 0x04;
constexpr std::uint8_t SCAN_TOGGLE_HALF = 0x06;

/** 半边的下标。 */
constexpr unsigned FIRST_HALF = 0;
constexpr unsigned SECOND_HALF = 1;

/** “扩展键盘”标志：位置 10 后半边的第 1 个键。 */
constexpr unsigned EXTENDED_FLAG_POSITION = 10;
constexpr std::uint8_t EXTENDED_FLAG_KEYS = 0x01;

/* 小霸王键位表里会随接线换位的键：都在前半边。 */
constexpr unsigned ALT_POSITION = 11;
constexpr unsigned ALT_BIT = 0;
constexpr unsigned PAUSE_POSITION = 13;
constexpr unsigned PAUSE_BIT = 2;
constexpr unsigned SECOND_SPACE_BIT = 3;
constexpr unsigned END_POSITION = 2;
constexpr unsigned END_BIT = 3;

/** 一个键位：PC 的键位名（KeyboardEvent.code）与它在矩阵里的位置。 */
struct KeyPosition {
  const char* code;
  /** 扫描位置，1 到 13。 */
  std::uint8_t position;
  /** 0 前半边，1 后半边。 */
  std::uint8_t half;
  /** 半边里的键序号，0 到 3，对应 $4017 的位 1 到 4。 */
  std::uint8_t bit;
};

/** 小霸王键位表：位置 10 没有键位名（见“扩展键盘”标志）。 */
constexpr KeyPosition SUBOR_KEYS[] = {
    {"Digit4", 1, 0, 0}, {"KeyG", 1, 0, 1}, {"KeyF", 1, 0, 2}, {"KeyC", 1, 0, 3},
    {"F2", 1, 1, 0}, {"KeyE", 1, 1, 1}, {"Digit5", 1, 1, 2}, {"KeyV", 1, 1, 3},
    {"Digit2", 2, 0, 0}, {"KeyD", 2, 0, 1}, {"KeyS", 2, 0, 2}, {"End", 2, 0, 3},
    {"F1", 2, 1, 0}, {"KeyW", 2, 1, 1}, {"Digit3", 2, 1, 2}, {"KeyX", 2, 1, 3},
    {"Insert", 3, 0, 0}, {"Backspace", 3, 0, 1}, {"PageDown", 3, 0, 2}, {"ArrowRight", 3, 0, 3},
    {"F8", 3, 1, 0}, {"PageUp", 3, 1, 1}, {"Delete", 3, 1, 2}, {"Home", 3, 1, 3},
    {"Digit9", 4, 0, 0}, {"KeyI", 4, 0, 1}, {"KeyL", 4, 0, 2}, {"Comma", 4, 0, 3},
    {"F5", 4, 1, 0}, {"KeyO", 4, 1, 1}, {"Digit0", 4, 1, 2}, {"Period", 4, 1, 3},
    {"BracketRight", 5, 0, 0}, {"Enter", 5, 0, 1}, {"NumpadEnter", 5, 0, 1}, {"ArrowUp", 5, 0, 2},
    {"ArrowLeft", 5, 0, 3},
    {"F7", 5, 1, 0}, {"BracketLeft", 5, 1, 1}, {"Backslash", 5, 1, 2}, {"ArrowDown", 5, 1, 3},
    {"KeyQ", 6, 0, 0}, {"CapsLock", 6, 0, 1}, {"KeyZ", 6, 0, 2}, {"Tab", 6, 0, 3},
    {"Escape", 6, 1, 0}, {"KeyA", 6, 1, 1}, {"Digit1", 6, 1, 2}, {"ControlLeft", 6, 1, 3},
    {"Digit7", 7, 0, 0}, {"KeyY", 7, 0, 1}, {"KeyK", 7, 0, 2}, {"KeyM", 7, 0, 3},
    {"F4", 7, 1, 0}, {"KeyU", 7, 1, 1}, {"Digit8", 7, 1, 2}, {"KeyJ", 7, 1, 3},
    {"Minus", 8, 0, 0}, {"Semicolon", 8, 0, 1}, {"Quote", 8, 0, 2}, {"Slash", 8, 0, 3},
    {"F6", 8, 1, 0}, {"KeyP", 8, 1, 1}, {"Equal", 8, 1, 2}, {"ShiftLeft", 8, 1, 3}, {"ShiftRight", 8, 1, 3},
    {"KeyT", 9, 0, 0}, {"KeyH", 9, 0, 1}, {"KeyN", 9, 0, 2}, {"Space", 9, 0, 3},
    {"F3", 9, 1, 0}, {"KeyR", 9, 1, 1}, {"Digit6", 9, 1, 2}, {"KeyB", 9, 1, 3},
    {"AltLeft", 11, 0, 0}, {"Numpad4", 11, 0, 1}, {"Numpad7", 11, 0, 2}, {"F11", 11, 0, 3},
    {"F12", 11, 1, 0}, {"Numpad1", 11, 1, 1}, {"Numpad2", 11, 1, 2}, {"Numpad8", 11, 1, 3},
    {"NumpadSubtract", 12, 0, 0}, {"NumpadAdd", 12, 0, 1}, {"NumpadMultiply", 12, 0, 2}, {"Numpad9", 12, 0, 3},
    {"F10", 12, 1, 0}, {"Numpad5", 12, 1, 1}, {"NumpadDivide", 12, 1, 2}, {"NumLock", 12, 1, 3},
    {"Backquote", 13, 0, 0}, {"Numpad6", 13, 0, 1}, {"Pause", 13, 0, 2}, {"Space", 13, 0, 3},
    {"F9", 13, 1, 0}, {"Numpad3", 13, 1, 1}, {"NumpadDecimal", 13, 1, 2}, {"Numpad0", 13, 1, 3}};

/** 步步高键位表：位置 10 没有键位名（见“扩展键盘”标志）。 */
constexpr KeyPosition BBG_KEYS[] = {
    {"Digit4", 1, 0, 0}, {"KeyG", 1, 0, 1}, {"KeyF", 1, 0, 2}, {"KeyC", 1, 0, 3},
    {"F2", 1, 1, 0}, {"KeyE", 1, 1, 1}, {"Digit5", 1, 1, 2}, {"KeyV", 1, 1, 3},
    {"Digit2", 2, 0, 0}, {"KeyD", 2, 0, 1}, {"KeyS", 2, 0, 2}, {"End", 2, 0, 3},
    {"F1", 2, 1, 0}, {"KeyW", 2, 1, 1}, {"Digit3", 2, 1, 2}, {"KeyX", 2, 1, 3},
    {"Insert", 3, 0, 0}, {"Backspace", 3, 0, 1}, {"PageDown", 3, 0, 2}, {"ArrowRight", 3, 0, 3},
    {"F8", 3, 1, 0}, {"PageUp", 3, 1, 1}, {"Delete", 3, 1, 2}, {"Home", 3, 1, 3},
    {"Digit9", 4, 0, 0}, {"KeyI", 4, 0, 1}, {"KeyL", 4, 0, 2}, {"Comma", 4, 0, 3},
    {"F5", 4, 1, 0}, {"KeyO", 4, 1, 1}, {"Digit0", 4, 1, 2}, {"Period", 4, 1, 3},
    {"BracketRight", 5, 0, 0}, {"Enter", 5, 0, 1}, {"NumpadEnter", 5, 0, 1}, {"ArrowUp", 5, 0, 2},
    {"ArrowLeft", 5, 0, 3},
    {"F7", 5, 1, 0}, {"BracketLeft", 5, 1, 1}, {"Backslash", 5, 1, 2}, {"ArrowDown", 5, 1, 3},
    {"KeyQ", 6, 0, 0}, {"CapsLock", 6, 0, 1}, {"KeyZ", 6, 0, 2}, {"Pause", 6, 0, 3},
    {"Escape", 6, 1, 0}, {"KeyA", 6, 1, 1}, {"Digit1", 6, 1, 2}, {"ControlLeft", 6, 1, 3},
    {"ControlRight", 6, 1, 3},
    {"Digit7", 7, 0, 0}, {"KeyY", 7, 0, 1}, {"KeyK", 7, 0, 2}, {"KeyM", 7, 0, 3},
    {"F4", 7, 1, 0}, {"KeyU", 7, 1, 1}, {"Digit8", 7, 1, 2}, {"KeyJ", 7, 1, 3},
    {"Minus", 8, 0, 0}, {"Semicolon", 8, 0, 1}, {"Quote", 8, 0, 2}, {"Slash", 8, 0, 3},
    {"F6", 8, 1, 0}, {"KeyP", 8, 1, 1}, {"Equal", 8, 1, 2}, {"ShiftLeft", 8, 1, 3}, {"ShiftRight", 8, 1, 3},
    {"KeyT", 9, 0, 0}, {"KeyH", 9, 0, 1}, {"KeyN", 9, 0, 2}, {"Space", 9, 0, 3},
    {"F3", 9, 1, 0}, {"KeyR", 9, 1, 1}, {"Digit6", 9, 1, 2}, {"KeyB", 9, 1, 3},
    {"Numpad4", 11, 0, 1}, {"Numpad7", 11, 0, 2}, {"F11", 11, 0, 3},
    {"F12", 11, 1, 0}, {"Numpad1", 11, 1, 1}, {"Numpad2", 11, 1, 2}, {"Numpad8", 11, 1, 3},
    {"NumpadSubtract", 12, 0, 0}, {"NumpadAdd", 12, 0, 1}, {"NumpadMultiply", 12, 0, 2}, {"Numpad9", 12, 0, 3},
    {"F10", 12, 1, 0}, {"Numpad5", 12, 1, 1}, {"NumpadDivide", 12, 1, 2}, {"NumLock", 12, 1, 3},
    {"Backquote", 13, 0, 0}, {"Numpad6", 13, 0, 1}, {"AltLeft", 13, 0, 2}, {"AltRight", 13, 0, 2},
    {"Tab", 13, 0, 3},
    {"F9", 13, 1, 0}, {"Numpad3", 13, 1, 1}, {"NumpadDecimal", 13, 1, 2}, {"Numpad0", 13, 1, 3}};

/* 裕兴 BS2 键位表：由 BIOS 键码表（$BAA9）与扫描解码器逐指令反推：
   $B995 的 ASL/ROR 循环把字节位反转，表索引 0-3 = $06 后读的后半边位 4-1，
   索引 4-7 = $04 后读的前半边位 4-1。9 个位置。机器没有独立小键盘，
   小键盘的键映射到对应主键，NumLock 等没有对应不登记。
   上档符号与 @ : ^、小键盘 + * 由 rebuildBs2 按 Shift/Ctrl 状态换算，这里只登记主键与修饰键。
   功能键键码是 F0-F7：宏展开按键码减 $F0 取槽，RUN 在键码 F7（PC 的 F8）。反斜杠是真实键位。 */
constexpr KeyPosition BS2_KEYS[] = {
    {"F8", 1, 0, 0}, {"Enter", 1, 0, 1}, {"NumpadEnter", 1, 0, 1}, {"BracketLeft", 1, 0, 2}, {"BracketRight", 1, 0, 3}, {"Backslash", 1, 1, 2},
    {"F7", 2, 0, 0}, {"Semicolon", 2, 0, 3}, {"Slash", 2, 1, 1}, {"NumpadDivide", 2, 1, 1}, {"Minus", 2, 1, 2}, {"NumpadSubtract", 2, 1, 2},
    {"F6", 3, 0, 0}, {"KeyO", 3, 0, 1}, {"KeyL", 3, 0, 2}, {"KeyK", 3, 0, 3}, {"Period", 3, 1, 0}, {"NumpadDecimal", 3, 1, 0}, {"Comma", 3, 1, 1}, {"KeyP", 3, 1, 2}, {"Digit0", 3, 1, 3}, {"Numpad0", 3, 1, 3},
    {"F5", 4, 0, 0}, {"KeyI", 4, 0, 1}, {"KeyU", 4, 0, 2}, {"KeyJ", 4, 0, 3}, {"KeyM", 4, 1, 0}, {"KeyN", 4, 1, 1}, {"Digit9", 4, 1, 2}, {"Numpad9", 4, 1, 2}, {"Digit8", 4, 1, 3}, {"Numpad8", 4, 1, 3},
    {"F4", 5, 0, 0}, {"KeyY", 5, 0, 1}, {"KeyG", 5, 0, 2}, {"KeyH", 5, 0, 3}, {"KeyB", 5, 1, 0}, {"KeyV", 5, 1, 1}, {"Digit7", 5, 1, 2}, {"Numpad7", 5, 1, 2}, {"Digit6", 5, 1, 3}, {"Numpad6", 5, 1, 3},
    {"F3", 6, 0, 0}, {"KeyT", 6, 0, 1}, {"KeyR", 6, 0, 2}, {"KeyD", 6, 0, 3}, {"KeyF", 6, 1, 0}, {"KeyC", 6, 1, 1}, {"Digit5", 6, 1, 2}, {"Numpad5", 6, 1, 2}, {"Digit4", 6, 1, 3}, {"Numpad4", 6, 1, 3},
    {"F2", 7, 0, 0}, {"KeyW", 7, 0, 1}, {"KeyS", 7, 0, 2}, {"KeyA", 7, 0, 3}, {"KeyX", 7, 1, 0}, {"KeyZ", 7, 1, 1}, {"KeyE", 7, 1, 2}, {"Digit3", 7, 1, 3}, {"Numpad3", 7, 1, 3},
    {"F1", 8, 0, 0}, {"Escape", 8, 0, 1}, {"KeyQ", 8, 0, 2}, {"Digit1", 8, 1, 2}, {"Numpad1", 8, 1, 2}, {"Digit2", 8, 1, 3}, {"Numpad2", 8, 1, 3},
    {"ArrowUp", 9, 0, 1}, {"ArrowRight", 9, 0, 2}, {"ArrowLeft", 9, 0, 3}, {"ArrowDown", 9, 1, 0}, {"Space", 9, 1, 1}, {"Backspace", 9, 1, 2},
    /* 修饰键不在键码表里，BIOS 直接查扫描字节（$B9A9 起）：
       Shift=pos8 前半边位 4（$6F），Ctrl=pos8 后半边位 1（$70），Alt=$FF 键=pos1 后半边位 1（$72）。 */
    {"ShiftLeft", 8, 0, 3}, {"ShiftRight", 8, 0, 3}, {"ControlLeft", 8, 1, 0}, {"ControlRight", 8, 1, 0},
    {"AltLeft", 1, 1, 0}, {"AltRight", 1, 1, 0},
    /* = ' DEL 与小键盘 + * 在机器上是 Ctrl 组合或没有对应，登记在位置 0，由 rebuildBs2 换算。 */
    {"Equal", 0, 0, 0}, {"Quote", 0, 0, 0}, {"Delete", 0, 0, 0},
    {"NumpadAdd", 0, 0, 0}, {"NumpadMultiply", 0, 0, 0}};

/** 键位表。 */
std::span<const KeyPosition> keyTable(KeyboardMatrix::KeyTable table) {
  if (table == KeyboardMatrix::KeyTable::Bbg) return BBG_KEYS;
  if (table == KeyboardMatrix::KeyTable::Bs2) return BS2_KEYS;
  return SUBOR_KEYS;
}

}  /* namespace */

KeyboardMatrix::KeyboardMatrix(KeyTable table) : table_(table), pressed_(keyTable(table).size(), false) {
  rebuildMatrix();
}

/** 换接线方式：扫描位置回到起点，按新接线重建矩阵。 */
void KeyboardMatrix::setLayout(Layout layout, bool altAtEnd) {
  layout_ = layout;
  altAtEnd_ = altAtEnd;
  reset();
  rebuildMatrix();
}

void KeyboardMatrix::reset() {
  position_ = 0;
  firstHalf_ = false;
  strobe_ = false;
  halfLineHigh_ = false;
  row_ = 0;
}

/**
 * 完整接线按两条线的边沿扩描：位 0 从 1 变 0 回到位置 1 的前半边，位 1 从 1 变 0 位置加 1
 * （过了位置 13 回到位置 1），位 1 为 1 时读后半边。固件先写 $04 再写 $06 与先写 $06 再写 $04
 * 都能扩描，后一种不会先让位置加 1。
 */
void KeyboardMatrix::writeByEdges(std::uint8_t value) {
  const bool strobe = (value & BIT_STROBE) != 0;
  if (strobe_ && !strobe) {
    row_ = 0;
    halfLineHigh_ = false;
  }
  strobe_ = strobe;
  const bool wasHigh = halfLineHigh_;
  halfLineHigh_ = (value & BIT_HALF) != 0;
  if (wasHigh && !halfLineHigh_) row_ = (row_ + 1) % POSITIONS;
  position_ = row_ + 1;
  firstHalf_ = !halfLineHigh_;
}

/** 写 $4016：$05 回到起点，$04 位置加 1 并翻转半边（过了最后一个位置回到 0），$06 只翻转半边。 */
void KeyboardMatrix::write(std::uint8_t value) {
  if ((value & BIT_SCAN) == 0) return;
  if (layout_ == Layout::Full || layout_ == Layout::FullAltAtPause) {
    writeByEdges(value);
    return;
  }
  if (value == SCAN_RESET) {
    firstHalf_ = false;
    position_ = 0;
  } else if (value == SCAN_NEXT_POSITION) {
    if (++position_ > lastPosition()) position_ = 0;
    firstHalf_ = !firstHalf_;
  } else if (value == SCAN_TOGGLE_HALF) {
    firstHalf_ = !firstHalf_;
  }
}

/** 读 $4017：位置 1 到 13 上当前半边的 4 个键放在位 1-4（按下为 0），位置 0 读出全部松开。 */
std::uint8_t KeyboardMatrix::read() const {
  std::uint8_t value = DATA_MASK;
  if (position_ >= 1 && position_ <= POSITIONS) {
    const std::uint8_t down = matrix_[position_][firstHalf_ ? FIRST_HALF : SECOND_HALF];
    value = static_cast<std::uint8_t>(value & ~(down << 1));
  }
  return value;
}

/** 按键位表找到所有对应的位置（左右 Shift、两处空格等）。 */
bool KeyboardMatrix::setKey(std::string_view code, bool down) {
  bool found = false;
  const std::span<const KeyPosition> table = keyTable(table_);
  for (std::size_t index = 0; index < table.size(); ++index) {
    if (code == table[index].code) {
      pressed_[index] = down;
      found = true;
    }
  }
  if (found) rebuildMatrix();
  return found;
}

void KeyboardMatrix::releaseAll() {
  pressed_.assign(pressed_.size(), false);
  rebuildMatrix();
}

unsigned KeyboardMatrix::lastPosition() const {
  return layout_ == Layout::Reduced ? REDUCED_POSITIONS : POSITIONS;
}

/** 由按下的键位算出矩阵，再按接线把 Alt、Pause 换位，最后放上“扩展键盘”标志。 */
void KeyboardMatrix::rebuildMatrix() {
  if (table_ == KeyTable::Bs2) {
    rebuildBs2();
    return;
  }
  for (auto& position : matrix_) position.fill(0);
  if (layout_ != Layout::FullAltAtPause) matrix_[EXTENDED_FLAG_POSITION][SECOND_HALF] = EXTENDED_FLAG_KEYS;
  const bool altSwapped = layout_ == Layout::Extended || layout_ == Layout::FullAltAtPause;
  const std::span<const KeyPosition> table = keyTable(table_);
  for (std::size_t index = 0; index < table.size(); ++index) {
    if (!pressed_[index]) continue;
    unsigned position = table[index].position;
    const unsigned half = table[index].half;
    unsigned bit = table[index].bit;
    if (altSwapped && half == FIRST_HALF) {
      if (position == ALT_POSITION && bit == ALT_BIT) {
        position = PAUSE_POSITION;
        bit = PAUSE_BIT;
      } else if (position == PAUSE_POSITION && bit == PAUSE_BIT) {
        position = ALT_POSITION;
        bit = ALT_BIT;
      } else if (layout_ == Layout::Extended && position == PAUSE_POSITION && bit == SECOND_SPACE_BIT) {
        continue;
      }
    }
    matrix_[position][half] = static_cast<std::uint8_t>(matrix_[position][half] | (1U << bit));
    /* Alt 也接在 End 位置的精简键盘：Alt 按下时 End 那一位也为按下。 */
    if (altAtEnd_ && layout_ == Layout::Reduced && position == ALT_POSITION && half == FIRST_HALF && bit == ALT_BIT) {
      matrix_[END_POSITION][FIRST_HALF] = static_cast<std::uint8_t>(matrix_[END_POSITION][FIRST_HALF] | (1U << END_BIT));
    }
  }
}

/* 裕兴 BS2：PC 键盘全映射。机器的上档符号在 Ctrl 键码表（$BAF1）里：
   Ctrl+1-9 = ! " # $ % & ' ( )，Ctrl+; = +，Ctrl+: = *，Ctrl+- = =，Ctrl+/ = ?，
   Ctrl+^ = |，Ctrl+[ = {，Ctrl+] = }；@ : ^ 是独立键；$6F（Shift）把字母转大写。
   按 PC 习惯换算：Shift+符号键改按机器对应的 Ctrl 组合或独立键（按 Ctrl 不按 Shift），
   Shift+字母照常带 Shift；不按 Shift 的 = ' 换成 Ctrl+- / Ctrl+7，\ 是真实键位（Shift+\ 得 |），
   DEL 按退格（机器没有 DEL）；小键盘 + * 换成 Ctrl+; / Ctrl+:，其余小键盘键在键位表里映射到主键。 */
void KeyboardMatrix::rebuildBs2() {
  for (auto& position : matrix_) position.fill(0);
  const std::span<const KeyPosition> table = keyTable(table_);
  const auto add = [&](unsigned position, unsigned half, unsigned bit) {
    matrix_[position][half] = static_cast<std::uint8_t>(matrix_[position][half] | (1U << bit));
  };
  const auto baseOf = [&](std::string_view code) -> const KeyPosition* {
    for (const KeyPosition& key : table)
      if (key.code == code) return &key;
    return nullptr;
  };
  const auto addBase = [&](std::string_view code) {
    if (const KeyPosition* key = baseOf(code); key != nullptr) add(key->position, key->half, key->bit);
  };
  /* 独立符号键 @ : ^ 的矩阵位置（键码表里 40/3A/5E 所在位）；_ 的位置没有基础键码。 */
  const auto addAt = [&] { add(2, 0, 1); };
  const auto addColon = [&] { add(2, 0, 2); };
  const auto addCaret = [&] { add(2, 1, 3); };
  const auto addUnderscore = [&] { add(2, 1, 0); };
  bool shiftHeld = false;
  bool ctrlHeld = false;
  bool altHeld = false;
  for (std::size_t index = 0; index < table.size(); ++index) {
    if (!pressed_[index]) continue;
    const std::string_view code = table[index].code;
    if (code == "ShiftLeft" || code == "ShiftRight") shiftHeld = true;
    if (code == "ControlLeft" || code == "ControlRight") ctrlHeld = true;
    if (code == "AltLeft" || code == "AltRight") altHeld = true;
  }
  bool keepShift = false;
  bool keepCtrl = ctrlHeld;
  bool anyKey = false;
  for (std::size_t index = 0; index < table.size(); ++index) {
    if (!pressed_[index]) continue;
    const std::string_view code = table[index].code;
    if (code == "ShiftLeft" || code == "ShiftRight" || code == "ControlLeft" || code == "ControlRight" || code == "AltLeft" || code == "AltRight") continue;
    anyKey = true;
    if (shiftHeld) {
      if (code == "Digit1") { keepCtrl = true; addBase("Digit1"); continue; }   /* ! */
      if (code == "Digit2") { addAt(); continue; }                              /* @ */
      if (code == "Digit3") { keepCtrl = true; addBase("Digit3"); continue; }   /* # */
      if (code == "Digit4") { keepCtrl = true; addBase("Digit4"); continue; }   /* $ */
      if (code == "Digit5") { keepCtrl = true; addBase("Digit5"); continue; }   /* % */
      if (code == "Digit6") { addCaret(); continue; }                           /* ^ */
      if (code == "Digit7") { keepCtrl = true; addBase("Digit6"); continue; }   /* & */
      if (code == "Digit8") { keepCtrl = true; addColon(); continue; }          /* * */
      if (code == "Digit9") { keepCtrl = true; addBase("Digit8"); continue; }   /* ( */
      if (code == "Digit0") { keepCtrl = true; addBase("Digit9"); continue; }   /* ) */
      if (code == "Minus") { keepCtrl = true; addUnderscore(); continue; }      /* _ */
      if (code == "Equal") { keepCtrl = true; addBase("Semicolon"); continue; } /* + */
      if (code == "BracketLeft") { keepCtrl = true; addBase("BracketLeft"); continue; }  /* { */
      if (code == "BracketRight") { keepCtrl = true; addBase("BracketRight"); continue; }/* } */
      if (code == "Backslash") { keepCtrl = true; addCaret(); continue; }       /* | */
      if (code == "Semicolon") { addColon(); continue; }                        /* : */
      if (code == "Quote") { keepCtrl = true; addBase("Digit2"); continue; }    /* " */
      if (code == "Comma") { keepCtrl = true; addBase("Comma"); continue; }     /* < */
      if (code == "Period") { keepCtrl = true; addBase("Period"); continue; }   /* > */
      if (code == "Slash") { keepCtrl = true; addBase("Slash"); continue; }     /* ? */
      if (code == "NumpadAdd") { keepCtrl = true; addBase("Semicolon"); continue; }
      if (code == "NumpadMultiply") { keepCtrl = true; addColon(); continue; }
      addBase(code);
      keepShift = true;
      continue;
    }
    if (code == "Equal") { keepCtrl = true; addBase("Minus"); continue; }
    if (code == "Quote") { keepCtrl = true; addBase("Digit7"); continue; }
    if (code == "Delete") { addBase("Backspace"); continue; }
    if (code == "NumpadAdd") { keepCtrl = true; addBase("Semicolon"); continue; }
    if (code == "NumpadMultiply") { keepCtrl = true; addColon(); continue; }
    addBase(code);
  }
  if (shiftHeld && (keepShift || !anyKey)) addBase("ShiftLeft");
  if (keepCtrl) addBase("ControlLeft");
  if (altHeld) addBase("AltLeft");
}

}  /* namespace ember::logic::hardware */
