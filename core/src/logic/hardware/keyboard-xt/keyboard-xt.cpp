/*
 * ------------------------------------------------------------------------
 * 名称：keyboard-xt.cpp
 * 说明：XT 键盘的实现：每帧同步与命令，见 keyboard-xt.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-04
 * 备注：无
 * ------------------------------------------------------------------------
 */

#include "logic/hardware/keyboard-xt/keyboard-xt.hpp"

#include <optional>

#include "shared/keyboard/dik-scan-code.hpp"

namespace ember::logic::hardware {

namespace {

namespace kb = shared::keyboard;

/** 写 $4016 的命令。 */
constexpr std::uint8_t COMMAND_ASK_HIGH = 0x05;
constexpr std::uint8_t COMMAND_IDLE = 0x06;
constexpr std::uint8_t COMMAND_ASK_LOW = 0x07;

/** 扫描码里的松开标志。 */
constexpr std::uint8_t BREAK_FLAG = 0x80;
/** 扩展键序列的前缀码。 */
constexpr std::uint8_t EXT_PREFIX = 0xE0;

/** 报双码序列的扩展键：方向键与 Home/End/PageUp/PageDown/Insert/Delete
 *  （键码 $C7-$D3，后期裕兴矩阵里都是独立键）；小键盘与其它共用扫描码的键仍报裸码。 */
bool isExtendedKey(unsigned dik) { return dik >= 0xC7 && dik <= 0xD3; }
/** 读 $4016 时表示有新码待取的位。 */
constexpr std::uint8_t BOTH_ASKED = 0x02;

/* 读 $4017 的半字节编码：取反、移位，位 4 带着半字节最高位的反相。 */
constexpr unsigned HIGH_NIBBLE = 0xF0;
constexpr unsigned LOW_NIBBLE = 0x0F;
constexpr unsigned HIGH_SHIFT = 3;
constexpr unsigned LOW_SHIFT = 1;
constexpr unsigned NIBBLE_WITH_FLAG = 0x1F;
constexpr unsigned NIBBLE_ONLY = 0x0F;
constexpr unsigned FLAG_BIT = 0x10;
/** 高半字节的最高位为 1（大于 $70）时不带标志位。 */
constexpr unsigned HIGH_TOP_SET = 0x70;
/** 低半字节的最高位为 1（大于 7）时不带标志位。 */
constexpr unsigned LOW_TOP_SET = 0x07;

}  /* namespace */

/** 命令与报告清空，按键保持。 */
void KeyboardXt::reset() {
  scan_ = 0;
  reporting_ = false;
  level_ = false;
  releaseJustReported_ = false;
  highRequested_ = false;
  lowRequested_ = false;
  highAsked_ = false;
  lowAsked_ = false;
  pendingBreak_.reset();
  handshakeDone_ = false;
  highRead_ = false;
  lowRead_ = false;
  lastScan_ = 0;
  extSecondPending_ = false;
  extSecond_ = 0;
  curExtended_ = false;
  heldExtScan_ = 0;
  repeatCounter_ = 0;
  lastMake_ = 0;
  events_.clear();
}

bool KeyboardXt::setKey(std::string_view code, bool down) {
  const std::optional<std::uint8_t> dik = kb::dikScanCode(code, kb::KeySet::Standard);
  if (!dik) return false;
  if (pressed_[*dik] != down) events_.push_back(Event{*dik, down});
  pressed_[*dik] = down;
  return true;
}

void KeyboardXt::releaseAll() {
  pressed_.fill(false);
  events_.clear();
}

/** 每帧报一个排队事件（按下码或松开码，扩展键先报 $E0 前缀）；没有事件时最后按下的键
 *  仍按住就按 typematic 周期重报它的按下码。报过松开码的下一帧不报。
 *  换了码（或没有报告）就把“已取走”清掉，让新码的就绪位重新置位。 */
void KeyboardXt::sync() {
  if (pendingBreak_) {
    scan_ = *pendingBreak_;
    pendingBreak_.reset();
    releaseJustReported_ = false;
    curExtended_ = false;
    extSecondPending_ = false;
    reporting_ = true;
    level_ = true;
  } else if (extSecondPending_ && scan_ == EXT_PREFIX && !handshakeDone_) {
    /* $E0 还没被取走：保持电平，BIOS 取走后才发第二码。 */
    level_ = true;
  } else if (extSecondPending_) {
    scan_ = extSecond_;
    extSecondPending_ = false;
    reporting_ = true;
    level_ = true;
    if ((scan_ & BREAK_FLAG) != 0) {
      releaseJustReported_ = true;
      curExtended_ = false;
    }
  } else {
    releaseJustReported_ = false;
    bool anyHeld = false;
    for (const bool key : pressed_) anyHeld = anyHeld || key;
    if (!events_.empty()) {
      const Event event = events_.front();
      events_.pop_front();
      const auto code = static_cast<std::uint8_t>(event.dik & kb::SCAN_CODE_MASK);
      const bool extended = isExtendedKey(event.dik);
      if (event.down) {
        lastMake_ = event.dik;
        repeatCounter_ = 0;
        if (extended) {
          curExtended_ = true;
          heldExtScan_ = code;
        }
      } else if (event.dik == lastMake_) {
        repeatCounter_ = 0;
      }
      if (extended) {
        curExtended_ = extended;
        heldExtScan_ = code;
        extSecond_ = event.down ? code : static_cast<std::uint8_t>(code | BREAK_FLAG);
        extSecondPending_ = true;
        scan_ = EXT_PREFIX;
      } else {
        curExtended_ = false;
        scan_ = event.down ? code : static_cast<std::uint8_t>(code | BREAK_FLAG);
        if (!event.down) releaseJustReported_ = true;
      }
      reporting_ = true;
      level_ = true;
    } else if (lastMake_ != 0 && pressed_[lastMake_]) {
      /* 同一个键按住：typematic，延迟 25 帧后每 5 帧重报 make，其余帧不报；
         扩展键的重报也先报 $E0 前缀再报基码，与首次按下的序列相同。 */
      ++repeatCounter_;
      const bool rep = repeatCounter_ >= 25 && (repeatCounter_ - 25) % 5 == 0;
      const auto code = static_cast<std::uint8_t>(lastMake_ & kb::SCAN_CODE_MASK);
      const bool extended = isExtendedKey(lastMake_);
      scan_ = extended ? heldExtScan_ : code;
      reporting_ = rep;
      level_ = true;
      if (rep) {
        if (extended) {
          curExtended_ = true;
          extSecond_ = heldExtScan_;
          extSecondPending_ = true;
          scan_ = EXT_PREFIX;
        }
        handshakeDone_ = false;
        highRead_ = false;
        lowRead_ = false;
      }
    } else {
      curExtended_ = false;
      repeatCounter_ = 0;
      reporting_ = false;
      level_ = anyHeld;
    }
  }
  if (!reporting_ || scan_ != lastScan_) {
    handshakeDone_ = false;
    highRead_ = false;
    lowRead_ = false;
  }
  lastScan_ = scan_;
}

/** 只认 $05、$06、$07，其他值（程序在读手柄时也会写）忽略。 */
void KeyboardXt::write(std::uint8_t value) {
  switch (value) {
    case COMMAND_ASK_HIGH:
      highRequested_ = true;
      lowRequested_ = false;
      highAsked_ = true;
      break;
    case COMMAND_IDLE:
      highRequested_ = false;
      lowRequested_ = false;
      highAsked_ = false;
      lowAsked_ = false;
      /* 两个半字节都读过再回到空闲：这个码取走，就绪位清 0，按住期间不再置位。 */
      if (reporting_ && highRead_ && lowRead_) handshakeDone_ = true;
      break;
    case COMMAND_ASK_LOW:
      highRequested_ = false;
      lowRequested_ = true;
      lowAsked_ = true;
      break;
    default:
      break;
  }
}

std::uint8_t KeyboardXt::read4016() const { return reporting_ && !handshakeDone_ && highAsked_ && lowAsked_ ? BOTH_ASKED : 0x00; }

std::uint8_t KeyboardXt::read4017() const {
  if (!level_) return 0;
  if (highRequested_) {
    const unsigned high = scan_ & HIGH_NIBBLE;
    highRead_ = true;
    return static_cast<std::uint8_t>(((high ^ 0xFFU) >> HIGH_SHIFT) & (high > HIGH_TOP_SET ? NIBBLE_ONLY : NIBBLE_WITH_FLAG));
  }
  if (lowRequested_) {
    const unsigned low = scan_ & LOW_NIBBLE;
    lowRead_ = true;
    return static_cast<std::uint8_t>((((low ^ 0xFFU) << LOW_SHIFT) & NIBBLE_ONLY) | (low > LOW_TOP_SET ? 0U : FLAG_BIT));
  }
  return 0;
}

}  /* namespace ember::logic::hardware */