/*
 * ------------------------------------------------------------------------
 * 名称：skin-image.cpp
 * 说明：电视皮肤图片的缩放与格式转换。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-13
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "shared/skin/skin-image.hpp"

#include <algorithm>
#include <cmath>

namespace ember::win32::shared {

namespace {

constexpr std::uint32_t kChannelMask = 0xFF;

struct Sum {
  std::uint64_t r{0};
  std::uint64_t g{0};
  std::uint64_t b{0};
  std::uint64_t count{0};
};

std::uint32_t pack(std::uint32_t r, std::uint32_t g, std::uint32_t b) { return r | (g << 8) | (b << 16) | (0xFFu << 24); }

}  // namespace

SkinImage scaleSkinImage(const SkinImage& source, int width, int height) {
  if (!source.valid() || width <= 0 || height <= 0 || (width >= source.width && height >= source.height)) return source;
  const int targetWidth = std::min(width, source.width);
  const int targetHeight = std::min(height, source.height);
  SkinImage result;
  result.width = targetWidth;
  result.height = targetHeight;
  result.pixels.resize(static_cast<std::size_t>(targetWidth) * static_cast<std::size_t>(targetHeight));
  for (int row = 0; row < targetHeight; ++row) {
    // 目标像素覆盖原图的 [top, bottom) 行，至少一行
    const int top = static_cast<int>(static_cast<std::int64_t>(row) * source.height / targetHeight);
    const int bottom = std::max(top + 1, static_cast<int>(static_cast<std::int64_t>(row + 1) * source.height / targetHeight));
    for (int column = 0; column < targetWidth; ++column) {
      const int left = static_cast<int>(static_cast<std::int64_t>(column) * source.width / targetWidth);
      const int right = std::max(left + 1, static_cast<int>(static_cast<std::int64_t>(column + 1) * source.width / targetWidth));
      Sum sum;
      for (int y = top; y < bottom; ++y) {
        const std::uint32_t* line = source.pixels.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(source.width);
        for (int x = left; x < right; ++x) {
          const std::uint32_t pixel = line[x];
          sum.r += pixel & kChannelMask;
          sum.g += (pixel >> 8) & kChannelMask;
          sum.b += (pixel >> 16) & kChannelMask;
          ++sum.count;
        }
      }
      const std::uint64_t half = sum.count / 2;
      result.pixels[static_cast<std::size_t>(row) * static_cast<std::size_t>(targetWidth) + static_cast<std::size_t>(column)] =
          pack(static_cast<std::uint32_t>((sum.r + half) / sum.count), static_cast<std::uint32_t>((sum.g + half) / sum.count), static_cast<std::uint32_t>((sum.b + half) / sum.count));
    }
  }
  return result;
}

SkinImage limitSkinImage(const SkinImage& source, int maxExtent) {
  if (!source.valid() || maxExtent <= 0 || std::max(source.width, source.height) <= maxExtent) return source;
  const double factor = static_cast<double>(maxExtent) / static_cast<double>(std::max(source.width, source.height));
  const int width = std::max(1, static_cast<int>(std::lround(source.width * factor)));
  const int height = std::max(1, static_cast<int>(std::lround(source.height * factor)));
  return scaleSkinImage(source, width, height);
}

std::vector<SkinImage> buildSkinMipChain(const SkinImage& source) {
  std::vector<SkinImage> chain;
  if (!source.valid()) return chain;
  chain.push_back(source);
  while (chain.back().width > 1 || chain.back().height > 1) {
    const SkinImage& last = chain.back();
    chain.push_back(scaleSkinImage(last, std::max(1, last.width / 2), std::max(1, last.height / 2)));
  }
  return chain;
}

std::vector<std::uint32_t> toPremultipliedBgra(const SkinImage& source) {
  std::vector<std::uint32_t> result(source.pixels.size());
  for (std::size_t index = 0; index < source.pixels.size(); ++index) {
    const std::uint32_t pixel = source.pixels[index];
    const std::uint32_t r = pixel & kChannelMask;
    const std::uint32_t g = (pixel >> 8) & kChannelMask;
    const std::uint32_t b = (pixel >> 16) & kChannelMask;
    result[index] = (0xFFu << 24) | (r << 16) | (g << 8) | b;
  }
  return result;
}

ScreenRect fitSkinImage(double areaWidth, double areaHeight, int imageWidth, int imageHeight) {
  if (areaWidth <= 0 || areaHeight <= 0 || imageWidth <= 0 || imageHeight <= 0) return ScreenRect{};
  const double ratio = static_cast<double>(imageWidth) / static_cast<double>(imageHeight);
  const double width = std::min(areaWidth, areaHeight * ratio);
  const double height = width / ratio;
  return ScreenRect{static_cast<int>(std::lround((areaWidth - width) / 2.0)), static_cast<int>(std::lround((areaHeight - height) / 2.0)), static_cast<int>(std::lround(width)), static_cast<int>(std::lround(height))};
}

}  // namespace ember::win32::shared
