/*
 * ------------------------------------------------------------------------
 * 名称：filemanager-rules.hpp
 * 说明：媒体库的规则：读取核心的目录树、镜像里文件列表、空白镜像种类与导出内容、卡带的文件头属性，把大小与格式转成界面要显示的文字，以及自动取新建文件夹的名称。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-25
 * 备注：读取时逐项检查，内容不合格就整体返回空值；纯函数，不访问核心与界面。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "contracts/filemanager/filemanager-model.hpp"

namespace ember::win32::logic {

/** 镜像文件大小的文字：1.44 MB、720 KB。 */
[[nodiscard]] std::string imageSizeText(std::uint64_t bytes);

/** 文件大小的文字：带千位分隔，占用空间而不是准确字节数时前面加“≈”。 */
[[nodiscard]] std::string entrySizeText(std::uint64_t bytes, bool allocated);

/** filemanager.tree 的结果：一个文件夹里的直接内容。 */
struct ParsedTree {
  std::string root;
  bool available{false};
  std::vector<contracts::DiskTreeNode> nodes;
};

/** 解析 filemanager.tree 的结果；内容不合格时为空。 */
[[nodiscard]] std::optional<ParsedTree> parseTree(const nlohmann::json& result);

/** filemanager.list 的结果（只含镜像里文件列表与文件系统的部分，选中的镜像与文件夹由控制器填）。 */
struct ParsedList {
  std::string format;
  std::string formatName;
  bool writable{false};
  bool subdirectories{false};
  /** 每道的扇区数（苹果 DOS 与金字塔 DOS）；不按苹果扇区算的文件系统为 0，概况行不显示。 */
  int sectorsPerTrack{0};
  /** 文件系统的容量与可用空间（字节）。 */
  std::uint64_t capacity{0};
  std::uint64_t freeSpace{0};
  int drive{-1};
  std::string readOnlyReason;
  int undoDepth{0};
  std::vector<contracts::DiskEntryRow> entries;
};

/** 解析 filemanager.list 的结果；内容不合格时为空。 */
[[nodiscard]] std::optional<ParsedList> parseList(const nlohmann::json& result);

/** 解析 filemanager.blankKinds 的结果；内容不合格时为空。 */
[[nodiscard]] std::optional<std::vector<contracts::DiskBlankKind>> parseBlankKinds(const nlohmann::json& result);

/** cartridges.parseHeader 的结果（只取属性清单要用的部分）。 */
struct ParsedCartridgeHeader {
  std::uint64_t mapper{0};
  std::uint64_t variant{0};
  std::uint64_t prgSize{0};
  std::uint64_t fileSize{0};
  std::string crc32File;
  std::string crc32Prg;
  /** 是不是 .enes 游戏包。 */
  bool package{false};
  /** 游戏包的 mapper 插件：匹配到是名称、版本与标识的文字，没匹配到是失败原因。 */
  std::string plugin;
};

/** 解析 cartridges.parseHeader 的结果；内容不合格时为空。 */
[[nodiscard]] std::optional<ParsedCartridgeHeader> parseCartridgeHeader(const nlohmann::json& result);

/** 卡带属性清单：mapper、变体、程序区、文件大小、文件 CRC32、程序区 CRC32，游戏包再加 mapper 插件。 */
[[nodiscard]] std::vector<contracts::CartridgePropertyRow> buildCartridgeProperties(const ParsedCartridgeHeader& header);

/** 解析 filemanager.readEntries 的结果（Base64 解码文件内容）；内容不合格时为空。 */
[[nodiscard]] std::optional<std::vector<contracts::DiskExportItem>> parseExport(const nlohmann::json& result);

/** 核心错误给用户看的文字：核心已经给了说明就用它，否则用错误码。 */
[[nodiscard]] std::string diskErrorText(const std::string& code, const std::string& message);

/** 新建文件夹的名称：基础名不重名就用基础名，否则在后面加序号。 */
[[nodiscard]] std::string uniqueFolderName(const std::vector<contracts::DiskEntryRow>& entries);

/** 目录（Windows 路径）里相对路径（用 / 分隔）对应的 Windows 完整路径。 */
[[nodiscard]] std::string windowsPath(std::string root, const std::string& relative);

}  // namespace ember::win32::logic
