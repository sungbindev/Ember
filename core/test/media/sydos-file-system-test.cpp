/*
 * ------------------------------------------------------------------------
 * 名称：sydos-file-system-test.cpp
 * 说明：灵童 SY-DOS 文件系统的测试：构造的盘能列目录、进子目录、按槽链读文件、算容量，
 *       槽链断了报损坏，写操作报只读；真实 WPS 盘的 WOZ2 镜像能解码并认出 SY-DOS，
 *       目录、子目录与文件内容和真机一致；空白镜像种类里有灵童盘，生成的空盘能打开且目录为空，
 *       编码与解码逐字节互逆。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-25
 * 备注：真实镜像在仓库 reference/floppy-images/灵童/，找不到时用例跳过。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "contracts/filemanager/filemanager-error.hpp"
#include "logic/filemanager/disk-image-opener.hpp"
#include "logic/filemanager/sydos-file-system.hpp"
#include "shared/disk/lingtong-image.hpp"
#include "shared/errors/core-error.hpp"
#include "../support/real-rom-support.hpp"

namespace {

using ember::logic::filemanager::SyDosFileSystem;
namespace disk = ember::shared::disk;
namespace api = ember::contracts::filemanager;

constexpr std::size_t SECTOR = disk::LINGTONG_SECTOR_SIZE;
constexpr unsigned SECTORS = disk::LINGTONG_SECTORS_PER_SLOT;

std::uint8_t* sectorAt(std::vector<std::uint8_t>& image, unsigned slot, unsigned sector) {
  return image.data() + (static_cast<std::size_t>(slot) * SECTORS + sector) * SECTOR;
}

/** 写一个目录项：名 8＋扩展名 3（空格补齐）＋属性＋大小 3 小端＋起始槽。 */
void putEntry(std::uint8_t* entry, const std::string& name, const std::string& extension, std::uint8_t attr, std::uint32_t size, std::uint8_t slot) {
  std::memset(entry, ' ', 11);
  std::memcpy(entry, name.data(), name.size());
  std::memcpy(entry + 8, extension.data(), extension.size());
  entry[11] = attr;
  entry[12] = static_cast<std::uint8_t>(size & 0xFFU);
  entry[13] = static_cast<std::uint8_t>((size >> 8) & 0xFFU);
  entry[14] = static_cast<std::uint8_t>((size >> 16) & 0xFFU);
  entry[15] = slot;
}

/** 构造一张最小的 SY-DOS 盘：引导与参数签名、FAT、根目录一个文件一个子目录，子目录里一个文件。 */
std::vector<std::uint8_t> makeDisk() {
  std::vector<std::uint8_t> image(disk::LINGTONG_IMAGE_SIZE, 0);
  // 引导扇区是非零的文字：根目录从扇区 2 起，不能把引导文字当目录项
  std::memcpy(sectorAt(image, 0, 0), "\x01$$\x01Non system disk.\x01\x01Press any key when ready.\x01\x01Start SY-DOS 6.22", 66);
  std::uint8_t* parameters = sectorAt(image, 0, 1);
  parameters[0] = static_cast<std::uint8_t>(SECTORS);
  std::memcpy(parameters + 0x30, "SY-DOS 6.22", 11);
  parameters[0x3E] = 0xE0;
  parameters[0x3F] = 0xE0;
  std::uint8_t* fat = parameters + 0x40;
  fat[1] = 2;  // HELLO.TXT 占槽 1 全部 36 扇区后接槽 2
  fat[2] = 0xFF;
  fat[3] = 0xFE;  // 空闲
  fat[5] = 0xFD;  // 子目录 SUB
  fat[7] = 0xFF;  // INNER.BIN
  std::uint8_t* root = sectorAt(image, 0, 2);
  putEntry(root, "HELLO", "TXT", 0x00, SECTORS * SECTOR + 10, 1);
  putEntry(root + 16, "SUB", "", 0x40, 0, 5);
  std::uint8_t* sub = sectorAt(image, 5, 0);
  putEntry(sub, ".", "", 0x40, 0, 5);
  putEntry(sub + 16, "..", "", 0x40, 0, 0);
  putEntry(sub + 32, "INNER", "BIN", 0x01, 5, 7);
  // HELLO.TXT：槽 1 的 36 个扇区填 0x41，槽 2 扇区 0 的前 10 字节填 0x42
  for (unsigned sector = 0; sector < SECTORS; ++sector) std::memset(sectorAt(image, 1, sector), 0x41, SECTOR);
  std::memset(sectorAt(image, 2, 0), 0x42, 10);
  std::memset(sectorAt(image, 7, 0), 0x43, 5);
  return image;
}

TEST(SyDosFileSystem, ListsRootAndSubdirectoryAndReadsAcrossTheSlotChain) {
  std::vector<std::uint8_t> image = makeDisk();
  const auto fileSystem = SyDosFileSystem::open(image);
  ASSERT_NE(fileSystem, nullptr);
  EXPECT_EQ(fileSystem->traits().formatId, "sydos");
  EXPECT_FALSE(fileSystem->traits().writable);
  EXPECT_TRUE(fileSystem->traits().subdirectories);
  const auto root = fileSystem->list({});
  ASSERT_EQ(root.size(), 2U);
  EXPECT_EQ(root[0].name, "HELLO.TXT");
  EXPECT_EQ(root[0].type, "TXT");
  EXPECT_EQ(root[0].size, static_cast<std::int64_t>(SECTORS * SECTOR + 10));
  EXPECT_TRUE(root[1].directory);
  EXPECT_EQ(root[1].name, "SUB");
  EXPECT_EQ(root[1].size, 0);
  const auto sub = fileSystem->list({"SUB"});
  ASSERT_EQ(sub.size(), 1U) << "“.”与“..”不列出";
  EXPECT_EQ(sub[0].name, "INNER.BIN");
  EXPECT_TRUE(sub[0].locked);
  const auto hello = fileSystem->readFile({"HELLO.TXT"});
  ASSERT_EQ(hello.data.size(), SECTORS * SECTOR + 10) << "满 36 扇区经 FAT 换槽继续读";
  EXPECT_EQ(hello.data[0], 0x41);
  EXPECT_EQ(hello.data[SECTORS * SECTOR - 1], 0x41);
  EXPECT_EQ(hello.data[SECTORS * SECTOR], 0x42);
  EXPECT_EQ(hello.data.back(), 0x42);
  const auto inner = fileSystem->readFile({"SUB", "INNER.BIN"});
  EXPECT_EQ(inner.data, std::vector<std::uint8_t>(5, 0x43));
  const auto space = fileSystem->space();
  EXPECT_EQ(space.capacity, 5U * SECTORS * SECTOR) << "FAT 非 0 的槽（1、2、3、5、7）计入容量";
  EXPECT_EQ(space.free, 1U * SECTORS * SECTOR);
}

TEST(SyDosFileSystem, BrokenSlotChainAndMissingEntriesAreReported) {
  std::vector<std::uint8_t> image = makeDisk();
  sectorAt(image, 0, 1)[0x40 + 1] = 0xFF;  // HELLO.TXT 的链在槽 1 就结束，但大小要 37 个扇区
  const auto fileSystem = SyDosFileSystem::open(image);
  ASSERT_NE(fileSystem, nullptr);
  try {
    (void)fileSystem->readFile({"HELLO.TXT"});
    FAIL() << "槽链断了要报损坏";
  } catch (const ember::shared::CoreError& error) {
    EXPECT_EQ(error.code(), api::ERROR_CORRUPT);
  }
  try {
    (void)fileSystem->list({"NOPE"});
    FAIL() << "没有这个文件夹";
  } catch (const ember::shared::CoreError& error) {
    EXPECT_EQ(error.code(), api::ERROR_ENTRY_NOT_FOUND);
  }
}

TEST(SyDosFileSystem, WriteOperationsAreReadOnlyAndForeignImagesAreRejected) {
  std::vector<std::uint8_t> image = makeDisk();
  const auto fileSystem = SyDosFileSystem::open(image);
  ASSERT_NE(fileSystem, nullptr);
  try {
    fileSystem->remove({"HELLO.TXT"});
    FAIL() << "只读文件系统不能删除";
  } catch (const ember::shared::CoreError& error) {
    EXPECT_EQ(error.code(), api::ERROR_READ_ONLY);
  }
  std::vector<std::uint8_t> blank(disk::LINGTONG_IMAGE_SIZE, 0);
  EXPECT_EQ(SyDosFileSystem::open(blank), nullptr) << "没有 SY-DOS 签名不是灵童盘";
  std::vector<std::uint8_t> small(1024, 0);
  EXPECT_EQ(SyDosFileSystem::open(small), nullptr);
  std::vector<std::uint8_t> notWoz(64, 0);
  EXPECT_EQ(disk::decodeLingtongWoz(notWoz), std::nullopt);
}

TEST(SyDosFileSystem, BlankDiskWithoutVersionStringOpensWithAnEmptyRoot) {
  // 空白盘：有引导签名与参数标记，没有版本字符串，FAT 与目录全 0
  std::vector<std::uint8_t> image(disk::LINGTONG_IMAGE_SIZE, 0);
  std::memcpy(sectorAt(image, 0, 0) + 48, "Start SY-DOS 6.22", 17);
  std::uint8_t* parameters = sectorAt(image, 0, 1);
  parameters[0] = static_cast<std::uint8_t>(SECTORS);
  parameters[0x3E] = 0xE0;
  parameters[0x3F] = 0xE0;
  const auto fileSystem = SyDosFileSystem::open(image);
  ASSERT_NE(fileSystem, nullptr);
  EXPECT_TRUE(fileSystem->list({}).empty());
  EXPECT_EQ(fileSystem->space().capacity, 0U);
  EXPECT_EQ(fileSystem->space().free, 0U);
}

TEST(SyDosFileSystem, RealWpsDiskDecodesAndMatchesTheMachine) {
  std::vector<std::uint8_t> woz = ember::test::readReferenceFile("floppy-images/灵童/WPS6.0文字处理系统.woz");
  if (woz.empty()) GTEST_SKIP() << "reference 里没有灵童 WPS 盘";
  const auto decoded = disk::decodeLingtongWoz(woz);
  ASSERT_NE(decoded, std::nullopt);
  ASSERT_EQ(decoded->size(), disk::LINGTONG_IMAGE_SIZE);
  const ember::logic::filemanager::IdentifiedImage opened = ember::logic::filemanager::identifyImage(woz, "woz", nullptr);
  ASSERT_NE(opened.fileSystem, nullptr);
  EXPECT_EQ(opened.formatId, "sydos");
  const auto root = opened.fileSystem->list({});
  ASSERT_EQ(root.size(), 7U);
  EXPECT_EQ(root[4].name, "AUTOEXEC.BAT");
  EXPECT_EQ(root[6].name, "WPS.EXE");
  EXPECT_EQ(root[6].size, 7747);
  EXPECT_TRUE(root[3].directory) << "DOS 是子目录";
  const auto autoexec = opened.fileSystem->readFile({"AUTOEXEC.BAT"});
  const std::string text(autoexec.data.begin(), autoexec.data.end());
  EXPECT_EQ(text, "PROMPT $P$G\r\nWPS\r\n");
  const auto bat = opened.fileSystem->readFile({"WPS.BAT"});
  EXPECT_EQ(std::string(bat.data.begin(), bat.data.end()), "A:WPS.EXE\r\n");
  const auto dos = opened.fileSystem->list({"DOS"});
  ASSERT_EQ(dos.size(), 8U);
  EXPECT_EQ(dos[4].name, "FORMAT.COM");
  EXPECT_EQ(dos[4].size, 3215);
  const auto sydos = opened.fileSystem->readFile({"SYDOS.SYS"});
  EXPECT_EQ(sydos.data.size(), 20713U) << "SYDOS.SYS 跨槽 2→3→4 共 81 个扇区";
}

TEST(SyDosFileSystem, RealBlankDiskOpensEmptyAndFontDiskIsADataDisk) {
  std::vector<std::uint8_t> blank = ember::test::readReferenceFile("floppy-images/灵童/空白磁盘.woz");
  if (blank.empty()) GTEST_SKIP() << "reference 里没有灵童空白盘";
  const ember::logic::filemanager::IdentifiedImage openedBlank = ember::logic::filemanager::identifyImage(blank, "woz", nullptr);
  ASSERT_NE(openedBlank.fileSystem, nullptr) << "空白盘有 SY-DOS 引导与参数标记，要能打开";
  EXPECT_EQ(openedBlank.formatId, "sydos");
  EXPECT_TRUE(openedBlank.fileSystem->list({}).empty());
  std::vector<std::uint8_t> font = ember::test::readReferenceFile("floppy-images/灵童/仿宋体字库.woz");
  if (font.empty()) GTEST_SKIP() << "reference 里没有灵童字库盘";
  const ember::logic::filemanager::IdentifiedImage openedFont = ember::logic::filemanager::identifyImage(font, "woz", nullptr);
  EXPECT_EQ(openedFont.fileSystem, nullptr) << "字库盘没有文件系统";
  EXPECT_EQ(openedFont.formatName, "无文件系统的数据盘");
}

TEST(SyDosFileSystem, BlankKindCreatesAFormattedWozDiskWithAnEmptyRoot) {
  const auto& kinds = ember::logic::filemanager::blankImageKinds();
  const auto found = std::find_if(kinds.begin(), kinds.end(), [](const ember::logic::filemanager::BlankImageKind& kind) { return kind.id == "sydos"; });
  ASSERT_NE(found, kinds.end()) << "新建空白镜像的种类里要有灵童盘";
  EXPECT_EQ(found->extension, "woz");
  // 灵童盘紧跟 3.5 英寸三个之后：前一项是 2.88 MB，后一项是 5.25 英寸 1.2 MB
  ASSERT_GT(found - kinds.begin(), 0);
  EXPECT_EQ((found - 1)->id, "fat2880");
  ASSERT_LT(found + 1, kinds.end());
  EXPECT_EQ((found + 1)->id, "fat1200");
  std::vector<std::uint8_t> woz = ember::logic::filemanager::createBlankImage("sydos");
  ASSERT_FALSE(woz.empty());
  const ember::logic::filemanager::IdentifiedImage opened = ember::logic::filemanager::identifyImage(woz, "woz", nullptr);
  ASSERT_NE(opened.fileSystem, nullptr) << "生成的空盘要能认出 SY-DOS";
  EXPECT_EQ(opened.formatId, "sydos");
  EXPECT_TRUE(opened.fileSystem->list({}).empty());
}

TEST(SyDosFileSystem, FormatWritesOfficialBootAndBlankParameterFields) {
  std::vector<std::uint8_t> image(disk::LINGTONG_IMAGE_SIZE, 0xAA);
  SyDosFileSystem::format(image);
  const std::string boot(image.begin(), image.begin() + SECTOR);
  EXPECT_NE(boot.find("SY-DOS"), std::string::npos) << "引导扇区带 SY-DOS 字样";
  const std::uint8_t* parameters = sectorAt(image, 0, 1);
  EXPECT_EQ(parameters[0], SECTORS);
  EXPECT_EQ(parameters[0x3E], 0xE0);
  EXPECT_EQ(parameters[0x3F], 0xE0);
  for (unsigned i = 0; i < 160; ++i) EXPECT_EQ(parameters[0x40 + i], 0) << "空白盘 FAT 全 0";
  for (std::size_t i = 0; i < SECTOR; ++i) {
    EXPECT_EQ(sectorAt(image, 0, 2)[i], 0) << "根目录为空";
    EXPECT_EQ(sectorAt(image, disk::LINGTONG_SLOTS - 1, SECTORS - 1)[i], 0) << "其余扇区全 0";
  }
  const auto fileSystem = SyDosFileSystem::open(image);
  ASSERT_NE(fileSystem, nullptr);
  EXPECT_TRUE(fileSystem->list({}).empty());
}

TEST(SyDosFileSystem, EncodeAndDecodeRoundTripEverySector) {
  std::vector<std::uint8_t> image = makeDisk();
  // 最后一个槽的最后一个扇区也填上图案，覆盖高磁道与末尾扇区
  for (std::size_t i = 0; i < SECTOR; ++i) sectorAt(image, disk::LINGTONG_SLOTS - 1, SECTORS - 1)[i] = static_cast<std::uint8_t>(i);
  const std::vector<std::uint8_t> woz = disk::encodeLingtongWoz(image);
  ASSERT_FALSE(woz.empty());
  const auto decoded = disk::decodeLingtongWoz(woz);
  ASSERT_NE(decoded, std::nullopt);
  EXPECT_EQ(*decoded, image) << "编码后解码要逐字节还原全部 5760 个扇区";
  EXPECT_TRUE(disk::encodeLingtongWoz(std::vector<std::uint8_t>(1024, 0)).empty()) << "大小不对时不编码";
}

}  // namespace