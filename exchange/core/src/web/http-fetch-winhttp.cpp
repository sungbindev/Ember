/*
 * ------------------------------------------------------------------------
 * 名称：http-fetch-winhttp.cpp
 * 说明：用 WinHTTP 取一次网址（Windows），不自动跟随重定向，见 http-fetch.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * ------------------------------------------------------------------------
 */

#include <windows.h>
#include <winhttp.h>

#include <chrono>
#include <vector>

#include "web/http-fetch.hpp"

namespace ember::exchange::detail {

namespace {

std::wstring widen(const std::string& text) {
  if (text.empty()) return {};
  const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
  std::wstring result(static_cast<std::size_t>(size), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), size);
  return result;
}

std::string narrow(const std::wstring& text) {
  if (text.empty()) return {};
  const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
  std::string result(static_cast<std::size_t>(size), '\0');
  WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), size, nullptr, nullptr);
  return result;
}

/** 关闭句柄的守卫。 */
struct Handle {
  explicit Handle(HINTERNET value = nullptr) : value(value) {}
  ~Handle() {
    if (value != nullptr) WinHttpCloseHandle(value);
  }
  Handle(const Handle&) = delete;
  Handle& operator=(const Handle&) = delete;
  HINTERNET value;
};

std::wstring headerText(HINTERNET request, DWORD level) {
  DWORD size = 0;
  WinHttpQueryHeaders(request, level, WINHTTP_HEADER_NAME_BY_INDEX, WINHTTP_NO_OUTPUT_BUFFER, &size, WINHTTP_NO_HEADER_INDEX);
  if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || size == 0) return {};
  std::wstring text(size / sizeof(wchar_t), L'\0');
  if (!WinHttpQueryHeaders(request, level, WINHTTP_HEADER_NAME_BY_INDEX, text.data(), &size, WINHTTP_NO_HEADER_INDEX)) return {};
  text.resize(size / sizeof(wchar_t));
  return text;
}

std::string failure(const char* step) { return std::string("取网页失败（") + step + "，错误 " + std::to_string(GetLastError()) + "）"; }

}  // namespace

bool fetchOnce(const Url& url, const FetchOptions& options, RawResponse& response) {
  const auto started = std::chrono::steady_clock::now();
  Handle session(WinHttpOpen(L"EmberExchange/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
  if (session.value == nullptr) session.value = WinHttpOpen(L"EmberExchange/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (session.value == nullptr) {
    response.error = failure("打开会话");
    return false;
  }
  WinHttpSetTimeouts(session.value, options.timeoutMs, options.timeoutMs, options.timeoutMs, options.timeoutMs);

  Handle connection(WinHttpConnect(session.value, widen(url.host).c_str(), url.port, 0));
  if (connection.value == nullptr) {
    response.error = failure("连接");
    return false;
  }
  Handle request(WinHttpOpenRequest(connection.value, L"GET", widen(url.target).c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, url.secure ? WINHTTP_FLAG_SECURE : 0));
  if (request.value == nullptr) {
    response.error = failure("创建请求");
    return false;
  }
  DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
  WinHttpSetOption(request.value, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof policy);
  const wchar_t* headers = L"Accept: text/html, text/plain;q=0.8, */*;q=0.1\r\nAccept-Language: zh-CN, zh;q=0.9, en;q=0.5\r\n";
  if (!WinHttpSendRequest(request.value, headers, static_cast<DWORD>(-1), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) || !WinHttpReceiveResponse(request.value, nullptr)) {
    response.error = failure("请求");
    return false;
  }

  DWORD status = 0;
  DWORD statusSize = sizeof status;
  if (!WinHttpQueryHeaders(request.value, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX)) {
    response.error = failure("读状态");
    return false;
  }
  response.status = static_cast<int>(status);
  response.location = narrow(headerText(request.value, WINHTTP_QUERY_LOCATION));
  response.contentType = narrow(headerText(request.value, WINHTTP_QUERY_CONTENT_TYPE));

  std::vector<char> buffer(16 * 1024);
  const auto deadline = std::chrono::milliseconds(options.timeoutMs * 2);
  for (;;) {
    if (std::chrono::steady_clock::now() - started > deadline) {
      response.truncated = true;
      break;
    }
    DWORD read = 0;
    if (!WinHttpReadData(request.value, buffer.data(), static_cast<DWORD>(buffer.size()), &read)) {
      if (response.body.empty()) {
        response.error = failure("读内容");
        return false;
      }
      response.truncated = true;
      break;
    }
    if (read == 0) break;
    if (response.body.size() + read > options.maxBytes) {
      response.body.append(buffer.data(), options.maxBytes - response.body.size());
      response.truncated = true;
      break;
    }
    response.body.append(buffer.data(), read);
  }
  return true;
}

}  // namespace ember::exchange::detail
