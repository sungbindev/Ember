/*
 * ------------------------------------------------------------------------
 * 名称：html-text.cpp
 * 说明：网页转文字的实现，见 html-text.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * ------------------------------------------------------------------------
 */

#include "web/html-text.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <iterator>
#include <map>
#include <stdexcept>

#include "host/text-codec.hpp"

namespace ember::exchange {

namespace {

constexpr std::size_t MAX_LINES = 5000;

std::string lower(std::string text) {
  for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return text;
}

bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f'; }

/** UTF-8 序列的长度（按首字节）。 */
std::size_t sequenceLength(unsigned char lead) {
  if (lead < 0x80) return 1;
  if ((lead >> 5) == 0x06) return 2;
  if ((lead >> 4) == 0x0E) return 3;
  if ((lead >> 3) == 0x1E) return 4;
  return 1;
}

bool validUtf8(const std::string& text) {
  std::size_t index = 0;
  while (index < text.size()) {
    const auto lead = static_cast<unsigned char>(text[index]);
    if (lead < 0x80) {
      ++index;
      continue;
    }
    const std::size_t length = sequenceLength(lead);
    if (length == 1 || index + length > text.size()) return false;
    for (std::size_t offset = 1; offset < length; ++offset) {
      if ((static_cast<unsigned char>(text[index + offset]) & 0xC0) != 0x80) return false;
    }
    index += length;
  }
  return true;
}

std::string encodeUtf8(std::uint32_t cp) {
  std::string out;
  if (cp < 0x80) {
    out.push_back(static_cast<char>(cp));
  } else if (cp < 0x800) {
    out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else if (cp < 0x10000) {
    out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else if (cp <= 0x10FFFF) {
    out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  }
  return out;
}

std::string decodeEntities(const std::string& text) {
  static const std::map<std::string, std::string> named = {{"amp", "&"},     {"lt", "<"},     {"gt", ">"},      {"quot", "\""}, {"apos", "'"},   {"nbsp", " "},   {"copy", "(c)"},
                                                           {"reg", "(R)"},   {"hellip", "..."}, {"mdash", "--"}, {"ndash", "-"}, {"laquo", "<<"}, {"raquo", ">>"}, {"middot", "."}};
  std::string out;
  for (std::size_t index = 0; index < text.size(); ++index) {
    if (text[index] != '&') {
      out.push_back(text[index]);
      continue;
    }
    const std::size_t semicolon = text.find(';', index);
    if (semicolon == std::string::npos || semicolon - index > 10) {
      out.push_back('&');
      continue;
    }
    const std::string name = text.substr(index + 1, semicolon - index - 1);
    std::string replacement;
    if (!name.empty() && name[0] == '#') {
      try {
        const bool hex = name.size() > 1 && (name[1] == 'x' || name[1] == 'X');
        const unsigned long cp = std::stoul(name.substr(hex ? 2 : 1), nullptr, hex ? 16 : 10);
        replacement = cp == 0xA0 ? " " : encodeUtf8(static_cast<std::uint32_t>(cp));
      } catch (const std::exception&) {
        replacement.clear();
      }
    } else {
      const auto found = named.find(name);
      if (found != named.end()) replacement = found->second;
    }
    if (replacement.empty()) {
      out.push_back('&');
      continue;
    }
    out += replacement;
    index = semicolon;
  }
  return out;
}

struct Item {
  enum class Kind { Word, Break, Blank, SoftBreak, Para, LinkOpen, LinkClose };
  Kind kind{Kind::Word};
  std::string text;
  bool spaceBefore{false};
  int link{-1};
};

/** 把解码后的文字拆成词：ASCII 单词一个词，每个非 ASCII 字符一个词。 */
class Flow {
 public:
  void text(const std::string& chunk, bool pre) {
    std::size_t index = 0;
    while (index < chunk.size()) {
      const char c = chunk[index];
      if (pre && c == '\r') {
        ++index;
        continue;
      }
      if (isSpace(c)) {
        if (pre && c == '\n') {
          items.push_back({Item::Kind::Break, {}, false, -1});
        } else if (pre) {
          items.push_back({Item::Kind::Word, " ", false, -1});
        } else {
          pendingSpace = true;
        }
        ++index;
        continue;
      }
      std::size_t end = index;
      if (static_cast<unsigned char>(c) < 0x80) {
        while (end < chunk.size() && static_cast<unsigned char>(chunk[end]) < 0x80 && !isSpace(chunk[end])) ++end;
      } else {
        end = std::min(chunk.size(), index + sequenceLength(static_cast<unsigned char>(c)));
      }
      std::string word = chunk.substr(index, end - index);
      for (char& w : word) {
        if (static_cast<unsigned char>(w) < 0x20) w = ' ';
      }
      items.push_back({Item::Kind::Word, std::move(word), pendingSpace, -1});
      pendingSpace = false;
      index = end;
    }
  }
  void para() { items.push_back({Item::Kind::Para, {}, false, -1}); }
  void lineBreak() { items.push_back({Item::Kind::Break, {}, false, -1}); }
  /** 纯文本原文的空行；网页里的标签与 <br> 不产生它。 */
  void blankLine() { items.push_back({Item::Kind::Blank, {}, false, -1}); }
  void softBreak() { items.push_back({Item::Kind::SoftBreak, {}, false, -1}); }
  void openLink(int id) {
    items.push_back({Item::Kind::LinkOpen, "[" + std::to_string(id + 1) + "]", pendingSpace, id});
    pendingSpace = false;
  }
  void closeLink() { items.push_back({Item::Kind::LinkClose, {}, false, -1}); }

  std::vector<Item> items;
  bool pendingSpace{false};
};

/** 按宽度把一个词拆成几段。 */
std::vector<std::string> splitByWidth(const std::string& word, std::size_t width) {
  std::vector<std::string> pieces;
  std::string current;
  std::size_t used = 0;
  std::size_t index = 0;
  while (index < word.size()) {
    const std::size_t length = std::min(word.size() - index, sequenceLength(static_cast<unsigned char>(word[index])));
    const std::string cp = word.substr(index, length);
    const std::size_t w = columnsOf(cp);
    if (used + w > width && !current.empty()) {
      pieces.push_back(current);
      current.clear();
      used = 0;
    }
    current += cp;
    used += w;
    index += length;
  }
  if (!current.empty()) pieces.push_back(current);
  return pieces;
}

/** 把词流排成行；breaksAreBlank 为真时换行就是空行（纯文本原文），否则换行合并、不产生空行。 */
TextDocument layout(const std::vector<Item>& items, const std::vector<std::string>& hrefs, std::size_t width, bool breaksAreBlank = false) {
  TextDocument doc;
  for (const std::string& href : hrefs) doc.links.push_back({href, 0});
  std::vector<bool> placed(hrefs.size(), false);
  TextLine current;
  std::size_t column = 0;
  int currentLink = -1;

  const auto hasContent = [&]() { return !current.spans.empty(); };
  const auto flush = [&]() {
    if (doc.lines.size() < MAX_LINES) doc.lines.push_back(std::move(current));
    current = TextLine{};
    column = 0;
  };
  const auto append = [&](const std::string& text, int link, std::size_t w) {
    if (!current.spans.empty() && current.spans.back().link == link) current.spans.back().text += text;
    else current.spans.push_back({text, link});
    column += w;
    if (link >= 0 && !placed[static_cast<std::size_t>(link)]) {
      placed[static_cast<std::size_t>(link)] = true;
      doc.links[static_cast<std::size_t>(link)].line = doc.lines.size();
    }
  };
  const auto place = [&](const std::string& text, bool spaceBefore, int link) {
    const std::size_t w = columnsOf(text);
    bool space = spaceBefore && hasContent();
    if (column + (space ? 1 : 0) + w > width && hasContent()) {
      flush();
      space = false;
    }
    if (w > width) {
      const std::vector<std::string> pieces = splitByWidth(text, width);
      for (std::size_t index = 0; index < pieces.size(); ++index) {
        if (index > 0) flush();
        append(pieces[index], link, columnsOf(pieces[index]));
      }
      return;
    }
    if (space) append(" ", !current.spans.empty() && current.spans.back().link == link ? link : -1, 1);
    append(text, link, w);
  };

  for (const Item& item : items) {
    switch (item.kind) {
      case Item::Kind::Break:
        // 换行合并：行尾的换行只结束当前行，行首的丢弃，标签边界与连续 <br> 都不产生空行；
        // 页面一行接一行，空行只来自纯文本原文（Blank，breaksAreBlank）
        if (breaksAreBlank) flush();
        if (hasContent()) flush();
        break;
      case Item::Kind::Blank:
        if (hasContent()) flush();
        doc.lines.push_back(TextLine{});
        break;
      case Item::Kind::SoftBreak:
      case Item::Kind::Para:
        if (hasContent()) flush();
        break;
      case Item::Kind::LinkOpen:
        currentLink = item.link;
        place(item.text, item.spaceBefore, currentLink);
        break;
      case Item::Kind::LinkClose: currentLink = -1; break;
      case Item::Kind::Word: place(item.text, item.spaceBefore, currentLink); break;
    }
  }
  if (hasContent()) flush();
  while (!doc.lines.empty() && doc.lines.back().spans.empty()) doc.lines.pop_back();
  if (!breaksAreBlank) {
    // 网页排版不留空行：去掉开头的空行并把连续空行合为一个
    std::vector<TextLine> compact;
    for (TextLine& line : doc.lines) {
      if (line.spans.empty() && (compact.empty() || compact.back().spans.empty())) continue;
      compact.push_back(std::move(line));
    }
    while (!compact.empty() && compact.back().spans.empty()) compact.pop_back();
    doc.lines = std::move(compact);
  }
  return doc;
}

/** 标签属性的值（属性名小写）。 */
std::string attribute(const std::string& tag, const std::string& name) {
  std::size_t index = 0;
  while (index < tag.size() && !isSpace(tag[index])) ++index;
  while (index < tag.size()) {
    while (index < tag.size() && (isSpace(tag[index]) || tag[index] == '/')) ++index;
    const std::size_t nameStart = index;
    while (index < tag.size() && !isSpace(tag[index]) && tag[index] != '=' && tag[index] != '/') ++index;
    const std::string key = lower(tag.substr(nameStart, index - nameStart));
    while (index < tag.size() && isSpace(tag[index])) ++index;
    std::string value;
    if (index < tag.size() && tag[index] == '=') {
      ++index;
      while (index < tag.size() && isSpace(tag[index])) ++index;
      if (index < tag.size() && (tag[index] == '"' || tag[index] == '\'')) {
        const char quote = tag[index++];
        const std::size_t end = tag.find(quote, index);
        value = tag.substr(index, end == std::string::npos ? std::string::npos : end - index);
        index = end == std::string::npos ? tag.size() : end + 1;
      } else {
        const std::size_t valueStart = index;
        while (index < tag.size() && !isSpace(tag[index])) ++index;
        value = tag.substr(valueStart, index - valueStart);
      }
    }
    if (key == name) return value;
  }
  return {};
}

/** 标签的结束位置（跳过引号里的 >）。 */
std::size_t tagEnd(const std::string& html, std::size_t start) {
  char quote = 0;
  for (std::size_t index = start + 1; index < html.size(); ++index) {
    const char c = html[index];
    if (quote != 0) {
      if (c == quote) quote = 0;
    } else if (c == '"' || c == '\'') {
      quote = c;
    } else if (c == '>') {
      return index;
    }
  }
  return std::string::npos;
}

bool isBlockTag(const std::string& name) {
  static const char* const blocks[] = {"p", "div", "h1", "h2", "h3", "h4", "h5", "h6", "ul", "ol", "table", "blockquote", "pre", "form", "section", "article", "header", "footer", "nav", "address", "center", "dl", "fieldset"};
  return std::any_of(std::begin(blocks), std::end(blocks), [&](const char* block) { return name == block; });
}

}  // namespace

std::size_t columnsOf(const std::string& utf8) { return gbkColumns(utf8ToGbk(utf8)); }

std::string pageToUtf8(const std::string& body, const std::string& contentType) {
  std::string charset;
  const std::string type = lower(contentType);
  std::size_t at = type.find("charset=");
  if (at != std::string::npos) {
    at += 8;
    while (at < type.size() && (type[at] == '"' || type[at] == '\'' || type[at] == ' ')) ++at;
    std::size_t end = at;
    while (end < type.size() && (std::isalnum(static_cast<unsigned char>(type[end])) || type[end] == '-' || type[end] == '_')) ++end;
    charset = type.substr(at, end - at);
  }
  if (charset.empty()) {
    const std::string head = lower(body.substr(0, 2048));
    at = head.find("charset=");
    if (at != std::string::npos) {
      at += 8;
      while (at < head.size() && (head[at] == '"' || head[at] == '\'' || head[at] == ' ')) ++at;
      std::size_t end = at;
      while (end < head.size() && (std::isalnum(static_cast<unsigned char>(head[end])) || head[end] == '-' || head[end] == '_')) ++end;
      charset = head.substr(at, end - at);
    }
  }
  if (charset.rfind("gb", 0) == 0) return gbkToUtf8(body);
  if (charset == "iso-8859-1" || charset == "latin1" || charset == "windows-1252") {
    std::string out;
    for (const char c : body) out += encodeUtf8(static_cast<unsigned char>(c));
    return out;
  }
  if (charset.empty() && !validUtf8(body)) return gbkToUtf8(body);
  return body;
}

TextDocument renderHtml(const std::string& html, const Url& base, std::size_t width) {
  Flow flow;
  std::vector<std::string> hrefs;
  std::string title;
  bool inTitle = false;
  bool inHead = false;
  bool pre = false;
  bool linkOpen = false;

  std::size_t index = 0;
  while (index < html.size()) {
    if (html[index] != '<') {
      const std::size_t next = html.find('<', index);
      const std::string chunk = decodeEntities(html.substr(index, next == std::string::npos ? std::string::npos : next - index));
      if (inTitle) title += chunk;
      else if (!inHead) flow.text(chunk, pre);
      index = next == std::string::npos ? html.size() : next;
      continue;
    }
    if (html.compare(index, 4, "<!--") == 0) {
      const std::size_t end = html.find("-->", index + 4);
      index = end == std::string::npos ? html.size() : end + 3;
      continue;
    }
    const std::size_t end = tagEnd(html, index);
    if (end == std::string::npos) {
      flow.text("<", pre);
      ++index;
      continue;
    }
    std::string tag = html.substr(index + 1, end - index - 1);
    index = end + 1;
    if (tag.empty() || tag[0] == '!' || tag[0] == '?') continue;
    const bool closing = tag[0] == '/';
    if (closing) tag.erase(0, 1);
    std::size_t nameEnd = 0;
    while (nameEnd < tag.size() && (std::isalnum(static_cast<unsigned char>(tag[nameEnd])) != 0)) ++nameEnd;
    const std::string name = lower(tag.substr(0, nameEnd));
    if (name.empty()) continue;

    if (name == "script" || name == "style") {
      if (!closing) {
        const std::string closer = "</" + name;
        std::size_t scan = index;
        for (;;) {
          scan = html.find('<', scan);
          if (scan == std::string::npos) break;
          if (lower(html.substr(scan, closer.size())) == closer) break;
          ++scan;
        }
        const std::size_t close = scan == std::string::npos ? std::string::npos : html.find('>', scan);
        index = close == std::string::npos ? html.size() : close + 1;
      }
    } else if (name == "title") {
      inTitle = !closing;
    } else if (name == "head") {
      inHead = !closing;
    } else if (name == "body") {
      inHead = false;
    } else if (name == "a") {
      if (closing) {
        if (linkOpen) flow.closeLink();
        linkOpen = false;
      } else {
        if (linkOpen) flow.closeLink();
        linkOpen = false;
        const std::string href = decodeEntities(attribute(tag, "href"));
        if (!href.empty() && !inHead) {
          if (const std::optional<Url> target = resolveUrl(base, href)) {
            hrefs.push_back(target->text());
            flow.openLink(static_cast<int>(hrefs.size()) - 1);
            linkOpen = true;
          }
        }
      }
    } else if (name == "img" && !closing) {
      const std::string alt = decodeEntities(attribute(tag, "alt"));
      if (!alt.empty()) flow.text("[" + alt + "]", pre);
    } else if (name == "br") {
      flow.lineBreak();
    } else if (name == "hr") {
      flow.para();
      flow.text(std::string(30, '-'), false);
      flow.para();
    } else if (name == "li") {
      if (!closing) {
        flow.softBreak();
        flow.text("*", false);
        flow.pendingSpace = true;
      }
    } else if (name == "dt" || name == "dd" || name == "tr") {
      flow.softBreak();
    } else if (name == "td" || name == "th") {
      flow.pendingSpace = true;
    } else if (isBlockTag(name)) {
      flow.para();
      if (name == "pre") pre = !closing;
    }
  }
  if (linkOpen) flow.closeLink();

  // title 排作页面第一行（也记进 doc.title），之后从 body 起只排文字与换行
  title = decodeEntities(title);
  std::vector<Item> all;
  if (!title.empty()) {
    Flow titleFlow;
    titleFlow.text(title, false);
    all = std::move(titleFlow.items);
    all.push_back({Item::Kind::Para, {}, false, -1});
  }
  all.insert(all.end(), flow.items.begin(), flow.items.end());
  TextDocument doc = layout(all, hrefs, width);
  std::string plainTitle;
  for (const char c : title) plainTitle += isSpace(c) ? ' ' : c;
  doc.title = plainTitle;
  return doc;
}

TextDocument renderPlain(const std::string& text, std::size_t width) {
  Flow flow;
  flow.text(text, true);
  // 纯文本的换行与空行都是原文：一串 N 个换行是 N-1 个空行；换行项结束当前行，空行项原样保留
  std::vector<Item> items;
  unsigned breaks = 0;
  const auto flushBreaks = [&] {
    if (breaks > 0) {
      items.push_back({Item::Kind::Break, {}, false, -1});
      for (unsigned index = 1; index < breaks; ++index) items.push_back({Item::Kind::Blank, {}, false, -1});
    }
    breaks = 0;
  };
  for (Item& item : flow.items) {
    if (item.kind == Item::Kind::Break) {
      ++breaks;
      continue;
    }
    flushBreaks();
    items.push_back(std::move(item));
  }
  flushBreaks();
  return layout(items, {}, width, true);
}

}  // namespace ember::exchange
