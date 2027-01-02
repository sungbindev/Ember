/*
 * ------------------------------------------------------------------------
 * 名称：image-decoder.hpp
 * 说明：图片解码：把内存里的一张图片（PNG、JPEG、BMP、GIF、TIFF）解成不透明的 RGBA 像素。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-13
 * 备注：用系统自带的 Windows 图像组件（WIC），Windows 7 到 Windows 11 都可用，不依赖第三方库；
 *       带透明度的图片铺在黑色上；照片里记录的拍摄方向（EXIF）会转正；动图只取第一帧；
 *       图片比最大边长大时在解码时就缩小，不会先把整张大图读进内存；本头文件不含任何 Windows 类型。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "shared/skin/skin-image.hpp"

namespace ember::win32::platform {

/**
 * 解码一张图片。
 * @param data 图片文件的内容。
 * @param size 内容的字节数。
 * @param maxExtent 解出的图片最长边不超过这个像素数（超过时保持比例缩小）。
 * @param image 解出的图片；失败时不改动。
 * @param error 失败时的说明（面向用户）。
 * @returns 是否成功。
 */
[[nodiscard]] bool decodeImage(const std::uint8_t* data, std::size_t size, int maxExtent, shared::SkinImage& image, std::string& error);

}  // namespace ember::win32::platform
