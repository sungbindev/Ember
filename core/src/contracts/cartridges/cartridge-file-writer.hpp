/*
 * ------------------------------------------------------------------------
 * 名称：cartridge-file-writer.hpp
 * 说明：cartridges 契约：把游戏包等文件写到用户选定的路径；实现在 infra/cartridges。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-30
 * 备注：路径只来自用户在系统保存窗口里的选择（见 docs/01-软件架构设计.md 第 6、9 节）。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <span>
#include <string>

namespace ember::contracts::cartridges {

/** 卡带相关文件写入。 */
class CartridgeFileWriter {
 public:
  virtual ~CartridgeFileWriter() = default;

  /**
   * 把全部内容写成一个文件：先写临时文件再改名，失败时不留半个文件。
   * @param path 文件路径（UTF-8）。
   * @throws shared::CoreError cartridges.fileFailed：写入或改名失败。
   */
  virtual void write(const std::string& path, std::span<const std::uint8_t> bytes) const = 0;
};

}  // namespace ember::contracts::cartridges