/*
 * ------------------------------------------------------------------------
 * 名称：skin-store-test.cpp
 * 说明：电视皮肤磁盘存储的测试：内置皮肤读自资源包、
 *       用户皮肤读自皮肤文件夹（内置在前、用户按名字排序）、读不出的皮肤被略过、
 *       读出图片、新增保存删除（内置皮肤的修改存在用户目录、
 *       不能删，标识与文件名不合格时不留文件）、
 *       读用户选的图片文件时检查扩展名、新标识不重复、选用的皮肤能保存与恢复。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-13
 * 备注：用临时目录里的真实文件；资源包是内存里的假包。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <fstream>
#include <map>
#include <set>

#include "infra/skins/disk-skin-store.hpp"
#include "platform/text/wide-text.hpp"
#include "shared/skin/skin-config.hpp"
#include "support/temp-directory.hpp"

namespace ember::win32 {
namespace {

namespace fs = std::filesystem;

/** 内存里的假资源包。 */
class MapArchive final : public contracts::ResourceArchive {
 public:
  std::map<std::string, std::vector<std::uint8_t>> entries;

  void put(const std::string& name, const std::string& text) { entries[name] = std::vector<std::uint8_t>(text.begin(), text.end()); }

  [[nodiscard]] std::vector<std::string> names() const override {
    std::vector<std::string> result;
    for (const auto& [name, data] : entries) result.push_back(name);
    return result;
  }
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> read(const std::string& name) const override {
    const auto found = entries.find(name);
    if (found == entries.end()) return std::nullopt;
    return found->second;
  }
  [[nodiscard]] std::string fingerprint() const override { return "test"; }
};

shared::SkinConfig sampleConfig(const std::string& id, const std::string& name) { return shared::defaultSkinConfig(id, name, "image.png", 1600, 1280); }

/** 写一个用户皮肤文件夹：skin.json 与图片。 */
void writeUserSkin(const fs::path& root, const std::string& id, const std::string& name, bool withImage = true) {
  fs::create_directories(root / id);
  std::ofstream(root / id / "skin.json") << shared::skinConfigToJson(sampleConfig(id, name)).dump();
  if (withImage) std::ofstream(root / id / "image.png", std::ios::binary) << "PNGDATA";
}

struct Fixture {
  test::TempDirectory directory;
  platform::UiThread ui;
  MapArchive archive;
  fs::path skins{directory.path() / "skins"};
  std::unique_ptr<platform::JsonFileStore> selection;
  std::unique_ptr<infra::DiskSkinStore> store;

  Fixture() {
    archive.put("skins/demo/skin.json", shared::skinConfigToJson(sampleConfig("demo", "内置演示")).dump());
    archive.put("skins/demo/image.png", "BUILTIN");
    reopen();
  }
  void reopen() {
    store.reset();
    selection = std::make_unique<platform::JsonFileStore>(skins / "selection.json", ui);
    store = std::make_unique<infra::DiskSkinStore>(skins, &archive, *selection);
  }
};

std::vector<std::string> idsOf(const std::vector<shared::SkinConfig>& configs) {
  std::vector<std::string> ids;
  for (const shared::SkinConfig& config : configs) ids.push_back(config.id);
  return ids;
}

TEST(DiskSkinStore, ListsBuiltInSkinsFirstThenUserSkinsByName) {
  Fixture f;
  writeUserSkin(f.skins, "u-b", "Alpha");
  writeUserSkin(f.skins, "u-a", "Bravo");
  EXPECT_EQ(idsOf(f.store->list()), (std::vector<std::string>{"demo", "u-b", "u-a"})) << "用户皮肤按名字排序，不是按标识";
  EXPECT_TRUE(f.store->isBuiltIn("demo"));
  EXPECT_FALSE(f.store->isBuiltIn("u-a"));
}

TEST(DiskSkinStore, SkipsSkinsThatCannotBeRead) {
  Fixture f;
  writeUserSkin(f.skins, "u-ok", "好");
  writeUserSkin(f.skins, "u-noimage", "没图", false);
  fs::create_directories(f.skins / "u-broken");
  std::ofstream(f.skins / "u-broken" / "skin.json") << "{ not json";
  writeUserSkin(f.skins, "Bad Name", "名字不合格");
  f.archive.put("skins/nodata/skin.json", shared::skinConfigToJson(sampleConfig("nodata", "内置缺图")).dump());
  EXPECT_EQ(idsOf(f.store->list()), (std::vector<std::string>{"demo", "u-ok"}));
}

TEST(DiskSkinStore, WorksWithoutAnArchiveAndWithoutAUserDirectory) {
  Fixture f;
  platform::JsonFileStore selection(f.skins / "selection.json", f.ui);
  infra::DiskSkinStore bare(f.directory.path() / "nothing-here", nullptr, selection);
  EXPECT_TRUE(bare.list().empty());
  EXPECT_FALSE(bare.isBuiltIn("demo"));
}

TEST(DiskSkinStore, ReadsTheImagesOfBothKinds) {
  Fixture f;
  writeUserSkin(f.skins, "u-a", "甲");
  const auto builtIn = f.store->readImage("demo");
  ASSERT_TRUE(builtIn.has_value());
  EXPECT_EQ(std::string(builtIn->begin(), builtIn->end()), "BUILTIN");
  const auto user = f.store->readImage("u-a");
  ASSERT_TRUE(user.has_value());
  EXPECT_EQ(std::string(user->begin(), user->end()), "PNGDATA");
  EXPECT_FALSE(f.store->readImage("u-missing").has_value());
  EXPECT_FALSE(f.store->readImage("../evil").has_value());
}

TEST(DiskSkinStore, AddingWritesTheFolderAndIsListed) {
  Fixture f;
  const shared::SkinConfig config = sampleConfig("u-new", "新皮肤");
  std::string error;
  ASSERT_TRUE(f.store->add(config, {'a', 'b'}, error)) << error;
  EXPECT_TRUE(fs::is_regular_file(f.skins / "u-new" / "skin.json"));
  EXPECT_TRUE(fs::is_regular_file(f.skins / "u-new" / "image.png"));
  EXPECT_EQ(idsOf(f.store->list()), (std::vector<std::string>{"demo", "u-new"}));
  const auto image = f.store->readImage("u-new");
  ASSERT_TRUE(image.has_value());
  EXPECT_EQ(*image, (std::vector<std::uint8_t>{'a', 'b'}));
}

TEST(DiskSkinStore, AddingRefusesBadIdsBadImageNamesAndTakenIds) {
  Fixture f;
  std::string error;
  EXPECT_FALSE(f.store->add(sampleConfig("Bad Id", "x"), {1}, error));
  shared::SkinConfig badName = sampleConfig("u-x", "x");
  badName.image = "../x.png";
  EXPECT_FALSE(f.store->add(badName, {1}, error));
  EXPECT_FALSE(fs::exists(f.skins / "u-x"));
  EXPECT_FALSE(f.store->add(sampleConfig("demo", "x"), {1}, error)) << "内置皮肤的标识不能再用";
  writeUserSkin(f.skins, "u-a", "甲");
  EXPECT_FALSE(f.store->add(sampleConfig("u-a", "x"), {1}, error));
}

TEST(DiskSkinStore, SavingRewritesTheConfigOfAUserSkinOnly) {
  Fixture f;
  writeUserSkin(f.skins, "u-a", "甲");
  shared::SkinConfig config = sampleConfig("u-a", "改名了");
  config.screenRadius = 0.2;
  std::string error;
  ASSERT_TRUE(f.store->save(config, error)) << error;
  const auto listed = f.store->list();
  const auto found = std::find_if(listed.begin(), listed.end(), [](const shared::SkinConfig& c) { return c.id == "u-a"; });
  ASSERT_NE(found, listed.end());
  EXPECT_EQ(found->name, "改名了");
  EXPECT_DOUBLE_EQ(found->screenRadius, 0.2);
  EXPECT_FALSE(fs::exists(f.skins / "u-a" / "skin.json.tmp"));
  EXPECT_FALSE(f.store->save(sampleConfig("u-ghost", "x"), error)) << "不存在的皮肤不能保存";
}

TEST(DiskSkinStore, SavingABuiltInSkinKeepsItsEditsInTheUserDirectoryAndTheImageStaysBuiltIn) {
  Fixture f;
  shared::SkinConfig edited = sampleConfig("demo", "改过的名字");
  edited.screenRadius = 0.2;
  std::string error;
  EXPECT_FALSE(f.store->isModified("demo")) << "没改过";
  ASSERT_TRUE(f.store->save(edited, error)) << error;
  EXPECT_TRUE(f.store->isModified("demo"));
  EXPECT_TRUE(fs::is_regular_file(f.skins / "demo" / "skin.json"));
  EXPECT_FALSE(fs::exists(f.skins / "demo" / "image.png")) << "内置皮肤的图片不复制";
  f.reopen();
  const auto listed = f.store->list();
  ASSERT_EQ(idsOf(listed), (std::vector<std::string>{"demo"})) << "不会多出一个用户皮肤";
  EXPECT_EQ(listed[0].name, "改过的名字");
  EXPECT_DOUBLE_EQ(listed[0].screenRadius, 0.2);
  EXPECT_TRUE(f.store->isBuiltIn("demo"));
  const auto image = f.store->readImage("demo");
  ASSERT_TRUE(image.has_value());
  EXPECT_EQ(std::string(image->begin(), image->end()), "BUILTIN");
}

TEST(DiskSkinStore, RestoringABuiltInSkinDropsItsEditsAndRefusesOtherSkins) {
  Fixture f;
  writeUserSkin(f.skins, "u-a", "甲");
  shared::SkinConfig edited = sampleConfig("demo", "内置演示");
  edited.screenRadius = 0.3;
  std::string error;
  ASSERT_TRUE(f.store->save(edited, error)) << error;
  ASSERT_TRUE(f.store->restore("demo", error)) << error;
  EXPECT_FALSE(fs::exists(f.skins / "demo"));
  EXPECT_FALSE(f.store->isModified("demo"));
  const auto listed = f.store->list();
  ASSERT_FALSE(listed.empty());
  EXPECT_EQ(listed[0].id, "demo");
  EXPECT_DOUBLE_EQ(listed[0].screenRadius, sampleConfig("demo", "x").screenRadius) << "回到内置的默认配置";
  EXPECT_FALSE(f.store->restore("u-a", error)) << "用户皮肤不能还原";
  EXPECT_TRUE(fs::exists(f.skins / "u-a" / "skin.json"));
  EXPECT_FALSE(f.store->restore("../escape", error));
}

TEST(DiskSkinStore, RemovingDeletesTheFolderButNotBuiltInSkins) {
  Fixture f;
  writeUserSkin(f.skins, "u-a", "甲");
  std::string error;
  EXPECT_FALSE(f.store->remove("demo", error));
  EXPECT_TRUE(f.store->isBuiltIn("demo"));
  ASSERT_TRUE(f.store->remove("u-a", error)) << error;
  EXPECT_FALSE(fs::exists(f.skins / "u-a"));
  EXPECT_FALSE(f.store->remove("../escape", error));
}

TEST(DiskSkinStore, ReadingAPickedFileChecksTheExtensionAndExistence) {
  Fixture f;
  fs::create_directories(f.directory.path() / "pics");
  const fs::path good = f.directory.path() / "pics" / "照片.JPG";
  std::ofstream(good, std::ios::binary) << "JPEGDATA";
  std::string error;
  const auto bytes = f.store->readFile(platform::pathToUtf8(good), error);
  ASSERT_TRUE(bytes.has_value()) << error;
  EXPECT_EQ(bytes->size(), 8U);

  const fs::path text = f.directory.path() / "pics" / "note.txt";
  std::ofstream(text) << "x";
  EXPECT_FALSE(f.store->readFile(platform::pathToUtf8(text), error).has_value());
  EXPECT_FALSE(error.empty());

  error.clear();
  EXPECT_FALSE(f.store->readFile(platform::pathToUtf8(f.directory.path() / "pics" / "missing.png"), error).has_value());
  EXPECT_FALSE(error.empty());

  const fs::path empty = f.directory.path() / "pics" / "empty.png";
  std::ofstream(empty).flush();
  error.clear();
  EXPECT_FALSE(f.store->readFile(platform::pathToUtf8(empty), error).has_value());
  EXPECT_FALSE(error.empty());
}

TEST(DiskSkinStore, ReadingAPickedPackageChecksTheExtensionAndExistence) {
  Fixture f;
  fs::create_directories(f.directory.path() / "pk");
  const fs::path good = f.directory.path() / "pk" / platform::pathFromUtf8("朋友的电视.EmberSkin");
  std::ofstream(good, std::ios::binary) << "ZIPDATA";
  std::string error;
  const auto bytes = f.store->readPackageFile(platform::pathToUtf8(good), error);
  ASSERT_TRUE(bytes.has_value()) << error;
  EXPECT_EQ(bytes->size(), 7U);

  const fs::path picture = f.directory.path() / "pk" / "a.png";
  std::ofstream(picture) << "x";
  error.clear();
  EXPECT_FALSE(f.store->readPackageFile(platform::pathToUtf8(picture), error).has_value());
  EXPECT_FALSE(error.empty()) << "图片不当作皮肤包读";

  error.clear();
  EXPECT_FALSE(f.store->readPackageFile(platform::pathToUtf8(f.directory.path() / "pk" / "missing.emberskin"), error).has_value());
  EXPECT_FALSE(error.empty());
}

TEST(DiskSkinStore, WritingAPackageCreatesTheFileAndReplacesAnExistingOne) {
  Fixture f;
  fs::create_directories(f.directory.path() / "out");
  const fs::path target = f.directory.path() / "out" / platform::pathFromUtf8("分享.emberskin");
  std::string error;
  ASSERT_TRUE(f.store->writePackageFile(platform::pathToUtf8(target), {'Z', 'I', 'P'}, error)) << error;
  EXPECT_EQ(fs::file_size(target), 3U);
  ASSERT_TRUE(f.store->writePackageFile(platform::pathToUtf8(target), {'N', 'E', 'W', '2'}, error)) << error;
  EXPECT_EQ(fs::file_size(target), 4U);
  EXPECT_FALSE(fs::exists(fs::path(target.wstring() + L".tmp"))) << "不留临时文件";

  error.clear();
  EXPECT_FALSE(f.store->writePackageFile(platform::pathToUtf8(f.directory.path() / "no-such-folder" / "x.emberskin"), {'Z'}, error));
  EXPECT_FALSE(error.empty());
}

TEST(DiskSkinStore, NewIdsAreValidAndDoNotRepeat) {
  Fixture f;
  std::set<std::string> seen;
  for (int i = 0; i < 20; ++i) {
    const std::string id = f.store->newId();
    EXPECT_TRUE(shared::isSkinId(id)) << id;
    EXPECT_TRUE(seen.insert(id).second) << id;
  }
}

TEST(DiskSkinStore, TheSelectedSkinIsSavedAndRestored) {
  Fixture f;
  EXPECT_EQ(f.store->selected(), "");
  f.store->select("u-a");
  f.selection->flush();
  f.reopen();
  EXPECT_EQ(f.store->selected(), "u-a");
  f.store->select("");
  f.selection->flush();
  f.reopen();
  EXPECT_EQ(f.store->selected(), "");
}

TEST(DiskSkinStore, AnInvalidSavedSelectionReadsAsNone) {
  Fixture f;
  fs::create_directories(f.skins);
  std::ofstream(f.skins / "selection.json") << R"({"selected":"../etc"})";
  f.reopen();
  EXPECT_EQ(f.store->selected(), "");
  std::ofstream(f.skins / "selection.json") << R"({"selected":5})";
  f.reopen();
  EXPECT_EQ(f.store->selected(), "");
}

}  // namespace
}  // namespace ember::win32
