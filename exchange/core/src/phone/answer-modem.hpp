/*
 * ------------------------------------------------------------------------
 * 名称：answer-modem.hpp
 * 说明：交换机上的“调制解调器端口”与服务的应答调制解调器：端口把一台调制解调器（modem-hayes）接到交换机的一根线上；应答调制解调器在端口上自动应答，连通后把数据交给登录主机。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：端口同时是调制解调器的电话线（PhoneLine）与交换机的线路另一端（Terminal）：调制解调器送出的声音与钩键直接交给交换机，交换机送来的声音与振铃放进端口；
 *       每个块先让调制解调器 run 一个块再让交换机 tick；
 *       登录主机（HostSession）只看到连通后的字节流，不知道调制解调器与线路；主机要挂断时先等发送的字节发完再多等 0.5 秒才复位调制解调器；
 *       应答调制解调器出厂后写 ATS0=1（响一声自动应答），每次挂断后重新写。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <span>
#include <string>

#include "contracts/hardware/phone-line.hpp"
#include "phone/switch.hpp"
#include "logic/hardware/modem-hayes/modem-hayes.hpp"

namespace ember::exchange {

/** 主机一侧的输出：送字节给呼叫方，或挂断。 */
class HostOutput {
 public:
  virtual ~HostOutput() = default;
  virtual void send(std::span<const std::uint8_t> bytes) = 0;
  /** 已经交给线路、还没送完的字节数：送大文件时按它控制节奏。 */
  [[nodiscard]] virtual std::size_t backlog() const { return 0; }
  /** 发完已经送出的字节后挂断。 */
  virtual void hangUp() = 0;
};

/** 登录主机的一次会话：从呼叫方连通到挂断。 */
class HostSession {
 public:
  virtual ~HostSession() = default;
  virtual void connected(HostOutput& output) = 0;
  virtual void received(std::span<const std::uint8_t> bytes, HostOutput& output) = 0;
  /** 连通期间每 20 毫秒调用一次（需要定时的主机用）。 */
  virtual void tick(HostOutput& /*output*/) {}
  virtual void disconnected() = 0;
  /** 登录成功（user 是用户名）与连接结束：工厂用它们维护在线名单（“在线用户”页）。 */
  virtual void loggedIn(const std::string& /*user*/) {}
  virtual void loggedOut() {}
  /** 网上对话的来电：来电字节排进本会话，下一次 tick 送出；不收（拒接、传输中）返回 false。 */
  virtual bool page(const std::string& /*gbkPage*/) { return false; }
};

/** 为服务号码创建会话。 */
class HostFactory {
 public:
  virtual ~HostFactory() = default;
  [[nodiscard]] virtual std::unique_ptr<HostSession> open(const std::string& service) = 0;
};

/** 把一台调制解调器接到交换机的一根线上。 */
class SwitchPort final : public contracts::hardware::PhoneLine, public Terminal {
 public:
  /** @param number 用户线的号码；服务的应答线给空。 */
  SwitchPort(Switch& exchange, std::string number, std::string service = {});
  ~SwitchPort() override;
  SwitchPort(const SwitchPort&) = delete;
  SwitchPort& operator=(const SwitchPort&) = delete;

  [[nodiscard]] Switch::LineId id() const { return id_; }

  // PhoneLine
  [[nodiscard]] bool available() const override { return true; }
  void setHook(bool offHook, std::uint64_t position) override { exchange_.hook(id_, offHook, position); }
  void write(std::span<const std::int16_t> samples) override { exchange_.audio(id_, samples); }
  std::size_t read(std::span<std::int16_t> out) override;
  [[nodiscard]] bool lastReadRepeated() const override { return lastReadRepeated_; }
  [[nodiscard]] bool ringing() const override { return ringing_; }

  // Terminal
  void ring(bool on) override { ringing_ = on; }
  void deliver(std::span<const std::int16_t> block, bool repeated) override;

 private:
  Switch& exchange_;
  Switch::LineId id_{Switch::NO_LINE};
  bool ringing_{false};
  std::deque<std::int16_t> toModem_;
  std::deque<bool> toModemRepeated_;
  bool lastReadRepeated_{false};
};

/** 服务的应答调制解调器：自动应答，连通后把字节流交给登录主机。 */
class AnswerModem final : public HostOutput {
 public:
  AnswerModem(Switch& exchange, std::string service, HostFactory& hosts);
  ~AnswerModem() override;
  AnswerModem(const AnswerModem&) = delete;
  AnswerModem& operator=(const AnswerModem&) = delete;

  /** 前进一个块：先于 Switch::tick 调用。 */
  void tick();
  /** 握手、连通、挂断与通话字节数写给 logger；name 是日志里这台调制解调器的称呼。 */
  void setLogger(std::string name, std::function<void(const std::string&)> logger) {
    name_ = std::move(name);
    logger_ = std::move(logger);
  }

  // HostOutput
  void send(std::span<const std::uint8_t> bytes) override {
    sent_ += bytes.size();
    outbound_.insert(outbound_.end(), bytes.begin(), bytes.end());
  }
  void hangUp() override { hangUpRequested_ = true; }
  [[nodiscard]] std::size_t backlog() const override { return outbound_.size(); }

 private:
  void configure();
  void log(const std::string& text) const {
    if (logger_) logger_(name_ + " " + text);
  }

  std::string service_;
  HostFactory& hosts_;
  SwitchPort port_;
  logic::hardware::ModemHayes modem_;
  std::unique_ptr<HostSession> session_;
  std::deque<std::uint8_t> outbound_;
  bool hangUpRequested_{false};
  unsigned hangUpWait_{0};
  std::string name_;
  std::function<void(const std::string&)> logger_;
  logic::hardware::ModemHayes::Status lastStatus_{logic::hardware::ModemHayes::Status::OnHook};
  std::size_t received_{0};
  std::size_t sent_{0};
};

}  // namespace ember::exchange
