/*
 * ------------------------------------------------------------------------
 * 名称：disk-movie-file-store.cpp
 * 说明：用户选定的录像文件读写实现，见 disk-movie-file-store.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-23
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "infra/movie/disk-movie-file-store.hpp"

#include <filesystem>
#include <fstream>

#include "contracts/movie/movie-error.hpp"
#include "shared/errors/core-error.hpp"
#include "shared/i18n/i18n.hpp"

namespace ember::infra::movie {

using ::ember::i18n::trf;

namespace api = contracts::movie;

namespace {

/** 把 UTF-8 路径转成文件系统路径。 */
std::filesystem::path toPath(const std::string& path) { return std::filesystem::path(std::u8string(path.begin(), path.end())); }

}  // namespace

std::vector<std::uint8_t> DiskMovieFileStore::read(const std::string& path, std::size_t maxBytes) {
  try {
    const auto target = toPath(path);
    const auto size = std::filesystem::file_size(target);
    if (size > maxBytes) throw shared::CoreError(api::ERROR_FILE_FAILED, trf("录像文件太大：{value} 字节", {{"value", size}}));
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    std::ifstream stream(target, std::ios::binary);
    stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!stream) throw std::runtime_error("read");
    return bytes;
  } catch (const shared::CoreError&) {
    throw;
  } catch (const std::exception& error) {
    throw shared::CoreError(api::ERROR_FILE_FAILED, trf("无法读取录像文件：{what}", {{"what", error.what()}}));
  }
}

void DiskMovieFileStore::write(const std::string& path, const std::vector<std::uint8_t>& bytes) {
  try {
    std::ofstream stream(toPath(path), std::ios::binary | std::ios::trunc);
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    stream.flush();
    if (!stream) throw std::runtime_error("write");
  } catch (const std::exception& error) {
    throw shared::CoreError(api::ERROR_FILE_FAILED, trf("无法保存录像文件：{what}", {{"what", error.what()}}));
  }
}

}  // namespace ember::infra::movie
