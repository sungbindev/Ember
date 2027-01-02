/*
 * ------------------------------------------------------------------------
 * 名称：system-file-clipboard.hpp
 * 说明：系统剪贴板里文件与文件夹的读写的实现：Windows 的 CF_HDROP。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-11
 * 备注：只在界面线程使用。
 * ------------------------------------------------------------------------
 */

#pragma once

#include "contracts/filemanager/file-clipboard.hpp"

namespace ember::win32::infra {

/** 用 Windows 剪贴板实现的文件剪贴板。 */
class SystemFileClipboard final : public contracts::FileClipboard {
 public:
  [[nodiscard]] bool hasFiles() const override;
  [[nodiscard]] contracts::ClipboardFiles read() const override;
  bool write(const std::vector<std::string>& paths, bool cut) override;
  void clear() override;
};

}  // namespace ember::win32::infra
