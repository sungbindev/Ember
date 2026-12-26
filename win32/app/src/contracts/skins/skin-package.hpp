/*
 * ------------------------------------------------------------------------
 * 名称：skin-package.hpp
 * 说明：电视皮肤包的编码与解码：把一个皮肤（配置与图片）打成一个文件，
 *       或从这样的文件里取出配置与图片，供用户之间分享。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-13
 * 备注：皮肤包是一个 zip，扩展名 .emberskin，里面只有两个文件：
 *       skin.json（皮肤的配置，不含标识）与配置里写的那张图片；
 *       解包只在内存里按固定的名字取这两个文件，不按包里的路径写盘；
 *       具体实现在 infra/skins。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "shared/skin/skin-config.hpp"

namespace ember::win32::contracts {

/** 皮肤包里取出的内容。 */
struct SkinPackageContent {
  /** 配置；标识是占位值，导入时要换成新的标识。 */
  shared::SkinConfig config;
  /** 图片文件的内容。 */
  std::vector<std::uint8_t> image;
};

/** 皮肤包的编码与解码。 */
class SkinPackageCodec {
 public:
  virtual ~SkinPackageCodec() = default;

  /**
   * 把一个皮肤打成皮肤包。
   * @param config 皮肤的配置（标识不写进包里）。
   * @param image 图片文件的内容，文件名取配置里的 image。
   * @param error 失败时的说明（面向用户）。
   * @returns 皮肤包的内容；失败时没有值。
   */
  [[nodiscard]] virtual std::optional<std::vector<std::uint8_t>> pack(const shared::SkinConfig& config, const std::vector<std::uint8_t>& image, std::string& error) = 0;

  /**
   * 从皮肤包里取出配置与图片：包里没有 skin.json 或配置里写的图片、配置不合格、
   * 图片过大或文件损坏时失败。
   * @param error 失败时的说明（面向用户）。
   */
  [[nodiscard]] virtual bool unpack(const std::uint8_t* data, std::size_t size, SkinPackageContent& content, std::string& error) = 0;
};

}  // namespace ember::win32::contracts
