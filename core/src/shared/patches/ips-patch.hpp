/*
 * ------------------------------------------------------------------------
 * 名称：ips-patch.hpp
 * 说明：IPS 补丁的生成与应用：两份同样大小的字节内容之间的差异记录成 IPS 格式
 *       （"PATCH" 开头、若干条“偏移 3 字节 + 长度 2 字节 + 数据”的记录、"EOF" 结尾，
 *       长度为 0 的记录是游程：重复次数 2 字节 + 重复的字节），用于闪存 ROM 的存档。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-31
 * 备注：生成时只写普通记录（不用游程），一段连续差异最长 65535 字节；
 *       记录的偏移不能等于 "EOF" 三个字节（$454F46），撞上时把记录向前扩一个字节。
 *       应用时接受游程记录；补丁不合格式、越界或内容与原文大小不符时返回空。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace ember::shared {

/** 由原文与修改后的内容生成 IPS 补丁；两份内容一样时返回空。 */
[[nodiscard]] std::vector<std::uint8_t> createIpsPatch(std::span<const std::uint8_t> original, std::span<const std::uint8_t> modified);

/** 把 IPS 补丁应用到原文上，返回修改后的内容；补丁不合格式或越界时返回空。 */
[[nodiscard]] std::optional<std::vector<std::uint8_t>> applyIpsPatch(std::span<const std::uint8_t> original, std::span<const std::uint8_t> patch);

}  // namespace ember::shared