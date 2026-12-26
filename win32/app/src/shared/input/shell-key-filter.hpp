/*
 * ------------------------------------------------------------------------
 * 名称：shell-key-filter.hpp
 * 说明：键盘独占期间的按键分流：已登记为外壳快捷键的按键（含不带修饰键的单键）留给外壳，
 *       其余按键（含直接按的 F1 到 F12）都交给机器。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-16
 * 备注：拦不拦由调用方给出的函数回答：独占时回答的同时外壳执行命令，
 *       共享时只查是否已登记（执行走窗口的键盘消息，免得重复执行）；
 *       留给外壳的键按住不放的重复按下与对应的松开也一并留下，不会漏到机器里，
 *       松开时把按下时命中的快捷键文字交给松开回调（按键映射的命令据此松开机器上的键）；
 *       修饰键本身不参与，Meta 不算修饰键；规则见 docs/05-界面.md 第 5、7 节。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <functional>
#include <map>
#include <string>
#include <string_view>

namespace ember::win32::shared {

/** 独占键盘期间的按键分流。 */
class ShellKeyFilter {
 public:
  /**
   * 回答一个按键是不是外壳的快捷键：
   * 参数是虚拟键码与 kShortcutCtrl 等修饰键位的和，是的话外壳已经执行。
   */
  using Handler = std::function<bool(int virtualKey, unsigned modifiers)>;

  /** 留给外壳的键松开时调用，参数是按下时命中的快捷键文字（规范写法）。 */
  using ReleaseHandler = std::function<void(const std::string& shortcut)>;

  /**
   * 处理一次按键。
   * @param code 键位名。
   * @param up 是否是松开。
   * @param virtualKey Windows 虚拟键码，为 0 时不问外壳。
   * @param commandModifiers 此刻按着的 Ctrl、Alt、
   *   Meta 键（commandModifierBit 的位或，包含这次按键本身的变化）。
   * @param handler 询问外壳，没有时不拦。
   * @param onRelease 留给外壳的键松开时交给它，没有时不通知。
   * @returns 真表示这个按键留给了外壳，不要上报给机器。
   */
  [[nodiscard]] bool takes(std::string_view code, bool up, int virtualKey, unsigned commandModifiers, const Handler& handler, const ReleaseHandler& onRelease);

  /** 把留给外壳、还没松开的键都交给松开回调并忘掉（采集方式变化时用，免得映射的机器键卡住）。 */
  void releaseHeld(const ReleaseHandler& onRelease);

  /** 重新开始采集：忘掉按着的 Shift 与留给外壳的键，不通知松开。 */
  void reset();

 private:
  /** 按着的 Shift 键（左右各一位）。 */
  unsigned shiftKeys_{0};
  /** 已留给外壳、还没松开的键：键位名到按下时命中的快捷键文字。 */
  std::map<std::string_view, std::string> held_;
};

}  // namespace ember::win32::shared
