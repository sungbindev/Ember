/*
 * ------------------------------------------------------------------------
 * 名称：disk-cartridge-file-writer.hpp
 * 说明：卡带相关文件写入的实现：先写临时文件再改名，失败时不留半个文件。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-30
 * ------------------------------------------------------------------------
 */

#pragma once

#include "contracts/cartridges/cartridge-file-writer.hpp"

namespace ember::infra::cartridges {

/** 把文件写到磁盘。 */
class DiskCartridgeFileWriter final : public contracts::cartridges::CartridgeFileWriter {
 public:
  void write(const std::string& path, std::span<const std::uint8_t> bytes) const override;
};

}  // namespace ember::infra::cartridges