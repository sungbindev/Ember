/*
 * ------------------------------------------------------------------------
 * 名称：file-log-test.cpp
 * 说明：运行日志文件的测试：每条一行、开头是日期时间、UTF-8 原样保存、多线程同时写不错行、打开时删除超过 30 天的旧日志。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <regex>
#include <string>
#include <thread>
#include <vector>

#include "log/file-log.hpp"

namespace {

namespace fs = std::filesystem;
using ember::exchange::FileLog;

fs::path freshDirectory(const std::string& name) {
  const fs::path directory = fs::temp_directory_path() / ("ember-exchange-filelog-" + name);
  std::error_code code;
  fs::remove_all(directory, code);
  return directory;
}

std::vector<std::string> readLines(const fs::path& file) {
  std::ifstream stream(file, std::ios::binary);
  std::vector<std::string> lines;
  std::string line;
  while (std::getline(stream, line)) lines.push_back(line);
  return lines;
}

TEST(FileLog, EachEntryIsOneLineWithATimestampAndUtf8IsKeptAsIs) {
  const fs::path directory = freshDirectory("lines");
  {
    FileLog log(directory / "logs");
    log.write("线路登记 8001 来自 127.0.0.1");
    log.write("8001 呼叫 68571133");
    const auto lines = readLines(log.todayFile());
    ASSERT_EQ(lines.size(), 2U);
    EXPECT_TRUE(std::regex_search(lines[0], std::regex(R"(^\d{4}-\d{2}-\d{2} \d{2}:\d{2}:\d{2}\.\d{3}  线路登记 8001 来自 127\.0\.0\.1$)"))) << lines[0];
    EXPECT_NE(lines[1].find("8001 呼叫 68571133"), std::string::npos);
    EXPECT_NE(log.todayFileText().find("ember-exchange-"), std::string::npos);
  }
  fs::remove_all(directory);
}

TEST(FileLog, EntriesFromSeveralThreadsNeverShareALine) {
  const fs::path directory = freshDirectory("threads");
  {
    FileLog log(directory);
    std::vector<std::thread> threads;
    for (int worker = 0; worker < 4; ++worker) {
      threads.emplace_back([&log, worker] {
        for (int index = 0; index < 50; ++index) log.write("线程 " + std::to_string(worker) + " 第 " + std::to_string(index) + " 条");
      });
    }
    for (std::thread& thread : threads) thread.join();
    const auto lines = readLines(log.todayFile());
    ASSERT_EQ(lines.size(), 200U);
    for (const std::string& line : lines) EXPECT_TRUE(std::regex_search(line, std::regex(R"(  线程 \d 第 \d+ 条$)"))) << line;
  }
  fs::remove_all(directory);
}

TEST(FileLog, OpeningRemovesLogsOlderThanThirtyDaysAndKeepsTheRest) {
  const fs::path directory = freshDirectory("old");
  fs::create_directories(directory);
  const fs::path old = directory / "ember-exchange-2020-01-01.log";
  const fs::path recent = directory / "ember-exchange-2020-02-01.log";
  const fs::path other = directory / "notes.txt";
  for (const fs::path& file : {old, recent, other}) std::ofstream(file) << "x\n";
  fs::last_write_time(old, fs::file_time_type::clock::now() - std::chrono::hours(24 * 31));
  fs::last_write_time(other, fs::file_time_type::clock::now() - std::chrono::hours(24 * 90));
  FileLog log(directory);
  EXPECT_FALSE(fs::exists(old));
  EXPECT_TRUE(fs::exists(recent));
  EXPECT_TRUE(fs::exists(other)) << "不是日志文件的不动";
  fs::remove_all(directory);
}

}  // namespace
