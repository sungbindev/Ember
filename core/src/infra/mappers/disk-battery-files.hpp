/*
 * ------------------------------------------------------------------------
 * 名称：disk-battery-files.hpp
 * 说明：卡带存档文件的实现：文件放在 <用户数据目录>/saves/<卡带标识>.sav 与 .ips，
 *       写入时先写临时文件再改名（做法同存档槽文件）。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-31
 * ------------------------------------------------------------------------
 */

#pragma once

#include <filesystem>

#include "contracts/mappers/battery-files.hpp"

namespace ember::infra::mappers {

/** 磁盘上的卡带存档文件。 */
class DiskBatteryFiles final : public contracts::mappers::BatteryFiles {
 public:
  /** @param root 用户数据目录。 */
  explicit DiskBatteryFiles(std::filesystem::path root);

  [[nodiscard]] std::string pathFor(const std::string& identity, const std::string& extension) const override;
  void write(const std::string& path, std::span<const std::uint8_t> bytes) override;
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> read(const std::string& path, std::size_t maxBytes) override;
  void remove(const std::string& path) override;

 private:
  std::filesystem::path root_;
};

}  // namespace ember::infra::mappers