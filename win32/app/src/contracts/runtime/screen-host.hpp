/*
 * ------------------------------------------------------------------------
 * 名称：screen-host.hpp
 * 说明：运行画面的宿主：界面层的画面控件经它设置画面子窗口的位置与显示方式、叠上提示位图、换算指针位置，并控制键盘独占与鼠标捕获；实现把这些接到平台层的 Direct3D 子窗口、原始输入与手柄。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-19
 * 备注：位置与大小都是设备像素，相对主窗口的客户区；键盘模式只表达“画面控件现在要怎么采集”，窗口不在前台、失去激活时由使用方先关掉；
 *       鼠标手势（按下滚轮键、双击右键）经 setOnMouseGesture 交给外壳，
 *       由快捷键设置里的“释放鼠标”决定是否释放。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include "shared/screen/pointer-mapping.hpp"
#include "shared/screen/screen-layout.hpp"
#include "shared/skin/skin-image.hpp"

namespace ember::win32::contracts {

/**
 * 键盘怎么交给机器：Off 不采集；Shared 采集按键并上报（F 键、Tab、
 * Esc 与带 Ctrl、Alt、Meta 的组合留给外壳，快捷键照常生效）；Exclusive 独占，
 * 物理按键都交给机器，只有已登记为外壳快捷键的按键例外（优先级最高）。
 */
enum class KeyboardMode { Off, Shared, Exclusive };

/** 运行画面的宿主。 */
class ScreenHost {
 public:
  virtual ~ScreenHost() = default;

  /** 画面子窗口放到这个矩形（设备像素，相对主窗口客户区）；宽或高为 0 时隐藏。 */
  virtual void setBounds(const shared::ScreenRect& rect) = 0;
  /**
   * 显示方式：画面比例、缩放方式、画面效果、画面色彩与是否显示全部扫描线（否则上下各裁掉一部分）。
   */
  virtual void setView(shared::ScreenAspect aspect, shared::ScreenScaling scaling, shared::ScreenFilter filter, shared::ScreenColor color, bool showAllLines) = 0;
  /** 电视效果：关、NTSC 扫描线或 PAL 扫描线。 */
  virtual void setTvEffect(shared::TvEffect effect) = 0;
  /**
   * 电视皮肤：空指针取消。有皮肤时画面子窗口就是整张皮肤图的显示框，画面铺满皮肤的屏幕区域，
   * nominalRatio 变成皮肤图的宽高比，指针位置按屏幕区域换算成标准帧的坐标。
   */
  virtual void setSkin(const std::shared_ptr<const shared::SkinPackage>& skin) = 0;
  /** 皮肤上电源指示灯的亮灭（机器通电为亮）。 */
  virtual void setSkinPowered(bool powered) = 0;
  /**
   * 按当前显示方式，画面框的标称宽高比：画面（含像素宽高比）
   * 加上四周的玻璃边；有皮肤时是皮肤图的宽高比。
   */
  [[nodiscard]] virtual double nominalRatio() const = 0;
  /** 画面是否显示：没有开机与断电时机器没有画面，不显示纹理里残留的上一帧。 */
  virtual void setFrameVisible(bool visible) = 0;
  /** 核心自启动以来送来的帧数（不论是否被画出）；显示帧率用它按时间求差。 */
  [[nodiscard]] virtual std::uint64_t publishedFrames() const = 0;
  /**
   * 设置叠在画面上的提示位图（预乘透明度的 BGRA，铺满画面子窗口）；空指针清除。
   * @param glass 各个提示框的矩形（设备像素，相对画面子窗口）：画面子窗口先把这些区域里的画面模糊（毛玻璃），再叠上位图；宽或高为 0 的矩形、空列表表示没有。
   * @param glassRadius 提示框的圆角半径（设备像素）。
   */
  virtual void setOverlay(const std::uint8_t* pixels, int width, int height, const std::vector<shared::ScreenRect>& glass, int glassRadius) = 0;

  /** 指针（相对画面子窗口左上角，设备像素）在标准帧上的位置；还没有画面时没有值。 */
  [[nodiscard]] virtual std::optional<shared::FramePoint> toFramePoint(double x, double y) const = 0;

  /** 设置键盘怎么交给机器；窗口不在前台、失去激活时由使用方先设为 Off。 */
  virtual void setKeyboardMode(KeyboardMode mode) = 0;
  /** 开启或关闭鼠标捕获：开启时指针隐藏并只给相对位移；返回之后是否捕获着。 */
  virtual bool setMouseCaptured(bool captured) = 0;
  /**
   * 设置捕获鼠标期间做了鼠标手势（按下滚轮键、双击右键，
   * 400 毫秒内两次右键按下的第二次）时的回调：参数是手势的快捷键文字
   * （MiddleClick、RightDoubleClick）；返回真表示外壳已经处理（如释放鼠标），这次按下不再送给机器。
   */
  virtual void setOnMouseGesture(std::function<bool(const std::string& gesture)> handler) = 0;
  /**
   * 设置确认机器没有鼠标光标时的回调（程序换成 DOS、游戏）；
   * 捕获鼠标的使用方据此自动释放。
   */
  virtual void setOnMachineCursorLost(std::function<void()> handler) = 0;
};

}  // namespace ember::win32::contracts
