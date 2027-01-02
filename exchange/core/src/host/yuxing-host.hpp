/*
 * ------------------------------------------------------------------------
 * 名称：yuxing-host.hpp
 * 说明：裕兴中文上网软件（YXNET）的登录主机：按软件的协议实现登录、用户口令验证、管理窗口（账户、传信用点、改口令）、股市传真与裕兴世界的文字页。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：协议与每个判定的依据见 docs/14-调制解调器与联网.md 第 5.4 节与 machines/yuxing/README.md 第 3、4 节；
 *       每条回复以 ~ 加退格结束，软件发来的每个字符都回显（口令回显 *）；
 *       数据目录（服务数据）：yuxing2/ 是裕兴世界的文件、stock/ 是股市传真的文件，都是 UTF-8 的文本文件，文件第一个字符在软件里被 * 占用，
 *       每行显示 30 列（汉字 2 列，超出的截掉），文件补空行到整屏（股市 10 行、裕兴世界 12 行）；
 *       电子信箱与时空论坛见 message-desk.hpp，数据在数据目录的 messages.json
 *       （读不了时这两项暂停，软件发来命令时回复 Sorry）；
 *       文件库与 ZMODEM 下载见 file-library.hpp、transfer/zmodem-sender.hpp；
 *       因特网与网页浏览见 web/web-desk.hpp；网上对话（在线用户页、呼叫推送）见 pageUser
 *       与 machines/yuxing/README.md 第 4.8.2、4.8.3 节。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "phone/answer-modem.hpp"
#include "users/user-store.hpp"
#include "web/http-fetch.hpp"
#include "web/site-directory.hpp"

namespace ember::exchange {

class MessageStore;

/** 连通后等多久再送开机文字（块，每块 20 毫秒，共 2 秒）：模拟机先到数据状态，等对方调制解调器与上网软件都准备好；对方先发来字节则不再送。 */
inline constexpr unsigned YUXING_BANNER_BLOCKS = 100;
/** 对方还没说话时每隔多久补送一次开机文字（块，4 秒，最多补两次）：上网软件没收到第一次时不至于一直等。 */
inline constexpr unsigned YUXING_BANNER_REPEAT_BLOCKS = 200;
/** 软件发完一行网页命令后，主机等多久再送回复（块，0.5 秒）：软件发完命令行还要画状态行才开始收页，这段空档里到达的字节会被丢掉（页的第一个字节 ESC 丢了，页头变成“[H”）。 */
inline constexpr unsigned YUXING_WEB_REPLY_BLOCKS = 25;

/** 裕兴上网软件的登录主机工厂：每次连通创建一个会话。 */
class YuxingHostFactory final : public HostFactory {
 public:
  /**
   * @param users 用户表，必须比工厂活得久。
   * @param dataDirectory 服务数据目录。
   */
  YuxingHostFactory(UserStore& users, std::filesystem::path dataDirectory);
  ~YuxingHostFactory() override;

  [[nodiscard]] std::unique_ptr<HostSession> open(const std::string& service) override;

  /** 登录成功与失败时调用（在线路服务的线程里），参数是一行 UTF-8 说明。 */
  void setLogger(std::function<void(const std::string&)> logger) { logger_ = std::move(logger); }

  /** 网页浏览是否允许取本机与内网地址（默认不允许）。 */
  void setBrowsePrivateAddresses(bool allowed) { fetch_.allowPrivateAddresses = allowed; }
  /** 网页回复延后多少块送出（默认 YUXING_WEB_REPLY_BLOCKS；0 表示立刻送出，测试用）。 */
  void setWebReplyBlocks(unsigned blocks) { webReplyBlocks_ = blocks; }
  /** 站点目录（HTTP 站点与网页浏览共用）。 */
  [[nodiscard]] const SiteDirectory& site() const { return site_; }

  /** 此刻已登录的用户名（“在线用户”页用，按登录顺序）。 */
  [[nodiscard]] std::vector<std::string> onlineUsers() const;

  /** 会话登录时登记、连接结束时按令牌移除（session 是会话对象的地址，只当令牌用）。 */
  void addOnline(HostSession* session, const std::string& user);
  void removeOnline(const void* session);

  /**
   * 网上对话的呼叫：把来电页推给叫 target 的在线用户（gbkMessage 是呼叫方发来的 GBK 消息原文）。
   * @return 对方不在线或不收来电时返回 false（软件发完呼叫不读回复，失败只记日志）。
   */
  bool pageUser(const std::string& from, const std::string& target, const std::string& gbkMessage);

  /** 数据目录里还没有 yuxing2、stock 时写入示例文件。 */
  static void createSamples(const std::filesystem::path& dataDirectory);

 private:
  UserStore& users_;
  std::filesystem::path data_;
  SiteDirectory site_;
  FetchOptions fetch_;
  unsigned webReplyBlocks_{YUXING_WEB_REPLY_BLOCKS};
  std::unique_ptr<MessageStore> messages_;
  std::string messagesError_;
  std::function<void(const std::string&)> logger_;
  /** 已登录的会话：令牌（会话地址）、用户名与会话指针（推来电用）。
   *  所有会话都在电话局的同一个线程里跑，断开时先移出名单再销毁。 */
  struct OnlineEntry {
    const void* token;
    std::string name;
    HostSession* session;
  };
  mutable std::mutex onlineMutex_;
  std::vector<OnlineEntry> online_;
};

/**
 * 启动前的准备：读用户表；用户文件不存在时建一个默认用户（8001，口令 8010，1000 个信用点）；数据目录没有服务文件时写入示例。
 * @param note 做了什么的说明（默认用户的提醒），没有要说的就是空。
 * @return 用户文件读不了或写不了时返回 false，原因在 error。
 */
[[nodiscard]] bool prepareYuxingData(UserStore& users, const std::filesystem::path& dataDirectory, std::string& note, std::string& error);

}  // namespace ember::exchange
