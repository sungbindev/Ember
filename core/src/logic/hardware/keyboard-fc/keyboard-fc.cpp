/*
 * ------------------------------------------------------------------------
 * 名称：keyboard-fc.cpp
 * 说明：Family BASIC 键盘的实现：矩阵扫描与键位表。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-25
 * 备注：无
 * ------------------------------------------------------------------------
 */

#include "logic/hardware/keyboard-fc/keyboard-fc.hpp"

#include <algorithm>
#include <unordered_map>
#include <vector>

namespace ember::logic::hardware {

namespace {

/** 写 $4016 的位。 */
constexpr std::uint8_t BIT_RESET = 0x01;
constexpr std::uint8_t BIT_COLUMN = 0x02;
constexpr std::uint8_t BIT_ENABLE = 0x04;
/** 行计数器的循环长度：9 行有键加一行没有键。 */
constexpr unsigned ROW_CYCLE = 10;

/** 一个矩阵位置：JIS 内部键名与它在矩阵里的位置。 */
struct KeyPosition {
  const char* code;
  std::uint8_t row;
  std::uint8_t column;
  /** 读 $4017 时的位号，1 到 4。 */
  std::uint8_t bit;
};

/** 矩阵每行两列、每列从 $4017 位 4 到位 1。 */
const std::vector<KeyPosition>& keyTable() {
  static const std::vector<KeyPosition> table = {
      // 第 0 行：列 0 为 ] [ RETURN F8，列 1 为 STOP ¥ RSHIFT KANA
      {"Backslash", 0, 0, 4}, {"BracketRight", 0, 0, 3}, {"Enter", 0, 0, 2}, {"F8", 0, 0, 1},
      {"Pause", 0, 1, 4}, {"IntlYen", 0, 1, 3}, {"ShiftRight", 0, 1, 2}, {"AltRight", 0, 1, 1},
      // 第 1 行：; : @ F7，^ - / _
      {"Semicolon", 1, 0, 4}, {"Quote", 1, 0, 3}, {"BracketLeft", 1, 0, 2}, {"F7", 1, 0, 1},
      {"Equal", 1, 1, 4}, {"Minus", 1, 1, 3}, {"Slash", 1, 1, 2}, {"IntlRo", 1, 1, 1},
      // 第 2 行：K L O F6，0 P , .
      {"KeyK", 2, 0, 4}, {"KeyL", 2, 0, 3}, {"KeyO", 2, 0, 2}, {"F6", 2, 0, 1},
      {"Digit0", 2, 1, 4}, {"KeyP", 2, 1, 3}, {"Comma", 2, 1, 2}, {"Period", 2, 1, 1},
      // 第 3 行：J U I F5，8 9 N M
      {"KeyJ", 3, 0, 4}, {"KeyU", 3, 0, 3}, {"KeyI", 3, 0, 2}, {"F5", 3, 0, 1},
      {"Digit8", 3, 1, 4}, {"Digit9", 3, 1, 3}, {"KeyN", 3, 1, 2}, {"KeyM", 3, 1, 1},
      // 第 4 行：H G Y F4，6 7 V B
      {"KeyH", 4, 0, 4}, {"KeyG", 4, 0, 3}, {"KeyY", 4, 0, 2}, {"F4", 4, 0, 1},
      {"Digit6", 4, 1, 4}, {"Digit7", 4, 1, 3}, {"KeyV", 4, 1, 2}, {"KeyB", 4, 1, 1},
      // 第 5 行：D R T F3，4 5 C F
      {"KeyD", 5, 0, 4}, {"KeyR", 5, 0, 3}, {"KeyT", 5, 0, 2}, {"F3", 5, 0, 1},
      {"Digit4", 5, 1, 4}, {"Digit5", 5, 1, 3}, {"KeyC", 5, 1, 2}, {"KeyF", 5, 1, 1},
      // 第 6 行：A S W F2，3 E Z X
      {"KeyA", 6, 0, 4}, {"KeyS", 6, 0, 3}, {"KeyW", 6, 0, 2}, {"F2", 6, 0, 1},
      {"Digit3", 6, 1, 4}, {"KeyE", 6, 1, 3}, {"KeyZ", 6, 1, 2}, {"KeyX", 6, 1, 1},
      // 第 7 行：CTR Q ESC F1，2 1 GRPH LSHIFT
      {"ControlLeft", 7, 0, 4}, {"ControlRight", 7, 0, 4}, {"KeyQ", 7, 0, 3}, {"Escape", 7, 0, 2}, {"F1", 7, 0, 1},
      {"Digit2", 7, 1, 4}, {"Digit1", 7, 1, 3}, {"AltLeft", 7, 1, 2}, {"ShiftLeft", 7, 1, 1},
      // 第 8 行：LEFT RIGHT UP CLR/HOME，INS DEL SPACE DOWN
      {"ArrowLeft", 8, 0, 4}, {"ArrowRight", 8, 0, 3}, {"ArrowUp", 8, 0, 2}, {"Home", 8, 0, 1},
      {"Insert", 8, 1, 4}, {"Backspace", 8, 1, 3}, {"Delete", 8, 1, 3}, {"Space", 8, 1, 2}, {"ArrowDown", 8, 1, 1}};
  return table;
}

/** 键位名到矩阵位置的索引（一个内部键位名可能不止一个位置）。 */
const std::unordered_multimap<std::string_view, const KeyPosition*>& keyIndex() {
  static const auto index = [] {
    std::unordered_multimap<std::string_view, const KeyPosition*> result;
    for (const KeyPosition& position : keyTable()) result.emplace(position.code, &position);
    return result;
  }();
  return index;
}

/** 一个宿主键在 Family BASIC 键盘上的目标键与 Shift 状态。 */
struct Target {
  const char* code;
  bool shift;
};

/** 一个宿主键的普通与上档目标；decidesShift 表示它是否决定矩阵的 Shift。 */
struct HostKey {
  const char* code;
  Target normal;
  Target shifted;
  bool decidesShift;
};

constexpr Target plain(const char* code) { return {code, false}; }
constexpr Target upper(const char* code) { return {code, true}; }

/** 字母始终是大写：Shift 不切换矩阵键，也不按矩阵 Shift。 */
constexpr HostKey letter(const char* code, const char* target) {
  return {code, plain(target), plain(target), true};
}

/** 数字等键：宿主 Shift 与矩阵 Shift 一致。 */
constexpr HostKey character(const char* code, const char* target) {
  return {code, plain(target), upper(target), true};
}

/** 符号键：普通与上档字符可以落在不同的矩阵键上。 */
constexpr HostKey symbol(const char* code, Target normal, Target shifted) {
  return {code, normal, shifted, true};
}

/** 功能键：只提供矩阵位置，不改变可打印键决定的 Shift。 */
constexpr HostKey special(const char* code, const char* target) {
  return {code, plain(target), plain(target), false};
}

/**
 * 美式 PC 键位到 Family BASIC 矩阵的转换，不修改原版 ROM 的键表与字形。
 * @、^、`、~ 等符号需要换键；=、' 等键还要在没有宿主 Shift 时合成矩阵 Shift。
 * 小键盘没有 NumLock 状态，数字与运算键始终按字符输入。
 */
const std::vector<HostKey>& hostTable() {
  static const std::vector<HostKey> table = {
      letter("KeyA", "KeyA"), letter("KeyB", "KeyB"), letter("KeyC", "KeyC"),
      letter("KeyD", "KeyD"), letter("KeyE", "KeyE"), letter("KeyF", "KeyF"),
      letter("KeyG", "KeyG"), letter("KeyH", "KeyH"), letter("KeyI", "KeyI"),
      letter("KeyJ", "KeyJ"), letter("KeyK", "KeyK"), letter("KeyL", "KeyL"),
      letter("KeyM", "KeyM"), letter("KeyN", "KeyN"), letter("KeyO", "KeyO"),
      letter("KeyP", "KeyP"), letter("KeyQ", "KeyQ"), letter("KeyR", "KeyR"),
      letter("KeyS", "KeyS"), letter("KeyT", "KeyT"), letter("KeyU", "KeyU"),
      letter("KeyV", "KeyV"), letter("KeyW", "KeyW"), letter("KeyX", "KeyX"),
      letter("KeyY", "KeyY"), letter("KeyZ", "KeyZ"),
      symbol("Digit0", plain("Digit0"), upper("Digit9")),
      character("Digit1", "Digit1"),
      symbol("Digit2", plain("Digit2"), plain("BracketLeft")),
      character("Digit3", "Digit3"), character("Digit4", "Digit4"), character("Digit5", "Digit5"),
      symbol("Digit6", plain("Digit6"), plain("Equal")),
      symbol("Digit7", plain("Digit7"), upper("Digit6")),
      symbol("Digit8", plain("Digit8"), upper("Quote")),
      symbol("Digit9", plain("Digit9"), upper("Digit8")),
      symbol("Backquote", upper("BracketLeft"), upper("Equal")),
      symbol("Minus", plain("Minus"), upper("IntlRo")),
      symbol("Equal", upper("Minus"), upper("Semicolon")),
      symbol("BracketLeft", plain("BracketRight"), upper("BracketRight")),
      symbol("BracketRight", plain("Backslash"), upper("Backslash")),
      symbol("Backslash", plain("IntlYen"), upper("IntlYen")),
      symbol("Semicolon", plain("Semicolon"), plain("Quote")),
      symbol("Quote", upper("Digit7"), upper("Digit2")),
      character("Comma", "Comma"), character("Period", "Period"), character("Slash", "Slash"),
      symbol("IntlYen", plain("IntlYen"), upper("IntlYen")),
      symbol("IntlRo", plain("IntlRo"), upper("IntlRo")),
      special("ShiftLeft", "ShiftLeft"), special("ShiftRight", "ShiftRight"),
      special("ControlLeft", "ControlLeft"), special("ControlRight", "ControlRight"),
      special("AltLeft", "AltLeft"), special("AltRight", "AltRight"), special("KanaMode", "AltRight"),
      special("Escape", "Escape"), special("F1", "F1"), special("F2", "F2"), special("F3", "F3"),
      special("F4", "F4"), special("F5", "F5"), special("F6", "F6"), special("F7", "F7"),
      special("F8", "F8"), special("Pause", "Pause"), special("Enter", "Enter"),
      special("Backspace", "Backspace"), special("Delete", "Delete"), special("Insert", "Insert"),
      special("Home", "Home"), special("Space", "Space"), special("ArrowLeft", "ArrowLeft"),
      special("ArrowRight", "ArrowRight"), special("ArrowUp", "ArrowUp"), special("ArrowDown", "ArrowDown"),
      symbol("Numpad0", plain("Digit0"), plain("Digit0")), symbol("Numpad1", plain("Digit1"), plain("Digit1")),
      symbol("Numpad2", plain("Digit2"), plain("Digit2")), symbol("Numpad3", plain("Digit3"), plain("Digit3")),
      symbol("Numpad4", plain("Digit4"), plain("Digit4")), symbol("Numpad5", plain("Digit5"), plain("Digit5")),
      symbol("Numpad6", plain("Digit6"), plain("Digit6")), symbol("Numpad7", plain("Digit7"), plain("Digit7")),
      symbol("Numpad8", plain("Digit8"), plain("Digit8")), symbol("Numpad9", plain("Digit9"), plain("Digit9")),
      symbol("NumpadDecimal", plain("Period"), plain("Period")),
      symbol("NumpadSubtract", plain("Minus"), plain("Minus")),
      symbol("NumpadAdd", upper("Semicolon"), upper("Semicolon")),
      symbol("NumpadMultiply", upper("Quote"), upper("Quote")),
      symbol("NumpadDivide", plain("Slash"), plain("Slash")), special("NumpadEnter", "Enter")};
  return table;
}

bool isShift(const HostKey& key) {
  return std::string_view(key.code) == "ShiftLeft" || std::string_view(key.code) == "ShiftRight";
}

const Target& targetFor(const HostKey& key, bool shift) { return shift ? key.shifted : key.normal; }

/** 把一个内部键位写进矩阵。 */
void pressTarget(std::array<std::uint8_t, KeyboardFc::ROWS>& rows, const Target& target) {
  const auto [first, last] = keyIndex().equal_range(target.code);
  for (auto it = first; it != last; ++it) {
    const KeyPosition& position = *it->second;
    const std::uint8_t mask = static_cast<std::uint8_t>(1U << ((position.column != 0 ? 4 : 0) + position.bit - 1));
    rows[position.row] = static_cast<std::uint8_t>(rows[position.row] | mask);
  }
}

}  // namespace

void KeyboardFc::write(std::uint8_t value) {
  if ((value & BIT_ENABLE) == 0) {
    enabled_ = false;
    return;
  }
  const bool column = (value & BIT_COLUMN) != 0;
  // 选列线由高变低时，行计数器加 1。
  if (enabled_ && column_ && !column) row_ = (row_ + 1) % ROW_CYCLE;
  column_ = column;
  if ((value & BIT_RESET) != 0) row_ = 0;
  enabled_ = true;
}

std::uint8_t KeyboardFc::read() const {
  if (!enabled_) return 0;
  if (row_ >= ROWS) return DATA_MASK;
  const std::uint8_t pressed = static_cast<std::uint8_t>((rows_[row_] >> (column_ ? 4 : 0)) & 0x0F);
  return static_cast<std::uint8_t>(~(pressed << 1) & DATA_MASK);
}

bool KeyboardFc::setKey(std::string_view code, bool down) {
  const auto& table = hostTable();
  std::size_t index = 0;
  while (index < table.size() && code != table[index].code) ++index;
  if (index == table.size()) return false;

  const auto current = std::find(pressed_.begin(), pressed_.end(), index);
  if (down) {
    if (current == pressed_.end()) pressed_.push_back(index);
  } else if (current != pressed_.end()) {
    pressed_.erase(current);
  }
  rebuildMatrix();
  return true;
}

void KeyboardFc::rebuildMatrix() {
  rows_.fill(0);
  const auto& table = hostTable();
  bool hostShift = false;
  for (const std::size_t index : pressed_) hostShift = hostShift || isShift(table[index]);

  /* 最后按住的可打印键决定矩阵 Shift；功能键保留宿主 Shift。 */
  const HostKey* shiftOwner = nullptr;
  Target ownerTarget{nullptr, false};
  for (auto it = pressed_.rbegin(); it != pressed_.rend(); ++it) {
    const HostKey& key = table[*it];
    if (!key.decidesShift) continue;
    shiftOwner = &key;
    ownerTarget = targetFor(key, hostShift);
    break;
  }
  if (shiftOwner != nullptr) {
    if (ownerTarget.shift) pressTarget(rows_, plain("ShiftLeft"));
  } else {
    /* Shift 单独按下不置矩阵位，避免原版把随后的不受 Shift 影响的字符吞掉。 */
    const bool hasSpecial = std::any_of(pressed_.begin(), pressed_.end(), [&](const std::size_t index) { return !isShift(table[index]); });
    if (hasSpecial) {
      for (const std::size_t index : pressed_) {
        const HostKey& key = table[index];
        if (isShift(key)) pressTarget(rows_, key.normal);
      }
    }
  }

  for (const std::size_t index : pressed_) {
    const HostKey& key = table[index];
    if (!isShift(key)) pressTarget(rows_, targetFor(key, hostShift));
  }
}

void KeyboardFc::saveState(contracts::hardware::StateWriter& out) const {
  out.section(contracts::hardware::stateTag("KBFC"));
  out.u32(static_cast<std::uint32_t>(pressed_.size()));
  for (const std::size_t index : pressed_) out.u32(static_cast<std::uint32_t>(index));
  out.u32(row_);
  out.boolean(column_);
  out.boolean(enabled_);
}

void KeyboardFc::loadState(contracts::hardware::StateReader& in) {
  in.section(contracts::hardware::stateTag("KBFC"));
  const auto& table = hostTable();
  pressed_.clear();
  for (std::uint32_t count = in.count(static_cast<std::uint32_t>(table.size())); count > 0; --count) {
    const std::size_t index = in.u32();
    if (index >= table.size() || std::find(pressed_.begin(), pressed_.end(), index) != pressed_.end()) {
      throw contracts::hardware::StateReader::corrupt("Family BASIC 键盘的按键状态无效");
    }
    pressed_.push_back(index);
  }
  row_ = in.u32();
  column_ = in.boolean();
  enabled_ = in.boolean();
  if (row_ >= ROW_CYCLE) throw contracts::hardware::StateReader::corrupt("Family BASIC 键盘的当前行超出范围");
  rebuildMatrix();
}

void KeyboardFc::reset() {
  row_ = 0;
  column_ = false;
  enabled_ = false;
}

}  // namespace ember::logic::hardware
