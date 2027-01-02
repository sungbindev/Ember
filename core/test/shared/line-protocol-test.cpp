/*
 * ------------------------------------------------------------------------
 * 名称：line-protocol-test.cpp
 * 说明：电话线协议的测试：各种消息的编码与解码、按字节喂入时的分帧、不合格消息使分帧失败。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：无
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

#include "shared/phone-line/line-protocol.hpp"

namespace {

namespace proto = ember::shared::phoneline;

TEST(LineProtocol, EveryMessageRoundTrips) {
  proto::FrameReader reader;
  const std::int16_t samples[3] = {-1, 0, 32767};
  for (const auto& bytes : {proto::makeRegister(), proto::makeRegisterResult(false, "", "没有这个号码"), proto::makeRegisterResult(true, "8001", ""), proto::makeAudio(samples), proto::makeHook(true, 123456789012ULL), proto::makeRing(true)}) {
    reader.feed(bytes);
  }
  const auto registration = reader.next();
  ASSERT_TRUE(registration.has_value());
  EXPECT_EQ(registration->type, proto::MessageType::Register);
  const auto info = proto::parseRegister(registration->payload);
  ASSERT_TRUE(info.has_value());
  EXPECT_EQ(info->version, proto::PROTOCOL_VERSION);

  const auto rejected = proto::parseRegisterResult(reader.next()->payload);
  ASSERT_TRUE(rejected.has_value());
  EXPECT_FALSE(rejected->accepted);
  EXPECT_TRUE(rejected->number.empty());
  EXPECT_EQ(rejected->reason, "没有这个号码");

  const auto accepted = proto::parseRegisterResult(reader.next()->payload);
  ASSERT_TRUE(accepted.has_value());
  EXPECT_TRUE(accepted->accepted);
  EXPECT_EQ(accepted->number, "8001");
  EXPECT_TRUE(accepted->reason.empty());

  const auto audio = proto::parseAudio(reader.next()->payload);
  ASSERT_TRUE(audio.has_value());
  EXPECT_EQ(audio->samples, (std::vector<std::int16_t>{-1, 0, 32767}));
  EXPECT_FALSE(audio->repeated);

  const auto hook = proto::parseHook(reader.next()->payload);
  ASSERT_TRUE(hook.has_value());
  EXPECT_TRUE(hook->offHook);
  EXPECT_EQ(hook->position, 123456789012ULL);

  EXPECT_EQ(proto::parseRing(reader.next()->payload), std::optional<bool>(true));
  EXPECT_FALSE(reader.next().has_value());
  EXPECT_FALSE(reader.failed());
}

TEST(LineProtocol, RepeatedAudioBlocksRoundTripWithTheirFlag) {
  const std::int16_t samples[2] = {7, -8};
  proto::FrameReader reader;
  reader.feed(proto::makeAudio(samples, true));
  const auto audio = proto::parseAudio(reader.next()->payload);
  ASSERT_TRUE(audio.has_value());
  EXPECT_TRUE(audio->repeated);
  EXPECT_EQ(audio->samples, (std::vector<std::int16_t>{7, -8}));
}

TEST(LineProtocol, MessagesFedOneByteAtATimeAreReassembled) {
  const auto bytes = proto::makeRegisterResult(true, "1234", "");
  proto::FrameReader reader;
  for (std::size_t index = 0; index + 1 < bytes.size(); ++index) {
    reader.feed(std::span<const std::uint8_t>(&bytes[index], 1));
    EXPECT_FALSE(reader.next().has_value()) << "还没收齐";
  }
  reader.feed(std::span<const std::uint8_t>(&bytes.back(), 1));
  EXPECT_TRUE(reader.next().has_value());
}

TEST(LineProtocol, AnUnknownTypeOrAnOversizeLengthFailsTheReader) {
  proto::FrameReader unknown;
  const std::uint8_t bad[3] = {99, 0, 0};
  unknown.feed(bad);
  EXPECT_FALSE(unknown.next().has_value());
  EXPECT_TRUE(unknown.failed());

  proto::FrameReader oversize;
  const std::uint8_t huge[3] = {static_cast<std::uint8_t>(proto::MessageType::Audio), 0xFF, 0xFF};
  oversize.feed(huge);
  EXPECT_FALSE(oversize.next().has_value());
  EXPECT_TRUE(oversize.failed());
}

TEST(LineProtocol, MalformedPayloadsAreRejectedByTheParsers) {
  EXPECT_FALSE(proto::parseAudio(std::vector<std::uint8_t>{1, 2}).has_value()) << "标志加采样至少 3 字节";
  EXPECT_FALSE(proto::parseAudio(std::vector<std::uint8_t>{0, 1, 2, 3}).has_value()) << "采样是 2 字节";
  EXPECT_FALSE(proto::parseHook(std::vector<std::uint8_t>{1, 2}).has_value());
  EXPECT_FALSE(proto::parseRegister(std::vector<std::uint8_t>{1, 2}).has_value()) << "登记只有版本一个字节";
  EXPECT_FALSE(proto::parseRegisterResult(std::vector<std::uint8_t>{1, 5, '8'}).has_value()) << "号码长度与内容不符";
  EXPECT_FALSE(proto::parseRing(std::vector<std::uint8_t>{}).has_value());
}

TEST(LineProtocol, NumbersAreOneToSixteenDigits) {
  EXPECT_TRUE(proto::validNumber("68571133"));
  EXPECT_TRUE(proto::validNumber("1234567890123456"));
  EXPECT_FALSE(proto::validNumber(""));
  EXPECT_FALSE(proto::validNumber("12345678901234567"));
  EXPECT_FALSE(proto::validNumber("12a4"));
}

}  // namespace
