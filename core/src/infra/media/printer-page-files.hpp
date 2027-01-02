/*
 * ------------------------------------------------------------------------
 * 名称：printer-page-files.hpp
 * 说明：打印页文件的写入：目录不存在时创建，先写临时文件再改名；
 *       新的一页遇到同名文件时在文件名后加序号，同一页再次输出时替换原文件。
 *       PNG 与 PDF 两种打印页保存共用。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-26
 * 备注：无
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ember::infra::media {

/**
 * 保存新的一页：目录不存在时创建；文件名是 baseName 加扩展名，
 * 已有同名文件时在后面加 -2、-3……；先写临时文件再改名。
 * @param directory 目录（UTF-8）。
 * @param baseName 文件名，不含扩展名。
 * @param extension 扩展名，含点（如 .png）。
 * @param bytes 文件内容。
 * @return 实际的文件名（含扩展名，不含路径）。
 * @throws shared::CoreError media.saveFailed：目录无法创建或文件无法写入。
 */
[[nodiscard]] std::string savePageFile(const std::string& directory, const std::string& baseName, const std::string& extension, const std::vector<std::uint8_t>& bytes);

/**
 * 把一页写到指定的文件名，已有的同名文件被替换；目录不存在时创建；先写临时文件再改名。
 * @param directory 目录（UTF-8）。
 * @param fileName 文件名（含扩展名，不含路径），是以前 savePageFile 的返回值。
 * @param bytes 文件内容。
 * @throws shared::CoreError media.saveFailed：目录无法创建或文件无法写入。
 */
void replacePageFile(const std::string& directory, const std::string& fileName, const std::vector<std::uint8_t>& bytes);

}  // namespace ember::infra::media