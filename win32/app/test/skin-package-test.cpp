/*
 * ------------------------------------------------------------------------
 * 名称：skin-package-test.cpp
 * 说明：电视皮肤包编码与解码的测试：打包再解包得到同样的皮肤、包里只有 skin.json 与图片、
 *       配置里没有标识，以及各种不合格的包（不是 zip、缺文件、配置不对、图片名带路径、
 *       图片过大）都被拒绝并给出说明。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-13
 * 备注：不合格的包用测试用的 zip 生成器（support/zip-builder.hpp）拼出。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

#include "infra/resources/zip-archive.hpp"
#include "infra/skins/zip-skin-package.hpp"
#include "support/zip-builder.hpp"

namespace ember::win32 {
namespace {

shared::SkinConfig sampleConfig() {
  shared::SkinConfig config = shared::defaultSkinConfig("u-abc", "朋友的电视", "image.png", 400, 300);
  config.led.enabled = true;
  config.led.shape = shared::SkinLedShape::Square;
  config.led.color = shared::SkinLedColor::Orange;
  config.led.centerX = 0.7;
  config.led.centerY = 0.9;
  config.led.width = 0.03;
  config.led.height = 0.02;
  config.screenRadius = 0.1;
  return config;
}

std::vector<std::uint8_t> sampleImage() { return {0x89, 'P', 'N', 'G', 1, 2, 3, 4, 5}; }

std::string validJson(const std::string& image = "image.png") {
  shared::SkinConfig config = sampleConfig();
  config.image = image;
  return shared::skinConfigToJson(config).dump();
}

bool unpackZip(const std::vector<std::pair<std::string, std::string>>& entries, contracts::SkinPackageContent& content, std::string& error) {
  const std::vector<unsigned char> zip = test::makeZip(entries);
  infra::ZipSkinPackageCodec codec;
  return codec.unpack(zip.data(), zip.size(), content, error);
}

TEST(SkinPackage, PackingThenUnpackingGivesTheSameSkin) {
  infra::ZipSkinPackageCodec codec;
  std::string error;
  const auto packed = codec.pack(sampleConfig(), sampleImage(), error);
  ASSERT_TRUE(packed.has_value()) << error;
  contracts::SkinPackageContent content;
  ASSERT_TRUE(codec.unpack(packed->data(), packed->size(), content, error)) << error;
  // 配置里的小数只保留到 skin.json 的精度，所以与“写成 skin.json 再读回”的结果比
  const auto expected = shared::parseSkinConfig(shared::skinConfigToJson(sampleConfig()), "package");
  ASSERT_TRUE(expected.has_value());
  EXPECT_EQ(content.config, *expected);
  EXPECT_EQ(content.config.name, "朋友的电视");
  EXPECT_EQ(content.config.led.color, shared::SkinLedColor::Orange);
  EXPECT_EQ(content.image, sampleImage());
}

TEST(SkinPackage, ThePackHoldsOnlyTheConfigAndTheImageAndNoId) {
  infra::ZipSkinPackageCodec codec;
  std::string error;
  const auto packed = codec.pack(sampleConfig(), sampleImage(), error);
  ASSERT_TRUE(packed.has_value());
  const infra::ZipArchive archive(packed->data(), packed->size());
  std::vector<std::string> names = archive.names();
  std::sort(names.begin(), names.end());
  EXPECT_EQ(names, (std::vector<std::string>{"image.png", "skin.json"}));
  const auto json = archive.read("skin.json");
  ASSERT_TRUE(json.has_value());
  const nlohmann::json parsed = nlohmann::json::parse(json->begin(), json->end());
  EXPECT_FALSE(parsed.contains("id")) << "标识是各人电脑上自己的，不写进包里";
  EXPECT_EQ(parsed["name"], "朋友的电视");
}

TEST(SkinPackage, ExtraEntriesInThePackAreIgnored) {
  contracts::SkinPackageContent content;
  std::string error;
  ASSERT_TRUE(unpackZip({{"readme.txt", "hello"}, {"skin.json", validJson()}, {"image.png", "PNGDATA"}}, content, error)) << error;
  EXPECT_EQ(content.image, (std::vector<std::uint8_t>{'P', 'N', 'G', 'D', 'A', 'T', 'A'}));
}

TEST(SkinPackage, ThingsThatAreNotAValidPackAreRejectedWithAnExplanation) {
  contracts::SkinPackageContent content;
  std::string error;
  infra::ZipSkinPackageCodec codec;
  const std::vector<std::uint8_t> garbage{1, 2, 3, 4};
  EXPECT_FALSE(codec.unpack(garbage.data(), garbage.size(), content, error));
  EXPECT_EQ(error, "这不是有效的皮肤包，或文件已损坏");

  EXPECT_FALSE(unpackZip({{"image.png", "x"}}, content, error)) << "缺 skin.json";
  EXPECT_FALSE(unpackZip({{"skin.json", validJson()}}, content, error)) << "缺图片";
  EXPECT_FALSE(unpackZip({{"skin.json", "{not json"}, {"image.png", "x"}}, content, error));
  EXPECT_FALSE(unpackZip({{"skin.json", "{\"name\":\"a\"}"}, {"image.png", "x"}}, content, error)) << "缺屏幕区域";
  EXPECT_FALSE(unpackZip({{"skin.json", validJson()}, {"image.png", ""}}, content, error)) << "图片是空的";
}

TEST(SkinPackage, AnImageNameThatPointsOutsideThePackIsRejected) {
  contracts::SkinPackageContent content;
  std::string error;
  EXPECT_FALSE(unpackZip({{"skin.json", validJson("../evil.png")}, {"../evil.png", "x"}}, content, error));
  EXPECT_FALSE(unpackZip({{"skin.json", validJson("C:\\evil.png")}, {"C:\\evil.png", "x"}}, content, error));
  EXPECT_FALSE(unpackZip({{"skin.json", validJson("run.exe")}, {"run.exe", "x"}}, content, error)) << "不是支持的图片格式";
}

TEST(SkinPackage, ATooLargeImageOrConfigIsRejected) {
  contracts::SkinPackageContent content;
  std::string error;
  const std::string huge(static_cast<std::size_t>(shared::kSkinMaxImageBytes) + 1, '\0');
  EXPECT_FALSE(unpackZip({{"skin.json", validJson()}, {"image.png", huge}}, content, error));
  const std::string bigConfig = std::string(static_cast<std::size_t>(shared::kSkinMaxConfigBytes) + 1, ' ') + validJson();
  EXPECT_FALSE(unpackZip({{"skin.json", bigConfig}, {"image.png", "x"}}, content, error));
}

}  // namespace
}  // namespace ember::win32
