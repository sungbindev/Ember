/*
 * ------------------------------------------------------------------------
 * 名称：site-server.cpp
 * 说明：站点 HTTP 服务的实现，见 site-server.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * ------------------------------------------------------------------------
 */

#include "web/site-server.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <system_error>

namespace ember::exchange {

namespace {

constexpr std::size_t MAX_HEADER_BYTES = 16 * 1024;
constexpr std::size_t MAX_BODY_BYTES = 4 * 1024;
constexpr std::size_t MAX_FORM_FIELDS = 16;
constexpr std::size_t MAX_FIELD_NAME = 32;
constexpr std::size_t MAX_FIELD_VALUE = 256;
constexpr int MAX_CONNECTIONS = 32;
constexpr auto REQUEST_DEADLINE = std::chrono::seconds(5);

std::string lower(std::string text) {
  for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return text;
}

const char* reasonOf(int status) {
  switch (status) {
    case 200: return "OK";
    case 400: return "Bad Request";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 413: return "Payload Too Large";
    case 429: return "Too Many Requests";
    case 431: return "Request Header Fields Too Large";
    default: return "Internal Server Error";
  }
}

/** 请求头里某个头的值（头名不分大小写）。 */
std::string headerValue(const std::string& head, const std::string& name) {
  const std::string wanted = lower(name) + ":";
  std::size_t lineStart = head.find("\r\n");
  while (lineStart != std::string::npos) {
    lineStart += 2;
    const std::size_t lineEnd = head.find("\r\n", lineStart);
    const std::string line = head.substr(lineStart, lineEnd == std::string::npos ? std::string::npos : lineEnd - lineStart);
    if (lower(line.substr(0, wanted.size())) == wanted) {
      const std::size_t begin = line.find_first_not_of(" \t", wanted.size());
      return begin == std::string::npos ? std::string() : line.substr(begin, line.find_last_not_of(" \t") - begin + 1);
    }
    lineStart = lineEnd;
  }
  return {};
}

/** 表单里的百分号转义与加号（空格）解码；百分号后不是两个十六进制数字时原样保留。 */
std::string urlDecode(const std::string& text) {
  const auto hex = [](char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
  };
  std::string out;
  for (std::size_t index = 0; index < text.size(); ++index) {
    if (text[index] == '+') {
      out += ' ';
    } else if (text[index] == '%' && index + 2 < text.size() && hex(text[index + 1]) >= 0 && hex(text[index + 2]) >= 0) {
      out += static_cast<char>(hex(text[index + 1]) * 16 + hex(text[index + 2]));
      index += 2;
    } else {
      out += text[index];
    }
  }
  return out;
}

/** 解析 application/x-www-form-urlencoded：字段数与字段名、值的长度都有上限，超过的字段丢掉。 */
std::map<std::string, std::string> parseForm(const std::string& body) {
  std::map<std::string, std::string> fields;
  std::size_t position = 0;
  while (position <= body.size() && fields.size() < MAX_FORM_FIELDS) {
    const std::size_t end = std::min(body.find('&', position), body.size());
    const std::string pair = body.substr(position, end - position);
    const std::size_t equals = pair.find('=');
    const std::string name = urlDecode(pair.substr(0, equals));
    const std::string value = equals == std::string::npos ? std::string() : urlDecode(pair.substr(equals + 1));
    if (!name.empty() && name.size() <= MAX_FIELD_NAME && value.size() <= MAX_FIELD_VALUE) fields[name] = value;
    position = end + 1;
  }
  return fields;
}

}  // namespace

SiteServer::SiteServer(const SiteDirectory& site, std::string address, std::uint16_t port) : site_(site), address_(std::move(address)), port_(port) {}

SiteServer::~SiteServer() { stop(); }

bool SiteServer::start(std::string& error) {
  if (listener_) return true;
  listener_ = platform::TcpListener::listenOn(address_, port_, error);
  if (!listener_) return false;
  stopping_ = false;
  acceptor_ = std::thread([this] { acceptLoop(); });
  return true;
}

void SiteServer::stop() {
  if (!listener_) return;
  stopping_ = true;
  listener_->close();
  if (acceptor_.joinable()) acceptor_.join();
  while (active_ > 0) std::this_thread::sleep_for(std::chrono::milliseconds(5));
  listener_.reset();
}

std::uint16_t SiteServer::port() const { return listener_ ? listener_->port() : port_; }

void SiteServer::acceptLoop() {
  while (!stopping_) {
    std::optional<platform::TcpSocket> socket = listener_->accept(200);
    if (!socket) continue;
    if (active_ >= MAX_CONNECTIONS) continue;
    ++active_;
    try {
      std::thread([this, moved = std::make_shared<platform::TcpSocket>(std::move(*socket))]() mutable {
        serve(std::move(*moved));
        --active_;
      }).detach();
    } catch (const std::system_error&) {
      --active_;
    }
  }
}

void SiteServer::serve(platform::TcpSocket socket) {
  std::string request;
  std::uint8_t buffer[4096];
  const auto deadline = std::chrono::steady_clock::now() + REQUEST_DEADLINE;
  bool complete = false;
  while (request.size() <= MAX_HEADER_BYTES && std::chrono::steady_clock::now() < deadline) {
    const platform::TcpSocket::ReadResult result = socket.read(buffer, sizeof buffer, 200);
    if (result.kind == platform::TcpSocket::ReadResult::Kind::Timeout) continue;
    if (result.kind != platform::TcpSocket::ReadResult::Kind::Data) break;
    request.append(reinterpret_cast<const char*>(buffer), result.size);
    if (request.find("\r\n\r\n") != std::string::npos) {
      complete = true;
      break;
    }
  }

  const auto reply = [&socket](int status, const std::string& contentType, const std::vector<std::uint8_t>& body, bool withBody, const std::string& extra = {}) {
    std::string head = "HTTP/1.1 " + std::to_string(status) + " " + reasonOf(status) + "\r\nContent-Length: " + std::to_string(body.size()) + "\r\n";
    if (!contentType.empty()) head += "Content-Type: " + contentType + "\r\n";
    head += extra + "X-Content-Type-Options: nosniff\r\nConnection: close\r\n\r\n";
    std::vector<std::uint8_t> bytes(head.begin(), head.end());
    if (withBody) bytes.insert(bytes.end(), body.begin(), body.end());
    (void)socket.writeAll(bytes.data(), bytes.size());
  };

  if (!complete) {
    reply(request.size() > MAX_HEADER_BYTES ? 431 : 400, "text/plain; charset=utf-8", {}, true);
    return;
  }
  const std::string head = request.substr(0, request.find("\r\n\r\n"));
  const std::string line = head.substr(0, head.find("\r\n"));
  const std::size_t first = line.find(' ');
  const std::size_t second = first == std::string::npos ? std::string::npos : line.find(' ', first + 1);
  if (second == std::string::npos || line.compare(second + 1, 7, "HTTP/1.") != 0) {
    reply(400, "text/plain; charset=utf-8", {}, true);
    return;
  }
  const std::string method = line.substr(0, first);
  const std::string target = line.substr(first + 1, second - first - 1);
  if (method == "POST" && postHandler_ && target == postPath_) {
    // 表单：按 Content-Length 把请求体读全（请求头后面可能已经带着一部分）
    const std::string lengthText = headerValue(head, "Content-Length");
    const bool digits = !lengthText.empty() && lengthText.size() <= 6 && std::all_of(lengthText.begin(), lengthText.end(), [](char c) { return c >= '0' && c <= '9'; });
    const std::size_t length = digits ? static_cast<std::size_t>(std::stoul(lengthText)) : 0;
    if (!digits || length == 0) {
      reply(400, "text/plain; charset=utf-8", {}, true);
      return;
    }
    if (length > MAX_BODY_BYTES) {
      reply(413, "text/plain; charset=utf-8", {}, true);
      return;
    }
    std::string body = request.substr(head.size() + 4);
    while (body.size() < length && std::chrono::steady_clock::now() < deadline) {
      const platform::TcpSocket::ReadResult result = socket.read(buffer, sizeof buffer, 200);
      if (result.kind == platform::TcpSocket::ReadResult::Kind::Timeout) continue;
      if (result.kind != platform::TcpSocket::ReadResult::Kind::Data) break;
      body.append(reinterpret_cast<const char*>(buffer), result.size);
    }
    if (body.size() < length) {
      reply(400, "text/plain; charset=utf-8", {}, true);
      return;
    }
    body.resize(length);
    const SiteResponse response = postHandler_(parseForm(body), socket.peerAddress());
    reply(response.status, response.contentType, response.body, true, "Cache-Control: no-store\r\n");
    return;
  }
  if (method != "GET" && method != "HEAD") {
    reply(405, "text/plain; charset=utf-8", {}, true, "Allow: GET, HEAD\r\n");
    return;
  }
  std::string host = lower(headerValue(head, "Host"));
  const std::size_t colon = host.rfind(':');
  if (colon != std::string::npos && host.find(']') == std::string::npos) host.resize(colon);
  const SiteResponse response = site_.get(host, target);
  reply(response.status, response.contentType, response.body, method == "GET");
}

}  // namespace ember::exchange
