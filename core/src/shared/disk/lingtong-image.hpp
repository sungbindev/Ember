/*
 * ------------------------------------------------------------------------
 * 名称：lingtong-image.hpp
 * 说明：灵童 SY-DOS 软盘（WOZ2 位流镜像）的扇区解码与编码：解码全 TRKS 位流顺序扫描地址场与数据场，
 *       按定制 GCR 表与异或链校验解出每个扇区，排列成固定大小的扇区镜像供文件系统只读查看；
 *       编码把扇区镜像写成 WOZ2，磁道布局复刻真机盘（自同步间隙、地址场与数据场的结构与间隔）。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-25
 * 备注：盘片格式与算法经真机镜像与 SY-DOS 内核运行核对（machines/lingtong/disk-re/README.md）。
 *       每面 36 个扇区（0 到 35），槽号 slot=(柱面<<1)|磁头，共 160 槽；
 *       镜像按 (slot×36+扇区)×256 排列，解不出的扇区填 0。
 *       TRKS 每道的字节跨度不固定，不按磁道表取道；地址场 D5 AA 96 后是 4 个 4-and-4 字段
 *       （柱面、磁头、扇区、校验=前三者异或），数据场 D5 AA AD 后是 343 个 GCR 字节。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace ember::shared::disk {

/** 灵童盘的槽数（80 柱面 × 2 磁头）。 */
inline constexpr unsigned LINGTONG_SLOTS = 160;
/** 每面（槽）的扇区数。 */
inline constexpr unsigned LINGTONG_SECTORS_PER_SLOT = 36;
/** 扇区字节数。 */
inline constexpr std::size_t LINGTONG_SECTOR_SIZE = 256;
/** 解码出的扇区镜像字节数。 */
inline constexpr std::size_t LINGTONG_IMAGE_SIZE = LINGTONG_SLOTS * LINGTONG_SECTORS_PER_SLOT * LINGTONG_SECTOR_SIZE;

/**
 * 解码灵童 SY-DOS 的 WOZ2 软盘镜像。
 * @param image 镜像文件的内容。
 * @return LINGTONG_IMAGE_SIZE 字节的扇区镜像；不是 WOZ2 或一个扇区都解不出（含校验不符）时为空。
 *         是不是 SY-DOS 盘由文件系统按参数扇区的签名判断，这里只解扇区。
 */
[[nodiscard]] std::optional<std::vector<std::uint8_t>> decodeLingtongWoz(std::span<const std::uint8_t> image);

/**
 * 把扇区镜像编码成灵童机的 WOZ2 软盘镜像（3.5 英寸双面，160 磁道，每道 36 扇区）。
 * 磁道间隙用 10 位自同步字节，地址场 4-and-4、数据场 6-and-2 加异或链校验，与解码互逆。
 * @param sectors LINGTONG_IMAGE_SIZE 字节的扇区镜像，按 (slot×36+扇区)×256 排列。
 * @return WOZ2 文件内容；大小不对时为空。
 */
[[nodiscard]] std::vector<std::uint8_t> encodeLingtongWoz(std::span<const std::uint8_t> sectors);

}  // namespace ember::shared::disk