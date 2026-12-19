/*
 * ------------------------------------------------------------------------
 * 名称：missing-cards.hpp
 * 说明：开机结果里“文件不在卡目录里、按空槽开机的 ROM 卡”的通知文字。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：运行模块与介质模块在开机成功后都要给出这条通知，所以放在共用层。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <string>

#include <nlohmann/json.hpp>

namespace ember::win32::shared {

/**
 * 从 machines.boot 的结果读出 missingCards，写成给用户的通知文字：每张卡写槽号与文件名。
 * @param bootResult machines.boot 成功回复的结果。
 * @returns 通知文字；没有这样的卡或格式不对时为空。
 */
[[nodiscard]] std::string missingCardsNotice(const nlohmann::json& bootResult);

}  // namespace ember::win32::shared
