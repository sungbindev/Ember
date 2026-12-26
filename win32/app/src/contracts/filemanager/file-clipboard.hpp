/*
 * ------------------------------------------------------------------------
 * 名称：file-clipboard.hpp
 * 说明：系统剪贴板里文件与文件夹的读写的抽象：媒体库用它把复制、剪切的文件放进 Windows 的剪贴板，
 *       也从那里粘贴别的程序复制的文件。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-11
 * 备注：由应用层实现（Windows 的 CF_HDROP）；只在界面线程调用。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <string>
#include <vector>

namespace ember::win32::contracts {

/** 系统剪贴板里的一组文件与文件夹。 */
struct ClipboardFiles {
  /** Windows 完整路径（UTF-8）。 */
  std::vector<std::string> paths;
  /** 放进剪贴板的程序要的是剪切：粘贴之后原文件应被移走。 */
  bool cut{false};
};

/** 系统剪贴板里的文件。 */
class FileClipboard {
 public:
  virtual ~FileClipboard() = default;

  /** 剪贴板里现在有没有文件（只查格式，不读内容）。 */
  [[nodiscard]] virtual bool hasFiles() const = 0;
  /** 读出剪贴板里的文件；没有文件或剪贴板打不开时路径为空。 */
  [[nodiscard]] virtual ClipboardFiles read() const = 0;
  /** 用这些文件替换剪贴板的内容；cut 为真时别的程序粘贴时是移动。成功返回 true。 */
  virtual bool write(const std::vector<std::string>& paths, bool cut) = 0;
  /** 清空剪贴板。 */
  virtual void clear() = 0;
};

}  // namespace ember::win32::contracts
