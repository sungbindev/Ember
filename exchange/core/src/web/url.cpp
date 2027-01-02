/*
 * ------------------------------------------------------------------------
 * 名称：url.cpp
 * 说明：网址解析的实现，见 url.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * ------------------------------------------------------------------------
 */

#include "web/url.hpp"

#include <algorithm>
#include <cctype>
#include <vector>

namespace ember::exchange {

namespace {

std::string lower(std::string text) {
  for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return text;
}

bool validHost(const std::string& host) {
  if (host.empty() || host.size() > 253) return false;
  return std::all_of(host.begin(), host.end(), [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '.' || c == '_' || c == ':' || c == '[' || c == ']' || c == '%'; });
}

/** 去掉 . 与 .. 片段与重复的斜杠；原路径以斜杠、. 或 .. 结尾时结果以斜杠结尾。 */
std::string normalizePath(const std::string& path) {
  std::vector<std::string> kept;
  std::string lastPart;
  std::size_t position = path.empty() || path[0] != '/' ? 0 : 1;
  while (position <= path.size()) {
    const std::size_t slash = path.find('/', position);
    lastPart = path.substr(position, slash == std::string::npos ? std::string::npos : slash - position);
    if (lastPart == "..") {
      if (!kept.empty()) kept.pop_back();
    } else if (!lastPart.empty() && lastPart != ".") {
      kept.push_back(lastPart);
    }
    if (slash == std::string::npos) break;
    position = slash + 1;
  }
  std::string result = "/";
  for (std::size_t index = 0; index < kept.size(); ++index) result += kept[index] + (index + 1 < kept.size() ? "/" : "");
  if (!kept.empty() && (lastPart.empty() || lastPart == "." || lastPart == "..")) result += '/';
  return result;
}

}  // namespace

std::string Url::text() const {
  const std::uint16_t standard = secure ? 443 : 80;
  return std::string(secure ? "https://" : "http://") + host + (port == standard ? std::string() : ":" + std::to_string(port)) + target;
}

std::string Url::path() const { return target.substr(0, target.find('?')); }

std::optional<Url> parseUrl(const std::string& input) {
  std::string text = input;
  const std::size_t hash = text.find('#');
  if (hash != std::string::npos) text.resize(hash);
  const std::string schemeLower = lower(text.substr(0, 8));
  Url url;
  std::size_t start = 0;
  if (schemeLower.rfind("https://", 0) == 0) {
    url.secure = true;
    url.port = 443;
    start = 8;
  } else if (schemeLower.rfind("http://", 0) == 0) {
    start = 7;
  } else {
    return std::nullopt;
  }
  const std::size_t authorityEnd = text.find_first_of("/?", start);
  std::string authority = text.substr(start, authorityEnd == std::string::npos ? std::string::npos : authorityEnd - start);
  url.target = authorityEnd == std::string::npos ? "/" : text.substr(authorityEnd);
  if (url.target[0] == '?') url.target = "/" + url.target;
  if (authority.find('@') != std::string::npos) return std::nullopt;
  if (std::any_of(text.begin(), text.end(), [](char c) { return static_cast<unsigned char>(c) <= 0x20 || c == 0x7F; })) return std::nullopt;

  std::string portText;
  const std::size_t bracket = authority.find(']');
  const std::size_t colon = authority.rfind(':');
  if (colon != std::string::npos && (bracket == std::string::npos || colon > bracket)) {
    portText = authority.substr(colon + 1);
    authority.resize(colon);
  }
  if (!portText.empty()) {
    if (portText.size() > 5 || !std::all_of(portText.begin(), portText.end(), [](char c) { return c >= '0' && c <= '9'; })) return std::nullopt;
    const unsigned long port = std::stoul(portText);
    if (port == 0 || port > 65535) return std::nullopt;
    url.port = static_cast<std::uint16_t>(port);
  }
  url.host = lower(authority);
  if (!validHost(url.host)) return std::nullopt;
  return url;
}

std::optional<Url> parseTypedUrl(const std::string& input) {
  std::string text = input;
  while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) text.erase(text.begin());
  while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r')) text.pop_back();
  if (text.empty()) return std::nullopt;
  if (text.find("://") == std::string::npos) text = "http://" + text;
  return parseUrl(text);
}

std::optional<Url> resolveUrl(const Url& base, const std::string& reference) {
  std::string ref = reference;
  while (!ref.empty() && (ref.front() == ' ' || ref.front() == '\t' || ref.front() == '\r' || ref.front() == '\n')) ref.erase(ref.begin());
  while (!ref.empty() && (ref.back() == ' ' || ref.back() == '\t' || ref.back() == '\r' || ref.back() == '\n')) ref.pop_back();
  if (ref.empty() || ref[0] == '#') return base;
  const std::size_t colon = ref.find(':');
  const std::size_t slash = ref.find('/');
  if (colon != std::string::npos && (slash == std::string::npos || colon < slash)) return parseUrl(ref);
  if (ref.rfind("//", 0) == 0) return parseUrl(std::string(base.secure ? "https:" : "http:") + ref);
  Url result = base;
  const std::size_t hash = ref.find('#');
  if (hash != std::string::npos) ref.resize(hash);
  if (ref.empty()) return result;
  if (ref[0] == '?') {
    result.target = base.path() + ref;
    return result;
  }
  const std::size_t query = ref.find('?');
  const std::string refPath = ref.substr(0, query);
  const std::string refQuery = query == std::string::npos ? std::string() : ref.substr(query);
  std::string path;
  if (refPath[0] == '/') {
    path = refPath;
  } else {
    const std::string basePath = base.path();
    path = basePath.substr(0, basePath.rfind('/') + 1) + refPath;
  }
  result.target = normalizePath(path) + refQuery;
  return result;
}

}  // namespace ember::exchange
