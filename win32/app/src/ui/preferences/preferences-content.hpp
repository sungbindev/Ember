/*
 * ------------------------------------------------------------------------
 * 名称：preferences-content.hpp
 * 说明：“首选项”对话框的内容：左边是分组导航（只用来切换），右边是该分组的设置项（每项一行），改动立即保存，取值与出厂默认不同时可恢复默认；
 *       页面自己提供的分组：“调制解调器”（电话线设置，内容由组装根注入的工厂创建，排在核心登记的分组之后）与“快捷键”（排在最后），都不是核心登记的设置项。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-20
 * 备注：文字与可用状态取自模型，设置项由核心登记，界面不认识具体的设置项；
 *       页面不显示操作结果：保存失败用通知（由控制器发出），控件恢复成模型里的值；输入框在回车或失焦时提交，整数不合格时只把输入框标红并在行内给出说明；
 *       模型变化时：分组或行的结构变了才重建右边的内容，只有取值变了就原地更新（输入中的内容不被无关的变化冲掉，点击中的按钮也不会被销毁）；规则见 docs/05-界面.md 第 4.5 节。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "contracts/preferences/preferences-model.hpp"
#include "contracts/shell/keybindings-model.hpp"
#include "win32/ui/button.hpp"
#include "win32/ui/checkbox.hpp"
#include "win32/ui/layout.hpp"
#include "win32/ui/list.hpp"
#include "win32/ui/scroll-area.hpp"
#include "win32/ui/select.hpp"
#include "win32/ui/setting-row.hpp"
#include "win32/ui/split-view.hpp"
#include "win32/ui/text-input.hpp"
#include "win32/ui/tree.hpp"
#include "win32/ui/widget.hpp"

namespace ember::win32::ui {

/** 首选项对话框的内容。 */
class PreferencesContent final : public ::win32::ui::Widget {
 public:
  /** 一行设置项的控件（给测试读）。 */
  struct RowWidgets {
    std::string id;
    contracts::PreferenceControl control{contracts::PreferenceControl::Text};
    ::win32::ui::SettingRow* row{nullptr};
    ::win32::ui::Select* select{nullptr};
    ::win32::ui::Checkbox* checkbox{nullptr};
    ::win32::ui::TextInput* input{nullptr};
    ::win32::ui::Button* pick{nullptr};
    ::win32::ui::Button* reset{nullptr};
    /** 输入框里的内容是用户改过、还没有提交的。 */
    bool dirty{false};
    /** 下一次模型变化时无条件把输入框恢复成模型里的值（刚提交过）。 */
    bool resync{false};
    /** 输入框里上一次按模型设置的文字。 */
    std::string shownText;
    /** 行里显示的校验说明，空表示没有。 */
    std::string error;
  };

  /** “快捷键”分组里一条命令的控件（给测试读）。 */
  struct KeybindingWidgets {
    std::string id;
    ::win32::ui::SettingRow* row{nullptr};
    ::win32::ui::Button* shortcut{nullptr};
    ::win32::ui::Button* clear{nullptr};
    ::win32::ui::Button* reset{nullptr};
    /** 快捷键按钮上现在显示的文字。 */
    std::string shownText;
    /** 正在等用户按键。 */
    bool capturing{false};
    /** 行里显示的说明，空表示没有。 */
    std::string error;
  };

  /**
   * @param preferences 首选项模型。
   * @param userData “应用”分组里“用户数据目录”一行的模型。
   * @param keybindings “快捷键”分组的模型，对话框关闭时取消正在等的设置；没有时不显示这个分组。
   * @param modemPane 建“调制解调器”分组内容的工厂（由组装根提供，里面是 modem 模块的电话线控件）；没有时不显示这个分组。
   */
  PreferencesContent(contracts::PreferencesModel& preferences, contracts::UserDataModel& userData, contracts::KeybindingsModel* keybindings = nullptr,
                     std::function<std::unique_ptr<::win32::ui::Widget>()> modemPane = nullptr);
  ~PreferencesContent() override;

  [[nodiscard]] ::win32::ui::Size measure(::win32::ui::Size available) override;
  /** 最宽的一页不折行所需的宽度（左栏加右边的内容），与最高的一页（含全部“恢复默认”按钮）所需的高度。 */
  [[nodiscard]] ::win32::ui::Size minimumSize() override;
  void arrange(const ::win32::ui::Rect& bounds) override;

  [[nodiscard]] ::win32::ui::Tree& tree() const { return *tree_; }
  [[nodiscard]] ::win32::ui::SplitView& split() const { return *split_; }
  /** 右边内容区的滚动区域。 */
  [[nodiscard]] ::win32::ui::ScrollArea& pane() const { return *pane_; }
  [[nodiscard]] const std::string& selectedGroupId() const { return selected_; }
  /** 当前分组的各行设置项。 */
  [[nodiscard]] const std::vector<std::unique_ptr<RowWidgets>>& rows() const { return rows_; }
  /** “应用”分组里的“用户数据目录”链接与切换按钮；当前不是“应用”分组时为空。 */
  [[nodiscard]] ::win32::ui::Button* userDataLink() const { return userDataLink_; }
  [[nodiscard]] ::win32::ui::Button* userDataSwitch() const { return userDataSwitch_; }
  /** “调制解调器”分组的电话线内容；当前不是这个分组或没有模型时为空。 */
  [[nodiscard]] ::win32::ui::Widget* phoneLineContent() const { return phoneLineContent_; }
  /** 当前是“快捷键”分组时各条命令的控件，否则为空。 */
  [[nodiscard]] const std::vector<std::unique_ptr<KeybindingWidgets>>& keybindingRows() const { return keybindingRows_; }
  /** “快捷键”分组里的“全部恢复默认”按钮；当前不是这个分组时为空。 */
  [[nodiscard]] ::win32::ui::Button* resetAllKeybindings() const { return resetAllKeybindings_; }

 private:
  void refresh();
  void rebuildPane(const contracts::PreferencesView& view, const contracts::PreferenceGroupView* group, const contracts::UserDataView& userData);
  /**
   * 建一个分组的右边内容；rows 收集各行的控件，userData 返回“用户数据目录”一行的两个按钮（不是“应用”分组时为空）。
   * measuring 为真时用来量尺寸：不放出错说明，各行的“恢复默认”按钮都显示。
   */
  std::unique_ptr<::win32::ui::Stack> buildPane(const contracts::PreferencesView& view, const contracts::PreferenceGroupView* group, const contracts::UserDataView& userData, std::vector<std::unique_ptr<RowWidgets>>& rows,
                                                std::pair<::win32::ui::Button*, ::win32::ui::Button*>& userDataButtons, bool measuring);
  void updateRows(const contracts::PreferenceGroupView& group);
  std::unique_ptr<RowWidgets> makeRow(const contracts::PreferenceRow& row, ::win32::ui::List& list);
  /** 建“快捷键”分组的右边内容；rows 收集各行的控件，resetAll 返回“全部恢复默认”按钮；measuring 为真时用来量尺寸：不放说明段落，各行的“清除”“恢复默认”按钮都显示。 */
  std::unique_ptr<::win32::ui::Stack> buildKeybindingsPane(const contracts::KeybindingsView& view, std::vector<std::unique_ptr<KeybindingWidgets>>& rows, ::win32::ui::Button*& resetAll, bool measuring);
  std::unique_ptr<KeybindingWidgets> makeKeybindingRow(const contracts::KeybindingRowView& spec, ::win32::ui::List& list, bool measuring);
  /** 把模型里的一行显示到控件上；返回显示的内容是否影响布局（文字、按钮是否显示、说明变了）。 */
  static bool applyKeybinding(KeybindingWidgets& widgets, const contracts::KeybindingRowView& spec, bool measuring);
  void updateKeybindingRows(const contracts::KeybindingsView& view);
  void rebuildKeybindingsPane(const contracts::KeybindingsView& view);
  /** 建“调制解调器”分组的右边内容（电话线设置）；phoneLineContent 返回里面的电话线内容控件。 */
  std::unique_ptr<::win32::ui::Widget> buildModemPane(::win32::ui::Widget*& phoneLineContent);
  [[nodiscard]] static std::string keybindingsSignature(const contracts::KeybindingsView& view);
  /** 在列表末尾加“用户数据目录”一行（“应用”分组），返回行里的链接与切换按钮。 */
  std::pair<::win32::ui::Button*, ::win32::ui::Button*> addUserDataRow(::win32::ui::List& list, const contracts::UserDataView& userData);
  void submit(RowWidgets& state);
  [[nodiscard]] static std::string signatureOf(const contracts::PreferencesView& view, const contracts::PreferenceGroupView* group, const contracts::UserDataView& userData);

  contracts::PreferencesModel& preferences_;
  contracts::UserDataModel& userData_;
  contracts::KeybindingsModel* keybindings_;
  /** 建“调制解调器”分组内容的工厂；没有时不显示这个分组。 */
  std::function<std::unique_ptr<::win32::ui::Widget>()> modemPane_;
  std::function<void()> unsubscribePreferences_;
  std::function<void()> unsubscribeKeybindings_;
  ::win32::ui::SplitView* split_{nullptr};
  ::win32::ui::Tree* tree_{nullptr};
  ::win32::ui::ScrollArea* pane_{nullptr};
  std::string selected_;
  std::string paneSignature_;
  std::string treeSignature_;
  std::vector<std::unique_ptr<RowWidgets>> rows_;
  ::win32::ui::Button* userDataLink_{nullptr};
  ::win32::ui::Button* userDataSwitch_{nullptr};
  std::vector<std::unique_ptr<KeybindingWidgets>> keybindingRows_;
  ::win32::ui::Button* resetAllKeybindings_{nullptr};
  /** “调制解调器”分组里正在显示的电话线内容（属于右边的滚动区）。 */
  ::win32::ui::Widget* phoneLineContent_{nullptr};
  /** 右边内容最小尺寸的缓存：对应的各分组结构签名与结果（宽度只含右边内容）。 */
  std::string minimumSignature_;
  ::win32::ui::Size paneMinimum_;
  /** 左栏宽度上限当前设成的值。 */
  double appliedSideMaximum_{0};
};

}  // namespace ember::win32::ui
