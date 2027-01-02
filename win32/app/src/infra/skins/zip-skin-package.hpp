/*
 * ------------------------------------------------------------------------
 * 名称：zip-skin-package.hpp
 * 说明：皮肤包编码与解码的实现：用 zip 打包 skin.json 与图片。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-13
 * 备注：基于核心自带的 miniz。
 * ------------------------------------------------------------------------
 */

#pragma once

#include "contracts/skins/skin-package.hpp"

namespace ember::win32::infra {

/** 用 zip 打包与解包电视皮肤。 */
class ZipSkinPackageCodec final : public contracts::SkinPackageCodec {
 public:
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> pack(const shared::SkinConfig& config, const std::vector<std::uint8_t>& image, std::string& error) override;
  [[nodiscard]] bool unpack(const std::uint8_t* data, std::size_t size, contracts::SkinPackageContent& content, std::string& error) override;
};

}  // namespace ember::win32::infra
