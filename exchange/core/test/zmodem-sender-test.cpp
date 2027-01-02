/*
 * ------------------------------------------------------------------------
 * 名称：zmodem-sender-test.cpp
 * 说明：ZMODEM 发送方的测试：CRC 与头的常量取自上网软件的实测（machines/yuxing/README.md 第 4.6 节），整个传输用标准接收方核对文件内容、转义与每个 CRC。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "support/zmodem-receiver.hpp"
#include "transfer/zmodem-sender.hpp"

namespace {

using ember::exchange::ZmodemSender;
using ember::exchange::zmodemCrc16;
using ember::exchange::test::ZmodemReceiver;

std::vector<std::uint8_t> patterned(std::size_t size) {
  std::vector<std::uint8_t> data(size);
  for (std::size_t index = 0; index < size; ++index) data[index] = static_cast<std::uint8_t>((index * 7 + 3) & 0xFF);
  return data;
}

/** 让发送方与接收方对话直到发送方结束。 */
void transfer(ZmodemSender& sender, ZmodemReceiver& receiver) {
  std::vector<std::uint8_t> toSender = ZmodemReceiver::initialRequest();
  for (int round = 0; round < 20000 && !sender.finished(); ++round) {
    std::vector<std::uint8_t> out = sender.feed(toSender);
    toSender.clear();
    const std::vector<std::uint8_t> more = sender.produce(0);
    out.insert(out.end(), more.begin(), more.end());
    if (!out.empty()) toSender = receiver.feed(out);
  }
}

TEST(ZmodemSender, TheCrcMatchesTheHeadersTheSoftwareSends) {
  EXPECT_EQ(zmodemCrc16(std::vector<std::uint8_t>{0x01, 0, 0, 0, 0}), 0xAA51) << "ZRINIT";
  EXPECT_EQ(zmodemCrc16(std::vector<std::uint8_t>{0x09, 0, 0, 0, 0}), 0xA87C) << "ZRPOS 位置 0";
  EXPECT_EQ(zmodemCrc16(std::vector<std::uint8_t>{0x08, 0, 0, 0, 0}), 0x022D) << "ZFIN";
  EXPECT_EQ(zmodemCrc16(std::vector<std::uint8_t>{0x04, 0, 0, 0, 1}), 0x9927) << "ZFILE 二进制头，标志 00 00 00 01";
}

TEST(ZmodemSender, AFileOfEverySizeArrivesIntactThroughTheStandardReceiver) {
  for (const std::size_t size : {0U, 1U, 100U, 1023U, 1024U, 1025U, 3908U, 5000U}) {
    const std::vector<std::uint8_t> data = patterned(size);
    ZmodemSender sender("test.bin", data);
    ZmodemReceiver receiver;
    transfer(sender, receiver);
    EXPECT_TRUE(sender.succeeded()) << size;
    EXPECT_FALSE(receiver.crcError) << size;
    EXPECT_EQ(receiver.name, "test.bin");
    EXPECT_EQ(receiver.declaredSize, size);
    EXPECT_EQ(receiver.file, data) << size;
    EXPECT_TRUE(receiver.sawOO) << "最后送 OO";
  }
}

TEST(ZmodemSender, EveryByteValueSurvivesTheEscaping) {
  std::vector<std::uint8_t> data;
  for (int round = 0; round < 8; ++round) {
    for (int value = 0; value < 256; ++value) data.push_back(static_cast<std::uint8_t>(value));
  }
  ZmodemSender sender("all.bin", data);
  ZmodemReceiver receiver;
  transfer(sender, receiver);
  EXPECT_TRUE(sender.succeeded());
  EXPECT_FALSE(receiver.crcError);
  EXPECT_EQ(receiver.file, data);
}

TEST(ZmodemSender, ARepositionRequestResendsFromThatPosition) {
  const std::vector<std::uint8_t> data = patterned(3000);
  ZmodemSender sender("again.bin", data);
  ZmodemReceiver receiver;
  receiver.rewindTo = 1024;
  transfer(sender, receiver);
  EXPECT_TRUE(receiver.rewound);
  EXPECT_TRUE(sender.succeeded());
  EXPECT_FALSE(receiver.crcError);
  EXPECT_EQ(receiver.file, data);
}

TEST(ZmodemSender, DataIsHeldBackWhileTheLineStillHasABacklog) {
  ZmodemSender sender("big.bin", patterned(4000));
  ZmodemReceiver receiver;
  std::vector<std::uint8_t> out = sender.feed(ZmodemReceiver::initialRequest());
  for (int round = 0; round < 3; ++round) {
    out = receiver.feed(out);
    out = sender.feed(out);
  }
  EXPECT_TRUE(sender.produce(100000).empty()) << "线路上排着一大堆就先不送";
  EXPECT_FALSE(sender.produce(0).empty());
}

TEST(ZmodemSender, WithoutAFileTheReceiverIsToldToQuitWithCanBytes) {
  ZmodemSender sender = ZmodemSender::aborting();
  EXPECT_TRUE(sender.produce(0).empty()) << "接收器开口之前什么都不送";
  (void)sender.feed(ZmodemReceiver::initialRequest());
  (void)sender.feed(std::vector<std::uint8_t>{'\r'});
  const std::vector<std::uint8_t> out = sender.feed(ZmodemReceiver::zrinit());
  EXPECT_TRUE(sender.finished());
  EXPECT_FALSE(sender.succeeded());
  ASSERT_GE(out.size(), 16U);
  for (std::size_t index = 0; index < 8; ++index) EXPECT_EQ(out[index], 0x18);
  for (std::size_t index = 8; index < 16; ++index) EXPECT_EQ(out[index], 0x08);
}

TEST(ZmodemSender, CanBytesFromTheReceiverEndTheTransferAsAFailure) {
  ZmodemSender sender("x.bin", patterned(10));
  (void)sender.feed(ZmodemReceiver::initialRequest());
  (void)sender.feed(std::vector<std::uint8_t>{'\r'});
  (void)sender.feed(std::vector<std::uint8_t>(5, 0x18));
  EXPECT_TRUE(sender.finished());
  EXPECT_FALSE(sender.succeeded());
}

TEST(ZmodemSender, ASilentReceiverIsGivenUpOnAfterThirtySeconds) {
  ZmodemSender sender("x.bin", patterned(10));
  (void)sender.feed(ZmodemReceiver::initialRequest());
  (void)sender.feed(std::vector<std::uint8_t>{'\r'});
  std::vector<std::uint8_t> last;
  int requests = 0;
  for (int block = 0; block < 1500 && !sender.finished(); ++block) {
    last = sender.produce(0);
    if (!last.empty() && last[0] == '*') ++requests;
  }
  EXPECT_TRUE(sender.finished());
  EXPECT_FALSE(sender.succeeded());
  EXPECT_GE(requests, 5) << "等 ZRINIT 时每 3 秒发一次 ZRQINIT";
}

}  // namespace
