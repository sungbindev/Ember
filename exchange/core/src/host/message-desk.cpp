/*
 * ------------------------------------------------------------------------
 * 名称：message-desk.cpp
 * 说明：电子信箱与时空论坛的主机一侧的实现，见 message-desk.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * ------------------------------------------------------------------------
 */

#include "host/message-desk.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <ctime>
#include <utility>

#include "host/text-codec.hpp"

namespace ember::exchange {

namespace {

constexpr std::size_t PAGE_LIMIT = 6000;
constexpr std::size_t MAX_BODY_LINES = 190;
constexpr std::size_t THREADS_PER_PAGE = 60;
constexpr std::size_t MAX_RECIPIENTS = 8;
constexpr std::size_t SUBJECT_BYTES = 20;

std::string trim(const std::string& text) {
  std::size_t begin = 0;
  std::size_t end = text.size();
  while (begin < end && (text[begin] == ' ' || text[begin] == '\t')) ++begin;
  while (end > begin && (text[end - 1] == ' ' || text[end - 1] == '\t')) --end;
  return text.substr(begin, end - begin);
}

std::string trimRight(const std::string& text) {
  std::size_t end = text.size();
  while (end > 0 && (text[end - 1] == ' ' || text[end - 1] == '\t')) --end;
  return text.substr(0, end);
}

std::string lower(std::string text) {
  for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return text;
}

std::string join(const std::vector<std::string>& parts) {
  std::string text;
  for (const std::string& part : parts) text += (text.empty() ? "" : ",") + part;
  return text;
}

std::tm localTime(std::int64_t seconds) {
  const std::time_t time = static_cast<std::time_t>(seconds);
  std::tm result{};
#ifdef _WIN32
  localtime_s(&result, &time);
#else
  localtime_r(&time, &result);
#endif
  return result;
}

/** 信件页第 1 行的日期，如 Mon Dec 14 12:30:45 pm（软件取到第一个小写 m 为止，所以月份与星期不能含小写 m）。 */
std::string mailDate(std::int64_t seconds) {
  static const char* const days[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
  static const char* const months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  const std::tm time = localTime(seconds);
  const int hour = time.tm_hour % 12 == 0 ? 12 : time.tm_hour % 12;
  char buffer[64];
  std::snprintf(buffer, sizeof buffer, "%s %s %d %d:%02d:%02d %s", days[time.tm_wday], months[time.tm_mon], time.tm_mday, hour, time.tm_min, time.tm_sec, time.tm_hour < 12 ? "am" : "pm");
  return buffer;
}

/** 线索列表里的日期，如 12/14/98。 */
std::string shortDate(std::int64_t seconds) {
  const std::tm time = localTime(seconds);
  char buffer[32];
  std::snprintf(buffer, sizeof buffer, "%02d/%02d/%02d", time.tm_mon + 1, time.tm_mday, (time.tm_year + 1900) % 100);
  return buffer;
}

/** 去掉会破坏页格式的字符（~ 与控制字符）。 */
std::string clean(const std::string& gbk) {
  std::string result;
  for (const char c : gbk) {
    if (c != '~' && static_cast<unsigned char>(c) >= 0x20) result.push_back(c);
  }
  return result;
}

/** UTF-8 文字转成不超过 bytes 个 GBK 字节、可以直接放进页里的文字。 */
std::string fitted(const std::string& utf8, std::size_t columns) { return trimRight(gbkFit(clean(utf8ToGbk(utf8)), columns)); }

std::vector<std::string> splitLines(const std::string& text) {
  std::vector<std::string> lines;
  std::string current;
  for (const char c : text) {
    if (c == '\n') {
      lines.push_back(current);
      current.clear();
    } else if (c != '\r') {
      current.push_back(c);
    }
  }
  if (!current.empty()) lines.push_back(current);
  return lines;
}

std::string quoteOf(const Message& message) {
  std::string text = "On " + mailDate(message.time) + ", " + message.from + " wrote:\n";
  for (const std::string& line : splitLines(message.body)) text += "> " + line + "\n";
  return text + "\n";
}

std::string subjectWith(const std::string& prefix, const std::string& subject) {
  const std::string head = subject.rfind(prefix, 0) == 0 ? std::string() : prefix;
  return gbkToUtf8(fitted(head + subject, SUBJECT_BYTES));
}

}  // namespace

MessageDesk::MessageDesk(MessageStore& store, UserStore& users, std::string user, Clock clock) : store_(store), users_(users), user_(std::move(user)), clock_(std::move(clock)) {}

std::int64_t MessageDesk::now() const { return clock_ ? clock_() : static_cast<std::int64_t>(std::time(nullptr)); }

bool MessageDesk::mailSide() const {
  switch (mode_) {
    case Mode::Mail:
    case Mode::MailRead: return true;
    case Mode::Board:
    case Mode::BoardRead: return false;
    default: return base_ == Mode::Mail;
  }
}

MessageDesk::Mode MessageDesk::readMode() const { return base_ == Mode::Mail ? Mode::MailRead : Mode::BoardRead; }

const char* MessageDesk::modeName() const {
  switch (mode_) {
    case Mode::None: return "主菜单";
    case Mode::Mail: return "信箱";
    case Mode::MailRead: return "读信";
    case Mode::Board: return "论坛";
    case Mode::BoardRead: return "读帖";
    case Mode::ComposeTo: return "写信（收件人）";
    case Mode::ComposeSubject: return "写信（主题）";
    case Mode::ComposeBody: return "写信（正文）";
    case Mode::ComposeAfter: return "写信（发送后）";
    case Mode::ComposeCc: return "写信（抄送）";
    case Mode::ReplyAsk: return "回复（是否引用）";
    case Mode::ForwardTo: return "转发（收件人）";
    case Mode::ForwardConfirm: return "转发（完成）";
  }
  return "";
}

bool MessageDesk::echoes(const std::string& partialLine) const {
  if (mode_ != Mode::ComposeBody) return true;
  const std::string text = lower(partialLine);
  if (draft_.reply && draft_.body.empty() && text == "x") return true;
  static const std::string tag = "/s";
  return text.size() <= tag.size() && tag.compare(0, text.size(), text) == 0;
}

std::vector<Message> MessageDesk::items() const { return mailSide() ? store_.mailbox(user_) : store_.posts(board_); }

std::string MessageDesk::emptyPage() const { return mailSide() ? "Sorry, no mail.\r\n" : "Sorry, no messages.\r\n"; }

std::string MessageDesk::enterMail() {
  mode_ = Mode::Mail;
  base_ = Mode::Mail;
  current_ = 0;
  const std::vector<Message> box = store_.mailbox(user_);
  const auto unread = std::count_if(box.begin(), box.end(), [](const Message& message) { return !message.read; });
  return "\r\nYou have " + std::to_string(box.size()) + " message(s), " + std::to_string(unread) + " unread.\r\n";
}

std::string MessageDesk::boardBanner() const { return "\r\nCurrent board: " + utf8ToGbk(board_) + "\r\nR read, W write, T threads, S? boards.\r\n"; }

std::string MessageDesk::enterForum() {
  mode_ = Mode::Board;
  base_ = Mode::Board;
  current_ = 0;
  if (!store_.findBoard(board_)) {
    const std::vector<Board> boards = store_.boards();
    board_ = boards.empty() ? std::string() : boards.front().name;
  }
  return boardBanner();
}

void MessageDesk::touch(const Message& message) {
  if (!mailSide() || !store_.markRead(user_, message.id) || !message.receipt || !users_.find(message.from)) return;
  Message receipt;
  receipt.from = user_;
  receipt.to = message.from;
  receipt.subject = subjectWith("Read: ", message.subject);
  receipt.body = user_ + " has read your message.\n";
  receipt.time = now();
  std::string ignored;
  (void)store_.deliver(receipt, {message.from}, ignored);
}

std::string MessageDesk::pageOf(const Message& message) const {
  const bool forum = !message.board.empty();
  const std::string to = message.to.empty() ? (forum ? "ALL" : user_) : message.to;
  std::string page = "From: " + clean(utf8ToGbk(message.from)) + "@yuxing.cn " + mailDate(message.time) + "\r\n";
  page += gbkFit(clean(utf8ToGbk("Subject: " + message.subject)), 30) + "To: " + clean(utf8ToGbk(to)) + "\r\n";
  page += gbkFit(clean(utf8ToGbk("Cc: " + message.cc)), 30) + "\r\n";
  // 第 4 行起到 158 字节是页头的固定区，正文从这里之后开始
  page += std::string(30, ' ') + "\r\n" + std::string(124, ' ') + "\r\n";
  for (const std::string& line : splitLines(message.body)) {
    if (page.size() + line.size() > PAGE_LIMIT) break;
    page += clean(utf8ToGbk(line)) + "\r\n";
  }
  const bool own = forum && message.from == user_;
  if (!message.attachmentKey.empty() && !message.deleted) {
    // 页尾是 (Y/N)?：软件从 \r\nThe 起偏移 12 到引号之前是文件名；倒数第 49、44 个字节是空格，不会被当成 C 与 A 标志
    std::string name = clean(message.attachmentName);
    std::replace(name.begin(), name.end(), '"', '\'');
    page += "\r\nThe file \"" + name + "\" is attached. Download it?" + std::string(41, ' ') + "(Y/N)?";
    return page;
  }
  // 页尾第 49 个字节是 C、第 44 个字节是 A（本人的帖子）：软件靠它们决定删除与转发的做法
  page += "\r\n(R)eply" + std::string(1, ' ') + "    " + (own ? "A" : " ") + std::string(39, ' ') + "\r\n";
  return page;
}

std::string MessageDesk::present(const Message& message) {
  attachAsk_ = !message.attachmentKey.empty() && !message.deleted;
  return pageOf(message);
}

std::string MessageDesk::currentPage() {
  const std::optional<Message> message = mailSide() ? store_.mail(user_, current_) : store_.post(current_);
  return message ? present(*message) : emptyPage();
}

std::string MessageDesk::open(bool last) {
  const std::vector<Message> list = items();
  if (list.empty()) return emptyPage();
  const Message& message = last ? list.back() : list.front();
  current_ = message.id;
  touch(message);
  mode_ = readMode();
  return present(message);
}

std::string MessageDesk::neighbor(int direction) {
  const std::vector<Message> list = items();
  const Message* target = nullptr;
  if (direction > 0) {
    for (const Message& message : list) {
      if (message.id > current_) {
        target = &message;
        break;
      }
    }
  } else {
    for (auto iterator = list.rbegin(); iterator != list.rend(); ++iterator) {
      if (iterator->id < current_) {
        target = &*iterator;
        break;
      }
    }
  }
  if (!target) {
    // 软件读到这个页之后发 R 重读当前的
    edgeReread_ = true;
    return direction > 0 ? "You have reached the end\r\n" : "You have reached the start\r\n";
  }
  current_ = target->id;
  touch(*target);
  return present(*target);
}

std::string MessageDesk::boardListPage() const {
  std::string page = gbkFit("Board list", 64) + "\r\n" + std::string(60, '-') + "\r\n";
  for (const Board& board : store_.boards()) {
    char count[16];
    std::snprintf(count, sizeof count, "%04zu", std::min<std::size_t>(store_.postCount(board.name), 9999));
    // 名字字段第 1 列是前导空格（同文件库列表页）：软件选中后从第 2 列起发论坛名，少了它名字会缺首字母
    page += " " + gbkFit(clean(utf8ToGbk(board.name)), 14) + " " + count + std::string(11, ' ') + gbkFit(clean(utf8ToGbk(board.moderator)), 8) + "  " + gbkFit(clean(utf8ToGbk(board.description)), 16) + "\r\n";
  }
  return page + "\r\n";
}

std::string MessageDesk::threadPage() {
  std::vector<Message> tops;
  for (const Message& message : store_.posts(board_)) {
    if (message.parent == 0) tops.push_back(message);
  }
  std::reverse(tops.begin(), tops.end());
  std::string page = "\r\nThread list\r\n";
  std::size_t index = threadOffset_;
  for (std::size_t count = 0; index < tops.size() && count < THREADS_PER_PAGE; ++index, ++count) {
    const Message& message = tops[index];
    std::string title = clean(utf8ToGbk(message.subject));
    std::replace(title.begin(), title.end(), '/', '|');
    char id[16];
    std::snprintf(id, sizeof id, "%07llu", static_cast<unsigned long long>(message.id));
    page += std::string("#") + id + " " + shortDate(message.time) + "  " + title + "/" + clean(utf8ToGbk(message.from)) + "\r\n";
  }
  threadOffset_ = index;
  if (index < tops.size()) {
    raw_ = Raw::Threads;
    page += "(more)\r\n";
  } else {
    raw_ = Raw::None;
    page += "End\r\n";
  }
  return page;
}

std::string MessageDesk::deleteCurrent() {
  std::string error;
  if (mailSide()) {
    if (!store_.removeMail(user_, current_, error)) return "\r\nSorry, no current mail.\r\n";
  } else {
    const std::optional<Message> post = store_.post(current_);
    if (!post || post->deleted || post->from != user_) return "\r\nSorry, this message is not yours.\r\n";
    if (!store_.removePost(current_, error)) return "\r\nSorry, delete failed.\r\n";
  }
  current_ = 0;
  raw_ = Raw::Continue;
  // 软件看到回复以 ue? 结束就先发一个 N（不带回车）
  return "\r\nMessage deleted. Continue?";
}

std::string MessageDesk::startCompose() {
  draft_ = Draft{};
  mode_ = Mode::ComposeTo;
  return "\r\nCompose ok\r\n";
}

std::string MessageDesk::startReply() {
  const std::optional<Message> original = mailSide() ? store_.mail(user_, current_) : store_.post(current_);
  if (!original || original->deleted) return "\r\nSorry, no current message.\r\n";
  draft_ = Draft{};
  draft_.reply = true;
  draft_.subject = subjectWith("Re: ", original->subject);
  draft_.quoted = quoteOf(*original);
  if (mailSide()) draft_.to = {original->from};
  else draft_.parent = original->parent != 0 ? original->parent : original->id;
  mode_ = Mode::ReplyAsk;
  return "\r\nQuote? (Y/N)\r\n";
}

std::optional<std::string> MessageDesk::replyAsk(const std::string& command) {
  if (command == "y") {
    draft_.quote = true;
    return "\r\nquoted\r\n";
  }
  if (command == "a" || command == "n") {
    if (command == "n") draft_.quote = false;
    mode_ = Mode::ComposeBody;
    return command == "a" ? "\r\nbody attached\r\n" : "\r\nok\r\n";
  }
  mode_ = readMode();
  draft_ = Draft{};
  return std::nullopt;
}

std::optional<std::string> MessageDesk::resolveUser(std::string token) const {
  token = trim(gbkToUtf8(token));
  const std::size_t at = token.find('@');
  if (at != std::string::npos) {
    const std::string domain = lower(token.substr(at + 1));
    if (domain != "yuxing" && domain != "yuxing.cn") return std::nullopt;
    token.resize(at);
  }
  if (token.empty()) return std::nullopt;
  if (lower(token) == "yxservice") return std::string("YXSERVICE");
  if (users_.find(token)) return token;
  for (const UserInfo& info : users_.list()) {
    if (lower(info.name) == lower(token)) return info.name;
  }
  return std::nullopt;
}

std::optional<std::vector<std::string>> MessageDesk::parseRecipients(const std::string& line) const {
  std::vector<std::string> names;
  std::string token;
  const auto flush = [&]() {
    if (token.empty()) return true;
    const std::optional<std::string> name = resolveUser(token);
    token.clear();
    if (!name) return false;
    if (std::find(names.begin(), names.end(), *name) == names.end()) names.push_back(*name);
    return true;
  };
  for (const char c : line) {
    if (c == ',' || c == ';' || c == ' ') {
      if (!flush()) return std::nullopt;
    } else {
      token.push_back(c);
    }
  }
  if (!flush() || names.empty() || names.size() > MAX_RECIPIENTS) return std::nullopt;
  return names;
}

std::string MessageDesk::cancelCompose() {
  mode_ = draft_.reply ? readMode() : base_;
  draft_ = Draft{};
  return "\r\nbye\r\n";
}

std::string MessageDesk::composeTo(const std::string& rawLine) {
  const std::string line = trim(rawLine);
  if (lower(line) == "x") return cancelCompose();
  if (mailSide()) {
    const std::optional<std::vector<std::string>> names = parseRecipients(line);
    if (!names) return "\r\nNo such user\r\n";
    draft_.to = *names;
    mode_ = Mode::ComposeSubject;
    // 软件要求回复倒数第 4 个字符是 )
    return "\r\nTo: " + join(*names) + " (" + std::to_string(names->size()) + ")\r";
  }
  mode_ = Mode::ComposeSubject;
  return "\r\nTo: ALL (" + utf8ToGbk(board_) + ")\r";
}

std::string MessageDesk::composeBody(const std::string& rawLine) {
  const std::string text = lower(trim(rawLine));
  if (text == "/s") {
    mode_ = Mode::ComposeAfter;
    return "\r\nSaved\r\n";
  }
  // 回复时软件在发正文之前取消，发来的第一行是 X
  if (draft_.reply && draft_.body.empty() && text == "x") return cancelCompose();
  if (draft_.body.size() < MAX_BODY_LINES) draft_.body.push_back(trimRight(rawLine));
  return std::string();
}

std::string MessageDesk::composeAfter(const std::string& line) {
  const std::string command = lower(line);
  if (command == "r") {
    draft_.receipt = true;
    return "\r\nReceipt on\r\n";
  }
  if (command == "c") {
    mode_ = Mode::ComposeCc;
    return "\r\nCC to\r\n";
  }
  if (command == "a") {
    draft_.uploadAttempted = true;
    draft_.blanksAfterUpload = 0;
    uploadWanted_ = true;
    return "\r\nUpload now\r\n";
  }
  if (command.empty()) {
    // 上载之后软件再发两个回车：第一个只读回复，第二个才是“信息发送完毕”的尾部
    if (draft_.uploadAttempted && ++draft_.blanksAfterUpload < 2) return "\r\nOK\r\n";
    return finish();
  }
  return "\r\n";
}

std::string MessageDesk::composeCc(const std::string& line) {
  if (line.empty()) {
    mode_ = Mode::ComposeAfter;
    return "\r\nCC skipped\r\n";
  }
  const std::optional<std::vector<std::string>> names = parseRecipients(line);
  if (!names) return "\r\nNo such CC user\r\n";
  draft_.cc = *names;
  mode_ = Mode::ComposeAfter;
  // 软件要求回复倒数第 12 个字符是 d
  return "\r\nCC added to cc.\r\n";
}

std::string MessageDesk::finish() {
  while (!draft_.body.empty() && trim(draft_.body.back()).empty()) draft_.body.pop_back();
  std::string body = draft_.quote ? draft_.quoted : std::string();
  for (const std::string& line : draft_.body) body += gbkToUtf8(line) + "\n";
  Message message;
  message.from = user_;
  message.subject = draft_.subject;
  message.body = body;
  message.time = now();
  message.receipt = draft_.receipt;
  std::string error;
  std::string attachmentKey;
  if (!draft_.attachData.empty()) {
    const std::optional<std::string> key = store_.storeAttachment(draft_.attachData, error);
    if (!key) {
      mode_ = base_;
      draft_ = Draft{};
      return "\r\nSend failed\r\n";
    }
    attachmentKey = *key;
    message.attachmentName = draft_.attachName;
    message.attachmentKey = attachmentKey;
  }
  bool ok = false;
  if (base_ == Mode::Mail) {
    std::vector<std::string> recipients = draft_.to;
    for (const std::string& name : draft_.cc) {
      if (std::find(recipients.begin(), recipients.end(), name) == recipients.end()) recipients.push_back(name);
    }
    message.to = join(draft_.to);
    message.cc = join(draft_.cc);
    ok = !recipients.empty() && store_.deliver(message, recipients, error);
  } else {
    message.board = board_;
    message.parent = draft_.parent;
    ok = store_.addPost(message, error).has_value();
  }
  if (!ok) store_.discardAttachment(attachmentKey);
  mode_ = base_;
  draft_ = Draft{};
  return ok ? "\r\nSent\r\n" : "\r\nSend failed\r\n";
}

std::string MessageDesk::forwardTo(const std::string& line) {
  const std::string text = trim(line);
  if (text.empty() || lower(text) == "x") {
    mode_ = Mode::MailRead;
    return "\r\nbye\r\n";
  }
  const std::optional<Message> original = store_.mail(user_, current_);
  const std::optional<std::string> recipient = resolveUser(text);
  // 软件要求没有这个用户时回复倒数第 3 个字符是 :
  if (!original || !recipient) return "\r\nNo such user:";
  Message copy;
  copy.from = user_;
  copy.to = *recipient;
  copy.subject = subjectWith("Fwd: ", original->subject);
  copy.body = "---- Forwarded message from " + original->from + " ----\n" + original->body;
  copy.time = now();
  std::string error;
  if (!store_.deliver(copy, {*recipient}, error)) return "\r\nSend failed:";
  mode_ = Mode::ForwardConfirm;
  return "\r\nForwarded\r\n";
}

std::optional<MessageDesk::Download> MessageDesk::takeDownload() { return std::exchange(download_, std::nullopt); }

bool MessageDesk::takeUploadRequest() { return std::exchange(uploadWanted_, false); }

void MessageDesk::uploadFinished(bool ok, const std::string& name, std::vector<std::uint8_t> data) {
  if (!ok || data.empty()) return;
  draft_.attachName = name;
  draft_.attachData = std::move(data);
}

std::optional<std::string> MessageDesk::onRawByte(char byte) {
  if (raw_ == Raw::Threads) {
    if (byte == 'C' || byte == 'c') return threadPage();
    raw_ = Raw::None;
    return std::nullopt;
  }
  raw_ = Raw::None;
  if (items().empty()) {
    mode_ = base_;
    // 软件看回复倒数第 5 个字符是 u 就回信箱窗口，不再发 X
    return mailSide() ? "\r\nMailbox is empty, back to the menu\r\n" : "\r\nBoard is empty, back to the menu\r\n";
  }
  return std::string("\r\nnext\r\n");
}

std::optional<std::string> MessageDesk::onLine(const std::string& rawLine) {
  switch (mode_) {
    case Mode::ComposeTo: return composeTo(rawLine);
    case Mode::ComposeSubject:
      draft_.subject = gbkToUtf8(trim(rawLine));
      mode_ = Mode::ComposeBody;
      return std::string("\r\nOK\r\n");
    case Mode::ComposeBody: return composeBody(rawLine);
    case Mode::ComposeAfter: return composeAfter(lower(trim(rawLine)));
    case Mode::ComposeCc: return composeCc(trim(rawLine));
    case Mode::ForwardTo: return forwardTo(rawLine);
    case Mode::ForwardConfirm:
      mode_ = Mode::MailRead;
      return std::string("\r\nnext\r\n");
    case Mode::ReplyAsk:
      if (const std::optional<std::string> handled = replyAsk(lower(trim(rawLine)))) return handled;
      break;
    default: break;
  }

  const std::string command = lower(trim(rawLine));
  if (mode_ == Mode::None) {
    if (command == "e") return enterMail();
    if (command == "f") return enterForum();
    return std::nullopt;
  }
  const bool reread = edgeReread_;
  edgeReread_ = false;
  const bool asked = std::exchange(attachAsk_, false);
  const bool reading = mode_ == Mode::MailRead || mode_ == Mode::BoardRead;

  // 附加文件询问的回答：软件在正文视图里按 Y 发 Y，按 N 或 ESC 发 N
  if (asked && reading && (command == "y" || command == "n")) {
    if (command == "n") return std::string("\r\nOK\r\n");
    const std::optional<Message> message = mailSide() ? store_.mail(user_, current_) : store_.post(current_);
    const std::optional<std::vector<std::uint8_t>> data = message ? store_.readAttachment(message->attachmentKey) : std::nullopt;
    if (!data) return std::string("\r\nSorry, the file is gone.\r\n");
    download_ = Download{message->attachmentName, *data};
    return "\r\nSending " + clean(message->attachmentName) + "\r\n";
  }

  if (command == "x") {
    mode_ = reading ? base_ : Mode::None;
    current_ = 0;
    return std::string("\r\nbye\r\n");
  }
  if (command == "w") {
    base_ = mailSide() ? Mode::Mail : Mode::Board;
    return startCompose();
  }
  if (command == "rl" || command == "rf") return open(command == "rl");
  if (reading) {
    if (command == "p") return neighbor(-1);
    if (command == "n") return neighbor(1);
    if (command == "r") return reread ? currentPage() : startReply();
    if (mailSide() && command == "e") return deleteCurrent();
    if (!mailSide() && command == "ae") return deleteCurrent();
    if (mailSide() && command == "c") {
      mode_ = Mode::ForwardTo;
      return std::string("\r\nForward to whom\r\n");
    }
  }
  if (!mailSide()) {
    if (command == "s?") return boardListPage();
    if (command == "flfbf") {
      threadOffset_ = 0;
      return threadPage();
    }
    if (command.size() == 8 && command[0] == 'r' && std::all_of(command.begin() + 1, command.end(), [](char c) { return c >= '0' && c <= '9'; })) {
      const std::optional<Message> post = store_.post(std::stoull(command.substr(1)));
      mode_ = Mode::BoardRead;
      if (!post || post->deleted || post->board != board_) {
        current_ = 0;
        // 软件看页的第 5 个字节是 M 就当作已删除的消息
        return std::string("\r\n\r\nMessage deleted\r\n");
      }
      current_ = post->id;
      return present(*post);
    }
    if (mode_ == Mode::Board) {
      // 选论坛的名字来自列表页的定长字段，可能带着补齐的空格或说明列，取第一个词
      const std::string picked = trim(rawLine);
      const std::string word = picked.substr(0, picked.find_first_of(" \t"));
      if (const std::optional<Board> board = store_.findBoard(word)) {
        board_ = board->name;
        current_ = 0;
        return boardBanner();
      }
    }
  }
  return std::nullopt;
}

}  // namespace ember::exchange
