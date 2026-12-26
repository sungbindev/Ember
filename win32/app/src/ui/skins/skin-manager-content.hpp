/*
 * ------------------------------------------------------------------------
 * 名称：skin-manager-content.hpp
 * 说明：“电视皮肤”对话框的内容：左边一列是两张卡片：“皮肤”卡片（皮肤列表，第一项是“无”，
 *       露出 3 到 8 行、多的滚动，不留空白；名称、“导入…”“导出…”与“删除”）和设置卡片
 *       （“屏幕”：保持 4:3、圆角与四边弯曲；“机壳受光”：强度与范围；
 *       “电源指示灯”：有无、形状、大小、颜色、预览亮灭）；
 *       右边整块是预览与摆放控件（直接在图上拖动屏幕轮廓与电源指示灯），
 *       按图的比例尽量放大并贴着右边，提示文字与不起作用的设置的说明在它下面；
 *       左右两边距对话框边的空隔相同，多出来的宽度先给左列（有上限），其余留在两列之间。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-20
 * 备注：选中的皮肤就是正在使用与编辑的皮肤，改动立即保存、立即在主窗口里生效，
 *       所以没有“确定”与“取消”；文字与可用状态取自模型，界面只显示与转发操作；
 *       选了“无”时右边只显示提示，没有设置项；内置皮肤同样可以调，只是不能删除；
 *       操作失败由控制器用外壳通知说明，页面里不显示；规则见 docs/05-界面.md 第 4.10 节。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "contracts/skins/skin-manager-model.hpp"
#include "win32/ui/button.hpp"
#include "win32/ui/checkbox.hpp"
#include "win32/ui/divider.hpp"
#include "win32/ui/label.hpp"
#include "win32/ui/layout.hpp"
#include "win32/ui/panel.hpp"
#include "win32/ui/radio-group.hpp"
#include "win32/ui/scroll-area.hpp"
#include "win32/ui/select.hpp"
#include "win32/ui/slider.hpp"
#include "win32/ui/text-input.hpp"
#include "win32/ui/tree.hpp"
#include "win32/ui/widget.hpp"
#include "ui/skins/skin-preview.hpp"

namespace ember::win32::ui {

class SkinFormRow;
class SkinFixedHeight;

/** 电视皮肤对话框的内容。 */
class SkinManagerContent final : public ::win32::ui::Widget {
 public:
  /** @param model 皮肤对话框的模型，必须比本对象活得久。 */
  explicit SkinManagerContent(contracts::SkinManagerModel& model);
  ~SkinManagerContent() override;

  [[nodiscard]] ::win32::ui::Size measure(::win32::ui::Size available) override;
  [[nodiscard]] ::win32::ui::Size minimumSize() override;
  void arrange(const ::win32::ui::Rect& bounds) override;

  // 给测试读的控件
  [[nodiscard]] ::win32::ui::Tree& list() const { return *list_; }
  [[nodiscard]] ::win32::ui::Button& addButton() const { return *add_; }
  [[nodiscard]] ::win32::ui::Button& importButton() const { return *import_; }
  [[nodiscard]] ::win32::ui::Button& exportButton() const { return *export_; }
  [[nodiscard]] ::win32::ui::Button& restoreButton() const { return *restore_; }
  [[nodiscard]] ::win32::ui::Button& removeButton() const { return *remove_; }
  [[nodiscard]] ::win32::ui::TextInput& nameInput() const { return *name_; }
  [[nodiscard]] SkinPreview& preview() const { return *preview_; }
  [[nodiscard]] ::win32::ui::Checkbox& lockRatio() const { return *lockRatio_; }
  [[nodiscard]] ::win32::ui::Slider& roundness() const { return *roundness_; }
  [[nodiscard]] ::win32::ui::Slider& bendY() const { return *bendY_; }
  [[nodiscard]] ::win32::ui::Slider& bendX() const { return *bendX_; }
  [[nodiscard]] ::win32::ui::Slider& lightStrength() const { return *lightStrength_; }
  [[nodiscard]] ::win32::ui::Slider& lightSpread() const { return *lightSpread_; }
  [[nodiscard]] ::win32::ui::Checkbox& ledEnabled() const { return *ledEnabled_; }
  [[nodiscard]] ::win32::ui::RadioGroup& ledShape() const { return *ledShape_; }
  [[nodiscard]] ::win32::ui::Slider& ledSize() const { return *ledSize_; }
  [[nodiscard]] ::win32::ui::Select& ledColor() const { return *ledColor_; }
  [[nodiscard]] ::win32::ui::Checkbox& powerPreview() const { return *powerPreview_; }
  [[nodiscard]] ::win32::ui::Widget& controls() const { return *controls_; }
  [[nodiscard]] ::win32::ui::Label& hint() const { return *hint_; }
  [[nodiscard]] ::win32::ui::Label& notice() const { return *notice_; }

 private:
  void refresh();

  contracts::SkinManagerModel& model_;
  std::function<void()> unsubscribe_;
  ::win32::ui::Panel* skinCard_{nullptr};
  ::win32::ui::Panel* settingsCard_{nullptr};
  SkinFixedHeight* listHolder_{nullptr};
  ::win32::ui::ScrollArea* listScroll_{nullptr};
  ::win32::ui::Tree* list_{nullptr};
  SkinFormRow* nameRow_{nullptr};
  ::win32::ui::TextInput* name_{nullptr};
  /** 左列里带名称的行（名称、圆角、形状、大小、颜色）：名称列取最宽的一行，控件才对得齐。 */
  std::vector<SkinFormRow*> formRows_;
  ::win32::ui::Widget* leftButtons_{nullptr};
  ::win32::ui::Button* add_{nullptr};
  ::win32::ui::Button* import_{nullptr};
  ::win32::ui::Button* export_{nullptr};
  ::win32::ui::Button* restore_{nullptr};
  ::win32::ui::Button* remove_{nullptr};
  SkinPreview* preview_{nullptr};
  ::win32::ui::Widget* controls_{nullptr};
  ::win32::ui::Label* hint_{nullptr};
  ::win32::ui::Label* notice_{nullptr};
  ::win32::ui::Checkbox* lockRatio_{nullptr};
  ::win32::ui::Slider* roundness_{nullptr};
  ::win32::ui::Slider* bendY_{nullptr};
  ::win32::ui::Slider* bendX_{nullptr};
  ::win32::ui::Slider* lightStrength_{nullptr};
  ::win32::ui::Slider* lightSpread_{nullptr};
  ::win32::ui::Checkbox* ledEnabled_{nullptr};
  ::win32::ui::RadioGroup* ledShape_{nullptr};
  ::win32::ui::Slider* ledSize_{nullptr};
  ::win32::ui::Select* ledColor_{nullptr};
  ::win32::ui::Checkbox* powerPreview_{nullptr};
  /** 上一次列表的内容签名：没变就不重设列表。 */
  std::string listSignature_;
  /** 列表里的皮肤个数（含“无”），列表露出的行数按它算。 */
  int itemCount_{0};
  /** 上一次影响布局的内容签名：没变就不请求重新布局。 */
  std::string layoutSignature_;
};

}  // namespace ember::win32::ui
