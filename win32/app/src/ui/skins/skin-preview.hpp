/*
 * ------------------------------------------------------------------------
 * 名称：skin-preview.hpp
 * 说明：电视皮肤预览与摆放控件：按弧形轮廓合成真实画面、玻璃边与机壳受光，
 *       图上叠着绿色轮廓、角与边中点手柄和电源指示灯。拖方框里面是移动，
 *       拖角是缩放，拖边中点调弯曲，拖指示灯是移动，拖指示灯右下角是调大小。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-20
 * 备注：位置与大小的换算、不出图、保持 4:3 等规则都在模型里，
 *       本控件只把鼠标位置换成相对图宽图高的比例交给模型；
 *       没有选中皮肤、图片读不出时画一行提示文字；内置皮肤只显示，不能拖动；
 *       指示灯的亮灭预览由 setPowered 设置（不影响真正的电视画面）。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <memory>

#include "contracts/skins/skin-manager-model.hpp"
#include "win32/ui/widget.hpp"

namespace ember::win32::ui {

/** 皮肤预览与摆放控件。 */
class SkinPreview final : public ::win32::ui::Widget {
 public:
  /** @param model 皮肤对话框的模型，必须比本对象活得久。 */
  explicit SkinPreview(contracts::SkinManagerModel& model);
  ~SkinPreview() override;

  /** 重新读取模型并重画；模型变化时由对话框内容调用。 */
  void refresh();
  /** 预览里指示灯是亮还是灭。 */
  void setPowered(bool powered);
  [[nodiscard]] bool powered() const { return powered_; }

  /** 图在控件里的矩形（逻辑像素，窗口坐标）；没有图时宽高为 0。 */
  [[nodiscard]] ::win32::ui::Rect imageRect() const;
  /**
   * 在 available 里按图的宽高比尽量放大后的尺寸（控件刚好贴着图，
   * 没有黑边）；没有图时就是 available。
   */
  [[nodiscard]] ::win32::ui::Size fitSize(::win32::ui::Size available) const;

  [[nodiscard]] ::win32::ui::Size measure(::win32::ui::Size available) override;
  void arrange(const ::win32::ui::Rect& bounds) override;
  void onTimer(unsigned id) override;
  [[nodiscard]] ::win32::ui::CursorKind cursor() const override;
  void paint(::win32::ui::Canvas& canvas) override;
  bool onMouseDown(const ::win32::ui::MouseEvent& event) override;
  bool onMouseUp(const ::win32::ui::MouseEvent& event) override;
  bool onMouseMove(const ::win32::ui::MouseEvent& event) override;

 private:
  /** 窗口坐标换成相对图宽、图高的比例。 */
  [[nodiscard]] ::win32::ui::Point toImage(::win32::ui::Point position) const;
  /** 图上的比例矩形换成窗口坐标。 */
  [[nodiscard]] ::win32::ui::Rect toWindow(const contracts::SkinPreviewRect& rect) const;
  [[nodiscard]] contracts::SkinHit hitAt(::win32::ui::Point position) const;
  [[nodiscard]] bool editable() const { return view_.hasSkin && view_.imageWidth > 0; }
  /** 启动下一次刷新的定时器（已经在跑时什么都不做）。 */
  void startTimer();

  contracts::SkinManagerModel& model_;
  contracts::SkinManagerView view_;
  /** 合成缓存：源图、真实帧或配置任一变化时重建。 */
  std::shared_ptr<const contracts::SkinPreviewBitmap> composed_;
  std::shared_ptr<const contracts::SkinPreviewBitmap> composedSource_;
  std::shared_ptr<const contracts::SkinPreviewBitmap> composedFrame_;
  contracts::SkinManagerView composedView_;
  bool powered_{true};
  bool dragging_{false};
  unsigned timer_{0};
  ::win32::ui::Point lastPosition_{};
};

}  // namespace ember::win32::ui
