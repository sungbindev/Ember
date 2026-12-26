/*
 * ------------------------------------------------------------------------
 * 名称：infra-logging-test.cpp
 * 说明：系统错误日志适配的测试：契约的 ErrorLogEntry 经适配写进平台文件日志，字段（模块、错误码、说明、上下文）如实落盘。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-30
 * 备注：用临时日志目录与固定时钟，读回 errors.jsonl 核对。
 * ------------------------------------------------------------------------
 */

#include "infra/logging/file-error-logger-adapter.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <string>

#include <nlohmann/json.hpp>

#include "platform/logging/file-error-logger.hpp"

namespace ember::win32 {
namespace {

/** 临时日志目录，用完删除。 */
struct TempLogs {
  std::filesystem::path root;
  TempLogs() {
    root = std::filesystem::temp_directory_path() / ("ember-logs-test-" + std::to_string(reinterpret_cast<std::uintptr_t>(this)));
    std::filesystem::remove_all(root);
  }
  ~TempLogs() {
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
  }
};

TEST(InfraLogging, AdapterWritesEntryFieldsToFile) {
  TempLogs temp;
  platform::FileErrorLogger logger(temp.root, platform::FileErrorLogger::Clock{[] { return std::string("2026-11-30"); }, [] { return std::string("2026-11-30T01:02:03.004Z"); }});
  infra::FileErrorLoggerAdapter adapter(logger);

  contracts::ErrorLogEntry entry;
  entry.module = "runtime";
  entry.code = "E_LOAD";
  entry.message = "无法载入";
  entry.context = nlohmann::json{{"file", "a.dsk"}};
  adapter.write(entry);

  const auto file = temp.root / "2026-11-30" / "errors.jsonl";
  ASSERT_TRUE(std::filesystem::exists(file));
  std::ifstream in(file, std::ios::binary);
  std::string line;
  ASSERT_TRUE(static_cast<bool>(std::getline(in, line)));
  const auto json = nlohmann::json::parse(line);
  EXPECT_EQ(json.at("module").get<std::string>(), "runtime");
  EXPECT_EQ(json.at("code").get<std::string>(), "E_LOAD");
  EXPECT_EQ(json.at("message").get<std::string>(), "无法载入");
  EXPECT_EQ(json.at("context").at("file").get<std::string>(), "a.dsk");
  EXPECT_EQ(json.at("process").get<std::string>(), "main");
  EXPECT_EQ(json.at("time").get<std::string>(), "2026-11-30T01:02:03.004Z");
}

TEST(InfraLogging, AdapterWritesNullModuleWhenAbsent) {
  TempLogs temp;
  platform::FileErrorLogger logger(temp.root, platform::FileErrorLogger::Clock{[] { return std::string("2026-11-30"); }, [] { return std::string("t"); }});
  infra::FileErrorLoggerAdapter adapter(logger);
  contracts::ErrorLogEntry entry;
  entry.code = "E_X";
  entry.message = "msg";
  adapter.write(entry);
  const auto file = temp.root / "2026-11-30" / "errors.jsonl";
  std::ifstream in(file, std::ios::binary);
  std::string line;
  ASSERT_TRUE(static_cast<bool>(std::getline(in, line)));
  const auto json = nlohmann::json::parse(line);
  EXPECT_TRUE(json.at("module").is_null());
}

}  // namespace
}  // namespace ember::win32