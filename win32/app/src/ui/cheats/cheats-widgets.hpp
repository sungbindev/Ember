/*
 * ------------------------------------------------------------------------
 * 名称：cheats-widgets.hpp
 * 说明：金手指对话框与编辑对话框共用的小控件与取值：固定宽度的容器、带标签的输入项、字节数的选项。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-10
 * 备注：只给 ui/cheats 里的文件包含。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <memory>
#include <string>
#include <vector>

#include "win32/ui/field.hpp"
#include "win32/ui/select.hpp"
#include "win32/ui/widget.hpp"
#include "shared/i18n/i18n.hpp"

namespace ember::win32::ui::cheats {

using ::ember::i18n::tr;
using ::ember::i18n::trNoop;

inline constexpr const char* kWidth1 = trNoop("1 字节");
inline constexpr const char* kWidth2 = trNoop("2 字节");
inline constexpr const char* kWidth4 = trNoop("4 字节");

/** 固定宽度的容器：子控件的宽度固定，高度取自己的。 */
class FixedWidth final : public ::win32::ui::Widget {
 public:
  FixedWidth(std::unique_ptr<::win32::ui::Widget> child, double width) : width_(width) { child_ = addChild(std::move(child)); }

  [[nodiscard]] ::win32::ui::Size measure(::win32::ui::Size available) override {
    const ::win32::ui::Size size = child_->measure({width_, available.height});
    return {width_, size.height};
  }
  void arrange(const ::win32::ui::Rect& bounds) override {
    setBounds(bounds);
    child_->arrange(bounds);
  }
  [[nodiscard]] bool stretchesWidth() const override { return false; }

 private:
  double width_;
  ::win32::ui::Widget* child_{nullptr};
};

/** 给控件配上标签与说明。 */
inline std::unique_ptr<::win32::ui::Field> fieldOf(const char* label, std::unique_ptr<::win32::ui::Widget> control, const char* description = nullptr) {
  auto field = std::make_unique<::win32::ui::Field>();
  field->setLabel(tr(label));
  if (description != nullptr) field->setDescription(tr(description));
  field->setControl(std::move(control));
  return field;
}

inline std::vector<::win32::ui::SelectOption> widthOptions() { return {{"1", tr(kWidth1)}, {"2", tr(kWidth2)}, {"4", tr(kWidth4)}}; }

/** 字节数选项的值转成数字，不认识的当 1 个字节。 */
inline int widthOf(const std::string& value) { return value == "2" ? 2 : (value == "4" ? 4 : 1); }

}  // namespace ember::win32::ui::cheats
