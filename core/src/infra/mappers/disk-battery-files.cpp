/*
 * ------------------------------------------------------------------------
 * 名称：disk-battery-files.cpp
 * 说明：卡带存档文件的实现，见 disk-battery-files.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-31
 * ------------------------------------------------------------------------
 */

#include "infra/mappers/disk-battery-files.hpp"

#include <cctype>
#include <fstream>
#include <stdexcept>
#include <utility>

#include "contracts/mappers/mapper-error.hpp"
#include "shared/errors/core-error.hpp"
#include "shared/i18n/i18n.hpp"

namespace ember::infra::mappers {

using ::ember::i18n::tr;
using ::ember::i18n::trf;

namespace fs = std::filesystem;

namespace {

/** 标识里只留字母、数字、短横线与点，其余换成下划线，用作文件名。 */
std::string safeName(const std::string& identity) {
  std::string name;
  for (const char c : identity) name.push_back(std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '-' || c == '.' ? c : '_');
  return name.empty() ? "unknown" : name;
}

fs::path toPath(const std::string& text) { return fs::path(std::u8string(text.begin(), text.end())); }

}  // namespace

DiskBatteryFiles::DiskBatteryFiles(fs::path root) : root_(std::move(root)) {}

std::string DiskBatteryFiles::pathFor(const std::string& identity, const std::string& extension) const {
  const auto text = (root_ / "saves" / (safeName(identity) + "." + extension)).u8string();
  return std::string(text.begin(), text.end());
}

void DiskBatteryFiles::write(const std::string& path, std::span<const std::uint8_t> bytes) {
  try {
    const fs::path target = toPath(path);
    if (target.has_parent_path()) fs::create_directories(target.parent_path());
    fs::path temporary = target;
    temporary += ".tmp";
    {
      std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
      stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
      stream.flush();
      if (!stream) throw std::runtime_error(tr("无法写入文件"));
    }
    fs::rename(temporary, target);
  } catch (const std::exception& error) {
    throw shared::CoreError(contracts::mappers::ERROR_SAVE_FILE_FAILED, trf("无法保存卡带存档：{what}", {{"what", error.what()}}));
  }
}

std::optional<std::vector<std::uint8_t>> DiskBatteryFiles::read(const std::string& path, std::size_t maxBytes) {
  try {
    const fs::path target = toPath(path);
    std::error_code error;
    if (!fs::is_regular_file(target, error)) return std::nullopt;
    const auto size = fs::file_size(target);
    if (size > maxBytes) throw shared::CoreError(contracts::mappers::ERROR_SAVE_FILE_FAILED, trf("卡带存档文件太大：{value} 字节", {{"value", size}}));
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    std::ifstream stream(target, std::ios::binary);
    stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!stream) throw std::runtime_error(tr("无法读取文件"));
    return bytes;
  } catch (const shared::CoreError&) {
    throw;
  } catch (const std::exception& error) {
    throw shared::CoreError(contracts::mappers::ERROR_SAVE_FILE_FAILED, trf("无法读取卡带存档：{what}", {{"what", error.what()}}));
  }
}

void DiskBatteryFiles::remove(const std::string& path) {
  std::error_code error;
  fs::remove(toPath(path), error);
  if (error) throw shared::CoreError(contracts::mappers::ERROR_SAVE_FILE_FAILED, trf("无法删除卡带存档：{what}", {{"what", error.message()}}));
}

}  // namespace ember::infra::mappers