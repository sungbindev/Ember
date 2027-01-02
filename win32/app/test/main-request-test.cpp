/*
 * ------------------------------------------------------------------------
 * 名称：main-request-test.cpp
 * 说明：请求路由与外壳自己处理的请求的测试：路由的拒绝规则、参数校验、取消与失败的结果形状、先记入再加载、拖入文件的核对。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-19
 * 备注：结果的形状与 schema 里 mainRequests 的定义一致。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include "contracts/core-gateway/request-lookup.hpp"
#include "entry/cartridges/cartridge-handlers.hpp"
#include "entry/cheats/cheat-handlers.hpp"
#include "entry/filemanager/filemanager-handlers.hpp"
#include "entry/machines/machine-handlers.hpp"
#include "entry/main-requests/main-request-router.hpp"
#include "entry/mappers/mapper-handlers.hpp"
#include "entry/media/media-handlers.hpp"
#include "entry/movie/movie-handlers.hpp"
#include "entry/preferences/preference-handlers.hpp"
#include "entry/states/state-handlers.hpp"
#include "entry/system/system-handlers.hpp"
#include "infra/dropped-files/memory-dropped-files-service.hpp"
#include "support/fakes.hpp"

namespace {

using namespace ember::win32;
using nlohmann::json;

/** 一套完整登记好的路由与它的假依赖。 */
struct Fixture {
  test::FakeCoreGateway core;
  test::FakeFileDialog dialog;
  test::FakeDirectory logDirectory;
  test::FakeDirectory romDirectory;
  test::FakeRomArchive romArchive;
  test::FakeDirectoryOpener directories;
  test::FakeRecentCartridges recent;
  test::FakeErrorLogger logger;
  test::FakeUpdater updater;
  test::FakeHelp help;
  test::FakeShellState shellState;
  infra::MemoryDroppedFilesService dropped;
  entry::MainRequestRouter router{core, logger};

  Fixture() {
    router.add(entry::createCartridgeHandlers({core, dialog, dropped, recent}));
    router.add(entry::createMachineHandlers({core, dialog, romDirectory, romArchive, "D:\\data\\roms"}));
    router.add(entry::createMapperHandlers({core, dialog}));
    router.add(entry::createCheatHandlers({core, dialog}));
    router.add(entry::createMediaHandlers({core, dialog, dropped, directories}));
    router.add(entry::createPreferenceHandlers({dialog}));
    router.add(entry::createStateHandlers({core, dialog}));
    router.add(entry::createMovieHandlers({core, dialog}));
    router.add(entry::createSystemHandlers({logDirectory, help, updater}));
    router.add(entry::createFileManagerHandlers({core, dialog, dropped, directories, shellState, recent}));
  }

  /** 发出请求并取回复（处理函数都是同步给出回复的）。 */
  contracts::CoreReply call(const std::string& name, json params = json::object()) {
    std::optional<contracts::CoreReply> reply;
    router.request(name, std::move(params), [&](contracts::CoreReply value) { reply = std::move(value); });
    EXPECT_TRUE(reply.has_value()) << name;
    return reply.value_or(contracts::CoreReply{});
  }
};

TEST(RequestCatalog, ComesFromTheSchemaAndEveryShellRequestIsRegistered) {
  EXPECT_EQ(contracts::coreRequestKind("runtime.status"), contracts::RequestKind::Ui);
  EXPECT_EQ(contracts::coreRequestKind("cartridges.load"), contracts::RequestKind::MainOnly);
  EXPECT_EQ(contracts::coreRequestKind("inspector.readMemory"), contracts::RequestKind::DebugOnly);
  EXPECT_FALSE(contracts::coreRequestKind("nope.nothing"));
  EXPECT_TRUE(contracts::isShellRequest("cartridges.open"));
  EXPECT_FALSE(contracts::isShellRequest("runtime.status"));
  // 目录里的每个外壳请求都有处理函数（不写死数量）：空参数调用要么成功、要么报参数错，
  // 但不能是“未登记”；异步的请求（如下载 ROM）不当场回复，只要不被拒绝就说明登记了。
  Fixture f;
  for (const auto& name : contracts::kShellRequests) {
    std::optional<contracts::CoreReply> reply;
    f.router.request(std::string(name), json::object(), [&](contracts::CoreReply value) { reply = std::move(value); });
    if (reply) EXPECT_NE(reply->error.code, "core.unknownRequest") << name;
  }
}

TEST(MainRequestRouter, ForwardsUiRequestsToTheCore) {
  Fixture f;
  f.core.replies["runtime.status"] = [](const json&) { return contracts::CoreReply::success({{"power", "off"}}); };
  const auto reply = f.call("runtime.status", {{"a", 1}});
  EXPECT_TRUE(reply.ok);
  EXPECT_EQ(reply.result["power"], "off");
  ASSERT_EQ(f.core.calls.size(), 1u);
  EXPECT_EQ(f.core.calls[0].params["a"], 1);
}

TEST(MainRequestRouter, RejectsUnknownMainOnlyAndDebugOnlyRequests) {
  Fixture f;
  for (const char* name : {"nope.nothing", "cartridges.load", "inspector.readMemory", "noDot", ""}) {
    const auto reply = f.call(name);
    EXPECT_FALSE(reply.ok) << name;
    EXPECT_EQ(reply.error.code, "core.unknownRequest") << name;
  }
  EXPECT_TRUE(f.core.calls.empty());
}

TEST(MainRequestRouter, ShellRequestsNeverReachTheCoreDirectly) {
  Fixture f;
  f.call("preferences.pickDirectory", {{"id", "printer.outputDirectory"}});
  EXPECT_TRUE(f.core.calls.empty());
}

TEST(MainRequestRouter, RegistrationRejectsForeignNamesAndDuplicates) {
  test::FakeCoreGateway core;
  test::FakeErrorLogger logger;
  entry::MainRequestRouter router(core, logger);
  entry::MainRequestHandlers foreign;
  foreign["runtime.status"] = [](const json&, contracts::CoreReplyHandler) {};
  EXPECT_THROW(router.add(foreign), std::logic_error);
  entry::MainRequestHandlers once;
  once["system.openHelp"] = [](const json&, contracts::CoreReplyHandler) {};
  router.add(once);
  EXPECT_THROW(router.add(once), std::logic_error);
}

TEST(MainRequestRouter, ShellRequestWithoutAHandlerIsUnknown) {
  test::FakeCoreGateway core;
  test::FakeErrorLogger logger;
  entry::MainRequestRouter router(core, logger);
  std::optional<contracts::CoreReply> reply;
  router.request("system.openHelp", json::object(), [&](contracts::CoreReply value) { reply = std::move(value); });
  ASSERT_TRUE(reply);
  EXPECT_EQ(reply->error.code, "core.unknownRequest");
}

TEST(MainRequestRouter, BadParametersGiveInvalidParamsAndUnexpectedExceptionsAreLogged) {
  Fixture f;
  const auto unknownField = f.call("cartridges.open", {{"path", "C:\\x.nes"}});
  EXPECT_EQ(unknownField.error.code, "core.invalidParams");
  EXPECT_NE(unknownField.error.message.find("请求参数不正确"), std::string::npos);
  EXPECT_EQ(f.call("cartridges.open", {{"droppedId", 0}}).error.code, "core.invalidParams");
  EXPECT_EQ(f.call("cartridges.open", {{"droppedId", "1"}}).error.code, "core.invalidParams");
  EXPECT_EQ(f.call("media.openFloppy", {{"drive", 4}}).error.code, "core.invalidParams");
  EXPECT_EQ(f.call("media.openFloppy").error.code, "core.invalidParams");
  EXPECT_EQ(f.call("machines.openRom", {{"machine", ""}}).error.code, "core.invalidParams");
  EXPECT_EQ(f.call("system.openHelp", {{"page", "other"}}).error.code, "core.invalidParams");
  EXPECT_EQ(f.call("cartridges.recent", json::array()).error.code, "core.invalidParams");
  EXPECT_TRUE(f.dialog.fileCalls.empty());

  entry::MainRequestHandlers broken;
  broken["system.openHelp"] = [](const json&, contracts::CoreReplyHandler) { throw std::runtime_error("boom"); };
  test::FakeCoreGateway core;
  test::FakeErrorLogger logger;
  entry::MainRequestRouter router(core, logger);
  router.add(broken);
  std::optional<contracts::CoreReply> reply;
  router.request("system.openHelp", json::object(), [&](contracts::CoreReply value) { reply = std::move(value); });
  ASSERT_TRUE(reply);
  EXPECT_EQ(reply->error.code, "core.internal");
  ASSERT_EQ(logger.entries.size(), 1u);
  EXPECT_EQ(logger.entries[0].context["name"], "system.openHelp");
}

TEST(CartridgeHandlers, OpenLoadsThePickedFileAndRemembersIt) {
  Fixture f;
  f.dialog.results.push_back("D:\\roms\\mario.nes");
  f.core.replies["cartridges.load"] = [](const json&) { return contracts::CoreReply::success({{"name", "mario"}}); };
  const auto reply = f.call("cartridges.open");
  ASSERT_TRUE(reply.ok);
  EXPECT_EQ(reply.result["canceled"], false);
  EXPECT_EQ(reply.result["loaded"]["name"], "mario");
  ASSERT_EQ(f.core.calls.size(), 1u);
  EXPECT_EQ(f.core.calls[0].name, "cartridges.load");
  EXPECT_EQ(f.core.calls[0].params["path"], "D:\\roms\\mario.nes");
  EXPECT_EQ(f.recent.paths, std::vector<std::string>{"D:\\roms\\mario.nes"});
  ASSERT_EQ(f.dialog.fileCalls.size(), 1u);
  EXPECT_EQ(f.dialog.fileCalls[0].purpose, "cartridge");
  EXPECT_EQ(f.dialog.fileCalls[0].title, "打开卡带");
  EXPECT_EQ(f.dialog.fileCalls[0].filters[0].extensions, (std::vector<std::string>{"nes", "enes"}));
}

TEST(CartridgeHandlers, OpenCanceledIsNotAnErrorAndLoadsNothing) {
  Fixture f;
  const auto reply = f.call("cartridges.open");
  ASSERT_TRUE(reply.ok);
  EXPECT_EQ(reply.result, json({{"canceled", true}}));
  EXPECT_TRUE(f.core.calls.empty());
  EXPECT_TRUE(f.recent.paths.empty());
}

TEST(CartridgeHandlers, FailedLoadRemovesTheFileFromRecentAndKeepsTheCoreError) {
  Fixture f;
  f.dialog.results.push_back("D:\\roms\\bad.nes");
  f.core.replies["cartridges.load"] = [](const json&) { return contracts::CoreReply::failure("cartridges.invalidHeader", "文件头不对"); };
  const auto reply = f.call("cartridges.open");
  EXPECT_FALSE(reply.ok);
  EXPECT_EQ(reply.error.code, "cartridges.invalidHeader");
  EXPECT_EQ(reply.error.message, "文件头不对");
  EXPECT_TRUE(f.recent.paths.empty());
}

TEST(CartridgeHandlers, RecentIsAddedBeforeTheCoreIsAskedToLoad) {
  Fixture f;
  f.dialog.results.push_back("D:\\roms\\a.nes");
  std::vector<std::string> seenWhileLoading;
  f.core.replies["cartridges.load"] = [&](const json&) {
    seenWhileLoading = f.recent.paths;
    return contracts::CoreReply::success(json::object());
  };
  f.call("cartridges.open");
  EXPECT_EQ(seenWhileLoading, std::vector<std::string>{"D:\\roms\\a.nes"});
}

TEST(CartridgeHandlers, DroppedFileIsUsedWithoutADialogAndCheckedByExtension) {
  Fixture f;
  const auto files = f.dropped.registerFiles({"D:\\drop\\game.NES", "D:\\drop\\readme.txt", "D:\\drop\\pack.enes"});
  const auto ok = f.call("cartridges.open", {{"droppedId", files[0].id}});
  EXPECT_TRUE(ok.ok);
  EXPECT_TRUE(f.dialog.fileCalls.empty());
  EXPECT_EQ(f.core.calls[0].params["path"], "D:\\drop\\game.NES");

  const auto wrongType = f.call("cartridges.open", {{"droppedId", files[1].id}});
  EXPECT_EQ(wrongType.error.code, "cartridges.droppedNotFound");
  const auto missing = f.call("cartridges.open", {{"droppedId", 999}});
  EXPECT_EQ(missing.error.code, "cartridges.droppedNotFound");
  EXPECT_EQ(f.core.calls.size(), 1u);

  /* .enes 游戏包也能拖入打开。 */
  const auto package = f.call("cartridges.open", {{"droppedId", files[2].id}});
  EXPECT_TRUE(package.ok);
  EXPECT_EQ(f.core.calls.back().params["path"], "D:\\drop\\pack.enes");
}

TEST(CartridgeHandlers, RecentListsNamesAndIdsOnly) {
  Fixture f;
  f.recent.paths = {"D:\\roms\\a.nes", "D:\\roms\\b.nes"};
  const auto reply = f.call("cartridges.recent");
  ASSERT_TRUE(reply.ok);
  ASSERT_EQ(reply.result["items"].size(), 2u);
  EXPECT_EQ(reply.result["items"][0], json({{"id", 1}, {"name", "a.nes"}}));
  EXPECT_EQ(reply.result.dump().find("D:\\\\roms"), std::string::npos);
}

TEST(CartridgeHandlers, OpenRecentLoadsByIdAndRejectsUnknownIds) {
  Fixture f;
  f.recent.paths = {"D:\\roms\\a.nes", "D:\\roms\\b.nes"};
  f.core.replies["cartridges.load"] = [](const json&) { return contracts::CoreReply::success({{"name", "b"}}); };
  const auto reply = f.call("cartridges.openRecent", {{"id", 2}});
  ASSERT_TRUE(reply.ok);
  EXPECT_EQ(reply.result["loaded"]["name"], "b");
  EXPECT_EQ(f.core.calls[0].params["path"], "D:\\roms\\b.nes");
  EXPECT_EQ(f.recent.paths.front(), "D:\\roms\\b.nes");
  EXPECT_EQ(f.call("cartridges.openRecent", {{"id", 50}}).error.code, "cartridges.recentNotFound");
  EXPECT_EQ(f.call("cartridges.openRecent").error.code, "core.invalidParams");
}

TEST(CartridgeHandlers, OpenExportFilePrefillsTheCartridgeNameAndPassesTheSavePathToTheCore) {
  Fixture f;
  f.dialog.results.push_back("D:\\share\\自制游戏.enes");
  f.core.replies["cartridges.exportPackage"] = [](const json&) { return contracts::CoreReply::success(json::object()); };
  const auto reply = f.call("cartridges.openExportFile", {{"name", "自制游戏.nes"}});
  ASSERT_TRUE(reply.ok);
  EXPECT_EQ(reply.result, json({{"canceled", false}}));
  EXPECT_EQ(f.core.calls[0].name, "cartridges.exportPackage");
  EXPECT_EQ(f.core.calls[0].params["path"], "D:\\share\\自制游戏.enes");
  ASSERT_EQ(f.dialog.saveCalls.size(), 1U);
  EXPECT_EQ(f.dialog.saveCalls[0].purpose, "cartridgeExport");
  EXPECT_EQ(f.dialog.saveCalls[0].filters[0].extensions, std::vector<std::string>{"enes"});
  ASSERT_TRUE(f.dialog.saveCalls[0].defaultFileName.has_value());
  EXPECT_EQ(*f.dialog.saveCalls[0].defaultFileName, "自制游戏.enes");

  /* 取消不是错误；没有卡带名时用默认名；核心错误原样返回。 */
  EXPECT_EQ(f.call("cartridges.openExportFile").result, json({{"canceled", true}}));
  EXPECT_EQ(f.core.calls.size(), 1U);
  f.dialog.results.push_back("D:\\share\\out.enes");
  f.call("cartridges.openExportFile");
  EXPECT_EQ(*f.dialog.saveCalls.back().defaultFileName, "游戏.enes");
  f.dialog.results.push_back("D:\\share\\bad.enes");
  f.core.replies["cartridges.exportPackage"] = [](const json&) { return contracts::CoreReply::failure("cartridges.empty", "卡槽是空的"); };
  const auto failed = f.call("cartridges.openExportFile");
  EXPECT_FALSE(failed.ok);
  EXPECT_EQ(failed.error.code, "cartridges.empty");
  EXPECT_EQ(f.call("cartridges.openExportFile", {{"name", 3}}).error.code, "core.invalidParams");
}

TEST(CartridgeHandlers, ClearRecentEmptiesTheListAndAcceptsAnEmptyOne) {
  Fixture f;
  f.recent.paths = {"D:\\roms\\a.nes", "D:\\roms\\b.nes"};
  EXPECT_TRUE(f.call("cartridges.clearRecent").ok);
  EXPECT_TRUE(f.recent.paths.empty());
  EXPECT_TRUE(f.call("cartridges.clearRecent").ok);
  EXPECT_EQ(f.call("cartridges.clearRecent", {{"x", 1}}).error.code, "core.invalidParams");
}

TEST(MachineHandlers, OpenRomPassesTheMachineAndThePickedFileToTheCore) {
  Fixture f;
  f.dialog.results.push_back("D:\\rom\\sb2000_bios.rom");
  f.core.replies["machines.setRom"] = [](const json&) { return contracts::CoreReply::success({{"machine", {{"id", "sb2000"}}}}); };
  const auto reply = f.call("machines.openRom", {{"machine", "sb2000"}});
  ASSERT_TRUE(reply.ok);
  EXPECT_EQ(reply.result["canceled"], false);
  EXPECT_EQ(reply.result["machine"]["id"], "sb2000");
  EXPECT_EQ(f.core.calls[0].params, json({{"machine", "sb2000"}, {"path", "D:\\rom\\sb2000_bios.rom"}}));
  EXPECT_EQ(f.dialog.fileCalls[0].purpose, "rom");
  EXPECT_EQ(f.dialog.fileCalls[0].initialDirectory, "D:\\data\\roms") << "选择 ROM 文件的窗口第一次从 ROM 目录打开，之后从上次选定的目录打开";
  EXPECT_EQ(f.dialog.fileCalls[0].filters[0].extensions, (std::vector<std::string>{"rom"}));
}

TEST(MachineHandlers, OpenRomsPassesThePickedDirectoryToTheCoreAndReturnsTheSummary) {
  Fixture f;
  f.dialog.results.push_back("D:\\rom");
  f.core.replies["machines.setRoms"] = [](const json&) { return contracts::CoreReply::success({{"added", json::array({{{"id", "sb2000"}}})}, {"skipped", json::array({{{"fileName", "a.rom"}, {"reason", "unrecognized"}}})}}); };
  const auto reply = f.call("machines.openRoms");
  ASSERT_TRUE(reply.ok);
  EXPECT_EQ(reply.result["canceled"], false);
  EXPECT_EQ(reply.result["added"][0]["id"], "sb2000");
  EXPECT_EQ(reply.result["skipped"][0]["reason"], "unrecognized");
  EXPECT_EQ(f.core.calls[0].params, json({{"path", "D:\\rom"}}));
  EXPECT_EQ(f.dialog.directoryCalls[0].purpose, "romFolder");
}

TEST(MachineHandlers, OpenRomsCanceledAndFailed) {
  Fixture f;
  EXPECT_EQ(f.call("machines.openRoms").result, json({{"canceled", true}}));
  EXPECT_TRUE(f.core.calls.empty());
  f.dialog.results.push_back("D:\\nowhere");
  f.core.replies["machines.setRoms"] = [](const json&) { return contracts::CoreReply::failure("machines.fileNotFound", "找不到目录"); };
  EXPECT_EQ(f.call("machines.openRoms").error.code, "machines.fileNotFound");
}

TEST(MachineHandlers, OpenCardRomPassesThePickedFileAndTheSlotToTheCoreFromTheMachinesCardDirectory) {
  Fixture f;
  f.dialog.results.push_back("D:\\x\\hanzi.rom");
  f.core.replies["machines.importCardRom"] = [](const json&) { return contracts::CoreReply::success({{"slots", json::array({{{"slot", 2}}})}}); };
  const auto reply = f.call("machines.openCardRom", {{"machine", "pec9588"}, {"slot", 2}});
  ASSERT_TRUE(reply.ok);
  EXPECT_EQ(reply.result["canceled"], false);
  EXPECT_EQ(reply.result["slots"][0]["slot"], 2);
  EXPECT_EQ(f.core.calls[0].params, json({{"machine", "pec9588"}, {"slot", 2}, {"path", "D:\\x\\hanzi.rom"}}));
  EXPECT_EQ(f.dialog.fileCalls[0].initialDirectory, "D:\\data\\roms\\pec9588\\cards");
  EXPECT_EQ(f.dialog.fileCalls[0].purpose, "cardRom");
  EXPECT_EQ(f.dialog.fileCalls[0].filters[0].extensions, (std::vector<std::string>{"rom"}));
}

TEST(MachineHandlers, OpenCardRomCanceledAndFailed) {
  Fixture f;
  EXPECT_EQ(f.call("machines.openCardRom", {{"machine", "pec9588"}, {"slot", 1}}).result, json({{"canceled", true}}));
  EXPECT_TRUE(f.core.calls.empty());
  f.dialog.results.push_back("D:\\x.rom");
  f.core.replies["machines.importCardRom"] = [](const json&) { return contracts::CoreReply::failure("machines.cardFileInvalid", "无效"); };
  EXPECT_EQ(f.call("machines.openCardRom", {{"machine", "pec9588"}, {"slot", 1}}).error.code, "machines.cardFileInvalid");
  EXPECT_EQ(f.call("machines.openCardRom", {{"machine", "pec9588"}, {"slot", 0}}).error.code, "core.invalidParams");
}

TEST(MachineHandlers, OpenRomCanceledAndFailedRom) {
  Fixture f;
  EXPECT_EQ(f.call("machines.openRom", {{"machine", "fc"}}).result, json({{"canceled", true}}));
  f.dialog.results.push_back("D:\\x.rom");
  f.core.replies["machines.setRom"] = [](const json&) { return contracts::CoreReply::failure("machines.romInvalid", "无效"); };
  EXPECT_EQ(f.call("machines.openRom", {{"machine", "fc"}}).error.code, "machines.romInvalid");
}

TEST(MachineHandlers, OpenRomDirectoryReportsFailureWithTheModuleCode) {
  Fixture f;
  EXPECT_TRUE(f.call("machines.openRomDirectory").ok);
  EXPECT_EQ(f.romDirectory.opened, 1);
  f.romDirectory.error = "拒绝访问";
  const auto reply = f.call("machines.openRomDirectory");
  EXPECT_EQ(reply.error.code, "machines.romDirectoryUnavailable");
  EXPECT_EQ(reply.error.message, "无法打开 ROM 目录：拒绝访问");
}

TEST(MapperHandlers, OpenPackageInstallsThePickedPackage) {
  Fixture f;
  f.dialog.results.push_back("D:\\plugins\\mmc3.emap");
  f.core.replies["mappers.install"] = [](const json&) { return contracts::CoreReply::success({{"plugin", {{"id", "mmc3"}}}}); };
  const auto reply = f.call("mappers.openPackage");
  ASSERT_TRUE(reply.ok);
  EXPECT_EQ(reply.result["plugin"]["id"], "mmc3");
  EXPECT_EQ(f.core.calls[0].params["path"], "D:\\plugins\\mmc3.emap");
  EXPECT_EQ(f.dialog.fileCalls[0].purpose, "mapperPackage");
  EXPECT_EQ(f.call("mappers.openPackage").result, json({{"canceled", true}}));
}

TEST(CheatHandlers, OpenImportFilePassesThePickedFileToTheCoreAndReturnsTheCounts) {
  Fixture f;
  f.dialog.results.push_back("D:\\cheats\\game.json");
  f.core.replies["cheats.importFile"] = [](const json&) { return contracts::CoreReply::success({{"added", 3}, {"skipped", 1}}); };
  const auto reply = f.call("cheats.openImportFile");
  ASSERT_TRUE(reply.ok);
  EXPECT_EQ(reply.result, json({{"canceled", false}, {"added", 3}, {"skipped", 1}}));
  EXPECT_EQ(f.core.calls[0].name, "cheats.importFile");
  EXPECT_EQ(f.core.calls[0].params["path"], "D:\\cheats\\game.json");
  EXPECT_EQ(f.dialog.fileCalls[0].purpose, "cheatsImport");
  EXPECT_EQ(f.dialog.fileCalls[0].filters.size(), 2U);
}

TEST(CheatHandlers, OpenExportFileAsksForASavePathAndKeepsTheCoreErrors) {
  Fixture f;
  f.dialog.results.push_back("D:\\cheats\\out.json");
  f.core.replies["cheats.exportFile"] = [](const json&) { return contracts::CoreReply::success({{"count", 5}}); };
  EXPECT_EQ(f.call("cheats.openExportFile").result, json({{"canceled", false}, {"count", 5}}));
  EXPECT_EQ(f.core.calls[0].params["path"], "D:\\cheats\\out.json");
  EXPECT_EQ(f.dialog.saveCalls[0].purpose, "cheatsExport");

  EXPECT_EQ(f.call("cheats.openExportFile").result, json({{"canceled", true}}));
  EXPECT_EQ(f.call("cheats.openImportFile").result, json({{"canceled", true}}));
  EXPECT_EQ(f.core.calls.size(), 1U);

  f.dialog.results.push_back("D:\\cheats\\bad.json");
  f.core.replies["cheats.importFile"] = [](const json&) { return contracts::CoreReply::failure("cheats.invalidFile", "不是金手指文件"); };
  const auto failed = f.call("cheats.openImportFile");
  EXPECT_FALSE(failed.ok);
  EXPECT_EQ(failed.error.code, "cheats.invalidFile");
}

TEST(MovieHandlers, SaveAndOpenPassThePickedMovieToTheCore) {
  Fixture f;
  const json movie = {{"mode", "idle"}, {"frame", 0}, {"events", 1}, {"frames", 20}, {"stored", true}};
  f.dialog.results.push_back("D:\\movies\\out.emov");
  f.core.replies["movie.exportFile"] = [movie](const json&) { return contracts::CoreReply::success({{"movie", movie}}); };
  const auto saved = f.call("movie.openSaveFile");
  EXPECT_EQ(saved.result, json({{"canceled", false}, {"movie", movie}}));
  EXPECT_EQ(f.core.calls.back().params["path"], "D:\\movies\\out.emov");
  EXPECT_EQ(f.dialog.saveCalls.back().purpose, "movieSave");

  f.dialog.results.push_back("D:\\movies\\in.emov");
  f.core.replies["movie.importFile"] = [movie](const json&) { return contracts::CoreReply::success({{"movie", movie}}); };
  EXPECT_EQ(f.call("movie.openLoadFile").result, json({{"canceled", false}, {"movie", movie}}));
  EXPECT_EQ(f.core.calls.back().params["path"], "D:\\movies\\in.emov");
  EXPECT_EQ(f.dialog.fileCalls.back().purpose, "movieLoad");
  EXPECT_EQ(f.call("movie.openSaveFile").result, json({{"canceled", true}}));
  EXPECT_EQ(f.call("movie.openLoadFile").result, json({{"canceled", true}}));
}

TEST(MediaHandlers, OpenFloppyInsertsIntoTheRequestedDrive) {
  Fixture f;
  f.dialog.results.push_back("D:\\disks\\a.img");
  f.core.replies["media.floppyInsert"] = [](const json&) { return contracts::CoreReply::success({{"status", {{"drive", 1}}}}); };
  const auto reply = f.call("media.openFloppy", {{"drive", 1}});
  ASSERT_TRUE(reply.ok);
  EXPECT_EQ(reply.result["status"]["drive"], 1);
  EXPECT_EQ(f.core.calls[0].params, json({{"drive", 1}, {"path", "D:\\disks\\a.img"}}));
  EXPECT_EQ(f.dialog.fileCalls[0].purpose, "floppy1") << "每个软驱记住自己的目录";
  EXPECT_EQ(f.call("media.openFloppy", {{"drive", 0}}).result, json({{"canceled", true}}));
  EXPECT_EQ(f.dialog.fileCalls[1].purpose, "floppy0");
}

TEST(MediaHandlers, OpenFloppyAndTapeCheckDroppedFilesByTheirOwnExtensions) {
  Fixture f;
  const auto files = f.dropped.registerFiles({"D:\\d\\a.IMG", "D:\\d\\song.mp3", "D:\\d\\game.nes"});
  EXPECT_TRUE(f.call("media.openFloppy", {{"drive", 0}, {"droppedId", files[0].id}}).ok);
  EXPECT_EQ(f.core.calls.back().params["path"], "D:\\d\\a.IMG");
  EXPECT_EQ(f.call("media.openFloppy", {{"drive", 0}, {"droppedId", files[1].id}}).error.code, "media.droppedNotFound");
  EXPECT_TRUE(f.call("media.openTape", {{"droppedId", files[1].id}}).ok);
  EXPECT_EQ(f.core.calls.back().name, "media.tapeLoad");
  EXPECT_EQ(f.call("media.openTape", {{"droppedId", files[2].id}}).error.code, "media.droppedNotFound");
  EXPECT_TRUE(f.dialog.fileCalls.empty());
}

TEST(MediaHandlers, OpenTapeAndRecordingUseTheirOwnDialogs) {
  Fixture f;
  f.dialog.results.push_back("D:\\tapes\\a.wav");
  f.core.replies["media.tapeLoad"] = [](const json&) { return contracts::CoreReply::success({{"status", {{"state", "loaded"}}}}); };
  EXPECT_EQ(f.call("media.openTape").result["status"]["state"], "loaded");
  EXPECT_EQ(f.dialog.fileCalls[0].purpose, "tape");
  EXPECT_EQ(f.dialog.fileCalls[0].filters.back().extensions, std::vector<std::string>{"*"});

  f.dialog.results.push_back("D:\\tapes\\rec.wav");
  f.core.replies["media.tapeStatus"] = [](const json&) { return contracts::CoreReply::success({{"status", {{"loaded", false}}}}); };
  const auto recording = f.call("media.openTapeRecording");
  ASSERT_TRUE(recording.ok);
  EXPECT_EQ(f.dialog.saveCalls[0].purpose, "tapeRecording");
  EXPECT_EQ(f.core.calls.back().name, "media.tapeRecord");
  EXPECT_EQ(f.core.calls.back().params["path"], "D:\\tapes\\rec.wav");
  EXPECT_EQ(f.call("media.openTapeRecording").result, json({{"canceled", true}}));
}

TEST(MediaHandlers, RecordingOnALoadedTapeSkipsTheDialogAndRecordsOverTheTape) {
  Fixture f;
  f.core.replies["media.tapeStatus"] = [](const json&) { return contracts::CoreReply::success({{"status", {{"loaded", true}}}}); };
  f.core.replies["media.tapeRecord"] = [](const json&) { return contracts::CoreReply::success({{"status", {{"mode", "recording"}}}}); };
  const auto reply = f.call("media.openTapeRecording");
  ASSERT_TRUE(reply.ok);
  EXPECT_EQ(reply.result["status"]["mode"], "recording");
  EXPECT_TRUE(f.dialog.saveCalls.empty()) << "已有磁带时不弹保存窗口";
  EXPECT_EQ(f.core.calls.back().name, "media.tapeRecord");
  EXPECT_FALSE(f.core.calls.back().params.contains("path")) << "没有文件路径：在已有的磁带上录";
  f.core.replies["media.tapeRecord"] = [](const json&) { return contracts::CoreReply::failure("media.tapeNotWritable", "磁带文件不是 WAV"); };
  EXPECT_EQ(f.call("media.openTapeRecording").error.code, "media.tapeNotWritable");
}

TEST(MediaHandlers, OpeningATapeIsRefusedBeforeAnyWindowWhenAPhysicalDeviceIsAttached) {
  Fixture f;
  const auto files = f.dropped.registerFiles({"D:\\d\\song.mp3"});
  f.dialog.results.push_back("D:\\tapes\\a.wav");
  f.core.replies["media.tapeStatus"] = [](const json&) { return contracts::CoreReply::success({{"status", {{"loaded", true}, {"physical", {{"attached", true}}}}}}); };
  const auto opened = f.call("media.openTape");
  EXPECT_FALSE(opened.ok);
  EXPECT_EQ(opened.error.code, "media.physicalAttached");
  EXPECT_NE(opened.error.message.find("磁带机已接入物理设备"), std::string::npos);
  EXPECT_EQ(f.call("media.openTape", {{"droppedId", files[0].id}}).error.code, "media.physicalAttached") << "拖入的文件同样拒绝";
  EXPECT_TRUE(f.dialog.fileCalls.empty()) << "弹出窗口之前就拒绝";
  EXPECT_TRUE(f.dialog.saveCalls.empty());
  for (const auto& call : f.core.calls) {
    EXPECT_EQ(call.name, "media.tapeStatus") << "没有向核心发载入请求";
  }
  f.core.replies["media.tapeStatus"] = [](const json&) { return contracts::CoreReply::success({{"status", {{"loaded", false}, {"physical", {{"attached", false}}}}}}); };
  EXPECT_TRUE(f.call("media.openTape").ok) << "改回虚拟磁带机后照常使用";
}

TEST(MediaHandlers, RecordingWhileAPhysicalDeviceIsAttachedAlwaysAsksForAFileAndSavesTheSoundInput) {
  Fixture f;
  f.core.replies["media.tapeStatus"] = [](const json&) { return contracts::CoreReply::success({{"status", {{"loaded", true}, {"physical", {{"attached", true}}}}}}); };
  f.core.replies["media.tapeRecord"] = [](const json&) { return contracts::CoreReply::success({{"status", {{"physical", {{"attached", true}, {"recording", true}}}}}}); };
  f.dialog.results.push_back("D:\\tapes\\capture.wav");
  const auto reply = f.call("media.openTapeRecording");
  ASSERT_TRUE(reply.ok);
  ASSERT_EQ(f.dialog.saveCalls.size(), 1U) << "即使状态里 loaded 为真也弹保存窗口（那是声音输入已打开，不是磁带）";
  EXPECT_EQ(f.core.calls.back().name, "media.tapeRecord");
  EXPECT_EQ(f.core.calls.back().params["path"], "D:\\tapes\\capture.wav");
  EXPECT_EQ(f.call("media.openTapeRecording").result, json({{"canceled", true}})) << "取消选择不是错误";
}

TEST(FileManagerHandlers, CopyInDroppedTurnsTheIdsIntoPathsForTheCore) {
  Fixture f;
  const auto files = f.dropped.registerFiles({"D:\\in\\game.nes", "D:\\in\\folder"});
  EXPECT_TRUE(f.call("filemanager.copyInDropped", {{"directory", "sub"}, {"droppedIds", {files[0].id, files[1].id}}}).ok);
  EXPECT_EQ(f.core.calls.back().name, "filemanager.copyInFiles");
  EXPECT_EQ(f.core.calls.back().params, json({{"directory", "sub"}, {"paths", {"D:\\in\\game.nes", "D:\\in\\folder"}}}));
  // 空串是目录本身
  EXPECT_TRUE(f.call("filemanager.copyInDropped", {{"directory", ""}, {"droppedIds", {files[0].id}}}).ok);
  EXPECT_EQ(f.core.calls.back().params["directory"], "");
}

TEST(FileManagerHandlers, CopyInDroppedRejectsStaleIdsAndBadParametersWithoutAskingTheCore) {
  Fixture f;
  const auto files = f.dropped.registerFiles({"D:\\in\\game.nes"});
  const std::size_t before = f.core.calls.size();
  EXPECT_EQ(f.call("filemanager.copyInDropped", {{"directory", ""}, {"droppedIds", {999}}}).error.code, "filemanager.droppedNotFound");
  EXPECT_EQ(f.call("filemanager.copyInDropped", {{"droppedIds", {files[0].id}}}).error.code, "core.invalidParams");
  EXPECT_EQ(f.call("filemanager.copyInDropped", {{"directory", ""}, {"droppedIds", json::array()}}).error.code, "core.invalidParams");
  EXPECT_EQ(f.core.calls.size(), before);
}

TEST(FileManagerHandlers, RevealAcceptsAFolderPathFromTheCore) {
  Fixture f;
  f.core.replies["filemanager.imagePath"] = [](const json&) { return contracts::CoreReply::success({{"path", "D:\\disks\\sub"}}); };
  EXPECT_TRUE(f.call("filemanager.revealImage", {{"image", "sub"}}).ok);
  EXPECT_EQ(f.directories.revealed, (std::vector<std::string>{"D:\\disks\\sub"}));
  f.directories.error = "没有权限";
  const auto failed = f.call("filemanager.revealImage", {{"image", "sub"}});
  EXPECT_EQ(failed.error.code, "filemanager.revealUnavailable");
  EXPECT_EQ(failed.error.message, "无法在文件资源管理器中显示：没有权限");
}

TEST(FileManagerHandlers, CartridgeInfoResolvesThePathAndForwardsToParseHeader) {
  Fixture f;
  f.core.replies["filemanager.imagePath"] = [](const json&) { return contracts::CoreReply::success({{"path", "D:\\disks\\game.nes"}}); };
  f.core.replies["cartridges.parseHeader"] = [](const json&) {
    const json header = {{"mapper", 0}, {"variant", 0}, {"prgSize", 16384}, {"fileSize", 16400}, {"crc32File", "11223344"}, {"crc32Prg", "AABBCCDD"}};
    return contracts::CoreReply::success({{"header", header}, {"package", false}});
  };
  const auto reply = f.call("filemanager.cartridgeInfo", {{"file", "game.nes"}});
  EXPECT_TRUE(reply.ok);
  EXPECT_EQ(reply.result["header"]["fileSize"], 16400);
  EXPECT_EQ(f.core.calls.back().name, "cartridges.parseHeader");
  EXPECT_EQ(f.core.calls.back().params, json({{"path", "D:\\disks\\game.nes"}}));
  // 解析失败原样返回
  f.core.replies["cartridges.parseHeader"] = [](const json&) { return contracts::CoreReply::failure("cartridges.notInes", "不是 NES 文件"); };
  EXPECT_EQ(f.call("filemanager.cartridgeInfo", {{"file", "bad.nes"}}).error.code, "cartridges.notInes");
}

TEST(PreferenceHandlers, PickDirectoryReturnsThePathOrCanceled) {
  Fixture f;
  f.dialog.results.push_back("D:\\out");
  EXPECT_EQ(f.call("preferences.pickDirectory", {{"id", "printer.outputDirectory"}}).result, json({{"canceled", false}, {"path", "D:\\out"}}));
  EXPECT_EQ(f.dialog.directoryCalls[0].purpose, "folderprinteroutputDirectory") << "每个设置项的按钮记住自己的目录";
  EXPECT_EQ(f.call("preferences.pickDirectory", {{"id", "other.path"}}).result, json({{"canceled", true}}));
  EXPECT_EQ(f.dialog.directoryCalls[1].purpose, "folderotherpath");
}

TEST(SystemHandlers, LogDirectoryAndHelpReportFailuresWithTheModuleCodes) {
  Fixture f;
  EXPECT_TRUE(f.call("system.openLogDirectory").ok);
  f.logDirectory.error = "没有权限";
  const auto log = f.call("system.openLogDirectory");
  EXPECT_EQ(log.error.code, "system.logDirectoryUnavailable");
  EXPECT_EQ(log.error.message, "无法打开日志目录：没有权限");

  EXPECT_TRUE(f.call("system.openHelp").ok);
  EXPECT_TRUE(f.call("system.openHelp", {{"page", "changelog"}}).ok);
  ASSERT_EQ(f.help.pages.size(), 2u);
  EXPECT_FALSE(f.help.pages[0]);
  EXPECT_EQ(f.help.pages[1], "changelog");
  f.help.error = "浏览器过旧";
  EXPECT_EQ(f.call("system.openHelp").error.code, "system.helpUnavailable");
}

TEST(SystemHandlers, UpdateStatusCheckAndInstall) {
  Fixture f;
  f.updater.current = {"ready", std::string("1.2.0"), std::nullopt};
  EXPECT_EQ(f.call("system.updateStatus").result, json({{"status", {{"state", "ready"}, {"version", "1.2.0"}}}}));
  f.updater.current = {"downloading", std::nullopt, std::nullopt, 0.5};
  EXPECT_EQ(f.call("system.updateStatus").result, json({{"status", {{"state", "downloading"}, {"progress", 0.5}}}}));
  f.updater.current = {"ready", std::string("1.2.0"), std::nullopt};
  const auto checked = f.call("system.checkUpdate");
  EXPECT_EQ(f.updater.checks, 1);
  EXPECT_EQ(checked.result["status"]["state"], "checking");
  EXPECT_EQ(f.call("system.installUpdate").error.code, "system.updateNotReady");
  f.updater.installResult = true;
  EXPECT_TRUE(f.call("system.installUpdate").ok);
}

}  // namespace
