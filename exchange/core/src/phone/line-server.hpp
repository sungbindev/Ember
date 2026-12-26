/*
 * ------------------------------------------------------------------------
 * 名称：line-server.hpp
 * 说明：电话局的线路服务：监听 TCP，接受 Ember 的电话线连接，登记并分配号码，把线路接到交换机，按真实时间每 20 毫秒推进一个块。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：线路协议见 core 的 shared/phone-line/line-protocol.hpp；一个后台线程做全部的读、交换与应答调制解调器的推进，
 *       每根线有一个发送线程（慢的客户端不会拖住别的线，发送队列超过 2 秒就断开它）；
 *       连接后 5 秒内要登记；每个连接开 TCP 保活探测（空闲 30 秒后探 3 次判死），半开连接最迟 45 秒清理；
 *       名额两层：同一地址活跃（非 Idle）线数超 maxLinesPerAddress、或登记总数超 maxIdlePerAddress 时拒绝并说明原因，
 *       空闲挂机不占活跃额度；
 *       号码从起始号码往后分配，断开后号码可以再分配；Windows 与 Linux 共用。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "phone/answer-modem.hpp"
#include "config/config.hpp"
#include "phone/switch.hpp"

namespace ember::platform {
class TcpListener;
}

namespace ember::exchange {

/** 电话局的线路服务。 */
class LineServer {
 public:
  /** 某一刻的状态（给界面与日志用）。 */
  struct Snapshot {
    std::vector<Switch::LineInfo> lines;
    /** 已登记的用户线数。 */
    unsigned registered{0};
  };

  /** @param hosts 登录主机的工厂，必须比服务活得久。 */
  LineServer(Config config, HostFactory& hosts);
  ~LineServer();
  LineServer(const LineServer&) = delete;
  LineServer& operator=(const LineServer&) = delete;

  /** 设置日志函数（在后台线程上调用）；只能在 start 之前设置。 */
  void setLogger(std::function<void(const std::string&)> logger) { logger_ = std::move(logger); }

  /** 开始监听并启动后台线程；失败时 error 写入原因。 */
  [[nodiscard]] bool start(std::string& error);
  /** 停止：断开全部线路并等后台线程退出。 */
  void stop();

  /** 实际监听的端口（配置里写 0 以外的端口时与配置相同）。 */
  [[nodiscard]] std::uint16_t port() const;
  [[nodiscard]] Snapshot snapshot();

 private:
  struct Session;

  void run();
  void accept();
  void pump(Session& session);
  void handle(Session& session, const std::uint8_t* data, std::size_t size);
  void reject(Session& session, const std::string& reason);
  void remove(Session& session);
  void log(const std::string& text);

  Config config_;
  HostFactory& hosts_;
  std::function<void(const std::string&)> logger_;
  std::unique_ptr<platform::TcpListener> listener_;
  Switch switch_;
  std::vector<std::unique_ptr<AnswerModem>> modems_;
  std::vector<std::unique_ptr<Session>> sessions_;
  std::mutex mutex_;
  std::atomic<bool> stopping_{false};
  std::thread worker_;
};

}  // namespace ember::exchange
