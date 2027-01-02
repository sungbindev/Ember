/*
 * ------------------------------------------------------------------------
 * 名称：shortcut.hpp
 * 说明：快捷键的写法与检查：把按键事件写成“Ctrl+Shift+K”这样的文字，检查登记的默认快捷键与用户设置的快捷键是否合格，算出每条命令实际使用的快捷键。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-16
 * 备注：快捷键是修饰键（Ctrl、Shift、Alt，可任意顺序、可没有）加一个按键，或单独一个按键；
 *       采集按键事件时写成规范顺序（Ctrl、Shift、Alt），
 *       normalizeShortcut 把其他顺序也化成规范写法；
 *       检查规则：写法合格、不与保留组合（Esc、Alt+F4、Ctrl+A 等）和菜单的 Alt+助记字母冲突。
 *       设置过的快捷键优先级最高：键盘独占时命中就留给外壳，不交给机器。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace ember::win32::shared {

/** 修饰键的位，取值与控件库的 Modifier 一致。 */
inline constexpr unsigned kShortcutShift = 1;
inline constexpr unsigned kShortcutCtrl = 2;
inline constexpr unsigned kShortcutAlt = 4;

/**
 * 鼠标手势快捷键的文字：按下滚轮键与双击右键；
 * 只有声明了可以用鼠标的命令（如“释放鼠标”）能用。
 */
inline constexpr const char* kShortcutMiddleClick = "MiddleClick";
inline constexpr const char* kShortcutRightDoubleClick = "RightDoubleClick";

/** 是否是鼠标手势快捷键。 */
[[nodiscard]] bool isMouseShortcut(const std::string& shortcut);

/** 快捷键的显示文字：鼠标手势写成中文（按下滚轮键、双击右键），键盘快捷键原样。 */
[[nodiscard]] std::string shortcutDisplayText(const std::string& shortcut);

/**
 * 画面右下角“捕获鼠标”提示的文字：“点击捕获鼠标，按下滚轮键释放”
 * “点击捕获鼠标，按 Ctrl+Alt+R 释放”；释放鼠标没有快捷键时只有“点击捕获鼠标”。
 */
[[nodiscard]] std::string mouseCaptureHintText(const std::string& releaseShortcut);

/**
 * 按键事件写成快捷键文字。
 * @param virtualKey Windows 虚拟键码。
 * @param modifiers 修饰键组合（kShortcutShift 等的和）。
 * @returns 快捷键文字；修饰键本身、Win 键与不认识的键没有值。
 */
[[nodiscard]] std::optional<std::string> shortcutFromKey(int virtualKey, unsigned modifiers);

/** 快捷键文字里是否含 Ctrl 或 Alt。 */
[[nodiscard]] bool shortcutHasCtrlOrAlt(const std::string& shortcut);

/**
 * 快捷键文字的写法是否合格：前面是 Ctrl、Shift、Alt 中的修饰键（任意顺序、各至多一次、可没有），
 * 最后是一个合格的按键名，或是单独一个鼠标手势；不看保留组合。
 */
[[nodiscard]] bool isValidShortcutText(const std::string& shortcut);

/**
 * 把快捷键文字化成规范写法：修饰键按 Ctrl、Shift、Alt 排列，再接按键；
 * 鼠标手势与写法不合格的文字原样返回。
 */
[[nodiscard]] std::string normalizeShortcut(const std::string& shortcut);

/**
 * 检查快捷键（登记的默认快捷键与用户设置的快捷键用同一套规则）：
 * 写法合格、不占保留组合与菜单的 Alt 加助记字母（按规范写法比较）。
 * @param shortcut 快捷键文字，修饰键顺序不限。
 * @param menuMnemonics 菜单的助记字母，Alt 加它们不能作为快捷键。
 * @param acceptsMouse 命令是否可以用鼠标手势。
 * @returns 合格时没有值，不合格时是原因。
 */
[[nodiscard]] std::optional<std::string> checkShortcut(const std::string& shortcut, const std::vector<char>& menuMnemonics, bool acceptsMouse = false);

/** 一条命令与它的默认快捷键（没有时为空）。 */
struct CommandShortcut {
  std::string id;
  std::string defaultShortcut;
  /** 是否可以用鼠标手势。 */
  bool acceptsMouse{false};
};

/**
 * 算出每条命令实际使用的快捷键，结果都是规范写法。
 * 用户的修改（空串表示清除）在命令不存在、写法或规则不合格、与前面已采用的修改重复时不采用；没有被修改的命令用默认快捷键，默认快捷键被别的命令的修改占用时没有快捷键。
 * @param commands 全部命令，按这个顺序处理。
 * @param overrides 用户的修改，命令标识到快捷键。
 * @param menuMnemonics 菜单的助记字母。
 * @returns 命令标识到实际快捷键（空串表示没有），每条命令都有一项。
 */
[[nodiscard]] std::map<std::string, std::string> resolveShortcuts(const std::vector<CommandShortcut>& commands, const std::map<std::string, std::string>& overrides, const std::vector<char>& menuMnemonics);

}  // namespace ember::win32::shared
