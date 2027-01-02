/*
 * ------------------------------------------------------------------------
 * 名称：about-content.hpp
 * 说明：“关于 Ember”对话框的内容：头部是标志、应用名（大字）与应用名正下方的应用描述（13 号、常规字重、正文色，与应用名左对齐），应用名加描述与标志垂直居中，右边靠右对齐两行：应用版本与核心版本、下一行是编译时间；作者、主页地址（链接）、问题反馈（邮箱地址，点击复制）、项目地址（链接）、许可证（竖排），“ROM 贡献者”小节（标题加一句致谢），以及“第三方依赖”小节（一行说明和一张表：名称与版本、作者、许可）。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-25
 * 备注：文字取自模型，界面只显示；两个网址链接不折行，对话框的最小宽度按它们算；只有表格滚动（上面的头部、信息与说明固定），滚动条贴着对话框的右边；版本读取中显示“正在读取…”，读不到显示“读取失败”；表格里名称一列的悬停提示是该项的用途；规则见 docs/05-界面.md 第 8 节。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <functional>
#include <memory>
#include <string>

#include "contracts/system/about-model.hpp"
#include "win32/ui/button.hpp"
#include "win32/ui/description-row.hpp"
#include "win32/ui/label.hpp"
#include "win32/ui/layout.hpp"
#include "win32/ui/scroll-area.hpp"
#include "win32/ui/table.hpp"
#include "win32/ui/widget.hpp"

namespace ember::win32::ui {

/** “关于 Ember”对话框的内容。 */
class AboutContent final : public ::win32::ui::Widget {
 public:
  /**
   * @param model 关于对话框的模型。
   * @param logo 标志控件（应用图标），由装配代码提供；为空时不显示标志。
   */
  AboutContent(contracts::AboutModel& model, std::unique_ptr<::win32::ui::Widget> logo);
  ~AboutContent() override;

  [[nodiscard]] ::win32::ui::Size measure(::win32::ui::Size available) override;
  /** 头部、信息行不折行、表格各列放得下所需的宽度；高度是上面固定部分加上表格区至少露出的一点。 */
  [[nodiscard]] ::win32::ui::Size minimumSize() override;
  void arrange(const ::win32::ui::Rect& bounds) override;

  /** 应用名下面的应用描述。 */
  [[nodiscard]] std::string descriptionText() const { return description_->text(); }
  /** 应用描述与头部的区域（给测试读）。 */
  [[nodiscard]] const ::win32::ui::Rect& descriptionBounds() const { return description_->bounds(); }
  [[nodiscard]] const ::win32::ui::Rect& headerBounds() const { return header_->bounds(); }
  /** 右上角的版本一行文字。 */
  [[nodiscard]] std::string versionsText() const { return versions_->text(); }
  /** 版本下面的编译时间一行文字。 */
  [[nodiscard]] std::string buildTimeText() const { return buildTime_->text(); }
  /** 主页地址的链接按钮。 */
  [[nodiscard]] ::win32::ui::Button& homepageLink() const { return *homepageLink_; }
  /** 项目地址的链接按钮。 */
  [[nodiscard]] ::win32::ui::Button& projectLink() const { return *projectLink_; }
  /** 问题反馈一行的邮箱按钮，点击把邮箱地址复制到剪贴板。 */
  [[nodiscard]] ::win32::ui::Button& emailLink() const { return *emailLink_; }
  /** “ROM 贡献者”小节标题的区域（给测试读）。 */
  [[nodiscard]] const ::win32::ui::Rect& romHeadingBounds() const { return romHeading_->bounds(); }
  /** ROM 贡献者的致谢文字（给测试读）。 */
  [[nodiscard]] std::string romThanksText() const { return romThanks_->text(); }
  /** 第三方依赖表格。 */
  [[nodiscard]] ::win32::ui::Table& table() const { return *table_; }

 private:
  void refresh();
  void copyEmail();

  contracts::AboutModel& model_;
  std::function<void()> unsubscribe_;
  ::win32::ui::ScrollArea* scroll_{nullptr};
  ::win32::ui::Widget* top_{nullptr};
  ::win32::ui::Widget* header_{nullptr};
  ::win32::ui::Widget* facts_{nullptr};
  ::win32::ui::Label* description_{nullptr};
  ::win32::ui::DescriptionRow* versions_{nullptr};
  ::win32::ui::DescriptionRow* buildTime_{nullptr};
  ::win32::ui::Button* homepageLink_{nullptr};
  ::win32::ui::Button* projectLink_{nullptr};
  ::win32::ui::Button* emailLink_{nullptr};
  ::win32::ui::Widget* romHeading_{nullptr};
  ::win32::ui::DescriptionRow* romThanks_{nullptr};
  ::win32::ui::Table* table_{nullptr};
  std::string shownVersions_;
};

}  // namespace ember::win32::ui
