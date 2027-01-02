/*
 * ------------------------------------------------------------------------
 * 名称：answer-modem.cpp
 * 说明：交换机上的调制解调器端口与应答调制解调器的实现，见 answer-modem.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * ------------------------------------------------------------------------
 */

#include "phone/answer-modem.hpp"

#include <algorithm>
#include <vector>

namespace ember::exchange {

namespace {

/** 主机要挂断时，字节发完之后再等的块数：0.5 秒。 */
constexpr unsigned HANGUP_GRACE_BLOCKS = 25;
/** 声音攒到 0.5 秒还没被调制解调器取走就丢掉最旧的。 */
constexpr std::size_t BACKLOG_SAMPLES = 4000;

}  // namespace

SwitchPort::SwitchPort(Switch& exchange, std::string number, std::string service) : exchange_(exchange) { id_ = exchange_.attach(*this, std::move(number), std::move(service)); }

SwitchPort::~SwitchPort() { exchange_.detach(id_); }

std::size_t SwitchPort::read(std::span<std::int16_t> out) {
  // 一次 read 只取同一种块（正常或重复），调制解调器按块丢弃重复块的字节
  if (toModem_.empty()) return 0;
  const bool repeated = toModemRepeated_.front();
  std::size_t count = 0;
  while (count < out.size() && !toModem_.empty() && toModemRepeated_.front() == repeated) {
    out[count] = toModem_.front();
    toModem_.pop_front();
    toModemRepeated_.pop_front();
    ++count;
  }
  lastReadRepeated_ = repeated;
  return count;
}

void SwitchPort::deliver(std::span<const std::int16_t> block, bool repeated) {
  toModem_.insert(toModem_.end(), block.begin(), block.end());
  toModemRepeated_.insert(toModemRepeated_.end(), block.size(), repeated);
  while (toModem_.size() > BACKLOG_SAMPLES) {
    toModem_.pop_front();
    toModemRepeated_.pop_front();
  }
}

AnswerModem::AnswerModem(Switch& exchange, std::string service, HostFactory& hosts) : service_(service), hosts_(hosts), port_(exchange, {}, service), modem_(port_) { configure(); }

AnswerModem::~AnswerModem() {
  if (session_) session_->disconnected();
}

void AnswerModem::configure() {
  for (const char byte : std::string("ATS0=1\r")) modem_.receiveFromDte(static_cast<std::uint8_t>(byte));
}

void AnswerModem::tick() {
  modem_.run(BLOCK_SAMPLES);
  const auto status = modem_.status();
  if (status != lastStatus_) {
    lastStatus_ = status;
    using Status = logic::hardware::ModemHayes::Status;
    if (status == Status::Ringing) log("振铃");
    else if (status == Status::Handshaking) log("开始握手");
    else if (status == Status::Connected) log("握手完成，速率 " + std::to_string(modem_.rate()));
    else if (status == Status::OnHook) log("已挂机");
  }
  std::uint8_t byte = 0;
  if (!session_ && modem_.online()) {
    // 连通前的结果码（CARRIER、CONNECT）不是数据
    while (modem_.popToDte(byte)) {
    }
    received_ = 0;
    sent_ = 0;
    session_ = hosts_.open(service_);
    if (session_) session_->connected(*this);
  } else if (session_ && !modem_.online()) {
    log("通话结束：收到 " + std::to_string(received_) + " 字节，发出 " + std::to_string(sent_) + " 字节");
    session_->disconnected();
    session_.reset();
    outbound_.clear();
    hangUpRequested_ = false;
  }
  if (!session_) {
    while (modem_.popToDte(byte)) {
    }
    return;
  }
  std::vector<std::uint8_t> received;
  while (modem_.popToDte(byte)) received.push_back(byte);
  if (!received.empty()) {
    received_ += received.size();
    session_->received(received, *this);
  }
  session_->tick(*this);
  while (!outbound_.empty() && modem_.canAccept()) {
    modem_.receiveFromDte(outbound_.front());
    outbound_.pop_front();
  }
  if (hangUpRequested_ && outbound_.empty()) {
    if (++hangUpWait_ >= HANGUP_GRACE_BLOCKS) {
      log("主机要求挂断");
      hangUpRequested_ = false;
      hangUpWait_ = 0;
      modem_.reset();
      configure();
    }
  }
}

}  // namespace ember::exchange
