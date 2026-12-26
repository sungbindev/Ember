/*
 * ------------------------------------------------------------------------
 * 名称：sydos-file-system.hpp
 * 说明：灵童 SY-DOS 软盘的文件系统：160 槽（柱面×2＋磁头）、每槽 36 个扇区，只读（列目录、导出文件），
 *       以及空白盘格式化（format，媒体库“新建空白镜像”用）。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-26
 * 备注：格式经真机镜像与 SY-DOS 内核运行核对（machines/lingtong/disk-re/README.md）。
 *       槽 0 的扇区 0 是引导扇区（含“SY-DOS”字样），扇区 1 是参数块（+0 是 36，+0x3E 是 e0 e0 标记，+0x40 起 160 字节 FAT），
 *       根目录从扇区 2 起，子目录从扇区 0 起；空白盘没有版本字符串，FAT 与目录全 0；
 *       FAT 每槽一字节，值是文件的下一槽，FF 链尾、FE 空闲、FD 目录占用、00 保留；
 *       目录项 16 字节：名 8＋扩展名 3＋属性 1＋大小 3（小端，字节数）＋起始槽 1；
 *       属性 0x40 是目录（大小为 0，起始槽是目录所在槽），子目录前两项是“.”与“..”；
 *       文件数据从起始槽的扇区 0 起连续存放，满 36 个扇区经 FAT 换到下一槽。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "contracts/filemanager/disk-file-system.hpp"

namespace ember::logic::filemanager {

/** 灵童 SY-DOS 文件系统（只读）。 */
class SyDosFileSystem final : public contracts::filemanager::DiskFileSystem {
 public:
  /**
   * 打开解码后的灵童盘扇区镜像（shared::disk::decodeLingtongWoz 的结果）。
   * @param image 镜像字节，只读；必须活得比返回的对象久。
   * @return 大小不对、参数扇区标记不符或引导扇区没有 SY-DOS 字样时为空。
   */
  [[nodiscard]] static std::unique_ptr<SyDosFileSystem> open(std::vector<std::uint8_t>& image);

  /**
   * 把解码后的扇区镜像格式化成一张空白 SY-DOS 盘（媒体库“新建空白镜像”用）。
   * 引导扇区用 SY-DOS 官方引导代码（与 DOS6.2 系统盘逐字节一致），参数扇区按格式字段生成：
   * 每面 36 扇区、+0x3E 是 e0 e0 标记、FAT 全 0（都保留），没有卷标与版本字符串，根目录为空。
   * @param image LINGTONG_IMAGE_SIZE 字节的扇区镜像，全部内容被重写。
   */
  static void format(std::vector<std::uint8_t>& image);

  [[nodiscard]] const contracts::filemanager::FileSystemTraits& traits() const override { return traits_; }
  [[nodiscard]] contracts::filemanager::FileSystemSpace space() override;
  [[nodiscard]] std::vector<contracts::filemanager::DiskEntry> list(const contracts::filemanager::EntryPath& directory) override;
  void rename(const contracts::filemanager::EntryPath& entry, const std::string& name) override;
  void remove(const contracts::filemanager::EntryPath& entry) override;
  void move(const contracts::filemanager::EntryPath& entry, const contracts::filemanager::EntryPath& targetDirectory) override;
  void makeDirectory(const contracts::filemanager::EntryPath& directory, const std::string& name) override;
  [[nodiscard]] contracts::filemanager::ExportedFile readFile(const contracts::filemanager::EntryPath& entry) override;
  std::string writeFile(const contracts::filemanager::EntryPath& directory, const std::string& windowsName, std::span<const std::uint8_t> content) override;

 private:
  explicit SyDosFileSystem(std::vector<std::uint8_t>& image);

  [[nodiscard]] const std::uint8_t* sectorAt(unsigned slot, unsigned sector) const;
  [[nodiscard]] const std::uint8_t* fat() const { return sectorAt(0, 1) + 0x40; }
  /** 按路径逐级找目录，返回目录所在的槽；找不到时抛 entryNotFound。 */
  [[nodiscard]] unsigned resolveDirectory(const contracts::filemanager::EntryPath& path) const;
  /** 按路径找到文件的目录项。 */
  [[nodiscard]] const std::uint8_t* findEntry(const contracts::filemanager::EntryPath& path) const;
  /** 目录项的显示名称（名与扩展名去尾部空格，用点连接）。 */
  [[nodiscard]] static std::string entryName(const std::uint8_t* entry);
  /** 读出文件内容（按大小截断）；链断了或槽号无效时抛 corrupt。 */
  [[nodiscard]] std::vector<std::uint8_t> fileContent(const std::uint8_t* entry) const;

  std::vector<std::uint8_t>& image_;
  contracts::filemanager::FileSystemTraits traits_;
};

}  // namespace ember::logic::filemanager