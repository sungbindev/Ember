/*
 * ------------------------------------------------------------------------
 * 名称：language-choice.hpp
 * 说明：从首选项文件的内容里取“语言”的选择：启动时核心还没起来，
 *       读不了核心里的设置，所以直接读首选项文件里的这一项。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-10
 * 备注：规则：设置项 appearance.language，文件格式版本 1；
 *       文件不存在、格式不对或取值不是字符串时都按默认（system，
 *       跟随系统）处理；取值是否是支持的语言由使用的地方判断。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <string>

#include <nlohmann/json.hpp>

namespace ember::win32::shared {

/**
 * 读取语言的选择。
 * @param preferences 首选项文件的内容（config/preferences.json）。
 * @returns 保存的选择（system 或语言标签）；没有保存时为 system。
 */
[[nodiscard]] std::string readLanguageChoice(const nlohmann::json& preferences);

}  // namespace ember::win32::shared
