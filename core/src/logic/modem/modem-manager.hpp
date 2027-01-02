/*
 * ------------------------------------------------------------------------
 * 名称：modem-manager.hpp
 * 说明：调制解调器服务：保存电话线设置、按设置连接电话局、读出调制解调器的状态。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：设置在核心启动时（start）读出并开始连接，从来没有保存过设置时用默认设置；替换设置时先校验，再保存、重连、发 modem.lineChanged；
 *       连接状态变化时（后台线程）也发 modem.lineChanged；调制解调器的状态取自运行中的主机（在模拟线程上读）；
 *       保存过“不接电话线”时不连接，状态是 stopped。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <memory>
#include <mutex>
#include <optional>

#include "contracts/modem/modem-service.hpp"
#include "contracts/runtime/runtime-service.hpp"
#include "platform/events/event-sink.hpp"

namespace ember::logic::modem {

/** 调制解调器服务。 */
class ModemManager final : public contracts::modem::ModemService {
 public:
  /**
   * @param store 设置的存取。
   * @param connection 到电话局的连接。
   * @param runtime 运行服务：读主机上调制解调器的状态。
   * @param events 事件发布；为空时不发事件。
   */
  ModemManager(std::shared_ptr<contracts::modem::LineStore> store, std::shared_ptr<contracts::modem::LineConnection> connection, std::shared_ptr<contracts::runtime::RuntimeService> runtime,
               std::shared_ptr<platform::EventSink> events);
  ~ModemManager() override;

  ModemManager(const ModemManager&) = delete;
  ModemManager& operator=(const ModemManager&) = delete;

  /** 读出保存的设置并开始连接；核心启动时调用一次。 */
  void start();
  /** 停止连接；核心停止时调用。 */
  void shutdown();

  [[nodiscard]] contracts::modem::ModemGetLineResult getLine() override;
  contracts::modem::ModemSetLineResult setLine(const contracts::modem::ModemSetLineParams& params) override;
  [[nodiscard]] contracts::modem::ModemStatusResult status() override;

 private:
  /** 发 modem.lineChanged（设置与连接状态）。 */
  void announce();

  std::shared_ptr<contracts::modem::LineStore> store_;
  std::shared_ptr<contracts::modem::LineConnection> connection_;
  std::shared_ptr<contracts::runtime::RuntimeService> runtime_;
  std::shared_ptr<platform::EventSink> events_;

  mutable std::mutex mutex_;
  std::optional<contracts::modem::LineSetting> setting_;
  bool stopped_{false};
};

}  // namespace ember::logic::modem
