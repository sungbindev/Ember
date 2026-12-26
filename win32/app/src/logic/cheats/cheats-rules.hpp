/*
 * ------------------------------------------------------------------------
 * 名称：cheats-rules.hpp
 * 说明：金手指模块的纯规则：读取核心给的金手指列表与搜索结果、把一项金手指写成表格里的一行、
 *       检查编辑区与搜索区里用户填的内容并生成请求的参数。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-10
 * 备注：不碰界面与核心；数字的写法：地址是十六进制，值与比较值默认十进制，
 *       带 $ 或 0x 的是十六进制，有符号的搜索值可以带负号。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "contracts/cheats/cheats-model.hpp"
#include "contracts/core-gateway/core-gateway.hpp"

namespace ember::win32::logic {

/** 核心给的一项金手指。 */
struct CheatItem {
  int id{0};
  bool patch{false};
  int address{0};
  std::uint32_t value{0};
  int width{1};
  std::optional<int> compare;
  std::string name;
  std::string code;
  bool enabled{true};
};

/** 核心给的金手指列表。 */
struct CheatListing {
  bool available{false};
  bool powered{false};
  bool enabled{true};
  int limit{64};
  std::vector<CheatItem> items;
};

/** 读 cheats.list 的结果；格式不对时为空，单项不合格的跳过。 */
[[nodiscard]] std::optional<CheatListing> parseCheatListing(const nlohmann::json& result);

/** 读 cheats.add、cheats.update 结果里的 cheat；格式不对时为空。 */
[[nodiscard]] std::optional<CheatItem> parseCheatItem(const nlohmann::json& value);

/** 读 cheats.searchList 的结果：状态里的候选个数与列出的地址；格式不对时为空。 */
struct SearchListed {
  std::int64_t count{0};
  std::vector<contracts::CheatMatchRow> matches;
};
[[nodiscard]] std::optional<SearchListed> parseSearchListed(const nlohmann::json& result);

/** 读 cheats.searchStart 与 cheats.searchFilter 结果里的搜索编号与候选个数。 */
struct SearchStarted {
  int id{0};
  std::int64_t count{0};
};
[[nodiscard]] std::optional<SearchStarted> parseSearchStarted(const nlohmann::json& result);

/** 地址写成 $XXXX。 */
[[nodiscard]] std::string addressText(int address);
/** 值写成“十进制 ($十六进制)”，十六进制按字节数补零。 */
[[nodiscard]] std::string valueText(std::uint32_t value, int width);
/** 一项金手指写成表格里的一行。 */
[[nodiscard]] contracts::CheatRow toRow(const CheatItem& item);
/** 一项金手指填进编辑区的内容（添加之外的编辑用）。 */
[[nodiscard]] contracts::CheatDraft draftFromItem(const CheatItem& item);

/**
 * 读用户填的数字：$ 或 0x 开头是十六进制，否则按 hexDefault；
 * allowNegative 时十进制可以带负号；空白忽略；不合格为空。
 */
[[nodiscard]] std::optional<std::int64_t> parseNumber(const std::string& text, bool hexDefault, bool allowNegative = false);

/** 名称截到 64 个字节以内，不截断 UTF-8 字符。 */
[[nodiscard]] std::string limitName(const std::string& name);

/** 一次保存要发的请求：检查结果，以及合格时的请求名与参数。 */
struct DraftRequest {
  contracts::CheatDraftCheck check;
  std::string request;
  nlohmann::json params;
};

/**
 * 添加：给金手指码时发 cheats.add 带 code，给地址与值时带 kind、address、value、width、compare。
 */
[[nodiscard]] DraftRequest buildAddRequest(const contracts::CheatDraft& draft);
/** 编辑：发 cheats.update；冻结带名称、值与字节数，补丁只带名称。 */
[[nodiscard]] DraftRequest buildEditRequest(int id, bool patch, const contracts::CheatDraft& draft);

/** 一次搜索要发的请求。 */
struct SearchRequest {
  contracts::CheatSearchCheck check;
  nlohmann::json params;
};

/** 比较方式是否要给值（等于、不等于、大于、小于）。 */
[[nodiscard]] bool searchNeedsValue(const std::string& compare);
/** 开始搜索的参数：width、isSigned、compare，需要值时再加 value。 */
[[nodiscard]] SearchRequest buildSearchStart(const contracts::CheatSearchInput& input);
/** 再筛一次的参数：id、compare，需要值时（变大与变小可选）再加 value。 */
[[nodiscard]] SearchRequest buildSearchFilter(int id, const contracts::CheatSearchInput& input);

/** 错误的文字：核心给的说明，没有时用 fallback。 */
[[nodiscard]] std::string cheatErrorText(const contracts::CoreError& error, const std::string& fallback);

}  // namespace ember::win32::logic
