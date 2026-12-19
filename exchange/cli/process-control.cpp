/*
 * ------------------------------------------------------------------------
 * 名称：process-control.cpp
 * 说明：后台运行支持的实现，见 process-control.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * ------------------------------------------------------------------------
 */

#include "process-control.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#endif

namespace ember::exchange::cli {

namespace fs = std::filesystem;

namespace {

std::string lower(std::string text) {
  for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return text;
}

}  // namespace

std::optional<long> readPid(const fs::path& file) {
  std::ifstream stream(file);
  long pid = 0;
  if (!(stream >> pid) || pid <= 0) return std::nullopt;
  return pid;
}

bool writePid(const fs::path& file, long pid) {
  std::error_code code;
  if (file.has_parent_path()) fs::create_directories(file.parent_path(), code);
  std::ofstream stream(file, std::ios::trunc);
  stream << pid << "\n";
  return static_cast<bool>(stream);
}

#ifdef _WIN32

namespace {

std::wstring widen(const std::string& text) {
  if (text.empty()) return {};
  const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
  std::wstring result(static_cast<std::size_t>(size), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), size);
  return result;
}

}  // namespace

long currentPid() { return static_cast<long>(GetCurrentProcessId()); }

fs::path currentExecutable(const char* argv0) {
  wchar_t path[MAX_PATH * 4] = {};
  const DWORD length = GetModuleFileNameW(nullptr, path, static_cast<DWORD>(std::size(path)));
  return length > 0 && length < std::size(path) ? fs::path(path) : fs::absolute(argv0);
}

bool isExchangeProcess(long pid) {
  HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid));
  if (process == nullptr) return false;
  DWORD exitCode = 0;
  bool result = GetExitCodeProcess(process, &exitCode) && exitCode == STILL_ACTIVE;
  if (result) {
    wchar_t image[MAX_PATH * 4] = {};
    DWORD size = static_cast<DWORD>(std::size(image));
    result = QueryFullProcessImageNameW(process, 0, image, &size) && lower(fs::path(image).filename().string()).find("ember-exchange") != std::string::npos;
  }
  CloseHandle(process);
  return result;
}

Child::~Child() {
  if (handle_ != nullptr) CloseHandle(static_cast<HANDLE>(handle_));
}

Child::Child(Child&& other) noexcept : pid_(other.pid_), handle_(other.handle_) { other.handle_ = nullptr; }

bool Child::exited(int& code) {
  DWORD exitCode = 0;
  if (handle_ == nullptr || !GetExitCodeProcess(static_cast<HANDLE>(handle_), &exitCode) || exitCode == STILL_ACTIVE) return false;
  code = static_cast<int>(exitCode);
  return true;
}

std::optional<Child> spawnBackground(const fs::path& exe, const std::vector<std::string>& arguments, const fs::path& output, std::string& error) {
  SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
  HANDLE out = CreateFileW(output.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  HANDLE in = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (out == INVALID_HANDLE_VALUE || in == INVALID_HANDLE_VALUE) {
    error = "无法打开输出文件 " + output.string();
    if (out != INVALID_HANDLE_VALUE) CloseHandle(out);
    if (in != INVALID_HANDLE_VALUE) CloseHandle(in);
    return std::nullopt;
  }
  std::wstring command = L"\"" + exe.wstring() + L"\"";
  for (const std::string& argument : arguments) command += L" \"" + widen(argument) + L"\"";
  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  startup.dwFlags = STARTF_USESTDHANDLES;
  startup.hStdInput = in;
  startup.hStdOutput = out;
  startup.hStdError = out;
  PROCESS_INFORMATION info{};
  const BOOL created = CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_NEW_PROCESS_GROUP, nullptr, nullptr, &startup, &info);
  CloseHandle(out);
  CloseHandle(in);
  if (!created) {
    error = "无法启动后台进程（错误 " + std::to_string(GetLastError()) + "）";
    return std::nullopt;
  }
  CloseHandle(info.hThread);
  return Child(static_cast<long>(info.dwProcessId), info.hProcess);
}

bool requestStop(long /*pid*/, const fs::path& stopFile, std::string& error) {
  std::ofstream stream(stopFile, std::ios::trunc);
  stream << "stop\n";
  if (!stream) {
    error = "无法写停止标志文件 " + stopFile.string();
    return false;
  }
  return true;
}

#else

long currentPid() { return static_cast<long>(getpid()); }

fs::path currentExecutable(const char* argv0) {
  std::error_code code;
  const fs::path self = fs::read_symlink("/proc/self/exe", code);
  return code ? fs::absolute(argv0) : self;
}

bool isExchangeProcess(long pid) {
  if (kill(static_cast<pid_t>(pid), 0) != 0 && errno != EPERM) return false;
  std::ifstream cmdline("/proc/" + std::to_string(pid) + "/cmdline", std::ios::binary);
  if (!cmdline) return true;
  std::string first;
  std::getline(cmdline, first, '\0');
  // 僵尸进程的命令行是空的
  return !first.empty() && lower(fs::path(first).filename().string()).find("ember-exchange") != std::string::npos;
}

Child::~Child() = default;

Child::Child(Child&& other) noexcept : pid_(other.pid_), handle_(other.handle_) {}

bool Child::exited(int& code) {
  int status = 0;
  if (waitpid(static_cast<pid_t>(pid_), &status, WNOHANG) != static_cast<pid_t>(pid_)) return false;
  code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
  return true;
}

std::optional<Child> spawnBackground(const fs::path& exe, const std::vector<std::string>& arguments, const fs::path& output, std::string& error) {
  std::vector<std::string> storage;
  storage.push_back(exe.string());
  storage.insert(storage.end(), arguments.begin(), arguments.end());
  std::vector<char*> argv;
  for (std::string& text : storage) argv.push_back(text.data());
  argv.push_back(nullptr);
  const std::string exePath = exe.string();
  const std::string outputPath = output.string();

  const pid_t pid = fork();
  if (pid < 0) {
    error = std::string("无法创建后台进程：") + std::strerror(errno);
    return std::nullopt;
  }
  if (pid == 0) {
    setsid();
    const int in = open("/dev/null", O_RDONLY);
    const int out = open(outputPath.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (in >= 0) dup2(in, STDIN_FILENO);
    if (out >= 0) {
      dup2(out, STDOUT_FILENO);
      dup2(out, STDERR_FILENO);
    }
    execv(exePath.c_str(), argv.data());
    _exit(127);
  }
  return Child(static_cast<long>(pid), nullptr);
}

bool requestStop(long pid, const fs::path& /*stopFile*/, std::string& error) {
  if (kill(static_cast<pid_t>(pid), SIGTERM) != 0) {
    error = std::string("无法通知进程退出：") + std::strerror(errno);
    return false;
  }
  return true;
}

#endif

}  // namespace ember::exchange::cli
