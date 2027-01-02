/*
 * ------------------------------------------------------------------------
 * 名称：text-codec.cpp
 * 说明：UTF-8 与 GBK 转换的实现，见 text-codec.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * ------------------------------------------------------------------------
 */

#include "host/text-codec.hpp"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <iconv.h>

#include <vector>
#endif

namespace ember::exchange {

#ifdef _WIN32

namespace {

std::string convert(const std::string& text, UINT from, UINT to) {
  if (text.empty()) return {};
  const int wideSize = MultiByteToWideChar(from, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
  if (wideSize <= 0) return {};
  std::wstring wide(static_cast<std::size_t>(wideSize), L'\0');
  MultiByteToWideChar(from, 0, text.data(), static_cast<int>(text.size()), wide.data(), wideSize);
  const char fallback[] = "?";
  BOOL used = FALSE;
  const int size = WideCharToMultiByte(to, 0, wide.data(), wideSize, nullptr, 0, to == 936 ? fallback : nullptr, to == 936 ? &used : nullptr);
  if (size <= 0) return {};
  std::string result(static_cast<std::size_t>(size), '\0');
  WideCharToMultiByte(to, 0, wide.data(), wideSize, result.data(), size, to == 936 ? fallback : nullptr, to == 936 ? &used : nullptr);
  return result;
}

}  // namespace

std::string utf8ToGbk(const std::string& text) { return convert(text, CP_UTF8, 936); }
std::string gbkToUtf8(const std::string& text) { return convert(text, 936, CP_UTF8); }

#else

namespace {

std::string convert(const std::string& text, const char* to, const char* from) {
  if (text.empty()) return {};
  const iconv_t handle = iconv_open(to, from);
  if (handle == reinterpret_cast<iconv_t>(-1)) return {};
  std::string result;
  std::vector<char> input(text.begin(), text.end());
  char* in = input.data();
  std::size_t left = input.size();
  while (left > 0) {
    char buffer[256];
    char* out = buffer;
    std::size_t room = sizeof(buffer);
    if (iconv(handle, &in, &left, &out, &room) == static_cast<std::size_t>(-1)) {
      result.append(buffer, sizeof(buffer) - room);
      if (left == 0) break;
      // 不能转换的字节：写一个 ? 再跳过（UTF-8 输入时连同后续的续字节一起跳过）
      result.push_back('?');
      ++in;
      --left;
      while (left > 0 && (static_cast<unsigned char>(*in) & 0xC0) == 0x80 && std::string(from) == "UTF-8") {
        ++in;
        --left;
      }
      continue;
    }
    result.append(buffer, sizeof(buffer) - room);
  }
  iconv_close(handle);
  return result;
}

}  // namespace

std::string utf8ToGbk(const std::string& text) { return convert(text, "GBK", "UTF-8"); }
std::string gbkToUtf8(const std::string& text) { return convert(text, "UTF-8", "GBK"); }

#endif

std::size_t gbkColumns(const std::string& text) {
  std::size_t columns = 0;
  for (std::size_t index = 0; index < text.size(); ++index) {
    if (static_cast<unsigned char>(text[index]) >= 0x81 && index + 1 < text.size()) {
      columns += 2;
      ++index;
    } else {
      ++columns;
    }
  }
  return columns;
}

std::string gbkFit(const std::string& text, std::size_t columns) {
  std::string result;
  std::size_t used = 0;
  for (std::size_t index = 0; index < text.size(); ++index) {
    const bool wide = static_cast<unsigned char>(text[index]) >= 0x81 && index + 1 < text.size();
    const std::size_t width = wide ? 2 : 1;
    if (used + width > columns) break;
    result.push_back(text[index]);
    if (wide) result.push_back(text[++index]);
    used += width;
  }
  result.append(columns - used, ' ');
  return result;
}

std::filesystem::path pathFromUtf8(const std::string& text) { return std::filesystem::path(std::u8string(text.begin(), text.end())); }

std::string utf8FromPath(const std::filesystem::path& path) {
  const std::u8string text = path.u8string();
  return std::string(text.begin(), text.end());
}

}  // namespace ember::exchange
