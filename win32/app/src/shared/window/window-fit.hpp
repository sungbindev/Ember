/*
 * ------------------------------------------------------------------------
 * 名称：window-fit.hpp
 * 说明：把窗口摆进显示器工作区的纯计算：记下的位置在显示器变了（拔掉、换分辨率）后可能落在屏幕外，要拉回工作区内。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-08
 * 备注：不含系统类型，坐标单位都是设备像素；窗口比工作区大时贴着工作区的左上角。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <algorithm>
#include <utility>

namespace ember::win32::shared {

/** 显示器的工作区（去掉任务栏的可用区域）。 */
struct WindowArea {
  int left{0};
  int top{0};
  int right{0};
  int bottom{0};
};

/**
 * 把窗口左上角限制在工作区内，使整个窗口都在工作区里。
 * @return 调整后的左上角 (x, y)。
 */
[[nodiscard]] inline std::pair<int, int> fitWindowInArea(int x, int y, int width, int height, const WindowArea& area) {
  const int maxX = std::max(area.left, area.right - width);
  const int maxY = std::max(area.top, area.bottom - height);
  return {std::clamp(x, area.left, maxX), std::clamp(y, area.top, maxY)};
}

}  // namespace ember::win32::shared
