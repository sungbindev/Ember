/*
 * ------------------------------------------------------------------------
 * 名称：phone-line-content.hpp
 * 说明：首选项“调制解调器”分组的内容（电话线设置）：电话局地址（右边有“恢复默认”按钮）与端口两个输入框，输入框下面一行写电话线的连接状态。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：文字取自模型，界面只显示与转发操作；地址或端口改了之后输入框失去焦点、按回车、点“恢复默认”或内容销毁（关闭首选项、切到别的分组）时立即保存并连接，没有变化时不请求；“恢复默认”只在输入框里的内容与默认的不一样时显示；
 *       模型变化时只有保存着的地址或端口变了、或刚提交过才换输入框里的文字（连接状态变化时不打断用户正在输入的内容）；
 *       页面不显示操作结果（失败的通知由控制器发出）；规则见 docs/05-界面.md 第 4.5 节的“调制解调器”分组。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <functional>
#include <string>

#include "contracts/modem/phone-line-model.hpp"
#include "win32/ui/button.hpp"
#include "win32/ui/field.hpp"
#include "win32/ui/layout.hpp"
#include "win32/ui/text-input.hpp"
#include "win32/ui/widget.hpp"

namespace ember::win32::ui {

/** 电话线设置的内容。 */
class PhoneLineContent final : public ::win32::ui::Widget {
 public:
  /** @param model 电话线模型，必须比本对象活得久。 */
  explicit PhoneLineContent(contracts::PhoneLineModel& model);
  ~PhoneLineContent() override;

  [[nodiscard]] ::win32::ui::Size measure(::win32::ui::Size available) override;
  /** 输入框不换行所需的宽度，与在这个宽度下装下全部内容（状态说明按两行算）所需的高度。 */
  [[nodiscard]] ::win32::ui::Size minimumSize() override;
  void arrange(const ::win32::ui::Rect& bounds) override;

  [[nodiscard]] ::win32::ui::TextInput& hostInput() const { return *hostInput_; }
  [[nodiscard]] ::win32::ui::TextInput& portInput() const { return *portInput_; }
  [[nodiscard]] ::win32::ui::Button& restoreButton() const { return *restore_; }
  [[nodiscard]] ::win32::ui::Button& registerButton() const { return *register_; }
  [[nodiscard]] ::win32::ui::Field& statusField() const { return *statusField_; }

 private:
  /** 按模型刷新输入框、状态说明与“恢复默认”。 */
  void refresh();
  /** 输入框里的地址或端口与保存着的不一样时，交给模型保存并连接。 */
  void apply();
  /** 把输入框填回默认的地址与端口并立即生效。 */
  void restoreDefault();
  /** 输入框里的内容与默认的不一样时才显示“恢复默认”。 */
  void updateRestore();

  contracts::PhoneLineModel& model_;
  std::function<void()> unsubscribe_;
  ::win32::ui::Stack* stack_{nullptr};
  ::win32::ui::TextInput* hostInput_{nullptr};
  ::win32::ui::TextInput* portInput_{nullptr};
  ::win32::ui::Button* restore_{nullptr};
  ::win32::ui::Button* register_{nullptr};
  ::win32::ui::Field* statusField_{nullptr};
  /** 上一次写进输入框的模型内容：保存着的设置没变时不覆盖用户正在输入的文字。 */
  contracts::PhoneLineView shown_;
  /** 刚提交过：下一次刷新无条件把输入框换成模型的内容（失败时回到核心保存的内容）。 */
  bool reset_{false};
  /** 上一次状态说明的文字：变了才重新布局。 */
  std::string layoutSignature_;
};

}  // namespace ember::win32::ui
