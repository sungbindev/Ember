/*
 * ------------------------------------------------------------------------
 * 名称：lingtong-image.cpp
 * 说明：灵童 SY-DOS 软盘（WOZ2 位流镜像）扇区解码的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-25
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "shared/disk/lingtong-image.hpp"

#include <array>
#include <cstring>
#include <utility>

namespace ember::shared::disk {

namespace {

/** GCR 解码表（raw→6 位值），来自灵童 BIOS 的定制表；不在表里的 raw 无效。 */
const std::array<int, 256>& gcrTable() {
  static const std::array<int, 256> table = [] {
    static constexpr std::pair<std::uint8_t, std::uint8_t> VALID[] = {
        {0x56, 16}, {0x5E, 3},  {0x60, 0},  {0x63, 12}, {0x65, 16}, {0x67, 42}, {0x6F, 12}, {0x71, 16}, {0x73, 37}, {0x7A, 16}, {0x7D, 12}, {0x7F, 16},
        {0x84, 16}, {0x87, 13}, {0x8B, 12}, {0x8D, 16}, {0x92, 2},  {0x93, 24}, {0x95, 56}, {0x97, 0},  {0x98, 0},  {0x99, 0},  {0x9A, 1},  {0x9B, 2},
        {0x9C, 0},  {0x9D, 3},  {0x9E, 4},  {0x9F, 5},  {0xA0, 0},  {0xA1, 0},  {0xA2, 0},  {0xA3, 0},  {0xA4, 0},  {0xA5, 0},  {0xA6, 6},  {0xA7, 7},
        {0xA8, 0},  {0xA9, 0},  {0xAA, 0},  {0xAB, 8},  {0xAC, 9},  {0xAD, 0},  {0xAE, 10}, {0xAF, 11}, {0xB0, 0},  {0xB1, 0},  {0xB2, 12}, {0xB3, 13},
        {0xB4, 14}, {0xB5, 15}, {0xB6, 16}, {0xB7, 17}, {0xB8, 0},  {0xB9, 18}, {0xBA, 19}, {0xBB, 20}, {0xBC, 21}, {0xBD, 22}, {0xBE, 23}, {0xBF, 24},
        {0xC0, 0},  {0xC1, 0},  {0xC2, 0},  {0xC3, 0},  {0xC4, 0},  {0xC5, 0},  {0xC6, 0},  {0xC7, 0},  {0xC8, 0},  {0xC9, 0},  {0xCA, 25}, {0xCB, 26},
        {0xCC, 0},  {0xCD, 27}, {0xCE, 28}, {0xCF, 29}, {0xD0, 0},  {0xD1, 0},  {0xD2, 30}, {0xD3, 31}, {0xD4, 32}, {0xD5, 0},  {0xD6, 33}, {0xD7, 34},
        {0xD8, 0},  {0xD9, 35}, {0xDA, 36}, {0xDB, 37}, {0xDC, 38}, {0xDD, 39}, {0xDE, 0},  {0xDF, 40}, {0xE0, 0},  {0xE1, 0},  {0xE2, 0},  {0xE3, 0},
        {0xE4, 0},  {0xE5, 41}, {0xE6, 42}, {0xE7, 43}, {0xE8, 0},  {0xE9, 44}, {0xEA, 45}, {0xEB, 46}, {0xEC, 47}, {0xED, 48}, {0xEE, 49}, {0xEF, 50},
        {0xF0, 0},  {0xF1, 0},  {0xF2, 51}, {0xF3, 52}, {0xF4, 53}, {0xF5, 54}, {0xF6, 55}, {0xF7, 56}, {0xF8, 0},  {0xF9, 57}, {0xFA, 58}, {0xFB, 59},
        {0xFC, 60}, {0xFD, 61}, {0xFE, 62}, {0xFF, 63}};
    std::array<int, 256> result{};
    result.fill(-1);
    for (const auto& [raw, value] : VALID) result[raw] = value;
    return result;
  }();
  return table;
}

/** 把字节序列展开成位型（每元素 0 或 1，高位在前）。 */
std::array<std::uint8_t, 24> bytePattern(std::uint8_t a, std::uint8_t b, std::uint8_t c) {
  std::array<std::uint8_t, 24> pattern{};
  const std::uint8_t bytes[3] = {a, b, c};
  for (std::size_t i = 0; i < 3; ++i) {
    for (unsigned bit = 0; bit < 8; ++bit) pattern[i * 8 + bit] = (bytes[i] >> (7 - bit)) & 1U;
  }
  return pattern;
}

std::uint32_t readLe32(const std::uint8_t* bytes) {
  return static_cast<std::uint32_t>(bytes[0]) | (static_cast<std::uint32_t>(bytes[1]) << 8) | (static_cast<std::uint32_t>(bytes[2]) << 16) | (static_cast<std::uint32_t>(bytes[3]) << 24);
}

}  // namespace

std::optional<std::vector<std::uint8_t>> decodeLingtongWoz(std::span<const std::uint8_t> image) {
  static constexpr std::uint8_t MAGIC[8] = {'W', 'O', 'Z', '2', 0xFF, 0x0A, 0x0D, 0x0A};
  if (image.size() < 20 || std::memcmp(image.data(), MAGIC, sizeof(MAGIC)) != 0) return std::nullopt;
  // 找 TRKS 块
  std::span<const std::uint8_t> trks;
  std::size_t offset = 12;
  while (offset + 8 <= image.size()) {
    const std::uint32_t size = readLe32(image.data() + offset + 4);
    if (size > image.size() - offset - 8) return std::nullopt;
    if (std::memcmp(image.data() + offset, "TRKS", 4) == 0) {
      trks = image.subspan(offset + 8, size);
      break;
    }
    offset += 8 + size;
  }
  if (trks.empty()) return std::nullopt;

  std::vector<std::uint8_t> bits(trks.size() * 8);
  for (std::size_t i = 0; i < trks.size(); ++i) {
    for (unsigned bit = 0; bit < 8; ++bit) bits[i * 8 + bit] = (trks[i] >> (7 - bit)) & 1U;
  }
  const std::array<std::uint8_t, 24> ADDRESS_PROLOGUE = bytePattern(0xD5, 0xAA, 0x96);
  const std::array<std::uint8_t, 24> DATA_PROLOGUE = bytePattern(0xD5, 0xAA, 0xAD);
  const auto matches = [&](std::size_t pos, const std::array<std::uint8_t, 24>& pattern) {
    for (std::size_t k = 0; k < pattern.size(); ++k) {
      if (bits[pos + k] != pattern[k]) return false;
    }
    return true;
  };
  const auto readByte = [&](std::size_t pos) {
    unsigned value = 0;
    for (unsigned k = 0; k < 8; ++k) value = (value << 1) | bits[pos + k];
    return static_cast<std::uint8_t>(value);
  };
  const auto& gcr = gcrTable();

  std::vector<std::uint8_t> result(LINGTONG_IMAGE_SIZE, 0);
  std::array<bool, LINGTONG_SLOTS * LINGTONG_SECTORS_PER_SLOT> present{};
  unsigned found = 0;
  constexpr std::size_t ADDRESS_BITS = 24 + 8 * 8;
  constexpr std::size_t DATA_BITS = 24 + 343 * 8;
  std::size_t pos = 0;
  while (pos + ADDRESS_BITS + DATA_BITS <= bits.size()) {
    if (!matches(pos, ADDRESS_PROLOGUE)) {
      ++pos;
      continue;
    }
    const std::size_t fields = pos + 24;
    std::uint8_t raw[8];
    for (unsigned i = 0; i < 8; ++i) raw[i] = readByte(fields + i * 8);
    const auto de44 = [](std::uint8_t odd, std::uint8_t even) { return static_cast<std::uint8_t>(((odd << 1) | 1U) & even); };
    const unsigned cylinder = de44(raw[0], raw[1]);
    const unsigned head = de44(raw[2], raw[3]);
    const unsigned sector = de44(raw[4], raw[5]);
    const unsigned checksum = de44(raw[6], raw[7]);
    // 数据场紧随地址场（隔开引导间隙），在约 120 字节内找
    std::size_t data = 0;
    for (std::size_t q = fields + 64; q + DATA_BITS <= bits.size() && q < fields + 64 + 120 * 8; ++q) {
      if (matches(q, DATA_PROLOGUE)) {
        data = q + 24;
        break;
      }
    }
    if (data == 0 || (cylinder ^ head ^ sector) != checksum) {
      pos = fields + 64;
      continue;
    }
    // 查表后连续异或链，链末值必须为 0（校验在链内）
    std::uint8_t six[343];
    unsigned accumulated = 0;
    bool valid = true;
    for (unsigned i = 0; i < 343; ++i) {
      const int value = gcr[readByte(data + i * 8)];
      if (value < 0) {
        valid = false;
        break;
      }
      accumulated = (accumulated ^ static_cast<unsigned>(value)) & 0x3FU;
      six[i] = static_cast<std::uint8_t>(accumulated);
    }
    if (valid && six[342] == 0 && cylinder < LINGTONG_SLOTS / 2 && head < 2 && sector < LINGTONG_SECTORS_PER_SLOT) {
      const unsigned index = (cylinder * 2 + head) * LINGTONG_SECTORS_PER_SLOT + sector;
      if (!present[index]) {
        std::uint8_t* out = result.data() + static_cast<std::size_t>(index) * LINGTONG_SECTOR_SIZE;
        for (unsigned k = 0; k < 256; ++k) {
          const unsigned step = 257 - k;
          const unsigned pass = step / 86;
          const unsigned aux = six[85 - (step % 86)];
          const unsigned group = (aux >> ((2 - pass) * 2)) & 3U;
          const unsigned low = ((group & 1U) << 1) | (group >> 1);
          out[k] = static_cast<std::uint8_t>((six[86 + k] << 2) | low);
        }
        present[index] = true;
        ++found;
      }
    }
    pos = data + 343 * 8;
  }
  if (found == 0) return std::nullopt;
  return result;
}

std::vector<std::uint8_t> encodeLingtongWoz(std::span<const std::uint8_t> sectors) {
  if (sectors.size() != LINGTONG_IMAGE_SIZE) return {};
  // GCR 编码表（6 位值→raw）：取解码表里每个值的第一个不小于 0x96 的有效字节
  std::array<int, 64> inverse{};
  inverse.fill(-1);
  const auto& gcr = gcrTable();
  for (unsigned raw = 0x96; raw < 256; ++raw) {
    const int value = gcr[raw];
    if (value >= 0 && inverse[value] < 0) inverse[value] = static_cast<int>(raw);
  }

  // 磁道布局复刻真机盘：开头一段自同步字节，每个扇区依次是地址场（前导＋4-and-4 字段＋尾标）、
  // 短间隙、数据场（前导＋343 个 GCR 字节＋尾标）、长间隙；间隙用 10 位自同步字节（FF 加两个 0）。
  constexpr unsigned LEAD_SYNC = 68;
  constexpr unsigned GAP2_SYNC = 8;
  constexpr unsigned GAP3_SYNC = 28;
  constexpr unsigned TRACK_BLOCKS = 29;
  constexpr std::size_t TRACK_BYTES = TRACK_BLOCKS * 512;
  constexpr std::size_t TABLE_BYTES = LINGTONG_SLOTS * 8;

  std::vector<std::uint8_t> bits;
  const auto putByte = [&](std::uint8_t byte) {
    for (int i = 7; i >= 0; --i) bits.push_back(static_cast<std::uint8_t>((byte >> i) & 1U));
  };
  const auto putSync = [&] {
    for (unsigned i = 0; i < 8; ++i) bits.push_back(1);
    bits.push_back(0);
    bits.push_back(0);
  };
  const auto put44 = [&](unsigned value) {
    putByte(static_cast<std::uint8_t>((value >> 1) | 0xAAU));
    putByte(static_cast<std::uint8_t>(value | 0xAAU));
  };

  std::vector<std::uint8_t> trks(TABLE_BYTES + LINGTONG_SLOTS * TRACK_BYTES, 0);
  for (unsigned slot = 0; slot < LINGTONG_SLOTS; ++slot) {
    const unsigned cylinder = slot >> 1;
    const unsigned head = slot & 1U;
    bits.clear();
    for (unsigned i = 0; i < LEAD_SYNC; ++i) putSync();
    for (unsigned sector = 0; sector < LINGTONG_SECTORS_PER_SLOT; ++sector) {
      putByte(0xD5);
      putByte(0xAA);
      putByte(0x96);
      put44(cylinder);
      put44(head);
      put44(sector);
      put44(cylinder ^ head ^ sector);
      putByte(0xDE);
      putByte(0xAA);
      putByte(0xEB);
      for (unsigned i = 0; i < GAP2_SYNC; ++i) putSync();
      putByte(0xD5);
      putByte(0xAA);
      putByte(0xAD);
      // 6-and-2 拆分：高 6 位顺序放 body，低 2 位按解码的分组规则反序放进 aux
      const std::uint8_t* data = sectors.data() + (static_cast<std::size_t>(slot) * LINGTONG_SECTORS_PER_SLOT + sector) * LINGTONG_SECTOR_SIZE;
      std::array<std::uint8_t, 343> six{};
      for (unsigned k = 0; k < 256; ++k) {
        const unsigned byte = data[k];
        six[86 + k] = static_cast<std::uint8_t>(byte >> 2);
        const unsigned step = 257 - k;
        const unsigned pass = step / 86;
        const unsigned group = ((byte >> 1) & 1U) | ((byte & 1U) << 1);
        six[85 - (step % 86)] |= static_cast<std::uint8_t>(group << ((2 - pass) * 2));
      }
      // 异或链编码：six[342] 固定 0，链末字节就是校验
      unsigned previous = 0;
      for (unsigned i = 0; i < 343; ++i) {
        putByte(static_cast<std::uint8_t>(inverse[six[i] ^ previous]));
        previous = six[i];
      }
      putByte(0xDE);
      putByte(0xAA);
      putByte(0xEB);
      for (unsigned i = 0; i < GAP3_SYNC; ++i) putSync();
    }
    std::uint8_t* out = trks.data() + TABLE_BYTES + static_cast<std::size_t>(slot) * TRACK_BYTES;
    for (std::size_t i = 0; i < bits.size(); ++i) out[i >> 3] |= static_cast<std::uint8_t>(bits[i] << (7 - (i & 7)));
    // 磁道表：起始块按整个文件算（TRKS 数据从块 3 起），块数与位数
    const unsigned startBlock = 3 + slot * TRACK_BLOCKS;
    const std::uint32_t bitCount = static_cast<std::uint32_t>(bits.size());
    std::uint8_t* entry = trks.data() + static_cast<std::size_t>(slot) * 8;
    entry[0] = static_cast<std::uint8_t>(startBlock & 0xFFU);
    entry[1] = static_cast<std::uint8_t>(startBlock >> 8);
    entry[2] = static_cast<std::uint8_t>(TRACK_BLOCKS);
    entry[4] = static_cast<std::uint8_t>(bitCount & 0xFFU);
    entry[5] = static_cast<std::uint8_t>((bitCount >> 8) & 0xFFU);
    entry[6] = static_cast<std::uint8_t>((bitCount >> 16) & 0xFFU);
    entry[7] = static_cast<std::uint8_t>(bitCount >> 24);
  }

  std::vector<std::uint8_t> image;
  const auto append = [&](const std::uint8_t* bytes, std::size_t size) { image.insert(image.end(), bytes, bytes + size); };
  const auto appendChunk = [&](const char id[4], const std::uint8_t* body, std::uint32_t size) {
    append(reinterpret_cast<const std::uint8_t*>(id), 4);
    const std::uint8_t header[4] = {static_cast<std::uint8_t>(size & 0xFFU), static_cast<std::uint8_t>((size >> 8) & 0xFFU),
                                    static_cast<std::uint8_t>((size >> 16) & 0xFFU), static_cast<std::uint8_t>(size >> 24)};
    append(header, 4);
    append(body, size);
  };
  // 头部 CRC 写 0：WOZ 规定 0 表示未计算
  const std::uint8_t HEADER[12] = {'W', 'O', 'Z', '2', 0xFF, 0x0A, 0x0D, 0x0A, 0, 0, 0, 0};
  append(HEADER, sizeof(HEADER));
  // INFO：版本 2、3.5 英寸、不写保护、未整理位同步、cleaned；位单元时长 0（3.5 英寸默认 2µs）
  std::array<std::uint8_t, 60> info{};
  info[0] = 2;
  info[1] = 2;
  info[4] = 1;
  std::memset(info.data() + 5, ' ', 32);
  std::memcpy(info.data() + 5, "Ember", 5);
  info[37] = 2;
  appendChunk("INFO", info.data(), static_cast<std::uint32_t>(info.size()));
  std::array<std::uint8_t, LINGTONG_SLOTS> tmap{};
  for (unsigned slot = 0; slot < LINGTONG_SLOTS; ++slot) tmap[slot] = static_cast<std::uint8_t>(slot);
  appendChunk("TMAP", tmap.data(), static_cast<std::uint32_t>(tmap.size()));
  appendChunk("TRKS", trks.data(), static_cast<std::uint32_t>(trks.size()));
  return image;
}

}  // namespace ember::shared::disk