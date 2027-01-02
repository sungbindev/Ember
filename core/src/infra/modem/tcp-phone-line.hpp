/*
 * ------------------------------------------------------------------------
 * 名称：tcp-phone-line.hpp
 * 说明：经 TCP 连到电话局程序的电话线：一根线一个连接，在后台线程里连接、登记、收发声音与钩键、断开后自动重连。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：协议见 shared/phone-line/line-protocol.hpp；
 *       连接失败、被拒绝或断开后每 5 秒重连一次；登记被接受之后线路才可用（available）；
 *       送出的消息放进队列，由后台线程发出；收到的声音放进缓冲，缓冲空了之后攒够 60 毫秒再开始送给调制解调器（抖动缓冲）；
 *       每块声音带重复标志（欠载重复块），read 在标志变化的边界停，lastReadRepeated 报告最近一次 read 的标志；
 *       开始送音后若缓冲放空（下行欠载），read 重复最近一段有效声音并带重复标志，让调制解调器维持载波、丢弃这段解调出的假字节，而不是送静音使载波消失；
 *       缓冲超过 0.5 秒时丢弃最旧的采样；重连后如果线路是摘机状态，登记通过后补发一次摘机；
 *       状态变化时在后台线程上调用状态处理函数（不在持锁时调用）；可以在任意线程使用。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <atomic>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "contracts/hardware/phone-line.hpp"

namespace ember::infra::phoneline {

/** 经 TCP 连到电话局程序的电话线。 */
class TcpPhoneLine final : public contracts::hardware::PhoneLine {
 public:
  /** 连接设置。 */
  struct Config {
    std::string host;
    std::uint16_t port{0};

    friend bool operator==(const Config&, const Config&) = default;
  };

  /** 连接状态。 */
  enum class State : std::uint8_t { Stopped, Connecting, Registered, Rejected, Disconnected };

  struct Status {
    State state{State::Stopped};
    /** 没有连上或被拒绝的原因。 */
    std::string reason;
    /** 电话局分配给本线的号码；只在已登记时有。 */
    std::string number;
    friend bool operator==(const Status&, const Status&) = default;
  };

  TcpPhoneLine() = default;
  ~TcpPhoneLine() override;
  TcpPhoneLine(const TcpPhoneLine&) = delete;
  TcpPhoneLine& operator=(const TcpPhoneLine&) = delete;

  /** 按设置开始连接；已在连接时先停掉旧的。 */
  void start(const Config& config);
  /** 停止连接并清空收发的数据。 */
  void stop();
  [[nodiscard]] Status status() const;
  /** 状态变化时调用的函数，在后台线程上调用；只能在 start 之前设置。 */
  void setStatusHandler(std::function<void()> handler) { handler_ = std::move(handler); }

  [[nodiscard]] bool available() const override;
  void setHook(bool offHook, std::uint64_t position) override;
  void write(std::span<const std::int16_t> samples) override;
  std::size_t read(std::span<std::int16_t> out) override;
  [[nodiscard]] bool lastReadRepeated() const override;
  [[nodiscard]] bool ringing() const override { return ringing_; }

 private:
  void run(Config config);
  void setStatus(State state, std::string reason);
  /** 运行一次连接：连上、登记、收发，直到断开或停止。 */
  void session(const Config& config);
  void enqueue(std::vector<std::uint8_t> message);

  mutable std::mutex mutex_;
  Status status_;
  std::deque<std::vector<std::uint8_t>> outbound_;
  std::deque<std::int16_t> inbound_;
  std::deque<bool> inboundRepeated_;
  /** 最近一段有效声音（最多一个调制解调器块），下行欠载时重复它维持载波。 */
  std::deque<std::int16_t> lastBlock_;
  bool lastReadRepeated_{false};
  bool playing_{false};
  bool offHook_{false};
  std::uint64_t hookPosition_{0};
  std::atomic<bool> ringing_{false};
  std::atomic<bool> stopping_{false};
  std::thread worker_;
  std::function<void()> handler_;
};

}  // namespace ember::infra::phoneline
