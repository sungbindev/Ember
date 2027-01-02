/*
 * ------------------------------------------------------------------------
 * 名称：rom-version-content.hpp
 * 说明：“选择 ROM 版本”小对话框的内容：一个面板，标题是机型名称，标题右边是“手动添加文件”按钮，里面每个 ROM 版本一行（版本名、文件名与大小、“使用”按钮）。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-05
 * 备注：文字与可用状态取自模型；当前使用的版本按钮置灰并显示“当前使用”；
 *       点击经模型操作，对话框由控制器关闭；模型变化时只在内容变了才重建；规则见 docs/05-界面.md 第 4.7 节。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <functional>
#include <string>
#include <vector>

#include "contracts/machines/machines-model.hpp"
#include "win32/ui/button.hpp"
#include "win32/ui/layout.hpp"
#include "win32/ui/scroll-area.hpp"
#include "win32/ui/widget.hpp"

namespace ember::win32::ui {

/** “选择 ROM 版本”对话框的内容。 */
class RomVersionContent final : public ::win32::ui::Widget {
 public:
  /** 一个版本一行里的按钮（给测试读）。 */
  struct ChoiceWidgets {
    std::string fileName;
    ::win32::ui::Button* pick{nullptr};
  };

  explicit RomVersionContent(contracts::RomModel& rom);
  ~RomVersionContent() override;

  [[nodiscard]] ::win32::ui::Size measure(::win32::ui::Size available) override;
  /** 各行不折行所需的宽度；高度是全部行刚好放下所需的高度（不出滚动条）。 */
  [[nodiscard]] ::win32::ui::Size minimumSize() override;
  void arrange(const ::win32::ui::Rect& bounds) override;

  [[nodiscard]] const std::vector<ChoiceWidgets>& choices() const { return choices_; }
  /** 标题右边“手动添加文件”的按钮。 */
  [[nodiscard]] ::win32::ui::Button* fileButton() const { return file_; }

 private:
  void refresh();
  void rebuild(const contracts::RomChoiceView& view);
  [[nodiscard]] static std::string signatureOf(const contracts::RomChoiceView& view);

  contracts::RomModel& rom_;
  std::function<void()> unsubscribe_;
  ::win32::ui::ScrollArea* pane_{nullptr};
  ::win32::ui::Widget* stack_{nullptr};
  std::string signature_;
  std::vector<ChoiceWidgets> choices_;
  ::win32::ui::Button* file_{nullptr};
};

}  // namespace ember::win32::ui
