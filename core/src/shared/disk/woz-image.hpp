/*
 * ------------------------------------------------------------------------
 * 名称：woz-image.hpp
 * 说明：WOZ 位流软盘镜像的容器解析（WOZ1 与 WOZ2）：四分之一磁道或柱面磁头到磁道的对应表、
 *       各磁道位序列在文件里的偏移与位数、盘型与位单元时长；不含半字节编码，也不推断扇区格式。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-25
 * 备注：WOZ2 的磁道表每项 8 字节（起始块、块数、位数），块是 512 字节；WOZ1 每个磁道记录 6656 字节。
 *       磁道表恒为 160 项：5.25 英寸盘按四分之一磁道下标，3.5 英寸双面盘按“柱面 × 2 ＋ 磁头”下标。
 *       位单元时长取 INFO 的 bitTiming（×125ns）；为 0 时按盘型给默认值（5.25 英寸 4µs、3.5 英寸 2µs）。
 *       解析只认容器结构，不要求盘型：盘上是什么扇区格式由使用它的控制器或解码器决定。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace ember::shared::disk {

/** WOZ 镜像里的一个磁道：位序列在镜像里的偏移与位数。 */
struct WozTrack {
  std::size_t offset{0};
  std::size_t bitCount{0};
};

/** 解析后的 WOZ 镜像。 */
struct WozImage {
  /** 160 项磁道表：-1 表示该位置没有数据。 */
  std::array<std::int16_t, 160> trackMap{};
  /** 各磁道。 */
  std::vector<WozTrack> tracks;
  /** INFO 的盘型：1 为 5.25 英寸，2 为 3.5 英寸。 */
  std::uint8_t diskType{1};
  /** INFO 的写保护标志。 */
  bool writeProtected{false};
  /** 一个位单元的时长（纳秒）。 */
  double bitCellNs{4000.0};
};

/**
 * 解析 WOZ1 或 WOZ2 镜像的容器结构。
 * @return 头不对、缺少磁道表、没有任何磁道数据时返回空。
 */
[[nodiscard]] std::optional<WozImage> parseWozImage(std::span<const std::uint8_t> image);

/** 取出一个磁道的位序列（每个元素是 0 或 1），高位在前。 */
[[nodiscard]] std::vector<std::uint8_t> wozTrackBits(std::span<const std::uint8_t> image, const WozTrack& track);

}  /* namespace ember::shared::disk */