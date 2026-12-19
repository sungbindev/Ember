/*
 * ------------------------------------------------------------------------
 * 名称：site-directory.hpp
 * 说明：站点目录：数据目录的 site/ 下放网页文件，HTTP 站点与上网软件的网页浏览都从这里取文件；site/<主机名>/ 存在时，请求这个主机名的网址取自这个子目录。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：路径解码后拒绝 ..、反斜杠、冒号与空字符，规范化后必须仍在站点目录内（链接指到目录外的文件也拒绝）；
 *       目录请求给 index.html；单个文件不超过 8 MB；示例站点在目录不存在时写入（站点首页与 www.bta.net.cn 子站）。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace ember::exchange {

/** 站点对一个请求的回答。 */
struct SiteResponse {
  int status{404};
  std::string contentType;
  std::vector<std::uint8_t> body;
};

/** 站点目录。 */
class SiteDirectory {
 public:
  explicit SiteDirectory(std::filesystem::path root) : root_(std::move(root)) {}

  /** 站点目录里有没有给这个主机名的子目录。 */
  [[nodiscard]] bool hasHost(const std::string& host) const;
  /**
   * 取文件。
   * @param host 请求的主机名（不含端口，可以空）。
   * @param target 请求目标（路径加查询）。
   */
  [[nodiscard]] SiteResponse get(const std::string& host, const std::string& target) const;

  /** 数据目录里还没有 site 时写入示例站点。 */
  static void createSamples(const std::filesystem::path& dataDirectory);

 private:
  std::filesystem::path root_;
};

}  // namespace ember::exchange
