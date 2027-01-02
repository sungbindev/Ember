/*
 * ------------------------------------------------------------------------
 * 名称：cartridge-package.hpp
 * 说明：cartridges 契约：游戏包（.enes）的内容与编解码；实现在 infra/cartridges。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-30
 * 备注：游戏包是 zip，根目录平铺恰好一个 .nes 与一个 .emap 插件包，供玩家把自制游戏与 mapper 插件一起分享。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace ember::contracts::cartridges {

/** 游戏包内容：两个文件的名字与字节。 */
struct CartridgePackage {
  /** NES 文件在包里的名字（含扩展名）。 */
  std::string nesName;
  /** NES 文件的内容。 */
  std::vector<std::uint8_t> nes;
  /** 插件包在包里的名字（含扩展名）。 */
  std::string emapName;
  /** .emap 插件包的内容。 */
  std::vector<std::uint8_t> emap;
};

/** 游戏包编解码。 */
class CartridgePackageCodec {
 public:
  virtual ~CartridgePackageCodec() = default;

  /**
   * 读取并检查游戏包。
   * @throws shared::CoreError cartridges.invalidPackage，说明指出原因。
   */
  [[nodiscard]] virtual CartridgePackage read(std::span<const std::uint8_t> bytes) const = 0;

  /**
   * 生成游戏包。
   * @throws shared::CoreError cartridges.invalidPackage：名字或大小不合格；cartridges.fileFailed：生成 zip 失败。
   */
  [[nodiscard]] virtual std::vector<std::uint8_t> write(const CartridgePackage& package) const = 0;
};

}  // namespace ember::contracts::cartridges