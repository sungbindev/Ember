/*
 * ------------------------------------------------------------------------
 * 名称：shell-key-filter.cpp
 * 说明：键盘独占期间按键分流的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-16
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "shared/input/shell-key-filter.hpp"

#include "shared/input/scan-code-table.hpp"
#include "shared/shortcut/shortcut.hpp"

namespace ember::win32::shared {

bool ShellKeyFilter::takes(std::string_view code, bool up, int virtualKey, unsigned commandModifiers, const Handler& handler, const ReleaseHandler& onRelease) {
  if (code == "ShiftLeft" || code == "ShiftRight") {
    const unsigned bit = code == "ShiftLeft" ? 1u : 2u;
    shiftKeys_ = up ? (shiftKeys_ & ~bit) : (shiftKeys_ | bit);
    return false;
  }
  if (commandModifierBit(code) != 0) return false;
  const auto held = held_.find(code);
  if (held != held_.end()) {
    // 已留给外壳的键：按住不放的重复按下与松开都不再上报；松开按按下时命中的快捷键通知
    if (up) {
      const std::string shortcut = held->second;
      held_.erase(held);
      if (onRelease) onRelease(shortcut);
    }
    return true;
  }
  if (up || !handler || virtualKey == 0) return false;
  const unsigned modifiers = shortcutModifiers(commandModifiers, shiftKeys_ != 0);
  if (!handler(virtualKey, modifiers)) return false;
  held_.emplace(code, shortcutFromKey(virtualKey, modifiers).value_or(std::string()));
  return true;
}

void ShellKeyFilter::releaseHeld(const ReleaseHandler& onRelease) {
  const auto held = held_;
  held_.clear();
  if (onRelease) {
    for (const auto& [code, shortcut] : held) onRelease(shortcut);
  }
}

void ShellKeyFilter::reset() {
  shiftKeys_ = 0;
  held_.clear();
}

}  // namespace ember::win32::shared
