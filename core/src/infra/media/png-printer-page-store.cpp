/*
 * ------------------------------------------------------------------------
 * 名称：png-printer-page-store.cpp
 * 说明：打印页保存的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-15
 * ------------------------------------------------------------------------
 */

#include "infra/media/png-printer-page-store.hpp"

#include <miniz.h>

#include "infra/media/printer-page-files.hpp"
#include "contracts/media/media-error.hpp"
#include "shared/errors/core-error.hpp"
#include "shared/i18n/i18n.hpp"

namespace ember::infra::media {

using ::ember::i18n::tr;

namespace api = contracts::media;

namespace {

constexpr std::uint8_t PNG_SIGNATURE[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};

void appendBigEndian(std::vector<std::uint8_t>& out, std::uint32_t value) {
  out.push_back(static_cast<std::uint8_t>(value >> 24));
  out.push_back(static_cast<std::uint8_t>(value >> 16));
  out.push_back(static_cast<std::uint8_t>(value >> 8));
  out.push_back(static_cast<std::uint8_t>(value));
}

/** 追加一个 PNG 数据块：长度、类型、数据、校验。 */
void appendChunk(std::vector<std::uint8_t>& out, const char (&type)[5], const std::vector<std::uint8_t>& data) {
  appendBigEndian(out, static_cast<std::uint32_t>(data.size()));
  const auto typeStart = out.size();
  out.insert(out.end(), type, type + 4);
  out.insert(out.end(), data.begin(), data.end());
  const mz_ulong crc = mz_crc32(MZ_CRC32_INIT, out.data() + typeStart, out.size() - typeStart);
  appendBigEndian(out, static_cast<std::uint32_t>(crc));
}

[[noreturn]] void saveFailed(const std::string& what) { throw shared::CoreError(api::ERROR_SAVE_FAILED, what); }

}  // namespace

std::vector<std::uint8_t> PngPrinterPageStore::encode(const contracts::hardware::PrintedPage& page) {
  const std::size_t rowBytes = (page.width + 7) / 8;
  // 每行前面加一个滤波类型字节（0：不滤波）；PNG 里 0 是黑、1 是白，所以取反。
  std::vector<std::uint8_t> raw;
  raw.reserve((rowBytes + 1) * page.height);
  for (unsigned row = 0; row < page.height; ++row) {
    raw.push_back(0);
    for (std::size_t column = 0; column < rowBytes; ++column) raw.push_back(static_cast<std::uint8_t>(~page.rows[row * rowBytes + column]));
  }
  mz_ulong compressedSize = mz_compressBound(static_cast<mz_ulong>(raw.size()));
  std::vector<std::uint8_t> compressed(compressedSize);
  if (mz_compress2(compressed.data(), &compressedSize, raw.data(), static_cast<mz_ulong>(raw.size()), 6) != MZ_OK) saveFailed(tr("无法压缩打印页"));
  compressed.resize(compressedSize);

  std::vector<std::uint8_t> header;
  appendBigEndian(header, page.width);
  appendBigEndian(header, page.height);
  header.push_back(1);  // 位深
  header.push_back(0);  // 灰度
  header.push_back(0);  // 压缩方法
  header.push_back(0);  // 滤波方法
  header.push_back(0);  // 不隔行

  std::vector<std::uint8_t> png(PNG_SIGNATURE, PNG_SIGNATURE + sizeof(PNG_SIGNATURE));
  appendChunk(png, "IHDR", header);
  appendChunk(png, "IDAT", compressed);
  appendChunk(png, "IEND", {});
  return png;
}

std::string PngPrinterPageStore::save(const std::string& directory, const std::string& baseName, const contracts::hardware::PrintedPage& page) {
  return savePageFile(directory, baseName, ".png", encode(page));
}

void PngPrinterPageStore::replace(const std::string& directory, const std::string& fileName, const contracts::hardware::PrintedPage& page) {
  replacePageFile(directory, fileName, encode(page));
}

}  // namespace ember::infra::media
