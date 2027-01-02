/*
 * ------------------------------------------------------------------------
 * 名称：tcp-line-connection.hpp
 * 说明：把 TcpPhoneLine 接成 modem 模块的“到电话局的连接”：设置与状态在两种表示之间转换。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：线路本身（声音、钩键、振铃）由同一个 TcpPhoneLine 对象提供给主机型号目录的转接对象。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <memory>

#include "contracts/modem/modem-service.hpp"
#include "infra/modem/tcp-phone-line.hpp"

namespace ember::infra::phoneline {

/** TcpPhoneLine 的连接接口。 */
class TcpLineConnection final : public contracts::modem::LineConnection {
 public:
  explicit TcpLineConnection(std::shared_ptr<TcpPhoneLine> line) : line_(std::move(line)) {}

  void start(const contracts::modem::LineSetting& line) override;
  void stop() override { line_->stop(); }
  [[nodiscard]] contracts::modem::LineStatus status() const override;
  void setStatusHandler(std::function<void()> handler) override { line_->setStatusHandler(std::move(handler)); }

 private:
  std::shared_ptr<TcpPhoneLine> line_;
};

}  // namespace ember::infra::phoneline
