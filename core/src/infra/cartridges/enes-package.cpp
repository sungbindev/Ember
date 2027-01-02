/*
 * ------------------------------------------------------------------------
 * 名称：enes-package.cpp
 * 说明：游戏包的读取与生成实现，用 miniz 读写 zip。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-30
 * ------------------------------------------------------------------------
 */

#include "infra/cartridges/enes-package.hpp"

#include <algorithm>
#include <cctype>
#include <set>

#include <miniz.h>

#include "contracts/cartridges/cartridge-error.hpp"
#include "shared/errors/core-error.hpp"

namespace ember::infra::cartridges {

namespace api = contracts::cartridges;

namespace {

/** zip 条目的外部属性：高 16 位是 Unix 的文件类型与权限，0xA000 为符号链接。 */
constexpr mz_uint32 UNIX_TYPE_MASK = 0xF000;
constexpr mz_uint32 UNIX_SYMLINK = 0xA000;
constexpr mz_uint16 MADE_BY_UNIX = 3;

[[noreturn]] void fail(const std::string& message) { throw shared::CoreError(api::ERROR_INVALID_PACKAGE, "游戏包不合格：" + message); }

/** 离开作用域时关闭 zip 读取器。 */
class ZipReaderGuard {
 public:
  explicit ZipReaderGuard(mz_zip_archive& zip) : zip_(zip) {}
  ~ZipReaderGuard() { mz_zip_reader_end(&zip_); }
  ZipReaderGuard(const ZipReaderGuard&) = delete;
  ZipReaderGuard& operator=(const ZipReaderGuard&) = delete;

 private:
  mz_zip_archive& zip_;
};

/** 文件名是否会跳出包的根目录：绝对路径、盘符、反斜杠、“..” 段。 */
bool isUnsafeName(std::string_view name) {
  if (name.empty() || name.front() == '/' || name.find('\\') != std::string_view::npos || name.find(':') != std::string_view::npos) return true;
  std::size_t begin = 0;
  while (begin <= name.size()) {
    const std::size_t end = name.find('/', begin);
    const std::string_view segment = name.substr(begin, end == std::string_view::npos ? std::string_view::npos : end - begin);
    if (segment == "..") return true;
    if (end == std::string_view::npos) break;
    begin = end + 1;
  }
  return false;
}

/** 名字以指定扩展名结尾（不分大小写），且扩展名前还有文件名。 */
bool hasExtension(std::string_view name, std::string_view extension) {
  if (name.size() <= extension.size()) return false;
  return std::equal(extension.begin(), extension.end(), name.end() - static_cast<std::ptrdiff_t>(extension.size()), [](char expected, char actual) {
    return std::tolower(static_cast<unsigned char>(actual)) == expected;
  });
}

}  // namespace

contracts::cartridges::CartridgePackage EnesPackageCodec::read(std::span<const std::uint8_t> bytes) const {
  if (bytes.empty()) fail("文件是空的");

  mz_zip_archive zip{};
  if (mz_zip_reader_init_mem(&zip, bytes.data(), bytes.size(), 0) == MZ_FALSE) {
    fail(std::string("不是有效的 zip 文件（") + mz_zip_get_error_string(mz_zip_get_last_error(&zip)) + "）");
  }
  const ZipReaderGuard guard(zip);

  const mz_uint count = mz_zip_reader_get_num_files(&zip);
  if (count != 2) fail("包里必须恰好有两个文件：一个 .nes 与一个 .emap");

  contracts::cartridges::CartridgePackage package;
  std::set<std::string> seen;
  for (mz_uint index = 0; index < count; ++index) {
    mz_zip_archive_file_stat stat{};
    if (mz_zip_reader_file_stat(&zip, index, &stat) == MZ_FALSE) fail("无法读取包的文件目录");
    const std::string name = stat.m_filename;
    if (isUnsafeName(name)) fail("文件名不安全：" + name);
    if (stat.m_is_directory != MZ_FALSE || name.back() == '/') fail("包里不允许出现目录：" + name);
    const bool isNes = hasExtension(name, ".nes");
    const bool isEmap = hasExtension(name, ".emap");
    if (!isNes && !isEmap) fail("包里只允许 .nes 与 .emap 文件：" + name);
    if (!seen.insert(name).second) fail("文件重复：" + name);
    if (stat.m_version_made_by >> 8 == MADE_BY_UNIX && ((stat.m_external_attr >> 16) & UNIX_TYPE_MASK) == UNIX_SYMLINK) fail("不允许符号链接：" + name);
    if (stat.m_is_encrypted != MZ_FALSE || stat.m_is_supported == MZ_FALSE) fail("文件已加密或使用了不支持的压缩方式：" + name);
    const std::size_t limit = isNes ? MAX_ENES_NES_BYTES : MAX_ENES_EMAP_BYTES;
    if (stat.m_uncomp_size > limit) fail(name + " 解压后超过大小上限");

    std::vector<std::uint8_t> data(static_cast<std::size_t>(stat.m_uncomp_size));
    if (!data.empty() && mz_zip_reader_extract_to_mem(&zip, index, data.data(), data.size(), 0) == MZ_FALSE) fail("文件损坏或解压失败：" + name);
    if (isNes) {
      if (!package.nesName.empty()) fail("包里只能有一个 .nes 文件");
      package.nesName = name;
      package.nes = std::move(data);
    } else {
      if (!package.emapName.empty()) fail("包里只能有一个 .emap 文件");
      package.emapName = name;
      package.emap = std::move(data);
    }
  }
  if (package.nesName.empty() || package.emapName.empty()) fail("包里必须有一个 .nes 与一个 .emap");
  return package;
}

std::vector<std::uint8_t> EnesPackageCodec::write(const contracts::cartridges::CartridgePackage& package) const {
  const std::string_view nesName = package.nesName;
  const std::string_view emapName = package.emapName;
  if (isUnsafeName(nesName) || nesName.find('/') != std::string_view::npos || !hasExtension(nesName, ".nes")) fail("NES 文件名不合格：" + std::string(nesName));
  if (isUnsafeName(emapName) || emapName.find('/') != std::string_view::npos || !hasExtension(emapName, ".emap")) fail("插件包文件名不合格：" + std::string(emapName));
  if (package.nes.size() > MAX_ENES_NES_BYTES) fail("NES 文件超过大小上限");
  if (package.emap.size() > MAX_ENES_EMAP_BYTES) fail("插件包超过大小上限");

  mz_zip_archive zip{};
  if (mz_zip_writer_init_heap(&zip, 0, 0) == MZ_FALSE) throw shared::CoreError(api::ERROR_FILE_FAILED, "无法生成游戏包");
  const auto add = [&zip](std::string_view name, std::span<const std::uint8_t> data) {
    const std::string text(name);
    if (mz_zip_writer_add_mem(&zip, text.c_str(), data.data(), data.size(), MZ_DEFAULT_LEVEL) == MZ_FALSE) {
      mz_zip_writer_end(&zip);
      throw shared::CoreError(api::ERROR_FILE_FAILED, "无法生成游戏包：" + text);
    }
  };
  add(nesName, package.nes);
  add(emapName, package.emap);
  void* buffer = nullptr;
  std::size_t size = 0;
  if (mz_zip_writer_finalize_heap_archive(&zip, &buffer, &size) == MZ_FALSE) {
    mz_zip_writer_end(&zip);
    throw shared::CoreError(api::ERROR_FILE_FAILED, "无法生成游戏包");
  }
  std::vector<std::uint8_t> bytes(static_cast<std::uint8_t*>(buffer), static_cast<std::uint8_t*>(buffer) + size);
  mz_zip_writer_end(&zip);
  mz_free(buffer);
  return bytes;
}

}  // namespace ember::infra::cartridges