/*
 * ------------------------------------------------------------------------
 * 名称：image-decoder.hpp
 * 说明：图片解码的端口：把一张图片文件（PNG、JPEG、BMP、GIF、TIFF）解成不透明的像素。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-13
 * 备注：由系统图像组件实现（infra/skins）。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "shared/skin/skin-image.hpp"

namespace ember::win32::contracts {

/** 图片解码。 */
class ImageDecoder {
 public:
  virtual ~ImageDecoder() = default;

  /**
   * 解码一张图片。
   * @param data 图片文件的内容。
   * @param size 内容的字节数。
   * @param maxExtent 解出的图片最长边不超过这个像素数。
   * @param image 解出的图片；失败时不改动。
   * @param error 失败时的说明（面向用户）。
   * @returns 是否成功。
   */
  [[nodiscard]] virtual bool decode(const std::uint8_t* data, std::size_t size, int maxExtent, shared::SkinImage& image, std::string& error) = 0;
};

}  // namespace ember::win32::contracts
