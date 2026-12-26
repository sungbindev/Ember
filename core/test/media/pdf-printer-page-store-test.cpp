/*
 * ------------------------------------------------------------------------
 * 名称：pdf-printer-page-store-test.cpp
 * 说明：PDF 格式打印页保存的测试：单页结构（页面大小按纸的实际英寸、
 *       1 位 DeviceGray 图像、FlateDecode 压缩数据取反后与原位图一致、补位填白）、
 *       同名加序号与替换原文件。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-26
 * 备注：文件写在临时目录里。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <miniz.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "infra/media/pdf-printer-page-store.hpp"

namespace {

namespace hw = ember::contracts::hardware;
using ember::infra::media::PdfPrinterPageStore;

/** 临时目录：构造时创建，析构时连同里面的内容一起删除。 */
struct TempDir {
  TempDir() {
    static int counter = 0;
    at = std::filesystem::temp_directory_path() / ("ember-pdf-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "-" + std::to_string(++counter));
    std::filesystem::create_directories(at);
  }
  ~TempDir() {
    std::error_code error;
    std::filesystem::remove_all(at, error);
  }
  std::filesystem::path at;
};

std::string textOf(const std::vector<std::uint8_t>& bytes) { return std::string(bytes.begin(), bytes.end()); }

std::vector<std::uint8_t> readFile(const std::filesystem::path& file) {
  std::ifstream stream(file, std::ios::binary);
  return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
}

/** 取图像对象里 stream 与 endstream 之间的压缩数据，解压后返回。 */
std::vector<std::uint8_t> inflateImage(const std::string& pdf) {
  const std::size_t dict = pdf.find("/Subtype /Image");
  EXPECT_NE(dict, std::string::npos);
  const std::size_t start = pdf.find("stream\n", dict);
  EXPECT_NE(start, std::string::npos);
  const std::size_t end = pdf.find("\nendstream", start);
  EXPECT_NE(end, std::string::npos);
  const std::string compressed = pdf.substr(start + 7, end - start - 7);
  std::vector<std::uint8_t> raw(64 * 1024);
  mz_ulong size = static_cast<mz_ulong>(raw.size());
  EXPECT_EQ(mz_uncompress(raw.data(), &size, reinterpret_cast<const unsigned char*>(compressed.data()), static_cast<mz_ulong>(compressed.size())), MZ_OK);
  raw.resize(size);
  return raw;
}

TEST(PdfPrinterPageStore, EncodesASinglePageWithThePaperSizeAndTheInvertedBitmap) {
  hw::PrintedPage page;
  page.width = 6120;
  page.height = 7920;
  page.rows.assign((page.width / 8) * page.height, 0);
  const std::string pdf = textOf(PdfPrinterPageStore::encode(page));
  EXPECT_EQ(pdf.compare(0, 8, "%PDF-1.4"), 0);
  EXPECT_NE(pdf.find("/MediaBox [0 0 612 792]"), std::string::npos) << "窄行纸 8.5×11 英寸";
  EXPECT_NE(pdf.find("/Width 6120 /Height 7920"), std::string::npos);
  EXPECT_NE(pdf.find("/ColorSpace /DeviceGray /BitsPerComponent 1 /Filter /FlateDecode"), std::string::npos);
  EXPECT_NE(pdf.find("%%EOF"), std::string::npos);
  const std::vector<std::uint8_t> raw = inflateImage(pdf);
  ASSERT_EQ(raw.size(), page.rows.size());
  EXPECT_EQ(raw[0], 0xFF) << "页上的 0（白）取反成 DeviceGray 的 1";
}

TEST(PdfPrinterPageStore, PadsTheLastBitsOfARowWithWhite) {
  hw::PrintedPage page;
  page.width = 4;
  page.height = 1;
  page.rows = {0x80};
  const std::string pdf = textOf(PdfPrinterPageStore::encode(page));
  EXPECT_NE(pdf.find("/MediaBox [0 0 0.4 0.1]"), std::string::npos);
  const std::vector<std::uint8_t> raw = inflateImage(pdf);
  ASSERT_EQ(raw.size(), 1U);
  EXPECT_EQ(raw[0], 0x7F) << "1000 取反成 0111，不足一个字节的补位填白";
}

TEST(PdfPrinterPageStore, SaveAppendsASerialAndReplaceOverwritesTheSameFile) {
  TempDir dir;
  PdfPrinterPageStore store;
  hw::PrintedPage page;
  page.width = 8;
  page.height = 1;
  page.rows = {0x80};
  const auto u8 = dir.at.u8string();
  const std::string directory(u8.begin(), u8.end());
  const std::string first = store.save(directory, "printer-x", page);
  EXPECT_EQ(first, "printer-x.pdf");
  EXPECT_EQ(store.save(directory, "printer-x", page), "printer-x-2.pdf") << "同名文件加序号";
  const std::vector<std::uint8_t> before = readFile(dir.at / "printer-x.pdf");
  page.height = 2;
  page.rows = {0x80, 0x80};
  store.replace(directory, first, page);
  const std::vector<std::uint8_t> after = readFile(dir.at / "printer-x.pdf");
  EXPECT_FALSE(after.empty());
  EXPECT_NE(after, before) << "替换成新的内容";
  const auto files = std::distance(std::filesystem::directory_iterator(dir.at), std::filesystem::directory_iterator());
  EXPECT_EQ(files, 2) << "替换不另存一个";
}

}  // namespace