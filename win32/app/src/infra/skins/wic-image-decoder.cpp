/*
 * ------------------------------------------------------------------------
 * 名称：wic-image-decoder.cpp
 * 说明：图片解码端口的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-13
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "infra/skins/wic-image-decoder.hpp"

#include "platform/image/image-decoder.hpp"

namespace ember::win32::infra {

bool WicImageDecoder::decode(const std::uint8_t* data, std::size_t size, int maxExtent, shared::SkinImage& image, std::string& error) { return platform::decodeImage(data, size, maxExtent, image, error); }

}  // namespace ember::win32::infra
