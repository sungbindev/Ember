/*
 * ------------------------------------------------------------------------
 * 名称：directory-opener.cpp
 * 说明：用系统文件管理器打开目录的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-19
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "platform/shell/directory-opener.hpp"

#include <windows.h>
#include <shellapi.h>

#include <system_error>
#include <string>

#include "shared/i18n/i18n.hpp"





namespace ember::win32::platform {

using ::ember::i18n::trf;

std::string openDirectoryInFileManager(const std::filesystem::path& directory) {
  std::error_code error;
  std::filesystem::create_directories(directory, error);
  if (error) return trf("无法创建目录（错误码 {error}）", {{"error", error.value()}});
  const auto result = reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", directory.c_str(), nullptr, nullptr, SW_SHOWNORMAL));
  // ShellExecute 的返回值大于 32 表示成功
  return result > 32 ? std::string{} : trf("系统没有打开目录（错误码 {result}）", {{"result", result}});
}

std::string revealFileInFileManager(const std::filesystem::path& file) {
  // explorer.exe /select,"路径"：打开所在目录并选中这个文件
  const std::wstring arguments = L"/select,\"" + file.wstring() + L"\"";
  const auto result = reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", L"explorer.exe", arguments.c_str(), nullptr, SW_SHOWNORMAL));
  return result > 32 ? std::string{} : trf("系统没有打开文件管理器（错误码 {result}）", {{"result", result}});
}

std::string openFileWithDefaultProgram(const std::filesystem::path& file) {
  const auto result = reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", file.c_str(), nullptr, nullptr, SW_SHOWNORMAL));
  return result > 32 ? std::string{} : trf("系统没有打开文件（错误码 {result}）", {{"result", result}});
}

}  // namespace ember::win32::platform
