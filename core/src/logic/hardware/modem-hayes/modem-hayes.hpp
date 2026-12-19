/*
 * ------------------------------------------------------------------------
 * 名称：modem-hayes.hpp
 * 说明：Hayes 命令集调制解调器：机器一侧的字节流（命令与数据）与电话线一侧的呼叫、握手、数据通信。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：机型无关，只经 PhoneLine 与外界相连，线路信号由 LineModem（line-modem.hpp）处理；
 *       命令：AT、A/（不支持）、E、V、Q、X、W、M、L、Z、H、O、A、D（T、P、数字、逗号、分号）、S、&F，其余 & 命令接受并忽略，未知命令回 ERROR；
 *       出厂设置：回显关、文字结果、X4、W0、M1、L2，S0=0、S2=43、S3=13、S4=10、S5=8、S6=2、S7=50、S8=2、S10=14、S12=50；
 *       呼叫：摘机、等拨号音（S6 秒，没有拨号音回 NO DIALTONE）、拨号（按键音或脉冲）、等应答音（S7 秒，没有应答回 NO CARRIER，忙音回 BUSY）、
 *       应答音结束后 V.22bis 呼叫方握手；没有接电话线时摘机 1 秒后回 NO CARRIER；
 *       连通：握手成功再等 0.8 秒，回 CARRIER 速率（W 不为 0 时）与 CONNECT 速率，然后进入数据状态；
 *       数据状态：机器的字节送上线路，线路收到的字节送给机器；连续三个 S2 字符加之后 S12×20 毫秒没有字节是转义序列，回到命令状态并回 OK（不检查之前的静默）；
 *       载波消失 S10×0.1 秒后挂机并回 NO CARRIER；
 *       来电：每响一声回 RING，S0 不为 0 时响够次数自动应答（ATA 手动应答）：送 2100 Hz 应答音 2.1 秒，停 75 毫秒，再做 V.22bis 应答方握手；
 *       呼叫建立期间（拨号、握手）机器送来的字节全部丢弃；
 *       时间按 run 推进的采样数算（8 kHz），每次 run 处理一段采样。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <string_view>
#include <vector>

#include "contracts/hardware/phone-line.hpp"
#include "contracts/hardware/state-stream.hpp"
#include "logic/hardware/modem-hayes/line-modem.hpp"

namespace ember::logic::hardware {

/** Hayes 调制解调器。 */
class ModemHayes final {
 public:
  /** 供设备面板显示的状态。 */
  using Status = contracts::hardware::ModemState;

  /** @param line 电话线，必须比本对象活得久。 */
  explicit ModemHayes(contracts::hardware::PhoneLine& line);
  ~ModemHayes() = default;
  ModemHayes(const ModemHayes&) = delete;
  ModemHayes& operator=(const ModemHayes&) = delete;

  /** 上电与复位：回到出厂设置，挂机。 */
  void reset();

  /** 机器现在能不能再送一个字节（数据状态下发送队列满时不能，对应接口线的忙）。 */
  [[nodiscard]] bool canAccept() const;
  /** 机器送来一个字节：命令状态下是命令字符，数据状态下是要发给对方的数据。 */
  void receiveFromDte(std::uint8_t byte);
  /** 取一个要给机器的字节（命令的回应或收到的数据）；没有时返回 false。 */
  [[nodiscard]] bool popToDte(std::uint8_t& byte);
  /** 有几个字节等着给机器。 */
  [[nodiscard]] std::size_t dteAvailable() const { return toDte_.size(); }

  /** 推进 samples 个采样（8 kHz）的时间：收发线路采样，推进呼叫与握手。 */
  void run(std::size_t samples);

  [[nodiscard]] Status status() const;
  /** 连通时的速率（bps），其余时候为 0。 */
  [[nodiscard]] unsigned rate() const;
  /** 最近拨的号码。 */
  [[nodiscard]] const std::string& dialedNumber() const { return dialed_; }
  /** 数据状态（机器的字节直通线路）。 */
  [[nodiscard]] bool online() const { return phase_ == Phase::Online; }
  /** 线路是否摘机。 */
  [[nodiscard]] bool offHook() const { return offHook_; }

  /** 取扬声器里该听到的线路声音（拨号音、握手声等，按 M 命令开关），取走后清空。 */
  void takeSpeaker(std::vector<std::int16_t>& out);

  /** S 寄存器的值，供测试。 */
  [[nodiscard]] std::uint8_t reg(unsigned index) const { return registers_[index]; }

  /** 存档：命令状态的设置（S 寄存器与 E、V、Q、X、W、M 选项）与最近拨的号码；只在挂机时可存，呼叫与数据状态不存。 */
  void saveState(contracts::hardware::StateWriter& out) const;
  /** 读档：先复位再恢复命令状态的设置；机器一侧的程序恢复后不会重发初始化命令，设置丢了会让连通结果码对不上。 */
  void loadState(contracts::hardware::StateReader& in);

 private:
  /** 呼叫与连接的阶段。 */
  enum class Phase : std::uint8_t {
    Idle,
    DialTone,
    Digits,
    PulseBreak,
    PulseMake,
    PulseGap,
    Pause,
    Carrier,
    AnswerTone,
    AnswerGap,
    Training,
    Settle,
    Online,
    OnlineCommand
  };

  /** 结果码。 */
  enum class Result : std::uint8_t { Ok = 0, Connect = 1, Ring = 2, NoCarrier = 3, Error = 4, Connect1200 = 5, NoDialtone = 6, Busy = 7, NoAnswer = 8, Connect2400 = 10 };

  /** 拨号串里的一段：一串数字或一次停顿。 */
  struct Segment {
    bool pause{false};
    std::string digits;
  };

  void factoryDefaults();
  void commandByte(std::uint8_t byte);
  void executeLine(const std::string& line);
  bool dial(const std::string& text);
  void startAnswer();
  void offHookNow();
  void hangUp();
  void fail(Result result);
  void emit(Result result);
  void emitConnect();
  void put(std::string_view text);
  void putLine(std::string_view text);
  void step();
  void beginDigits();
  void nextSegment();
  void startPulseDigit();
  void finishDigits();
  void beginTraining(bool originate);
  void pump();
  [[nodiscard]] std::uint64_t seconds(unsigned value) const { return static_cast<std::uint64_t>(value) * LineModem::SAMPLE_RATE; }

  contracts::hardware::PhoneLine& line_;
  LineModem modem_;
  std::array<std::uint8_t, 256> registers_{};
  bool echo_{false};
  bool verbose_{true};
  bool quiet_{false};
  unsigned x_{4};
  unsigned w_{0};
  unsigned speakerMode_{1};
  Phase phase_{Phase::Idle};
  bool offHook_{false};
  bool ringing_{false};
  unsigned rings_{0};
  std::uint64_t clock_{0};
  std::uint64_t offHookSamples_{0};
  std::uint64_t phaseStart_{0};
  std::uint64_t deadline_{0};
  std::uint64_t lastRingClock_{0};
  std::uint64_t carrierLostSince_{0};
  std::uint64_t lastDteByte_{0};
  unsigned plusCount_{0};
  bool pulse_{false};
  bool returnToCommand_{false};
  std::vector<Segment> segments_;
  std::size_t segment_{0};
  std::string pulseDigits_;
  unsigned pulsesLeft_{0};
  std::string dialed_;
  std::string command_;
  std::deque<std::uint8_t> toDte_;
  std::vector<std::int16_t> speaker_;
};

}  // namespace ember::logic::hardware
