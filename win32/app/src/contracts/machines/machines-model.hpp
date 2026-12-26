/*
 * ------------------------------------------------------------------------
 * 名称：machines-model.hpp
 * 说明：机型模块给界面层的模型：“机型与 ROM”对话框里的机型清单（ROM 状态）与操作（添加或替换、从目录添加、移除、打开 ROM 目录），以及“选择 ROM 版本”小对话框里的版本清单与操作（选用某个版本、手动添加文件）。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-21
 * 备注：机型清单来自核心（machines.list）；文字与可用状态由逻辑层算好，界面只显示；
 *       操作的结果与错误用外壳通知给出，模型不显示结果；规则见 docs/05-界面.md 第 4.7 节。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <functional>
#include <string>
#include <vector>

namespace ember::win32::contracts {

/** 机型清单的读取状态。 */
enum class MachinesLoad {
  /** 正在读取（核心还没有就绪或核心正在重启）。 */
  Loading,
  Ready,
  /** 读取失败，说明在 message 里。 */
  Failed
};

/** “机型与 ROM”对话框里的一个机型。 */
struct RomRow {
  /** 机型标识。 */
  std::string machine;
  /** 机型名称。 */
  std::string name;
  /** ROM 状态：暂未支持、未添加，或文件名与大小（KB）。 */
  std::string status;
  /** 是否已添加 ROM：已添加时按钮是“替换”和“移除”，否则是“添加 ROM 文件”。 */
  bool hasRom{false};
  /** 暂未支持的机型整行置灰，按钮不可用。 */
  bool supported{true};
  bool operator==(const RomRow&) const = default;
};

/** “机型与 ROM”对话框此刻要显示的内容。 */
struct RomView {
  MachinesLoad load{MachinesLoad::Loading};
  std::string message;
  /** 需要 ROM 的机型（经典 FC 不需要，不在其中）。 */
  std::vector<RomRow> rows;
  /** 是否正在下载 ROM 包：下载中“下载 ROM”按钮置灰，右边显示下载进度条。 */
  bool downloading{false};
  /** 下载进度（从 0 到 1），只在 downloading 时有意义。 */
  double downloadProgress{0};
  bool operator==(const RomView&) const = default;
};

/** “选择 ROM 版本”对话框里的一个版本。 */
struct RomChoice {
  /** ROM 目录里的文件名。 */
  std::string fileName;
  /** 版本名；认不出的 ROM 是文件名。 */
  std::string label;
  /** 补充说明：文件名与大小（KB），版本名就是文件名时只有大小。 */
  std::string detail;
  /** 是不是机型当前使用的 ROM。 */
  bool selected{false};
  bool operator==(const RomChoice&) const = default;
};

/** “选择 ROM 版本”对话框此刻要显示的内容。 */
struct RomChoiceView {
  /** 机型标识；空表示还没有打开过。 */
  std::string machine;
  /** 机型名称。 */
  std::string name;
  /** 机型的 ROM 目录里的全部版本，按文件名排序。 */
  std::vector<RomChoice> choices;
  bool operator==(const RomChoiceView&) const = default;
};

/** “机型与 ROM”对话框的模型。 */
class RomModel {
 public:
  virtual ~RomModel() = default;

  [[nodiscard]] virtual RomView view() const = 0;
  /** “选择 ROM 版本”对话框此刻的内容。 */
  [[nodiscard]] virtual RomChoiceView choiceView() const = 0;

  /** 添加或替换机型的 ROM：机型的 ROM 目录里有版本时打开“选择 ROM 版本”对话框，没有时直接弹出系统文件选择窗口；用户取消时什么都不发生，结果与错误用通知给出。 */
  virtual void choose(const std::string& machine) = 0;
  /** 在“选择 ROM 版本”对话框里选用一个版本：关闭对话框，已经是当前使用的版本时什么都不做，否则选用它；结果与错误用通知给出。 */
  virtual void pickVersion(const std::string& fileName) = 0;
  /** 在“选择 ROM 版本”对话框里手动添加文件：关闭对话框并弹出系统文件选择窗口，用户取消时什么都不发生；结果与错误用通知给出。 */
  virtual void pickFile() = 0;
  /** 从目录添加 ROM：弹出系统选择文件夹窗口，按内容认出目录里各个 ROM 属于哪个机型，保存进各机型的 ROM 目录，给没有 ROM 的机型选用一个；用户取消时什么都不发生，结果与错误用通知给出。 */
  virtual void chooseDirectory() = 0;
  /** 下载 ROM：从固定地址下载 ROM 包并解包，各机型的全部版本都保存进机型的 ROM 目录，给没有 ROM 的机型选用一个；下载中重复调用无效，结果与错误用通知给出。 */
  virtual void download() = 0;
  /** 移除机型的 ROM（取消选用，ROM 目录里的文件保留），不弹确认框。 */
  virtual void remove(const std::string& machine) = 0;
  /** 用系统的文件管理器打开 ROM 目录。 */
  virtual void openDirectory() = 0;

  /** 订阅内容变化；返回取消订阅的函数。 */
  [[nodiscard]] virtual std::function<void()> subscribe(std::function<void()> handler) = 0;
};

}  // namespace ember::win32::contracts
