/*
 * ------------------------------------------------------------------------
 * 名称：filemanager-logic-test.cpp
 * 说明：媒体库控制器的测试：Windows 里拖进来的文件与文件夹复制进目录时登记拖入的路径、请求外壳的 copyInDropped、完成后重新读取目标文件夹，
 *       失败的项用通知说明；没有读出目录或路径无法读取时不发请求；选中卡带时经外壳的 filemanager.cartridgeInfo 读文件头属性填进右边的属性清单（游戏包加 mapper 插件），解析失败时给出原因。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-08
 * 备注：核心、请求中转与外壳接口都用替身，请求同步回复。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <algorithm>
#include <functional>
#include <string>

#include "logic/filemanager/filemanager-controller.hpp"
#include "support/fakes.hpp"

namespace {

using namespace ember::win32;
using nlohmann::json;

struct Fixture {
  test::FakeCoreGateway core;
  test::FakeBroker broker{core};
  test::FakeDroppedFiles dropped;
  test::FakeConfirmation confirmation;
  test::FakeShellApi shell;
  logic::FileManagerController controller{broker, core, dropped, confirmation};
  std::function<void()> detach;

  Fixture(bool withRoot = true, const nlohmann::json& nodes = nlohmann::json::array()) {
    core.replies["filemanager.tree"] = [withRoot, nodes](const json&) {
      return contracts::CoreReply::success({{"root", withRoot ? json("D:/disks") : json(nullptr)}, {"available", withRoot}, {"nodes", nodes}});
    };
    detach = controller.attach(shell);
    core.calls.clear();
  }

  ~Fixture() {
    if (detach) detach();
  }

  /** 最近一次叫这个名字的请求；没有时为空。 */
  const test::FakeCoreGateway::Call* lastCall(const std::string& name) const {
    const auto found = std::find_if(core.calls.rbegin(), core.calls.rend(), [&name](const test::FakeCoreGateway::Call& call) { return call.name == name; });
    return found == core.calls.rend() ? nullptr : &*found;
  }
};

TEST(FileManagerController, CopyInPathsRegistersTheDroppedPathsAndRereadsTheTargetFolder) {
  Fixture f;
  f.core.replies["filemanager.copyInDropped"] = [](const json&) {
    return contracts::CoreReply::success({{"outcomes", json::array({{{"name", "a.nes"}, {"ok", true}, {"message", ""}}, {{"name", "dir"}, {"ok", true}, {"message", ""}}})}});
  };
  f.controller.copyInPaths({"C:\\in\\a.nes", "C:\\in\\dir"}, "sub");
  const auto* copied = f.lastCall("filemanager.copyInDropped");
  ASSERT_NE(copied, nullptr);
  EXPECT_EQ(copied->params, json({{"directory", "sub"}, {"droppedIds", {1, 2}}}));
  // 路径只在外壳的拖入文件服务里
  EXPECT_EQ(f.dropped.resolve(1), "C:\\in\\a.nes");
  const auto* reread = f.lastCall("filemanager.tree");
  ASSERT_NE(reread, nullptr);
  EXPECT_EQ(reread->params, json({{"directory", "sub"}}));
  EXPECT_TRUE(f.shell.notices.empty());
}

TEST(FileManagerController, CopyInFailuresAreExplainedPerItemAndTheRestAreMerged) {
  Fixture f;
  f.core.replies["filemanager.copyInDropped"] = [](const json&) {
    json outcomes = json::array();
    for (int i = 0; i < 5; ++i) outcomes.push_back({{"name", "f" + std::to_string(i)}, {"ok", false}, {"message", "磁盘已满"}});
    outcomes.push_back({{"name", "good"}, {"ok", true}, {"message", ""}});
    return contracts::CoreReply::success({{"outcomes", outcomes}});
  };
  f.controller.copyInPaths({"C:\\in\\f0", "C:\\in\\f1", "C:\\in\\f2", "C:\\in\\f3", "C:\\in\\f4", "C:\\in\\good"}, "");
  ASSERT_EQ(f.shell.notices.size(), 4u);
  EXPECT_EQ(f.shell.notices[0].first, "f0：磁盘已满");
  EXPECT_EQ(f.shell.notices[0].second, contracts::NotificationLevel::Error);
  EXPECT_EQ(f.shell.notices[3].first, "另有 2 个文件复制失败");
}

TEST(FileManagerController, CopyInDoesNothingWithoutADirectoryAndExplainsUnreadablePaths) {
  Fixture noRoot(false);
  noRoot.controller.copyInPaths({"C:\\in\\a.nes"}, "");
  EXPECT_EQ(noRoot.lastCall("filemanager.copyInDropped"), nullptr);
  EXPECT_TRUE(noRoot.dropped.paths.empty());

  Fixture f;
  f.controller.copyInPaths({"C:\\in\\unreadable.nes"}, "");
  EXPECT_EQ(f.lastCall("filemanager.copyInDropped"), nullptr);
  ASSERT_EQ(f.shell.notices.size(), 1u);
  EXPECT_EQ(f.shell.notices[0].first, "拖入的文件无法读取");
}

TEST(FileManagerController, CopyingItemsPutsTheirWindowsPathsOnTheSystemClipboard) {
  Fixture f;
  test::FakeFileClipboard system;
  f.controller.setFileClipboard(&system);
  f.controller.copyItems({"a.nes", "dir/b.dsk"});
  EXPECT_TRUE(system.present);
  EXPECT_FALSE(system.content.cut);
  EXPECT_EQ(system.content.paths, (std::vector<std::string>{"D:\\disks\\a.nes", "D:\\disks\\dir\\b.dsk"}));
  f.controller.cutItems({"a.nes"});
  EXPECT_TRUE(system.content.cut);
  EXPECT_EQ(system.content.paths, (std::vector<std::string>{"D:\\disks\\a.nes"}));
}

TEST(FileManagerController, FilesCopiedInOtherProgramsCanBePastedIntoTheDirectory) {
  Fixture f;
  test::FakeFileClipboard system;
  f.controller.setFileClipboard(&system);
  EXPECT_FALSE(f.controller.hasItemClipboard());
  EXPECT_FALSE(f.controller.hasClipboard());
  system.present = true;
  system.content = contracts::ClipboardFiles{{"C:\\in\\a.nes"}, false};
  EXPECT_TRUE(f.controller.hasItemClipboard());
  EXPECT_TRUE(f.controller.hasClipboard());
  f.controller.pasteItems("sub");
  const auto* copied = f.lastCall("filemanager.copyInDropped");
  ASSERT_NE(copied, nullptr);
  EXPECT_EQ(copied->params, json({{"directory", "sub"}, {"droppedIds", {1}}}));
  EXPECT_EQ(f.dropped.resolve(1), "C:\\in\\a.nes");
}

TEST(FileManagerController, ExternalCutFilesAreCopiedAndTheSourceStaysOnTheClipboard) {
  Fixture f;
  test::FakeFileClipboard system;
  f.controller.setFileClipboard(&system);
  system.present = true;
  system.content = contracts::ClipboardFiles{{"C:\\in\\a.nes"}, true};
  f.controller.pasteItems("");
  EXPECT_NE(f.lastCall("filemanager.copyInDropped"), nullptr);
  EXPECT_EQ(f.lastCall("filemanager.moveItems"), nullptr);
  EXPECT_EQ(system.clears, 0);
}

TEST(FileManagerController, PastingOwnCopiedItemsUsesTheInternalCopyAndOwnCutMovesAndClearsTheClipboard) {
  Fixture f;
  test::FakeFileClipboard system;
  f.controller.setFileClipboard(&system);
  f.core.replies["filemanager.copyItems"] = [](const json&) { return contracts::CoreReply::success(json::object()); };
  f.core.replies["filemanager.moveItems"] = [](const json&) { return contracts::CoreReply::success({{"paths", {"sub/a.nes"}}}); };
  f.controller.copyItems({"a.nes"});
  f.controller.pasteItems("sub");
  const auto* copied = f.lastCall("filemanager.copyItems");
  ASSERT_NE(copied, nullptr);
  EXPECT_EQ(copied->params, json({{"paths", {"a.nes"}}, {"target", "sub"}}));
  EXPECT_EQ(f.lastCall("filemanager.copyInDropped"), nullptr);
  EXPECT_TRUE(system.present);

  f.controller.cutItems({"a.nes"});
  f.controller.pasteItems("sub");
  const auto* moved = f.lastCall("filemanager.moveItems");
  ASSERT_NE(moved, nullptr);
  EXPECT_EQ(moved->params, json({{"paths", {"a.nes"}}, {"target", "sub"}}));
  EXPECT_FALSE(system.present);
  EXPECT_FALSE(f.controller.hasItemClipboard());
}

TEST(FileManagerController, ItemsOverwrittenOnTheSystemClipboardCanNoLongerBePasted) {
  Fixture f;
  test::FakeFileClipboard system;
  f.controller.setFileClipboard(&system);
  f.controller.copyItems({"a.nes"});
  EXPECT_TRUE(f.controller.hasItemClipboard());
  // 别的程序把剪贴板换成了文字
  system.present = false;
  EXPECT_FALSE(f.controller.hasItemClipboard());
  f.controller.pasteItems("");
  EXPECT_EQ(f.lastCall("filemanager.copyItems"), nullptr);
}

TEST(FileManagerController, ItemsStillWorkInternallyWhenTheSystemClipboardCannotBeWritten) {
  Fixture f;
  test::FakeFileClipboard system;
  system.failWrites = true;
  f.controller.setFileClipboard(&system);
  f.core.replies["filemanager.copyItems"] = [](const json&) { return contracts::CoreReply::success(json::object()); };
  f.controller.copyItems({"a.nes"});
  EXPECT_TRUE(f.controller.hasItemClipboard());
  f.controller.pasteItems("");
  EXPECT_NE(f.lastCall("filemanager.copyItems"), nullptr);
}

TEST(FileManagerController, SelectingACartridgeShowsItsHeaderPropertiesInsteadOfAFileRow) {
  const json node = {{"path", "game.nes"}, {"name", "game.nes"}, {"directory", false}, {"kind", "cartridge"}, {"size", 16400}};
  Fixture f(true, json::array({node}));
  f.core.replies["filemanager.cartridgeInfo"] = [](const json&) {
    const json header = {{"path", "D:\\disks\\game.nes"}, {"mapper", 0}, {"variant", 0}, {"prgSize", 16384}, {"chrSize", 0}, {"mirroring", "vertical"},
                         {"battery", false}, {"crc32Prg", "AABBCCDD"}, {"crc32All", "AABBCCDD"}, {"fileSize", 16400}, {"crc32File", "11223344"}};
    return contracts::CoreReply::success({{"header", header}, {"package", false}});
  };
  f.controller.selectImage("game.nes");
  const auto* call = f.lastCall("filemanager.cartridgeInfo");
  ASSERT_NE(call, nullptr);
  EXPECT_EQ(call->params, json({{"file", "game.nes"}}));
  const auto view = f.controller.image();
  EXPECT_TRUE(view.selected);
  EXPECT_EQ(view.kind, "cartridge");
  EXPECT_FALSE(view.loading);
  EXPECT_FALSE(view.failed);
  EXPECT_TRUE(view.entries.empty());
  EXPECT_EQ(view.cartridgeTitle, "NES 属性");
  ASSERT_EQ(view.cartridgeProperties.size(), 6U);
  EXPECT_EQ(view.cartridgeProperties[0].label, "mapper");
  EXPECT_EQ(view.cartridgeProperties[0].value, "0");
  EXPECT_EQ(view.cartridgeProperties[3].label, "文件大小");
  EXPECT_EQ(view.cartridgeProperties[3].value, "16,400");
  EXPECT_EQ(view.cartridgeProperties[4].value, "11223344");
  EXPECT_EQ(view.cartridgeProperties[5].value, "AABBCCDD");
}

TEST(FileManagerController, SelectingAnEnesPackageAddsTheMapperPluginRow) {
  const json node = {{"path", "game.enes"}, {"name", "game.enes"}, {"directory", false}, {"kind", "cartridge"}, {"size", 40960}};
  Fixture f(true, json::array({node}));
  f.core.replies["filemanager.cartridgeInfo"] = [](const json&) {
    const json header = {{"mapper", 0}, {"variant", 0}, {"prgSize", 16384}, {"fileSize", 40960}, {"crc32File", "00112233"}, {"crc32Prg", "44556677"}};
    const json match = {{"pluginId", "nrom"}, {"pluginName", "NROM"}, {"pluginVersion", "1.0.0"}, {"host", "fc"}, {"devices", json::array()}};
    return contracts::CoreReply::success({{"header", header}, {"package", true}, {"match", match}});
  };
  f.controller.selectImage("game.enes");
  const auto view = f.controller.image();
  EXPECT_EQ(view.cartridgeTitle, "ENES 属性");
  ASSERT_EQ(view.cartridgeProperties.size(), 7U);
  EXPECT_EQ(view.cartridgeProperties[6].label, "mapper 插件");
  EXPECT_EQ(view.cartridgeProperties[6].value, "NROM 1.0.0（nrom）");
}

TEST(FileManagerController, SelectingACartridgeThatFailsToParseShowsTheReason) {
  const json node = {{"path", "bad.nes"}, {"name", "bad.nes"}, {"directory", false}, {"kind", "cartridge"}, {"size", 4}};
  Fixture f(true, json::array({node}));
  f.core.replies["filemanager.cartridgeInfo"] = [](const json&) { return contracts::CoreReply::failure("cartridges.notInes", "不是 NES 文件"); };
  f.controller.selectImage("bad.nes");
  const auto view = f.controller.image();
  EXPECT_TRUE(view.selected);
  EXPECT_TRUE(view.failed);
  EXPECT_FALSE(view.loading);
  EXPECT_EQ(view.message, "不是 NES 文件");
  EXPECT_TRUE(view.cartridgeProperties.empty());
}

}  // namespace
