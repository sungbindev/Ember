/*
 * ------------------------------------------------------------------------
 * 名称：keyboard-xt.hpp
 * 说明：直接接在输入口上的 XT 键盘：每帧把按着的一个键的扫描码送给程序，
 *       程序经 $4016 的命令分两次（高半字节、低半字节）取走。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-04
 * 备注：扫描码是 PC/XT 的第一套扫描码（对照表见 shared/keyboard/dik-scan-code.hpp 的标准键集）；
 *       每个键按下、松开各产生一个事件（按下码、松开码=扫描码加位 7），按发生顺序每帧报一个，
 *       组合键（如 Alt+F1）里修饰键与功能键的码都会依次报出；
 *       方向键与 Home/End/PageUp/PageDown/Insert/Delete（键码 $C7-$D3，后期裕兴矩阵里都是独立键）
 *       报双码序列：先报 $E0 前缀，它被取走后下一帧再报基码（方向键是小键盘的 8、4、6、2）；
 *       BIOS 收到 $E0 后忙等第二码并无条件查光标表（586 BIOS $AFA5/$B136/$B008），
 *       裸基码是小键盘，按 NumLock 状态（$0634 位 6）选数字或光标；小键盘键仍报裸码；
 *       每帧同步一次（sync）：有排队事件报下一个，否则最后按下的键仍按住时按 typematic 重报其按下码
 *       （延迟 25 帧、之后每 5 帧一次；扩展键的重报同样先报 $E0 前缀再报基码）；
 *       写 $4016 的命令：$05 要高半字节，$07 要低半字节，$06 回到空闲，其他值忽略；
 *       读 $4016 的位 1 是“有新码待取”：报告存在、还没被取走、且高、低两个半字节都要过时为 1；
 *       一个报告在程序把两个半字节都读过、再写 $06 回到空闲时算取走，位 1 随之清 0，
 *       同一个码按住期间不再置位（快读的程序不会把一次按键当成多次）；
 *       扫描码本身在读口上保持电平：取走前跨帧、同一次请求里重读都读得到同一个码
 *       （程序分两帧取半字节也能拼对）；
 *       读 $4017 是被要的半字节：高半字节取反后右移 3 位，
 *       位 4 在高半字节的最高位为 0 时为 1；
 *       低半字节取反后左移 1 位，位 4 在低半字节不大于 7 时为 1；
 *       这一帧没有报告时为 0。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <optional>
#include <string_view>

#include "contracts/hardware/state-stream.hpp"

namespace ember::logic::hardware {

/** 直接接在输入口上的 XT 键盘。 */
class KeyboardXt final {
 public:
  /** 回到刚上电的样子：命令与报告清空，按键保持。 */
  void reset();

  /**
   * 按下或松开一个键。
   *
   * @param code 物理键位，取 KeyboardEvent.code。
   * @param down 是否按下。
   * @return 键盘上有这个键位返回 true；没有时什么也不做，返回 false。
   */
  bool setKey(std::string_view code, bool down);

  /** 松开全部按键。 */
  void releaseAll();

  /** 每帧同步一次：报下一个排队事件，或最后按下的键的 typematic 重报。 */
  void sync();

  /** 写 $4016：只认 $05、$06、$07。 */
  void write(std::uint8_t value);

  /** 读 $4016：位 1 表示有一个还没被取走的新码，且高、低两个半字节都被要过。 */
  [[nodiscard]] std::uint8_t read4016() const;

  /** 读 $4017：被要的半字节（没有报告或没有被要时为 0）；记下哪个半字节被读过。 */
  [[nodiscard]] std::uint8_t read4017() const;

  /** 存档：按着的键、这一帧的报告与命令的进度。 */
  void saveState(contracts::hardware::StateWriter& out) const {
    out.section(contracts::hardware::stateTag("KBXT"));
    for (const bool key : pressed_) out.boolean(key);
    out.u8(scan_);
    out.boolean(reporting_);
    out.boolean(level_);
    out.boolean(releaseJustReported_);
    out.boolean(highRequested_);
    out.boolean(lowRequested_);
    out.boolean(highAsked_);
    out.boolean(lowAsked_);
    out.boolean(pendingBreak_.has_value());
    if (pendingBreak_) out.u8(*pendingBreak_);
    out.boolean(handshakeDone_);
    out.boolean(highRead_);
    out.boolean(lowRead_);
    out.u8(lastScan_);
    out.boolean(extSecondPending_);
    out.u8(extSecond_);
    out.boolean(curExtended_);
    out.u8(heldExtScan_);
    out.u16(repeatCounter_);
    out.u8(lastMake_);
    out.u32(static_cast<std::uint32_t>(events_.size()));
    for (const Event& event : events_) {
      out.u8(event.dik);
      out.boolean(event.down);
    }
  }

  void loadState(contracts::hardware::StateReader& in) {
    in.section(contracts::hardware::stateTag("KBXT"));
    for (bool& key : pressed_) key = in.boolean();
    scan_ = in.u8();
    reporting_ = in.boolean();
    level_ = in.boolean();
    releaseJustReported_ = in.boolean();
    highRequested_ = in.boolean();
    lowRequested_ = in.boolean();
    highAsked_ = in.boolean();
    lowAsked_ = in.boolean();
    const bool hasPendingBreak = in.boolean();
    pendingBreak_ = hasPendingBreak ? std::optional<std::uint8_t>(in.u8()) : std::nullopt;
    handshakeDone_ = in.boolean();
    highRead_ = in.boolean();
    lowRead_ = in.boolean();
    lastScan_ = in.u8();
    extSecondPending_ = in.boolean();
    extSecond_ = in.u8();
    curExtended_ = in.boolean();
    heldExtScan_ = in.u8();
    repeatCounter_ = in.u16();
    lastMake_ = in.u8();
    const std::uint32_t eventCount = in.u32();
    events_.clear();
    for (std::uint32_t index = 0; index < eventCount; ++index) {
      Event event{};
      event.dik = in.u8();
      event.down = in.boolean();
      events_.push_back(event);
    }
    /* 存档时 BIOS 记着一个还没松开的按键（如按着 Ctrl 存档）：读档后 BIOS 的内存状态
       仍认为它按着，而硬件这边的按键随读档清空、之后的新按键会顶掉它的松开报告，
       BIOS 永远等不到松开码，修饰键卡住、字母全变成控制码。读档后先补报一次它的松开码。 */
    if (!pendingBreak_ && lastMake_ != 0 && pressed_[lastMake_]) pendingBreak_ = static_cast<std::uint8_t>((lastMake_ & 0x7FU) | 0x80U);
  }

 private:
  /** 一个按键事件：键码与按下/松开。 */
  struct Event {
    std::uint8_t dik{0};
    bool down{false};
  };

  /** 每个键码的键是否按着，下标是键码（扩展键与原键分开记）。 */
  std::array<bool, 256> pressed_{};
  /** 还没报出的按键事件，按发生顺序每帧报一个。 */
  std::deque<Event> events_{};
  /** 最后报过按下码的键码，typematic 重报它；0 表示没有。 */
  std::uint8_t lastMake_{0};
  /** 这一帧报的扫描码（含位 7 的松开标志）。 */
  std::uint8_t scan_{0};
  /** 这一帧有没有新码就绪（$4016 位 1）：make/typematic/松开/E0 帧为真。 */
  bool reporting_{false};
  /** 读口电平（$4017）：有键按住或正在报码期间为真，跨帧保持同一个扫描码。 */
  bool level_{false};
  /** 上一帧报的是松开码。 */
  bool releaseJustReported_{false};
  /** 现在被要的是高半字节或低半字节。 */
  bool highRequested_{false};
  bool lowRequested_{false};
  /** 回到空闲之后，高、低半字节各自有没有被要过。 */
  bool highAsked_{false};
  bool lowAsked_{false};
  /** 当前这个码已经被程序取走（两半字节读过并回到空闲）；换新码时清 0。 */
  mutable bool handshakeDone_{false};
  /** 当前码的高、低半字节各自被读过没有（回到空闲时据此判定取走）。 */
  mutable bool highRead_{false};
  mutable bool lowRead_{false};
  /** 上一次同步报的扫描码，用来发现换码。 */
  std::uint8_t lastScan_{0};
  /** 扩展键序列的第二码（基码或它的松开码）；$E0 被取走后的下一帧报它。 */
  bool extSecondPending_{false};
  std::uint8_t extSecond_{0};
  /** 现在按着（或正在报松开序列）的是扩展键，及其基码。 */
  bool curExtended_{false};
  std::uint8_t heldExtScan_{0};
  /** 同一个键按住已持续的帧数，用来算 typematic 延迟与重复。 */
  std::uint16_t repeatCounter_{0};
  /** 读档后要先补报的松开码（存档时 BIOS 还认为按着的那个键）；报过一次后清空。 */
  std::optional<std::uint8_t> pendingBreak_{};
};

}  /* namespace ember::logic::hardware */