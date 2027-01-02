/*
 * ------------------------------------------------------------------------
 * 名称：web-desk.hpp
 * 说明：因特网（上网软件的 F5）的主机一侧：网关与登录的几步对话，之后模拟文本浏览器 lynx：按软件转发的按键翻页、选链接、进入链接、后退、转到地址、回主页，页按软件的屏幕格式送出。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：协议与判定见 machines/yuxing/README.md 第 5 节；页是 VT100 字节流（ESC[H、ESC[2J、ESC[7m 反显链接、ESC[0m）、21 行 90 列，以 ~~NN 结尾；
 *       软件每条虚拟行固定占 3 条 30 列显示行，所以文字按 30 列排版、每 3 条文字行用光标定位打进同一条虚拟行（一页 63 行、一屏 9 行），显示上一行接一行；
 *       上下键的回应是不带 ~~NN 的局部重画（旧链接取消反显、新链接反显，至少含两个 ESC），其余按键回整页；
 *       软件在读页时一直等，所以取外部网页放在后台线程，结果在 tick 里送出，实时循环不被网络拖住；
 *       站点目录里有对应主机名子目录的网址直接读文件，不走网络；其他网址按 FetchOptions 取回（默认拒绝本机与内网地址）。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "web/html-text.hpp"
#include "web/http-fetch.hpp"
#include "web/site-directory.hpp"

namespace ember::exchange {

/** 主机要送给软件的内容。 */
struct WebReply {
  std::string text;
  /** 为真时在 text 之后加 ~ 和退格；text 为空且 framed 为假表示不送任何字节。 */
  bool framed{false};
};

/** 一次因特网会话。 */
class WebDesk {
 public:
  using Fetcher = std::function<FetchResult(const Url&, const FetchOptions&)>;
  using Logger = std::function<void(const std::string&)>;

  /**
   * @param site 站点目录（可以为空指针），必须比会话活得久。
   * @param fetcher 取外部网页；不给就用 fetchUrl。
   */
  WebDesk(const SiteDirectory* site, FetchOptions options, Logger logger = {}, Fetcher fetcher = {});
  ~WebDesk();
  WebDesk(const WebDesk&) = delete;
  WebDesk& operator=(const WebDesk&) = delete;

  /** 已经进入因特网（之后的命令先交给这里）。 */
  [[nodiscard]] bool active() const { return mode_ != Mode::None; }
  /** 浏览器正在等按键或回答：每个字节都是命令，不按行处理。 */
  [[nodiscard]] bool rawMode() const { return mode_ == Mode::Browse && sub_ != Sub::Url; }
  /** 收到 partialLine 这个半行之后，要不要回显刚收到的字节（登录的口令不回显）。 */
  [[nodiscard]] bool echoes(const std::string& partialLine) const;
  [[nodiscard]] std::optional<WebReply> onRawByte(char byte);
  /** 一行命令；返回 nullopt 表示不是这里的命令。 */
  [[nodiscard]] std::optional<WebReply> onLine(const std::string& rawLine);
  /** 每 20 毫秒调用一次：后台取网页完成时送出页。 */
  [[nodiscard]] std::optional<WebReply> tick();

 private:
  enum class Mode { None, Gateway, Login, Password, Shell, Browse };
  enum class Sub { Keys, Fetching, Url, Confirm };

  struct Page {
    Url url;
    std::shared_ptr<TextDocument> document;
    std::size_t top{0};
    int selected{-1};
  };

  struct Pending;

  [[nodiscard]] WebReply navigate(const Url& target, bool push);
  [[nodiscard]] WebReply showFetched(const FetchResult& result, const Url& requested, bool push);
  [[nodiscard]] WebReply show(Page page, bool push);
  [[nodiscard]] WebReply fullPage() const;
  [[nodiscard]] WebReply move(int direction);
  [[nodiscard]] WebReply scroll(int direction);
  [[nodiscard]] WebReply follow();
  [[nodiscard]] WebReply back();
  [[nodiscard]] WebReply prompt(const std::string& text);
  [[nodiscard]] int firstVisibleLink() const;
  [[nodiscard]] std::string updateFor(int oldLink, int newLink) const;
  [[nodiscard]] std::string linkSegments(int link, bool highlight) const;
  void log(const std::string& text) const {
    if (logger_) logger_(text);
  }

  const SiteDirectory* site_;
  FetchOptions options_;
  Logger logger_;
  Fetcher fetcher_;
  Mode mode_{Mode::None};
  Sub sub_{Sub::Keys};
  Page current_;
  std::vector<Page> history_;
  Url home_;
  std::shared_ptr<Pending> pending_;
};

}  // namespace ember::exchange
