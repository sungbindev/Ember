/*
 * ------------------------------------------------------------------------
 * 名称：zmodem-receiver-test.cpp
 * 说明：ZMODEM 接收方的测试：用按软件上载字节流生成的发送器核对文件内容、应答点的 ZACK、ZEOF 之后的两个 ZRINIT、ZFIN 的回复与各种出错。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <cstdio>
#include <string>
#include <vector>

#include "support/software-zmodem.hpp"
#include "transfer/zmodem-receiver.hpp"

namespace {

using namespace ember::exchange;
using namespace ember::exchange::test::software;

std::vector<std::uint8_t> patterned(std::size_t size) {
  std::vector<std::uint8_t> data(size);
  for (std::size_t index = 0; index < size; ++index) data[index] = static_cast<std::uint8_t>(index * 7 + 3);
  return data;
}

std::string text(const std::vector<std::uint8_t>& bytes) { return std::string(bytes.begin(), bytes.end()); }

TEST(ZmodemReceiver, TheFirstReplyIsTheZrinitTheSoftwareExpects) {
  ZmodemReceiver receiver(1000);
  EXPECT_FALSE(receiver.started());
  EXPECT_EQ(text(receiver.start()), "**\x18" "B0100000000aa51\r\n\x11");
  EXPECT_TRUE(receiver.started());
}

TEST(ZmodemReceiver, AFileOfEverySizeArrivesIntactWithAcksAtTheAnswerPoints) {
  for (const std::size_t size : {1U, 100U, 1023U, 1024U, 1025U, 3908U, 5000U}) {
    const std::vector<std::uint8_t> data = patterned(size);
    ZmodemReceiver receiver(470000);
    (void)receiver.start();
    const std::vector<std::uint8_t> reply = runUpload(
        uploadSteps("YXNET.EXE", data), [&](const std::vector<std::uint8_t>& bytes) { return receiver.feed(bytes); }, [&] { return receiver.tick(); });
    EXPECT_TRUE(receiver.succeeded()) << size;
    EXPECT_EQ(receiver.name(), "YXNET.EXE");
    EXPECT_EQ(receiver.data(), data) << size;
    const std::string replies = text(reply);
    EXPECT_NE(replies.find("**\x18" "B0900000000a87c\r\n\x11"), std::string::npos) << "ZFILE 之后回 ZRPOS 0";
    EXPECT_NE(replies.find("**\x18" "B0800000000022d\r\n"), std::string::npos) << "ZFIN 的回复";
    EXPECT_EQ(replies.find("**\x18" "B0800000000022d\r\n\x11"), std::string::npos) << "ZFIN 的回复不带 XON";
  }
}

TEST(ZmodemReceiver, ZeofIsAnsweredByTwoZrinitAfterAQuietPeriodAndZacksFollowTheQuietRule) {
  const std::vector<std::uint8_t> data = patterned(3908);
  ZmodemReceiver receiver(470000);
  (void)receiver.start();
  const std::vector<Step> steps = uploadSteps("a.bin", data);
  ASSERT_GE(steps.size(), 6U);
  EXPECT_EQ(text(receiver.feed(steps[0].bytes)), "**\x18" "B0900000000a87c\r\n\x11");
  // 第 2、3、4 个子包之后各一个应答点（ZACK），位置是累计收到的字节数
  const std::size_t positions[3] = {2048, 3072, 3908};
  for (int point = 0; point < 3; ++point) {
    EXPECT_TRUE(receiver.feed(steps[1 + point].bytes).empty()) << "收到子包不马上回";
    for (int block = 0; block < 19; ++block) EXPECT_TRUE(receiver.tick().empty()) << block;
    const std::string ack = text(receiver.tick());
    char prefix[16];
    std::snprintf(prefix, sizeof prefix, "**\x18" "B03%02x%02x%02x%02x", static_cast<unsigned>(positions[point] & 0xFF), static_cast<unsigned>((positions[point] >> 8) & 0xFF), static_cast<unsigned>((positions[point] >> 16) & 0xFF), static_cast<unsigned>((positions[point] >> 24) & 0xFF));
    EXPECT_EQ(ack.rfind(prefix, 0), 0U) << "静默约 0.4 秒后回 ZACK，位置 " << positions[point] << "：" << ack;
    EXPECT_TRUE(receiver.tick().empty()) << "只回一次";
  }
  // ZEOF 之后静默等待，连发两个 ZRINIT
  EXPECT_TRUE(receiver.feed(steps[4].bytes).empty());
  for (int block = 0; block < 19; ++block) EXPECT_TRUE(receiver.tick().empty()) << block;
  const std::vector<std::uint8_t> zrinit = receiver.tick();
  EXPECT_EQ(countHexHeaders(zrinit), 2) << "ZEOF 之后静默等待，连发两个 ZRINIT";
  EXPECT_EQ(text(zrinit).substr(0, 21), "**\x18" "B0100000000aa51\r\n\x11");
}

TEST(ZmodemReceiver, NoZackIsSentWhileTheSenderKeepsStreaming) {
  const std::vector<std::uint8_t> data = patterned(3908);
  ZmodemReceiver receiver(470000);
  (void)receiver.start();
  const std::vector<Step> steps = uploadSteps("a.bin", data);
  (void)receiver.feed(steps[0].bytes);
  // 发送方不停：每块之间都有字节，静默计数到不了 0.4 秒，不该回 ZACK
  for (std::size_t i = 1; i + 1 < steps.size(); ++i) {
    (void)receiver.feed(steps[i].bytes);
    for (int block = 0; block < 10; ++block) EXPECT_TRUE(receiver.tick().empty());
  }
}

TEST(ZmodemReceiver, ABadCrcOrAnOversizedFileOrSilenceMakesItGiveUpWithAZferr) {
  const std::vector<std::uint8_t> data = patterned(2000);
  {
    ZmodemReceiver receiver(470000);
    (void)receiver.start();
    std::vector<Step> steps = uploadSteps("bad.bin", data);
    (void)receiver.feed(steps[0].bytes);
    steps[1].bytes[10] ^= 0x01;
    const std::string reply = text(receiver.feed(steps[1].bytes));
    EXPECT_TRUE(receiver.finished());
    EXPECT_FALSE(receiver.succeeded());
    EXPECT_NE(reply.find("**\x18" "B0c"), std::string::npos) << "回 ZFERR（类型 0c）";
  }
  {
    ZmodemReceiver receiver(1000);
    (void)receiver.start();
    (void)receiver.feed(uploadSteps("big.bin", data)[0].bytes);
    EXPECT_TRUE(receiver.finished());
    EXPECT_FALSE(receiver.succeeded());
  }
  {
    ZmodemReceiver receiver(470000);
    (void)receiver.start();
    for (int block = 0; block < 1500 && !receiver.finished(); ++block) (void)receiver.tick();
    EXPECT_FALSE(receiver.finished());
    (void)receiver.tick();
    EXPECT_TRUE(receiver.finished()) << "30 秒没有字节就放弃";
    EXPECT_FALSE(receiver.succeeded());
  }
}

TEST(ZmodemReceiver, TheZfinReplyWaitsForTheFramesTrailingXon) {
  const std::vector<std::uint8_t> data = patterned(10);
  ZmodemReceiver receiver(470000);
  (void)receiver.start();
  const std::vector<Step> steps = uploadSteps("a.bin", data);
  // 走到 ZFIN 步：先只喂头 18 字节加 \r\n（不含收尾 XON），主机不应立刻回 ZFIN
  const std::vector<std::uint8_t>& zfinFrame = steps[steps.size() - 2].bytes;
  ASSERT_GE(zfinFrame.size(), 21U);
  for (std::size_t i = 0; i + 1 < steps.size() - 2; ++i) (void)receiver.feed(steps[i].bytes);
  // 推进到 ZEOF 的双 ZRINIT 被读走（这里直接喂到 ZFIN 前一步即可，状态机在 Header）
  const std::vector<std::uint8_t> withoutXon(zfinFrame.begin(), zfinFrame.begin() + 20);
  EXPECT_TRUE(receiver.feed(withoutXon).empty()) << "收尾 XON 没到不回 ZFIN";
  const std::vector<std::uint8_t> xon(1, 0x11);
  const std::string reply = text(receiver.feed(xon));
  EXPECT_EQ(reply, "**\x18" "B0800000000022d\r\n") << "XON 到齐才回 ZFIN（不带 XON）";
}

TEST(ZmodemReceiver, PathsInTheFileNameAreStripped) {
  ZmodemReceiver receiver(470000);
  (void)receiver.start();
  const std::vector<std::uint8_t> data = patterned(10);
  (void)runUpload(
      uploadSteps("..\\..\\x\\evil.txt", data), [&](const std::vector<std::uint8_t>& bytes) { return receiver.feed(bytes); }, [&] { return receiver.tick(); });
  EXPECT_TRUE(receiver.succeeded());
  EXPECT_EQ(receiver.name(), "evil.txt");
}

}  // namespace
