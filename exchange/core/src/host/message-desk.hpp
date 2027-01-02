/*
 * ------------------------------------------------------------------------
 * 名称：message-desk.hpp
 * 说明：电子信箱与时空论坛的主机一侧：按上网软件的协议处理 E、F 进入之后的命令，生成信件页、论坛列表页与线索列表，处理写信、回复、转发与删除。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：协议与每个判定的依据见 machines/yuxing/README.md 第 4.2 到 4.4 节；回复文字都不含结尾的 ~ 加退格，由会话加上；
 *       信件页与帖子页同一个格式：第 1 行 From，第 2 行 Subject 与 To，第 3 行 Cc，第 4 行起固定到 158 字节是页头，之后是正文，页尾的菜单行在固定位置放 C 与 A 两个标志；
 *       写信时正文各行不回显（只回显 /S 的前缀），软件在“应答点”之前不等回显；
 *       邮件附件与论坛附件：写信时软件发 A 就要求上载（会话用 ZMODEM 接收器收下，结果由 uploadFinished 交回），收件人读到带附件的信时页尾是附加文件询问（(Y/N)?），答 Y 就由会话用 ZMODEM 发送附件。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "host/message-store.hpp"
#include "users/user-store.hpp"

namespace ember::exchange {

/** 一个登录用户的信箱与论坛会话。 */
class MessageDesk {
 public:
  using Clock = std::function<std::int64_t()>;

  /** @param clock 取当前时间（Unix 秒）；不给就用系统时间。 */
  MessageDesk(MessageStore& store, UserStore& users, std::string user, Clock clock = {});

  /** 已经进入信箱或论坛（之后的命令先交给这里）。 */
  [[nodiscard]] bool active() const { return mode_ != Mode::None; }
  /** 正在等一个不带回车的单字节命令（删除后的 N、线索列表的 C）。 */
  [[nodiscard]] bool rawMode() const { return raw_ != Raw::None; }
  /** 是否在正文输入模式：正文行可以是 GB2312 中文（首字节为高字节），命令行首字节必为 ASCII。 */
  [[nodiscard]] bool composingBody() const { return mode_ == Mode::ComposeBody; }
  /** 收到 partialLine 这个半行之后，要不要把刚收到的字节回显给软件。 */
  [[nodiscard]] bool echoes(const std::string& partialLine) const;
  /** 单字节命令；返回 nullopt 表示这个字节不归这里处理（已退出单字节状态，按普通字节处理）。 */
  [[nodiscard]] std::optional<std::string> onRawByte(char byte);
  /** 一行命令（GBK 字节，不含回车）；返回 nullopt 表示不是这里的命令。 */
  [[nodiscard]] std::optional<std::string> onLine(const std::string& rawLine);
  /** 现在的状态名（写日志用）。 */
  [[nodiscard]] const char* modeName() const;

  /** 要发给软件的附件。 */
  struct Download {
    std::string name;
    std::vector<std::uint8_t> data;
  };
  /** 取走待发的附件（答了 Y 之后有）；回复文字是发送前的提示。 */
  [[nodiscard]] std::optional<Download> takeDownload();
  /** 取走“要上载”的请求（写信时软件发了 A 之后为真）：会话要启动接收器。 */
  [[nodiscard]] bool takeUploadRequest();
  /** 上载结束：成功时 name 与 data 是收到的文件。 */
  void uploadFinished(bool ok, const std::string& name, std::vector<std::uint8_t> data);

 private:
  enum class Mode { None, Mail, MailRead, Board, BoardRead, ComposeTo, ComposeSubject, ComposeBody, ComposeAfter, ComposeCc, ReplyAsk, ForwardTo, ForwardConfirm };
  enum class Raw { None, Continue, Threads };

  struct Draft {
    bool reply{false};
    bool quote{false};
    bool quoteAnswered{false};
    bool receipt{false};
    std::uint64_t parent{0};
    std::vector<std::string> to;
    std::vector<std::string> cc;
    std::string subject;
    std::string quoted;
    std::vector<std::string> body;
    bool uploadAttempted{false};
    unsigned blanksAfterUpload{0};
    std::string attachName;
    std::vector<std::uint8_t> attachData;
  };

  [[nodiscard]] bool mailSide() const;
  [[nodiscard]] Mode readMode() const;
  [[nodiscard]] std::vector<Message> items() const;
  [[nodiscard]] std::string enterMail();
  [[nodiscard]] std::string enterForum();
  [[nodiscard]] std::string boardBanner() const;
  [[nodiscard]] std::string open(bool last);
  [[nodiscard]] std::string neighbor(int direction);
  [[nodiscard]] std::string pageOf(const Message& message) const;
  /** 给软件看的页；带附件的信同时记下“正在等附加文件询问的回答”。 */
  [[nodiscard]] std::string present(const Message& message);
  [[nodiscard]] std::string currentPage();
  void touch(const Message& message);
  [[nodiscard]] std::string boardListPage() const;
  [[nodiscard]] std::string threadPage();
  [[nodiscard]] std::string deleteCurrent();
  [[nodiscard]] std::string startCompose();
  [[nodiscard]] std::string startReply();
  [[nodiscard]] std::string composeTo(const std::string& rawLine);
  [[nodiscard]] std::string composeBody(const std::string& rawLine);
  [[nodiscard]] std::string composeAfter(const std::string& line);
  [[nodiscard]] std::string composeCc(const std::string& line);
  [[nodiscard]] std::optional<std::string> replyAsk(const std::string& command);
  [[nodiscard]] std::string forwardTo(const std::string& line);
  [[nodiscard]] std::string finish();
  [[nodiscard]] std::string cancelCompose();
  [[nodiscard]] std::optional<std::string> resolveUser(std::string token) const;
  [[nodiscard]] std::optional<std::vector<std::string>> parseRecipients(const std::string& line) const;
  [[nodiscard]] std::string emptyPage() const;
  [[nodiscard]] std::int64_t now() const;

  MessageStore& store_;
  UserStore& users_;
  std::string user_;
  Clock clock_;
  Mode mode_{Mode::None};
  Raw raw_{Raw::None};
  Mode base_{Mode::Mail};
  std::string board_;
  std::uint64_t current_{0};
  bool edgeReread_{false};
  bool attachAsk_{false};
  bool uploadWanted_{false};
  std::optional<Download> download_;
  std::size_t threadOffset_{0};
  Draft draft_;
};

}  // namespace ember::exchange
