/*
 * ------------------------------------------------------------------------
 * 名称：text-codec.hpp
 * 说明：UTF-8 与 GBK 之间的转换，以及按显示列宽截断与补齐：上网软件的文字是 GB2312 汉字，一个汉字占 2 列。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：Windows 用系统的代码页 936，Linux 与其他系统用 iconv；不能转换的字符变成 ?；
 *       GBK 是 GB2312 的超集，软件只用到其中的 GB2312 部分。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstddef>
#include <filesystem>
#include <string>

namespace ember::exchange {

/** UTF-8 转 GBK。 */
[[nodiscard]] std::string utf8ToGbk(const std::string& text);
/** GBK 转 UTF-8。 */
[[nodiscard]] std::string gbkToUtf8(const std::string& text);
/** GBK 文字的显示列数：ASCII 占 1 列，汉字占 2 列。 */
[[nodiscard]] std::size_t gbkColumns(const std::string& text);
/** 把 GBK 文字截断或补空格到恰好 columns 列；截断时不拆开汉字（差 1 列时补一个空格）。 */
[[nodiscard]] std::string gbkFit(const std::string& text, std::size_t columns);
/** UTF-8 文字转路径（Windows 的 path::string() 是系统代码页，不能直接当 UTF-8 用）。 */
[[nodiscard]] std::filesystem::path pathFromUtf8(const std::string& text);
/** 路径转 UTF-8 文字。 */
[[nodiscard]] std::string utf8FromPath(const std::filesystem::path& path);

}  // namespace ember::exchange
