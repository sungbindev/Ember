/*
 * ------------------------------------------------------------------------
 * 名称：disk-movie-file-store.hpp
 * 说明：用户选定的录像文件读写实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-23
 * 备注：路径来自系统文件窗口，按 UTF-8 转成文件系统路径。
 * ------------------------------------------------------------------------
 */

#pragma once

#include "contracts/movie/movie-file-store.hpp"

namespace ember::infra::movie {

/** 磁盘上的录像文件。 */
class DiskMovieFileStore final : public contracts::movie::MovieFileStore {
 public:
  [[nodiscard]] std::vector<std::uint8_t> read(const std::string& path, std::size_t maxBytes) override;
  void write(const std::string& path, const std::vector<std::uint8_t>& bytes) override;
};

}  // namespace ember::infra::movie
