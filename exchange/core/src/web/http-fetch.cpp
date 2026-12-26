/*
 * ------------------------------------------------------------------------
 * 名称：http-fetch.cpp
 * 说明：网址取回的共用部分：地址检查与重定向，见 http-fetch.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * ------------------------------------------------------------------------
 */

#include "web/http-fetch.hpp"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <sys/socket.h>
#endif

#include <cstring>

namespace ember::exchange {

namespace {

bool privateV4(const std::uint8_t* b) {
  if (b[0] == 0 || b[0] == 10 || b[0] == 127) return true;
  if (b[0] == 100 && b[1] >= 64 && b[1] <= 127) return true;
  if (b[0] == 169 && b[1] == 254) return true;
  if (b[0] == 172 && b[1] >= 16 && b[1] <= 31) return true;
  if (b[0] == 192 && b[1] == 168) return true;
  if (b[0] == 192 && b[1] == 0 && b[2] == 0) return true;
  return b[0] >= 224;
}

bool privateV6(const std::uint8_t* b) {
  bool allZero = true;
  for (int index = 0; index < 15; ++index) allZero = allZero && b[index] == 0;
  if (allZero && (b[15] == 0 || b[15] == 1)) return true;
  if ((b[0] & 0xFE) == 0xFC || (b[0] == 0xFE && (b[1] & 0xC0) == 0x80) || b[0] == 0xFF) return true;
  bool mapped = true;
  for (int index = 0; index < 10; ++index) mapped = mapped && b[index] == 0;
  if (mapped && b[10] == 0xFF && b[11] == 0xFF) return privateV4(b + 12);
  return false;
}

#ifdef _WIN32
struct WinsockGuard {
  WinsockGuard() {
    WSADATA data{};
    ok = WSAStartup(MAKEWORD(2, 2), &data) == 0;
  }
  ~WinsockGuard() {
    if (ok) WSACleanup();
  }
  bool ok{false};
};
#endif

}  // namespace

bool resolvesToPrivateAddress(const std::string& host) {
#ifdef _WIN32
  const WinsockGuard guard;
  if (!guard.ok) return true;
#endif
  std::string name = host;
  if (name.size() > 2 && name.front() == '[' && name.back() == ']') name = name.substr(1, name.size() - 2);
  addrinfo hints{};
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  addrinfo* list = nullptr;
  if (getaddrinfo(name.c_str(), nullptr, &hints, &list) != 0 || list == nullptr) return true;
  bool isPrivate = false;
  for (const addrinfo* item = list; item != nullptr; item = item->ai_next) {
    if (item->ai_family == AF_INET) {
      const auto* address = reinterpret_cast<const sockaddr_in*>(item->ai_addr);
      std::uint8_t bytes[4];
      std::memcpy(bytes, &address->sin_addr, 4);
      isPrivate = isPrivate || privateV4(bytes);
    } else if (item->ai_family == AF_INET6) {
      const auto* address = reinterpret_cast<const sockaddr_in6*>(item->ai_addr);
      std::uint8_t bytes[16];
      std::memcpy(bytes, &address->sin6_addr, 16);
      isPrivate = isPrivate || privateV6(bytes);
    }
  }
  freeaddrinfo(list);
  return isPrivate;
}

FetchResult fetchUrl(const Url& start, const FetchOptions& options) {
  FetchResult result;
  Url current = start;
  for (int hop = 0; hop <= options.maxRedirects; ++hop) {
    if (!options.allowPrivateAddresses && resolvesToPrivateAddress(current.host)) {
      result.url = current;
      result.error = "不允许访问本机或内网地址：" + current.host;
      return result;
    }
    detail::RawResponse raw;
    if (!detail::fetchOnce(current, options, raw)) {
      result.url = current;
      result.error = raw.error.empty() ? "无法连接 " + current.host : raw.error;
      return result;
    }
    if (raw.status >= 300 && raw.status < 400 && !raw.location.empty()) {
      const std::optional<Url> next = resolveUrl(current, raw.location);
      if (!next) {
        result.url = current;
        result.error = "重定向到不支持的地址";
        return result;
      }
      current = *next;
      continue;
    }
    result.url = current;
    result.status = raw.status;
    result.contentType = raw.contentType;
    result.body = std::move(raw.body);
    result.truncated = raw.truncated;
    result.ok = raw.status >= 200 && raw.status < 300;
    if (!result.ok) result.error = "服务器回应 " + std::to_string(raw.status);
    return result;
  }
  result.url = current;
  result.error = "重定向次数太多";
  return result;
}

}  // namespace ember::exchange
