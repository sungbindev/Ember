/*
 * ------------------------------------------------------------------------
 * 名称：woz-image.cpp
 * 说明：WOZ 位流软盘镜像容器解析的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-25
 * 备注：无
 * ------------------------------------------------------------------------
 */

#include "shared/disk/woz-image.hpp"

#include <algorithm>
#include <string_view>

namespace ember::shared::disk {

namespace {

constexpr std::size_t HEADER_SIZE = 12;
constexpr std::uint8_t SIGNATURE_TAIL[4] = {0xFF, 0x0A, 0x0D, 0x0A};
constexpr std::size_t TRACK_COUNT = 160;
constexpr std::uint8_t NO_TRACK = 0xFF;
constexpr std::size_t INFO_DISK_TYPE = 1;
constexpr std::size_t INFO_WRITE_PROTECTED = 2;
constexpr std::size_t INFO_BIT_TIMING = 39;
constexpr std::size_t WOZ1_RECORD_SIZE = 6656;
constexpr std::size_t WOZ1_BITS_BYTES = 6646;
constexpr std::size_t WOZ2_ENTRY_SIZE = 8;
constexpr std::size_t WOZ2_BLOCK_SIZE = 512;

std::uint32_t littleEndian(std::span<const std::uint8_t> bytes, std::size_t offset, std::size_t width) {
  std::uint32_t value = 0;
  for (std::size_t index = 0; index < width; ++index) value |= static_cast<std::uint32_t>(bytes[offset + index]) << (8 * index);
  return value;
}

}  /* namespace */

std::optional<WozImage> parseWozImage(std::span<const std::uint8_t> image) {
  if (image.size() < HEADER_SIZE || image[0] != 'W' || image[1] != 'O' || image[2] != 'Z') return std::nullopt;
  const bool second = image[3] == '2';
  if (!second && image[3] != '1') return std::nullopt;
  if (!std::equal(std::begin(SIGNATURE_TAIL), std::end(SIGNATURE_TAIL), image.begin() + 4)) return std::nullopt;

  std::optional<std::span<const std::uint8_t>> info;
  std::optional<std::span<const std::uint8_t>> map;
  std::optional<std::span<const std::uint8_t>> tracks;
  std::size_t position = HEADER_SIZE;
  while (position + 8 <= image.size()) {
    const std::size_t size = littleEndian(image, position + 4, 4);
    if (size > image.size() - position - 8) break;
    const std::span<const std::uint8_t> body = image.subspan(position + 8, size);
    const std::string_view id(reinterpret_cast<const char*>(image.data() + position), 4);
    if (id == "INFO") info = body;
    else if (id == "TMAP") map = body;
    else if (id == "TRKS") tracks = body;
    position += 8 + size;
  }
  if (!info.has_value() || !map.has_value() || !tracks.has_value() || info->size() <= INFO_DISK_TYPE || map->size() < TRACK_COUNT) return std::nullopt;

  WozImage result;
  result.diskType = (*info)[INFO_DISK_TYPE];
  result.writeProtected = info->size() > INFO_WRITE_PROTECTED && (*info)[INFO_WRITE_PROTECTED] != 0;
  const std::uint8_t timing = info->size() > INFO_BIT_TIMING ? (*info)[INFO_BIT_TIMING] : 0;
  if (timing != 0) result.bitCellNs = static_cast<double>(timing) * 125.0;
  else result.bitCellNs = result.diskType == 1 ? 4000.0 : 2000.0;

  const std::size_t tracksOffset = static_cast<std::size_t>(tracks->data() - image.data());
  const std::size_t entryCount = second ? std::min<std::size_t>(TRACK_COUNT, tracks->size() / WOZ2_ENTRY_SIZE) : std::min<std::size_t>(TRACK_COUNT, tracks->size() / WOZ1_RECORD_SIZE);
  bool haveTracks = false;
  for (std::size_t index = 0; index < entryCount; ++index) {
    WozTrack track;
    if (second) {
      const std::size_t block = littleEndian(*tracks, index * WOZ2_ENTRY_SIZE, 2);
      track.bitCount = littleEndian(*tracks, index * WOZ2_ENTRY_SIZE + 4, 4);
      track.offset = block * WOZ2_BLOCK_SIZE;
      if (block == 0) track.bitCount = 0;
    } else {
      const std::size_t record = index * WOZ1_RECORD_SIZE;
      track.offset = tracksOffset + record;
      track.bitCount = std::min<std::size_t>(littleEndian(*tracks, record + WOZ1_BITS_BYTES + 2, 2), WOZ1_BITS_BYTES * 8);
    }
    if (track.bitCount == 0 || track.offset > image.size() || (track.bitCount + 7) / 8 > image.size() - track.offset) track.bitCount = 0;
    if (track.bitCount != 0) haveTracks = true;
    result.tracks.push_back(track);
  }
  if (!haveTracks) return std::nullopt;
  for (std::size_t slot = 0; slot < TRACK_COUNT; ++slot) {
    const std::uint8_t index = (*map)[slot];
    result.trackMap[slot] = (index != NO_TRACK && index < result.tracks.size() && result.tracks[index].bitCount > 0) ? static_cast<std::int16_t>(index) : std::int16_t{-1};
  }
  return result;
}

std::vector<std::uint8_t> wozTrackBits(std::span<const std::uint8_t> image, const WozTrack& track) {
  std::vector<std::uint8_t> bits(track.bitCount);
  for (std::size_t index = 0; index < track.bitCount; ++index) {
    bits[index] = static_cast<std::uint8_t>((image[track.offset + (index >> 3)] >> (7 - (index & 7))) & 1U);
  }
  return bits;
}

}  /* namespace ember::shared::disk */