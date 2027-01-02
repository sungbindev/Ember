/*
 * ------------------------------------------------------------------------
 * 名称：file-log.hpp
 * 说明：电话局的运行日志文件：每天一个文件，每行一条，开头是日期时间（精确到毫秒）；线路登记、呼叫、应答调制解调器的握手与连通、登录与命令都记在里面。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：文件名 ember-exchange-YYYY-MM-DD.log，在指定的目录里（服务数据目录的 logs）；
 *       每条写完立即刷新，程序异常退出也不丢；打开时删除超过 30 天的旧文件；多线程可同时写；目录或文件写不了时静默放弃（日志不能拖垮电话局）。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <filesystem>
#include <mutex>
#include <string>

namespace ember::exchange {

/** 按天分文件的运行日志。 */
class FileLog {
 public:
  explicit FileLog(std::filesystem::path directory);

  /** 记一条（文字是 UTF-8，不要带换行）。 */
  void write(const std::string& text);
  /** 今天的日志文件路径。 */
  [[nodiscard]] std::filesystem::path todayFile() const;
  /** 今天的日志文件路径（UTF-8 文字，显示用）。 */
  [[nodiscard]] std::string todayFileText() const;

 private:
  void removeOldFiles() const;

  std::filesystem::path directory_;
  mutable std::mutex mutex_;
};

}  // namespace ember::exchange
