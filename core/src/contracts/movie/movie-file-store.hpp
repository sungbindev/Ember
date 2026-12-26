/*
 * ------------------------------------------------------------------------
 * 名称：movie-file-store.hpp
 * 说明：movie 契约：用户选定的录像文件读写，路径是 UTF-8 文字。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-23
 * 备注：实现负责文件大小检查与写入失败处理。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace ember::contracts::movie {

/** 用户选定的录像文件读写。 */
class MovieFileStore {
 public:
  virtual ~MovieFileStore() = default;

  /** 读整个文件；超过 maxBytes 或读取失败时抛出 movie.fileFailed。 */
  [[nodiscard]] virtual std::vector<std::uint8_t> read(const std::string& path, std::size_t maxBytes) = 0;

  /** 写整个文件，同名替换；失败时抛出 movie.fileFailed。 */
  virtual void write(const std::string& path, const std::vector<std::uint8_t>& bytes) = 0;
};

}  // namespace ember::contracts::movie
