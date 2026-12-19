/*
 * ------------------------------------------------------------------------
 * 名称：line-modem.hpp
 * 说明：调制解调器的线路一侧：在 8 kHz 的 16 位采样上产生与识别电话线上的信号，供 modem-hayes 使用。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：信号处理用 spandsp（core/third_party/spandsp，头文件只在本模块的 .cpp 里）；
 *       空闲时：产生按键拨号音（DTMF）与 2100 Hz 应答音，识别 450 Hz 的拨号音、忙音、回铃音，识别应答音与收到的 DTMF；
 *       数据时：V.22bis（先 2400 bps，线路不好时按标准回退到 1200 bps）的调制与解调，机器一侧的字节经异步成帧（8N1）进出；
 *       process 每次给出等长的输入与输出采样，调用者按模拟时间推进；
 *       呼叫进度音的判定：连续出现 1.2 秒以上为拨号音；0.3 到 0.5 秒的断续（至少两次）为忙音；1 秒左右、之后静默的为回铃音。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <span>
#include <string_view>

namespace ember::logic::hardware {

/** 电话线路一侧的信号处理。 */
class LineModem final {
 public:
  /** 采样率。 */
  static constexpr unsigned SAMPLE_RATE = 8000;

  /** 识别到的呼叫进度音。 */
  enum class Tone : std::uint8_t { None, Dial, Busy, Ringback };

  /** 数据调制解调器的状态。 */
  enum class DataState : std::uint8_t { Off, Training, Connected };

  LineModem();
  ~LineModem();
  LineModem(const LineModem&) = delete;
  LineModem& operator=(const LineModem&) = delete;

  /**
   * 处理一段采样：in 是线路送来的，out 是要送上线路的；两者等长。
   * 空闲时在 out 里产生拨号音或应答音，数据状态下产生调制信号。
   */
  void process(std::span<const std::int16_t> in, std::span<std::int16_t> out);

  /** 清除识别器的记忆（摘机、挂机时调用）。 */
  void resetDetectors();

  // ---------------------------------------------------------------- 空闲时的信号

  /** 排队发送按键拨号音，digits 里是 0-9、*、#、A-D。 */
  void sendDtmf(std::string_view digits);
  /** 按键拨号音还没有发完。 */
  [[nodiscard]] bool sendingDtmf() const { return dtmfPending_; }
  /** 开始或停止发送 2100 Hz 的应答音。 */
  void setAnswerTone(bool on);
  /** 现在识别到的呼叫进度音。 */
  [[nodiscard]] Tone progressTone() const { return tone_; }
  /** 正在收到应答音。 */
  [[nodiscard]] bool answerToneActive() const { return answerToneHeard_; }
  /** 应答音刚刚结束过（取走后清除）。 */
  [[nodiscard]] bool takeAnswerToneEnded();
  /** 取一个收到的按键拨号音数字；没有时返回 false。 */
  [[nodiscard]] bool takeDigit(char& digit);

  // ---------------------------------------------------------------- 数据

  /** 开始数据调制解调；originate 为真是呼叫方，否则是应答方。 */
  void startData(bool originate);
  /** 停止数据调制解调，回到空闲（线路上不再有信号）。 */
  void stopData();
  [[nodiscard]] DataState dataState() const { return dataState_; }
  /** 协商出的速率（bps），握手结束前为 0。 */
  [[nodiscard]] unsigned dataRate() const { return dataRate_; }
  /** 连通之后载波消失了（对方挂机或线路断开）。 */
  [[nodiscard]] bool carrierLost() const { return carrierLost_; }
  /** 握手失败。 */
  [[nodiscard]] bool trainingFailed() const { return trainingFailed_; }

  /** 发送队列还能放几个字节。 */
  [[nodiscard]] std::size_t txSpace() const;
  /** 放入一个要发给对方的字节；队列满时返回 false。 */
  bool writeByte(std::uint8_t byte);
  /** 取一个从对方收到的字节；没有时返回 false。 */
  [[nodiscard]] bool readByte(std::uint8_t& byte);
  /** 收到的字节数。 */
  [[nodiscard]] std::size_t rxAvailable() const { return rxQueue_.size(); }

  /** 发送队列的容量（字节）。 */
  static constexpr std::size_t TX_CAPACITY = 256;

 private:
  struct Impl;

  /** 一个 20 毫秒的块里是否有 450 Hz 信号，并推进呼叫进度音的判定。 */
  void analyzeBlock(const std::int16_t* samples);

  std::unique_ptr<Impl> impl_;
  Tone tone_{Tone::None};
  bool dtmfPending_{false};
  bool answerToneOn_{false};
  bool answerToneHeard_{false};
  bool answerToneEnded_{false};
  DataState dataState_{DataState::Off};
  unsigned dataRate_{0};
  bool carrierLost_{false};
  bool trainingFailed_{false};
  std::deque<std::uint8_t> txQueue_;
  std::deque<std::uint8_t> rxQueue_;
  std::deque<char> digits_;

  /** 呼叫进度音的判定状态（单位：20 毫秒的块）。 */
  struct Progress {
    unsigned onRun{0};
    unsigned offRun{0};
    unsigned lastOn{0};
    unsigned lastOff{0};
    unsigned busyBursts{0};
    std::int16_t block[160]{};
    unsigned filled{0};
  } progress_;
};

}  // namespace ember::logic::hardware
