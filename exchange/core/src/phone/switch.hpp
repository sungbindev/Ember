/*
 * ------------------------------------------------------------------------
 * 名称：switch.hpp
 * 说明：交换机：把各根电话线接起来——摘机送拨号音，识别按键拨号音与脉冲拨号，收齐号码后振铃、送回铃音、接通、互传声音，任何一方挂机另一方听到忙音。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：与网络无关，也不用系统时钟：每调用一次 tick 前进一个 20 毫秒的块（160 个采样，8 kHz），调用者负责按真实时间调用；
 *       只能在一个线程里使用；线路另一端（Terminal）收到的振铃与声音经 Terminal 接口送出；
 *       信号音按国内电话网：拨号音 450 Hz 连续，回铃音与振铃响 1 秒停 4 秒，忙音响停各 0.35 秒；
 *       脉冲拨号：挂机后 20 毫秒到 300 毫秒内又摘机算一个脉冲（断开的长度取自钩键附带的采样位置），最后一个脉冲后 0.36 秒没有新脉冲算一位结束，
 *       挂机超过 0.6 秒算挂断；号码收齐的判定：与某个号码完全相同、并且没有更长的号码以它开头时立即呼叫，否则等 3 秒没有新数字再呼叫，没有号码以它开头时立即送忙音；
 *       用户线有 number，服务的应答调制解调器线没有 number、有 service，拨到服务号码时找一条空闲的线振铃。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace ember::exchange {

/** 一个块的采样数（20 毫秒）。 */
inline constexpr std::size_t BLOCK_SAMPLES = 160;

/** 线路的另一端：接收交换机送来的振铃与声音。 */
class Terminal {
 public:
  virtual ~Terminal() = default;
  /** 开始或停止对本线振铃（按响停的节拍变化时调用）。 */
  virtual void ring(bool on) = 0;
  /**
   * 送来一个块的声音（摘机期间每块都有）。
   * @param repeated 欠载重复块：对方静默时重复上一块维持载波，接收方只维持载波，解调出的字节丢弃。
   */
  virtual void deliver(std::span<const std::int16_t> block, bool repeated = false) = 0;
};

/** 交换机。 */
class Switch {
 public:
  using LineId = std::uint32_t;
  static constexpr LineId NO_LINE = 0;

  /** 线路的呼叫状态。 */
  enum class State : std::uint8_t { Idle, DialTone, Collecting, Ringback, Ringing, Talking, Busy };

  /** 一根线的信息（给界面与日志用）。 */
  struct LineInfo {
    LineId id{NO_LINE};
    std::string number;
    std::string service;
    bool offHook{false};
    State state{State::Idle};
    /** 通话或呼叫的对方；没有时为空。 */
    std::string peer;
  };

  Switch();
  ~Switch();
  Switch(const Switch&) = delete;
  Switch& operator=(const Switch&) = delete;

  /**
   * 接入一根线。
   * @param number 用户线的号码，别人拨它能找到这根线；服务的应答线给空。
   * @param service 服务的应答线所属的服务号码；用户线给空。
   */
  LineId attach(Terminal& terminal, std::string number, std::string service = {});
  /** 拆掉一根线：正在通话的对方听到忙音，正在呼叫它的呼叫方听到忙音。 */
  void detach(LineId id);

  /** 线路送来摘机或挂机；position 是它在这根线送出的声音流里的采样位置（从摘机后第一个采样算起）。 */
  void hook(LineId id, bool offHook, std::uint64_t position);
  /** 线路送来声音采样，攒着，每次 tick 取一个块。 */
  void audio(LineId id, std::span<const std::int16_t> samples);
  /** 前进一个块。 */
  void tick();

  [[nodiscard]] std::vector<LineInfo> lines() const;
  [[nodiscard]] std::size_t lineCount() const { return lines_.size(); }
  /** 设置事件日志函数（呼叫、接通、挂断）。 */
  void setLogger(std::function<void(const std::string&)> logger) { logger_ = std::move(logger); }

 private:
  struct Line;

  Line* find(LineId id);
  Line* findUser(const std::string& number);
  /** 找一条空闲的服务线。 */
  Line* findService(const std::string& number);
  [[nodiscard]] static bool idle(const Line& line);
  /** 号码与已有号码的关系：0 没有号码以它开头，1 完全相同且没有更长的，2 还可能更长。 */
  [[nodiscard]] int resolve(const std::string& digits) const;
  void addDigit(Line& line, char digit);
  void place(Line& caller);
  void release(Line& line);
  void setRing(Line& line, bool on);
  void process(Line& line, std::span<const std::int16_t> in, std::int16_t* out);
  void log(const std::string& text) const;
  [[nodiscard]] static std::string label(const Line& line);

  std::map<LineId, std::unique_ptr<Line>> lines_;
  LineId nextId_{1};
  std::function<void(const std::string&)> logger_;
};

}  // namespace ember::exchange
