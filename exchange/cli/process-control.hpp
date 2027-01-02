/*
 * ------------------------------------------------------------------------
 * 名称：process-control.hpp
 * 说明：命令行程序的后台运行支持：进程号文件、判断进程是否是电话局、在后台启动自己、请求停止；Windows 与 Linux 各一份实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：后台进程的标准输出与错误写到一个文件里（启动失败的原因在里面）；
 *       Linux 用 fork、setsid 与 exec 脱离终端，用 SIGTERM 停止；Windows 用无窗口的独立进程，没有可发的信号，停止时写一个停止标志文件，后台进程的主循环看到它就退出。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace ember::exchange::cli {

/** 本进程的进程号。 */
[[nodiscard]] long currentPid();

/** 本程序的完整路径（argv0 只在取不到时备用）。 */
[[nodiscard]] std::filesystem::path currentExecutable(const char* argv0);

/** 读进程号文件；没有或内容不对时没有值。 */
[[nodiscard]] std::optional<long> readPid(const std::filesystem::path& file);
[[nodiscard]] bool writePid(const std::filesystem::path& file, long pid);

/** 这个进程还活着，并且是 ember-exchange（进程号被别的程序重用时不会认错）。 */
[[nodiscard]] bool isExchangeProcess(long pid);

/** 刚启动的后台进程。 */
class Child {
 public:
  Child(long pid, void* handle) : pid_(pid), handle_(handle) {}
  ~Child();
  Child(Child&& other) noexcept;
  Child& operator=(Child&&) = delete;
  Child(const Child&) = delete;
  Child& operator=(const Child&) = delete;

  [[nodiscard]] long pid() const { return pid_; }
  /** 已经退出就返回 true，code 是退出码。 */
  [[nodiscard]] bool exited(int& code);

 private:
  long pid_;
  void* handle_;
};

/** 在后台启动 exe（脱离终端，没有窗口）；stdout 与 stderr 写到 output（每次覆盖）。 */
[[nodiscard]] std::optional<Child> spawnBackground(const std::filesystem::path& exe, const std::vector<std::string>& arguments, const std::filesystem::path& output, std::string& error);

/** 请求进程退出：Linux 发 SIGTERM，Windows 写停止标志文件 stopFile。 */
[[nodiscard]] bool requestStop(long pid, const std::filesystem::path& stopFile, std::string& error);

}  // namespace ember::exchange::cli
