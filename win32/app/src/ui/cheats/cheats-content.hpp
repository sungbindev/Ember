/*
 * ------------------------------------------------------------------------
 * 名称：cheats-content.hpp
 * 说明：“金手指”对话框的内容：顶部是“启用金手指”总开关；下面两个页签：
 *       “金手指”页签有工具栏（数量、添加、导入、导出、清空）与金手指表格
 *       （启用勾选、名称、种类、地址、值、比较值、码，每行右边是“编辑”“删除”）；
 *       “搜索”页签左右分栏：左边竖着排字节数、有符号数、
 *       条件与值，开始搜索、筛选、清除与说明，右边是结果表格，
 *       每行有“添加金手指”按钮，只有表格滚动。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-10
 * 备注：文字与可用状态取自模型，界面只显示；操作的结果与错误用通知，
 *       页面不显示，只有输入框的格式错误把输入框标成错误；
 *       添加与编辑在单独的对话框里做（见 cheat-editor-content.hpp）；
 *       模型变化时只重建表格，总开关与搜索区的输入框保持不动（输入中的内容与焦点不丢）；
 *       规则见 docs/05-界面.md 第 4.9 节。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "contracts/cheats/cheats-model.hpp"
#include "win32/ui/button.hpp"
#include "win32/ui/checkbox.hpp"
#include "win32/ui/field.hpp"
#include "win32/ui/label.hpp"
#include "win32/ui/layout.hpp"
#include "win32/ui/scroll-area.hpp"
#include "win32/ui/select.hpp"
#include "win32/ui/split-view.hpp"
#include "win32/ui/state.hpp"
#include "win32/ui/table.hpp"
#include "win32/ui/tabs.hpp"
#include "win32/ui/text-input.hpp"
#include "win32/ui/toolbar.hpp"
#include "win32/ui/widget.hpp"

namespace ember::win32::ui {

/** 金手指对话框的内容。 */
class CheatsContent final : public ::win32::ui::Widget {
 public:
  explicit CheatsContent(contracts::CheatsModel& model);
  ~CheatsContent() override;

  [[nodiscard]] ::win32::ui::Size measure(::win32::ui::Size available) override;
  void arrange(const ::win32::ui::Rect& bounds) override;
  void onTimer(unsigned id) override;

  // ---- 给测试读的控件 ----
  [[nodiscard]] ::win32::ui::Checkbox& master() const { return *master_; }
  [[nodiscard]] ::win32::ui::Tabs& tabs() const { return *tabs_; }
  [[nodiscard]] ::win32::ui::Button& add() const { return *add_; }
  [[nodiscard]] ::win32::ui::Button& importButton() const { return *import_; }
  [[nodiscard]] ::win32::ui::Button& exportButton() const { return *export_; }
  [[nodiscard]] ::win32::ui::Button& clear() const { return *clear_; }
  /** 金手指表格；没有可显示的金手指（读取中、失败、没有主机、没有金手指）时为空。 */
  [[nodiscard]] ::win32::ui::Table* table() const { return table_; }
  /** 表格各行对应的金手指编号。 */
  [[nodiscard]] const std::vector<int>& rowIds() const { return rowIds_; }
  /** 各行的启用勾选框、“编辑”与“删除”按钮，与 rowIds 一一对应。 */
  [[nodiscard]] const std::vector<::win32::ui::Checkbox*>& rowChecks() const { return rowChecks_; }
  [[nodiscard]] const std::vector<::win32::ui::Button*>& rowEditButtons() const { return rowEdits_; }
  [[nodiscard]] const std::vector<::win32::ui::Button*>& rowRemoveButtons() const { return rowRemoves_; }
  /** 表格上方的提示文字（读取中、失败、没有主机、没有金手指等）；没有提示时为空。 */
  [[nodiscard]] const std::string& noticeText() const { return noticeText_; }

  [[nodiscard]] ::win32::ui::Select& searchWidth() const { return *searchWidth_; }
  [[nodiscard]] ::win32::ui::Checkbox& searchSigned() const { return *searchSigned_; }
  [[nodiscard]] ::win32::ui::Select& searchCompare() const { return *searchCompare_; }
  [[nodiscard]] ::win32::ui::TextInput& searchValue() const { return *searchValue_; }
  [[nodiscard]] ::win32::ui::Button& searchStart() const { return *searchStart_; }
  [[nodiscard]] ::win32::ui::Button& searchFilter() const { return *searchFilter_; }
  [[nodiscard]] ::win32::ui::Button& searchClear() const { return *searchClear_; }
  /** 搜索结果表格；没有结果时为空。 */
  [[nodiscard]] ::win32::ui::Table* matchTable() const { return matchTable_; }
  /** 结果表格各行的“添加金手指”按钮，与结果一一对应。 */
  [[nodiscard]] const std::vector<::win32::ui::Button*>& matchButtons() const { return matchButtons_; }
  /** 搜索页签里的说明文字。 */
  [[nodiscard]] const std::string& searchStatusText() const { return searchStatusText_; }

 private:
  void refresh();
  void rebuildList(const contracts::CheatsView& view);
  void rebuildMatches(const contracts::CheatsView& view);
  void syncToolbar(const contracts::CheatsView& view);
  void syncSearch(const contracts::CheatsView& view);
  [[nodiscard]] contracts::CheatSearchInput currentSearch() const;
  [[nodiscard]] static std::string listSignatureOf(const contracts::CheatsView& view);
  [[nodiscard]] static std::string matchSignatureOf(const contracts::CheatsView& view);

  contracts::CheatsModel& model_;
  std::function<void()> unsubscribe_;

  ::win32::ui::Widget* masterField_{nullptr};
  ::win32::ui::Checkbox* master_{nullptr};
  ::win32::ui::Tabs* tabs_{nullptr};

  // 金手指页签
  ::win32::ui::Toolbar* toolbar_{nullptr};
  ::win32::ui::Button* add_{nullptr};
  ::win32::ui::Button* import_{nullptr};
  ::win32::ui::Button* export_{nullptr};
  ::win32::ui::Button* clear_{nullptr};
  ::win32::ui::State* notice_{nullptr};
  ::win32::ui::Stack* body_{nullptr};
  ::win32::ui::Table* table_{nullptr};
  std::vector<int> rowIds_;
  std::vector<::win32::ui::Checkbox*> rowChecks_;
  std::vector<::win32::ui::Button*> rowEdits_;
  std::vector<::win32::ui::Button*> rowRemoves_;
  std::string noticeText_;

  // 搜索页签
  ::win32::ui::State* searchNotice_{nullptr};
  ::win32::ui::Select* searchWidth_{nullptr};
  ::win32::ui::Checkbox* searchSigned_{nullptr};
  ::win32::ui::Select* searchCompare_{nullptr};
  ::win32::ui::TextInput* searchValue_{nullptr};
  ::win32::ui::Button* searchStart_{nullptr};
  ::win32::ui::Button* searchFilter_{nullptr};
  ::win32::ui::Button* searchClear_{nullptr};
  ::win32::ui::Label* searchStatus_{nullptr};
  ::win32::ui::Stack* matchBody_{nullptr};
  ::win32::ui::Table* matchTable_{nullptr};
  std::vector<::win32::ui::Button*> matchButtons_;
  std::string searchStatusText_;

  std::string shownDescription_;
  bool searchStartedShown_{false};
  std::string listSignature_;
  std::string matchSignature_;
  /** 延后重建的定时器编号，0 表示没有。 */
  unsigned refreshTimer_{0};
  /** 正在按模型设置各控件的值：这时它们的变化回调不再回到模型。 */
  bool syncing_{false};
};

}  // namespace ember::win32::ui
