/*
 * ------------------------------------------------------------------------
 * 名称：appearance-choice.hpp
 * 说明：从首选项文件的内容里取“主题”与“界面大小”的选择：启动时核心还没起来，
 *       读不了核心里的设置，所以直接读首选项文件里的这两项，主窗口按它们创建并立即显示。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-21
 * 备注：规则：设置项 appearance.theme（system、dark、light）与 appearance.zoom（system、large、larger），
 *       文件格式版本 1；文件不存在、格式不对或取值不认识时都按默认（system，跟随系统）处理。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <string>

#include <nlohmann/json.hpp>

namespace ember::win32::shared {

/**
 * 读取主题的选择。
 * @param preferences 首选项文件的内容（config/preferences.json）。
 * @returns 保存的选择（system、dark、light）；没有保存或不认识时为 system。
 */
[[nodiscard]] std::string readThemeChoice(const nlohmann::json& preferences);

/**
 * 读取界面大小的缩放系数。
 * @param preferences 首选项文件的内容（config/preferences.json）。
 * @returns system 为 1、large 为 1.25、larger 为 1.5；没有保存或不认识时为 1。
 */
[[nodiscard]] double readZoomFactor(const nlohmann::json& preferences);

}  // namespace ember::win32::shared