/*
 * ------------------------------------------------------------------------
 * 名称：file-log.cpp
 * 说明：电话局运行日志文件的实现，见 file-log.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * ------------------------------------------------------------------------
 */

#include "log/file-log.hpp"

#include <chrono>
#include <cstdio>
#include <ctime>
#include <fstream>

namespace ember::exchange {

namespace {

constexpr int KEEP_DAYS = 30;
constexpr const char* FILE_PREFIX = "ember-exchange-";
constexpr const char* FILE_SUFFIX = ".log";

std::tm localTime(std::time_t value) {
  std::tm result{};
#ifdef _WIN32
  localtime_s(&result, &value);
#else
  localtime_r(&value, &result);
#endif
  return result;
}

std::string dateText(const std::tm& time) {
  char text[16] = {};
  std::strftime(text, sizeof(text), "%Y-%m-%d", &time);
  return text;
}

std::filesystem::path fileFor(const std::filesystem::path& directory, const std::string& date) {
  return directory / std::filesystem::path(std::string(FILE_PREFIX) + date + FILE_SUFFIX);
}

}  // namespace

FileLog::FileLog(std::filesystem::path directory) : directory_(std::move(directory)) {
  std::error_code code;
  std::filesystem::create_directories(directory_, code);
  removeOldFiles();
}

std::filesystem::path FileLog::todayFile() const { return fileFor(directory_, dateText(localTime(std::time(nullptr)))); }

std::string FileLog::todayFileText() const {
  const std::u8string text = todayFile().u8string();
  return std::string(text.begin(), text.end());
}

void FileLog::write(const std::string& text) {
  const auto now = std::chrono::system_clock::now();
  const std::time_t seconds = std::chrono::system_clock::to_time_t(now);
  const int millis = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000);
  const std::tm local = localTime(seconds);
  char stamp[96] = {};
  std::snprintf(stamp, sizeof(stamp), "%04d-%02d-%02d %02d:%02d:%02d.%03d  ", local.tm_year + 1900, local.tm_mon + 1, local.tm_mday, local.tm_hour, local.tm_min, local.tm_sec, millis);
  std::lock_guard lock(mutex_);
  std::ofstream stream(fileFor(directory_, dateText(local)), std::ios::binary | std::ios::app);
  if (!stream) return;
  stream << stamp << text << '\n';
  stream.flush();
}

void FileLog::removeOldFiles() const {
  std::error_code code;
  const auto limit = std::filesystem::file_time_type::clock::now() - std::chrono::hours(24 * KEEP_DAYS);
  for (const auto& entry : std::filesystem::directory_iterator(directory_, code)) {
    if (!entry.is_regular_file(code)) continue;
    const std::string name = entry.path().filename().string();
    if (name.rfind(FILE_PREFIX, 0) != 0 || entry.path().extension() != FILE_SUFFIX) continue;
    if (entry.last_write_time(code) < limit) std::filesystem::remove(entry.path(), code);
  }
}

}  // namespace ember::exchange
