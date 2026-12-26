/*
 * ------------------------------------------------------------------------
 * 名称：dialog-confirmation.hpp
 * 说明：用与其他对话框一致的主题窗口实现的确认询问：弹出带“是”“否”两个按钮的对话框，等用户回答。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-26
 * 备注：模态：询问归属当前活动窗口（媒体库等对话框里询问时盖在那个对话框上），没有活动窗口时归属主窗口，通知详情始终归属主窗口；
 *       等待期间运行嵌套的消息循环，归属窗口不可用；默认按钮是“否”，Esc 与关闭按钮也是“否”；
 *       主题、边框样式与标题栏图标由装配代码在创建主窗口后设置，之前询问用默认的深色主题。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <functional>
#include <memory>
#include <string>

#include "contracts/shell/confirmation.hpp"
#include "win32/ui/dialog-frame.hpp"
#include "win32/ui/theme.hpp"
#include "win32/ui/widget.hpp"

namespace ember::win32::bootstrap {

/** 用主题对话框询问。 */
class DialogConfirmation final : public contracts::Confirmation {
 public:
  /** 标题栏图标的工厂：每次询问时创建一个 16×16 的图标控件。 */
  using LogoFactory = std::function<std::unique_ptr<::win32::ui::Widget>()>;

  /** @param fallbackOwner 没有活动窗口时取归属窗口（主窗口句柄）。 */
  explicit DialogConfirmation(std::function<void*()> fallbackOwner);

  void setTheme(::win32::ui::ThemeName theme) { theme_ = theme; }
  void setCustomFrame(bool customFrame) { customFrame_ = customFrame; }
  void setLogo(LogoFactory factory) { logo_ = std::move(factory); }

  [[nodiscard]] bool ask(const std::string& title, const std::string& text) override;
  /** 弹出只有“关闭”按钮的对话框显示全文（通知详情），过长时文字区滚动；归属主窗口（点通知不会激活主窗口，当前活动窗口可能是媒体库）；关闭后返回。 */
  void inform(const std::string& title, const std::string& text);

 private:
  /** 显示模态窗口并运行嵌套消息循环，直到 done 为真；mainOwner 为真时归属主窗口，否则归属当前活动窗口。 */
  void runModal(std::unique_ptr<::win32::ui::DialogFrame> frame, const std::string& title, double width, double minimumWidth, bool mainOwner, bool& done, const std::function<void()>& onClose);
  std::function<void*()> fallbackOwner_;
  ::win32::ui::ThemeName theme_{::win32::ui::ThemeName::Dark};
  bool customFrame_{false};
  LogoFactory logo_;
};

}  // namespace ember::win32::bootstrap
