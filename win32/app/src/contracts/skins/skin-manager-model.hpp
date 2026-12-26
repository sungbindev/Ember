/*
 * ------------------------------------------------------------------------
 * 名称：skin-manager-model.hpp
 * 说明：电视皮肤对话框的模型：左边的皮肤列表（含“无”）、选中皮肤的预览与设置（名字、
 *       屏幕区域、圆角、四边弯曲、机壳受光、电源指示灯），
 *       以及用户的操作（选用、导入图片或皮肤包、导出皮肤包、
 *       删除、改名、各项设置、在预览图上拖动屏幕区域与指示灯）。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-20
 * 备注：规则与取值修正都在逻辑层，界面只显示与转发；
 *       选中的皮肤就是正在使用与编辑的皮肤，改动立即保存、立即在主窗口里生效，
 *       没有“确定”与“取消”；操作失败的说明由控制器用外壳通知给出，不在页面里显示；
 *       预览图上的位置都用相对图宽、图高的比例（0 到 1）；
 *       拖动的流程是 hit（点在哪里）→ beginDrag → dragTo（多次）→ endDrag；
 *       内置皮肤只能选用，不能改。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "shared/skin/skin-config.hpp"

namespace ember::win32::contracts {

/** 皮肤列表里的一项；标识为空表示“无”（不使用皮肤）。 */
struct SkinListItem {
  std::string id;
  std::string name;
  bool builtIn{false};
  /** 是否正在使用（也是正在编辑的）。 */
  bool selected{false};
  bool operator==(const SkinListItem&) const = default;
};

/** 预览图上的矩形，相对图宽与图高的比例。 */
struct SkinPreviewRect {
  double x{0};
  double y{0};
  double width{0};
  double height{0};
  bool operator==(const SkinPreviewRect&) const = default;
};

/** 普通滑块的取值范围；弯曲滑块另用 -100 到 100。 */
inline constexpr int kSkinSliderMin = 0;
inline constexpr int kSkinSliderMax = 100;
inline constexpr int kSkinBendSliderMin = -100;
inline constexpr int kSkinBendSliderMax = 100;

/** 对话框此刻要显示的内容。 */
struct SkinManagerView {
  /** 皮肤列表，第一项是“无”。 */
  std::vector<SkinListItem> skins;
  /** 选中的是不是一个皮肤（选“无”时为否，下面的内容都没有意义）。 */
  bool hasSkin{false};
  /** 选中的是内置皮肤：不能删除、名称不能改，其余设置都能改。 */
  bool builtIn{false};
  /** 内置皮肤的设置被用户改过，可以还原成默认的样子。 */
  bool modified{false};
  std::string name;
  /** 图片的尺寸（像素），预览按这个比例画；图片读不出时为 0。 */
  int imageWidth{0};
  int imageHeight{0};
  /** 屏幕区域与屏幕圆角（滑块值、相对屏幕短边的实际比例）。 */
  SkinPreviewRect screen;
  int screenRoundness{0};
  double screenRadius{0};
  /** 左右边、上下边的实际弯曲比例与滑块值。 */
  double screenBendX{0};
  double screenBendY{0};
  int screenBendXSlider{0};
  int screenBendYSlider{0};
  /** 机壳受光的实际取值与滑块值。 */
  double bezelLightStrength{0};
  double bezelLightSpread{0.08};
  int bezelLightStrengthSlider{0};
  int bezelLightSpreadSlider{0};
  /** 拖动屏幕区域的角时是否保持 4:3。 */
  bool lockRatio{true};
  /**
   * 电源指示灯：有没有、形状、占的矩形、大小（滑块值）、
   * 颜色，以及预览里画亮灯与灭灯用的颜色（0xAARRGGBB）。
   */
  bool ledEnabled{false};
  shared::SkinLedShape ledShape{shared::SkinLedShape::Circle};
  SkinPreviewRect led;
  int ledSize{0};
  shared::SkinLedColor ledColor{shared::SkinLedColor::Green};
  std::uint32_t ledOnColor{0};
  std::uint32_t ledOffColor{0};
  bool operator==(const SkinManagerView&) const = default;
};

/** 预览图上点中的对象。 */
enum class SkinTarget { None, Screen, Led };

/** 抓住对象的哪里：整体移动、角缩放，或边中点调弯曲。 */
enum class SkinGrip { Move, TopLeft, TopRight, BottomLeft, BottomRight, TopEdge, BottomEdge, LeftEdge, RightEdge };

/** 点击测试的结果。 */
struct SkinHit {
  SkinTarget target{SkinTarget::None};
  SkinGrip grip{SkinGrip::Move};
  bool operator==(const SkinHit&) const = default;
};

/** 预览图的位图：每个像素 0xAARRGGBB，颜色已预乘透明度，行优先、没有行间空隙。 */
struct SkinPreviewBitmap {
  int width{0};
  int height{0};
  std::vector<std::uint32_t> pixels;
};

/** 电视皮肤对话框的模型。 */
class SkinManagerModel {
 public:
  virtual ~SkinManagerModel() = default;

  [[nodiscard]] virtual SkinManagerView view() const = 0;

  /** 选用一个皮肤；标识为空是“无”。 */
  virtual void selectSkin(const std::string& id) = 0;
  /**
   * 请用户选一张电视机的图片，添加为新皮肤并立即选用；
   * 用户取消时什么都不做；失败时用外壳通知说明。
   */
  virtual void addSkin() = 0;
  /**
   * 请用户选一个皮肤包（.emberskin），导入为新皮肤并立即选用；
   * 用户取消时什么都不做；失败时用外壳通知说明。
   */
  virtual void importSkin() = 0;
  /**
   * 请用户选保存位置，把选中的皮肤（内置的也可以）导出成皮肤包，方便分享给别人；
   * 用户取消时什么都不做；成功与失败都用外壳通知说明。
   */
  virtual void exportSelected() = 0;
  /** 询问后删除选中的用户皮肤，删除后改为“无”。 */
  virtual void removeSelected() = 0;
  /** 询问后把选中的内置皮肤还原成默认的样子（用户改过的设置全部丢掉）。 */
  virtual void restoreSelected() = 0;
  /** 给选中的用户皮肤改名；内置皮肤不能改名。 */
  virtual void rename(const std::string& name) = 0;

  virtual void setLockRatio(bool lock) = 0;
  /** 屏幕圆角（滑块值 0 到 100）。 */
  virtual void setScreenRoundness(int value) = 0;
  /** 左右边、上下边弯曲（滑块值 -100 到 100）。 */
  virtual void setScreenBendX(int value) = 0;
  virtual void setScreenBendY(int value) = 0;
  /** 机壳受光强度与扩散范围（滑块值 0 到 100）。 */
  virtual void setBezelLightStrength(int value) = 0;
  virtual void setBezelLightSpread(int value) = 0;
  virtual void setLedEnabled(bool enabled) = 0;
  virtual void setLedShape(shared::SkinLedShape shape) = 0;
  /** 指示灯的大小（滑块值 0 到 100）。 */
  virtual void setLedSize(int value) = 0;
  virtual void setLedColor(shared::SkinLedColor color) = 0;

  /**
   * 预览图上的一点点中了什么。
   * @param x 横坐标，相对图宽的比例。
   * @param y 纵坐标，相对图高的比例。
   * @param tolerance 抓角的容差，相对图宽的比例（界面按手柄的大小换算）。
   */
  [[nodiscard]] virtual SkinHit hit(double x, double y, double tolerance) const = 0;
  /** 开始拖动：从点中的位置开始。 */
  virtual void beginDrag(const SkinHit& hit, double x, double y) = 0;
  /** 拖到新的位置：实时更新预览，不保存。 */
  virtual void dragTo(double x, double y) = 0;
  /** 拖动结束：保存。 */
  virtual void endDrag() = 0;

  /**
   * 预览图的位图：把选中皮肤的图片缩小到放得进 maxWidth × maxHeight（保持比例，不放大）；
   * 没有选中皮肤或图片读不出时为空指针；同一张图、同一个大小返回同一份，不重复缩小。
   */
  [[nodiscard]] virtual std::shared_ptr<const SkinPreviewBitmap> previewBitmap(int maxWidth, int maxHeight) const = 0;

  /**
   * 主窗口里正在显示的真实画面（机器在运行或暂停时最近的一帧），预览把它画在游戏画面的位置上，
   * 调整屏幕方框时能看到真实的效果；没有画面时为空指针。
   */
  [[nodiscard]] virtual std::shared_ptr<const SkinPreviewBitmap> liveFrame() const = 0;

  /** 订阅内容变化；返回取消订阅的函数。 */
  [[nodiscard]] virtual std::function<void()> subscribe(std::function<void()> handler) = 0;
};

}  // namespace ember::win32::contracts
