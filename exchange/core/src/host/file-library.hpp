/*
 * ------------------------------------------------------------------------
 * 名称：file-library.hpp
 * 说明：文件库：服务数据目录 files/ 下每个子目录是一个库，库里每个文件可以列出与下载；生成上网软件“文件库管理”窗口要的库列表页与文件页。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：页的格式按 machines/yuxing/README.md 第 4.8.1 节：文件页每行文件名补到 18 个字符、大小 8 位右对齐、一个空格、说明，每行（含 \r\n）至少 32 字节；
 *       库列表页每行一个空格加库名（8 个字符）、文件数、说明；文件名不含空格且不超过 18 个字符，库名不超过 8 个字符，不合格的跳过；
 *       库里的 index.txt（UTF-8，每行“文件名 Tab 说明”）给文件写说明；单个文件不超过 470000 字节，超过的不列出；
 *       文件名与库名只能是目录里的普通名字，大小写不分，不能带路径。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace ember::exchange {

/** 文件库目录。 */
class FileLibrary {
 public:
  explicit FileLibrary(std::filesystem::path root) : root_(std::move(root)) {}

  /** 库名（按名字排序）。 */
  [[nodiscard]] std::vector<std::string> libraries() const;
  /** 按名字找库（大小写不分），返回目录里的真实库名。 */
  [[nodiscard]] std::optional<std::string> findLibrary(const std::string& name) const;
  /** 库里的文件页（GBK 字节，含 \r\n，以空行结束，不含 ~ 与退格）。 */
  [[nodiscard]] std::string filePage(const std::string& library) const;
  /** 库列表页（GBK 字节）。 */
  [[nodiscard]] std::string libraryPage() const;
  /** 按名字找库里的文件（名字是 GBK 字节），读出内容。 */
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> readFile(const std::string& library, const std::string& gbkName, std::string& realName) const;

  /** 数据目录里还没有 files 时写入示例库。 */
  static void createSamples(const std::filesystem::path& dataDirectory);

 private:
  std::filesystem::path root_;
};

}  // namespace ember::exchange
