/*
 * ------------------------------------------------------------------------
 * 名称：machines-rules.cpp
 * 说明：机型模块纯规则的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-21
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "logic/machines/machines-rules.hpp"

#include <algorithm>
#include <cmath>

#include "shared/i18n/i18n.hpp"





namespace ember::win32::logic {

using ::ember::i18n::tr;
using ::ember::i18n::trf;
using ::ember::i18n::trNoop;

namespace {

/** 用户可见的文字。 */
constexpr const char* kFailed = trNoop("操作失败。");
constexpr const char* kNoRom = trNoop("未添加");
constexpr const char* kUnsupported = trNoop("暂未支持");

std::string stringField(const nlohmann::json& object, const char* name) {
  const auto found = object.find(name);
  return found != object.end() && found->is_string() ? found->get<std::string>() : std::string();
}

/** 文件大小的文字：KB，四舍五入。 */
std::string sizeText(std::int64_t bytes) {
  const auto kilobytes = static_cast<std::int64_t>(std::floor(static_cast<double>(bytes) / 1024.0 + 0.5));
  return std::to_string(kilobytes) + " KB";
}

bool boolField(const nlohmann::json& object, const char* name) {
  const auto found = object.find(name);
  return found != object.end() && found->is_boolean() && found->get<bool>();
}

std::optional<std::int64_t> integerField(const nlohmann::json& object, const char* name) {
  const auto found = object.find(name);
  if (found == object.end() || !found->is_number_integer()) return std::nullopt;
  return found->get<std::int64_t>();
}

}  // namespace

std::optional<Machine> parseRomMachine(const nlohmann::json& machine) {
  if (!machine.is_object() || stringField(machine, "id").empty()) return std::nullopt;
  Machine result;
  result.id = stringField(machine, "id");
  result.name = stringField(machine, "name");
  result.needsRom = boolField(machine, "needsRom");
  result.supported = boolField(machine, "supported");
  const auto rom = machine.find("rom");
  if (rom != machine.end() && rom->is_object()) {
    result.hasRom = true;
    result.romFileName = stringField(*rom, "fileName");
    result.romSize = integerField(*rom, "size").value_or(0);
  }
  return result;
}

std::optional<std::vector<Machine>> parseRomMachines(const nlohmann::json& result) {
  const auto machines = result.is_object() ? result.find("machines") : result.end();
  if (machines == result.end() || !machines->is_array()) return std::nullopt;
  std::vector<Machine> list;
  for (const auto& item : *machines) {
    if (auto machine = parseRomMachine(item)) list.push_back(std::move(*machine));
  }
  return list;
}

std::string romStatusText(const Machine& machine) {
  if (!machine.supported) return tr(kUnsupported);
  if (!machine.hasRom) return tr(kNoRom);
  return machine.romFileName + "（" + sizeText(machine.romSize) + "）";
}

std::vector<contracts::RomRow> buildRomRows(const std::vector<Machine>& machines) {
  std::vector<contracts::RomRow> rows;
  for (const Machine& machine : machines) {
    if (machine.needsRom) rows.push_back({machine.id, machine.name, romStatusText(machine), machine.hasRom, machine.supported});
  }
  return rows;
}

std::optional<RomImport> parseRomImport(const nlohmann::json& result) {
  const auto added = result.is_object() ? result.find("added") : result.end();
  const auto skipped = result.is_object() ? result.find("skipped") : result.end();
  if (added == result.end() || !added->is_array() || skipped == result.end() || !skipped->is_array()) return std::nullopt;
  RomImport summary;
  summary.added = static_cast<int>(added->size());
  summary.unrecognized = static_cast<int>(std::count_if(skipped->begin(), skipped->end(), [](const nlohmann::json& item) { return item.is_object(); }));
  summary.versions = static_cast<int>(integerField(result, "versions").value_or(0));
  summary.cards = static_cast<int>(integerField(result, "cards").value_or(0));
  return summary;
}

namespace {

/** 添加结果通知的后缀：扩展卡数与认不出的文件数（没有的项不写）。 */
std::string importSuffix(const RomImport& import) {
  std::string suffix;
  if (import.cards > 0) suffix += trf("；已添加 {cards} 张扩展卡，在设备面板的扩展槽里插卡", {{"cards", import.cards}});
  if (import.unrecognized > 0) suffix += trf("；{unrecognized} 个文件认不出是哪个机型的 ROM，已跳过", {{"unrecognized", import.unrecognized}});
  return suffix;
}

/** 添加结果的通知：有机型选用了 ROM 是成功；只保存了文件（各机型已有 ROM）或扩展卡也是成功，并提示去“替换”里选；什么都没有是警告。 */
std::pair<std::string, contracts::NotificationLevel> importNotice(const RomImport& import, const std::string& added, const std::string& saved, const std::string& none) {
  std::string text;
  if (import.added > 0) text = added;
  else if (import.versions > 0) text = saved;
  else if (import.cards > 0) text = tr("已添加扩展卡");
  else text = none;
  text += importSuffix(import);
  return {text, import.added > 0 || import.versions > 0 || import.cards > 0 ? contracts::NotificationLevel::Success : contracts::NotificationLevel::Warning};
}

}  // namespace

std::pair<std::string, contracts::NotificationLevel> romImportNotice(const RomImport& import) {
  return importNotice(import, trf("已从目录添加 {added} 个机型的 ROM", {{"added", import.added}}), trf("已从目录保存 {versions} 个 ROM 文件，各机型已有 ROM，可点“替换”选择版本", {{"versions", import.versions}}), tr("目录里没有可添加的 ROM"));
}

std::pair<std::string, contracts::NotificationLevel> romDownloadNotice(const RomImport& import) {
  return importNotice(import, trf("已下载并添加 {added} 个机型的 ROM", {{"added", import.added}}), trf("已下载 {versions} 个 ROM 文件，各机型已有 ROM，可点“替换”选择版本", {{"versions", import.versions}}), tr("ROM 包里没有可添加的文件"));
}

std::optional<std::vector<RomVersion>> parseRomVersions(const nlohmann::json& result) {
  const auto versions = result.is_object() ? result.find("versions") : result.end();
  if (versions == result.end() || !versions->is_array()) return std::nullopt;
  std::vector<RomVersion> list;
  for (const auto& item : *versions) {
    if (!item.is_object() || stringField(item, "fileName").empty()) continue;
    list.push_back({stringField(item, "fileName"), stringField(item, "label"), integerField(item, "size").value_or(0), boolField(item, "selected")});
  }
  return list;
}

std::vector<contracts::RomChoice> buildRomChoices(const std::vector<RomVersion>& versions) {
  std::vector<contracts::RomChoice> choices;
  for (const RomVersion& version : versions) {
    const std::string label = version.label.empty() ? version.fileName : version.label;
    const std::string detail = label == version.fileName ? sizeText(version.size) : version.fileName + "（" + sizeText(version.size) + "）";
    choices.push_back({version.fileName, label, detail, version.selected});
  }
  return choices;
}

std::string machineErrorText(const contracts::CoreError& error) { return error.message.empty() ? std::string(tr(kFailed)) : error.message; }

}  // namespace ember::win32::logic
