/*
 * ------------------------------------------------------------------------
 * 名称：http-fetch-curl.cpp
 * 说明：用 libcurl 取一次网址（Linux 与其他系统），不自动跟随重定向，见 http-fetch.hpp；编译时没有 libcurl 就只给出“不能取网页”的错误。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * ------------------------------------------------------------------------
 */

#include "web/http-fetch.hpp"

#ifdef EXCHANGE_HAS_CURL
#include <curl/curl.h>
#endif

namespace ember::exchange::detail {

#ifdef EXCHANGE_HAS_CURL

namespace {

struct Sink {
  std::string* body;
  std::size_t limit;
  bool truncated{false};
};

std::size_t onBody(char* data, std::size_t size, std::size_t count, void* user) {
  auto* sink = static_cast<Sink*>(user);
  const std::size_t bytes = size * count;
  if (sink->body->size() + bytes > sink->limit) {
    sink->body->append(data, sink->limit - sink->body->size());
    sink->truncated = true;
    return 0;
  }
  sink->body->append(data, bytes);
  return bytes;
}

}  // namespace

bool fetchOnce(const Url& url, const FetchOptions& options, RawResponse& response) {
  CURL* handle = curl_easy_init();
  if (handle == nullptr) {
    response.error = "取网页失败（初始化）";
    return false;
  }
  Sink sink{&response.body, options.maxBytes};
  curl_easy_setopt(handle, CURLOPT_URL, url.text().c_str());
  curl_easy_setopt(handle, CURLOPT_FOLLOWLOCATION, 0L);
  curl_easy_setopt(handle, CURLOPT_PROTOCOLS_STR, "http,https");
  curl_easy_setopt(handle, CURLOPT_TIMEOUT_MS, static_cast<long>(options.timeoutMs) * 2);
  curl_easy_setopt(handle, CURLOPT_CONNECTTIMEOUT_MS, static_cast<long>(options.timeoutMs));
  curl_easy_setopt(handle, CURLOPT_USERAGENT, "EmberExchange/1.0");
  curl_easy_setopt(handle, CURLOPT_ACCEPT_ENCODING, "");
  curl_easy_setopt(handle, CURLOPT_WRITEFUNCTION, onBody);
  curl_easy_setopt(handle, CURLOPT_WRITEDATA, &sink);
  const CURLcode code = curl_easy_perform(handle);
  response.truncated = sink.truncated;
  if (code != CURLE_OK && !(sink.truncated && code == CURLE_WRITE_ERROR)) {
    response.error = std::string("取网页失败（") + curl_easy_strerror(code) + "）";
    curl_easy_cleanup(handle);
    return false;
  }
  long status = 0;
  curl_easy_getinfo(handle, CURLINFO_RESPONSE_CODE, &status);
  response.status = static_cast<int>(status);
  char* text = nullptr;
  if (curl_easy_getinfo(handle, CURLINFO_REDIRECT_URL, &text) == CURLE_OK && text != nullptr) response.location = text;
  text = nullptr;
  if (curl_easy_getinfo(handle, CURLINFO_CONTENT_TYPE, &text) == CURLE_OK && text != nullptr) response.contentType = text;
  curl_easy_cleanup(handle);
  return true;
}

#else

bool fetchOnce(const Url&, const FetchOptions&, RawResponse& response) {
  response.error = "这台电话局编译时没有 libcurl，不能浏览外部网页";
  return false;
}

#endif

}  // namespace ember::exchange::detail
