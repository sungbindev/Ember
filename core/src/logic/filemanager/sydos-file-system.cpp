/*
 * ------------------------------------------------------------------------
 * 名称：sydos-file-system.cpp
 * 说明：灵童 SY-DOS 文件系统（只读）与空白盘格式化的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-26
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "logic/filemanager/sydos-file-system.hpp"

#include <algorithm>
#include <cstring>

#include "contracts/filemanager/filemanager-error.hpp"
#include "logic/filemanager/disk-text.hpp"
#include "shared/disk/lingtong-image.hpp"
#include "shared/errors/core-error.hpp"
#include "shared/i18n/i18n.hpp"

namespace ember::logic::filemanager {

using ::ember::i18n::tr;
using ::ember::i18n::trf;

namespace api = contracts::filemanager;
namespace disk = shared::disk;

namespace {

constexpr unsigned SLOTS = disk::LINGTONG_SLOTS;
constexpr unsigned SECTORS = disk::LINGTONG_SECTORS_PER_SLOT;
constexpr std::size_t SECTOR_SIZE = disk::LINGTONG_SECTOR_SIZE;
constexpr std::size_t ENTRY_SIZE = 16;
constexpr std::uint8_t ATTR_DIRECTORY = 0x40;
constexpr std::uint8_t ATTR_READ_ONLY = 0x01;
constexpr std::uint8_t FAT_FREE = 0xFE;
constexpr std::uint8_t FAT_RESERVED = 0x00;

/* SY-DOS 官方引导扇区：与 DOS6.2 系统盘的引导扇区逐字节一致（引导代码找系统文件，
   没有时显示“Non system disk”）。空白盘与系统盘共用这份引导代码。 */
constexpr std::uint8_t SYDOS_BOOT_SECTOR[256] = {
    0x03, 0x24, 0x24, 0x0d, 0x4e, 0x6f, 0x6e, 0x20, 0x73, 0x79, 0x73, 0x74, 0x65, 0x6d, 0x20, 0x64,
    0x69, 0x73, 0x6b, 0x2e, 0x0d, 0x50, 0x72, 0x65, 0x73, 0x73, 0x20, 0x61, 0x6e, 0x79, 0x20, 0x6b,
    0x65, 0x79, 0x20, 0x77, 0x68, 0x65, 0x6e, 0x20, 0x72, 0x65, 0x61, 0x64, 0x79, 0x2e, 0x2e, 0x2e,
    0x00, 0x0d, 0x53, 0x74, 0x61, 0x72, 0x74, 0x20, 0x53, 0x59, 0x2d, 0x44, 0x4f, 0x53, 0x20, 0x36,
    0x2e, 0x32, 0x32, 0x0d, 0x00, 0x49, 0x4f, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x53, 0x59, 0x53,
    0x23, 0x53, 0x48, 0x41, 0x4f, 0x20, 0x59, 0x55, 0xa9, 0x03, 0xa0, 0x60, 0xd0, 0x04, 0xa9, 0x2c,
    0xa0, 0xd6, 0x2c, 0x08, 0x56, 0xa6, 0x36, 0x8e, 0x00, 0x20, 0xa6, 0x47, 0x8e, 0x80, 0x50, 0x20,
    0xdf, 0xe2, 0x20, 0x18, 0xd0, 0x4c, 0x26, 0xee, 0x4c, 0x26, 0xee, 0x4f, 0x20, 0x59, 0x55, 0x00,
    0xad, 0x00, 0x60, 0xc9, 0x03, 0xd0, 0xd1, 0xad, 0x01, 0x60, 0xcd, 0x00, 0x61, 0xd0, 0xcf, 0xa0,
    0x06, 0xb9, 0x08, 0x61, 0xd9, 0x51, 0x60, 0xd0, 0xc5, 0x88, 0x10, 0xf5, 0xa0, 0x0b, 0xb9, 0x00,
    0x62, 0xd9, 0x45, 0x60, 0xd0, 0xb2, 0x88, 0x10, 0xf5, 0xad, 0x0f, 0x62, 0x8d, 0xb5, 0x05, 0xad,
    0x0c, 0x62, 0xc9, 0x01, 0xad, 0x0d, 0x62, 0x69, 0x00, 0x8d, 0x02, 0x60, 0xa9, 0x31, 0xa0, 0x60,
    0x20, 0xdf, 0xe2, 0x20, 0x59, 0xfb, 0xa9, 0x00, 0x8d, 0xb6, 0x05, 0x85, 0x78, 0xa9, 0x48, 0x85,
    0x79, 0xa5, 0x36, 0x29, 0x7f, 0x8d, 0x00, 0x20, 0xa5, 0x47, 0x29, 0xbf, 0x8d, 0x80, 0x50, 0x20,
    0x7e, 0xff, 0x90, 0x03, 0x4c, 0x5e, 0x60, 0xe6, 0x79, 0xa5, 0x79, 0xc9, 0x50, 0xd0, 0x04, 0xa9,
    0x63, 0x85, 0x79, 0xee, 0xb6, 0x05, 0xce, 0x02, 0x60, 0xd0, 0xe4, 0x4c, 0x00, 0x63, 0x00, 0x00};

[[noreturn]] void fail(std::string_view code, const std::string& message) { throw shared::CoreError(code, message); }

[[noreturn]] void failReadOnly() { fail(api::ERROR_READ_ONLY, tr("灵童 SY-DOS 的镜像目前只能查看，不能修改")); }

/** 目录项里的一段名称字节：去尾部空格，换成合法 UTF-8。 */
std::string namePart(const std::uint8_t* bytes, std::size_t length) {
  while (length > 0 && (bytes[length - 1] == ' ' || bytes[length - 1] == 0)) --length;
  return oemToUtf8(std::string_view(reinterpret_cast<const char*>(bytes), length));
}

bool isDirectory(const std::uint8_t* entry) { return (entry[11] & ATTR_DIRECTORY) != 0; }

std::uint32_t entrySize(const std::uint8_t* entry) { return readLe24(entry + 12); }

/** 目录里的有效目录项（从 firstSector 起，到第一个空项为止），跳过“.”与“..”；根目录从扇区 2 起，子目录从扇区 0 起。 */
std::vector<const std::uint8_t*> directoryEntries(const std::uint8_t* image, unsigned slot, unsigned firstSector) {
  std::vector<const std::uint8_t*> entries;
  for (unsigned sector = firstSector; sector < SECTORS; ++sector) {
    const std::uint8_t* page = image + (static_cast<std::size_t>(slot) * SECTORS + sector) * SECTOR_SIZE;
    for (std::size_t i = 0; i < SECTOR_SIZE; i += ENTRY_SIZE) {
      const std::uint8_t* entry = page + i;
      if (entry[0] == 0) return entries;
      const std::string name = namePart(entry, 8);
      if (name == "." || name == "..") continue;
      entries.push_back(entry);
    }
  }
  return entries;
}

}  // namespace

std::unique_ptr<SyDosFileSystem> SyDosFileSystem::open(std::vector<std::uint8_t>& image) {
  if (image.size() != disk::LINGTONG_IMAGE_SIZE) return nullptr;
  const std::uint8_t* parameters = image.data() + SECTOR_SIZE;
  // 参数扇区：每面 36 扇区、+0x3E 是 e0 e0 标记；引导扇区含“SY-DOS”字样。
  // 空白盘没有 +0x30 的版本字符串，不按它校验。
  if (parameters[0] != SECTORS || parameters[0x3E] != 0xE0 || parameters[0x3F] != 0xE0) return nullptr;
  static constexpr char SIGNATURE[] = "SY-DOS";
  const std::uint8_t* boot = image.data();
  if (std::search(boot, boot + SECTOR_SIZE, SIGNATURE, SIGNATURE + 6) == boot + SECTOR_SIZE) return nullptr;
  return std::unique_ptr<SyDosFileSystem>(new SyDosFileSystem(image));
}

SyDosFileSystem::SyDosFileSystem(std::vector<std::uint8_t>& image) : image_(image) {
  traits_.formatId = "sydos";
  traits_.formatName = tr("灵童 SY-DOS");
  traits_.writable = false;
  traits_.subdirectories = true;
}

void SyDosFileSystem::format(std::vector<std::uint8_t>& image) {
  if (image.size() != disk::LINGTONG_IMAGE_SIZE) return;
  std::fill(image.begin(), image.end(), std::uint8_t{0});
  std::memcpy(image.data(), SYDOS_BOOT_SECTOR, SECTOR_SIZE);
  // 参数扇区：每面 36 扇区、+0x3E 是 e0 e0 标记；+0x40 起的 FAT 与其余字段全 0（空白盘）
  std::uint8_t* parameters = image.data() + SECTOR_SIZE;
  parameters[0] = static_cast<std::uint8_t>(SECTORS);
  parameters[0x3E] = 0xE0;
  parameters[0x3F] = 0xE0;
}

const std::uint8_t* SyDosFileSystem::sectorAt(unsigned slot, unsigned sector) const {
  if (slot >= SLOTS || sector >= SECTORS) fail(api::ERROR_CORRUPT, tr("磁盘的槽或扇区号超出范围，文件系统已损坏"));
  return image_.data() + (static_cast<std::size_t>(slot) * SECTORS + sector) * SECTOR_SIZE;
}

unsigned SyDosFileSystem::resolveDirectory(const api::EntryPath& path) const {
  unsigned slot = 0;
  for (const std::string& name : path) {
    const std::uint8_t* found = nullptr;
    for (const std::uint8_t* entry : directoryEntries(image_.data(), slot, slot == 0 ? 2 : 0)) {
      if (isDirectory(entry) && equalsIgnoreCase(entryName(entry), name)) {
        found = entry;
        break;
      }
    }
    if (found == nullptr) fail(api::ERROR_ENTRY_NOT_FOUND, trf("找不到文件夹 {name}", {{"name", name}}));
    slot = found[15];
    if (slot >= SLOTS) fail(api::ERROR_CORRUPT, trf("文件夹 {name} 的槽号无效，文件系统已损坏", {{"name", name}}));
  }
  return slot;
}

const std::uint8_t* SyDosFileSystem::findEntry(const api::EntryPath& path) const {
  if (path.empty()) fail(api::ERROR_ENTRY_NOT_FOUND, tr("找不到条目"));
  api::EntryPath parent(path.begin(), path.end() - 1);
  const unsigned slot = resolveDirectory(parent);
  for (const std::uint8_t* entry : directoryEntries(image_.data(), slot, slot == 0 ? 2 : 0)) {
    if (equalsIgnoreCase(entryName(entry), path.back())) return entry;
  }
  fail(api::ERROR_ENTRY_NOT_FOUND, trf("找不到 {front}", {{"front", path.back()}}));
}

std::string SyDosFileSystem::entryName(const std::uint8_t* entry) {
  std::string name = namePart(entry, 8);
  const std::string extension = namePart(entry + 8, 3);
  if (!extension.empty()) name += "." + extension;
  return name;
}

std::vector<std::uint8_t> SyDosFileSystem::fileContent(const std::uint8_t* entry) const {
  const std::uint32_t size = entrySize(entry);
  std::vector<std::uint8_t> content;
  content.reserve(size);
  unsigned slot = entry[15];
  std::size_t remaining = size;
  unsigned sector = 0;
  while (remaining > 0) {
    if (slot >= SLOTS) fail(api::ERROR_CORRUPT, tr("文件的槽链无效，文件系统已损坏"));
    const std::uint8_t* page = sectorAt(slot, sector);
    const std::size_t take = std::min(remaining, SECTOR_SIZE);
    content.insert(content.end(), page, page + take);
    remaining -= take;
    if (remaining == 0) break;
    ++sector;
    if (sector == SECTORS) {
      sector = 0;
      const std::uint8_t next = fat()[slot];
      if (next >= SLOTS || next == slot) fail(api::ERROR_CORRUPT, tr("文件的槽链断了，文件系统已损坏"));
      slot = next;
    }
  }
  return content;
}

api::FileSystemSpace SyDosFileSystem::space() {
  std::uint64_t capacity = 0;
  std::uint64_t free = 0;
  for (unsigned slot = 0; slot < SLOTS; ++slot) {
    const std::uint8_t value = fat()[slot];
    if (value != FAT_RESERVED) capacity += SECTORS * SECTOR_SIZE;
    if (value == FAT_FREE) free += SECTORS * SECTOR_SIZE;
  }
  return api::FileSystemSpace{capacity, free};
}

std::vector<api::DiskEntry> SyDosFileSystem::list(const api::EntryPath& directory) {
  std::vector<api::DiskEntry> result;
  const unsigned slot = resolveDirectory(directory);
  for (const std::uint8_t* entry : directoryEntries(image_.data(), slot, slot == 0 ? 2 : 0)) {
    api::DiskEntry item;
    item.name = entryName(entry);
    item.directory = isDirectory(entry);
    if (item.directory) {
      item.type = tr("文件夹");
    } else {
      const std::string extension = namePart(entry + 8, 3);
      item.type = extension.empty() ? tr("文件") : upperAscii(extension);
      item.size = static_cast<std::int64_t>(entrySize(entry));
    }
    item.locked = (entry[11] & ATTR_READ_ONLY) != 0;
    result.push_back(std::move(item));
  }
  return result;
}

void SyDosFileSystem::rename(const api::EntryPath&, const std::string&) { failReadOnly(); }

void SyDosFileSystem::remove(const api::EntryPath&) { failReadOnly(); }

void SyDosFileSystem::move(const api::EntryPath&, const api::EntryPath&) { failReadOnly(); }

void SyDosFileSystem::makeDirectory(const api::EntryPath&, const std::string&) { failReadOnly(); }

api::ExportedFile SyDosFileSystem::readFile(const api::EntryPath& entry) {
  const std::uint8_t* found = findEntry(entry);
  if (isDirectory(found)) fail(api::ERROR_UNSUPPORTED, tr("文件夹不能当作文件读取"));
  api::ExportedFile file;
  file.name = entryName(found);
  file.data = fileContent(found);
  return file;
}

std::string SyDosFileSystem::writeFile(const api::EntryPath&, const std::string&, std::span<const std::uint8_t>) { failReadOnly(); }

}  // namespace ember::logic::filemanager