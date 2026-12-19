/*
 * ------------------------------------------------------------------------
 * 名称：runtime-panel-content.cpp
 * 说明：运行面板内容的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-19
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "ui/runtime/runtime-panel-content.hpp"

#include <algorithm>
#include <memory>
#include <string>

#include "win32/ui/layout.hpp"
#include "shared/i18n/i18n.hpp"

namespace ember::win32::ui {

using ::ember::i18n::tr;

namespace {

/** 运行面板里音量滑块的宽度（逻辑像素）。 */
constexpr double kVolumeSliderWidth = 80;

/** 创建一个按钮并加进容器。 */
::win32::ui::Button* addButton(::win32::ui::Widget& parent, const char* label, ::win32::ui::IconId icon, std::function<void()> onClick) {
  auto button = std::make_unique<::win32::ui::Button>(label);
  button->setIcon(icon);
  button->setOnClick(std::move(onClick));
  return static_cast<::win32::ui::Button*>(parent.addChild(std::move(button)));
}

}  // namespace

RuntimePanelContent::RuntimePanelContent(contracts::RuntimeModel& model) : model_(model) {
  auto row = std::make_unique<::win32::ui::Row>();
  auto actions = std::make_unique<::win32::ui::Actions>();
  power_ = addButton(*actions, tr("开机"), ::win32::ui::IconId::Power, [this] { model_.togglePower(); });
  power_->setVariant(::win32::ui::ButtonVariant::Primary);
  pause_ = addButton(*actions, tr("暂停"), ::win32::ui::IconId::PlayerPause, [this] { model_.togglePause(); });
  softReset_ = addButton(*actions, tr("软复位"), ::win32::ui::IconId::Rotate, [this] { model_.softReset(); });
  hardReset_ = addButton(*actions, tr("硬复位"), ::win32::ui::IconId::Refresh, [this] { model_.hardReset(); });
  row->addChild(std::move(actions));

  auto volume = std::make_unique<::win32::ui::Row>();
  auto mute = std::make_unique<::win32::ui::Button>(tr("静音"));
  mute->setVariant(::win32::ui::ButtonVariant::Ghost);
  mute->setIconOnly(true);
  mute->setCompact(true);
  mute->setIcon(::win32::ui::IconId::Volume);
  mute->setTooltip(tr("静音"));
  mute->setOnClick([this] { model_.toggleMute(); });
  mute_ = static_cast<::win32::ui::Button*>(volume->addChild(std::move(mute)));
  auto slider = std::make_unique<::win32::ui::Slider>();
  slider->setPreferredWidth(kVolumeSliderWidth);
  slider->setOnChange([this](double value) { model_.setVolume(static_cast<int>(value)); });
  volume_ = static_cast<::win32::ui::Slider*>(volume->addChild(std::move(slider)));
  auto value = std::make_unique<::win32::ui::Label>("100%");
  value->setWrap(false);
  volumeValue_ = static_cast<::win32::ui::Label*>(volume->addChild(std::move(value)));
  row->addChild(std::move(volume));
  row_ = addChild(std::move(row));

  refresh();
  unsubscribe_ = model_.subscribe([this] { refresh(); });
}

RuntimePanelContent::~RuntimePanelContent() {
  if (unsubscribe_) unsubscribe_();
}

::win32::ui::Size RuntimePanelContent::measure(::win32::ui::Size /*available*/) { return row_->measure(::win32::ui::Size{}); }

void RuntimePanelContent::arrange(const ::win32::ui::Rect& bounds) {
  Widget::arrange(bounds);
  // 不换行：窗口放不下时按钮与音量仍排在一行，超出窗口的部分不显示
  const ::win32::ui::Size natural = row_->measure(::win32::ui::Size{});
  row_->arrange(::win32::ui::Rect{bounds.x, bounds.y, std::max(bounds.width, natural.width), natural.height});
}

void RuntimePanelContent::refresh() {
  const contracts::RuntimeView view = model_.view();
  power_->setLabel(view.powerToggleText);
  power_->setEnabled(view.controls.powerToggle);
  pause_->setLabel(view.pauseToggleText);
  pause_->setIcon(view.state == contracts::MachineState::Running ? ::win32::ui::IconId::PlayerPause : ::win32::ui::IconId::PlayerPlay);
  pause_->setEnabled(view.controls.pauseToggle);
  softReset_->setEnabled(view.controls.softReset);
  hardReset_->setEnabled(view.controls.hardReset);
  mute_->setIcon(view.muted ? ::win32::ui::IconId::VolumeOff : ::win32::ui::IconId::Volume);
  mute_->setToggled(view.muted);
  volume_->setValue(view.volume);
  volumeValue_->setText(std::to_string(view.volume) + "%");
}

}  // namespace ember::win32::ui
