/*
 * ------------------------------------------------------------------------
 * 名称：site-server.hpp
 * 说明：站点的 HTTP 服务：监听一个地址与端口，用 GET 与 HEAD 提供站点目录里的文件，可以再登记一个接收表单的 POST 路径（测试账号的网页注册用它），电脑上的浏览器也能打开。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：每个连接一个线程，请求头至多 16 KB、表单体至多 4 KB、读写各有超时，同时服务的连接数有上限；不支持 Keep-Alive，响应后关闭连接；只接受 application/x-www-form-urlencoded 表单；其他方法和未登记的 POST 路径回 405。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <thread>

#include "platform/network/tcp-socket.hpp"
#include "web/site-directory.hpp"

namespace ember::exchange {

/** 站点的 HTTP 服务。 */
class SiteServer {
 public:
  /** @param site 站点目录，必须比服务活得久。 */
  SiteServer(const SiteDirectory& site, std::string address, std::uint16_t port);
  ~SiteServer();
  SiteServer(const SiteServer&) = delete;
  SiteServer& operator=(const SiteServer&) = delete;

  /** 开始监听；端口被占用等失败时返回 false，原因在 error。 */
  [[nodiscard]] bool start(std::string& error);
  /** 停止监听并等进行中的连接结束。 */
  void stop();
  /** 实际监听的端口（构造时给 0 由系统选）。 */
  [[nodiscard]] std::uint16_t port() const;
  void setLogger(std::function<void(const std::string&)> logger) { logger_ = std::move(logger); }

  /** POST 表单的处理函数：参数是解码后的字段与提交者的网络地址，返回要回的页。 */
  using PostHandler = std::function<SiteResponse(const std::map<std::string, std::string>& fields, const std::string& peer)>;
  /** 登记一个接收 POST 表单的路径（如 "/register"），必须在 start 之前调用。 */
  void setPostHandler(std::string path, PostHandler handler) {
    postPath_ = std::move(path);
    postHandler_ = std::move(handler);
  }

 private:
  void acceptLoop();
  void serve(platform::TcpSocket socket);

  const SiteDirectory& site_;
  std::string address_;
  std::uint16_t port_;
  std::unique_ptr<platform::TcpListener> listener_;
  std::thread acceptor_;
  std::atomic<bool> stopping_{false};
  std::atomic<int> active_{0};
  std::function<void(const std::string&)> logger_;
  std::string postPath_;
  PostHandler postHandler_;
};

}  // namespace ember::exchange
