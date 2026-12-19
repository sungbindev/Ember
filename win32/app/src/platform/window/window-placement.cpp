/*
 * ------------------------------------------------------------------------
 * 名称：window-placement.cpp
 * 说明：窗口初始位置与大小的实现：用记下的位置（拉回最近显示器的工作区内），没有时居中到主显示器的工作区；取窗口恢复后的大小与现在的位置。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-19
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "platform/window/window-placement.hpp"

#include <windows.h>

#include <algorithm>

#include "shared/window/window-fit.hpp"

namespace ember::win32::platform {

void placeWindow(void* window, int width, int height, std::optional<std::pair<int, int>> position) {
  HWND hwnd = static_cast<HWND>(window);
  RECT area{};
  if (position) {
    // 记下的位置所在（或最近）的显示器的工作区；显示器拔掉后落在别的显示器上
    const POINT point{position->first, position->second};
    MONITORINFO monitor{sizeof(monitor)};
    if (GetMonitorInfoW(MonitorFromPoint(point, MONITOR_DEFAULTTONEAREST), &monitor) != FALSE) {
      area = monitor.rcWork;
      width = std::min(width, static_cast<int>(area.right - area.left));
      height = std::min(height, static_cast<int>(area.bottom - area.top));
      const auto [x, y] = shared::fitWindowInArea(position->first, position->second, width, height, shared::WindowArea{area.left, area.top, area.right, area.bottom});
      SetWindowPos(hwnd, nullptr, x, y, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
      return;
    }
  }
  SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0);
  const int areaWidth = area.right - area.left;
  const int areaHeight = area.bottom - area.top;
  // 放不下时缩到工作区大小，不超出显示器
  width = std::min(width, areaWidth);
  height = std::min(height, areaHeight);
  const int x = area.left + (areaWidth - width) / 2;
  const int y = area.top + (areaHeight - height) / 2;
  SetWindowPos(hwnd, nullptr, x, y, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
}

bool restoredWindowSize(void* window, int& width, int& height) {
  WINDOWPLACEMENT placement{};
  placement.length = sizeof(placement);
  if (!GetWindowPlacement(static_cast<HWND>(window), &placement)) return false;
  width = placement.rcNormalPosition.right - placement.rcNormalPosition.left;
  height = placement.rcNormalPosition.bottom - placement.rcNormalPosition.top;
  return width > 0 && height > 0;
}

bool currentWindowPosition(void* window, int& x, int& y) {
  HWND hwnd = static_cast<HWND>(window);
  if (IsZoomed(hwnd) != FALSE || IsIconic(hwnd) != FALSE) return false;
  RECT rect{};
  if (GetWindowRect(hwnd, &rect) == FALSE) return false;
  x = rect.left;
  y = rect.top;
  return true;
}

}  // namespace ember::win32::platform
