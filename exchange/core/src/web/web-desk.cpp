/*
 * ------------------------------------------------------------------------
 * 名称：web-desk.cpp
 * 说明：因特网会话的实现，见 web-desk.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * ------------------------------------------------------------------------
 */

#include "web/web-desk.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <system_error>
#include <thread>

#include "host/text-codec.hpp"

namespace ember::exchange {

namespace {

/** 软件的虚拟屏幕：21 行 90 列，每条虚拟行固定占 3 条 30 列的显示行，一屏显示 3 条虚拟行（共 7 屏）。
 *  文字按 30 列排版，每 3 条文字行用光标定位打进同一条虚拟行的三段，显示上就是一行接一行不留空。 */
constexpr std::size_t SCREEN_ROWS = 21;
constexpr std::size_t SCREEN_COLUMNS = 30;
constexpr std::size_t LINES_PER_ROW = 3;
constexpr std::size_t VISIBLE_LINES = 9;
constexpr std::size_t PAGE_LINES = SCREEN_ROWS * LINES_PER_ROW;
constexpr std::size_t SCROLL_STEP = VISIBLE_LINES;
constexpr std::size_t PAGE_LIMIT = 4000;
constexpr std::size_t MAX_HISTORY = 30;
const char* const ESC = "\x1b";

std::string lower(std::string text) {
  for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return text;
}

std::string trim(const std::string& text) {
  std::size_t begin = 0;
  std::size_t end = text.size();
  while (begin < end && (text[begin] == ' ' || text[begin] == '\t')) ++begin;
  while (end > begin && (text[end - 1] == ' ' || text[end - 1] == '\t' || text[end - 1] == '\r')) --end;
  return text.substr(begin, end - begin);
}

/** UTF-8 转成能放进页里的 GBK：去掉控制字符，~ 换成 -（~~ 是页尾标志）。 */
std::string pageText(const std::string& utf8) {
  std::string gbk = utf8ToGbk(utf8);
  std::string result;
  for (const char c : gbk) {
    const auto byte = static_cast<unsigned char>(c);
    if (byte < 0x20 || byte == 0x7F) continue;
    result.push_back(c == '~' ? '-' : c);
  }
  return result;
}

std::string position(std::size_t row, std::size_t column) { return std::string(ESC) + "[" + std::to_string(row) + ";" + std::to_string(column) + "H"; }

/** 第 line 条文字行（相对页首，从 0 起）第 column 列的光标定位：每 3 条文字行共用一条虚拟行。 */
std::string linePosition(std::size_t line, std::size_t column) { return position(line / LINES_PER_ROW + 1, (line % LINES_PER_ROW) * SCREEN_COLUMNS + column + 1); }

/** 从 top 行起的一屏里第一个链接；没有返回 -1。 */
int firstLinkOnScreen(const TextDocument& document, std::size_t top) {
  for (std::size_t index = 0; index < document.links.size(); ++index) {
    if (document.links[index].line >= top && document.links[index].line < top + VISIBLE_LINES) return static_cast<int>(index);
  }
  return -1;
}

}  // namespace

struct WebDesk::Pending {
  std::atomic<bool> done{false};
  FetchResult result;
  Url requested;
  bool push{false};
};

WebDesk::WebDesk(const SiteDirectory* site, FetchOptions options, Logger logger, Fetcher fetcher)
    : site_(site), options_(std::move(options)), logger_(std::move(logger)), fetcher_(fetcher ? std::move(fetcher) : Fetcher([](const Url& url, const FetchOptions& fetchOptions) { return fetchUrl(url, fetchOptions); })) {}

WebDesk::~WebDesk() = default;

bool WebDesk::echoes(const std::string&) const { return mode_ != Mode::Password; }

WebReply WebDesk::prompt(const std::string& text) {
  sub_ = Sub::Url;
  return {std::string(ESC) + "[H" + ESC + "[2J" + ESC + "[0m" + text + position(22, 1) + "~~00", false};
}

int WebDesk::firstVisibleLink() const {
  if (!current_.document) return -1;
  return firstLinkOnScreen(*current_.document, current_.top);
}

WebReply WebDesk::fullPage() const {
  const TextDocument& doc = *current_.document;
  std::vector<std::string> rows;
  std::string cursor = position(22, 1);
  for (std::size_t row = 0; row < PAGE_LINES; ++row) {
    std::string text;
    std::size_t column = 0;
    const std::size_t index = current_.top + row;
    if (index < doc.lines.size()) {
      for (const TextSpan& span : doc.lines[index].spans) {
        const std::string gbk = pageText(span.text);
        if (span.link >= 0 && span.link == current_.selected) {
          text += std::string(ESC) + "[7m" + gbk + ESC + "[0m";
          if (cursor == position(22, 1)) cursor = linePosition(row, column);
        } else {
          text += gbk;
        }
        column += gbkColumns(gbk);
      }
    }
    rows.push_back(std::move(text));
  }
  while (!rows.empty() && rows.back().empty()) rows.pop_back();
  const std::string tail = cursor + (doc.lines.size() > VISIBLE_LINES ? "~~02" : "~~01");
  for (;;) {
    // 清屏后先 ESC[0m 把文字属性复位成正常：软件的 ESC[2J 不复位属性，正文在第一个链接的 ESC[0m 之前
    // 会沿用上一页或状态行留下的属性，被画成反显白块；
    // 每条文字行用光标定位放进虚拟行的对应段，不用 \r\n（换行会让每条短行占满 3 条显示行，行与行之间留空）
    std::string page = std::string(ESC) + "[H" + ESC + "[2J" + ESC + "[0m";
    for (std::size_t index = 0; index < rows.size(); ++index) {
      if (!rows[index].empty()) page += linePosition(index, 0) + rows[index];
    }
    page += tail;
    if (page.size() <= PAGE_LIMIT || rows.empty()) return {page, false};
    rows.pop_back();
  }
}

std::string WebDesk::linkSegments(int link, bool highlight) const {
  const TextDocument& doc = *current_.document;
  std::string out;
  for (std::size_t row = 0; row < VISIBLE_LINES && current_.top + row < doc.lines.size(); ++row) {
    std::size_t column = 0;
    for (const TextSpan& span : doc.lines[current_.top + row].spans) {
      const std::string gbk = pageText(span.text);
      if (span.link == link) out += linePosition(row, column) + ESC + (highlight ? "[7m" : "[0m") + gbk + (highlight ? std::string(ESC) + "[0m" : std::string());
      column += gbkColumns(gbk);
    }
  }
  return out;
}

std::string WebDesk::updateFor(int oldLink, int newLink) const {
  std::string out;
  if (oldLink >= 0 && oldLink != newLink) out += linkSegments(oldLink, false);
  if (newLink >= 0) out += linkSegments(newLink, true);
  // 光标放在新链接的开头；没有可画的内容时也要送两个 ESC，软件读到第二个 ESC 才往下走
  const TextDocument& doc = *current_.document;
  std::string cursor = position(22, 1);
  for (std::size_t row = 0; newLink >= 0 && row < VISIBLE_LINES && current_.top + row < doc.lines.size(); ++row) {
    std::size_t column = 0;
    bool found = false;
    for (const TextSpan& span : doc.lines[current_.top + row].spans) {
      if (span.link == newLink) {
        cursor = linePosition(row, column);
        found = true;
        break;
      }
      column += gbkColumns(pageText(span.text));
    }
    if (found) break;
  }
  return out + cursor + (std::count(out.begin(), out.end(), '\x1b') < 1 ? position(22, 1) : std::string());
}

WebReply WebDesk::move(int direction) {
  const TextDocument& doc = *current_.document;
  const int count = static_cast<int>(doc.links.size());
  if (count == 0) return {std::string(ESC) + "[22;1H" + ESC + "[22;1H", false};
  const int old = current_.selected;
  int wanted = old;
  if (old < 0) {
    wanted = firstVisibleLink() >= 0 ? firstVisibleLink() : 0;
  } else if (old + direction >= 0 && old + direction < count) {
    wanted = old + direction;
  }
  const std::size_t line = doc.links[static_cast<std::size_t>(wanted)].line;
  if (line >= current_.top && line < current_.top + VISIBLE_LINES) {
    current_.selected = wanted;
    return {updateFor(old, wanted), false};
  }
  current_.selected = wanted;
  current_.top = line >= 2 ? line - 2 : 0;
  return fullPage();
}

WebReply WebDesk::scroll(int direction) {
  const std::size_t total = current_.document->lines.size();
  if (direction > 0) {
    if (current_.top + VISIBLE_LINES < total) current_.top += SCROLL_STEP;
  } else {
    current_.top = current_.top >= SCROLL_STEP ? current_.top - SCROLL_STEP : 0;
  }
  const int visible = firstVisibleLink();
  if (visible >= 0) current_.selected = visible;
  return fullPage();
}

WebReply WebDesk::follow() {
  const TextDocument& doc = *current_.document;
  if (current_.selected < 0 || current_.selected >= static_cast<int>(doc.links.size())) return fullPage();
  const std::optional<Url> target = parseUrl(doc.links[static_cast<std::size_t>(current_.selected)].href);
  if (!target) return fullPage();
  return navigate(*target, true);
}

WebReply WebDesk::back() {
  if (history_.empty()) return fullPage();
  current_ = std::move(history_.back());
  history_.pop_back();
  return fullPage();
}

WebReply WebDesk::show(Page page, bool push) {
  if (push && current_.document) {
    history_.push_back(std::move(current_));
    if (history_.size() > MAX_HISTORY) history_.erase(history_.begin());
  }
  current_ = std::move(page);
  sub_ = Sub::Keys;
  return fullPage();
}

WebReply WebDesk::showFetched(const FetchResult& result, const Url& requested, bool push) {
  Page page;
  page.url = result.url.host.empty() ? requested : result.url;
  auto document = std::make_shared<TextDocument>();
  const std::string type = lower(result.contentType);
  const auto errorPage = [&](const std::string& message) {
    TextDocument doc = renderPlain("Alert!\n\n" + message + "\n\n" + page.url.text() + "\n\nPress 4 to go back, or ESC to enter another address.", SCREEN_COLUMNS);
    return doc;
  };
  if (result.status == 0 || (!result.ok && result.body.empty())) {
    *document = errorPage(result.error.empty() ? "无法打开这个网址" : result.error);
    log("浏览失败 " + page.url.text() + "：" + result.error);
  } else if (type.find("html") != std::string::npos || (type.empty() && result.body.find('<') != std::string::npos)) {
    *document = renderHtml(pageToUtf8(result.body, result.contentType), page.url, SCREEN_COLUMNS);
  } else if (type.empty() || type.rfind("text/", 0) == 0) {
    *document = renderPlain(pageToUtf8(result.body, result.contentType), SCREEN_COLUMNS);
  } else {
    *document = errorPage("不支持的内容类型：" + result.contentType);
  }
  if (result.truncated && document->lines.size() < 5000) document->lines.push_back(TextLine{{{"[页面太长，已截断]", -1}}});
  if (document->lines.empty()) document->lines.push_back(TextLine{{{"(空页面)", -1}}});
  page.document = std::move(document);
  page.top = 0;
  page.selected = firstLinkOnScreen(*page.document, 0);
  return show(std::move(page), push);
}

WebReply WebDesk::navigate(const Url& target, bool push) {
  log("浏览 " + target.text());
  if (site_ != nullptr && site_->hasHost(target.host)) {
    const SiteResponse response = site_->get(target.host, target.target);
    FetchResult result;
    result.url = target;
    result.status = response.status;
    result.ok = response.status == 200;
    result.contentType = response.contentType;
    result.body.assign(response.body.begin(), response.body.end());
    if (!result.ok) result.error = "站点里没有这个文件（" + std::to_string(response.status) + "）";
    return showFetched(result, target, push);
  }
  auto pending = std::make_shared<Pending>();
  pending->requested = target;
  pending->push = push;
  pending_ = pending;
  sub_ = Sub::Fetching;
  try {
    std::thread([pending, fetcher = fetcher_, options = options_, target]() {
      pending->result = fetcher(target, options);
      pending->done.store(true, std::memory_order_release);
    }).detach();
  } catch (const std::system_error&) {
    pending_.reset();
    FetchResult failed;
    failed.url = target;
    failed.error = "无法启动取网页的线程";
    return showFetched(failed, target, push);
  }
  return {};
}

std::optional<WebReply> WebDesk::tick() {
  if (!pending_ || !pending_->done.load(std::memory_order_acquire)) return std::nullopt;
  const std::shared_ptr<Pending> done = std::move(pending_);
  pending_.reset();
  return showFetched(done->result, done->requested, done->push);
}

std::optional<WebReply> WebDesk::onRawByte(char byte) {
  switch (sub_) {
    case Sub::Fetching:
      if (byte == 0x03) {
        pending_.reset();
        return prompt("\r\nURL to open (type EXIT to quit):");
      }
      return WebReply{};
    case Sub::Confirm:
      if (byte == 'y' || byte == 'Y') {
        sub_ = Sub::Keys;
        return navigate(home_, true);
      }
      if (byte == 'n' || byte == 'N') sub_ = Sub::Keys;
      return WebReply{};
    case Sub::Url: return std::nullopt;
    case Sub::Keys: break;
  }
  switch (byte) {
    case '8': return move(-1);
    case '2': return move(1);
    case '6': return follow();
    case ' ': return scroll(1);
    case 'b': return scroll(-1);
    case '4': return back();
    case 'g': return prompt("\r\nURL to open:");
    case 'm':
      sub_ = Sub::Confirm;
      return WebReply{std::string(ESC) + "[H" + ESC + "[2J\r\nReturn to the home page? (y/n)" + position(22, 1) + "~~00", false};
    case 0x03: return prompt("\r\nURL to open (type EXIT to quit):");
    default: return WebReply{};
  }
}

std::optional<WebReply> WebDesk::onLine(const std::string& rawLine) {
  const std::string line = trim(rawLine);
  const std::string command = lower(line);
  switch (mode_) {
    case Mode::None:
      if (command != "n") return std::nullopt;
      mode_ = Mode::Gateway;
      return WebReply{"\r\nInternet gateway ready.\r\nType T host to connect.\r\n", true};
    case Mode::Gateway:
      if (command.rfind("t ", 0) == 0) {
        mode_ = Mode::Login;
        return WebReply{"\r\nlogin:", false};
      }
      if (command == "x" || command == "exit") {
        mode_ = Mode::None;
        return WebReply{"\r\nbye\r\n", true};
      }
      return WebReply{"\r\nSorry\r\n", true};
    case Mode::Login:
      mode_ = Mode::Password;
      return WebReply{"\r\nPassword:", false};
    case Mode::Password:
      mode_ = Mode::Shell;
      return WebReply{"\r\nWelcome to the Internet gateway\r\nyuxing:", false};
    case Mode::Shell: {
      if (command == "x" || command == "exit") {
        mode_ = Mode::None;
        return WebReply{"\r\nbye\r\n", true};
      }
      if (command.rfind("lynx", 0) != 0) return WebReply{"\r\nSorry\r\n", true};
      const std::optional<Url> url = parseTypedUrl(line.substr(4));
      if (!url) return WebReply{"\r\nBad URL\r\n", true};
      mode_ = Mode::Browse;
      home_ = *url;
      history_.clear();
      current_ = Page{};
      return navigate(*url, false);
    }
    case Mode::Browse: {
      if (sub_ != Sub::Url) return WebReply{};
      if (command == "exit") {
        mode_ = Mode::None;
        sub_ = Sub::Keys;
        return WebReply{"\r\nbye\r\n", true};
      }
      const std::optional<Url> url = parseTypedUrl(line);
      if (!url) return prompt("\r\nBad URL. URL to open (type EXIT to quit):");
      sub_ = Sub::Keys;
      return navigate(*url, true);
    }
  }
  return std::nullopt;
}

}  // namespace ember::exchange
