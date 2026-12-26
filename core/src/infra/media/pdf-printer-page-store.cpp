/*
 * ------------------------------------------------------------------------
 * 名称：pdf-printer-page-store.cpp
 * 说明：PDF 格式打印页保存的实现：按 PDF 1.4 写目录、页树、页面、图像与内容流
 *       五个对象，交叉引用表按字节偏移登记。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-26
 * 备注：无
 * ------------------------------------------------------------------------
 */

#include "infra/media/pdf-printer-page-store.hpp"

#include <miniz.h>

#include <cstdio>
#include <string>

#include "infra/media/printer-page-files.hpp"
#include "contracts/media/media-error.hpp"
#include "shared/errors/core-error.hpp"
#include "shared/i18n/i18n.hpp"

namespace ember::infra::media {

using ::ember::i18n::tr;

namespace api = contracts::media;

namespace {

/** 位图的点密度（点/英寸）；PDF 页面单位是 1/72 英寸。 */
constexpr double kPixelsPerInch = 720;
constexpr double kPointsPerInch = 72;

[[noreturn]] void saveFailed(const std::string& what) { throw shared::CoreError(api::ERROR_SAVE_FAILED, what); }

void appendText(std::vector<std::uint8_t>& out, const std::string& text) { out.insert(out.end(), text.begin(), text.end()); }

/** 页面尺寸的长度（PDF 单位）：保留两位小数，去掉末尾的 0。 */
std::string points(unsigned pixels) {
  char text[32];
  std::snprintf(text, sizeof(text), "%.2f", static_cast<double>(pixels) * kPointsPerInch / kPixelsPerInch);
  std::string value = text;
  while (!value.empty() && value.back() == '0') value.pop_back();
  if (!value.empty() && value.back() == '.') value.pop_back();
  return value;
}

/** 追加一个间接对象，登记它的字节偏移（对象号从 1 起）。 */
void appendObject(std::vector<std::uint8_t>& out, std::vector<std::size_t>& offsets, unsigned number, const std::string& body) {
  offsets.push_back(out.size());
  appendText(out, std::to_string(number) + " 0 obj\n" + body + "\nendobj\n");
}

}  // namespace

std::vector<std::uint8_t> PdfPrinterPageStore::encode(const contracts::hardware::PrintedPage& page) {
  const std::size_t rowBytes = (page.width + 7) / 8;
  // DeviceGray 里 0 是黑、1 是白，所以取反；每行末尾不足一个字节的补位填白。
  const unsigned usedBits = page.width % 8;
  const auto padMask = usedBits == 0 ? 0 : static_cast<std::uint8_t>((1u << (8 - usedBits)) - 1);
  std::vector<std::uint8_t> raw;
  raw.reserve(rowBytes * page.height);
  for (unsigned row = 0; row < page.height; ++row) {
    for (std::size_t column = 0; column < rowBytes; ++column) {
      std::uint8_t byte = static_cast<std::uint8_t>(~page.rows[row * rowBytes + column]);
      if (usedBits != 0 && column + 1 == rowBytes) byte = static_cast<std::uint8_t>(byte | padMask);
      raw.push_back(byte);
    }
  }
  mz_ulong compressedSize = mz_compressBound(static_cast<mz_ulong>(raw.size()));
  std::vector<std::uint8_t> compressed(compressedSize);
  if (mz_compress2(compressed.data(), &compressedSize, raw.data(), static_cast<mz_ulong>(raw.size()), 6) != MZ_OK) saveFailed(tr("无法压缩打印页"));
  compressed.resize(compressedSize);

  const std::string width = points(page.width);
  const std::string height = points(page.height);
  const std::string content = "q\n" + width + " 0 0 " + height + " 0 0 cm\n/Im0 Do\nQ\n";

  std::vector<std::uint8_t> pdf;
  // 头部与二进制标记行（含高位字节，标明文件里有二进制内容）
  appendText(pdf, "%PDF-1.4\n%\xE2\xE3\xCF\xD3\n");
  std::vector<std::size_t> offsets;
  appendObject(pdf, offsets, 1, "<< /Type /Catalog /Pages 2 0 R >>");
  appendObject(pdf, offsets, 2, "<< /Type /Pages /Kids [3 0 R] /Count 1 >>");
  appendObject(pdf, offsets, 3, "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 " + width + " " + height + "] /Resources << /XObject << /Im0 4 0 R >> >> /Contents 5 0 R >>");
  // 图像对象：字典后面直接跟压缩数据，不能用 appendObject 的收尾
  offsets.push_back(pdf.size());
  appendText(pdf, "4 0 obj\n<< /Type /XObject /Subtype /Image /Width " + std::to_string(page.width) + " /Height " + std::to_string(page.height) +
                      " /ColorSpace /DeviceGray /BitsPerComponent 1 /Filter /FlateDecode /Length " + std::to_string(compressed.size()) + " >>\nstream\n");
  pdf.insert(pdf.end(), compressed.begin(), compressed.end());
  appendText(pdf, "\nendstream\nendobj\n");
  appendObject(pdf, offsets, 5, "<< /Length " + std::to_string(content.size()) + " >>\nstream\n" + content + "endstream");

  // 交叉引用表：第 0 项是空对象链头，其余按登记的偏移
  const std::size_t xrefAt = pdf.size();
  std::string xref = "xref\n0 " + std::to_string(offsets.size() + 1) + "\n0000000000 65535 f \n";
  for (const std::size_t offset : offsets) {
    char entry[32];
    std::snprintf(entry, sizeof(entry), "%010zu 00000 n \n", offset);
    xref += entry;
  }
  appendText(pdf, xref);
  appendText(pdf, "trailer\n<< /Size " + std::to_string(offsets.size() + 1) + " /Root 1 0 R >>\nstartxref\n" + std::to_string(xrefAt) + "\n%%EOF\n");
  return pdf;
}

std::string PdfPrinterPageStore::save(const std::string& directory, const std::string& baseName, const contracts::hardware::PrintedPage& page) {
  return savePageFile(directory, baseName, ".pdf", encode(page));
}

void PdfPrinterPageStore::replace(const std::string& directory, const std::string& fileName, const contracts::hardware::PrintedPage& page) {
  replacePageFile(directory, fileName, encode(page));
}

}  // namespace ember::infra::media