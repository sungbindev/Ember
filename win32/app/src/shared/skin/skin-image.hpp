/*
 * ------------------------------------------------------------------------
 * 名称：skin-image.hpp
 * 说明：电视皮肤用到的图片数据与缩放：解码后的像素、一份皮肤的完整数据（配置加图片），
 *       以及把图片缩小、生成多级缩小图（供显示时平滑缩小）、转成界面位图格式的函数。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-13
 * 备注：像素每个 4 字节，内存顺序 R、G、B、A，按行从上到下、
 *       没有行间空隙，皮肤图片都是不透明的（A 为 255）；
 *       缩小一律取区域平均，不引入新的颜色。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "shared/skin/skin-config.hpp"

namespace ember::win32::shared {

/** 一张解码后的图片。 */
struct SkinImage {
  int width{0};
  int height{0};
  /** 像素，内存顺序 R、G、B、A，共 width × height 个。 */
  std::vector<std::uint32_t> pixels;

  [[nodiscard]] bool valid() const { return width > 0 && height > 0 && pixels.size() == static_cast<std::size_t>(width) * static_cast<std::size_t>(height); }
};

/** 一份皮肤：配置加图片；图片被多处共享，不随配置的修改复制。 */
struct SkinPackage {
  SkinConfig config;
  std::shared_ptr<const SkinImage> image;
};

/** 把图片缩小成 width × height（区域平均）；目标不小于原图时返回原图的副本。 */
[[nodiscard]] SkinImage scaleSkinImage(const SkinImage& source, int width, int height);

/**
 * 把图片缩小到最长边不超过 maxExtent，保持比例；不需要缩小时返回原图的副本。
 */
[[nodiscard]] SkinImage limitSkinImage(const SkinImage& source, int maxExtent);

/** 多级缩小图：第 0 级是原图，每一级宽高各减半（至少为 1），直到 1 × 1。 */
[[nodiscard]] std::vector<SkinImage> buildSkinMipChain(const SkinImage& source);

/**
 * 转成界面位图的格式：每个像素 0xAARRGGBB，颜色已预乘透明度（皮肤图不透明，所以只是调换颜色顺序）。
 */
[[nodiscard]] std::vector<std::uint32_t> toPremultipliedBgra(const SkinImage& source);

/**
 * 在 areaWidth × areaHeight 的区域里放下一张 imageWidth × imageHeight 的图（保持比例、
 * 居中、尽量放大）。
 * @returns 图在区域里的矩形（设备像素）；任何一个尺寸不大于 0 时宽高为 0。
 */
[[nodiscard]] ScreenRect fitSkinImage(double areaWidth, double areaHeight, int imageWidth, int imageHeight);

}  // namespace ember::win32::shared
