/*
 * ------------------------------------------------------------------------
 * 名称：machines-rules.hpp
 * 说明：机型模块用到的纯规则：从核心回复读出机型清单，机型的 ROM 状态文字，“机型与 ROM”对话框的行（只有需要 ROM 的机型），ROM 版本清单与“选择 ROM 版本”对话框的各项，添加结果的通知文字，错误说明的读取。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-21
 * 备注：规则见 docs/05-界面.md 第 4.7 节；不依赖界面与请求，便于单独测试。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "contracts/core-gateway/core-gateway.hpp"
#include "contracts/machines/machines-model.hpp"
#include "contracts/shell/shell-registry.hpp"

namespace ember::win32::logic {

/** 核心登记的一个机型（machines.list 的一项）。 */
struct Machine {
  std::string id;
  std::string name;
  bool needsRom{false};
  bool supported{false};
  bool hasRom{false};
  std::string romFileName;
  std::int64_t romSize{0};
  bool operator==(const Machine&) const = default;
};

/** 从 machines.list 的结果读出机型清单，保持核心给出的顺序；格式不对时没有值。 */
[[nodiscard]] std::optional<std::vector<Machine>> parseRomMachines(const nlohmann::json& result);
/** 从 machines.openRom 等结果里的 machine 读出一个机型；格式不对时没有值。 */
[[nodiscard]] std::optional<Machine> parseRomMachine(const nlohmann::json& machine);

/** 一个机型的 ROM 状态文字：暂未支持、未添加，或文件名与大小（KB，四舍五入）。 */
[[nodiscard]] std::string romStatusText(const Machine& machine);
/** “机型与 ROM”对话框的行：只有需要 ROM 的机型。 */
[[nodiscard]] std::vector<contracts::RomRow> buildRomRows(const std::vector<Machine>& machines);

/** 从目录添加 ROM 的结果（machines.openRoms 的 added、versions、cards 与 skipped）统计。 */
struct RomImport {
  /** 本次新选用了当前 ROM 的机型数。 */
  int added{0};
  /** 认不出是哪个机型的文件数。 */
  int unrecognized{0};
  /** 保存进 ROM 目录但没有选用的文件数（机型已有当前 ROM，或同一机型里更靠后的版本）。 */
  int versions{0};
  /** 存进机型卡目录的扩展卡文件数。 */
  int cards{0};
  bool operator==(const RomImport&) const = default;
};

/** 从 machines.openRoms 的结果读出统计；格式不对时没有值。 */
[[nodiscard]] std::optional<RomImport> parseRomImport(const nlohmann::json& result);
/** 从目录添加后给用户的通知文字：有机型选用了 ROM 或有文件保存是成功，一个也没有是警告。 */
[[nodiscard]] std::pair<std::string, contracts::NotificationLevel> romImportNotice(const RomImport& import);
/** 下载 ROM 后给用户的通知文字：级别与从目录添加一致。 */
[[nodiscard]] std::pair<std::string, contracts::NotificationLevel> romDownloadNotice(const RomImport& import);

/** 机型的 ROM 目录里的一个版本（machines.listRoms 的一项）。 */
struct RomVersion {
  std::string fileName;
  /** 版本名；认不出的 ROM 是文件名。 */
  std::string label;
  std::int64_t size{0};
  bool selected{false};
  bool operator==(const RomVersion&) const = default;
};

/** 从 machines.listRoms 的结果读出版本清单，保持核心给出的顺序；格式不对时没有值。 */
[[nodiscard]] std::optional<std::vector<RomVersion>> parseRomVersions(const nlohmann::json& result);
/** “选择 ROM 版本”对话框里的各项：版本名，补充说明（文件名与大小，版本名就是文件名时只有大小）与是否当前使用。 */
[[nodiscard]] std::vector<contracts::RomChoice> buildRomChoices(const std::vector<RomVersion>& versions);

/** 从请求失败的原因里取出给用户看的说明；没有说明时为“操作失败。”。 */
[[nodiscard]] std::string machineErrorText(const contracts::CoreError& error);

}  // namespace ember::win32::logic
