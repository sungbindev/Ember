/*
 * ------------------------------------------------------------------------
 * 名称：ips-patch-test.cpp
 * 说明：IPS 补丁的测试：生成与应用的往返、相同内容不生成、游程记录的应用、
 *       不合格式与越界的拒绝、偏移撞上 EOF 三个字节时绕开。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-31
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

#include "shared/patches/ips-patch.hpp"

namespace {

using ember::shared::applyIpsPatch;
using ember::shared::createIpsPatch;

TEST(IpsPatch, IdenticalContentProducesNoPatch) {
  const std::vector<std::uint8_t> bytes(1024, 0x5A);
  EXPECT_TRUE(createIpsPatch(bytes, bytes).empty());
}

TEST(IpsPatch, ScatteredDifferencesRoundTrip) {
  std::vector<std::uint8_t> original(70000);
  for (std::size_t index = 0; index < original.size(); ++index) original[index] = static_cast<std::uint8_t>(index * 3);
  std::vector<std::uint8_t> modified = original;
  modified[0] ^= 0xFF;
  modified[100] ^= 0xFF;
  modified[105] ^= 0xFF;
  modified[65535] ^= 0xFF;
  modified[69999] ^= 0xFF;
  const std::vector<std::uint8_t> patch = createIpsPatch(original, modified);
  ASSERT_FALSE(patch.empty());
  const auto restored = applyIpsPatch(original, patch);
  ASSERT_TRUE(restored.has_value());
  EXPECT_EQ(*restored, modified);
}

TEST(IpsPatch, ALongDifferentRunIsSplitIntoRecords) {
  const std::vector<std::uint8_t> original(200000, 0);
  std::vector<std::uint8_t> modified(200000, 0xFF);
  const std::vector<std::uint8_t> patch = createIpsPatch(original, modified);
  const auto restored = applyIpsPatch(original, patch);
  ASSERT_TRUE(restored.has_value());
  EXPECT_EQ(*restored, modified);
}

TEST(IpsPatch, RunLengthRecordsFromOtherToolsAreApplied) {
  const std::vector<std::uint8_t> original(64, 0);
  /* PATCH + 游程记录（偏移 8、次数 16、值 $AB）+ 普通记录（偏移 40、2 字节）+ EOF。 */
  const std::vector<std::uint8_t> patch{'P', 'A', 'T', 'C', 'H', 0, 0, 8, 0, 16, 0xAB, 0, 0, 40, 0, 2, 1, 2, 'E', 'O', 'F'};
  const auto restored = applyIpsPatch(original, patch);
  ASSERT_TRUE(restored.has_value());
  for (std::size_t index = 8; index < 24; ++index) EXPECT_EQ((*restored)[index], 0xAB);
  EXPECT_EQ((*restored)[40], 1);
  EXPECT_EQ((*restored)[41], 2);
  EXPECT_EQ((*restored)[0], 0);
}

TEST(IpsPatch, MalformedOrOutOfBoundsPatchesAreRejected) {
  const std::vector<std::uint8_t> original(32, 0);
  const std::vector<std::uint8_t> empty;
  const std::vector<std::uint8_t> noEof{'P', 'A', 'T', 'C', 'H', 'E', 'O'};
  EXPECT_FALSE(applyIpsPatch(original, empty).has_value());
  EXPECT_FALSE(applyIpsPatch(original, noEof).has_value()) << "没有结尾的 EOF";
  const std::vector<std::uint8_t> beyond{'P', 'A', 'T', 'C', 'H', 0, 0, 30, 0, 8, 1, 2, 3, 4, 5, 6, 7, 8, 'E', 'O', 'F'};
  EXPECT_FALSE(applyIpsPatch(original, beyond).has_value()) << "记录越过原文末尾";
}

TEST(IpsPatch, ARecordAtTheEofOffsetMovesBackOneByte) {
  constexpr std::size_t EOF_OFFSET = 0x454F46;
  std::vector<std::uint8_t> original(EOF_OFFSET + 16, 0);
  std::vector<std::uint8_t> modified = original;
  modified[EOF_OFFSET] = 0x99;
  const std::vector<std::uint8_t> patch = createIpsPatch(original, modified);
  ASSERT_FALSE(patch.empty());
  ASSERT_GE(patch.size(), 8U);
  EXPECT_FALSE(patch[5] == 'E' && patch[6] == 'O' && patch[7] == 'F') << "记录偏移不能等于 EOF 的三个字节";
  const auto restored = applyIpsPatch(original, patch);
  ASSERT_TRUE(restored.has_value());
  EXPECT_EQ(*restored, modified);
}

TEST(IpsPatch, DifferentSizesProduceNoPatch) {
  const std::vector<std::uint8_t> a(16, 0);
  const std::vector<std::uint8_t> b(32, 0);
  EXPECT_TRUE(createIpsPatch(a, b).empty());
}

}  // namespace