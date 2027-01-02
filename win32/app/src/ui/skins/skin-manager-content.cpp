/*
 * ------------------------------------------------------------------------
 * 名称：skin-manager-content.cpp
 * 说明：“电视皮肤”对话框内容的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-20
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "ui/skins/skin-manager-content.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "shared/i18n/i18n.hpp"

namespace ember::win32::ui {

using ::ember::i18n::tr;
using ::ember::i18n::trNoop;

namespace {

using namespace ::win32::ui;

/** 用户可见的文字。 */
constexpr const char* kSkinHeading = trNoop("皮肤");
constexpr const char* kAdd = trNoop("添加");
constexpr const char* kImport = trNoop("导入");
constexpr const char* kExport = trNoop("导出");
constexpr const char* kRestore = trNoop("还原");
constexpr const char* kRemove = trNoop("删除");
constexpr const char* kName = trNoop("名称");
constexpr const char* kBuiltIn = trNoop("内置");
constexpr const char* kHint = trNoop("拖动绿色方框和四边中点盖住电视机的屏幕，拖动小圆点放到电源灯的位置。");
constexpr const char* kNotice = trNoop("使用皮肤时：“画面比例”“缩放方式”和全屏时的“拉伸铺满”不起作用；“设置→画面尺寸”按屏幕内实际画面的倍数调整窗口，机壳与边框额外占用空间。");
constexpr const char* kScreenHeading = trNoop("屏幕");
constexpr const char* kLockRatio = trNoop("保持 4:3 比例");
constexpr const char* kRoundness = trNoop("屏幕圆角");
constexpr const char* kBendY = trNoop("上下边弯曲");
constexpr const char* kBendX = trNoop("左右边弯曲");
constexpr const char* kLightHeading = trNoop("机壳受光");
constexpr const char* kLightStrength = trNoop("受光强度");
constexpr const char* kLightSpread = trNoop("扩散范围");
constexpr const char* kLedHeading = trNoop("电源指示灯");
constexpr const char* kLedEnabled = trNoop("添加电源指示灯");
constexpr const char* kCircle = trNoop("圆形");
constexpr const char* kSquare = trNoop("方形");
constexpr const char* kLedSize = trNoop("大小");
constexpr const char* kLedColor = trNoop("颜色");
constexpr const char* kPowerPreview = trNoop("预览：电源已打开");
constexpr const char* kShapeCircle = "circle";
constexpr const char* kShapeSquare = "square";
/** 列表条目的标识前缀：“无”的皮肤标识是空串，条目标识不能为空。 */
constexpr const char* kItemPrefix = "skin:";

/** 版面尺寸（逻辑像素）。 */
constexpr double kListWidth = 224;
/** 左列最多可以宽到多少：对话框带宽后预览贴着右边，多出的宽度先给左列。 */
constexpr double kListMaxWidth = 300;
constexpr double kColumnGap = 16;
/**
 * 卡片里列表、名称、按钮之间的间距，组内控件之间的间距，
 * 屏幕与电源指示灯两组之间的间距，两张卡片之间的间距。
 */
constexpr double kBlockGap = 8;
constexpr double kRowGap = 6;
constexpr double kGroupGap = 12;
constexpr double kCardGap = 8;
/** 名称与控件之间的间距、预览与提示文字之间的间距。 */
constexpr double kLabelGap = 8;
constexpr double kHintGap = 6;
/** 列表一行的高度（与组件库的树一致），以及列表最少与最多露出的行数。 */
constexpr double kListRowHeight = 22;
constexpr int kListMinRows = 3;
constexpr int kListMaxRows = 8;
constexpr double kMinWidth = 780;
constexpr double kMinHeight = 680;
constexpr double kPreferredWidth = kMinWidth;
constexpr double kPreferredHeight = kMinHeight;
constexpr double kSliderWidth = 160;

struct ColorChoice {
  shared::SkinLedColor color;
  const char* label;
};

const ColorChoice kColorChoices[] = {{shared::SkinLedColor::Green, trNoop("绿色")}, {shared::SkinLedColor::Red, trNoop("红色")}, {shared::SkinLedColor::Orange, trNoop("橙色")},
                                     {shared::SkinLedColor::Yellow, trNoop("黄色")}, {shared::SkinLedColor::Blue, trNoop("蓝色")}, {shared::SkinLedColor::White, trNoop("白色")}};

std::unique_ptr<Slider> makeSlider(std::function<void(int)> change, int minimum = contracts::kSkinSliderMin, int maximum = contracts::kSkinSliderMax) {
  auto slider = std::make_unique<Slider>();
  slider->setRange(minimum, maximum);
  slider->setStep(1);
  slider->setPreferredWidth(kSliderWidth);
  slider->setOnChange([change = std::move(change)](double value) { change(static_cast<int>(std::lround(value))); });
  return slider;
}

}  // namespace

/** 一行“名称 + 控件”：名称在左，控件占满余下的宽度，两者上下居中。 */
class SkinFormRow final : public ::win32::ui::Widget {
 public:
  SkinFormRow(std::string label, std::unique_ptr<::win32::ui::Widget> control) {
    label_ = static_cast<::win32::ui::Label*>(addChild(std::make_unique<::win32::ui::Label>(std::move(label))));
    control_ = addChild(std::move(control));
  }

  /** 名称自然需要的宽度。 */
  [[nodiscard]] double labelNaturalWidth() const { return label_->measure(::win32::ui::Size{0, 0}).width; }
  /** 名称列的宽度，由所有行里最宽的名称决定。 */
  void setLabelColumn(double width) { labelColumn_ = width; }

  [[nodiscard]] ::win32::ui::Size measure(::win32::ui::Size available) override {
    const double controlWidth = std::max(0.0, available.width - labelColumn_ - kLabelGap);
    const double labelHeight = label_->measure(::win32::ui::Size{0, 0}).height;
    const double controlHeight = control_->measure(::win32::ui::Size{controlWidth, 0}).height;
    return ::win32::ui::Size{available.width, std::max(labelHeight, controlHeight)};
  }

  void arrange(const ::win32::ui::Rect& bounds) override {
    setBounds(bounds);
    const double controlWidth = std::max(0.0, bounds.width - labelColumn_ - kLabelGap);
    const ::win32::ui::Size label = label_->measure(::win32::ui::Size{0, 0});
    const ::win32::ui::Size control = control_->measure(::win32::ui::Size{controlWidth, 0});
    label_->arrange(::win32::ui::Rect{bounds.x, bounds.y + (bounds.height - label.height) / 2.0, labelColumn_, label.height});
    control_->arrange(::win32::ui::Rect{bounds.x + labelColumn_ + kLabelGap, bounds.y + (bounds.height - control.height) / 2.0, controlWidth, control.height});
  }

 private:
  ::win32::ui::Label* label_{nullptr};
  ::win32::ui::Widget* control_{nullptr};
  double labelColumn_{0};
};

/** 高度由外面指定的容器：宽度跟随可用宽度，子控件铺满它。 */
class SkinFixedHeight final : public ::win32::ui::Widget {
 public:
  explicit SkinFixedHeight(std::unique_ptr<::win32::ui::Widget> child) { addChild(std::move(child)); }

  void setHeight(double height) { height_ = height; }
  [[nodiscard]] double height() const { return height_; }

  [[nodiscard]] ::win32::ui::Size measure(::win32::ui::Size available) override { return ::win32::ui::Size{available.width, height_}; }

 private:
  double height_{0};
};

SkinManagerContent::SkinManagerContent(contracts::SkinManagerModel& model) : model_(model) {
  using namespace ::win32::ui;
  // ---- 左边一列：“皮肤”卡片（列表、名称、导入导出与删除）和设置卡片 ----
  auto list = std::make_unique<Tree>();
  list_ = list.get();
  list_->setSelectOnMove(true);
  list_->setOnSelect([this](const std::string& id) {
    if (id.rfind(kItemPrefix, 0) == 0) model_.selectSkin(id.substr(std::string(kItemPrefix).size()));
  });
  auto scroll = std::make_unique<ScrollArea>();
  scroll->setContent(std::move(list));
  listScroll_ = scroll.get();
  auto holder = std::make_unique<SkinFixedHeight>(std::move(scroll));
  listHolder_ = holder.get();

  auto name = std::make_unique<TextInput>();
  name_ = name.get();
  name_->setOnEnter([this] { model_.rename(name_->value()); });
  name_->setOnBlur([this] { model_.rename(name_->value()); });
  auto nameRow = std::make_unique<SkinFormRow>(tr(kName), std::move(name));
  nameRow_ = nameRow.get();
  formRows_.push_back(nameRow_);

  // 两排按钮：添加（选图片）、导入（选皮肤包）、导出；还原（只有内置皮肤显示）、删除
  auto buttons = std::make_unique<FlexBox>(FlexDirection::Column, false, kRowGap, FlexAlign::Stretch);
  auto firstRow = std::make_unique<FlexBox>(FlexDirection::Row, false, kBlockGap, FlexAlign::Stretch);
  auto add = std::make_unique<Button>(tr(kAdd));
  add->setVariant(ButtonVariant::Primary);
  add->setOnClick([this] { model_.addSkin(); });
  add_ = static_cast<Button*>(firstRow->addChild(std::move(add)));
  auto import = std::make_unique<Button>(tr(kImport));
  import->setOnClick([this] { model_.importSkin(); });
  import_ = static_cast<Button*>(firstRow->addChild(std::move(import)));
  auto exportButton = std::make_unique<Button>(tr(kExport));
  exportButton->setOnClick([this] { model_.exportSelected(); });
  export_ = static_cast<Button*>(firstRow->addChild(std::move(exportButton)));
  firstRow->setGrow(add_, 1);
  firstRow->setGrow(import_, 1);
  firstRow->setGrow(export_, 1);
  auto secondRow = std::make_unique<FlexBox>(FlexDirection::Row, false, kBlockGap, FlexAlign::Stretch);
  auto restore = std::make_unique<Button>(tr(kRestore));
  restore->setOnClick([this] { model_.restoreSelected(); });
  restore_ = static_cast<Button*>(secondRow->addChild(std::move(restore)));
  auto remove = std::make_unique<Button>(tr(kRemove));
  remove->setOnClick([this] { model_.removeSelected(); });
  remove_ = static_cast<Button*>(secondRow->addChild(std::move(remove)));
  secondRow->setGrow(restore_, 1);
  secondRow->setGrow(remove_, 1);
  buttons->addChild(std::move(firstRow));
  buttons->addChild(std::move(secondRow));
  leftButtons_ = buttons.get();

  auto skinBody = std::make_unique<FlexBox>(FlexDirection::Column, false, kBlockGap, FlexAlign::Stretch);
  skinBody->addChild(std::move(holder));
  skinBody->addChild(std::make_unique<Divider>());
  skinBody->addChild(std::move(nameRow));
  skinBody->addChild(std::move(buttons));
  auto skinCard = std::make_unique<Panel>();
  skinCard->setTitle(tr(kSkinHeading));
  skinCard->setCompactHead(true);
  skinCard->addContent(std::move(skinBody));
  skinCard_ = static_cast<Panel*>(addChild(std::move(skinCard)));

  // 设置：两组，每组一个小标题，行与行靠得近
  auto controls = std::make_unique<FlexBox>(FlexDirection::Column, false, kGroupGap, FlexAlign::Stretch);

  auto screenGroup = std::make_unique<FlexBox>(FlexDirection::Column, false, kRowGap, FlexAlign::Stretch);
  screenGroup->addChild(std::make_unique<Heading>(tr(kScreenHeading)));
  auto lock = std::make_unique<Checkbox>(tr(kLockRatio));
  lock->setOnChange([this](bool checked) { model_.setLockRatio(checked); });
  lockRatio_ = static_cast<Checkbox*>(screenGroup->addChild(std::move(lock)));
  auto roundness = makeSlider([this](int value) { model_.setScreenRoundness(value); });
  roundness_ = roundness.get();
  auto roundnessRow = std::make_unique<SkinFormRow>(tr(kRoundness), std::move(roundness));
  formRows_.push_back(roundnessRow.get());
  screenGroup->addChild(std::move(roundnessRow));
  auto bendY = makeSlider([this](int value) { model_.setScreenBendY(value); }, contracts::kSkinBendSliderMin, contracts::kSkinBendSliderMax);
  bendY_ = bendY.get();
  auto bendYRow = std::make_unique<SkinFormRow>(tr(kBendY), std::move(bendY));
  formRows_.push_back(bendYRow.get());
  screenGroup->addChild(std::move(bendYRow));
  auto bendX = makeSlider([this](int value) { model_.setScreenBendX(value); }, contracts::kSkinBendSliderMin, contracts::kSkinBendSliderMax);
  bendX_ = bendX.get();
  auto bendXRow = std::make_unique<SkinFormRow>(tr(kBendX), std::move(bendX));
  formRows_.push_back(bendXRow.get());
  screenGroup->addChild(std::move(bendXRow));
  controls->addChild(std::move(screenGroup));

  auto lightGroup = std::make_unique<FlexBox>(FlexDirection::Column, false, kRowGap, FlexAlign::Stretch);
  lightGroup->addChild(std::make_unique<Heading>(tr(kLightHeading)));
  auto lightStrength = makeSlider([this](int value) { model_.setBezelLightStrength(value); });
  lightStrength_ = lightStrength.get();
  auto lightStrengthRow = std::make_unique<SkinFormRow>(tr(kLightStrength), std::move(lightStrength));
  formRows_.push_back(lightStrengthRow.get());
  lightGroup->addChild(std::move(lightStrengthRow));
  auto lightSpread = makeSlider([this](int value) { model_.setBezelLightSpread(value); });
  lightSpread_ = lightSpread.get();
  auto lightSpreadRow = std::make_unique<SkinFormRow>(tr(kLightSpread), std::move(lightSpread));
  formRows_.push_back(lightSpreadRow.get());
  lightGroup->addChild(std::move(lightSpreadRow));
  controls->addChild(std::move(lightGroup));

  auto ledGroup = std::make_unique<FlexBox>(FlexDirection::Column, false, kRowGap, FlexAlign::Stretch);
  ledGroup->addChild(std::make_unique<Heading>(tr(kLedHeading)));
  auto ledEnabled = std::make_unique<Checkbox>(tr(kLedEnabled));
  ledEnabled->setOnChange([this](bool checked) { model_.setLedEnabled(checked); });
  ledEnabled_ = static_cast<Checkbox*>(ledGroup->addChild(std::move(ledEnabled)));
  auto shape = std::make_unique<RadioGroup>();
  shape->setOptions({{kShapeCircle, tr(kCircle), false}, {kShapeSquare, tr(kSquare), false}});
  shape->setValue(kShapeCircle);
  shape->setOnChange([this](const std::string& value) { model_.setLedShape(value == kShapeSquare ? shared::SkinLedShape::Square : shared::SkinLedShape::Circle); });
  ledShape_ = shape.get();
  auto shapeRow = std::make_unique<SkinFormRow>(std::string{}, std::move(shape));
  formRows_.push_back(shapeRow.get());
  ledGroup->addChild(std::move(shapeRow));
  auto size = makeSlider([this](int value) { model_.setLedSize(value); });
  ledSize_ = size.get();
  auto sizeRow = std::make_unique<SkinFormRow>(tr(kLedSize), std::move(size));
  formRows_.push_back(sizeRow.get());
  ledGroup->addChild(std::move(sizeRow));
  auto color = std::make_unique<Select>();
  std::vector<SelectOption> colorOptions;
  for (const ColorChoice& choice : kColorChoices) colorOptions.push_back({shared::skinLedColorName(choice.color), tr(choice.label)});
  color->setOptions(std::move(colorOptions));
  color->setAllowEmpty(false);
  color->setValue(shared::skinLedColorName(shared::SkinLedColor::Green));
  color->setOnChange([this](const std::string& value) {
    for (const ColorChoice& choice : kColorChoices) {
      if (value == shared::skinLedColorName(choice.color)) model_.setLedColor(choice.color);
    }
  });
  ledColor_ = color.get();
  auto colorRow = std::make_unique<SkinFormRow>(tr(kLedColor), std::move(color));
  formRows_.push_back(colorRow.get());
  ledGroup->addChild(std::move(colorRow));
  auto power = std::make_unique<Checkbox>(tr(kPowerPreview));
  power->setChecked(true);
  power->setOnChange([this](bool checked) { preview_->setPowered(checked); });
  powerPreview_ = static_cast<Checkbox*>(ledGroup->addChild(std::move(power)));
  controls->addChild(std::move(ledGroup));
  controls_ = controls.get();
  auto settingsCard = std::make_unique<Panel>();
  settingsCard->addContent(std::move(controls));
  settingsCard_ = static_cast<Panel*>(addChild(std::move(settingsCard)));

  // ---- 右边：预览与摆放，提示文字在它下面 ----
  preview_ = static_cast<SkinPreview*>(addChild(std::make_unique<SkinPreview>(model_)));
  auto hint = std::make_unique<Label>(tr(kHint));
  hint->setWrap(true);
  hint->setMuted(true);
  hint_ = static_cast<Label*>(addChild(std::move(hint)));
  auto notice = std::make_unique<Label>(tr(kNotice));
  notice->setWrap(true);
  notice->setMuted(true);
  notice_ = static_cast<Label*>(addChild(std::move(notice)));

  refresh();
  unsubscribe_ = model_.subscribe([this] { refresh(); });
}

SkinManagerContent::~SkinManagerContent() {
  if (unsubscribe_) unsubscribe_();
}

Size SkinManagerContent::measure(Size available) { return Size{available.width > 0 ? available.width : kPreferredWidth, available.height > 0 ? available.height : kPreferredHeight}; }

Size SkinManagerContent::minimumSize() { return Size{kMinWidth, kMinHeight}; }

void SkinManagerContent::arrange(const Rect& bounds) {
  setBounds(bounds);
  const double rightWidth = std::max(0.0, bounds.width - kListWidth - kColumnGap);

  // 名称列的宽度取各行里最宽的名称
  double labelColumn = 0;
  for (const SkinFormRow* row : formRows_) labelColumn = std::max(labelColumn, row->labelNaturalWidth());
  for (SkinFormRow* row : formRows_) row->setLabelColumn(labelColumn);

  // 右列：预览按图的比例尽量放大（贴着图，没有黑边），提示文字与不起作用的设置说明在它下面；
  // 说明文字的高度跟着预览的宽度变，两遍就稳定
  const bool showHint = hint_->visible();
  Size fitted{rightWidth, bounds.height};
  for (int pass = 0; pass < 2; ++pass) {
    const double textWidth = pass == 0 ? rightWidth : fitted.width;
    const double hintHeight = showHint ? hint_->measure(Size{textWidth, 0}).height + notice_->measure(Size{textWidth, 0}).height + 2 * kHintGap : 0;
    fitted = preview_->fitSize(Size{rightWidth, std::max(0.0, bounds.height - hintHeight)});
  }
  const double previewX = bounds.right() - fitted.width;
  preview_->arrange(Rect{previewX, bounds.y, fitted.width, fitted.height});
  if (showHint) {
    const double hintTop = bounds.y + fitted.height + kHintGap;
    const double hintHeightNow = hint_->measure(Size{fitted.width, 0}).height;
    hint_->arrange(Rect{previewX, hintTop, fitted.width, hintHeightNow});
    notice_->arrange(Rect{previewX, hintTop + hintHeightNow + kHintGap, fitted.width, notice_->measure(Size{fitted.width, 0}).height});
  }

  // 左列：预览不需要的宽度先给左列（有上限），这样对话框左右两边的空隔一样
  const double leftWidth = std::clamp(bounds.width - kColumnGap - fitted.width, kListWidth, kListMaxWidth);
  const bool showSettings = controls_->visible();
  settingsCard_->setVisible(showSettings);
  const auto leftHeight = [&] {
    double height = skinCard_->measure(Size{leftWidth, 0}).height;
    if (showSettings) height += kCardGap + settingsCard_->measure(Size{leftWidth, 0}).height;
    return height;
  };
  // 列表露出的行数跟着皮肤个数走（不留空白），最多 8 行，高度不够时减少，最少 3 行
  int rows = std::clamp(itemCount_, kListMinRows, kListMaxRows);
  for (;; --rows) {
    listHolder_->setHeight(rows * kListRowHeight);
    if (rows <= kListMinRows || leftHeight() <= bounds.height) break;
  }
  const double skinHeight = skinCard_->measure(Size{leftWidth, 0}).height;
  skinCard_->arrange(Rect{bounds.x, bounds.y, leftWidth, skinHeight});
  if (showSettings) settingsCard_->arrange(Rect{bounds.x, bounds.y + skinHeight + kCardGap, leftWidth, settingsCard_->measure(Size{leftWidth, 0}).height});
}

void SkinManagerContent::refresh() {
  const contracts::SkinManagerView view = model_.view();

  // 列表：只在内容变了才重设
  std::string signature;
  std::string selectedId;
  std::vector<TreeItem> items;
  for (const contracts::SkinListItem& skin : view.skins) {
    items.push_back(TreeItem{std::string(kItemPrefix) + skin.id, skin.name, 0, std::nullopt, skin.builtIn ? tr(kBuiltIn) : "", false, false, false});
    signature += skin.id + '\x1f' + skin.name + '\x1f' + (skin.builtIn ? "b" : "u") + '\x1e';
    if (skin.selected) selectedId = std::string(kItemPrefix) + skin.id;
  }
  itemCount_ = static_cast<int>(view.skins.size());
  if (signature != listSignature_) {
    listSignature_ = signature;
    list_->setItems(std::move(items));
  }
  list_->setSelectedId(selectedId);

  const bool editable = view.hasSkin;
  const bool userSkin = view.hasSkin && !view.builtIn;
  remove_->setEnabled(userSkin);
  restore_->setVisible(view.builtIn);
  restore_->setEnabled(view.builtIn && view.modified);
  export_->setEnabled(view.hasSkin);
  nameRow_->setVisible(view.hasSkin);
  name_->setEnabled(userSkin);
  if (!name_->focused() && name_->value() != view.name) name_->setValue(view.name);

  controls_->setVisible(view.hasSkin);
  hint_->setVisible(view.hasSkin);
  notice_->setVisible(view.hasSkin);
  hint_->setText(tr(kHint));
  lockRatio_->setEnabled(editable);
  lockRatio_->setChecked(view.lockRatio);
  roundness_->setEnabled(editable);
  roundness_->setValue(view.screenRoundness);
  bendY_->setEnabled(editable);
  bendY_->setValue(view.screenBendYSlider);
  bendX_->setEnabled(editable);
  bendX_->setValue(view.screenBendXSlider);
  lightStrength_->setEnabled(editable);
  lightStrength_->setValue(view.bezelLightStrengthSlider);
  lightSpread_->setEnabled(editable);
  lightSpread_->setValue(view.bezelLightSpreadSlider);
  ledEnabled_->setEnabled(editable);
  ledEnabled_->setChecked(view.ledEnabled);
  const bool ledEditable = editable && view.ledEnabled;
  ledShape_->setEnabled(ledEditable);
  ledShape_->setValue(view.ledShape == shared::SkinLedShape::Square ? kShapeSquare : kShapeCircle);
  ledSize_->setEnabled(ledEditable);
  ledSize_->setValue(view.ledSize);
  ledColor_->setEnabled(ledEditable);
  ledColor_->setValue(shared::skinLedColorName(view.ledColor));
  powerPreview_->setEnabled(view.hasSkin && view.ledEnabled);
  preview_->refresh();

  // 设置区显示与否、提示文字、图片比例这类会改变版面的内容变了才重新布局
  const std::string layout = std::string(view.hasSkin ? "s" : "-") + (view.builtIn ? "b" : "-") + std::to_string(view.imageWidth) + 'x' + std::to_string(view.imageHeight) + ':' + std::to_string(itemCount_);
  if (layout != layoutSignature_) {
    layoutSignature_ = layout;
    requestLayout();
  }
}

}  // namespace ember::win32::ui
