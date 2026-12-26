/*
 * ------------------------------------------------------------------------
 * 名称：printer-popup-content.hpp
 * 说明：系统栏打印机项的弹出面板内容：标题“打印机”，
 *       打印机的分段单选（9 针、24 针，撑满面板宽度），
 *       输出格式的圆点单选（PNG 图片、PDF 文件，横排一行），
 *       宽行纸开关（只有 24 针时可用），
 *       状态（未接、空闲、打印中、停在撕纸位置、打印完成）、
 *       已输出的页数与最近一页的文件名（各占一行，不换行，面板高度不变），
 *       底部的“退纸”按钮（纸上有内容时可用）与“打开输出目录”按钮。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-04
 * 备注：规则见 docs/05-界面.md 第 4.3 节；文字与可用状态来自模型，
 *       模型变化时同步（打印机的状态在运行期间由控制器定时读取，这里不另外读取）；
 *       面板关闭时内容销毁、取消订阅。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <functional>

#include "contracts/media/media-model.hpp"
#include "win32/ui/button.hpp"
#include "win32/ui/checkbox.hpp"
#include "win32/ui/label.hpp"
#include "win32/ui/radio-group.hpp"
#include "win32/ui/widget.hpp"

namespace ember::win32::ui {

/** 打印机面板的内容。 */
class PrinterPopupContent final : public ::win32::ui::Widget {
 public:
  /** @param model 介质模块的模型，必须比本控件活得久。 */
  explicit PrinterPopupContent(contracts::MediaModel& model);
  ~PrinterPopupContent() override;

  [[nodiscard]] ::win32::ui::Size measure(::win32::ui::Size available) override;
  void arrange(const ::win32::ui::Rect& bounds) override;

  /** 面板里的控件（测试用）。 */
  [[nodiscard]] ::win32::ui::RadioGroup& modelChoice() { return *choice_; }
  [[nodiscard]] ::win32::ui::RadioGroup& formatChoice() { return *format_; }
  [[nodiscard]] ::win32::ui::Checkbox& wideSwitch() { return *wide_; }
  [[nodiscard]] ::win32::ui::Label& stateText() { return *state_; }
  [[nodiscard]] ::win32::ui::Label& pagesText() { return *pages_; }
  [[nodiscard]] ::win32::ui::Label& lastFileText() { return *lastFile_; }
  [[nodiscard]] ::win32::ui::Button& ejectButton() { return *eject_; }
  [[nodiscard]] ::win32::ui::Button& directoryButton() { return *directory_; }

 private:
  void refresh();

  contracts::MediaModel& model_;
  ::win32::ui::Widget* stack_{nullptr};
  ::win32::ui::Widget* actions_{nullptr};
  ::win32::ui::RadioGroup* choice_{nullptr};
  ::win32::ui::RadioGroup* format_{nullptr};
  ::win32::ui::Checkbox* wide_{nullptr};
  ::win32::ui::Label* state_{nullptr};
  ::win32::ui::Label* pages_{nullptr};
  ::win32::ui::Label* lastFile_{nullptr};
  ::win32::ui::Button* eject_{nullptr};
  ::win32::ui::Button* directory_{nullptr};
  std::function<void()> unsubscribe_;
};

}  // namespace ember::win32::ui
