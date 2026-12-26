/*
 * ------------------------------------------------------------------------
 * 名称：image-decoder-test.cpp
 * 说明：图片解码的测试：用内存里手工拼的 BMP 检查像素顺序（RGBA、
 *       不透明）、过大的图片按最大边长缩小并保持比例、
 *       不是图片的内容与空内容解码失败并给出说明、失败时不改动传入的图片。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-13
 * 备注：解码用系统自带的图像组件，测试在 Windows 上直接运行。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

#include "infra/skins/wic-image-decoder.hpp"
#include "platform/image/image-decoder.hpp"

namespace ember::win32 {
namespace {

void put16(std::vector<std::uint8_t>& bytes, std::uint16_t value) {
  bytes.push_back(static_cast<std::uint8_t>(value & 0xFF));
  bytes.push_back(static_cast<std::uint8_t>(value >> 8));
}

void put32(std::vector<std::uint8_t>& bytes, std::uint32_t value) {
  put16(bytes, static_cast<std::uint16_t>(value & 0xFFFF));
  put16(bytes, static_cast<std::uint16_t>(value >> 16));
}

/** 拼一个 24 位的 BMP：像素按行从上到下给出，每个是 0xRRGGBB。 */
std::vector<std::uint8_t> makeBmp(int width, int height, const std::vector<std::uint32_t>& topDownPixels) {
  const int rowBytes = ((width * 3 + 3) / 4) * 4;
  const std::uint32_t dataSize = static_cast<std::uint32_t>(rowBytes * height);
  std::vector<std::uint8_t> bytes = {'B', 'M'};
  put32(bytes, 54 + dataSize);
  put32(bytes, 0);
  put32(bytes, 54);
  put32(bytes, 40);
  put32(bytes, static_cast<std::uint32_t>(width));
  put32(bytes, static_cast<std::uint32_t>(height));
  put16(bytes, 1);
  put16(bytes, 24);
  put32(bytes, 0);
  put32(bytes, dataSize);
  put32(bytes, 2835);
  put32(bytes, 2835);
  put32(bytes, 0);
  put32(bytes, 0);
  // BMP 的行是从下往上存的，每个像素是 B、G、R
  for (int row = height - 1; row >= 0; --row) {
    int written = 0;
    for (int column = 0; column < width; ++column) {
      const std::uint32_t pixel = topDownPixels[static_cast<std::size_t>(row) * static_cast<std::size_t>(width) + static_cast<std::size_t>(column)];
      bytes.push_back(static_cast<std::uint8_t>(pixel & 0xFF));
      bytes.push_back(static_cast<std::uint8_t>((pixel >> 8) & 0xFF));
      bytes.push_back(static_cast<std::uint8_t>((pixel >> 16) & 0xFF));
      written += 3;
    }
    while (written < rowBytes) {
      bytes.push_back(0);
      ++written;
    }
  }
  return bytes;
}

TEST(ImageDecoder, DecodesPixelsIntoOpaqueRgbaOrder) {
  const auto bmp = makeBmp(2, 2, {0xFF0000, 0x00FF00, 0x0000FF, 0xFFFFFF});
  shared::SkinImage image;
  std::string error;
  ASSERT_TRUE(platform::decodeImage(bmp.data(), bmp.size(), 4096, image, error)) << error;
  ASSERT_TRUE(image.valid());
  EXPECT_EQ(image.width, 2);
  EXPECT_EQ(image.height, 2);
  EXPECT_EQ(image.pixels[0], 0xFF0000FFu) << "左上是红色";
  EXPECT_EQ(image.pixels[1], 0xFF00FF00u) << "右上是绿色";
  EXPECT_EQ(image.pixels[2], 0xFFFF0000u) << "左下是蓝色";
  EXPECT_EQ(image.pixels[3], 0xFFFFFFFFu) << "右下是白色";
}

TEST(ImageDecoder, ShrinksALargeImageKeepingTheRatio) {
  const auto bmp = makeBmp(8, 4, std::vector<std::uint32_t>(32, 0x336699));
  shared::SkinImage image;
  std::string error;
  ASSERT_TRUE(platform::decodeImage(bmp.data(), bmp.size(), 4, image, error)) << error;
  EXPECT_EQ(image.width, 4);
  EXPECT_EQ(image.height, 2);
  EXPECT_EQ(image.pixels.size(), 8U);
}

TEST(ImageDecoder, AnImageWithinTheLimitIsKeptAtItsSize) {
  const auto bmp = makeBmp(3, 3, std::vector<std::uint32_t>(9, 0x112233));
  shared::SkinImage image;
  std::string error;
  ASSERT_TRUE(platform::decodeImage(bmp.data(), bmp.size(), 4096, image, error)) << error;
  EXPECT_EQ(image.width, 3);
  EXPECT_EQ(image.height, 3);
}

TEST(ImageDecoder, ContentThatIsNotAnImageFailsWithAMessageAndLeavesTheImageAlone) {
  const std::vector<std::uint8_t> garbage = {1, 2, 3, 4, 5, 6, 7, 8};
  shared::SkinImage image;
  image.width = 7;
  image.height = 1;
  image.pixels.assign(7, 0xFF123456u);
  std::string error;
  EXPECT_FALSE(platform::decodeImage(garbage.data(), garbage.size(), 4096, image, error));
  EXPECT_FALSE(error.empty());
  EXPECT_EQ(image.width, 7);
  EXPECT_EQ(image.pixels.size(), 7U);
}

TEST(ImageDecoder, EmptyContentAndABadLimitFail) {
  shared::SkinImage image;
  std::string error;
  EXPECT_FALSE(platform::decodeImage(nullptr, 0, 4096, image, error));
  EXPECT_FALSE(error.empty());
  const auto bmp = makeBmp(1, 1, {0x000000});
  error.clear();
  EXPECT_FALSE(platform::decodeImage(bmp.data(), bmp.size(), 0, image, error));
  EXPECT_FALSE(error.empty());
}

TEST(WicImageDecoder, DelegatesToThePlatformDecoder) {
  infra::WicImageDecoder decoder;
  const auto bmp = makeBmp(2, 1, {0x0000FF, 0xFF0000});
  shared::SkinImage image;
  std::string error;
  ASSERT_TRUE(decoder.decode(bmp.data(), bmp.size(), 4096, image, error)) << error;
  EXPECT_EQ(image.width, 2);
  EXPECT_EQ(image.pixels[0], 0xFFFF0000u);
}

}  // namespace
}  // namespace ember::win32
