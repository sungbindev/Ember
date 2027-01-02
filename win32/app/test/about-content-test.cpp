/*
 * ------------------------------------------------------------------------
 * 名称：about-content-test.cpp
 * 说明：“关于 Ember”对话框内容的测试：版本一行在读取中、读取失败与读到时的文字，模型变化后跟着更新，点项目地址链接调用模型，点问题反馈一行的邮箱复制地址并通知模型，两个网址链接在最小宽度下不折行，ROM 贡献者小节在第三方依赖表格上方，没有标志时照常显示，销毁后取消订阅。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-25
 * 备注：用控件库的离屏根容器测试，模型是假的。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <map>
#include <memory>
#include <optional>
#include <string>

#include "contracts/system/about-model.hpp"
#include "win32/ui/root.hpp"
#include "ui/system/about-content.hpp"

namespace ember::win32 {
namespace {

/** 假的关于模型：记下操作，内容由测试直接改。 */
class FakeAbout final : public contracts::AboutModel {
 public:
  contracts::AboutView current;
  int projectOpens{0};
  int homepageOpens{0};
  std::string copiedEmail;
  std::map<int, std::function<void()>> handlers;

  [[nodiscard]] contracts::AboutView view() const override { return current; }
  void openHomepage() override { ++homepageOpens; }
  void openProject() override { ++projectOpens; }
  void emailCopied(const std::string& address) override { copiedEmail = address; }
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
  FakeAbout model;
  ::win32::ui::Root root{::win32::ui::ThemeName::Dark, 1.0};
  ui::AboutContent* content{nullptr};

  explicit Scene(bool withLogo = true) {
    model.current.appName = "Ember";
    model.current.appDescription = "学习机仿真模拟器";
    model.current.buildTime = "2026-11-21 10:00:00";
    model.current.author = "sungbin";
    model.current.email = "sungbin@3578.cn";
    model.current.homepageUrl = "https://fcdev.cn";
    model.current.projectUrl = "https://github.com/sungbindev/Ember";
    model.current.license = "GPL-3.0";
    model.current.notices = {{"Zlib", "1.0", "A、B", "MIT", "https://z", "压缩"}, {"Tabler Icons", "3.0", "Paweł", "MIT", "https://t", "图标"}};
    auto created = std::make_unique<ui::AboutContent>(model, withLogo ? std::make_unique<::win32::ui::Widget>() : nullptr);
    content = created.get();
    root.setContent(std::move(created));
    root.layout({520, 560});
  }

  void click(const ::win32::ui::Widget& widget) {
    const auto& box = widget.bounds();
    const ::win32::ui::Point at{box.x + box.width / 2, box.y + box.height / 2};
    root.mouseDown(at, ::win32::ui::MouseButton::Left, 0, 0);
    root.mouseUp(at, ::win32::ui::MouseButton::Left, 0);
  }
};

TEST(AboutContent, VersionsShowLoadingFailedAndReadStates) {
  Scene s;
  EXPECT_EQ(s.content->versionsText(), "版本 正在读取…　核心版本 正在读取…");
  s.model.current.versionLoad = contracts::AboutVersionLoad::Failed;
  s.model.notify();
  EXPECT_EQ(s.content->versionsText(), "版本 读取失败　核心版本 读取失败");
  s.model.current.versionLoad = contracts::AboutVersionLoad::Ready;
  s.model.current.appVersion = "0.3.0";
  s.model.current.coreVersion = "0.3.1";
  s.model.notify();
  EXPECT_EQ(s.content->versionsText(), "版本 0.3.0　核心版本 0.3.1");
}

TEST(AboutContent, BuildTimeSitsUnderTheVersionsAtTheTopRight) {
  Scene s;
  EXPECT_EQ(s.content->buildTimeText(), "编译时间 2026-11-21 10:00:00");
}

TEST(AboutContent, ShowsTheAppDescriptionRightUnderTheAppName) {
  Scene s;
  EXPECT_EQ(s.content->descriptionText(), "学习机仿真模拟器");
  const auto& box = s.content->descriptionBounds();
  const auto& header = s.content->headerBounds();
  // 描述在头部里、不在头部下面单独一行，并且不贴着标志的左边（和应用名左对齐）
  EXPECT_GE(box.y, header.y);
  EXPECT_LE(box.bottom(), header.bottom());
  EXPECT_GT(box.x, header.x + 48);
}

TEST(AboutContent, ProjectLinkOpensTheProjectThroughTheModel) {
  Scene s;
  s.click(s.content->projectLink());
  EXPECT_EQ(s.model.projectOpens, 1);
}

TEST(AboutContent, EmailLinkCopiesTheAddressAndSitsBetweenTheHomepageAndTheProject) {
  Scene s;
  std::string clipboard;
  s.root.setClipboardHandlers([&clipboard] { return std::optional<std::string>(clipboard); }, [&clipboard](std::string_view text) { clipboard = std::string(text); });
  EXPECT_GT(s.content->emailLink().bounds().y, s.content->homepageLink().bounds().y);
  EXPECT_LT(s.content->emailLink().bounds().y, s.content->projectLink().bounds().y);
  s.click(s.content->emailLink());
  EXPECT_EQ(clipboard, "sungbin@3578.cn");
  EXPECT_EQ(s.model.copiedEmail, "sungbin@3578.cn");
  EXPECT_EQ(s.model.homepageOpens, 0);
  EXPECT_EQ(s.model.projectOpens, 0);
}

TEST(AboutContent, HomepageLinkOpensTheHomepageAndSitsAboveTheProjectLink) {
  Scene s;
  EXPECT_LT(s.content->homepageLink().bounds().y, s.content->projectLink().bounds().y);
  s.click(s.content->homepageLink());
  EXPECT_EQ(s.model.homepageOpens, 1);
  EXPECT_EQ(s.model.projectOpens, 0);
}

TEST(AboutContent, ProjectLinkIsAsWideAsItsTextAndNothingIsFocusedAtFirst) {
  Scene s;
  const auto& link = s.content->projectLink();
  // 链接的焦点框与点击区域贴着文字，不拉到一行的右边
  EXPECT_LT(link.bounds().right(), 500.0);
  EXPECT_FALSE(link.focused());
  EXPECT_EQ(s.root.focusedWidget(), nullptr);
}

TEST(AboutContent, WorksWithoutALogoAndUnsubscribesWhenDestroyed) {
  Scene s(false);
  EXPECT_EQ(s.model.handlers.size(), 1U);
  EXPECT_GT(s.content->table().bounds().height, 0);
  s.root.setContent(std::make_unique<::win32::ui::Widget>());
  EXPECT_TRUE(s.model.handlers.empty());
}

TEST(AboutContent, MinimumSizeFitsTheHeaderAndTheFactsAndKeepsSomeTableRowsVisible) {
  Scene s;
  const ::win32::ui::Size minimum = s.content->minimumSize();
  EXPECT_GT(minimum.width, 200);
  EXPECT_GT(minimum.height, 110);
  s.root.layout({minimum.width, minimum.height});
  EXPECT_LE(s.content->projectLink().bounds().right(), minimum.width);
}

TEST(AboutContent, LinksStayOnOneLineAtTheMinimumWidth) {
  Scene s;
  const double lineHeight = s.content->homepageLink().bounds().height;
  EXPECT_GT(lineHeight, 0);
  s.root.layout({s.content->minimumSize().width, 560});
  EXPECT_DOUBLE_EQ(s.content->homepageLink().bounds().height, lineHeight);
  EXPECT_DOUBLE_EQ(s.content->projectLink().bounds().height, lineHeight);
}

TEST(AboutContent, RomContributorsSectionSitsAboveTheThirdPartyTable) {
  Scene s;
  const std::string thanks = s.content->romThanksText();
  for (const std::string name : {"钳工", "轻舞飘扬", "惊风", "流沙", "Peter"}) {
    EXPECT_NE(thanks.find(name), std::string::npos) << name;
  }
  EXPECT_GT(s.content->romHeadingBounds().y, s.content->projectLink().bounds().y);
  EXPECT_LT(s.content->romHeadingBounds().bottom(), s.content->table().bounds().y);
}

}  // namespace
}  // namespace ember::win32
