/*
 * ------------------------------------------------------------------------
 * 名称：rom-version-content-test.cpp
 * 说明：“选择 ROM 版本”对话框内容的测试：每个版本一行、“手动添加文件”按钮在标题行右边、当前使用的版本按钮置灰、按钮调用模型、模型变化时更新、销毁后取消订阅、最小尺寸。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-05
 * 备注：用控件库的离屏根容器测试，模型是假的；点击用根容器的事件，缩放 1.0。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <map>
#include <memory>

#include "contracts/machines/machines-model.hpp"
#include "win32/ui/root.hpp"
#include "ui/machines/rom-version-content.hpp"

namespace ember::win32 {
namespace {

/** 假的机型模型：记下操作，版本清单由测试直接改。 */
class FakeRom final : public contracts::RomModel {
 public:
  contracts::RomChoiceView choices;
  std::vector<std::string> calls;
  std::map<int, std::function<void()>> handlers;

  [[nodiscard]] contracts::RomView view() const override { return {}; }
  [[nodiscard]] contracts::RomChoiceView choiceView() const override { return choices; }
  void choose(const std::string& machine) override { calls.push_back("choose " + machine); }
  void pickVersion(const std::string& fileName) override { calls.push_back("pickVersion " + fileName); }
  void pickFile() override { calls.push_back("pickFile"); }
  void chooseDirectory() override {}
  void download() override {}
  void remove(const std::string&) override {}
  void openDirectory() override {}
  [[nodiscard]] std::function<void()> subscribe(std::function<void()> handler) override {
    const int id = static_cast<int>(handlers.size()) + 1;
    handlers[id] = std::move(handler);
    return [this, id] { handlers.erase(id); };
  }
  void notify() {
    const auto copy = handlers;
    for (const auto& [id, handler] : copy) handler();
  }
};

struct Scene {
  // 模型要比根容器活得久：控件销毁时还要取消订阅
  FakeRom rom;
  ::win32::ui::Root root{::win32::ui::ThemeName::Dark, 1.0};
  ui::RomVersionContent* content{nullptr};

  Scene() {
    rom.choices.machine = "yuxing98";
    rom.choices.name = "裕兴";
    rom.choices.choices = {{"yx-v8.0-c.rom", "V8.0-C", "yx-v8.0-c.rom（1024 KB）", false}, {"yx-v9.0-98.rom", "V9.0-98", "yx-v9.0-98.rom（1024 KB）", true}, {"mine.rom", "mine.rom", "1024 KB", false}};
  }

  void open() {
    auto created = std::make_unique<ui::RomVersionContent>(rom);
    content = created.get();
    root.setContent(std::move(created));
    root.layout({480, 360});
  }

  void click(const ::win32::ui::Widget& widget) {
    const auto& box = widget.bounds();
    const ::win32::ui::Point at{box.x + box.width / 2, box.y + box.height / 2};
    root.mouseDown(at, ::win32::ui::MouseButton::Left, 0, 0);
    root.mouseUp(at, ::win32::ui::MouseButton::Left, 0);
  }
};

TEST(RomVersionContent, ShowsOneRowPerVersionAndTheManualButtonInTheTitleRow) {
  Scene s;
  s.open();
  ASSERT_EQ(s.content->choices().size(), 3U);
  EXPECT_EQ(s.content->choices()[0].fileName, "yx-v8.0-c.rom");
  ASSERT_NE(s.content->fileButton(), nullptr);
  // “手动添加文件”在标题行里，在第一个版本的上面、靠右，不单独占一行
  EXPECT_LT(s.content->fileButton()->bounds().bottom(), s.content->choices()[0].pick->bounds().y);
  EXPECT_GT(s.content->fileButton()->bounds().x, s.content->bounds().width / 2);
}

TEST(RomVersionContent, TheCurrentVersionButtonIsDisabledAndTheOthersAreEnabled) {
  Scene s;
  s.open();
  EXPECT_TRUE(s.content->choices()[0].pick->enabled());
  EXPECT_FALSE(s.content->choices()[1].pick->enabled());
  EXPECT_TRUE(s.content->choices()[2].pick->enabled());
  EXPECT_TRUE(s.content->fileButton()->enabled());
}

TEST(RomVersionContent, ButtonsCallTheModel) {
  Scene s;
  s.open();
  s.click(*s.content->choices()[0].pick);
  s.click(*s.content->choices()[2].pick);
  s.click(*s.content->fileButton());
  EXPECT_EQ(s.rom.calls, (std::vector<std::string>{"pickVersion yx-v8.0-c.rom", "pickVersion mine.rom", "pickFile"}));
}

TEST(RomVersionContent, RowsFollowTheModel) {
  Scene s;
  s.open();
  s.rom.choices.choices = {{"only.rom", "only.rom", "512 KB", true}};
  s.rom.notify();
  ASSERT_EQ(s.content->choices().size(), 1U);
  EXPECT_FALSE(s.content->choices()[0].pick->enabled());
  EXPECT_NE(s.content->fileButton(), nullptr);
}

TEST(RomVersionContent, DestroyingUnsubscribesFromTheModel) {
  Scene s;
  s.open();
  EXPECT_EQ(s.rom.handlers.size(), 1U);
  s.root.setContent(nullptr);
  EXPECT_TRUE(s.rom.handlers.empty());
}

TEST(RomVersionContent, MinimumSizeFitsAllRowsWithoutScrolling) {
  Scene s;
  s.open();
  const ::win32::ui::Size minimum = s.content->minimumSize();
  EXPECT_GE(minimum.width, 380);
  EXPECT_GT(minimum.height, 0);
  s.root.layout({minimum.width, minimum.height});
  // 最后一个版本的按钮完整落在内容区里
  EXPECT_LE(s.content->choices()[2].pick->bounds().bottom(), minimum.height);
}

}  // namespace
}  // namespace ember::win32
