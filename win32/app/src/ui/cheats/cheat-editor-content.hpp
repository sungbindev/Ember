/*
 * ------------------------------------------------------------------------
 * 名称：cheat-editor-content.hpp
 * 说明：“添加金手指”“编辑金手指”对话框的内容（两个对话框用同一个内容）：
 *       输入项竖着排成一列（宽 360）：输入方式（横排圆形单选）、名称、种类（横排圆形单选），
 *       然后是金手指码，或地址、字节数、值、比较值，最下面是“保存”“取消”。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-10
 * 备注：内容取自模型的编辑区；只在模型换了编辑区（revision 变了）
 *       时重新填输入框，其他刷新不冲掉正在输入的文字；
 *       保存时先交给模型检查，不合格的输入框标成错误；
 *       保存成功与取消后由控制器关掉对话框；规则见 docs/05-界面.md 第 4.9 节。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "contracts/cheats/cheats-model.hpp"
#include "win32/ui/button.hpp"
#include "win32/ui/field.hpp"
#include "win32/ui/label.hpp"
#include "win32/ui/layout.hpp"
#include "win32/ui/radio-group.hpp"
#include "win32/ui/select.hpp"
#include "win32/ui/text-input.hpp"
#include "win32/ui/widget.hpp"

namespace ember::win32::ui {

/** 添加与编辑金手指的对话框内容。 */
class CheatEditorContent final : public ::win32::ui::Widget {
 public:
  explicit CheatEditorContent(contracts::CheatsModel& model);
  ~CheatEditorContent() override;

  [[nodiscard]] ::win32::ui::Size measure(::win32::ui::Size available) override;
  [[nodiscard]] ::win32::ui::Size minimumSize() override;
  void arrange(const ::win32::ui::Rect& bounds) override;

  // ---- 给测试读的控件 ----
  [[nodiscard]] ::win32::ui::RadioGroup& modeGroup() const { return *mode_; }
  [[nodiscard]] ::win32::ui::TextInput& codeInput() const { return *code_; }
  [[nodiscard]] ::win32::ui::TextInput& nameInput() const { return *name_; }
  [[nodiscard]] ::win32::ui::RadioGroup& kindGroup() const { return *kind_; }
  [[nodiscard]] ::win32::ui::TextInput& addressInput() const { return *address_; }
  [[nodiscard]] ::win32::ui::Select& widthSelect() const { return *width_; }
  [[nodiscard]] ::win32::ui::TextInput& valueInput() const { return *value_; }
  [[nodiscard]] ::win32::ui::TextInput& compareInput() const { return *compare_; }
  [[nodiscard]] ::win32::ui::Button& saveButton() const { return *save_; }
  [[nodiscard]] ::win32::ui::Button& cancelButton() const { return *cancel_; }
  /** 编辑已有的一项时显示的地址、种类与码；添加时为空。 */
  [[nodiscard]] const std::string& infoText() const { return infoText_; }
  /** 某个输入项现在是否显示。 */
  [[nodiscard]] bool codeShown() const { return codeField_->visible(); }
  [[nodiscard]] bool kindShown() const { return kindBox_->visible(); }
  [[nodiscard]] bool modeShown() const { return modeBox_->visible(); }
  [[nodiscard]] bool addressShown() const { return addressBox_->visible(); }
  [[nodiscard]] bool widthShown() const { return widthBox_->visible(); }
  [[nodiscard]] bool valueShown() const { return valueBox_->visible(); }
  [[nodiscard]] bool compareShown() const { return compareBox_->visible(); }

 private:
  /** 编辑区现在的情形，决定显示哪些输入项。 */
  struct Situation {
    bool adding{true};
    bool useCode{true};
    bool patch{false};
  };

  void refresh();
  /** 按情形显示或隐藏各输入项。 */
  void applyVisibility(const Situation& situation);
  /** 输入方式与种类的选择变了，或模型换了编辑区之后的情形。 */
  [[nodiscard]] Situation currentSituation() const;
  [[nodiscard]] contracts::CheatDraft currentDraft() const;
  void saveEditor();
  void clearInvalid();

  contracts::CheatsModel& model_;
  std::function<void()> unsubscribe_;

  ::win32::ui::Stack* stack_{nullptr};
  ::win32::ui::Widget* modeBox_{nullptr};
  ::win32::ui::RadioGroup* mode_{nullptr};
  ::win32::ui::Widget* nameBox_{nullptr};
  ::win32::ui::TextInput* name_{nullptr};
  ::win32::ui::Widget* kindBox_{nullptr};
  ::win32::ui::RadioGroup* kind_{nullptr};
  ::win32::ui::Field* codeField_{nullptr};
  ::win32::ui::TextInput* code_{nullptr};
  ::win32::ui::Label* info_{nullptr};
  ::win32::ui::Widget* addressBox_{nullptr};
  ::win32::ui::TextInput* address_{nullptr};
  ::win32::ui::Widget* widthBox_{nullptr};
  ::win32::ui::Select* width_{nullptr};
  ::win32::ui::Widget* valueBox_{nullptr};
  ::win32::ui::TextInput* value_{nullptr};
  ::win32::ui::Widget* compareBox_{nullptr};
  ::win32::ui::TextInput* compare_{nullptr};
  ::win32::ui::Button* save_{nullptr};
  ::win32::ui::Button* cancel_{nullptr};

  std::string infoText_;
  /** 模型里正在编辑的是已有的一项（编辑）还是新的（添加）、是不是补丁。 */
  bool adding_{true};
  bool editingPatch_{false};
  std::uint64_t shownRevision_{0};
  /** 正在按模型设置各控件的值：这时它们的变化回调不再回到模型。 */
  bool syncing_{false};
};

}  // namespace ember::win32::ui
