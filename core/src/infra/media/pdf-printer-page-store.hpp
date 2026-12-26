/*
 * ------------------------------------------------------------------------
 * 名称：pdf-printer-page-store.hpp
 * 说明：打印页保存的实现：把一页写成单页 PDF 文件（页面里嵌同一张 1 位黑白位图，
 *       DeviceGray、FlateDecode，miniz 压缩），写进首选项里设置的目录。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-26
 * 备注：纸按 720 点/英寸画成位图，PDF 的页面单位是 1/72 英寸，
 *       页面大小是像素数除以 10（窄行纸 8.5×11 英寸即 612×792）；
 *       文件先写成临时文件再改名，同名与替换的规则同 PNG 保存。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <vector>

#include "contracts/media/printer-page-store.hpp"

namespace ember::infra::media {

/** PDF 格式的打印页保存。 */
class PdfPrinterPageStore final : public contracts::media::PrinterPageStore {
 public:
  std::string save(const std::string& directory, const std::string& baseName, const contracts::hardware::PrintedPage& page) override;
  void replace(const std::string& directory, const std::string& fileName, const contracts::hardware::PrintedPage& page) override;

  /** 把一页编码成单页 PDF；页上的 1 表示黑点。 */
  [[nodiscard]] static std::vector<std::uint8_t> encode(const contracts::hardware::PrintedPage& page);
};

}  // namespace ember::infra::media