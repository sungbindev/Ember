/*
 * ------------------------------------------------------------------------
 * 名称：window-placement.hpp
 * 说明：窗口的初始位置与大小：大小由调用方给出（逻辑像素换成设备像素），
 *       位置用上次退出时记下的，没有记过就居中到主显示器的工作区；还能取窗口恢复后的大小与现在的位置。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-19
 * 备注：规则见 docs/05-界面.md 第 2、9 节：窗口位置与大小退出时记下，下次启动沿用，
 *       记下的位置落在显示器之外时拉回最近显示器的工作区；不恢复最大化。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <optional>
#include <utility>

namespace ember::win32::platform {

/**
 * 摆放窗口：有记下的位置时放到那里（拉回最近显示器的工作区内），没有时居中到主显示器的工作区；放不下时宽高缩到工作区大小。
 * @param window 窗口句柄（HWND）。
 * @param width 窗口的宽（设备像素）。
 * @param height 窗口的高（设备像素）。
 * @param position 记下的窗口左上角位置（设备像素，虚拟屏幕坐标）；没有记过为空。
 */
void placeWindow(void* window, int width, int height, std::optional<std::pair<int, int>> position = std::nullopt);

/**
 * 取窗口恢复后（非最大化）的大小；窗口现在是最大化或最小化时也取到最大化之前的大小。
 * @param window 窗口句柄（HWND）。
 * @param width 输出窗口的宽（设备像素）。
 * @param height 输出窗口的高（设备像素）。
 * @return 取到了。
 */
[[nodiscard]] bool restoredWindowSize(void* window, int& width, int& height);

/**
 * 取窗口现在左上角的位置（设备像素，虚拟屏幕坐标）；窗口最大化或最小化时位置不是用户摆的，取不到。
 * @param window 窗口句柄（HWND）。
 * @param x 输出左上角的横坐标。
 * @param y 输出左上角的纵坐标。
 * @return 取到了。
 */
[[nodiscard]] bool currentWindowPosition(void* window, int& x, int& y);

}  // namespace ember::win32::platform
