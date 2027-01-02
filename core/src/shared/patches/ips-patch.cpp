/*
 * ------------------------------------------------------------------------
 * 名称：ips-patch.cpp
 * 说明：IPS 补丁的生成与应用，格式见 ips-patch.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-31
 * ------------------------------------------------------------------------
 */

#include "shared/patches/ips-patch.hpp"

namespace ember::shared {

namespace {

/** 记录偏移撞上 "EOF" 的三个字节时要绕开。 */
constexpr std::size_t EOF_OFFSET = 0x454F46;
/** 一条记录最多写这么多字节（长度字段 2 字节）。 */
constexpr std::size_t MAX_RECORD = 0xFFFF;
/** IPS 偏移字段 3 字节能表示的范围。 */
constexpr std::size_t MAX_OFFSET = 0xFFFFFF;

void putOffset(std::vector<std::uint8_t>& out, std::size_t offset) {
  out.push_back(static_cast<std::uint8_t>((offset >> 16U) & 0xFFU));
  out.push_back(static_cast<std::uint8_t>((offset >> 8U) & 0xFFU));
  out.push_back(static_cast<std::uint8_t>(offset & 0xFFU));
}

void putSize(std::vector<std::uint8_t>& out, std::size_t size) {
  out.push_back(static_cast<std::uint8_t>((size >> 8U) & 0xFFU));
  out.push_back(static_cast<std::uint8_t>(size & 0xFFU));
}

}  // namespace

std::vector<std::uint8_t> createIpsPatch(std::span<const std::uint8_t> original, std::span<const std::uint8_t> modified) {
  std::vector<std::uint8_t> out;
  if (original.size() != modified.size() || original.size() > MAX_OFFSET) return out;
  std::size_t at = 0;
  while (at < original.size()) {
    if (original[at] == modified[at]) {
      ++at;
      continue;
    }
    std::size_t start = at;
    /* 一段差异：中间夹着的相同字节不超过 8 个就并进同一条记录，减少记录数。 */
    std::size_t end = at + 1;
    while (end < original.size() && end - start < MAX_RECORD) {
      if (original[end] != modified[end]) {
        end = end + 1;
        continue;
      }
      std::size_t same = 0;
      while (end + same < original.size() && same < 8 && original[end + same] == modified[end + same]) ++same;
      if (same >= 8 || end + same >= original.size() || end + same - start >= MAX_RECORD) break;
      end += same;
    }
    if (end - start > MAX_RECORD) end = start + MAX_RECORD;
    /* 偏移撞上 "EOF" 时向前扩一个字节（写入相同的字节没有影响）。 */
    if (start == EOF_OFFSET && start > 0) --start;
    if (out.empty()) out.assign({'P', 'A', 'T', 'C', 'H'});
    putOffset(out, start);
    putSize(out, end - start);
    out.insert(out.end(), modified.begin() + static_cast<std::ptrdiff_t>(start), modified.begin() + static_cast<std::ptrdiff_t>(end));
    at = end;
  }
  if (!out.empty()) out.insert(out.end(), {'E', 'O', 'F'});
  return out;
}

std::optional<std::vector<std::uint8_t>> applyIpsPatch(std::span<const std::uint8_t> original, std::span<const std::uint8_t> patch) {
  if (patch.size() < 8 || patch[0] != 'P' || patch[1] != 'A' || patch[2] != 'T' || patch[3] != 'C' || patch[4] != 'H') return std::nullopt;
  std::vector<std::uint8_t> out(original.begin(), original.end());
  std::size_t at = 5;
  while (at + 3 <= patch.size()) {
    if (patch[at] == 'E' && at + 3 == patch.size() && patch[at + 1] == 'O' && patch[at + 2] == 'F') return out;
    const std::size_t offset = (static_cast<std::size_t>(patch[at]) << 16U) | (static_cast<std::size_t>(patch[at + 1]) << 8U) | patch[at + 2];
    at += 3;
    if (at + 2 > patch.size()) return std::nullopt;
    const std::size_t size = (static_cast<std::size_t>(patch[at]) << 8U) | patch[at + 1];
    at += 2;
    if (size == 0) {
      /* 游程记录：重复次数与重复的字节。 */
      if (at + 3 > patch.size()) return std::nullopt;
      const std::size_t count = (static_cast<std::size_t>(patch[at]) << 8U) | patch[at + 1];
      const std::uint8_t value = patch[at + 2];
      at += 3;
      if (count == 0 || offset + count > out.size()) return std::nullopt;
      std::fill(out.begin() + static_cast<std::ptrdiff_t>(offset), out.begin() + static_cast<std::ptrdiff_t>(offset + count), value);
    } else {
      if (at + size > patch.size() || offset + size > out.size()) return std::nullopt;
      std::copy_n(patch.begin() + static_cast<std::ptrdiff_t>(at), size, out.begin() + static_cast<std::ptrdiff_t>(offset));
      at += size;
    }
  }
  return std::nullopt;
}

}  // namespace ember::shared