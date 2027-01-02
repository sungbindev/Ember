/*
 * ------------------------------------------------------------------------
 * 名称：screen-window.hpp
 * 说明：运行画面的子窗口：主窗口里的一个子窗口，用 Direct3D 11 显示核心给出的 RGBA 帧，按画面比例与缩放方式居中放大，周围黑底，上面可以叠一张提示位图。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-20
 * 备注：规则见 docs/08-Win32原生外壳.md 第 5.5 节：每帧把像素上传到动态纹理，适应窗口用双线性采样，整数倍用最近邻采样；交换链用 DXGI 1.0 的位块传送模式（Windows 7 没有翻转模型），
 *       设备功能级别最低取 9_1，优先用硬件设备，创建不出时（没有显卡或驱动、虚拟机没有 3D 加速）回退到 WARP 软件设备，两者都创建不出时构造函数抛出异常，由组装根弹出提示并退出，不做 GDI 降级；着色器是预先编译好的字节码（screen-shaders.hpp）。
 *       子窗口对鼠标透明（WM_NCHITTEST 返回 HTTRANSPARENT），鼠标与键盘都由主窗口的控件处理；弹层（菜单、通知、悬停提示等）都是独立的分层小窗口，自己盖在画面之上；
 *       必须在窗口所在的线程使用；本头文件不含任何 Direct3D 与 Windows 类型。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "shared/screen/screen-layout.hpp"
#include "shared/skin/skin-image.hpp"

namespace ember::win32::platform {

/** 运行画面的子窗口。 */
class ScreenWindow {
 public:
  /**
   * 在父窗口里创建画面子窗口（先不显示，设置位置后显示）。
   * @param parentWindow 父窗口句柄（HWND）。
   * @throws std::runtime_error 创建窗口失败，或硬件与 WARP 的 Direct3D 11 设备都创建不出。
   */
  explicit ScreenWindow(void* parentWindow);
  ~ScreenWindow();
  ScreenWindow(const ScreenWindow&) = delete;
  ScreenWindow& operator=(const ScreenWindow&) = delete;

  /** 窗口句柄（HWND）。 */
  [[nodiscard]] void* handle() const;

  /** 放到父窗口客户区里的这个矩形（设备像素）；宽或高为 0 时隐藏。 */
  void setBounds(const shared::ScreenRect& rect);
  /** 子窗口现在的大小（设备像素），也就是画布的大小。 */
  [[nodiscard]] shared::ScreenRect bounds() const;
  /** 子窗口在屏幕上的矩形（屏幕坐标，设备像素）；还没有显示时宽高为 0。 */
  [[nodiscard]] shared::ScreenRect screenBounds() const;

  /** 显示方式：画面比例、缩放方式、画面效果、画面色彩与上下各裁掉的行数。 */
  void setView(shared::ScreenAspect aspect, shared::ScreenScaling scaling, shared::ScreenFilter filter, shared::ScreenColor color, int cropLines);
  /** 电视效果：关、NTSC 扫描线、PAL 扫描线；每条源扫描线占不到 3 个设备像素时效果逐渐减弱。 */
  void setTvEffect(shared::TvEffect effect);
  /**
   * 设置电视皮肤；空指针取消。有皮肤时子窗口就是整张皮肤图的显示框：
   * 先画皮肤图，再把画面铺满皮肤配置里的屏幕区域，
   * 最后画机壳受光、弧形屏幕与电源指示灯；画面比例与缩放方式不再起作用。
   * 图片超过显卡能用的纹理大小时缩小后使用。
   */
  void setSkin(const std::shared_ptr<const shared::SkinPackage>& skin);
  /** 皮肤上电源指示灯的亮灭；没有皮肤或皮肤没有指示灯时不起作用。 */
  void setSkinPowered(bool powered);

  /**
   * 上传新的一帧（只上传，要调用 render 才显示）。
   * @param pixels 像素，每个 4 字节，内存顺序 R、G、B、A，按行从上到下，共 width × height 个。
   */
  void setFrame(const std::uint32_t* pixels, std::uint32_t width, std::uint32_t height);
  /** 画面是否显示：没有开机与断电时机器没有画面，不显示纹理里残留的上一帧。 */
  void setFrameVisible(bool visible);

  /**
   * 设置叠在画面上的提示位图，铺满子窗口；空指针清除。
   * @param pixels 预乘透明度的 BGRA 像素，每行紧密排列，共 width × height 个。
   * @param glass 各个提示框的矩形（设备像素，相对子窗口）：画面在这些区域里先模糊（毛玻璃）再叠上位图；宽或高为 0 的矩形、空列表表示没有。
   * @param glassRadius 提示框的圆角半径（设备像素）：毛玻璃只在圆角矩形里。
   */
  void setOverlay(const std::uint8_t* pixels, int width, int height, const std::vector<shared::ScreenRect>& glass, int glassRadius);

  /** 把当前内容画出来并显示。 */
  void render();

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace ember::win32::platform
