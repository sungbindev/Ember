/*
 * ------------------------------------------------------------------------
 * 名称：enes-package-test.cpp
 * 说明：游戏包编解码的测试：读写往返（含中文文件名）、条目数量与种类、目录与不安全文件名、
 *       大小上限、空文件与非 zip、生成时的名字检查。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-30
 * 备注：包用测试辅助的 makeEmap 现场生成（它可以故意写不合规的条目）。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <vector>

#include "../support/plugin-test-support.hpp"
#include "contracts/cartridges/cartridge-error.hpp"
#include "infra/cartridges/enes-package.hpp"
#include "shared/errors/core-error.hpp"

namespace {

namespace api = ember::contracts::cartridges;
using ember::infra::cartridges::EnesPackageCodec;
using ember::infra::cartridges::MAX_ENES_EMAP_BYTES;

/** 文本转字节。 */
std::vector<std::uint8_t> bytesOf(const std::string& text) { return std::vector<std::uint8_t>(text.begin(), text.end()); }

template <typename Call>
void expectError(Call&& call, std::string_view code) {
  try {
    call();
    FAIL() << "应当抛出异常：" << code;
  } catch (const ember::shared::CoreError& error) {
    EXPECT_EQ(error.code(), code) << error.what();
  }
}

TEST(EnesPackage, WritesAndReadsBackBothFilesIncludingNonAsciiNames) {
  const EnesPackageCodec codec;
  api::CartridgePackage package;
  package.nesName = "自制游戏.nes";
  package.nes = bytesOf("NES-CONTENT");
  package.emapName = "我的插件.emap";
  package.emap = bytesOf("EMAP-CONTENT");
  const auto bytes = codec.write(package);
  const auto read = codec.read(bytes);
  EXPECT_EQ(read.nesName, package.nesName);
  EXPECT_EQ(read.nes, package.nes);
  EXPECT_EQ(read.emapName, package.emapName);
  EXPECT_EQ(read.emap, package.emap);
}

TEST(EnesPackage, AcceptsUppercaseExtensions) {
  const auto bytes = ember::test::makeEmap({{"GAME.NES", "N"}, {"PLUGIN.EMAP", "P"}});
  const EnesPackageCodec codec;
  const auto read = codec.read(bytes);
  EXPECT_EQ(read.nesName, "GAME.NES");
  EXPECT_EQ(read.emapName, "PLUGIN.EMAP");
}

TEST(EnesPackage, RejectsWrongEntryCountsAndKinds) {
  const EnesPackageCodec codec;
  expectError([&] { static_cast<void>(codec.read(ember::test::makeEmap({{"game.nes", "N"}}))); }, api::ERROR_INVALID_PACKAGE);
  expectError([&] { static_cast<void>(codec.read(ember::test::makeEmap({{"game.nes", "N"}, {"plugin.emap", "P"}, {"readme.txt", "R"}}))); }, api::ERROR_INVALID_PACKAGE);
  expectError([&] { static_cast<void>(codec.read(ember::test::makeEmap({{"game.nes", "N"}, {"notes.txt", "T"}}))); }, api::ERROR_INVALID_PACKAGE);
  expectError([&] { static_cast<void>(codec.read(ember::test::makeEmap({{"a.nes", "A"}, {"b.nes", "B"}}))); }, api::ERROR_INVALID_PACKAGE);
  expectError([&] { static_cast<void>(codec.read(ember::test::makeEmap({{"a.emap", "A"}, {"b.emap", "B"}}))); }, api::ERROR_INVALID_PACKAGE);
}

TEST(EnesPackage, RejectsDirectoriesUnsafeNamesEmptyFilesAndNonZip) {
  const EnesPackageCodec codec;
  expectError([&] { static_cast<void>(codec.read(ember::test::makeEmap({{"sub/game.nes", "N"}, {"plugin.emap", "P"}}))); }, api::ERROR_INVALID_PACKAGE);
  expectError([&] { static_cast<void>(codec.read(ember::test::makeEmap({{"../game.nes", "N"}, {"plugin.emap", "P"}}))); }, api::ERROR_INVALID_PACKAGE);
  expectError([&] { static_cast<void>(codec.read(ember::test::makeEmap({{"C:\\game.nes", "N"}, {"plugin.emap", "P"}}))); }, api::ERROR_INVALID_PACKAGE);
  expectError([&] { static_cast<void>(codec.read(ember::test::makeEmap({{"dir/", ""}, {"game.nes", "N"}, {"plugin.emap", "P"}}))); }, api::ERROR_INVALID_PACKAGE);
  expectError([&] { static_cast<void>(codec.read(std::vector<std::uint8_t>{})); }, api::ERROR_INVALID_PACKAGE);
  expectError([&] { static_cast<void>(codec.read(bytesOf("not a zip"))); }, api::ERROR_INVALID_PACKAGE);
}

TEST(EnesPackage, WriteChecksNamesAndSizes) {
  const EnesPackageCodec codec;
  api::CartridgePackage package;
  package.nesName = "game.nes";
  package.nes = bytesOf("N");
  package.emapName = "plugin.emap";
  package.emap = bytesOf("P");
  package.nesName = "sub/game.nes";
  expectError([&] { static_cast<void>(codec.write(package)); }, api::ERROR_INVALID_PACKAGE);
  package.nesName = "game.zip";
  expectError([&] { static_cast<void>(codec.write(package)); }, api::ERROR_INVALID_PACKAGE);
  package.nesName = "game.nes";
  package.emapName = "plugin.zip";
  expectError([&] { static_cast<void>(codec.write(package)); }, api::ERROR_INVALID_PACKAGE);
  package.emapName = "plugin.emap";
  package.emap.assign(MAX_ENES_EMAP_BYTES + 1, 0);
  expectError([&] { static_cast<void>(codec.write(package)); }, api::ERROR_INVALID_PACKAGE);
}

}  // namespace