/*
 * ------------------------------------------------------------------------
 * 名称：json-line-store.hpp
 * 说明：电话线设置的文件存取：用户数据目录下的 config/modem.json。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：文件内容：{ "version": 1, "line": { "host", "port" } }，没有 line 表示不接电话线；
 *       保存时先写临时文件再改名；读不到或内容不合格时记错误日志并当作没有设置。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <filesystem>
#include <memory>
#include <string>

#include "contracts/modem/modem-service.hpp"
#include "platform/logging/error-log.hpp"

namespace ember::infra::modem {

/** 电话线设置的文件存取。 */
class JsonLineStore final : public contracts::modem::LineStore {
 public:
  /**
   * @param file 设置文件的路径；为空时不读也不写。
   * @param errors 错误日志；为空时不记录。
   */
  JsonLineStore(std::filesystem::path file, std::shared_ptr<platform::ErrorLog> errors);

  /** 读出设置；没有文件、读不到或内容不合格时返回空（后两种记错误日志）。 */
  [[nodiscard]] std::optional<contracts::modem::LineSetting> load() override;
  /** 设置文件是否存在；路径为空（不读不写）时按存在处理，核心不会自动连接。 */
  [[nodiscard]] bool exists() const override;
  /** 先写临时文件再改名；失败时 failure 写入原因并返回 false。 */
  bool save(const std::optional<contracts::modem::LineSetting>& line, std::string& failure) override;

 private:
  /** 写一条错误日志；没有错误日志对象时不写。 */
  void logError(const std::string& code, const std::string& message, const std::string& reason) const;

  std::filesystem::path file_;
  std::shared_ptr<platform::ErrorLog> errors_;
};

}  // namespace ember::infra::modem
