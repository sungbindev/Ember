/*
 * ------------------------------------------------------------------------
 * 名称：cartridge-manager-test.cpp
 * 说明：卡带服务的测试：从磁盘加载 NES 文件并运行、powerOn 与 resume 参数、
 *       cartridges.loaded 事件、取出与卡带信息、各种错误路径（文件不存在、不是普通文件、
 *       不是 iNES、被截断、没有匹配的插件、文件太大）及失败时原有卡带保持不变；
 *       .enes 游戏包只用包内插件开机，导出游戏包写出 NES 与开机插件。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-14
 * 备注：用真实的运行服务、nrom 插件与磁盘文件读取；文件写在临时目录里。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <string>

#include "../support/runtime-test-support.hpp"
#include "../support/real-rom-support.hpp"
#include "bootstrap/hardware/hardware-catalog.hpp"
#include "bootstrap/machines/machine-catalog.hpp"
#include "contracts/cartridges/cartridge-error.hpp"
#include "infra/cartridges/disk-cartridge-file-reader.hpp"
#include "infra/cartridges/disk-cartridge-file-writer.hpp"
#include "infra/cartridges/enes-package.hpp"
#include "logic/cartridges/cartridge-manager.hpp"
#include "contracts/machines/known-roms.hpp"
#include "logic/runtime/simulation-runtime.hpp"
#include "shared/errors/core-error.hpp"
#include "shared/hash/crc32.hpp"

namespace {

namespace api = ember::contracts::cartridges;
using ember::test::SyncEventSink;
using ember::test::waitFor;

/** 路径的 UTF-8 文本。 */
std::string utf8(const std::filesystem::path& path) {
  const auto text = path.u8string();
  return std::string(text.begin(), text.end());
}

/** 真实的卡带服务加运行服务，卡带文件写在临时目录。 */
struct Rig {
  Rig() {
    registry = std::make_shared<ember::infra::mappers::PluginRegistry>(ember::test::fcRegistryOptions());
    registry->installPackage(ember::test::officialPluginPackage("nrom"));
    ember::logic::runtime::SimulationRuntimeOptions options;
    options.machines = std::make_shared<ember::bootstrap::MachineCatalog>(std::make_shared<ember::bootstrap::hardware::StandardHardwareCatalog>());
    options.mappers = registry;
    options.frames = frames;
    options.events = events;
    options.errors = std::make_shared<ember::test::RecordingErrorLog>();
    options.framesPerSecond = 0;
    runtime = std::make_shared<ember::logic::runtime::SimulationRuntime>(std::move(options));
    auto machineRom = [](std::uint32_t crc32) -> std::optional<std::string> {
      if (!ember::contracts::machines::findKnownRom(crc32)) return std::nullopt;
      return ember::contracts::machines::romLabel(crc32, std::string());
    };
    manager = std::make_unique<ember::logic::cartridges::CartridgeManager>(
        std::make_shared<ember::infra::cartridges::DiskCartridgeFileReader>(), std::make_shared<ember::infra::cartridges::DiskCartridgeFileWriter>(),
        std::make_shared<ember::infra::cartridges::EnesPackageCodec>(), std::make_shared<ember::logic::cartridges::InesCartridgeLoader>(registry), registry, runtime,
        events, machineRom);
  }

  /** 把 NES 与插件包打成 .enes 写到临时目录，返回路径（UTF-8）。 */
  [[nodiscard]] std::string writeEnes(const std::string& name, const std::vector<std::uint8_t>& nes, const std::vector<std::uint8_t>& emap) const {
    const auto toText = [](const std::vector<std::uint8_t>& bytes) { return std::string(bytes.begin(), bytes.end()); };
    return write(name, ember::test::makeEmap({{"game.nes", toText(nes)}, {"plugin.emap", toText(emap)}}));
  }

  /** 把 NES 文件写到临时目录，返回它的路径（UTF-8）。 */
  [[nodiscard]] std::string write(const std::string& name, const std::vector<std::uint8_t>& bytes) const { return utf8(dir.write(name, bytes)); }

  [[nodiscard]] static std::vector<std::uint8_t> idleRom(unsigned mapper = 0) {
    ember::test::Assembler main(0x8000);
    main.jmpSelf();
    return ember::test::makeInesFile(main.bytes(), mapper);
  }

  ember::test::TempDir dir;
  std::shared_ptr<ember::infra::mappers::PluginRegistry> registry;
  std::shared_ptr<ember::test::FrameCapture> frames = std::make_shared<ember::test::FrameCapture>();
  std::shared_ptr<SyncEventSink> events = std::make_shared<SyncEventSink>();
  std::shared_ptr<ember::logic::runtime::SimulationRuntime> runtime;
  std::unique_ptr<ember::logic::cartridges::CartridgeManager> manager;
};

api::CartridgesLoadParams loadParams(const std::string& path, std::optional<bool> powerOn = std::nullopt, std::optional<bool> resume = std::nullopt) {
  api::CartridgesLoadParams params;
  params.path = path;
  params.powerOn = powerOn;
  params.resume = resume;
  return params;
}

/** 调用并取出错误码；没有抛出时返回空串。 */
template <typename Function>
std::string errorCodeOf(Function&& call) {
  try {
    call();
  } catch (const ember::shared::CoreError& error) {
    return error.code();
  }
  return {};
}

TEST(CartridgeManager, LoadsAFileFromDiskPowersOnAndRuns) {
  Rig rig;
  const auto path = rig.write("idle.nes", Rig::idleRom());
  const auto result = rig.manager->load(loadParams(path));
  EXPECT_EQ(result.cartridge.path, path);
  EXPECT_EQ(result.cartridge.pluginId, "nrom");
  EXPECT_EQ(result.cartridge.mapper, 0);
  EXPECT_EQ(result.state.power, "on");
  EXPECT_EQ(result.state.mode, "running");
  ASSERT_TRUE(waitFor([&] { return rig.frames->count() >= 5; }));

  const auto loaded = rig.events->last("cartridges.loaded");
  EXPECT_EQ(loaded["cartridge"]["path"], path);
  EXPECT_EQ(loaded["cartridge"]["pluginId"], "nrom");
  EXPECT_EQ(rig.events->count("cartridges.loaded"), 1);

  const auto info = rig.manager->info();
  EXPECT_EQ(info.cartridge.path, path);
  EXPECT_EQ(info.cartridge.pluginName, "NROM");
  EXPECT_EQ(info.cartridge.pluginVersion, "1.0.0");
  EXPECT_EQ(info.cartridge.storage.size(), 3U);
  EXPECT_EQ(rig.runtime->status().cartridge->path, path);
}

TEST(CartridgeManager, LoadsFilesWithNonAsciiPaths) {
  Rig rig;
  const auto file = rig.dir.path() / std::filesystem::path(u8"超级卡带 测试.nes");
  const auto bytes = Rig::idleRom();
  std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  const auto path = utf8(file);
  const auto result = rig.manager->load(loadParams(path));
  EXPECT_EQ(result.cartridge.path, path);
}

TEST(CartridgeManager, PowerOnAndResumeParametersControlTheStateAfterLoading) {
  Rig rig;
  const auto path = rig.write("idle.nes", Rig::idleRom());
  const auto off = rig.manager->load(loadParams(path, false));
  EXPECT_EQ(off.state.power, "off");
  EXPECT_EQ(off.state.mode, "paused");
  const auto paused = rig.manager->load(loadParams(path, true, false));
  EXPECT_EQ(paused.state.power, "on");
  EXPECT_EQ(paused.state.mode, "paused");
  const auto running = rig.manager->load(loadParams(path, true, true));
  EXPECT_EQ(running.state.mode, "running");
  EXPECT_EQ(rig.events->count("cartridges.loaded"), 3);
}

TEST(CartridgeManager, EjectingEmptiesTheSlotAndInfoReportsIt) {
  Rig rig;
  EXPECT_EQ(errorCodeOf([&] { static_cast<void>(rig.manager->info()); }), api::ERROR_EMPTY);
  EXPECT_EQ(rig.manager->eject().state.power, "off");  /* 空槽取出没有效果 */

  rig.manager->load(loadParams(rig.write("idle.nes", Rig::idleRom())));
  const auto ejected = rig.manager->eject();
  EXPECT_EQ(ejected.state.power, "off");
  EXPECT_EQ(ejected.state.mode, "paused");
  EXPECT_EQ(errorCodeOf([&] { static_cast<void>(rig.manager->info()); }), api::ERROR_EMPTY);
  EXPECT_FALSE(rig.runtime->status().cartridge.has_value());
}

TEST(CartridgeManager, FailedLoadsReportTheReasonAndKeepTheCurrentCartridge) {
  Rig rig;
  const auto good = rig.write("good.nes", Rig::idleRom());
  rig.manager->load(loadParams(good));
  ASSERT_TRUE(waitFor([&] { return rig.frames->count() >= 3; }));

  EXPECT_EQ(errorCodeOf([&] { rig.manager->load(loadParams(utf8(rig.dir.path() / "does-not-exist.nes"))); }), api::ERROR_FILE_NOT_FOUND);
  EXPECT_EQ(errorCodeOf([&] { rig.manager->load(loadParams(utf8(rig.dir.path()))); }), api::ERROR_FILE_UNREADABLE);

  EXPECT_EQ(errorCodeOf([&] { rig.manager->load(loadParams(rig.write("not-nes.nes", {'M', 'Z', 0x90, 0, 3, 0, 0, 0, 4, 0, 0, 0, 0xFF, 0xFF, 0, 0}))); }), api::ERROR_NOT_INES);
  EXPECT_EQ(errorCodeOf([&] { rig.manager->load(loadParams(rig.write("empty.nes", {}))); }), api::ERROR_NOT_INES);

  auto truncated = Rig::idleRom();
  truncated.resize(100);
  EXPECT_EQ(errorCodeOf([&] { rig.manager->load(loadParams(rig.write("short.nes", truncated))); }), api::ERROR_TRUNCATED);

  /* mapper 4 没有插件。 */
  EXPECT_EQ(errorCodeOf([&] { rig.manager->load(loadParams(rig.write("mmc3.nes", Rig::idleRom(4)))); }), "mappers.noMatch");

  /* 失败都没有改动正在运行的卡带，也没有发多余的事件。 */
  EXPECT_EQ(rig.runtime->status().cartridge->path, good);
  EXPECT_EQ(rig.runtime->status().mode, "running");
  EXPECT_EQ(rig.events->count("cartridges.loaded"), 1);
}

TEST(CartridgeManager, FilesTooLargeToBeCartridgesAreRejectedWithoutReadingThem) {
  Rig rig;
  const auto path = rig.write("big.nes", {'N', 'E', 'S', 0x1A});
  std::filesystem::resize_file(std::filesystem::path(std::u8string(path.begin(), path.end())), ember::infra::cartridges::DiskCartridgeFileReader::MAX_FILE_SIZE + 1);
  EXPECT_EQ(errorCodeOf([&] { rig.manager->load(loadParams(path)); }), api::ERROR_UNSUPPORTED_FORMAT);
}

TEST(CartridgeManager, EnesPackageBootsWithItsBundledPluginInsteadOfInstalledOnes) {
  Rig rig;
  /* mapper 3 没有安装插件，包里的 test-cnrom 随包临时生效。 */
  const auto nes = Rig::idleRom(3);
  const auto emap = ember::test::testPluginPackage("cnrom");
  const auto path = rig.writeEnes("game.enes", nes, emap);
  const auto result = rig.manager->load(loadParams(path));
  EXPECT_EQ(result.cartridge.path, path);
  EXPECT_EQ(result.cartridge.pluginId, "test-cnrom");
  EXPECT_EQ(result.state.power, "on");
  EXPECT_EQ(result.state.mode, "running");
  ASSERT_TRUE(waitFor([&] { return rig.frames->count() >= 5; }));
  /* 包内插件不进插件列表；同样的 NES 当普通文件加载仍因没有插件失败。 */
  EXPECT_EQ(rig.registry->list().plugins.size(), 1U);
  EXPECT_EQ(errorCodeOf([&] { rig.manager->load(loadParams(rig.write("plain.nes", nes))); }), "mappers.noMatch");
}

TEST(CartridgeManager, EnesPackageWithAMismatchedPluginFailsWithoutFallingBackToInstalledOnes) {
  Rig rig;
  /* 包里是 nrom（只匹配 mapper 0），NES 是 mapper 4：报错，不回退到已安装的插件。 */
  const auto path = rig.writeEnes("bad.enes", Rig::idleRom(4), ember::test::officialPluginPackage("nrom"));
  EXPECT_EQ(errorCodeOf([&] { rig.manager->load(loadParams(path)); }), "mappers.noMatch");
  EXPECT_FALSE(rig.runtime->status().cartridge.has_value());
}

TEST(CartridgeManager, InvalidEnesPackageIsRejected) {
  Rig rig;
  const auto path = rig.write("broken.enes", {'M', 'Z', 0x90, 0});
  EXPECT_EQ(errorCodeOf([&] { rig.manager->load(loadParams(path)); }), api::ERROR_INVALID_PACKAGE);
}

TEST(CartridgeManager, ExportPackageWritesTheNesAndTheBootPlugin) {
  Rig rig;
  const auto nes = Rig::idleRom();
  const auto path = rig.write("idle.nes", nes);
  rig.manager->load(loadParams(path));
  const auto target = utf8(rig.dir.path() / "exported.enes");
  api::CartridgesExportPackageParams params;
  params.path = target;
  rig.manager->exportPackage(params);

  const ember::infra::cartridges::EnesPackageCodec codec;
  const auto package = codec.read(ember::test::readBinaryFile(target));
  EXPECT_EQ(package.nesName, "idle.nes");
  EXPECT_EQ(package.nes, nes);
  EXPECT_EQ(package.emapName, "nrom.emap");
  EXPECT_EQ(package.emap, ember::test::officialPluginPackage("nrom"));
  /* 导出的包再加载能同样运行。 */
  const auto reloaded = rig.manager->load(loadParams(target));
  EXPECT_EQ(reloaded.cartridge.pluginId, "nrom");
  EXPECT_EQ(reloaded.state.mode, "running");
}

TEST(CartridgeManager, ExportPackageFromAnEnesLoadKeepsBothFilesUnchanged) {
  Rig rig;
  const auto nes = Rig::idleRom(3);
  const auto emap = ember::test::testPluginPackage("cnrom");
  rig.manager->load(loadParams(rig.writeEnes("game.enes", nes, emap)));
  const auto target = utf8(rig.dir.path() / "again.enes");
  api::CartridgesExportPackageParams params;
  params.path = target;
  rig.manager->exportPackage(params);
  const ember::infra::cartridges::EnesPackageCodec codec;
  const auto package = codec.read(ember::test::readBinaryFile(target));
  EXPECT_EQ(package.nesName, "game.nes");
  EXPECT_EQ(package.nes, nes);
  EXPECT_EQ(package.emapName, "plugin.emap");
  EXPECT_EQ(package.emap, emap);
}

TEST(CartridgeManager, ExportPackageNeedsACartridgeAndEjectClearsIt) {
  Rig rig;
  api::CartridgesExportPackageParams params;
  params.path = utf8(rig.dir.path() / "out.enes");
  EXPECT_EQ(errorCodeOf([&] { rig.manager->exportPackage(params); }), api::ERROR_EMPTY);
  rig.manager->load(loadParams(rig.write("idle.nes", Rig::idleRom())));
  rig.manager->eject();
  EXPECT_EQ(errorCodeOf([&] { rig.manager->exportPackage(params); }), api::ERROR_EMPTY);
}

TEST(CartridgeManager, BbkYuyin2BiosNesIsRecognizedAndRejectedWithAPointerToTheMachineList) {
  const auto bios = ember::test::readReferenceFile("study_roms/步步高/语音二号/BBK 语音二号.nes");
  if (bios.empty()) GTEST_SKIP() << "没有找到步步高语音二号主 ROM 的 NES";
  Rig rig;
  const auto path = rig.write("bbkyuyin2.nes", bios);
  try {
    static_cast<void>(rig.manager->load(loadParams(path)));
    FAIL() << "整机主 ROM 不应走卡带路线";
  } catch (const ember::shared::CoreError& error) {
    EXPECT_EQ(error.code(), api::ERROR_MACHINE_ROM);
    EXPECT_NE(std::string(error.what()).find("语音二号"), std::string::npos);
  }
  EXPECT_EQ(rig.events->count("cartridges.loaded"), 0);
  EXPECT_FALSE(rig.runtime->status().cartridge.has_value());
}

/** 8 位大写十六进制（与卡带服务里的写法一致）。 */
std::string crcText(std::uint32_t value) {
  char buffer[9];
  std::snprintf(buffer, sizeof(buffer), "%08X", value);
  return buffer;
}

TEST(CartridgeManager, ParseHeaderReportsTheHeaderAndTheWholeFileChecksum) {
  Rig rig;
  const auto rom = Rig::idleRom();
  const auto path = rig.write("idle.nes", rom);
  api::CartridgesParseHeaderParams params;
  params.path = path;
  const auto result = rig.manager->parseHeader(params);
  EXPECT_FALSE(result.package);
  EXPECT_EQ(result.header.path, path);
  EXPECT_EQ(result.header.mapper, 0);
  EXPECT_EQ(result.header.prgSize, 16384);
  EXPECT_EQ(result.header.chrSize, 0);
  EXPECT_EQ(result.header.fileSize, static_cast<std::int64_t>(rom.size()));
  EXPECT_EQ(result.header.crc32File, crcText(ember::shared::crc32(rom)));
  EXPECT_EQ(result.header.crc32Prg, result.header.crc32All); /* 没有 CHR-ROM */
  ASSERT_TRUE(result.match.has_value());
  EXPECT_EQ(result.match->pluginId, "nrom");
  EXPECT_FALSE(result.matchError.has_value());
  /* 预览不装配、不改变卡槽。 */
  EXPECT_FALSE(rig.runtime->status().cartridge.has_value());
  EXPECT_EQ(rig.events->count("cartridges.loaded"), 0);
}

TEST(CartridgeManager, ParseHeaderReadsAnEnesPackageAndPreviewsItsBundledPlugin) {
  Rig rig;
  /* mapper 3 没有安装插件，包里的 test-cnrom 随包预览生效。 */
  const auto nes = Rig::idleRom(3);
  const auto emap = ember::test::testPluginPackage("cnrom");
  const auto zip = ember::test::makeEmap({{"game.nes", std::string(nes.begin(), nes.end())}, {"plugin.emap", std::string(emap.begin(), emap.end())}});
  const auto path = rig.write("game.enes", zip);
  api::CartridgesParseHeaderParams params;
  params.path = path;
  const auto result = rig.manager->parseHeader(params);
  EXPECT_TRUE(result.package);
  EXPECT_EQ(result.header.mapper, 3);
  EXPECT_EQ(result.header.fileSize, static_cast<std::int64_t>(zip.size()));
  EXPECT_EQ(result.header.crc32File, crcText(ember::shared::crc32(zip)));
  ASSERT_TRUE(result.match.has_value());
  EXPECT_EQ(result.match->pluginId, "test-cnrom");
  EXPECT_FALSE(result.matchError.has_value());
  EXPECT_FALSE(rig.runtime->status().cartridge.has_value());
}

TEST(CartridgeManager, ParseHeaderReportsAMatchFailureWithoutFailingTheRequest) {
  Rig rig;
  const auto path = rig.write("unknown.nes", Rig::idleRom(4));
  api::CartridgesParseHeaderParams params;
  params.path = path;
  const auto result = rig.manager->parseHeader(params);
  EXPECT_FALSE(result.package);
  EXPECT_EQ(result.header.mapper, 4);
  EXPECT_FALSE(result.match.has_value());
  ASSERT_TRUE(result.matchError.has_value());
  EXPECT_EQ(result.matchError->code, "mappers.noMatch");
}

TEST(CartridgeManager, ParseHeaderRejectsAnInvalidEnesPackage) {
  Rig rig;
  const auto path = rig.write("broken.enes", {'M', 'Z', 0x90, 0});
  api::CartridgesParseHeaderParams params;
  params.path = path;
  EXPECT_EQ(errorCodeOf([&] { static_cast<void>(rig.manager->parseHeader(params)); }), api::ERROR_INVALID_PACKAGE);
}

}  /* namespace */
