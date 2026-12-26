/*
 * ------------------------------------------------------------------------
 * 名称：machine-handlers.hpp
 * 说明：machines 模块里外壳自己处理的请求：openRom（选择 ROM 文件并交给核心的 machines.setRom）、openRoms（选择目录并交给核心的 machines.setRoms）、openCardRom（从机型的卡目录打开文件选择窗口，选定的 .rom 文件交给核心的 machines.importCardRom）、openRomDirectory（用资源管理器打开 ROM 目录）、downloadRoms（下载 ROM 包解包后交给核心的 machines.setRoms）。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-19
 * 备注：用户取消选择时结果的 canceled 为 true，不是错误；ROM 目录与 ROM 包的地址由外壳决定，界面不能指定。
 * ------------------------------------------------------------------------
 */

#pragma once

#include "contracts/core-gateway/core-gateway.hpp"
#include "contracts/machines/rom-archive-source.hpp"
#include "contracts/shell/file-dialog.hpp"
#include "contracts/shell/openable-directory.hpp"
#include "entry/main-requests/main-request-handler.hpp"

namespace ember::win32::entry {

/** machines 请求处理所需的依赖。 */
struct MachineDependencies {
  contracts::CoreGateway& core;
  contracts::FileDialog& dialog;
  contracts::OpenableDirectory& romDirectory;
  contracts::RomArchiveSource& romArchive;
  /** ROM 目录的路径（UTF-8）：选择 ROM 文件的窗口固定从它打开。 */
  std::string romDirectoryPath;
};

/** 创建 machines 模块的处理函数。 */
[[nodiscard]] MainRequestHandlers createMachineHandlers(MachineDependencies dependencies);

}  // namespace ember::win32::entry
