/*
 * ------------------------------------------------------------------------
 * 名称：runtime-panel-content-test.cpp
 * 说明：运行面板内容的测试：录像按钮操作与状态刷新、帧数下拉的点击展开、三行首个按钮左缘对齐。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-25
 * 备注：使用离屏控件树与合成鼠标事件，不操作真实窗口。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <memory>
#include <utility>

#include "ui/runtime/runtime-panel-content.hpp"
#include "win32/ui/root.hpp"

namespace ember::win32 {
namespace {

/** 记录面板操作的运行模型。 */
class PanelModel final : public contracts::RuntimeModel {
 public:
  contracts::RuntimeView view() const override { return current; }
  void togglePower() override {}
  void togglePause() override {}
  void softReset() override {}
  void hardReset() override {}
  void setVolume(int) override {}
  void toggleMute() override {}
  void toggleMovieRecording() override {
    ++recordCalls;
    current.movie.mode = "idle";
    current.movie.stored = true;
    notify();
  }
  void toggleMoviePlayback() override {}
  void saveMovie() override {}
  void loadMovie() override {}
  void rewind() override {}
  void stepForward() override {}
  void setStepFrames(int frames) override { current.stepFrames = frames; }
  void setScreenFocus(std::function<void()>) override {}
  void releaseMouse() override {}
  void setMouseRelease(std::function<void()>) override {}
  std::function<void()> subscribe(std::function<void()> handler) override {
    listener = std::move(handler);
    return [this] { listener = {}; };
  }

  void notify() {
    if (listener) listener();
  }

  contracts::RuntimeView current;
  int recordCalls{0};

 private:
  std::function<void()> listener;
};

struct Fixture {
  PanelModel model;
  ::win32::ui::Root root{::win32::ui::ThemeName::Dark, 1.0};
  ui::RuntimePanelContent* panel{nullptr};

  Fixture() {
    model.current.state = contracts::MachineState::Paused;
    model.current.movie.mode = "recording";
    model.current.controls.movieRecord = true;
    model.current.controls.moviePlay = true;
    model.current.controls.step = true;
    auto content = std::make_unique<ui::RuntimePanelContent>(model);
    panel = content.get();
    root.setContent(std::move(content));
    root.layout(::win32::ui::Size{900, 260});
  }

  /** 在控件中心完成一次左键点击。 */
  void click(::win32::ui::Widget& widget) {
    const auto bounds = widget.bounds();
    const ::win32::ui::Point center{bounds.x + bounds.width / 2, bounds.y + bounds.height / 2};
    root.mouseDown(center, ::win32::ui::MouseButton::Left, 0);
    root.mouseUp(center, ::win32::ui::MouseButton::Left, 0);
  }
};

TEST(RuntimePanelContent, FrameCountSelectOpensWhenTheMachineIsPaused) {
  Fixture f;
  ASSERT_TRUE(f.panel->stepCount().enabled());
  ASSERT_GT(f.panel->stepCount().bounds().width, 0);
  f.click(f.panel->stepCount());
  EXPECT_TRUE(f.panel->stepCount().open());
}

TEST(RuntimePanelContent, FrameCountSelectIsDisabledWhenFrameStepIsUnavailable) {
  Fixture f;
  f.model.current.controls.step = false;
  f.model.notify();
  EXPECT_FALSE(f.panel->stepButton().enabled());
  EXPECT_FALSE(f.panel->stepCount().enabled());
}

TEST(RuntimePanelContent, StoppingARecordingEnablesPlaybackAfterTheModelRefreshes) {
  Fixture f;
  f.click(f.panel->recordButton());
  EXPECT_EQ(f.model.recordCalls, 1);
  EXPECT_EQ(f.model.current.movie.mode, "idle");
  EXPECT_TRUE(f.panel->playButton().enabled());
}

TEST(RuntimePanelContent, FirstButtonsOfAllRowsShareTheSameLeftEdge) {
  Fixture f;
  EXPECT_DOUBLE_EQ(f.panel->recordButton().bounds().x, f.panel->powerButton().bounds().x);
  EXPECT_DOUBLE_EQ(f.panel->rewindButton().bounds().x, f.panel->powerButton().bounds().x);
}

}  // namespace
}  // namespace ember::win32
