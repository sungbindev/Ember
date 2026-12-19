/*
 * ------------------------------------------------------------------------
 * 名称：wic-image-decoder.hpp
 * 说明：图片解码端口的实现：交给平台层的系统图像组件。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-13
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#pragma once

#include "contracts/skins/image-decoder.hpp"

namespace ember::win32::infra {

/** 用系统图像组件解码图片。 */
class WicImageDecoder final : public contracts::ImageDecoder {
 public:
  [[nodiscard]] bool decode(const std::uint8_t* data, std::size_t size, int maxExtent, shared::SkinImage& image, std::string& error) override;
};

}  // namespace ember::win32::infra
