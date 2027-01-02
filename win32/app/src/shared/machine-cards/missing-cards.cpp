/*
 * ------------------------------------------------------------------------
 * 名称：missing-cards.cpp
 * 说明：开机结果里缺文件的 ROM 卡的通知文字的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "shared/machine-cards/missing-cards.hpp"

#include "shared/i18n/i18n.hpp"

namespace ember::win32::shared {

using ::ember::i18n::trf;

std::string missingCardsNotice(const nlohmann::json& bootResult) {
  const auto list = bootResult.is_object() ? bootResult.find("missingCards") : bootResult.end();
  if (!bootResult.is_object() || list == bootResult.end() || !list->is_array()) return {};
  std::string cards;
  for (const auto& item : *list) {
    if (!item.is_object() || !item.contains("slot") || !item["slot"].is_number_integer() || !item.contains("file") || !item["file"].is_string()) continue;
    if (!cards.empty()) cards += "、";
    cards += trf("槽 {slot} 的 {file}", {{"slot", item["slot"].get<int>()}, {"file", item["file"].get<std::string>()}});
  }
  if (cards.empty()) return {};
  return trf("以下 ROM 卡的文件不在卡目录里，这些槽按空槽开机：{cards}", {{"cards", cards}});
}

}  // namespace ember::win32::shared
