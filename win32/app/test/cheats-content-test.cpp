/*
 * ------------------------------------------------------------------------
 * 名称：cheats-content-test.cpp
 * 说明：“金手指”对话框内容的测试：总开关、工具栏按钮的可用状态、
 *       金手指表格各行与启用勾选、每行右边的“编辑”“删除”、
 *       没有主机与没有金手指与没有通电时的提示、
 *       搜索页签（开始搜索与筛选交出输入、条件随搜索状态变化、
 *       结果表格与“添加金手指”）、销毁后取消订阅。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-10
 * 备注：用控件库的离屏根容器测试，模型是假的；
 *       模型变化后表格延后到零毫秒定时器里重建，测试里触发全部待处理的定时器。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <memory>

#include "win32/ui/root.hpp"
#include "support/fake-cheats-model.hpp"
#include "ui/cheats/cheats-content.hpp"

namespace ember::win32 {
namespace {

using test::cheatRow;
using test::FakeCheats;

struct Scene {
  // 模型要比根容器活得久：控件销毁时还要取消订阅
  FakeCheats model;
  ::win32::ui::Root root{::win32::ui::ThemeName::Dark, 1.0};
  ui::CheatsContent* content{nullptr};

  Scene() {
    model.current.load = contracts::CheatsLoad::Ready;
    model.current.available = true;
    model.current.powered = true;
    model.current.enabled = true;
    model.current.limit = 8;
    model.current.rows = {cheatRow(1, "生命", false, true), cheatRow(2, "无敌", true, false)};
    auto created = std::make_unique<ui::CheatsContent>(model);
    content = created.get();
    root.setContent(std::move(created));
    root.layout({680, 640});
  }

  void flush() {
    for (const unsigned timer : root.pendingTimers()) root.fireTimer(timer);
    root.layout({680, 640});
  }

  void notifyAndFlush() {
    model.notify();
    flush();
  }

  void click(const ::win32::ui::Widget& widget) {
    const auto& box = widget.bounds();
    const ::win32::ui::Point at{box.x + box.width / 2, box.y + box.height / 2};
    root.mouseDown(at, ::win32::ui::MouseButton::Left, 0, 0);
    root.mouseUp(at, ::win32::ui::MouseButton::Left, 0);
  }

  void type(::win32::ui::Widget& input, const std::u32string& text) {
    click(input);
    for (const char32_t c : text) root.character(c);
  }

  void openSearch() {
    content->tabs().select("search");
    root.layout({680, 640});
  }
};

TEST(CheatsContent, ShowsTheMasterSwitchTheToolbarAndOneRowPerCheat) {
  Scene s;
  EXPECT_TRUE(s.content->master().checked());
  ASSERT_NE(s.content->table(), nullptr);
  EXPECT_EQ(s.content->rowIds(), (std::vector<int>{1, 2}));
  ASSERT_EQ(s.content->rowChecks().size(), 2U);
  EXPECT_TRUE(s.content->rowChecks()[0]->checked());
  EXPECT_FALSE(s.content->rowChecks()[1]->checked());
  EXPECT_EQ(s.content->rowEditButtons().size(), 2U);
  EXPECT_EQ(s.content->rowRemoveButtons().size(), 2U);
  EXPECT_TRUE(s.content->add().enabled());
  EXPECT_TRUE(s.content->importButton().enabled());
  EXPECT_TRUE(s.content->exportButton().enabled());
  EXPECT_TRUE(s.content->clear().enabled());
  EXPECT_TRUE(s.content->noticeText().empty());
  EXPECT_EQ(s.content->tabs().selectedId(), "list");
}

TEST(CheatsContent, MasterSwitchRowChecksAndToolbarButtonsCallTheModel) {
  Scene s;
  s.click(s.content->master());
  s.click(*s.content->rowChecks()[0]);
  s.click(s.content->add());
  s.click(s.content->importButton());
  s.click(s.content->exportButton());
  s.click(s.content->clear());
  EXPECT_EQ(s.model.calls, (std::vector<std::string>{"master off", "enable 1 off", "add", "import", "export", "clear"}));
}

TEST(CheatsContent, EveryRowHasItsOwnEditAndRemoveButtons) {
  Scene s;
  s.click(*s.content->rowEditButtons()[1]);
  s.click(*s.content->rowRemoveButtons()[0]);
  EXPECT_EQ(s.model.calls, (std::vector<std::string>{"edit 2", "remove 1"}));
}

TEST(CheatsContent, MasterSwitchFollowsTheModelWithoutCallingBack) {
  Scene s;
  s.model.current.enabled = false;
  s.notifyAndFlush();
  EXPECT_FALSE(s.content->master().checked());
  EXPECT_TRUE(s.model.calls.empty());
}

TEST(CheatsContent, NoticesExplainWhyThereIsNothingToAddOrShow) {
  Scene s;
  s.model.current.rows.clear();
  s.notifyAndFlush();
  EXPECT_EQ(s.content->table(), nullptr);
  EXPECT_NE(s.content->noticeText().find("还没有金手指"), std::string::npos);
  EXPECT_FALSE(s.content->exportButton().enabled());
  EXPECT_FALSE(s.content->clear().enabled());

  s.model.current.powered = false;
  s.notifyAndFlush();
  EXPECT_NE(s.content->noticeText().find("没有通电"), std::string::npos);
  EXPECT_FALSE(s.content->add().enabled());
  EXPECT_TRUE(s.content->importButton().enabled());

  s.model.current.available = false;
  s.notifyAndFlush();
  EXPECT_NE(s.content->noticeText().find("还没有开机"), std::string::npos);
  EXPECT_FALSE(s.content->importButton().enabled());

  s.model.current.load = contracts::CheatsLoad::Loading;
  s.notifyAndFlush();
  EXPECT_EQ(s.content->noticeText(), "正在读取…");
  s.model.current.load = contracts::CheatsLoad::Failed;
  s.model.current.message = "读取失败了";
  s.notifyAndFlush();
  EXPECT_EQ(s.content->noticeText(), "读取失败了");
  EXPECT_FALSE(s.content->add().enabled());
}

TEST(CheatsContent, AddIsDisabledWhenTheLimitIsReached) {
  Scene s;
  s.model.current.limit = 2;
  s.notifyAndFlush();
  EXPECT_FALSE(s.content->add().enabled());
}

TEST(CheatsContent, SearchTabHandsTheInputToTheModelAndKeepsStartAndFilterApart) {
  Scene s;
  s.openSearch();
  EXPECT_EQ(s.content->searchCompare().value(), "equal");
  EXPECT_TRUE(s.content->searchStart().enabled());
  EXPECT_FALSE(s.content->searchFilter().enabled());
  EXPECT_FALSE(s.content->searchClear().enabled());
  s.type(s.content->searchValue(), U"3");
  s.click(s.content->searchStart());
  EXPECT_EQ(s.model.calls, (std::vector<std::string>{"searchStart"}));
  EXPECT_EQ(s.model.lastSearch.compare, "equal");
  EXPECT_EQ(s.model.lastSearch.value, "3");
  EXPECT_EQ(s.model.lastSearch.width, 1);
  EXPECT_FALSE(s.model.lastSearch.isSigned);

  s.model.current.search.started = true;
  s.model.current.search.width = 1;
  s.model.current.search.count = 2;
  s.model.current.search.matches = {{117, "$0075", "3", "3"}, {118, "$0076", "3", "4"}};
  s.notifyAndFlush();
  EXPECT_EQ(s.content->searchCompare().value(), "changed");
  EXPECT_FALSE(s.content->searchWidth().enabled());
  EXPECT_FALSE(s.content->searchSigned().enabled());
  EXPECT_TRUE(s.content->searchFilter().enabled());
  EXPECT_TRUE(s.content->searchClear().enabled());
  EXPECT_NE(s.content->searchStatusText().find("还剩 2 个地址"), std::string::npos);
  s.model.calls.clear();
  s.click(s.content->searchFilter());
  s.click(s.content->searchClear());
  EXPECT_EQ(s.model.calls, (std::vector<std::string>{"searchFilter", "searchClose"}));
  EXPECT_EQ(s.model.lastSearch.compare, "changed");
}

TEST(CheatsContent, MatchRowsAddACheatAndStayOnTheSearchTab) {
  Scene s;
  s.openSearch();
  s.model.current.search.started = true;
  s.model.current.search.width = 2;
  s.model.current.search.count = 2;
  s.model.current.search.matches = {{117, "$0075", "3", "3"}, {118, "$0076", "3", "4"}};
  s.notifyAndFlush();
  ASSERT_NE(s.content->matchTable(), nullptr);
  ASSERT_EQ(s.content->matchButtons().size(), 2U);
  s.click(*s.content->matchButtons()[1]);
  EXPECT_EQ(s.model.calls, (std::vector<std::string>{"addFromMatch 118 2"}));
  EXPECT_EQ(s.content->tabs().selectedId(), "search");
}

TEST(CheatsContent, SearchStatusSaysHowManyAreListedWhenThereAreMore) {
  Scene s;
  s.model.current.search.started = true;
  s.model.current.search.count = 500;
  s.model.current.search.matches = {{117, "$0075", "3", "3"}};
  s.notifyAndFlush();
  EXPECT_NE(s.content->searchStatusText().find("只列出前 1 个"), std::string::npos);
}

TEST(CheatsContent, SearchIsDisabledWithoutAPoweredMachine) {
  Scene s;
  s.model.current.powered = false;
  s.notifyAndFlush();
  EXPECT_FALSE(s.content->searchStart().enabled());
  EXPECT_FALSE(s.content->searchFilter().enabled());
}

TEST(CheatsContent, UnsubscribesWhenDestroyed) {
  FakeCheats model;
  model.current.load = contracts::CheatsLoad::Ready;
  {
    ::win32::ui::Root root{::win32::ui::ThemeName::Dark, 1.0};
    root.setContent(std::make_unique<ui::CheatsContent>(model));
    EXPECT_EQ(model.handlers.size(), 1U);
  }
  EXPECT_TRUE(model.handlers.empty());
}

}  // namespace
}  // namespace ember::win32
