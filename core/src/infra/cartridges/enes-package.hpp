/*
 * ------------------------------------------------------------------------
 * 名称：enes-package.hpp
 * 说明：游戏包（.enes，zip 格式）的读取与生成：根目录平铺恰好一个 .nes 与一个 .emap 插件包，并限制大小。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-30
 * 备注：游戏包来自外部，属于不可信输入：拒绝目录、符号链接、加密文件、重复文件、其他文件、路径穿越的文件名，
 *       按中央目录声明的解压后大小做限制。NES 条目不超过 64 MB，插件包条目不超过 2 MB。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstddef>

#include "contracts/cartridges/cartridge-package.hpp"

namespace ember::infra::cartridges {

/** 游戏包里 NES 文件的大小上限（64 MiB）。 */
inline constexpr std::size_t MAX_ENES_NES_BYTES = 64U * 1024U * 1024U;
/** 游戏包里插件包的大小上限（2 MiB，与 .emap 包一致）。 */
inline constexpr std::size_t MAX_ENES_EMAP_BYTES = 2U * 1024U * 1024U;

/** 游戏包的编解码，用 miniz 读写 zip。 */
class EnesPackageCodec final : public contracts::cartridges::CartridgePackageCodec {
 public:
  [[nodiscard]] contracts::cartridges::CartridgePackage read(std::span<const std::uint8_t> bytes) const override;
  [[nodiscard]] std::vector<std::uint8_t> write(const contracts::cartridges::CartridgePackage& package) const override;
};

}  // namespace ember::infra::cartridges