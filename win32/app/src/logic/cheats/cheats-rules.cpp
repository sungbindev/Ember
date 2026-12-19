/*
 * ------------------------------------------------------------------------
 * 名称：cheats-rules.cpp
 * 说明：金手指模块纯规则的实现，见 cheats-rules.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-10
 * ------------------------------------------------------------------------
 */

#include "logic/cheats/cheats-rules.hpp"

#include <cstdio>

#include "shared/i18n/i18n.hpp"

namespace ember::win32::logic {

using ::ember::i18n::tr;
using ::ember::i18n::trNoop;
using nlohmann::json;

namespace {

constexpr const char* kKindFreeze = trNoop("冻结");
constexpr const char* kKindPatch = trNoop("补丁");

/** 名称最多的字节数，与核心一致。 */
constexpr std::size_t kNameLimit = 64;
/** 金手指码最多的字节数，与核心一致。 */
constexpr std::size_t kCodeLimit = 32;

std::string trim(const std::string& text) {
  std::size_t start = 0;
  std::size_t end = text.size();
  while (start < end && (text[start] == ' ' || text[start] == '\t')) ++start;
  while (end > start && (text[end - 1] == ' ' || text[end - 1] == '\t')) --end;
  return text.substr(start, end - start);
}

/** 对象里的整数字段；没有或不是整数时为空。 */
std::optional<std::int64_t> integerOf(const json& object, const char* name) {
  const auto found = object.find(name);
  if (found == object.end() || !found->is_number_integer()) return std::nullopt;
  return found->get<std::int64_t>();
}

std::string textOf(const json& object, const char* name) {
  const auto found = object.find(name);
  return found != object.end() && found->is_string() ? found->get<std::string>() : std::string();
}

std::uint32_t maxValue(int width) { return width >= 4 ? 0xFFFFFFFFU : (1U << (width * 8)) - 1U; }

/** 搜索的值在这个字节数与符号下能表示的范围。 */
std::pair<std::int64_t, std::int64_t> searchLimits(int width, bool isSigned) {
  const int bits = width * 8;
  if (isSigned) return {-(std::int64_t{1} << (bits - 1)), (std::int64_t{1} << (bits - 1)) - 1};
  return {0, (std::int64_t{1} << bits) - 1};
}

bool validWidth(int width) { return width == 1 || width == 2 || width == 4; }

}  // namespace

std::optional<CheatItem> parseCheatItem(const json& value) {
  if (!value.is_object()) return std::nullopt;
  const auto id = integerOf(value, "id");
  const auto address = integerOf(value, "address");
  const auto number = integerOf(value, "value");
  const auto width = integerOf(value, "width");
  const std::string kind = textOf(value, "kind");
  if (!id || !address || !number || !width || (kind != "freeze" && kind != "patch")) return std::nullopt;
  if (*address < 0 || *address > 0xFFFF || *number < 0 || *number > 0xFFFFFFFFLL || !validWidth(static_cast<int>(*width))) return std::nullopt;
  CheatItem item;
  item.id = static_cast<int>(*id);
  item.patch = kind == "patch";
  item.address = static_cast<int>(*address);
  item.value = static_cast<std::uint32_t>(*number);
  item.width = static_cast<int>(*width);
  if (const auto compare = integerOf(value, "compare")) item.compare = static_cast<int>(*compare);
  item.name = textOf(value, "name");
  item.code = textOf(value, "code");
  const auto enabled = value.find("enabled");
  item.enabled = enabled == value.end() || !enabled->is_boolean() || enabled->get<bool>();
  return item;
}

std::optional<CheatListing> parseCheatListing(const json& result) {
  if (!result.is_object()) return std::nullopt;
  const auto cheats = result.find("cheats");
  if (cheats == result.end() || !cheats->is_array()) return std::nullopt;
  CheatListing listing;
  listing.available = result.value("available", false);
  listing.powered = result.value("powered", false);
  listing.enabled = result.value("enabled", true);
  listing.limit = result.value("limit", 64);
  for (const json& entry : *cheats) {
    if (auto item = parseCheatItem(entry)) listing.items.push_back(std::move(*item));
  }
  return listing;
}

std::optional<SearchStarted> parseSearchStarted(const json& result) {
  if (!result.is_object() || !result.contains("search") || !result["search"].is_object()) return std::nullopt;
  const json& search = result["search"];
  const auto id = integerOf(search, "id");
  const auto count = integerOf(search, "count");
  if (!id || !count) return std::nullopt;
  return SearchStarted{static_cast<int>(*id), *count};
}

std::optional<SearchListed> parseSearchListed(const json& result) {
  const auto started = parseSearchStarted(result);
  if (!started || !result.contains("matches") || !result["matches"].is_array()) return std::nullopt;
  SearchListed listed;
  listed.count = started->count;
  for (const json& match : result["matches"]) {
    const auto address = match.is_object() ? integerOf(match, "address") : std::nullopt;
    const auto value = match.is_object() ? integerOf(match, "value") : std::nullopt;
    const auto previous = match.is_object() ? integerOf(match, "previous") : std::nullopt;
    if (!address || !value || !previous || *address < 0 || *address > 0xFFFF) continue;
    contracts::CheatMatchRow row;
    row.address = static_cast<int>(*address);
    row.addressText = addressText(row.address);
    row.value = std::to_string(*value);
    row.previous = std::to_string(*previous);
    listed.matches.push_back(std::move(row));
  }
  return listed;
}

std::string addressText(int address) {
  char buffer[16];
  std::snprintf(buffer, sizeof buffer, "$%04X", static_cast<unsigned>(address));
  return buffer;
}

std::string valueText(std::uint32_t value, int width) {
  char buffer[32];
  std::snprintf(buffer, sizeof buffer, "%u ($%0*X)", static_cast<unsigned>(value), width * 2, static_cast<unsigned>(value));
  return buffer;
}

contracts::CheatRow toRow(const CheatItem& item) {
  contracts::CheatRow row;
  row.id = item.id;
  row.enabled = item.enabled;
  row.patch = item.patch;
  row.name = item.name;
  row.kind = tr(item.patch ? kKindPatch : kKindFreeze);
  row.address = addressText(item.address);
  row.value = valueText(item.value, item.width);
  if (item.compare) {
    char buffer[8];
    std::snprintf(buffer, sizeof buffer, "$%02X", static_cast<unsigned>(*item.compare));
    row.compare = buffer;
  }
  row.code = item.code;
  return row;
}

contracts::CheatDraft draftFromItem(const CheatItem& item) {
  contracts::CheatDraft draft;
  draft.useCode = false;
  draft.name = item.name;
  draft.code = item.code;
  draft.patch = item.patch;
  draft.address = addressText(item.address);
  draft.value = std::to_string(item.value);
  if (item.compare) draft.compare = std::to_string(*item.compare);
  draft.width = item.width;
  return draft;
}

std::optional<std::int64_t> parseNumber(const std::string& text, bool hexDefault, bool allowNegative) {
  const std::string source = trim(text);
  if (source.empty()) return std::nullopt;
  std::size_t at = 0;
  bool negative = false;
  if (source[0] == '-') {
    if (!allowNegative) return std::nullopt;
    negative = true;
    at = 1;
  }
  bool hex = hexDefault;
  if (at < source.size() && source[at] == '$') {
    hex = true;
    ++at;
  } else if (source.size() >= at + 2 && source[at] == '0' && (source[at + 1] == 'x' || source[at + 1] == 'X')) {
    hex = true;
    at += 2;
  }
  if (negative && hex) return std::nullopt;
  const std::string digits = source.substr(at);
  if (digits.empty() || digits.size() > (hex ? 8U : 10U)) return std::nullopt;
  std::int64_t value = 0;
  for (const char c : digits) {
    int digit = 0;
    if (c >= '0' && c <= '9') digit = c - '0';
    else if (hex && c >= 'a' && c <= 'f') digit = c - 'a' + 10;
    else if (hex && c >= 'A' && c <= 'F') digit = c - 'A' + 10;
    else return std::nullopt;
    value = value * (hex ? 16 : 10) + digit;
  }
  return negative ? -value : value;
}

std::string limitName(const std::string& name) {
  if (name.size() <= kNameLimit) return name;
  std::size_t end = kNameLimit;
  // 0b10xxxxxx 是 UTF-8 的后续字节，往前退到字符的开头。
  while (end > 0 && (static_cast<unsigned char>(name[end]) & 0xC0U) == 0x80U) --end;
  return name.substr(0, end);
}

DraftRequest buildAddRequest(const contracts::CheatDraft& draft) {
  DraftRequest request;
  request.request = "cheats.add";
  const std::string name = limitName(trim(draft.name));
  if (draft.useCode) {
    const std::string code = trim(draft.code);
    if (code.empty() || code.size() > kCodeLimit) {
      request.check.ok = false;
      request.check.code = true;
      return request;
    }
    request.params = {{"code", code}};
    if (!name.empty()) request.params["name"] = name;
    return request;
  }

  const int width = draft.patch ? 1 : draft.width;
  const auto address = parseNumber(draft.address, true);
  if (!address || *address < 0 || *address > 0xFFFF) request.check.address = true;
  const auto value = parseNumber(draft.value, false);
  if (!value || *value < 0 || *value > maxValue(validWidth(width) ? width : 1)) request.check.value = true;
  std::optional<std::int64_t> compare;
  if (draft.patch && !trim(draft.compare).empty()) {
    compare = parseNumber(draft.compare, false);
    if (!compare || *compare < 0 || *compare > 255) request.check.compare = true;
  }
  request.check.ok = !request.check.address && !request.check.value && !request.check.compare;
  if (!request.check.ok) return request;
  request.params = {{"kind", draft.patch ? "patch" : "freeze"}, {"address", *address}, {"value", *value}};
  if (!name.empty()) request.params["name"] = name;
  if (!draft.patch) request.params["width"] = validWidth(width) ? width : 1;
  if (compare) request.params["compare"] = *compare;
  return request;
}

DraftRequest buildEditRequest(int id, bool patch, const contracts::CheatDraft& draft) {
  DraftRequest request;
  request.request = "cheats.update";
  request.params = {{"id", id}, {"name", limitName(trim(draft.name))}};
  if (patch) return request;
  const int width = validWidth(draft.width) ? draft.width : 1;
  const auto value = parseNumber(draft.value, false);
  if (!value || *value < 0 || *value > maxValue(width)) {
    request.check.ok = false;
    request.check.value = true;
    return request;
  }
  request.params["value"] = *value;
  request.params["width"] = width;
  return request;
}

bool searchNeedsValue(const std::string& compare) { return compare == "equal" || compare == "notEqual" || compare == "greater" || compare == "greaterEqual" || compare == "less" || compare == "lessEqual"; }

SearchRequest buildSearchStart(const contracts::CheatSearchInput& input) {
  SearchRequest request;
  const int width = validWidth(input.width) ? input.width : 1;
  request.params = {{"width", width}, {"isSigned", input.isSigned}};
  // 第一次搜索没有“上一次”可比：变了、没变、变大、变小都当作全部
  const bool needsPrevious = input.compare == "changed" || input.compare == "unchanged" || input.compare == "increased" || input.compare == "decreased";
  if (input.compare != "any" && !needsPrevious) request.params["compare"] = input.compare;
  if (!searchNeedsValue(input.compare)) return request;
  const auto value = parseNumber(input.value, false, input.isSigned);
  const auto [low, high] = searchLimits(width, input.isSigned);
  if (!value || *value < low || *value > high) {
    request.check.ok = false;
    request.check.value = true;
    return request;
  }
  request.params["value"] = *value;
  return request;
}

SearchRequest buildSearchFilter(int id, const contracts::CheatSearchInput& input) {
  SearchRequest request;
  request.params = {{"id", id}, {"compare", input.compare}};
  const bool step = input.compare == "increased" || input.compare == "decreased";
  if (!searchNeedsValue(input.compare) && !(step && !trim(input.value).empty())) return request;
  const int width = validWidth(input.width) ? input.width : 1;
  const auto value = parseNumber(input.value, false, input.isSigned);
  const auto [low, high] = searchLimits(width, input.isSigned);
  if (!value || *value < (step ? 0 : low) || *value > high) {
    request.check.ok = false;
    request.check.value = true;
    return request;
  }
  request.params["value"] = *value;
  return request;
}

std::string cheatErrorText(const contracts::CoreError& error, const std::string& fallback) { return error.message.empty() ? fallback : error.message; }

}  // namespace ember::win32::logic
