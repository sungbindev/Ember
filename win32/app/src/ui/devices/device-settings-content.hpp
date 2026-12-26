/*
 * ------------------------------------------------------------------------
 * 名称：device-settings-content.hpp
 * 说明：“设备接入”对话框的内容：磁带机一项——“虚拟设备 / 物理设备”单选加一行说明；选了物理设备时下面出现“声音输入”“声音输出”两个下拉框，各带一行提示。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-07
 * 备注：文字与选项取自模型，界面只显示与转发操作；页面不显示操作结果（保存失败的通知由控制器发出）；
 *       模型变化时原地更新所有控件，下拉框是否显示、说明与提示的文字变了才请求重新布局；对话框内容显示时与展开下拉框之前都让模型重新读设备列表；规则见 docs/05-界面.md 的“设备接入”一节。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <functional>
#include <string>

#include "contracts/devices/device-settings-model.hpp"
#include "win32/ui/field.hpp"
#include "win32/ui/layout.hpp"
#include "win32/ui/radio-group.hpp"
#include "win32/ui/select.hpp"
#include "win32/ui/state.hpp"
#include "win32/ui/widget.hpp"

namespace ember::win32::ui {

/** 设备接入对话框的内容。 */
class DeviceSettingsContent final : public ::win32::ui::Widget {
 public:
  /** @param model 设备接入模型，必须比本对象活得久。 */
  explicit DeviceSettingsContent(contracts::DeviceSettingsModel& model);
  ~DeviceSettingsContent() override;

  [[nodiscard]] ::win32::ui::Size measure(::win32::ui::Size available) override;
  /** 单选、下拉框不换行所需的宽度，与在这个宽度下装下全部内容（两个下拉框与它们的提示都按显示算）所需的高度。 */
  [[nodiscard]] ::win32::ui::Size minimumSize() override;
  void arrange(const ::win32::ui::Rect& bounds) override;

  [[nodiscard]] ::win32::ui::State& failedState() const { return *failed_; }
  [[nodiscard]] ::win32::ui::Field& tapeField() const { return *tapeField_; }
  [[nodiscard]] ::win32::ui::RadioGroup& tapeSource() const { return *tapeSource_; }
  [[nodiscard]] ::win32::ui::Field& inputField() const { return *inputField_; }
  [[nodiscard]] ::win32::ui::Select& input() const { return *input_; }
  [[nodiscard]] ::win32::ui::Field& outputField() const { return *outputField_; }
  [[nodiscard]] ::win32::ui::Select& output() const { return *output_; }

 private:
  void refresh();

  contracts::DeviceSettingsModel& model_;
  std::function<void()> unsubscribe_;
  ::win32::ui::Stack* stack_{nullptr};
  ::win32::ui::State* failed_{nullptr};
  ::win32::ui::Field* tapeField_{nullptr};
  ::win32::ui::RadioGroup* tapeSource_{nullptr};
  ::win32::ui::Field* inputField_{nullptr};
  ::win32::ui::Select* input_{nullptr};
  ::win32::ui::Field* outputField_{nullptr};
  ::win32::ui::Select* output_{nullptr};
  /** 上一次影响布局的内容签名：没变就不重新布局。 */
  std::string layoutSignature_;
};

}  // namespace ember::win32::ui
