/*
 * ------------------------------------------------------------------------
 * 名称：http-fetch.hpp
 * 说明：网页浏览用的网址取回：http 与 https，手动跟随重定向（每一跳都重新检查），有超时与大小上限，默认拒绝本机与内网地址。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：Windows 用 WinHTTP 取网页（系统证书与代理），其他系统用 libcurl（编译时没有 libcurl 就不能取网页）；
 *       主机名先解析再检查地址，解析与连接之间对方改解析结果的情况不能完全排除（见 docs/14-调制解调器与联网.md 第 5.6 节）；
 *       只取 GET，不带 Cookie 与用户信息。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstddef>
#include <string>

#include "web/url.hpp"

namespace ember::exchange {

/** 取回的选项。 */
struct FetchOptions {
  /** 允许取本机与内网地址（默认不允许）。 */
  bool allowPrivateAddresses{false};
  std::size_t maxBytes{512 * 1024};
  int timeoutMs{15000};
  int maxRedirects{5};
};

/** 取回的结果。 */
struct FetchResult {
  bool ok{false};
  int status{0};
  /** 跟随重定向之后最终的网址。 */
  Url url;
  std::string contentType;
  std::string body;
  /** 内容超过上限被截断。 */
  bool truncated{false};
  /** 失败的原因（UTF-8，给使用者看）。 */
  std::string error;
};

/** 取回一个网址。 */
[[nodiscard]] FetchResult fetchUrl(const Url& url, const FetchOptions& options);

/** 这个主机名解析出的地址里有没有本机、内网、链路本地或保留地址；解析不了也算有（拒绝）。 */
[[nodiscard]] bool resolvesToPrivateAddress(const std::string& host);

namespace detail {

/** 一次 GET 的原始结果（不跟随重定向）。 */
struct RawResponse {
  int status{0};
  std::string location;
  std::string contentType;
  std::string body;
  bool truncated{false};
  std::string error;
};

/** 平台实现：取一次，成功（拿到了状态码）返回 true。 */
[[nodiscard]] bool fetchOnce(const Url& url, const FetchOptions& options, RawResponse& response);

}  // namespace detail

}  // namespace ember::exchange
