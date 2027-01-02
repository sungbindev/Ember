/*
 * ------------------------------------------------------------------------
 * 名称：http-rom-archive-test.cpp
 * 说明：下载 ROM 包的测试：下载经本机 HTTP 服务，解包走注入的开包工厂（不引用 zip 实现）；
 *       只解出包根下的 .rom 文件与 <机型>/cards/ 下的扩展卡，坏包与没有 ROM 的包按失败回复，错误路径不变。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-25
 * 备注：网址指向 127.0.0.1 的本机服务（允许的 http 地址）；开包工厂用假的资源包记录调用。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "infra/machines/http-rom-archive.hpp"
#include "platform/network/local-http-server.hpp"
#include "platform/threading/ui-thread.hpp"
#include "support/temp-directory.hpp"

namespace {

using namespace ember::win32;

/** 假的资源包：固定的条目与内容。 */
class FakeArchive final : public contracts::ResourceArchive {
 public:
  FakeArchive(std::vector<std::string> names, std::vector<std::uint8_t> content) : names_(std::move(names)), content_(std::move(content)) {}
  std::vector<std::string> names() const override { return names_; }
  std::optional<std::vector<std::uint8_t>> read(const std::string& name) const override {
    for (const auto& entry : names_) {
      if (entry == name) return content_;
    }
    return std::nullopt;
  }
  std::string fingerprint() const override { return "fake"; }

 private:
  std::vector<std::string> names_;
  std::vector<std::uint8_t> content_;
};

template <typename Condition>
bool pumpUntil(Condition condition, int timeoutMilliseconds = 15000) {
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMilliseconds);
  while (!condition()) {
    if (std::chrono::steady_clock::now() > deadline) return false;
    platform::UiThread::pumpMessages();
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  return true;
}

/** 本机服务加下载来源的场景：服务返回给定的包字节。 */
struct Scene {
  test::TempDirectory directory;
  platform::UiThread ui;
  std::vector<std::uint8_t> pack{0x50, 0x4B, 0x03, 0x04, 1, 2, 3};
  platform::LocalHttpServer server{[this](const std::string&) {
    platform::HttpResponse response;
    response.contentType = "application/zip";
    response.body = pack;
    return response;
  }};
  std::size_t openedWith{0};
  bool openerThrows{false};
  std::vector<std::string> archiveNames{"sb2000.rom"};

  Scene() { EXPECT_TRUE(server.start()); }

  contracts::ResourceArchiveOpener opener() {
    return [this](const unsigned char*, std::size_t size) -> std::unique_ptr<contracts::ResourceArchive> {
      openedWith = size;
      if (openerThrows) throw std::runtime_error("不是 zip");
      return std::make_unique<FakeArchive>(archiveNames, std::vector<std::uint8_t>{0xA5, 0x5A});
    };
  }

  infra::HttpRomArchive::Options options() {
    return infra::HttpRomArchive::Options{"http://127.0.0.1:" + std::to_string(server.port()) + "/roms.zip", directory.path() / "staging"};
  }

  /** 发起一次下载并等结果。 */
  contracts::RomArchiveResult fetch(infra::HttpRomArchive& source) {
    std::optional<contracts::RomArchiveResult> result;
    source.fetch([&result](const contracts::RomArchiveResult& value) { result = value; });
    EXPECT_TRUE(pumpUntil([&result] { return result.has_value(); }));
    return result.value_or(contracts::RomArchiveResult{});
  }
};

TEST(HttpRomArchive, DownloadsThroughTheInjectedOpenerAndUnpacksPlainRomsAndCardPaths) {
  Scene s;
  s.archiveNames = {"sb2000.rom", "notes.txt", "sub/cec.rom", "a../b.rom", "yuxing.rom",
                    "pec9588/cards/PB学习卡.rom", "bt686/cards/System V3.0.rom",
                    "pec9588/cards/../evil.rom", "../cards/x.rom", "pec9588/other/x.rom", "pec9588/cards/notes.txt"};
  infra::HttpRomArchive source(s.options(), s.ui, s.opener());
  const auto result = s.fetch(source);
  ASSERT_TRUE(result.ok) << result.error;
  EXPECT_EQ(s.openedWith, s.pack.size()) << "解包用的是下载到的字节，走注入的工厂";
  const std::filesystem::path unpacked = std::filesystem::path(result.directory);
  // 包根下合格的 .rom 与 <机型>/cards/ 下的扩展卡都解；其他子目录、上级目录与其他扩展名都不解
  EXPECT_TRUE(std::filesystem::exists(unpacked / "sb2000.rom"));
  EXPECT_TRUE(std::filesystem::exists(unpacked / "yuxing.rom"));
  EXPECT_TRUE(std::filesystem::exists(unpacked / "pec9588" / "cards" / "PB学习卡.rom"));
  EXPECT_TRUE(std::filesystem::exists(unpacked / "bt686" / "cards" / "System V3.0.rom"));
  EXPECT_FALSE(std::filesystem::exists(unpacked / "notes.txt"));
  EXPECT_FALSE(std::filesystem::exists(unpacked / "sub"));
  EXPECT_FALSE(std::filesystem::exists(unpacked / "pec9588" / "other"));
  EXPECT_FALSE(std::filesystem::exists(unpacked / "pec9588" / "cards" / "notes.txt"));
  {
    std::ifstream rom(unpacked / "sb2000.rom", std::ios::binary);
    const std::vector<std::uint8_t> content((std::istreambuf_iterator<char>(rom)), std::istreambuf_iterator<char>());
    EXPECT_EQ(content, (std::vector<std::uint8_t>{0xA5, 0x5A}));
  }
  source.discard();
  EXPECT_FALSE(std::filesystem::exists(s.directory.path() / "staging"));
}

TEST(HttpRomArchive, ABadPackFailsWithTheFormatError) {
  Scene s;
  s.openerThrows = true;
  infra::HttpRomArchive source(s.options(), s.ui, s.opener());
  const auto result = s.fetch(source);
  EXPECT_FALSE(result.ok);
  EXPECT_NE(result.error.find("格式不对"), std::string::npos) << result.error;
  EXPECT_TRUE(result.directory.empty());
}

TEST(HttpRomArchive, APackWithoutRomFilesFails) {
  Scene s;
  s.archiveNames = {"readme.txt"};
  infra::HttpRomArchive source(s.options(), s.ui, s.opener());
  const auto result = s.fetch(source);
  EXPECT_FALSE(result.ok);
  EXPECT_NE(result.error.find("没有 ROM"), std::string::npos) << result.error;
}

TEST(HttpRomArchive, PublishesIncreasingProgressEndingAtOneBeforeTheResult) {
  Scene s;
  infra::HttpRomArchive source(s.options(), s.ui, s.opener());
  std::vector<double> values;
  const auto stop = source.subscribeProgress([&values](double value) { values.push_back(value); });
  const auto result = s.fetch(source);
  ASSERT_TRUE(result.ok) << result.error;
  ASSERT_FALSE(values.empty());
  EXPECT_DOUBLE_EQ(values.back(), 1.0);
  EXPECT_TRUE(std::is_sorted(values.begin(), values.end()));
  stop();
}

}  // namespace