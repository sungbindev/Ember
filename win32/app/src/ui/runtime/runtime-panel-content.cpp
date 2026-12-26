/*
 * ------------------------------------------------------------------------
 * 名称：runtime-panel-content.cpp
 * 说明：运行面板内容的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-25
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
using ::ember::i18n::trf;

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

/** 在行首放一个带图标的标题。 */
void addRowTitle(::win32::ui::Widget& parent, const char* text, ::win32::ui::IconId icon) {
  auto title = std::make_unique<::win32::ui::Label>(text);
  title->setIcon(icon);
  title->setMuted(true);
  title->setWrap(false);
  title->setFontWeight(600);
  parent.addChild(std::move(title));
}

}  // namespace

RuntimePanelContent::RuntimePanelContent(contracts::RuntimeModel& model) : model_(model) {
  /* 三行都是 Row（行标题 + Actions 操作组）：标题到首个按钮是行间距，按钮之间是操作间距，
     三行首个按钮的左缘对齐。 */
  auto row = std::make_unique<::win32::ui::Row>();
  auto actions = std::make_unique<::win32::ui::Actions>();
  power_ = addButton(*actions, tr("开机"), ::win32::ui::IconId::Power, [this] { model_.togglePower(); });
  power_->setVariant(::win32::ui::ButtonVariant::Primary);
  pause_ = addButton(*actions, tr("暂停"), ::win32::ui::IconId::PlayerPause, [this] { model_.togglePause(); });
  softReset_ = addButton(*actions, tr("软复位"), ::win32::ui::IconId::Rotate, [this] { model_.softReset(); });
  hardReset_ = addButton(*actions, tr("硬复位"), ::win32::ui::IconId::Refresh, [this] { model_.hardReset(); });
  addRowTitle(*row, tr("机器"), ::win32::ui::IconId::Cpu);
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

  auto content = std::make_unique<::win32::ui::Stack>();
  content->addChild(std::move(row));
  auto movieRow = std::make_unique<::win32::ui::Row>();
  auto movieActions = std::make_unique<::win32::ui::Actions>();
  addRowTitle(*movieRow, tr("录像"), ::win32::ui::IconId::Video);
  record_ = addButton(*movieActions, tr("录制"), ::win32::ui::IconId::PlayerRecord, [this] { model_.toggleMovieRecording(); });
  play_ = addButton(*movieActions, tr("回放"), ::win32::ui::IconId::PlayerPlay, [this] { model_.toggleMoviePlayback(); });
  saveMovie_ = addButton(*movieActions, tr("保存录像"), ::win32::ui::IconId::FileExport, [this] { model_.saveMovie(); });
  openMovie_ = addButton(*movieActions, tr("打开录像"), ::win32::ui::IconId::FolderOpen, [this] { model_.loadMovie(); });
  auto movieStatus = std::make_unique<::win32::ui::Label>();
  movieStatus->setWrap(false);
  movieStatus_ = static_cast<::win32::ui::Label*>(movieActions->addChild(std::move(movieStatus)));
  movieRow->addChild(std::move(movieActions));
  content->addChild(std::move(movieRow));

  auto playbackRow = std::make_unique<::win32::ui::Row>();
  auto playbackActions = std::make_unique<::win32::ui::Actions>();
  addRowTitle(*playbackRow, tr("时间"), ::win32::ui::IconId::Clock);
  rewind_ = addButton(*playbackActions, tr("后退 3 秒"), ::win32::ui::IconId::ArrowBackUp, [this] { model_.rewind(); });
  auto stepCount = std::make_unique<::win32::ui::Select>();
  stepCount->setAllowEmpty(false);
  stepCount->setOptions({{"1", trf("{count} 帧", {{"count", 1}})}, {"2", trf("{count} 帧", {{"count", 2}})},
                         {"5", trf("{count} 帧", {{"count", 5}})}, {"10", trf("{count} 帧", {{"count", 10}})}});
  stepCount->setValue("1");
  stepCount->setOnChange([this](const std::string& value) { model_.setStepFrames(std::stoi(value)); });
  stepCount_ = static_cast<::win32::ui::Select*>(playbackActions->addChild(std::move(stepCount)));
  step_ = addButton(*playbackActions, tr("逐帧运行"), ::win32::ui::IconId::PlayerPlay, [this] { model_.stepForward(); });
  playbackRow->addChild(std::move(playbackActions));
  content->addChild(std::move(playbackRow));
  root_ = addChild(std::move(content));

  refresh();
  unsubscribe_ = model_.subscribe([this] { refresh(); });
}

RuntimePanelContent::~RuntimePanelContent() {
  if (unsubscribe_) unsubscribe_();
}

::win32::ui::Size RuntimePanelContent::measure(::win32::ui::Size /*available*/) { return root_->measure(::win32::ui::Size{}); }

void RuntimePanelContent::arrange(const ::win32::ui::Rect& bounds) {
  Widget::arrange(bounds);
  // 不换行：窗口放不下时按钮与音量仍排在一行，超出窗口的部分不显示
  const ::win32::ui::Size natural = root_->measure(::win32::ui::Size{});
  root_->arrange(::win32::ui::Rect{bounds.x, bounds.y, std::max(bounds.width, natural.width), natural.height});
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
  record_->setLabel(view.movie.mode == "recording" ? tr("停止录制") : tr("录制"));
  record_->setIcon(view.movie.mode == "recording" ? ::win32::ui::IconId::PlayerStop : ::win32::ui::IconId::PlayerRecord);
  record_->setEnabled(view.controls.movieRecord);
  play_->setLabel(view.movie.mode == "playing" ? tr("停止回放") : tr("回放"));
  play_->setIcon(view.movie.mode == "playing" ? ::win32::ui::IconId::PlayerStop : ::win32::ui::IconId::PlayerPlay);
  play_->setEnabled(view.controls.moviePlay);
  saveMovie_->setEnabled(view.controls.movieSave);
  openMovie_->setEnabled(view.controls.movieOpen);
  rewind_->setEnabled(view.controls.rewind);
  stepCount_->setValue(std::to_string(view.stepFrames));
  stepCount_->setEnabled(view.controls.step);
  step_->setEnabled(view.controls.step);
  if (view.movie.mode == "recording") {
    movieStatus_->setText(trf("录制中：{frames} 帧，{events} 条输入", {{"frames", view.movie.frame}, {"events", view.movie.events}}));
  } else if (view.movie.mode == "playing") {
    movieStatus_->setText(trf("回放中：{frame} / {frames} 帧", {{"frame", view.movie.frame}, {"frames", view.movie.frames}}));
  } else if (view.movie.stored) {
    movieStatus_->setText(trf("已有录像：{frames} 帧，{events} 条输入", {{"frames", view.movie.frames}, {"events", view.movie.events}}));
  } else {
    movieStatus_->setText(tr("还没有录像"));
  }
}

}  // namespace ember::win32::ui
