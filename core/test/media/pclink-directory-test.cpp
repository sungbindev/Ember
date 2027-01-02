/*
 * ------------------------------------------------------------------------
 * 名称：pclink-directory-test.cpp
 * 说明：PC 通讯共享目录宿主实现的测试：中文（非 ASCII）目录作共享根部时可用、
 *       根部文本原样往返，目录里的文件能建立、写入、读回、删除。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-17
 * 备注：共享根部建在系统临时目录下，测试结束时删除。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <cstdint>
#include <filesystem>
#include <string>

#include "infra/media/pclink-directory.hpp"

namespace {

namespace fs = std::filesystem;

/** 临时目录里的中文共享根部，测试结束时删除。 */
struct SharedRoot {
  fs::path directory;
  std::string root;

  SharedRoot() {
    directory = fs::temp_directory_path() / fs::path(std::u8string(u8"ember-pclink-共享目录测试"));
    fs::create_directories(directory);
    const auto text = directory.u8string();
    root = std::string(text.begin(), text.end());
  }
  ~SharedRoot() {
    std::error_code error;
    fs::remove_all(directory, error);
  }
};

}  // namespace

TEST(PcLinkDirectory, Utf8SharedRootIsReadyAndFilesRoundTrip) {
  SharedRoot shared;
  ember::infra::media::PcLinkDirectory host;
  host.setRoot(shared.root);
  EXPECT_TRUE(host.ready());
  EXPECT_EQ(host.root(), shared.root);

  const int handle = host.create("TEST.TXT");
  ASSERT_GE(handle, 0);
  const std::uint8_t data[] = {0x11, 0x22, 0x33};
  EXPECT_EQ(host.write(handle, data, 3), 3);
  host.close(handle);

  const int reader = host.open("TEST.TXT", false);
  ASSERT_GE(reader, 0);
  std::uint8_t buffer[3] = {};
  EXPECT_EQ(host.read(reader, buffer, 3), 3);
  EXPECT_EQ(buffer[0], 0x11);
  EXPECT_EQ(buffer[1], 0x22);
  EXPECT_EQ(buffer[2], 0x33);
  host.close(reader);
  EXPECT_TRUE(host.remove("TEST.TXT"));
}