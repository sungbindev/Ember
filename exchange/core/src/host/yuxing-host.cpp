/*
 * ------------------------------------------------------------------------
 * 名称：yuxing-host.cpp
 * 说明：裕兴中文上网软件的登录主机，见 yuxing-host.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * ------------------------------------------------------------------------
 */

#include "host/yuxing-host.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <sstream>
#include <vector>

#include "host/file-library.hpp"
#include "host/message-desk.hpp"
#include "host/text-codec.hpp"
#include "transfer/zmodem-receiver.hpp"
#include "transfer/zmodem-sender.hpp"
#include "web/web-desk.hpp"

namespace ember::exchange {

namespace {

constexpr const char* DIR_STOCK = "stock";
constexpr const char* DIR_WORLD = "yuxing2";
constexpr std::size_t LINE_COLUMNS = 30;
constexpr std::size_t MAX_PAGE_LINES = 2000;
constexpr std::size_t MAX_LINE = 256;
/** 附件大小上限（软件自己限 470K）。 */
constexpr std::size_t MAX_ATTACHMENT_BYTES = 470000;
/** 传输结束后文字回复的延迟（tick 数，每 tick 20 毫秒）：等软件存盘完进入读回复。
    软件存盘约 1 秒，但机器忙时会拖长；回复早到会被页 7 接收例程当协议数据吃掉（冻结）
    或混进存盘数据（覆盖存盘写坏目录），4 秒留足余量。 */
constexpr unsigned REPLY_DELAY_BLOCKS = 200;
/** 收尾两段回复之间的间隔（每块 20 毫秒）：等机器换回固定页进入读回复，
    连送时最后两字节会落在换页窗口里丢掉。 */
constexpr unsigned TAIL_GAP_BLOCKS = 50;

std::string trim(const std::string& text) {
  std::size_t begin = 0;
  std::size_t end = text.size();
  while (begin < end && (text[begin] == ' ' || text[begin] == '\t')) ++begin;
  while (end > begin && (text[end - 1] == ' ' || text[end - 1] == '\t')) --end;
  return text.substr(begin, end - begin);
}

std::vector<std::string> words(const std::string& text) {
  std::vector<std::string> parts;
  std::istringstream stream(text);
  std::string part;
  while (stream >> part) parts.push_back(part);
  return parts;
}

std::string lower(std::string text) {
  for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return text;
}

/** 路径与 UTF-8 文字互转：Windows 的 path::string() 是系统代码页，不能直接当 UTF-8 用。 */
std::filesystem::path pathOf(const std::string& utf8) { return std::filesystem::path(std::u8string(utf8.begin(), utf8.end())); }

std::string utf8Of(const std::filesystem::path& path) {
  const std::u8string text = path.u8string();
  return std::string(text.begin(), text.end());
}

/** 文件名只能是目录里的一个普通名字。 */
bool plainName(const std::string& name) {
  if (name.empty() || name == "." || name == "..") return false;
  return name.find_first_of("/\\:") == std::string::npos;
}

bool readFile(const std::filesystem::path& path, std::string& text) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) return false;
  text.assign(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
  if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF && static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF) text.erase(0, 3);
  return true;
}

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

/** 目录里找一个文件：先按原名，再补 .TXT，大小写不分。 */
bool findFile(const std::filesystem::path& directory, const std::string& name, std::filesystem::path& found) {
  if (!plainName(name)) return false;
  std::error_code code;
  for (const std::string& wanted : {lower(name), lower(name) + ".txt"}) {
    for (const auto& entry : std::filesystem::directory_iterator(directory, code)) {
      if (!entry.is_regular_file(code)) continue;
      if (lower(utf8Of(entry.path().filename())) == wanted) {
        found = entry.path();
        return true;
      }
    }
  }
  return false;
}

/** 目录里的文本文件，按文件名排序。 */
std::vector<std::filesystem::path> listFiles(const std::filesystem::path& directory) {
  std::vector<std::filesystem::path> files;
  std::error_code code;
  for (const auto& entry : std::filesystem::directory_iterator(directory, code)) {
    if (!entry.is_regular_file(code)) continue;
    const std::string name = utf8Of(entry.path().filename());
    if (name.find(' ') != std::string::npos || utf8ToGbk(name).size() > 18) continue;
    files.push_back(entry.path());
  }
  std::sort(files.begin(), files.end());
  return files;
}

/** 文件列表页：文件名栏 18 列、9 个空格、大小与说明，每行至少 32 字节。 */
std::string listPage(const std::filesystem::path& directory, bool stock) {
  std::string page = std::string("\r\n") + (stock ? "Stock files" : "Yuxing files") + "\r\n" + std::string(40, '=') + "\r\n";
  for (const std::filesystem::path& file : listFiles(directory)) {
    std::string label = utf8Of(file.filename());
    std::string text;
    std::error_code code;
    const std::uintmax_t size = std::filesystem::file_size(file, code);
    std::string description;
    if (stock) {
      if (lower(utf8Of(file.extension())) == ".txt") label = utf8Of(file.stem());
      if (readFile(file, text)) {
        const std::vector<std::string> lines = splitLines(text);
        if (!lines.empty()) description = trim(lines.front());
      }
    }
    std::string line = gbkFit(utf8ToGbk(label), 18) + std::string(9, ' ') + std::to_string(code ? std::uintmax_t{0} : size) + " " + utf8ToGbk(description);
    line.erase(std::remove_if(line.begin(), line.end(), [](char c) { return c == '~' || static_cast<unsigned char>(c) < 0x20; }), line.end());
    if (line.size() < 30) line.append(30 - line.size(), ' ');
    page += line + "\r\n";
  }
  page += "\r\n";
  return page;
}

/** 文字页的内容：每行 30 列加 \r\n，补空行到整屏，第一个字节换成 *，不含 ~。 */
std::string textPage(const std::string& utf8Text, std::size_t screenLines) {
  std::vector<std::string> lines = splitLines(utf8Text);
  if (lines.size() > MAX_PAGE_LINES) lines.resize(MAX_PAGE_LINES);
  while (lines.empty() || lines.size() % screenLines != 0) lines.emplace_back();
  std::string page;
  for (const std::string& line : lines) {
    std::string gbk = utf8ToGbk(line);
    gbk.erase(std::remove_if(gbk.begin(), gbk.end(), [](char c) { return c == '~' || c == '\t' || (static_cast<unsigned char>(c) < 0x20); }), gbk.end());
    page += gbkFit(gbk, LINE_COLUMNS) + "\r\n";
  }
  page[0] = '*';
  return page;
}

/** 一次连通里的会话。 */
class YuxingSession final : public HostSession {
 public:
  YuxingSession(YuxingHostFactory& factory, UserStore& users, MessageStore* messages, const SiteDirectory* site, FetchOptions fetch, unsigned webReplyBlocks, std::filesystem::path data,
                std::function<void(const std::string&)> logger)
      : factory_(factory), users_(users), messages_(messages), site_(site), fetch_(std::move(fetch)), webReplyBlocks_(webReplyBlocks), data_(std::move(data)), logger_(std::move(logger)), files_(data_ / "files") {}

  void connected(HostOutput& output) override {
    output_ = &output;
    log("连通，约 2 秒后送开机文字");
  }

  void received(std::span<const std::uint8_t> bytes, HostOutput& output) override {
    output_ = &output;
    heard_ = true;
    if (transfer_) {
      // 传输中：字节原样交给 ZMODEM，不回显
      sendRaw(transfer_->feed(bytes));
      finishTransferIfDone();
      return;
    }
    if (upload_ && upload_->started()) {
      // 上载中：进入收发程序之后主机不回显任何字节
      sendRaw(upload_->feed(bytes));
      finishUploadIfDone();
      return;
    }
    logBytes(bytes);
    for (const std::uint8_t byte : bytes) onByte(byte);
  }

  void tick(HostOutput& output) override {
    output_ = &output;
    if (replyDelay_ > 0 && --replyDelay_ == 0) {
      // 第一段原样送（接收端存盘后在页 7 吞掉的 29 字节），不带 ~\b
      log("送出回复（" + std::to_string(pendingReply_.size()) + " 字节）：" + printable(pendingReply_));
      send(pendingReply_);
      pendingReply_.clear();
      tailDelay_ = TAIL_GAP_BLOCKS;
    }
    if (tailDelay_ > 0 && --tailDelay_ == 0) {
      // 第二段空回复（~\b）：给换回固定页后的读回复例程
      reply("");
    }
    if (transfer_) {
      sendRaw(transfer_->produce(output.backlog()));
      finishTransferIfDone();
      return;
    }
    if (upload_ && upload_->started()) {
      output_ = &output;
      sendRaw(upload_->tick());
      finishUploadIfDone();
      return;
    }
    if (!pages_.empty()) {
      output_ = &output;
      for (auto it = pages_.begin(); it != pages_.end();) {
        if (it->blocks > 0) {
          --it->blocks;
          ++it;
          continue;
        }
        log("送出网上对话来电（" + std::to_string(it->data.size()) + " 字节）");
        send(it->data);
        it = pages_.erase(it);
      }
    }
    if (web_) {
      if (pendingWeb_) {
        if (--pendingWeb_->blocks == 0) {
          output_ = &output;
          const WebReply page = std::move(pendingWeb_->page);
          pendingWeb_.reset();
          emitWeb(page);
        }
      } else if (const std::optional<WebReply> page = web_->tick()) {
        output_ = &output;
        queueWeb(*page);
      }
    }
    if (heard_) return;
    ++ticks_;
    if (ticks_ != YUXING_BANNER_BLOCKS && ticks_ != YUXING_BANNER_BLOCKS + YUXING_BANNER_REPEAT_BLOCKS && ticks_ != YUXING_BANNER_BLOCKS + 2 * YUXING_BANNER_REPEAT_BLOCKS) return;
    output_ = &output;
    reply("\r\nWelcome to YXNET\r\nlogin:");
    log("已送开机文字");
  }

  void disconnected() override {
    log("连接结束，停在「" + std::string(stateName()) + "」。");
    loggedOut();
    output_ = nullptr;
  }

  void loggedIn(const std::string& user) override {
    factory_.addOnline(this, user);
    online_ = true;
  }

  void loggedOut() override {
    if (!online_) return;
    online_ = false;
    factory_.removeOnline(this);
  }

  bool page(const std::string& gbkPage) override {
    // 只有开着来电（/p on，软件在网上对话窗口里才发）且不在传输中才收。
    // 触发对 `\b 每 5 块（100 毫秒）重发一次共 5 次：软件的轮询每帧只采样一个字节，
    // 单独的触发对会落进帧的空档被漏掉；软件解析时跳过页体开头多余的 `\b 对（$E1EB）。
    // 最后一次触发后等 8 块（160 毫秒）让软件开中断收页，再送页体。
    if (!online_ || !paging_ || transfer_ || upload_) return false;
    if (gbkPage.size() < 2) return false;
    for (unsigned index = 0; index < 5; ++index) pages_.push_back({gbkPage.substr(0, 2), index * 5});
    pages_.push_back({gbkPage.substr(2), 28});
    return true;
  }

 private:
  enum class State { Login, Password, Menu, Account, PasswordForm, TransferAmount, TransferTo, TransferConfirm, Transfer };

  void send(const std::string& text) { output_->send({reinterpret_cast<const std::uint8_t*>(text.data()), text.size()}); }
  /**
   * 带页尾（~~NN）的网页回复延后 webReplyBlocks_ 块再送：软件发完命令或按键后先画状态行再开始收页，
   * 这段空档里到达的字节会被丢掉（页头 ESC[H ESC[2J 丢了就不清屏不归位，文字画到旧屏幕的错误位置上）；
   * 命令行与按键（M 主页确认、回车进链接、空格翻页、g 输地址）触发的整页都走这里。
   * 上下键的局部重画（不带页尾）立即送：它不带清屏，且至少含两个 ESC，丢第一个也能继续。
   * 其他回复与 webReplyBlocks_ 为 0 时马上送；见 YUXING_WEB_REPLY_BLOCKS。
   */
  void queueWeb(const WebReply& page) {
    if (webReplyBlocks_ == 0 || page.text.empty() || page.text.front() != '\x1b' || page.text.find("~~") == std::string::npos) {
      emitWeb(page);
      return;
    }
    pendingWeb_ = PendingWeb{page, webReplyBlocks_};
  }
  /** 因特网的回应：页与“读到冒号”的回复原样送出，带结束标志的按回复送，空的不送。 */
  void emitWeb(const WebReply& page) {
    if (page.framed) {
      reply(page.text);
    } else if (!page.text.empty()) {
      log("送出网页或提示（" + std::to_string(page.text.size()) + " 字节）");
      send(page.text);
    }
  }
  /** 回复以 ~ 加退格结束。 */
  void reply(const std::string& text) {
    log("送出回复（" + std::to_string(text.size() + 2) + " 字节）：" + printable(text) + "~\\b");
    send(text + "~\b");
  }

  /** 记下收到的一块原始字节（十六进制）；每次通话只记前 300 个字节，避免对方挂机后的乱码把日志填满。 */
  void logBytes(std::span<const std::uint8_t> bytes) {
    if (!logger_ || loggedBytes_ >= 300) return;
    static const char digits[] = "0123456789ABCDEF";
    std::string hex;
    for (const std::uint8_t byte : bytes) {
      hex += digits[byte >> 4];
      hex += digits[byte & 15];
      hex += ' ';
    }
    loggedBytes_ += bytes.size();
    log("收到 " + std::to_string(bytes.size()) + " 字节：" + hex);
  }

  [[nodiscard]] bool maskedInput() const { return state_ == State::Password || state_ == State::PasswordForm; }

  void log(const std::string& text) const {
    if (logger_) logger_(text);
  }

  [[nodiscard]] const char* stateName() const {
    switch (state_) {
      case State::Login: return "等用户名";
      case State::Password: return "等口令";
      case State::Menu: return "已登录";
      case State::Account: return "账户页";
      case State::PasswordForm: return "改口令表单";
      case State::TransferAmount: return "传信用点（金额）";
      case State::TransferTo: return "传信用点（对方）";
      case State::TransferConfirm: return "传信用点（确认）";
      case State::Transfer: return "ZMODEM 传输";
    }
    return "";
  }

  /** 记下收到的一行：口令只记长度，其他记文字与前 24 个字节的十六进制。 */
  void logLine(const std::string& rawLine) const {
    if (!logger_) return;
    if (maskedInput()) {
      log("收到一行（" + std::string(stateName()) + "）：口令 " + std::to_string(rawLine.size()) + " 个字符");
      return;
    }
    static const char digits[] = "0123456789ABCDEF";
    std::string hex;
    for (std::size_t index = 0; index < rawLine.size() && index < 24; ++index) {
      const auto byte = static_cast<unsigned char>(rawLine[index]);
      hex += digits[byte >> 4];
      hex += digits[byte & 15];
      hex += ' ';
    }
    log("收到一行（" + std::string(stateName()) + "，" + std::to_string(rawLine.size()) + " 字节）：" + printable(rawLine) + "  [" + hex + (rawLine.size() > 24 ? "...]" : "]"));
  }

  /** 显示用：回车换行写成 \r \n，其他控件字符与非 ASCII 字节显示成 ?。 */
  static std::string printable(const std::string& text) {
    std::string result;
    for (const char c : text) {
      const auto byte = static_cast<unsigned char>(c);
      if (c == '\r') result += "\\r";
      else if (c == '\n') result += "\\n";
      else result += (byte < 0x20 || byte > 0x7E) ? '?' : c;
    }
    return result;
  }

  void onByte(std::uint8_t byte) {
    // 空闲载波相位跳变会让解调器偶发吐出垃圾字节（实测 FF、FD），混进命令行
    // （`L\r` 变 `FF L\r`、`D hello.txt\r` 变 `FD D hello.txt\r`）使主机答 Sorry。
    // FF 在 GBK 与 ASCII 里都不合法，任何位置都丢；命令首字节必为 ASCII
    // （GB2312 只出现在行中的文件名），行首的高字节垃圾也丢。
    // ZMODEM 传输与上载的字节不走这里，不受影响。
    if (byte == 0xFF) return;
    if (line_.empty() && byte >= 0x80 && !(desk_ && desk_->composingBody())) return;
    // 删除之后的 N、线索列表的 C、浏览器的按键都是不带回车的单字节命令
    if (state_ == State::Menu && web_ && web_->rawMode()) {
      // 中止键：软件已停止收上一页，还没送的页丢掉，免得接在中止后的提示后面
      if (byte == 0x03) pendingWeb_.reset();
      const std::optional<WebReply> page = web_->onRawByte(static_cast<char>(byte));
      if (page) {
        queueWeb(*page);
        return;
      }
      if (byte == 0x03) return;
    }
    if (state_ == State::Menu && desk_ && desk_->rawMode()) {
      if (const std::optional<std::string> text = desk_->onRawByte(static_cast<char>(byte))) {
        reply(*text);
        return;
      }
    }
    if (byte == '\r') {
      std::string line = std::move(line_);
      line_.clear();
      onLine(line);
      return;
    }
    if (byte == '\n') return;
    if (byte == 0x08 || byte == 0x7F) {
      if (!line_.empty()) line_.pop_back();
    } else if (line_.size() < MAX_LINE) {
      line_.push_back(static_cast<char>(byte));
    }
    if (state_ == State::Menu && web_ && web_->active() && !web_->echoes(line_)) return;
    if (state_ == State::Menu && desk_ && desk_->active() && !desk_->echoes(line_)) return;
    const std::uint8_t echo = maskedInput() && byte != 0x08 && byte != 0x7F ? '*' : byte;
    output_->send({&echo, 1});
  }

  void onLine(const std::string& rawLine) {
    const std::string line = trim(rawLine);
    logLine(rawLine);
    if (upload_ && !upload_->started()) {
      // 上载开始：软件发 Z 加回车，主机回 ZRINIT，之后的字节都是 ZMODEM
      if (lower(line) == "z") {
        sendRaw(upload_->start());
        return;
      }
      upload_.reset();
    }
    if (state_ == State::Menu || state_ == State::Account) {
      const auto tryDesk = [&]() {
        const std::optional<std::string> handled = desk_->onLine(rawLine);
        if (!handled) return false;
        state_ = State::Menu;
        if (desk_->takeUploadRequest()) {
          upload_ = std::make_unique<ZmodemReceiver>(MAX_ATTACHMENT_BYTES);
          log("等待软件上载附件");
        }
        if (std::optional<MessageDesk::Download> download = desk_->takeDownload()) {
          log("发送附件 " + printable(download->name) + "，" + std::to_string(download->data.size()) + " 字节");
          beginTransfer(ZmodemSender(download->name, std::move(download->data)), *handled);
          return true;
        }
        // 空字符串是“已处理、不回复”（写信的正文行）
        if (!handled->empty()) reply(*handled);
        return true;
      };
      const auto tryWeb = [&]() {
        const std::optional<WebReply> page = web_->onLine(rawLine);
        if (!page) return false;
        state_ = State::Menu;
        queueWeb(*page);
        return true;
      };
      // 已经在信箱或论坛里时 N、P 等是它们的命令，不能被因特网的 N 抢走
      if (desk_ && desk_->active() && tryDesk()) return;
      if (web_ && tryWeb()) return;
      if (desk_ && tryDesk()) return;
    }
    switch (state_) {
      case State::Login:
        if (users_.find(line)) {
          log("收到用户名「" + printable(line) + "」");
          user_ = line;
          state_ = State::Password;
          reply("\r\nPassword:");
        } else {
          log("登录失败：没有用户「" + printable(line) + "」");
          reply("\r\nNo such user!");
        }
        return;
      case State::Password:
        if (users_.authenticate(user_, line)) {
          log("用户 " + user_ + " 登录");
          loggedIn(user_);
          state_ = State::Menu;
          if (messages_) desk_ = std::make_unique<MessageDesk>(*messages_, users_, user_);
          web_ = std::make_unique<WebDesk>(site_, fetch_, [this](const std::string& text) { log(text); });
          reply("\r\nLast login: today\r\nPress RETURN to continue (default):");
        } else {
          log("登录失败：用户 " + user_ + " 的口令不对");
          reply("\r\nLogin incorrect");
          output_->hangUp();
        }
        return;
      case State::Menu:
        onMenu(line);
        return;
      case State::Account:
        if (line == "Y" || line == "y") {
          state_ = State::PasswordForm;
          newPassword_.clear();
          send("\r\n");
        } else {
          onMenu(line);
        }
        return;
      case State::PasswordForm:
        // 表单：空行若干，第一个非空行是新口令，之后的 S 保存
        if (!newPassword_.empty() && (line == "S" || line == "s")) {
          applyPassword();
          return;
        }
        if (!line.empty() && newPassword_.empty()) newPassword_ = line;
        send("\r\n");
        return;
      case State::TransferAmount:
        onTransferAmount(line);
        return;
      case State::TransferTo:
        onTransferTo(line);
        return;
      case State::TransferConfirm:
        onTransferConfirm(line);
        return;
      case State::Transfer:
        return;
    }
  }

  void onMenu(const std::string& line) {
    state_ = State::Menu;
    const std::vector<std::string> parts = words(line);
    if (parts.empty()) {
      reply("\r\n");
      return;
    }
    const std::string command = lower(parts[0]);
    if (line == "/p off") {
      paging_ = false;
      reply("\r\nPaging off\r\n");
    } else if (line == "/p on") {
      paging_ = true;
      reply("\r\n");
    } else if (command == "/p" && parts.size() >= 2) {
      // 网上对话的呼叫：/P 用户名 消息。只回显不回复（软件发完不读回复），来电推给对方的线
      const std::size_t nameStart = line.find(' ') + 1;
      const std::size_t nameEnd = line.find(' ', nameStart);
      const std::string target = line.substr(nameStart, nameEnd == std::string::npos ? std::string::npos : nameEnd - nameStart);
      const std::string message = nameEnd == std::string::npos ? std::string() : line.substr(nameEnd + 1);
      if (factory_.pageUser(user_, target, message)) log("呼叫 " + target + "（消息 " + std::to_string(message.size()) + " 字节）");
      else log("呼叫失败：" + target + " 不在线或不收来电");
    } else if (line == "/#") {
      // 在线用户页：标题行加 CR LF，每行 4 位通道号加 4 个空格，用户名从偏移 8 起 18 字节（软件从偏移 8 取，实测偏移 6 会缺前 2 个字符），空行结束
      std::string page = "\r\nOnline users\r\n";
      unsigned channel = 0;
      for (const std::string& name : factory_.onlineUsers()) {
        char number[8];
        std::snprintf(number, sizeof number, "%04u", ++channel);
        page += std::string(number) + "    " + gbkFit(utf8ToGbk(name), 18) + "\r\n";
      }
      reply(page + "\r\n");
    } else if (command == "a" && parts.size() == 1) {
      const auto info = users_.find(user_);
      state_ = State::Account;
      reply("\r\nUser:  " + user_ + "\r\nCredit:  " + std::to_string(info ? info->credits : 0) + "\r\n");
    } else if (command == "x" && parts.size() == 1) {
      library_ = false;
      reply("\r\nbye");
    } else if (command == "t" && parts.size() == 1) {
      state_ = State::TransferAmount;
      reply("\r\nTransfer credits\r\n");
    } else if (command == "ls" && parts.size() == 2) {
      const std::string name = lower(parts[1]);
      if (name == DIR_STOCK || name == DIR_WORLD) {
        directory_ = name;
        reply(std::string("\r\n") + (name == DIR_STOCK ? "Stock files" : "Yuxing files") + "\r\n");
      } else {
        reply("\r\nSorry, no such directory.\r\n");
      }
    } else if (command == "llcl" && parts.size() == 1) {
      if (directory_.empty()) reply("\r\nSorry, no directory selected.\r\n");
      else reply(listPage(data_ / directory_, directory_ == DIR_STOCK));
    } else if (command == "ld" && parts.size() == 3 && lower(parts[2]) == "a") {
      sendTextFile(gbkToUtf8(parts[1]));
    } else if (command == "ld" && parts.size() == 2) {
      downloadWorldFile(gbkToUtf8(parts[1]));
    } else if (command == "l" && parts.size() == 1) {
      enterLibrary();
    } else if (library_ && command == "lcl" && parts.size() == 1) {
      reply(files_.filePage(libraryName_));
    } else if (library_ && command == "s?" && parts.size() == 1) {
      reply(files_.libraryPage());
    } else if (library_ && command == "d" && parts.size() == 2) {
      downloadLibraryFile(parts[1]);
    } else if (library_ && parts.size() == 1 && files_.findLibrary(gbkToUtf8(parts[0]))) {
      libraryName_ = *files_.findLibrary(gbkToUtf8(parts[0]));
      reply("\r\nSwitched to the " + utf8ToGbk(libraryName_) + " library, files below\r\n");
    } else {
      reply("\r\nSorry, this service is not available.\r\n");
    }
  }

  void enterLibrary() {
    library_ = true;
    const std::vector<std::string> libraries = files_.libraries();
    if (!files_.findLibrary(libraryName_)) libraryName_ = libraries.empty() ? std::string() : libraries.front();
    // 软件读到“he ”（如 the ）之后的词当库名，没有就一直等，所以没有库也要写一个
    reply("\r\nWelcome to the " + (libraryName_.empty() ? std::string("none") : utf8ToGbk(libraryName_)) + " file library service\r\n");
  }

  /** 开始 ZMODEM 传输：先回一条以 ~ 加退格结束的文字（软件读完它就进入接收器），接收器先发 Z 再发 \r，发送方走完前导后等 ZRINIT。 */
  void beginTransfer(ZmodemSender sender, const std::string& announcement) {
    line_.clear();
    transfer_ = std::make_unique<ZmodemSender>(std::move(sender));
    state_ = State::Transfer;
    transferBytes_ = 0;
    reply(announcement);
    log("开始 ZMODEM 传输");
  }

  void downloadWorldFile(const std::string& name) {
    std::filesystem::path path;
    std::string text;
    if (directory_.empty() || !findFile(data_ / directory_, name, path) || !readFile(path, text)) {
      log("下载失败：没有文件「" + printable(name) + "」");
      beginTransfer(ZmodemSender::aborting(), "\r\nSorry, no such file.\r\n");
      return;
    }
    const std::string gbk = utf8ToGbk(text);
    const std::string fileName = utf8ToGbk(utf8Of(path.filename()));
    log("下载 " + printable(fileName) + "，" + std::to_string(gbk.size()) + " 字节");
    beginTransfer(ZmodemSender(fileName, std::vector<std::uint8_t>(gbk.begin(), gbk.end())), "\r\nSending " + fileName + "\r\n");
  }

  void downloadLibraryFile(const std::string& gbkName) {
    std::string realName;
    auto data = files_.readFile(libraryName_, gbkName, realName);
    if (!data) {
      log("下载失败：库 " + libraryName_ + " 里没有文件「" + printable(gbkName) + "」");
      beginTransfer(ZmodemSender::aborting(), "\r\nSorry, no such file.\r\n");
      return;
    }
    log("下载 " + printable(realName) + "（库 " + libraryName_ + "），" + std::to_string(data->size()) + " 字节");
    beginTransfer(ZmodemSender(realName, std::move(*data)), "\r\nSending " + realName + "\r\n");
  }

  /** 上载结束（收到 OO 或放弃）：把文件交给信箱，再送软件要读的文字回复。 */
  void finishUploadIfDone() {
    if (!upload_ || !upload_->finished()) return;
    const bool ok = upload_->succeeded();
    if (desk_) desk_->uploadFinished(ok, upload_->name(), upload_->data());
    log(ok ? "上载完成 " + printable(upload_->name()) + "，" + std::to_string(upload_->data().size()) + " 字节" : std::string("上载失败或被中止"));
    upload_.reset();
    reply(ok ? "\r\nFile ok\r\n" : "\r\nUpload failed\r\n");
  }

  /** 传输结束就回到菜单；成功回复延迟送（软件收完 OO 还要存盘约 1 秒，忙时更久）。
      接收端存盘后在页 7 固定吞掉 29 个字节（zmodem.s `$D00A`，`cpy #$1D`，不查内容），
      之后才换回固定页用 host_read_reply 读状态回复；所以成功回复要恰好
      29 字节正文加 `~\b`：前 29 字节被吞，剩下的 `~\b` 是读到的空回复，状态按返回码显示。
      回复短于 29 字节会让接收端永远等差额（实测 23 字节时差 6，存盘正常但界面冻结）。 */
  void finishTransferIfDone() {
    if (!transfer_ || !transfer_->finished()) return;
    const bool ok = transfer_->succeeded();
    transfer_.reset();
    state_ = State::Menu;
    log(ok ? "ZMODEM 传输完成" : "ZMODEM 传输失败或被中止");
    if (ok) {
      pendingReply_ = "\r\nTransfer complete\r\n" + std::string(8, ' ');
      replyDelay_ = REPLY_DELAY_BLOCKS;
    } else {
      /* 失败时接收器立即退出，没有存盘与吞字节窗口，回复马上送。 */
      reply("\r\nTransfer failed\r\n");
    }
  }

  void sendRaw(const std::vector<std::uint8_t>& bytes) {
    if (bytes.empty()) return;
    transferBytes_ += bytes.size();
    output_->send(bytes);
  }

  void sendTextFile(const std::string& name) {
    std::filesystem::path path;
    std::string text;
    if (directory_.empty() || !findFile(data_ / directory_, name, path) || !readFile(path, text)) {
      reply("\r\nSorry, no such file.\r\n");
      return;
    }
    send("\r\n" + textPage(text, directory_ == DIR_STOCK ? 10 : 12) + "~\b");
  }

  void applyPassword() {
    const std::string password = newPassword_;
    newPassword_.clear();
    std::string error;
    const bool changed = password.size() >= 3 && password.size() <= 9 && users_.setPassword(user_, password, error);
    state_ = State::Menu;
    reply(changed ? "\r\nPassword changed" : "\r\nPassword not changed");
  }

  void onTransferAmount(const std::string& line) {
    if (line == "X" || line == "x") {
      state_ = State::Menu;
      reply("\r\nbye");
      return;
    }
    std::int64_t amount = 0;
    const auto [end, code] = std::from_chars(line.data(), line.data() + line.size(), amount);
    const auto info = users_.find(user_);
    if (line.empty() || code != std::errc() || end != line.data() + line.size() || amount <= 0 || !info || amount > info->credits) {
      reply("\r\nInvalid amount");
      return;
    }
    amount_ = amount;
    state_ = State::TransferTo;
    reply("\r\nRecipient:");
  }

  void onTransferTo(const std::string& line) {
    if (line == "X" || line == "x") {
      state_ = State::Menu;
      reply("\r\nbye");
      return;
    }
    if (line == user_ || !users_.find(line)) {
      reply("\r\nNo such user");
      return;
    }
    recipient_ = line;
    state_ = State::TransferConfirm;
    std::string shown = recipient_.substr(0, 7);
    shown.resize(7, ' ');
    reply("\r\nTO " + shown + ":");
  }

  void onTransferConfirm(const std::string& line) {
    if (line == "X" || line == "x") {
      state_ = State::Menu;
      reply("\r\nbye");
      return;
    }
    if (line == "Y" || line == "y") {
      std::string error;
      state_ = State::Menu;
      if (users_.transfer(user_, recipient_, amount_, error)) reply("\r\nCOMPLETED:" + std::to_string(amount_) + " credits\r\n");
      else reply("\r\nCANCELLED\r\n");
    } else if (line == "N" || line == "n") {
      state_ = State::Menu;
      reply("\r\nCANCELLED\r\n");
    } else {
      reply("\r\n");
    }
  }

  YuxingHostFactory& factory_;
  UserStore& users_;
  MessageStore* messages_;
  const SiteDirectory* site_;
  FetchOptions fetch_;
  bool online_{false};
  /** 来电开关（/p on、/p off）：软件只在网上对话窗口里开着，也只有那个窗口轮询来电。 */
  bool paging_{true};
  /** 别的用户推来的来电页分段：blocks 是还要等的块数，0 时下一次 tick 送出。 */
  struct PendingPage {
    std::string data;
    unsigned blocks;
  };
  std::vector<PendingPage> pages_;
  unsigned webReplyBlocks_;
  /** 一行网页命令的回复：等软件开始收页再送，blocks 是还要等的块数。 */
  struct PendingWeb {
    WebReply page;
    unsigned blocks;
  };
  std::optional<PendingWeb> pendingWeb_;
  std::unique_ptr<MessageDesk> desk_;
  std::unique_ptr<WebDesk> web_;
  std::filesystem::path data_;
  std::function<void(const std::string&)> logger_;
  HostOutput* output_{nullptr};
  State state_{State::Login};
  std::string line_;
  std::string user_;
  unsigned ticks_{0};
  FileLibrary files_;
  bool library_{false};
  std::string libraryName_;
  std::unique_ptr<ZmodemSender> transfer_;
  std::unique_ptr<ZmodemReceiver> upload_;
  std::size_t transferBytes_{0};
  /** 传输结束后延迟送的文字回复（不含 ~\b）。 */
  std::string pendingReply_;
  unsigned replyDelay_{0};
  unsigned tailDelay_{0};
  std::size_t loggedBytes_{0};
  bool heard_{false};
  std::string directory_;
  std::string newPassword_;
  std::string recipient_;
  std::int64_t amount_{0};
};

void writeSample(const std::filesystem::path& file, const std::string& text) {
  std::ofstream stream(file, std::ios::binary | std::ios::trunc);
  stream.write(text.data(), static_cast<std::streamsize>(text.size()));
}

}  // namespace

YuxingHostFactory::YuxingHostFactory(UserStore& users, std::filesystem::path dataDirectory)
    : users_(users), data_(std::move(dataDirectory)), site_(data_ / "site"), messages_(std::make_unique<MessageStore>(data_ / "messages.json")) {
  if (!messages_->load(messagesError_)) messages_.reset();
}

YuxingHostFactory::~YuxingHostFactory() = default;

std::unique_ptr<HostSession> YuxingHostFactory::open(const std::string& /*service*/) {
  if (!messagesError_.empty() && logger_) logger_("信箱与论坛暂停：" + messagesError_);
  return std::make_unique<YuxingSession>(*this, users_, messages_.get(), &site_, fetch_, webReplyBlocks_, data_, logger_);
}

std::vector<std::string> YuxingHostFactory::onlineUsers() const {
  std::lock_guard lock(onlineMutex_);
  std::vector<std::string> names;
  names.reserve(online_.size());
  for (const OnlineEntry& entry : online_) names.push_back(entry.name);
  return names;
}

void YuxingHostFactory::addOnline(HostSession* session, const std::string& user) {
  std::lock_guard lock(onlineMutex_);
  online_.push_back({session, user, session});
}

void YuxingHostFactory::removeOnline(const void* session) {
  std::lock_guard lock(onlineMutex_);
  const auto found = std::find_if(online_.begin(), online_.end(), [session](const OnlineEntry& entry) { return entry.token == session; });
  if (found != online_.end()) online_.erase(found);
}

bool YuxingHostFactory::pageUser(const std::string& from, const std::string& target, const std::string& gbkMessage) {
  // 来电页：开头的 `\b 触发软件的来电画面，页里先是发信人名（到空格），再一个 `\b 分隔，
  // 消息体到 \r\n\r 结束，整页以 ~\b 结束（machines/yuxing/README.md 第 4.8.3 节）
  std::string name = gbkFit(utf8ToGbk(from), 18);
  while (!name.empty() && name.back() == ' ') name.pop_back();
  const std::string page = "`\b" + name + " `\b" + gbkMessage + "\r\n\r~\b";
  std::lock_guard lock(onlineMutex_);
  const auto found = std::find_if(online_.begin(), online_.end(), [&target](const OnlineEntry& entry) { return entry.name == target; });
  if (found == online_.end()) return false;
  return found->session->page(page);
}

void YuxingHostFactory::createSamples(const std::filesystem::path& dataDirectory) {
  FileLibrary::createSamples(dataDirectory);
  SiteDirectory::createSamples(dataDirectory);
  std::error_code code;
  const std::filesystem::path world = dataDirectory / DIR_WORLD;
  if (!std::filesystem::exists(world, code)) {
    std::filesystem::create_directories(world, code);
    writeSample(world / pathOf("公告栏.TXT"), " 学习机电话局公告栏\n\n 欢迎使用学习机仿真模拟器的\n 电话局。把你的文字放进\n 数据目录的 yuxing2 文件夹，\n 软件就能在公告栏读到。\n");
    writeSample(world / pathOf("电脑课堂.TXT"), " 电脑课堂\n\n 第一课：认识键盘\n 第二课：开机与关机\n 第三课：汉字输入\n 第四课：上网与邮件\n");
    writeSample(world / pathOf("图书馆.TXT"), " 图书馆\n\n 这里是一些演示书目：\n 计算机入门\n 汉字输入教程\n 网络使用指南\n");
    writeSample(world / pathOf("软件超市.TXT"), " 软件超市\n\n 演示软件清单：\n 文字处理\n 表格计算\n 画图工具\n 到文件库下载演示文件。\n");
  }
  const std::filesystem::path stock = dataDirectory / DIR_STOCK;
  if (!std::filesystem::exists(stock, code)) {
    std::filesystem::create_directories(stock, code);
    writeSample(stock / "600000.TXT", "              600000    浦发银行\n 现价  10.50    涨跌  +0.10\n 开盘  10.40    最高  10.60\n 最低  10.35    成交  12345\n");
    writeSample(stock / "000001.TXT", "              000001    平安银行\n 现价  12.80    涨跌  -0.05\n 开盘  12.85    最高  12.90\n 最低  12.70    成交  23456\n");
    writeSample(stock / "600036.TXT", "              600036    招商银行\n 现价  35.20    涨跌  +0.30\n 开盘  35.00    最高  35.50\n 最低  34.80    成交  34567\n");
    writeSample(stock / "601398.TXT", "              601398    工商银行\n 现价  5.60     涨跌  +0.02\n 开盘  5.58     最高  5.65\n 最低  5.55     成交  45678\n");
  }
}

bool prepareYuxingData(UserStore& users, const std::filesystem::path& dataDirectory, std::string& note, std::string& error) {
  if (!users.load(error)) return false;
  if (users.count() == 0) {
    if (!users.add("8001", "8010", 1000, error)) return false;
    note = "用户表是空的，已建默认用户 8001（口令 8010），请尽快改口令";
  }
  YuxingHostFactory::createSamples(dataDirectory);
  return true;
}

}  // namespace ember::exchange
