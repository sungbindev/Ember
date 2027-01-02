/*
 * ------------------------------------------------------------------------
 * 名称：filemanager-rules.cpp
 * 说明：媒体库规则的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-25
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "logic/filemanager/filemanager-rules.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

#include "shared/i18n/i18n.hpp"
#include "shared/update/update-manifest.hpp"

namespace ember::win32::logic {

using ::ember::i18n::tr;
using ::ember::i18n::trf;

namespace {

constexpr double kKilobyte = 1024.0;
constexpr double kMegabyte = 1024.0 * 1024.0;
/** 新建文件夹的基础名：所有文件系统都认的短名称。 */
constexpr const char* kFolderBaseName = "NEWDIR";
/** 序号最大到多少（再大就放弃加序号）。 */
constexpr int kMaxFolderNumber = 999;

/** 保留最多 decimals 位小数并去掉末尾的 0。 */
std::string trimmed(double value, int decimals) {
  char buffer[64];
  std::snprintf(buffer, sizeof(buffer), "%.*f", decimals, value);
  std::string text = buffer;
  if (text.find('.') != std::string::npos) {
    while (!text.empty() && text.back() == '0') text.pop_back();
    if (!text.empty() && text.back() == '.') text.pop_back();
  }
  return text;
}

std::string upper(std::string text) {
  for (char& c : text) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  return text;
}

/** 读必填的字符串字段。 */
bool readString(const nlohmann::json& object, const char* name, std::string& out) {
  const auto found = object.find(name);
  if (found == object.end() || !found->is_string()) return false;
  out = found->get<std::string>();
  return true;
}

bool readBool(const nlohmann::json& object, const char* name, bool& out) {
  const auto found = object.find(name);
  if (found == object.end() || !found->is_boolean()) return false;
  out = found->get<bool>();
  return true;
}

bool readInteger(const nlohmann::json& object, const char* name, std::uint64_t& out) {
  const auto found = object.find(name);
  if (found == object.end() || !found->is_number_integer() || found->get<std::int64_t>() < 0) return false;
  out = found->get<std::uint64_t>();
  return true;
}

}  // namespace

std::string imageSizeText(std::uint64_t bytes) {
  const double value = static_cast<double>(bytes);
  if (value >= kMegabyte) return trimmed(value / kMegabyte, 2) + " MB";
  if (value >= kKilobyte) return trimmed(value / kKilobyte, 1) + " KB";
  return trf("{bytes} 字节", {{"bytes", bytes}});
}

std::string entrySizeText(std::uint64_t bytes, bool allocated) {
  std::string digits = std::to_string(bytes);
  std::string grouped;
  for (std::size_t i = 0; i < digits.size(); ++i) {
    if (i > 0 && (digits.size() - i) % 3 == 0) grouped.push_back(',');
    grouped.push_back(digits[i]);
  }
  return allocated ? "≈" + grouped : grouped;
}

std::optional<ParsedTree> parseTree(const nlohmann::json& result) {
  if (!result.is_object()) return std::nullopt;
  ParsedTree tree;
  if (const auto root = result.find("root"); root != result.end() && root->is_string()) tree.root = root->get<std::string>();
  if (!readBool(result, "available", tree.available)) return std::nullopt;
  const auto nodes = result.find("nodes");
  if (nodes == result.end() || !nodes->is_array()) return std::nullopt;
  for (const nlohmann::json& item : *nodes) {
    if (!item.is_object()) return std::nullopt;
    contracts::DiskTreeNode node;
    if (!readString(item, "path", node.path) || !readString(item, "name", node.name) || !readBool(item, "directory", node.directory) || !readString(item, "kind", node.kind) || !readInteger(item, "size", node.size)) {
      return std::nullopt;
    }
    tree.nodes.push_back(std::move(node));
  }
  return tree;
}

std::optional<ParsedList> parseList(const nlohmann::json& result) {
  if (!result.is_object()) return std::nullopt;
  ParsedList list;
  const auto system = result.find("fileSystem");
  if (system == result.end() || !system->is_object()) return std::nullopt;
  if (!readString(*system, "format", list.format) || !readString(*system, "formatName", list.formatName) || !readBool(*system, "writable", list.writable) || !readBool(*system, "subdirectories", list.subdirectories)) return std::nullopt;
  if (const auto sectors = system->find("sectorsPerTrack"); sectors != system->end() && sectors->is_number_integer()) list.sectorsPerTrack = static_cast<int>(sectors->get<std::int64_t>());
  if (const auto drive = result.find("drive"); drive != result.end() && drive->is_number_integer()) list.drive = static_cast<int>(drive->get<std::int64_t>());
  if (const auto reason = result.find("readOnlyReason"); reason != result.end() && reason->is_string()) list.readOnlyReason = reason->get<std::string>();
  std::uint64_t depth = 0;
  if (!readInteger(result, "undoDepth", depth) || !readInteger(result, "capacity", list.capacity) || !readInteger(result, "freeSpace", list.freeSpace)) return std::nullopt;
  list.undoDepth = static_cast<int>(depth);
  const auto entries = result.find("entries");
  if (entries == result.end() || !entries->is_array()) return std::nullopt;
  for (const nlohmann::json& item : *entries) {
    if (!item.is_object()) return std::nullopt;
    contracts::DiskEntryRow row;
    std::uint64_t size = 0;
    bool allocated = false;
    if (!readString(item, "name", row.name) || !readBool(item, "directory", row.directory) || !readString(item, "type", row.type) || !readInteger(item, "size", size) || !readBool(item, "sizeIsAllocated", allocated) ||
        !readString(item, "modified", row.modified) || !readBool(item, "locked", row.locked)) {
      return std::nullopt;
    }
    if (!row.directory) row.size = entrySizeText(size, allocated);
    list.entries.push_back(std::move(row));
  }
  return list;
}

std::optional<std::vector<contracts::DiskBlankKind>> parseBlankKinds(const nlohmann::json& result) {
  if (!result.is_object()) return std::nullopt;
  const auto kinds = result.find("kinds");
  if (kinds == result.end() || !kinds->is_array()) return std::nullopt;
  std::vector<contracts::DiskBlankKind> parsed;
  for (const nlohmann::json& item : *kinds) {
    contracts::DiskBlankKind kind;
    if (!item.is_object() || !readString(item, "id", kind.id) || !readString(item, "title", kind.title)) return std::nullopt;
    parsed.push_back(std::move(kind));
  }
  return parsed;
}

std::optional<ParsedCartridgeHeader> parseCartridgeHeader(const nlohmann::json& result) {
  if (!result.is_object()) return std::nullopt;
  const auto header = result.find("header");
  if (header == result.end() || !header->is_object()) return std::nullopt;
  ParsedCartridgeHeader parsed;
  if (!readInteger(*header, "mapper", parsed.mapper) || !readInteger(*header, "variant", parsed.variant) || !readInteger(*header, "prgSize", parsed.prgSize) ||
      !readInteger(*header, "fileSize", parsed.fileSize) || !readString(*header, "crc32File", parsed.crc32File) || !readString(*header, "crc32Prg", parsed.crc32Prg) ||
      !readBool(result, "package", parsed.package)) {
    return std::nullopt;
  }
  if (parsed.package) {
    // 游戏包只用包内插件：匹配到或失败原因必有一项
    const auto match = result.find("match");
    const auto failure = result.find("matchError");
    if (match != result.end() && match->is_object()) {
      std::string id;
      std::string name;
      std::string version;
      if (!readString(*match, "pluginId", id) || !readString(*match, "pluginName", name) || !readString(*match, "pluginVersion", version)) return std::nullopt;
      parsed.plugin = trf("{name} {version}（{id}）", {{"name", name}, {"version", version}, {"id", id}});
    } else if (failure != result.end() && failure->is_object()) {
      if (!readString(*failure, "message", parsed.plugin)) return std::nullopt;
    } else {
      return std::nullopt;
    }
  }
  return parsed;
}

std::vector<contracts::CartridgePropertyRow> buildCartridgeProperties(const ParsedCartridgeHeader& header) {
  std::vector<contracts::CartridgePropertyRow> rows{
      {tr("mapper"), std::to_string(header.mapper)},
      {tr("变体"), std::to_string(header.variant)},
      {tr("程序区"), imageSizeText(header.prgSize)},
      {tr("文件大小"), entrySizeText(header.fileSize, false)},
      {tr("文件 CRC32"), header.crc32File},
      {tr("程序区 CRC32"), header.crc32Prg},
  };
  if (header.package) rows.push_back({tr("mapper 插件"), header.plugin});
  return rows;
}

std::optional<std::vector<contracts::DiskExportItem>> parseExport(const nlohmann::json& result) {
  if (!result.is_object()) return std::nullopt;
  const auto items = result.find("items");
  if (items == result.end() || !items->is_array()) return std::nullopt;
  std::vector<contracts::DiskExportItem> parsed;
  for (const nlohmann::json& item : *items) {
    if (!item.is_object()) return std::nullopt;
    contracts::DiskExportItem exported;
    std::string content;
    const auto path = item.find("path");
    if (path == item.end() || !path->is_array() || path->empty() || !readBool(item, "directory", exported.directory) || !readString(item, "content", content)) return std::nullopt;
    for (const nlohmann::json& part : *path) {
      if (!part.is_string()) return std::nullopt;
      if (!exported.path.empty()) exported.path.push_back('/');
      exported.path += part.get<std::string>();
    }
    if (!exported.directory) {
      auto decoded = shared::base64Decode(content);
      if (!decoded) return std::nullopt;
      exported.content = std::move(*decoded);
    }
    parsed.push_back(std::move(exported));
  }
  return parsed;
}

std::string diskErrorText(const std::string& code, const std::string& message) { return message.empty() ? code : message; }

std::string uniqueFolderName(const std::vector<contracts::DiskEntryRow>& entries) {
  const auto taken = [&entries](const std::string& name) {
    return std::any_of(entries.begin(), entries.end(), [&name](const contracts::DiskEntryRow& row) { return upper(row.name) == name; });
  };
  std::string name = kFolderBaseName;
  for (int number = 1; taken(name) && number <= kMaxFolderNumber; ++number) name = kFolderBaseName + std::to_string(number);
  return name;
}

std::string windowsPath(std::string root, const std::string& relative) {
  while (!root.empty() && (root.back() == '/' || root.back() == '\\')) root.pop_back();
  std::string full = root + "/" + relative;
  std::replace(full.begin(), full.end(), '/', '\\');
  return full;
}

}  // namespace ember::win32::logic
