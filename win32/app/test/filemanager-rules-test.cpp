/*
 * ------------------------------------------------------------------------
 * 名称：filemanager-rules-test.cpp
 * 说明：媒体库规则的测试：大小文字、目录树与文件列表的解析（不合格整体为空）、
 *       新建文件夹的唯一名称、错误文字，以及用户数据位置的命令行写法。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-30
 * 备注：纯函数，直接给 JSON 与数据核对。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "logic/filemanager/filemanager-rules.hpp"
#include "shared/user-data/user-data-place.hpp"

namespace {

using namespace ember::win32;
using nlohmann::json;

TEST(FileManagerRules, ImageSizeText) {
  EXPECT_EQ(logic::imageSizeText(1440 * 1024), "1.41 MB");
  EXPECT_EQ(logic::imageSizeText(720 * 1024), "720 KB");
  EXPECT_EQ(logic::imageSizeText(500), "500 字节");
}

TEST(FileManagerRules, EntrySizeTextGroupsDigitsAndMarksAllocated) {
  EXPECT_EQ(logic::entrySizeText(1234567, false), "1,234,567");
  EXPECT_EQ(logic::entrySizeText(1234567, true), "≈1,234,567");
  EXPECT_EQ(logic::entrySizeText(999, false), "999");
}

TEST(FileManagerRules, ParseTreeAcceptsValidAndRejectsIncomplete) {
  const json valid = {{"root", "D:/disks"},
                      {"available", true},
                      {"nodes", json::array({{{"path", "a.dsk"}, {"name", "a.dsk"}, {"directory", false}, {"kind", "floppy"}, {"size", 143360}}})}};
  const auto tree = logic::parseTree(valid);
  ASSERT_TRUE(tree.has_value());
  EXPECT_EQ(tree->root, "D:/disks");
  EXPECT_TRUE(tree->available);
  ASSERT_EQ(tree->nodes.size(), 1U);
  EXPECT_EQ(tree->nodes[0].path, "a.dsk");
  EXPECT_EQ(tree->nodes[0].size, 143360U);
  // 缺必填字段：整体为空
  EXPECT_FALSE(logic::parseTree(json{{"available", true}}).has_value());
  EXPECT_FALSE(logic::parseTree(json{{"available", "yes"}, {"nodes", json::array()}}).has_value());
  const json badNode = {{"available", true}, {"nodes", json::array({{{"path", "a"}}})}};
  EXPECT_FALSE(logic::parseTree(badNode).has_value());
}

TEST(FileManagerRules, ParseBlankKindsAndExport) {
  const json kinds = {{"kinds", json::array({{{"id", "pyramid"}, {"title", "金字塔 140 KB"}}})}};
  const auto parsed = logic::parseBlankKinds(kinds);
  ASSERT_TRUE(parsed.has_value());
  ASSERT_EQ(parsed->size(), 1U);
  EXPECT_EQ((*parsed)[0].id, "pyramid");
  EXPECT_FALSE(logic::parseBlankKinds(json::object()).has_value());
}

TEST(FileManagerRules, DiskErrorTextPrefersTheMessage) {
  EXPECT_EQ(logic::diskErrorText("filemanager.readOnly", "盘片写保护"), "盘片写保护");
  EXPECT_EQ(logic::diskErrorText("filemanager.readOnly", ""), "filemanager.readOnly");
}

TEST(FileManagerRules, UniqueFolderNameAddsANumberWhenTaken) {
  EXPECT_EQ(logic::uniqueFolderName({}), "NEWDIR");
  contracts::DiskEntryRow row;
  row.name = "newdir";  // 大小写不敏感
  EXPECT_EQ(logic::uniqueFolderName({row}), "NEWDIR1");
  contracts::DiskEntryRow second;
  second.name = "NEWDIR1";
  EXPECT_EQ(logic::uniqueFolderName({row, second}), "NEWDIR2");
}

TEST(UserDataPlace, ParsesAndPrintsTheCommandLineNames) {
  EXPECT_EQ(shared::userDataPlaceName(shared::UserDataPlace::ExecutableDirectory), "executable");
  EXPECT_EQ(shared::userDataPlaceName(shared::UserDataPlace::UserProfile), "profile");
  EXPECT_EQ(shared::parseUserDataPlace("executable"), shared::UserDataPlace::ExecutableDirectory);
  EXPECT_EQ(shared::parseUserDataPlace("profile"), shared::UserDataPlace::UserProfile);
  EXPECT_FALSE(shared::parseUserDataPlace("elsewhere").has_value());
}

}  // namespace