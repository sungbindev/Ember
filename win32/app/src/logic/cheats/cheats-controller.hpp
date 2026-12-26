/*
 * ------------------------------------------------------------------------
 * 名称：cheats-controller.hpp
 * 说明：金手指模块的控制器：核心就绪后读取这个游戏的金手指，
 *       订阅 cheats.changed、运行状态与卡带事件保持最新，核心重启后重新读取；
 *       执行启用与停用、添加与编辑（先检查输入）、删除、
 *       清空（先询问）、导入导出与内存搜索，并保存总开关。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-10
 * 备注：操作失败时列表保持原样并用通知给出原因；总开关保存在界面状态的 cheatsEnabled，
 *       经 cheats.setEnabled 交给核心（核心就绪时再送一次），菜单里的“启用金手指”也经它；
 *       规则见 docs/05-界面.md 第 4.9 节。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "contracts/cheats/cheats-model.hpp"
#include "contracts/core-gateway/core-gateway.hpp"
#include "contracts/shell/confirmation.hpp"
#include "contracts/shell/request-broker.hpp"
#include "contracts/shell/shell-registry.hpp"
#include "contracts/shell/shell-state-service.hpp"
#include "logic/cheats/cheats-rules.hpp"

namespace ember::win32::logic {

/** 添加与编辑金手指的对话框（同一个内容，标题不同）。 */
inline constexpr const char* kCheatsAddDialogId = "cheats.add";
inline constexpr const char* kCheatsEditDialogId = "cheats.edit";

/** 金手指模块的控制器。 */
class CheatsController final : public contracts::CheatsModel {
 public:
  /**
   * @param broker 请求中转：核心的请求与外壳自己处理的请求（选择导入导出文件）都经它。
   * @param core 核心网关：订阅核心事件与核心运行状态。
   * @param confirmation 清空前的确认询问。
   * @param state 界面状态服务：保存总开关，核心就绪时把保存的值再送给核心。
   */
  CheatsController(contracts::RequestBroker& broker, contracts::CoreGateway& core, contracts::Confirmation& confirmation, contracts::ShellStateService& state);
  ~CheatsController() override;
  CheatsController(const CheatsController&) = delete;
  CheatsController& operator=(const CheatsController&) = delete;

  /**
   * 接上外壳：订阅核心事件与核心运行状态，并读取金手指。
   * @returns 断开的函数。
   */
  std::function<void()> attach(contracts::ShellApi& shell);

  /** 总开关现在是否开着（菜单里“启用金手指”的勾选，取自界面状态）。 */
  [[nodiscard]] bool masterEnabled() const { return state_.get().layout.cheatsEnabled; }
  /** 切换总开关（菜单命令用）。 */
  void toggleMaster() { setMasterEnabled(!masterEnabled()); }
  /** 界面语言切换后重新取数据（核心给的文字随语言变）。 */
  void reload() { load(); }

  /** 用户直接关掉了编辑对话框（关闭按钮、Esc）：编辑区作废，不再关对话框。 */
  void editorClosed();

  // ---- CheatsModel ----
  [[nodiscard]] contracts::CheatsView view() const override;
  void setMasterEnabled(bool enabled) override;
  void setEnabled(int id, bool enabled) override;
  void remove(int id) override;
  void clearAll() override;
  void beginAdd() override;
  void beginEdit(int id) override;
  void beginAddFromMatch(int address, int width) override;
  void cancelEditor() override;
  contracts::CheatDraftCheck save(const contracts::CheatDraft& draft) override;
  void importFile() override;
  void exportFile() override;
  contracts::CheatSearchCheck searchStart(const contracts::CheatSearchInput& input) override;
  contracts::CheatSearchCheck searchFilter(const contracts::CheatSearchInput& input) override;
  void searchClose() override;
  [[nodiscard]] std::function<void()> subscribe(std::function<void()> handler) override;

 private:
  void load();
  void loadMatches();
  void handleEvent(const std::string& name, const nlohmann::json& data);
  void handleCoreStatus(const contracts::CoreStatus& status);
  /** 列表换了之后整理：编辑中的项不在了就关掉编辑对话框；没有主机时搜索与编辑作废。 */
  void settle();
  /** 打开（或换成）添加、编辑对话框；另一个开着时先关掉它。 */
  void openEditorDialog(const char* dialogId);
  /** 收起编辑区并关掉对话框。 */
  void closeEditor();
  void resetSearch(bool closeOnCore);
  void report(const std::string& text);
  void notifySuccess(const std::string& text);
  void changed();
  /** 请求：回复只在仍接着外壳时处理。 */
  void ask(const std::string& name, nlohmann::json params, std::function<void(const contracts::CoreReply&)> done);
  [[nodiscard]] const CheatItem* find(int id) const;
  /** 菜单里的勾选取决于总开关，变了要让外壳重算。 */
  void refreshMenu();
  /** 核心就绪时把保存的总开关送给核心（核心每次启动都是开，保存的也是开时不发）。 */
  void applySavedMaster();

  contracts::RequestBroker& broker_;
  contracts::CoreGateway& core_;
  contracts::Confirmation& confirmation_;
  contracts::ShellStateService& state_;
  contracts::ShellApi* shell_{nullptr};
  std::vector<std::function<void()>> stops_;
  /** 控制器存在期间为 true：回复到达时控制器已经销毁就不处理。 */
  std::shared_ptr<bool> alive_{std::make_shared<bool>(true)};
  /** 每次接上外壳加一：上一次接上时发出的请求，回复到了也不处理。 */
  std::uint64_t generation_{0};
  /** 最近一次读取列表与搜索结果的编号：迟到的旧结果不覆盖新结果。 */
  std::uint64_t loadRequest_{0};
  std::uint64_t matchRequest_{0};

  contracts::CheatsLoad load_{contracts::CheatsLoad::Loading};
  std::string message_;
  CheatListing listing_;
  contracts::CheatEditor editor_;
  /** 编辑对话框开着时是哪一个，没开时为空。 */
  const char* editorDialog_{nullptr};
  contracts::CheatSearchView search_;
  /** 核心里正在进行的搜索编号；0 表示没有。 */
  int searchId_{0};
  std::map<int, std::function<void()>> listeners_;
  int nextListener_{1};
};

}  // namespace ember::win32::logic
