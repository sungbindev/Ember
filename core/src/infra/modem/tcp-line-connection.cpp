/*
 * ------------------------------------------------------------------------
 * 名称：tcp-line-connection.cpp
 * 说明：TcpPhoneLine 的连接接口的实现，见 tcp-line-connection.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * ------------------------------------------------------------------------
 */

#include "infra/modem/tcp-line-connection.hpp"

namespace ember::infra::phoneline {

void TcpLineConnection::start(const contracts::modem::LineSetting& line) { line_->start(TcpPhoneLine::Config{line.host, static_cast<std::uint16_t>(line.port)}); }

contracts::modem::LineStatus TcpLineConnection::status() const {
  const TcpPhoneLine::Status status = line_->status();
  contracts::modem::LineStatus result;
  switch (status.state) {
    case TcpPhoneLine::State::Stopped: result.state = "stopped"; break;
    case TcpPhoneLine::State::Connecting: result.state = "connecting"; break;
    case TcpPhoneLine::State::Registered: result.state = "registered"; break;
    case TcpPhoneLine::State::Rejected: result.state = "rejected"; break;
    case TcpPhoneLine::State::Disconnected: result.state = "disconnected"; break;
  }
  if (!status.reason.empty()) result.reason = status.reason;
  if (!status.number.empty()) result.number = status.number;
  return result;
}

}  // namespace ember::infra::phoneline
