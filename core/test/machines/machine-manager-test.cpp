/*
 * ------------------------------------------------------------------------
 * 名称：machine-manager-test.cpp
 * 说明：机型服务的测试：机型清单、添加与替换 ROM（含文件校验与失败时原有的保持不变）、从目录添加、
 *       多个 ROM 版本的列出与选用、ROM 版本、移除（只取消选择）、启动时清理机型不再支持的 ROM、machines.changed 事件、整机机型开机（含各种错误）、
 *       用指定文件开机（不保存、通电与硬复位沿用）与开机后的运行状态。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-21
 * 备注：用真实的运行服务、sb2000 主机与磁盘上的 ROM 存取；
 *       合成的 ROM 是不带文件头的纯 bin（复位向量指向一个原地跳转的小程序），写在临时目录里；
 *       “从目录添加”与版本的用例用仓库 ember-roms 里的真实 ROM（按内容的校验值认机型），
 *       文件不存在时跳过。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "../support/real-rom-support.hpp"
#include "../support/runtime-test-support.hpp"
#include "bootstrap/hardware/hardware-catalog.hpp"
#include "bootstrap/machines/machine-catalog.hpp"
#include "contracts/machines/machines-error.hpp"
#include "contracts/machines/known-roms.hpp"
#include "infra/machines/disk-rom-storage.hpp"
#include "logic/machines/machine-manager.hpp"
#include "logic/runtime/simulation-runtime.hpp"
#include "shared/errors/core-error.hpp"

namespace {

namespace api = ember::contracts::machines;
using ember::test::SyncEventSink;
using ember::test::waitFor;

/**
 * 合成的 ROM：prgUnits 个 16KB，复位向量指向 $C000，
 * 那里是一条原地跳转（32 个单位是 sb2000 的 512KB，64 个是 sb97 与裕兴的 1024KB）。
 */
std::vector<std::uint8_t> romFile(std::size_t prgUnits = 32) {
  std::vector<std::uint8_t> file(prgUnits * 16 * 1024, 0xEA);
  if (prgUnits == 32) {
    file[0x7FFC] = 0x00;
    file[0x7FFD] = 0xC0;
    file[0x4000] = 0x4C;  /* JMP $C000 */
    file[0x4001] = 0x00;
    file[0x4002] = 0xC0;
  } else if (prgUnits == 64) {
    /* sb97：第 0 页固定在 $C000，复位向量和原地跳转都在这一页。 */
    file[0x3FFC] = 0x00;
    file[0x3FFD] = 0xC0;
    file[0x0000] = 0x4C;  /* JMP $C000 */
    file[0x0001] = 0x00;
    file[0x0002] = 0xC0;
  }
  return file;
}

/** 真实的 ROM 文件；仓库里没有时为空。 */
std::vector<std::uint8_t> realRom(const std::string& name) { return ember::test::readMachineRom(name); }

/** 真实的机型服务加运行服务，ROM 保存在临时目录。 */
struct Rig {
  Rig() {
    registry = std::make_shared<ember::infra::mappers::PluginRegistry>(ember::test::fcRegistryOptions());
    ember::logic::runtime::SimulationRuntimeOptions options;
    options.machines = std::make_shared<ember::bootstrap::MachineCatalog>(std::make_shared<ember::bootstrap::hardware::StandardHardwareCatalog>());
    options.mappers = registry;
    options.frames = frames;
    options.events = events;
    options.errors = std::make_shared<ember::test::RecordingErrorLog>();
    options.framesPerSecond = 0;
    runtime = std::make_shared<ember::logic::runtime::SimulationRuntime>(std::move(options));
    storage = std::make_shared<ember::infra::machines::DiskRomStorage>(dir.path() / "roms");
    manager = std::make_unique<ember::logic::machines::MachineManager>(storage, runtime, events);
  }

  /** 把文件写到临时目录，返回路径（UTF-8）。 */
  [[nodiscard]] std::string write(const std::string& name, const std::vector<std::uint8_t>& bytes) const {
    const auto text = dir.write(name, bytes).u8string();
    return std::string(text.begin(), text.end());
  }

  /** 与 write 相同，不需要路径时用。 */
  void put(const std::string& name, const std::vector<std::uint8_t>& bytes) const { static_cast<void>(write(name, bytes)); }

  /** 临时目录里放 ROM 的子目录（UTF-8）。 */
  [[nodiscard]] std::string packDirectory() const {
    const auto text = (dir.path() / "pack").u8string();
    return std::string(text.begin(), text.end());
  }

  [[nodiscard]] api::MachineInfo find(const std::string& id) const {
    for (const auto& item : manager->list().machines) {
      if (item.id == id) return item;
    }
    throw std::runtime_error("清单里没有 " + id);
  }

  api::MachinesSetRomParams setParams(const std::string& machine, const std::string& path) const {
    api::MachinesSetRomParams params;
    params.machine = machine;
    params.path = path;
    return params;
  }

  api::MachinesSetRomsParams setRomsParams() const {
    api::MachinesSetRomsParams params;
    params.path = packDirectory();
    return params;
  }

  ember::test::TempDir dir;
  std::shared_ptr<ember::infra::mappers::PluginRegistry> registry;
  std::shared_ptr<ember::test::FrameCapture> frames = std::make_shared<ember::test::FrameCapture>();
  std::shared_ptr<SyncEventSink> events = std::make_shared<SyncEventSink>();
  std::shared_ptr<ember::logic::runtime::SimulationRuntime> runtime;
  std::shared_ptr<ember::infra::machines::DiskRomStorage> storage;
  std::unique_ptr<ember::logic::machines::MachineManager> manager;
};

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

/** 被跳过的文件对应的原因；没有时为空串。 */
std::string skippedReason(const api::MachinesSetRomsResult& result, const std::string& fileName) {
  for (const auto& item : result.skipped) {
    if (item.fileName == fileName) return item.reason;
  }
  return {};
}

TEST(MachineManager, ListsTheThirtyFiveMachinesInFixedOrder) {
  Rig rig;
  const auto machines = rig.manager->list().machines;
  ASSERT_EQ(machines.size(), 35U);
  const char* ids[] = {"fc", "plq", "qls", "sb97", "sb2000", "bbkyuyin2", "bbg1", "bbg98", "pec586", "pec686f", "pec9388", "pec9588", "yuxingbs2", "yuxing486", "yuxing586", "yuxingc", "yuxingd", "yuxing98", "yuxingf", "bungv10a", "bungv15a", "bungkw2000", "bungkw3000", "bt686", "bt040", "lingtong32k", "lingtong", "bit79", "cec1", "cece", "cec2000", "apple2", "apple2plus", "apple2e", "apple2ee"};
  for (std::size_t index = 0; index < machines.size(); ++index) EXPECT_EQ(machines[index].id, ids[index]);
  EXPECT_EQ(machines[1].name, "声像卡 普里奇") << "声像卡紧跟经典 FC";
  EXPECT_EQ(machines[2].name, "声像卡 奇老师");
  EXPECT_EQ(machines[3].name, "小霸王 SB97");
  EXPECT_EQ(machines[4].name, "小霸王 SB2000");
  EXPECT_EQ(machines[5].name, "步步高 语音二号");
  EXPECT_EQ(machines[8].name, "金字塔 PEC-586");
  EXPECT_EQ(machines[9].name, "金字塔 PEC-686F");
  EXPECT_EQ(machines[10].name, "金字塔 PEC-9388");
  EXPECT_EQ(machines[11].name, "金字塔 PEC-9588");
  EXPECT_EQ(machines[12].name, "裕兴 BS-2（2合1）");
  EXPECT_EQ(machines[13].name, "裕兴 486");
  EXPECT_EQ(machines[14].name, "裕兴 586");
  EXPECT_EQ(machines[15].name, "裕兴 C 型");
  EXPECT_EQ(machines[16].name, "裕兴 D 型");
  EXPECT_EQ(machines[17].name, "裕兴 98 型");
  EXPECT_EQ(machines[18].name, "裕兴 F 型");
  EXPECT_EQ(machines[19].name, "邦谷 V1.0a");
  EXPECT_EQ(machines[20].name, "邦谷 V1.5a");
  EXPECT_EQ(machines[21].name, "邦谷 KW2000");
  EXPECT_EQ(machines[22].name, "邦谷 KW3000");
  EXPECT_EQ(machines[23].name, "八通 BT-686");
  EXPECT_EQ(machines[24].name, "八通 BT040");
  EXPECT_EQ(machines[25].name, "灵童 SMART-128B（32K）");
  EXPECT_EQ(machines[26].name, "灵童 SMART-128B");
  EXPECT_EQ(machines[27].name, "普泽 Bit 79");
  EXPECT_EQ(machines[28].name, "中华机 CEC-I");
  EXPECT_EQ(machines[29].name, "中华机 CEC-E");
  EXPECT_EQ(machines[30].name, "中华机 CEC-2000");
  EXPECT_EQ(machines[31].name, "苹果 II");
  EXPECT_EQ(machines[32].name, "苹果 II+");
  for (std::size_t index = 1; index < machines.size(); ++index) {
    EXPECT_TRUE(machines[index].needsRom) << ids[index];
    EXPECT_TRUE(machines[index].supported) << ids[index];
  }
  EXPECT_FALSE(machines[0].needsRom);
  EXPECT_TRUE(machines[0].supported);
  EXPECT_FALSE(machines[1].firstFloppy) << "声像卡没有软驱";
  EXPECT_FALSE(machines[2].firstFloppy);
  EXPECT_FALSE(machines[4].rom.has_value());
}

TEST(MachineManager, SettingARomKeepsItAndPublishesAChange) {
  Rig rig;
  const auto path = rig.write("SB2K_ROM.rom", romFile());
  const auto result = rig.manager->setRom(rig.setParams("sb2000", path));
  ASSERT_TRUE(result.machine.rom.has_value());
  EXPECT_EQ(result.machine.rom->fileName, "SB2K_ROM.rom");
  EXPECT_EQ(result.machine.rom->size, static_cast<std::int64_t>(512 * 1024));
  EXPECT_EQ(result.machine.rom->label, "SB2K_ROM.rom") << "认不出的 ROM 显示文件名";
  EXPECT_EQ(rig.events->count("machines.changed"), 1);
  EXPECT_EQ(rig.events->last("machines.changed")["machine"], "sb2000");
  EXPECT_TRUE(rig.find("sb2000").rom.has_value());
  EXPECT_TRUE(std::filesystem::exists(rig.dir.path() / "roms" / "sb2000" / "SB2K_ROM.rom"));
}

TEST(MachineManager, ReplacingARomKeepsTheOldFileAsAnotherVersion) {
  Rig rig;
  rig.manager->setRom(rig.setParams("sb2000", rig.write("first.rom", romFile())));
  rig.manager->setRom(rig.setParams("sb2000", rig.write("second.rom", romFile())));
  EXPECT_EQ(rig.find("sb2000").rom->fileName, "second.rom");
  EXPECT_TRUE(std::filesystem::exists(rig.dir.path() / "roms" / "sb2000" / "first.rom"));
  EXPECT_EQ(rig.events->count("machines.changed"), 2);
}

TEST(MachineManager, ListingRomsShowsEveryVersionAndMarksTheSelectedOne) {
  Rig rig;
  api::MachinesListRomsParams params;
  params.machine = "sb2000";
  EXPECT_TRUE(rig.manager->listRoms(params).versions.empty());
  rig.manager->setRom(rig.setParams("sb2000", rig.write("b.rom", romFile())));
  rig.manager->setRom(rig.setParams("sb2000", rig.write("a.rom", romFile())));
  const auto versions = rig.manager->listRoms(params).versions;
  ASSERT_EQ(versions.size(), 2U);
  EXPECT_EQ(versions[0].fileName, "a.rom") << "按文件名排序";
  EXPECT_TRUE(versions[0].selected);
  EXPECT_EQ(versions[0].size, static_cast<std::int64_t>(512 * 1024));
  EXPECT_EQ(versions[1].fileName, "b.rom");
  EXPECT_FALSE(versions[1].selected);
  params.machine = "fc";
  EXPECT_EQ(errorCodeOf([&] { static_cast<void>(rig.manager->listRoms(params)); }), api::ERROR_ROM_NOT_NEEDED);
  params.machine = "nope";
  EXPECT_EQ(errorCodeOf([&] { static_cast<void>(rig.manager->listRoms(params)); }), api::ERROR_NOT_FOUND);
}

TEST(MachineManager, SelectingAVersionOnlyChangesTheChoiceAndBootsWithIt) {
  Rig rig;
  rig.manager->setRom(rig.setParams("sb2000", rig.write("first.rom", romFile())));
  rig.manager->setRom(rig.setParams("sb2000", rig.write("second.rom", romFile())));
  api::MachinesSelectRomParams params;
  params.machine = "sb2000";
  params.fileName = "first.rom";
  const auto result = rig.manager->selectRom(params);
  EXPECT_EQ(result.machine.rom->fileName, "first.rom");
  EXPECT_EQ(rig.events->count("machines.changed"), 3);
  rig.manager->selectRom(params);
  EXPECT_EQ(rig.events->count("machines.changed"), 3) << "选择没有变化时不发事件";
  EXPECT_TRUE(std::filesystem::exists(rig.dir.path() / "roms" / "sb2000" / "second.rom"));
  api::MachinesBootParams boot;
  boot.machine = "sb2000";
  rig.manager->boot(boot);
  ASSERT_TRUE(waitFor([&] { return rig.frames->count() >= 5; }));
  EXPECT_EQ(rig.runtime->status().romLabel, "first.rom");
}

TEST(MachineManager, SelectingAVersionRejectsBadInput) {
  Rig rig;
  rig.manager->setRom(rig.setParams("sb2000", rig.write("good.rom", romFile())));
  api::MachinesSelectRomParams params;
  params.machine = "sb2000";
  params.fileName = "missing.rom";
  EXPECT_EQ(errorCodeOf([&] { rig.manager->selectRom(params); }), api::ERROR_ROM_FILE_NOT_FOUND);
  params.fileName = "../good.rom";
  EXPECT_EQ(errorCodeOf([&] { rig.manager->selectRom(params); }), api::ERROR_ROM_ACCESS_FAILED) << "文件名不能带路径";
  params.machine = "fc";
  EXPECT_EQ(errorCodeOf([&] { rig.manager->selectRom(params); }), api::ERROR_ROM_NOT_NEEDED);
  params.machine = "nope";
  EXPECT_EQ(errorCodeOf([&] { rig.manager->selectRom(params); }), api::ERROR_NOT_FOUND);
  EXPECT_EQ(rig.find("sb2000").rom->fileName, "good.rom");
}

TEST(MachineManager, OnlyRomFilesAreAcceptedAndListed) {
  Rig rig;
  EXPECT_EQ(errorCodeOf([&] { rig.manager->setRom(rig.setParams("sb2000", rig.write("fw.bin", romFile()))); }), api::ERROR_ROM_INVALID);
  EXPECT_FALSE(rig.find("sb2000").rom.has_value());
  rig.manager->setRom(rig.setParams("sb2000", rig.write("good.ROM", romFile())));
  rig.put("roms/sb2000/old.bin", romFile());
  api::MachinesListRomsParams list;
  list.machine = "sb2000";
  const auto versions = rig.manager->listRoms(list).versions;
  ASSERT_EQ(versions.size(), 1U) << "目录里的 .bin 不列出";
  EXPECT_EQ(versions[0].fileName, "good.ROM");
  api::MachinesSelectRomParams select;
  select.machine = "sb2000";
  select.fileName = "old.bin";
  EXPECT_EQ(errorCodeOf([&] { rig.manager->selectRom(select); }), api::ERROR_ROM_INVALID);
}

TEST(MachineManager, TheSelectionSurvivesANewStorageOverTheSameDirectory) {
  Rig rig;
  rig.manager->setRom(rig.setParams("sb2000", rig.write("one.rom", romFile())));
  rig.manager->setRom(rig.setParams("sb2000", rig.write("two.rom", romFile())));
  api::MachinesSelectRomParams params;
  params.machine = "sb2000";
  params.fileName = "one.rom";
  rig.manager->selectRom(params);
  ember::infra::machines::DiskRomStorage reopened(rig.dir.path() / "roms");
  ASSERT_TRUE(reopened.find("sb2000").has_value());
  EXPECT_EQ(reopened.find("sb2000")->fileName, "one.rom");
  EXPECT_FALSE(reopened.find("sb97").has_value());
}

TEST(MachineManager, SettingARomRejectsBadInputAndKeepsTheOldOne) {
  Rig rig;
  rig.manager->setRom(rig.setParams("sb2000", rig.write("good.rom", romFile())));
  EXPECT_EQ(errorCodeOf([&] { rig.manager->setRom(rig.setParams("nope", rig.write("a.rom", romFile()))); }), api::ERROR_NOT_FOUND);
  EXPECT_EQ(errorCodeOf([&] { rig.manager->setRom(rig.setParams("fc", rig.write("b.rom", romFile()))); }), api::ERROR_ROM_NOT_NEEDED);
  EXPECT_EQ(errorCodeOf([&] { rig.manager->setRom(rig.setParams("sb97", rig.write("c.rom", romFile()))); }), api::ERROR_ROM_INVALID) << "sb97 要 1024KB，512KB 的不行";
  EXPECT_EQ(errorCodeOf([&] { rig.manager->setRom(rig.setParams("sb2000", (rig.dir.path() / "missing.rom").string())); }), api::ERROR_FILE_NOT_FOUND);
  EXPECT_EQ(errorCodeOf([&] { rig.manager->setRom(rig.setParams("sb2000", rig.write("small.rom", romFile(16)))); }), api::ERROR_ROM_INVALID);
  EXPECT_EQ(errorCodeOf([&] { rig.manager->setRom(rig.setParams("sb2000", rig.write("text.rom", std::vector<std::uint8_t>(100, 'x')))); }), api::ERROR_ROM_INVALID);
  auto truncated = romFile();
  truncated.resize(1000);
  EXPECT_EQ(errorCodeOf([&] { rig.manager->setRom(rig.setParams("sb2000", rig.write("cut.rom", truncated))); }), api::ERROR_ROM_INVALID);
  EXPECT_EQ(rig.find("sb2000").rom->fileName, "good.rom") << "失败时原有的 ROM 不变";
  EXPECT_EQ(rig.events->count("machines.changed"), 1);
}

TEST(MachineManager, ARomMustBeExactlyTheMachinesSizeAndHasNoHeader) {
  Rig rig;
  auto shortFile = romFile();
  shortFile.pop_back();
  auto longFile = romFile();
  longFile.push_back(0);
  auto withHeader = romFile();
  withHeader.insert(withHeader.begin(), {'N', 'E', 'S', 0x1A, 32, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0});
  EXPECT_EQ(errorCodeOf([&] { rig.manager->setRom(rig.setParams("sb2000", rig.write("short.rom", shortFile))); }), api::ERROR_ROM_INVALID);
  EXPECT_EQ(errorCodeOf([&] { rig.manager->setRom(rig.setParams("sb2000", rig.write("long.rom", longFile))); }), api::ERROR_ROM_INVALID);
  EXPECT_EQ(errorCodeOf([&] { rig.manager->setRom(rig.setParams("sb2000", rig.write("header.rom", withHeader))); }), api::ERROR_ROM_INVALID) << "带 iNES 文件头的文件不再接受";
  EXPECT_EQ(errorCodeOf([&] { rig.manager->setRom(rig.setParams("bbg1", rig.write("wrong-machine.rom", romFile()))); }), api::ERROR_ROM_INVALID);
  EXPECT_FALSE(rig.find("sb2000").rom.has_value());
}

TEST(MachineManager, ARomBootsAndTheStatusCarriesItsLabel) {
  Rig rig;
  rig.manager->setRom(rig.setParams("sb2000", rig.write("SB2K_ROM.rom", romFile())));
  api::MachinesBootParams params;
  params.machine = "sb2000";
  rig.manager->boot(params);
  ASSERT_TRUE(waitFor([&] { return rig.frames->count() >= 5; }));
  EXPECT_EQ(rig.runtime->status().machine, "sb2000");
  EXPECT_EQ(rig.runtime->status().romLabel, "SB2K_ROM.rom");
}

TEST(MachineManager, RemovingARomIsIdempotentAndKeepsTheFiles) {
  Rig rig;
  rig.manager->setRom(rig.setParams("sb2000", rig.write("good.rom", romFile())));
  api::MachinesRemoveRomParams params;
  params.machine = "sb2000";
  EXPECT_FALSE(rig.manager->removeRom(params).machine.rom.has_value());
  EXPECT_TRUE(std::filesystem::exists(rig.dir.path() / "roms" / "sb2000" / "good.rom")) << "移除只取消选择，不删文件";
  EXPECT_EQ(rig.events->count("machines.changed"), 2);
  EXPECT_FALSE(rig.manager->removeRom(params).machine.rom.has_value());
  EXPECT_EQ(rig.events->count("machines.changed"), 2) << "没有 ROM 时没有效果，不发事件";
  params.machine = "fc";
  EXPECT_EQ(errorCodeOf([&] { rig.manager->removeRom(params); }), api::ERROR_ROM_NOT_NEEDED);
  params.machine = "nope";
  EXPECT_EQ(errorCodeOf([&] { rig.manager->removeRom(params); }), api::ERROR_NOT_FOUND);
}

TEST(MachineManager, RomsTheMachineNoLongerAcceptsAreDeletedAndTheSelectionMovesToAValidOne) {
  Rig rig;
  /* 金字塔 PEC-9588 现在只认系统汉字卡，之前保存的 512KB 程序卡 ROM（校验值不对）已不合格。 */
  rig.put("roms/pec9588/old.rom", romFile());
  rig.storage->select("pec9588", "old.rom");
  /* sb2000：大小不对的 a-bad.rom 是选用的，校验值未知但大小对的 good.rom 是用户自己的 ROM。 */
  rig.put("roms/sb2000/a-bad.rom", romFile(16));
  rig.put("roms/sb2000/good.rom", romFile());
  rig.storage->select("sb2000", "a-bad.rom");
  EXPECT_EQ(rig.manager->removeUnsupportedRoms(), 2U);
  EXPECT_FALSE(std::filesystem::exists(rig.dir.path() / "roms" / "pec9588" / "old.rom"));
  EXPECT_FALSE(rig.find("pec9588").rom.has_value());
  EXPECT_FALSE(std::filesystem::exists(rig.dir.path() / "roms" / "sb2000" / "a-bad.rom"));
  EXPECT_TRUE(std::filesystem::exists(rig.dir.path() / "roms" / "sb2000" / "good.rom"));
  ASSERT_TRUE(rig.find("sb2000").rom.has_value());
  EXPECT_EQ(rig.find("sb2000").rom->fileName, "good.rom");
  EXPECT_EQ(rig.manager->removeUnsupportedRoms(), 0U) << "再清理一次没有可删的";
}

TEST(MachineManager, CleaningUpUnsupportedRomsKeepsValidFilesAndAnEmptySelection) {
  Rig rig;
  rig.manager->setRom(rig.setParams("sb2000", rig.write("good.rom", romFile())));
  api::MachinesRemoveRomParams remove;
  remove.machine = "sb2000";
  rig.manager->removeRom(remove);
  EXPECT_EQ(rig.manager->removeUnsupportedRoms(), 0U);
  EXPECT_TRUE(std::filesystem::exists(rig.dir.path() / "roms" / "sb2000" / "good.rom"));
  EXPECT_FALSE(rig.find("sb2000").rom.has_value()) << "用户移除过的选用不会被清理改回来";
}

TEST(MachineManager, BootWithRomUsesTheFileWithoutStoringItAndKeepsItAcrossPowerCycles) {
  Rig rig;
  api::MachinesBootWithRomParams params;
  params.machine = "sb2000";
  params.path = rig.write("fw.rom", romFile());
  params.powerOn = true;
  params.resume = true;
  const auto result = rig.manager->bootWithRom(params);
  EXPECT_EQ(result.machine.id, "sb2000");
  ASSERT_TRUE(waitFor([&] { return rig.frames->count() >= 5; }));
  EXPECT_EQ(rig.runtime->status().machine, "sb2000");
  EXPECT_EQ(rig.runtime->status().romLabel, "fw.rom");
  EXPECT_FALSE(rig.find("sb2000").rom.has_value()) << "不改机型选用的 ROM";
  EXPECT_FALSE(std::filesystem::exists(rig.dir.path() / "roms" / "sb2000")) << "不复制进 ROM 目录";
  EXPECT_EQ(rig.events->count("machines.changed"), 0);

  auto other = romFile();
  other[0x100] = 0x55;
  rig.manager->setRom(rig.setParams("sb2000", rig.write("saved.rom", other)));
  rig.runtime->powerOff();
  rig.runtime->powerOn(true);
  EXPECT_EQ(rig.runtime->status().romLabel, "fw.rom") << "通电与硬复位不换用机型保存的 ROM";
}

TEST(MachineManager, BootWithRomRejectsBadInput) {
  Rig rig;
  api::MachinesBootWithRomParams params;
  params.machine = "nope";
  params.path = rig.write("a.rom", romFile());
  EXPECT_EQ(errorCodeOf([&] { rig.manager->bootWithRom(params); }), api::ERROR_NOT_FOUND);
  params.machine = "fc";
  EXPECT_EQ(errorCodeOf([&] { rig.manager->bootWithRom(params); }), api::ERROR_CARTRIDGE_REQUIRED);
  params.machine = "sb97";
  EXPECT_EQ(errorCodeOf([&] { rig.manager->bootWithRom(params); }), api::ERROR_ROM_INVALID) << "sb97 要 1024KB";
  params.machine = "sb2000";
  params.path = (rig.dir.path() / "missing.rom").string();
  EXPECT_EQ(errorCodeOf([&] { rig.manager->bootWithRom(params); }), api::ERROR_FILE_NOT_FOUND);
  EXPECT_EQ(rig.runtime->status().machine, std::nullopt) << "失败时没有装配主机";
}

TEST(MachineManager, BootNeedsAMachineWithARom) {
  Rig rig;
  api::MachinesBootParams params;
  params.machine = "nope";
  EXPECT_EQ(errorCodeOf([&] { rig.manager->boot(params); }), api::ERROR_NOT_FOUND);
  params.machine = "fc";
  EXPECT_EQ(errorCodeOf([&] { rig.manager->boot(params); }), api::ERROR_CARTRIDGE_REQUIRED);
  params.machine = "sb97";
  EXPECT_EQ(errorCodeOf([&] { rig.manager->boot(params); }), api::ERROR_NO_ROM);
  params.machine = "sb2000";
  EXPECT_EQ(errorCodeOf([&] { rig.manager->boot(params); }), api::ERROR_NO_ROM);
  EXPECT_EQ(rig.runtime->status().machine, std::nullopt) << "失败时没有装配主机";
}

TEST(MachineManager, ASb97RomOfOneMegabyteIsAcceptedAndBoots) {
  Rig rig;
  const auto result = rig.manager->setRom(rig.setParams("sb97", rig.write("SB97.rom", romFile(64))));
  ASSERT_TRUE(result.machine.rom.has_value());
  EXPECT_EQ(result.machine.rom->size, static_cast<std::int64_t>(1024 * 1024));
  api::MachinesBootParams params;
  params.machine = "sb97";
  const auto booted = rig.manager->boot(params);
  EXPECT_EQ(booted.machine.id, "sb97");
  ASSERT_TRUE(waitFor([&] { return rig.frames->count() >= 5; }));
  EXPECT_EQ(rig.runtime->status().machine, "sb97");
}

TEST(MachineManager, AYuxingRomOfOneMegabyteIsAcceptedAndBoots) {
  Rig rig;
  EXPECT_EQ(errorCodeOf([&] { rig.manager->setRom(rig.setParams("yuxingd", rig.write("small.rom", romFile()))); }), api::ERROR_ROM_INVALID) << "裕兴要 1024KB，512KB 的不行";
  const auto result = rig.manager->setRom(rig.setParams("yuxingd", rig.write("YX.rom", romFile(64))));
  ASSERT_TRUE(result.machine.rom.has_value());
  EXPECT_EQ(result.machine.rom->size, static_cast<std::int64_t>(1024 * 1024));
  api::MachinesBootParams params;
  params.machine = "yuxingd";
  const auto booted = rig.manager->boot(params);
  EXPECT_EQ(booted.machine.id, "yuxingd");
  ASSERT_TRUE(waitFor([&] { return rig.frames->count() >= 5; }));
  EXPECT_EQ(rig.runtime->status().machine, "yuxingd");
}

TEST(MachineManager, BbkYuyin2AcceptsOnlyItsOneMegabyteRomWithTheKnownCrc) {
  const auto rom = realRom("bbkyuyin2.rom");
  if (rom.empty()) GTEST_SKIP() << "没有找到 ember-roms/bbkyuyin2/bbkyuyin2.rom";
  Rig rig;
  EXPECT_EQ(errorCodeOf([&] { rig.manager->setRom(rig.setParams("bbkyuyin2", rig.write("small.rom", romFile()))); }), api::ERROR_ROM_INVALID) << "容量不是 1MiB 的 ROM 不能用";
  EXPECT_EQ(errorCodeOf([&] { rig.manager->setRom(rig.setParams("bbkyuyin2", rig.write("other.rom", romFile(64)))); }), api::ERROR_ROM_INVALID) << "1MiB 但 CRC 不同的 ROM 也不能用";
  const auto result = rig.manager->setRom(rig.setParams("bbkyuyin2", rig.write("bbkyuyin2.rom", rom)));
  ASSERT_TRUE(result.machine.rom.has_value());
  EXPECT_EQ(result.machine.rom->size, static_cast<std::int64_t>(1024 * 1024));
  EXPECT_EQ(result.machine.rom->label, "语音二号");
}

TEST(MachineManager, Pec586AndPec686fAcceptOnlyTheirOwnRom) {
  const auto rom586 = realRom("pec586.rom");
  const auto rom686f = realRom("pec686f.rom");
  if (rom586.empty() || rom686f.empty()) GTEST_SKIP() << "没有找到 PEC-586 或 PEC-686F 的 ROM";
  Rig rig;
  EXPECT_EQ(errorCodeOf([&] { rig.manager->setRom(rig.setParams("pec586", rig.write("wrong-rom", rom686f))); }), api::ERROR_ROM_INVALID);
  EXPECT_EQ(errorCodeOf([&] { rig.manager->setRom(rig.setParams("pec686f", rig.write("wrong-rom", rom586))); }), api::ERROR_ROM_INVALID);
  const auto result586 = rig.manager->setRom(rig.setParams("pec586", rig.write("pec586.rom", rom586)));
  EXPECT_EQ(result586.machine.rom->label, "PEC-586");
  const auto result686f = rig.manager->setRom(rig.setParams("pec686f", rig.write("pec686f.rom", rom686f)));
  EXPECT_EQ(result686f.machine.rom->label, "PEC-686F");
}

TEST(MachineManager, TheAvcardMachinesAcceptOnlyTheirOwnRomAndBoot) {
  const auto plq = realRom("plq.rom");
  const auto qls = realRom("qls.rom");
  if (plq.empty() || qls.empty()) GTEST_SKIP() << "没有找到 ember-roms/plq/plq.rom 或 ember-roms/qls/qls.rom";
  Rig rig;
  EXPECT_EQ(errorCodeOf([&] { rig.manager->setRom(rig.setParams("plq", rig.write("qls.rom", qls))); }), api::ERROR_ROM_INVALID) << "普里奇要 16KB 的原版";
  EXPECT_EQ(errorCodeOf([&] { rig.manager->setRom(rig.setParams("qls", rig.write("plq.rom", plq))); }), api::ERROR_ROM_INVALID) << "奇老师要 32KB 的原版";
  EXPECT_EQ(errorCodeOf([&] { rig.manager->setRom(rig.setParams("plq", rig.write("other.rom", romFile(1)))); }), api::ERROR_ROM_INVALID) << "16KB 但 CRC 不同的 ROM 也不能用";
  const auto result = rig.manager->setRom(rig.setParams("plq", rig.write("plq.rom", plq)));
  ASSERT_TRUE(result.machine.rom.has_value());
  EXPECT_EQ(result.machine.rom->label, "普里奇");
  api::MachinesBootParams params;
  params.machine = "plq";
  const auto booted = rig.manager->boot(params);
  EXPECT_EQ(booted.machine.id, "plq");
  ASSERT_TRUE(waitFor([&] { return rig.frames->count() >= 5; }));
  EXPECT_EQ(rig.runtime->status().machine, "plq");
  EXPECT_FALSE(rig.runtime->status().cartridge.has_value()) << "内置声像卡不是卡带";
}

TEST(MachineManager, EachBungMachineAcceptsOnlyItsOwnBiosAndBoots) {
  const auto v10a = realRom("bung_v1.0a.rom");
  const auto v15a = realRom("bung_v1.5a.rom");
  const auto kw2000 = realRom("bung_kw2000.rom");
  if (v10a.empty() || v15a.empty() || kw2000.empty()) GTEST_SKIP() << "仓库里没有邦谷的真实 ROM（ember-roms/bungv10a 等）";
  Rig rig;
  EXPECT_EQ(errorCodeOf([&] { rig.manager->setRom(rig.setParams("bungv10a", rig.write("small.rom", romFile(1)))); }), api::ERROR_ROM_INVALID) << "16KB 的不行";
  EXPECT_EQ(errorCodeOf([&] { rig.manager->setRom(rig.setParams("bungv10a", rig.write("v15a.rom", v15a))); }), api::ERROR_ROM_INVALID) << "V1.0a 机型只认自己的 BIOS";
  EXPECT_EQ(errorCodeOf([&] { rig.manager->setRom(rig.setParams("bungkw2000", rig.write("std.rom", v10a))); }), api::ERROR_ROM_INVALID) << "KW2000 要 128KB 的 KW BIOS";
  const auto kw = rig.manager->setRom(rig.setParams("bungkw2000", rig.write("KW.rom", kw2000)));
  ASSERT_TRUE(kw.machine.rom.has_value());
  EXPECT_EQ(kw.machine.rom->size, static_cast<std::int64_t>(128 * 1024)) << "KW2000、KW3000 的 BIOS 是 128KB";
  const auto result = rig.manager->setRom(rig.setParams("bungv10a", rig.write("BUNG.rom", v10a)));
  ASSERT_TRUE(result.machine.rom.has_value());
  EXPECT_EQ(result.machine.rom->size, static_cast<std::int64_t>(32 * 1024));
  api::MachinesBootParams params;
  params.machine = "bungv10a";
  const auto booted = rig.manager->boot(params);
  EXPECT_EQ(booted.machine.id, "bungv10a");
  ASSERT_TRUE(waitFor([&] { return rig.frames->count() >= 5; }));
  EXPECT_EQ(rig.runtime->status().machine, "bungv10a");
}

TEST(MachineManager, BootRunsTheMachineWithoutACartridge) {
  Rig rig;
  rig.manager->setRom(rig.setParams("sb2000", rig.write("good.rom", romFile())));
  api::MachinesBootParams params;
  params.machine = "sb2000";
  const auto result = rig.manager->boot(params);
  EXPECT_EQ(result.machine.id, "sb2000");
  EXPECT_EQ(result.state.power, "on");
  EXPECT_EQ(result.state.mode, "running");
  ASSERT_TRUE(waitFor([&] { return rig.frames->count() >= 5; }));
  const auto status = rig.runtime->status();
  EXPECT_EQ(status.machine, "sb2000");
  EXPECT_FALSE(status.cartridge.has_value()) << "整机机型没有卡带";
  EXPECT_EQ(rig.events->count("cartridges.loaded"), 0);
  EXPECT_GE(rig.events->count("runtime.stateChanged"), 1);
  EXPECT_EQ(rig.events->last("runtime.stateChanged")["reason"], "load");
}

TEST(MachineManager, BootCanLeaveTheMachinePoweredOff) {
  Rig rig;
  rig.manager->setRom(rig.setParams("sb2000", rig.write("good.rom", romFile())));
  api::MachinesBootParams params;
  params.machine = "sb2000";
  params.powerOn = false;
  const auto result = rig.manager->boot(params);
  EXPECT_EQ(result.state.power, "off");
  EXPECT_EQ(rig.runtime->status().machine, "sb2000");
  const auto on = rig.runtime->powerOn(false);
  EXPECT_EQ(on.power, "on");
  EXPECT_EQ(on.mode, "paused");
}

TEST(KnownRoms, IdentifiesRomsByContentAndLabelsThemWithVersionOrModel) {
  using ember::logic::machines::findKnownRom;
  using ember::logic::machines::romLabel;
  EXPECT_EQ(findKnownRom(0x756C66A5U)->machine, "plq");
  EXPECT_EQ(romLabel(0x756C66A5U, "plq.rom"), "普里奇");
  EXPECT_EQ(findKnownRom(0x0E2ADA41U)->machine, "qls");
  EXPECT_EQ(romLabel(0x0E2ADA41U, "qls.rom"), "奇老师");
  const auto yuxing = findKnownRom(0x6085FEE8U);
  ASSERT_TRUE(yuxing.has_value());
  EXPECT_EQ(yuxing->machine, "yuxing98");
  EXPECT_EQ(yuxing->version, "V9.0-98");
  EXPECT_EQ(romLabel(0x6085FEE8U, "yx-v9.0-98.rom"), "V9.0-98");
  EXPECT_EQ(findKnownRom(0x6BA6BD80U)->machine, "yuxingc");
  EXPECT_EQ(findKnownRom(0x3DF65263U)->machine, "yuxingc");
  EXPECT_EQ(findKnownRom(0x2B1B969EU)->machine, "yuxingd");
  EXPECT_EQ(findKnownRom(0xA70FD0F3U)->machine, "yuxingd");
  EXPECT_EQ(findKnownRom(0x2A1E4D89U)->machine, "yuxing98");
  EXPECT_EQ(findKnownRom(0x5C6CE13EU)->machine, "yuxingf");
  EXPECT_EQ(findKnownRom(0xBF4542FAU)->machine, "yuxing486");
  EXPECT_EQ(romLabel(0xBF4542FAU, "x.rom"), "V4.0C");
  EXPECT_EQ(findKnownRom(0x3B02AF09U)->machine, "yuxing586");
  EXPECT_EQ(romLabel(0x3B02AF09U, "x.rom"), "V5.0C");
  EXPECT_EQ(findKnownRom(0x4CEAD3D3U)->machine, "yuxingbs2");
  EXPECT_EQ(findKnownRom(0x05F958C4U)->machine, "pec686f");
  EXPECT_EQ(romLabel(0x05F958C4U, "x.rom"), "PEC-686F");
  EXPECT_EQ(findKnownRom(0xE07BD2C3U)->machine, "sb2000");
  EXPECT_EQ(romLabel(0xE07BD2C3U, "sb2000_bios.rom"), "SB2000") << "只有一种 ROM 的机型显示型号名";
  EXPECT_EQ(findKnownRom(0x0C17E09FU)->machine, "bbkyuyin2");
  EXPECT_EQ(romLabel(0x0C17E09FU, "bbkyuyin2.rom"), "语音二号");
  EXPECT_EQ(romLabel(0xB3D11A3CU, "bbg1_bios.rom"), "软驱一号");
  EXPECT_EQ(romLabel(0x8C8FE800U, "bbg98_bios.rom"), "98型");
  EXPECT_EQ(findKnownRom(0xC8FBEF89U)->machine, "bungv10a");
  EXPECT_EQ(romLabel(0xC8FBEF89U, "x.rom"), "V1.0a");
  EXPECT_EQ(findKnownRom(0x98F2033BU)->machine, "bungv15a");
  EXPECT_EQ(romLabel(0x98F2033BU, "x.rom"), "V1.5a");
  EXPECT_EQ(findKnownRom(0x9982BF45U)->machine, "bungkw2000");
  EXPECT_EQ(romLabel(0x9982BF45U, "x.rom"), "KW2000");
  EXPECT_EQ(findKnownRom(0xCFF8F964U)->machine, "bungkw3000");
  EXPECT_EQ(romLabel(0xCFF8F964U, "x.rom"), "KW3000");
  EXPECT_EQ(findKnownRom(0xB4300B49U)->machine, "bt686");
  EXPECT_EQ(findKnownRom(0xC52DBBB9U)->machine, "bt040");
  EXPECT_EQ(findKnownRom(0x37568BAFU)->machine, "bit79");
  EXPECT_EQ(romLabel(0x37568BAFU, "x.rom"), "BIT79");
  EXPECT_EQ(findKnownRom(0xD6F01F26U)->machine, "cec1");
  EXPECT_EQ(findKnownRom(0x23C31D9FU)->machine, "cec1");
  EXPECT_EQ(romLabel(0xD6F01F26U, "x.rom"), "V1.21");
  EXPECT_EQ(findKnownRom(0x8F8FBB4CU)->machine, "cece");
  EXPECT_EQ(romLabel(0x8F8FBB4CU, "x.rom"), "CEC-E V1.0");
  EXPECT_EQ(findKnownRom(0x979A6ECCU)->machine, "cec2000");
  EXPECT_EQ(romLabel(0x979A6ECCU, "x.rom"), "CEC-2000 V3.0");
  EXPECT_FALSE(findKnownRom(0x12345678U).has_value());
  EXPECT_EQ(romLabel(0x12345678U, "other.rom"), "other.rom");
}

TEST(MachineManager, AddingFromADirectoryIdentifiesRomsByContent) {
  const auto sb2000 = realRom("sb2000_bios.rom");
  const auto yuxingC = realRom("yuxing_v8.0-c.rom");
  const auto yuxing90 = realRom("yuxing_v9.0-98.rom");
  const auto yuxing92 = realRom("yuxing_v9.2-98.rom");
  if (sb2000.empty() || yuxingC.empty() || yuxing90.empty() || yuxing92.empty()) GTEST_SKIP() << "没有找到 ember-roms 里的真实 ROM";
  Rig rig;
  rig.put("pack/random-name.rom", sb2000);
  rig.put("pack/yx-a.rom", yuxingC);
  rig.put("pack/yx-b.ROM", yuxing90);
  rig.put("pack/yx-c.rom", yuxing92);
  rig.put("pack/junk.rom", romFile());
  rig.put("pack/notes.txt", {1, 2, 3});
  rig.put("pack/game.nes", sb2000);
  const auto result = rig.manager->setRoms(rig.setRomsParams());
  ASSERT_EQ(result.added.size(), 3U);
  EXPECT_EQ(result.added[0].id, "sb2000");
  EXPECT_EQ(result.added[1].id, "yuxingc") << "V8.0-C 分到裕兴 C 型";
  EXPECT_EQ(result.added[1].rom->fileName, "yx-a.rom");
  EXPECT_EQ(result.added[1].rom->label, "V8.0-C");
  EXPECT_EQ(result.added[2].id, "yuxing98") << "V9.0-98 和 V9.2-98 都分到裕兴 98 型";
  EXPECT_EQ(result.added[2].rom->fileName, "yx-b.ROM") << "同一机型没有当前 ROM 时选用文件名排在最前的";
  EXPECT_EQ(result.versions, 1) << "yx-c.rom 保存为裕兴 98 型的可选版本";
  EXPECT_TRUE(std::filesystem::exists(rig.dir.path() / "roms" / "yuxing98" / "yx-c.rom"));
  EXPECT_EQ(skippedReason(result, "junk.rom"), "unrecognized");
  EXPECT_EQ(result.skipped.size(), 1U) << "txt 与 nes 不在候选里";
  EXPECT_EQ(rig.find("sb2000").rom->fileName, "random-name.rom");
  EXPECT_EQ(rig.events->count("machines.changed"), 3);
}

TEST(MachineManager, AddingFromADirectoryStoresCardsUnderKnownMachinesIntoTheirCardDirectories) {
  const auto sb2000 = realRom("sb2000_bios.rom");
  const auto yuxing90 = realRom("yuxing_v9.0-98.rom");
  if (sb2000.empty() || yuxing90.empty()) GTEST_SKIP() << "没有找到 ember-roms 里的真实 ROM";
  Rig rig;
  rig.put("pack/yuxing98/yx.rom", yuxing90);
  rig.put("pack/deeper/still/sb.rom", sb2000);
  rig.put("pack/pec9588/cards/pb-card.rom", sb2000);
  rig.put("pack/yuxing486/cards/dz.rom", sb2000);
  rig.put("pack/yuxing586/cards/wb.rom", sb2000);
  rig.put("pack/yuxingbs2/cards/x.rom", sb2000);
  rig.put("pack/Cards/other.rom", yuxing90);
  rig.put("pack/apple2/cards/x.rom", sb2000);
  const auto result = rig.manager->setRoms(rig.setRomsParams());
  ASSERT_EQ(result.added.size(), 2U);
  EXPECT_EQ(result.added[0].id, "sb2000");
  EXPECT_EQ(result.added[1].id, "yuxing98");
  EXPECT_EQ(result.versions, 0);
  EXPECT_EQ(result.cards, 3) << "机型目录下的 cards 存进卡目录";
  const auto stored = rig.storage->listCards("pec9588");
  ASSERT_EQ(stored.size(), 1U);
  EXPECT_EQ(stored[0].fileName, "pb-card.rom");
  EXPECT_EQ(rig.storage->listCards("yuxing486")[0].fileName, "dz.rom") << "裕兴 486/586 的芯片卡也进各自卡目录";
  EXPECT_EQ(rig.storage->listCards("yuxing586")[0].fileName, "wb.rom");
  // 没有机型目录名的 cards、机型没有 ROM 卡槽的 cards 都认不出，不当启动 ROM 认；BS2in1 没有插座，它的 cards 也认不出
  EXPECT_EQ(skippedReason(result, "other.rom"), "unrecognized");
  EXPECT_EQ(skippedReason(result, "x.rom"), "unrecognized");
  EXPECT_EQ(result.skipped.size(), 3U);
}

TEST(MachineManager, AddingFromADirectoryKeepsTheCurrentRomAndStoresTheOthersAsVersions) {
  const auto yuxing90 = realRom("yuxing_v9.0-98.rom");
  if (yuxing90.empty()) GTEST_SKIP() << "没有找到 ember-roms/yuxing98/yuxing_v9.0-98.rom";
  Rig rig;
  rig.manager->setRom(rig.setParams("yuxing98", rig.write("mine.rom", romFile(64))));
  rig.put("pack/yx.rom", yuxing90);
  const auto result = rig.manager->setRoms(rig.setRomsParams());
  EXPECT_TRUE(result.added.empty());
  EXPECT_EQ(result.versions, 1);
  EXPECT_TRUE(result.skipped.empty());
  EXPECT_EQ(rig.find("yuxing98").rom->fileName, "mine.rom");
  api::MachinesListRomsParams params;
  params.machine = "yuxing98";
  EXPECT_EQ(rig.manager->listRoms(params).versions.size(), 2U);
  EXPECT_EQ(rig.events->count("machines.changed"), 2);
}

TEST(MachineManager, ABootedRomCarriesItsVersionLabel) {
  const auto yuxing90 = realRom("yuxing_v9.0-98.rom");
  if (yuxing90.empty()) GTEST_SKIP() << "没有找到 ember-roms/yuxing98/yuxing_v9.0-98.rom";
  Rig rig;
  rig.manager->setRom(rig.setParams("yuxing98", rig.write("anything.rom", yuxing90)));
  EXPECT_EQ(rig.find("yuxing98").rom->label, "V9.0-98");
  api::MachinesBootParams params;
  params.machine = "yuxing98";
  rig.manager->boot(params);
  ASSERT_TRUE(waitFor([&] { return rig.frames->count() >= 5; }));
  EXPECT_EQ(rig.runtime->status().romLabel, "V9.0-98");
}

TEST(MachineManager, TheBs2BasicVersionIsRememberedForTheNextBoot) {
  const auto rom = realRom("yuxingbs2.rom");
  if (rom.empty()) GTEST_SKIP() << "没有找到 ember-roms/yuxingbs2/yuxingbs2.rom";
  Rig rig;
  rig.manager->setRom(rig.setParams("yuxingbs2", rig.write("bs2.rom", rom)));
  api::MachinesBootParams params;
  params.machine = "yuxingbs2";
  rig.manager->boot(params);
  ASSERT_TRUE(waitFor([&] { return rig.frames->count() >= 2; }));
  EXPECT_TRUE(rig.runtime->status().basicVersionSwitch);
  EXPECT_EQ(rig.runtime->status().basicVersion, 0) << "默认 BS.2A";
  rig.runtime->setBasicVersion(1);
  EXPECT_EQ(rig.runtime->status().basicVersion, 1);
  rig.manager->boot(params);
  ASSERT_TRUE(waitFor([&] { return rig.runtime->status().basicVersion == 1; }));
  EXPECT_EQ(rig.runtime->status().basicVersion, 1) << "拨过开关后重新开机沿用新档位";
}

TEST(MachineManager, ACecRomWithTheFontChipsAfterItIsStillRecognizedByItsProgramPart) {
  const auto program = realRom("cec-v1.21.rom");
  if (program.empty()) GTEST_SKIP() << "没有找到 ember-roms/cec1/cec-v1.21.rom";
  std::vector<std::uint8_t> withFont = program;
  withFont.insert(withFont.end(), 256 * 1024, 0x5A);
  Rig rig;
  EXPECT_EQ(rig.manager->setRom(rig.setParams("cec1", rig.write("plain.rom", program))).machine.rom->label, "V1.21");
  EXPECT_EQ(rig.manager->setRom(rig.setParams("cec1", rig.write("with-font.rom", withFont))).machine.rom->label, "V1.21") << "后面接了字库，版本按前面的 64KB 认";
  api::MachinesListRomsParams list;
  list.machine = "cec1";
  for (const auto& version : rig.manager->listRoms(list).versions) EXPECT_EQ(version.label, "V1.21") << version.fileName;
  // 从目录添加时也认得出
  Rig other;
  other.put("pack/any-name.rom", withFont);
  const auto added = other.manager->setRoms(other.setRomsParams());
  ASSERT_EQ(added.added.size(), 1U);
  EXPECT_EQ(added.added[0].id, "cec1");
  EXPECT_EQ(added.added[0].rom->label, "V1.21");
}

TEST(MachineManager, AddingFromADirectoryReportsAMissingOrNonDirectoryPath) {
  Rig rig;
  api::MachinesSetRomsParams params;
  params.path = (rig.dir.path() / "nowhere").string();
  EXPECT_EQ(errorCodeOf([&] { rig.manager->setRoms(params); }), api::ERROR_FILE_NOT_FOUND);
  params.path = rig.write("file.rom", romFile());
  EXPECT_EQ(errorCodeOf([&] { rig.manager->setRoms(params); }), api::ERROR_FILE_UNREADABLE);
  EXPECT_EQ(rig.events->count("machines.changed"), 0);
}

TEST(MachineManager, Pec9588AndPec9388OnlyAcceptTheirOwnRom) {
  Rig rig;
  EXPECT_EQ(errorCodeOf([&] { rig.manager->setRom(rig.setParams("pec9588", rig.write("any.rom", romFile()))); }), api::ERROR_ROM_INVALID);
  EXPECT_EQ(errorCodeOf([&] { rig.manager->setRom(rig.setParams("pec9388", rig.write("any.rom", romFile()))); }), api::ERROR_ROM_INVALID);
  EXPECT_EQ(ember::logic::machines::findKnownRom(0x8E6B53DAU)->machine, "pec9588");
  EXPECT_EQ(ember::logic::machines::findKnownRom(0xF1371ED2U)->machine, "pec9388");
}

TEST(MachineManager, ExpansionSlotCountsAreReported) {
  Rig rig;
  const auto machines = rig.manager->list().machines;
  const auto byId = [&](const char* id) {
    for (const auto& m : machines) {
      if (m.id == id) return m;
    }
    throw std::runtime_error("no machine");
  };
  for (const char* id : {"apple2", "apple2plus", "apple2e", "apple2ee"}) EXPECT_EQ(byId(id).expansionSlots, 7) << id;
  for (const char* id : {"cec1", "cece", "cec2000"}) EXPECT_EQ(byId(id).expansionSlots, 1) << id;
  EXPECT_EQ(byId("pec9588").expansionSlots, 2);
  EXPECT_EQ(byId("pec9388").expansionSlots, 2);
  EXPECT_EQ(byId("bt686").expansionSlots, 2);
  EXPECT_EQ(byId("bt040").expansionSlots, 2);
  EXPECT_EQ(byId("bbkyuyin2").expansionSlots, 1);
  EXPECT_EQ(byId("pec586").expansionSlots, 0);
  EXPECT_EQ(byId("pec686f").expansionSlots, 0);
  EXPECT_EQ(byId("fc").expansionSlots, 0);
  EXPECT_EQ(byId("sb2000").expansionSlots, 0);
  EXPECT_EQ(byId("yuxing486").expansionSlots, 1) << "学习卡上的扩展芯片插座";
  EXPECT_EQ(byId("yuxing586").expansionSlots, 1);
  EXPECT_EQ(byId("yuxingbs2").expansionSlots, 0) << "BS2in1 真机没有扩展芯片插座";
}

TEST(MachineManager, OnlyMachinesWithASecondDriveReportASecondFloppy) {
  Rig rig;
  for (const auto& machine : rig.manager->list().machines) {
    const bool expected = machine.id == "apple2" || machine.id == "apple2plus" || machine.id == "apple2e" || machine.id == "apple2ee" || machine.id == "cec1" || machine.id == "cece" || machine.id == "cec2000" || machine.id == "bbg1" || machine.id == "bbg98";
    EXPECT_EQ(machine.secondFloppy, expected) << machine.id;
  }
}

TEST(MachineManager, MachinesWithoutDosReportNoFirstFloppy) {
  Rig rig;
  for (const auto& machine : rig.manager->list().machines) {
    const bool expected = !(machine.id == "plq" || machine.id == "qls" || machine.id == "yuxingbs2" || machine.id == "yuxing486" || machine.id == "bbkyuyin2" || machine.id == "bit79" ||
                            machine.id == "pec586" || machine.id == "pec686f" || machine.id == "pec9388");
    EXPECT_EQ(machine.firstFloppy, expected) << machine.id;
  }
}

/** 槽里插着的卡的标识（ROM 卡是 rom）；空槽是空串。 */
std::string cardIn(const std::vector<api::SlotInfo>& slots, std::int64_t slot) {
  for (const auto& item : slots) {
    if (item.slot == slot) return item.card.has_value() ? item.card->card : std::string();
  }
  throw std::runtime_error("没有这个槽");
}

/** 槽接受的卡的标识、或 ROM 卡的文件名，按显示顺序。 */
std::vector<std::string> choicesOf(const std::vector<api::SlotInfo>& slots, std::int64_t slot) {
  std::vector<std::string> result;
  for (const auto& item : slots) {
    if (item.slot != slot) continue;
    for (const auto& choice : item.choices) result.push_back(choice.kind == "rom" ? *choice.file : choice.card);
  }
  return result;
}

api::MachinesInsertCardParams builtinCard(const std::string& machine, std::int64_t slot, const std::string& card) {
  api::MachinesInsertCardParams params;
  params.machine = machine;
  params.slot = slot;
  params.card = card;
  return params;
}

api::MachinesListSlotsParams slotsOf(const std::string& machine) {
  api::MachinesListSlotsParams params;
  params.machine = machine;
  return params;
}

TEST(MachineManager, ListSlotsGivesTheDefaultCardsAndWhatEachSlotAccepts) {
  Rig rig;
  const auto apple = rig.manager->listSlots(slotsOf("apple2plus")).slots;
  ASSERT_EQ(apple.size(), 7U);
  EXPECT_EQ(cardIn(apple, 1), "printer");
  EXPECT_EQ(cardIn(apple, 6), "disk2");
  for (const std::int64_t slot : {2, 3, 4, 5, 7}) EXPECT_EQ(cardIn(apple, slot), "") << slot;
  EXPECT_EQ(choicesOf(apple, 3), (std::vector<std::string>{"printer", "disk2", "z80", "ram128"}));
  const auto cec = rig.manager->listSlots(slotsOf("cec1")).slots;
  ASSERT_EQ(cec.size(), 1U);
  EXPECT_EQ(cardIn(cec, 1), "printer");
  EXPECT_EQ(choicesOf(cec, 1), (std::vector<std::string>{"printer", "z80", "ram128"})) << "中华学习机的软驱接口是主板自己的，槽里不插 Disk II 卡";
  const auto pyramid = rig.manager->listSlots(slotsOf("pec9588")).slots;
  ASSERT_EQ(pyramid.size(), 2U);
  EXPECT_EQ(cardIn(pyramid, 2), "");
  EXPECT_TRUE(choicesOf(pyramid, 2).empty()) << "卡目录里没有文件时金字塔的槽没有可插的卡";
  EXPECT_EQ(pyramid[0].slot, 2) << "金字塔的槽从 2 起，槽 1 是主卡";
  EXPECT_TRUE(pyramid[0].acceptsRomCards);
  EXPECT_EQ(rig.manager->listSlots(slotsOf("pec9388")).slots.size(), 2U);
  const auto bbk = rig.manager->listSlots(slotsOf("bbkyuyin2")).slots;
  ASSERT_EQ(bbk.size(), 1U);
  EXPECT_EQ(bbk[0].slot, 1);
  EXPECT_EQ(cardIn(bbk, 1), "");
  EXPECT_TRUE(bbk[0].acceptsRomCards);
  EXPECT_TRUE(choicesOf(bbk, 1).empty());
  EXPECT_FALSE(rig.manager->listSlots(slotsOf("apple2")).slots[0].acceptsRomCards);
  EXPECT_TRUE(rig.manager->listSlots(slotsOf("fc")).slots.empty());
  for (const char* id : {"yuxing486", "yuxing586"}) {
    const auto yuxing = rig.manager->listSlots(slotsOf(id)).slots;
    ASSERT_EQ(yuxing.size(), 1U) << id;
    ASSERT_TRUE(yuxing[0].label.has_value()) << id;
    EXPECT_EQ(*yuxing[0].label, "扩展芯片") << "学习卡上的插座显示扩展芯片";
  }
  EXPECT_FALSE(apple[0].label.has_value()) << "其余机型的槽没有显示名，界面写槽 n";
}

TEST(MachineManager, Bt686HasSlotsTwoAndThreeWithTheMemoryCardInSlotThreeByDefault) {
  Rig rig;
  for (const char* id : {"bt686", "bt040"}) {
    const auto slots = rig.manager->listSlots(slotsOf(id)).slots;
    ASSERT_EQ(slots.size(), 2U) << id;
    EXPECT_EQ(slots[0].slot, 2);
    EXPECT_EQ(cardIn(slots, 2), "");
    EXPECT_EQ(cardIn(slots, 3), "memory128");
    EXPECT_EQ(choicesOf(slots, 2), (std::vector<std::string>{"memory128"}));
    EXPECT_TRUE(slots[0].acceptsRomCards);
    const auto moved = rig.manager->insertCard(builtinCard(id, 2, "memory128")).slots;
    EXPECT_EQ(cardIn(moved, 2), "memory128");
    EXPECT_EQ(cardIn(moved, 3), "") << "一张卡只能插在一个槽里";
    EXPECT_EQ(errorCodeOf([&] { rig.manager->insertCard(builtinCard(id, 1, "memory128")); }), api::ERROR_NO_SUCH_SLOT);
  }
}

TEST(MachineManager, InsertingACardIsRememberedPerMachineAndTakesItOutOfItsOldSlot) {
  Rig rig;
  const auto result = rig.manager->insertCard(builtinCard("apple2plus", 4, "z80"));
  EXPECT_EQ(cardIn(result.slots, 4), "z80");
  EXPECT_EQ(rig.events->count("machines.changed"), 1);
  EXPECT_EQ(cardIn(rig.manager->listSlots(slotsOf("apple2plus")).slots, 4), "z80");
  EXPECT_EQ(cardIn(rig.manager->listSlots(slotsOf("apple2")).slots, 4), "") << "每个机型各自记住";

  const auto moved = rig.manager->insertCard(builtinCard("apple2plus", 5, "z80")).slots;
  EXPECT_EQ(cardIn(moved, 5), "z80");
  EXPECT_EQ(cardIn(moved, 4), "") << "一张卡只能插在一个槽里";

  const auto replaced = rig.manager->insertCard(builtinCard("apple2plus", 6, "ram128")).slots;
  EXPECT_EQ(cardIn(replaced, 6), "ram128") << "一个槽只能插一张卡，原来的 Disk II 卡被取下";
  EXPECT_EQ(cardIn(replaced, 1), "printer");
}

TEST(MachineManager, ARejectedCardLeavesTheSlotsAndRaisesNoEvent) {
  Rig rig;
  EXPECT_EQ(errorCodeOf([&] { rig.manager->insertCard(builtinCard("cec1", 1, "disk2")); }), api::ERROR_CARD_NOT_ALLOWED);
  EXPECT_EQ(errorCodeOf([&] { rig.manager->insertCard(builtinCard("apple2", 8, "z80")); }), api::ERROR_NO_SUCH_SLOT);
  EXPECT_EQ(errorCodeOf([&] { rig.manager->insertCard(builtinCard("apple2", 0, "z80")); }), api::ERROR_NO_SUCH_SLOT);
  EXPECT_EQ(errorCodeOf([&] { rig.manager->insertCard(builtinCard("fc", 1, "z80")); }), api::ERROR_NO_SUCH_SLOT);
  EXPECT_EQ(errorCodeOf([&] { rig.manager->insertCard(builtinCard("pec9588", 2, "printer")); }), api::ERROR_CARD_NOT_ALLOWED) << "金字塔的槽只接受 ROM 卡";
  EXPECT_EQ(errorCodeOf([&] { rig.manager->insertCard(builtinCard("nope", 1, "z80")); }), api::ERROR_NOT_FOUND);
  EXPECT_EQ(errorCodeOf([&] { rig.manager->insertCard(builtinCard("apple2", 1, "mouse")); }), api::ERROR_CARD_NOT_ALLOWED);
  api::MachinesInsertCardParams neither;
  neither.machine = "apple2";
  neither.slot = 2;
  EXPECT_EQ(errorCodeOf([&] { rig.manager->insertCard(neither); }), api::ERROR_CARD_NOT_ALLOWED) << "card 与 file 必须恰有一个";
  neither.card = "z80";
  neither.file = "a.rom";
  EXPECT_EQ(errorCodeOf([&] { rig.manager->insertCard(neither); }), api::ERROR_CARD_NOT_ALLOWED);
  EXPECT_EQ(rig.events->count("machines.changed"), 0);
}

TEST(MachineManager, RemovingACardEmptiesTheSlotAndAnEmptySlotIsLeftAlone) {
  Rig rig;
  const auto removed = rig.manager->removeCard([] {
    api::MachinesRemoveCardParams params;
    params.machine = "apple2";
    params.slot = 1;
    return params;
  }());
  EXPECT_EQ(cardIn(removed.slots, 1), "");
  EXPECT_EQ(cardIn(removed.slots, 6), "disk2");
  EXPECT_EQ(rig.events->count("machines.changed"), 1);
  api::MachinesRemoveCardParams again;
  again.machine = "apple2";
  again.slot = 1;
  rig.manager->removeCard(again);
  EXPECT_EQ(rig.events->count("machines.changed"), 1) << "槽已经是空的，没有变化"; 
  again.slot = 9;
  EXPECT_EQ(errorCodeOf([&] { rig.manager->removeCard(again); }), api::ERROR_NO_SUCH_SLOT);
}

TEST(MachineManager, RestoredSlotCardsAreRememberedAndAnnounced) {
  namespace hw = ember::contracts::hardware;
  Rig rig;
  rig.manager->slotCardsRestored("bt686", {{2, std::string(hw::CARD_ROM), "system.rom", {}}, {3, std::string(hw::CARD_MEMORY128), {}, {}}});
  const auto slots = rig.manager->listSlots(slotsOf("bt686")).slots;
  EXPECT_EQ(cardIn(slots, 2), "rom");
  EXPECT_EQ(cardIn(slots, 3), "memory128");
  EXPECT_EQ(rig.events->count("machines.changed"), 1);
  rig.manager->slotCardsRestored("bt686", {});
  EXPECT_EQ(cardIn(rig.manager->listSlots(slotsOf("bt686")).slots, 3), "") << "存档里槽是空的就恢复成空槽，不回默认";
  rig.manager->slotCardsRestored("fc", {});
  rig.manager->slotCardsRestored("nope", {});
  EXPECT_EQ(rig.events->count("machines.changed"), 2) << "没有扩展槽的机型与不认识的机型不通知";
}

TEST(MachineManager, LoadingAStatePutsTheRemovedCardBackIntoTheRememberedSlots) {
  const auto rom = realRom("bt686.rom");
  if (rom.empty()) GTEST_SKIP() << "没有找到 ember-roms/bt686/bt686.rom";
  Rig rig;
  auto* manager = rig.manager.get();
  rig.runtime->setSlotCardsRestored([manager](const std::string& machine, const std::vector<ember::contracts::hardware::SlotCard>& cards) { manager->slotCardsRestored(machine, cards); });
  rig.manager->setRom(rig.setParams("bt686", rig.write("bt686.rom", rom)));
  api::MachinesBootParams bootParams;
  bootParams.machine = "bt686";
  rig.manager->boot(bootParams);
  EXPECT_EQ(cardIn(rig.manager->listSlots(slotsOf("bt686")).slots, 3), "memory128");
  rig.runtime->saveState("with-card");
  api::MachinesRemoveCardParams remove;
  remove.machine = "bt686";
  remove.slot = 3;
  rig.manager->removeCard(remove);
  EXPECT_EQ(cardIn(rig.manager->listSlots(slotsOf("bt686")).slots, 3), "");
  rig.runtime->loadState("with-card");
  EXPECT_EQ(cardIn(rig.manager->listSlots(slotsOf("bt686")).slots, 3), "memory128") << "读档把卡插回去，记住的槽位跟着存档";
}

TEST(MachineManager, ImportedRomCardsLandInTheCardDirectoryAndAreListedForTheSlotsThatTakeThem) {
  Rig rig;
  api::MachinesImportCardRomParams params;
  params.machine = "pec9588";
  params.slot = 2;
  params.path = rig.write("PB Card.rom", std::vector<std::uint8_t>(64, 0x11));
  const auto imported = rig.manager->importCardRom(params).slots;
  EXPECT_EQ(cardIn(imported, 2), "rom");
  ASSERT_TRUE(imported[0].card.has_value());
  EXPECT_EQ(imported[0].card->kind, "rom");
  EXPECT_EQ(imported[0].card->name, "PB Card.rom");
  EXPECT_EQ(*imported[0].card->file, "PB Card.rom");
  EXPECT_EQ(choicesOf(imported, 3), std::vector<std::string>{"PB Card.rom"}) << "另一个槽也能选到这张卡";
  const auto stored = rig.storage->listCards("pec9588");
  ASSERT_EQ(stored.size(), 1U);
  EXPECT_EQ(stored[0].fileName, "PB Card.rom");
  EXPECT_EQ(rig.storage->listCards("apple2").size(), 0U);

  // 同名文件直接覆盖
  params.slot = 3;
  params.path = rig.write("PB Card.rom", std::vector<std::uint8_t>(128, 0x22));
  const auto again = rig.manager->importCardRom(params).slots;
  EXPECT_EQ(rig.storage->loadCard("pec9588", "PB Card.rom").size(), 128U);
  EXPECT_EQ(cardIn(again, 3), "rom");
  EXPECT_EQ(cardIn(again, 2), "") << "一张卡只能插在一个槽里，从槽 2 换到了槽 3";
}

TEST(MachineManager, ARomCardCanBeInsertedFromTheCardDirectoryAndRemovingItKeepsTheFile) {
  Rig rig;
  rig.storage->storeCard("pec9588", "Card.rom", std::vector<std::uint8_t>(16, 0x33));
  api::MachinesInsertCardParams params;
  params.machine = "pec9588";
  params.slot = 3;
  params.file = "Card.rom";
  const auto inserted = rig.manager->insertCard(params).slots;
  EXPECT_EQ(cardIn(inserted, 3), "rom");
  params.file = "Missing.rom";
  EXPECT_EQ(errorCodeOf([&] { rig.manager->insertCard(params); }), api::ERROR_CARD_FILE_MISSING);
  api::MachinesRemoveCardParams remove;
  remove.machine = "pec9588";
  remove.slot = 3;
  EXPECT_EQ(cardIn(rig.manager->removeCard(remove).slots, 3), "");
  EXPECT_EQ(rig.storage->listCards("pec9588").size(), 1U) << "拔出只是拔出，文件留在卡目录里";
  params.machine = "apple2";
  params.file = "Card.rom";
  EXPECT_EQ(errorCodeOf([&] { rig.manager->insertCard(params); }), api::ERROR_CARD_NOT_ALLOWED) << "苹果的槽不接受 ROM 卡";
}

TEST(MachineManager, ImportingAnInvalidCardFileIsRejected) {
  Rig rig;
  api::MachinesImportCardRomParams params;
  params.machine = "pec9588";
  params.slot = 2;
  params.path = rig.write("Card.bin", std::vector<std::uint8_t>(16, 1));
  EXPECT_EQ(errorCodeOf([&] { rig.manager->importCardRom(params); }), api::ERROR_CARD_FILE_INVALID) << "扩展名必须是 .rom";
  params.path = rig.write("Empty.rom", {});
  EXPECT_EQ(errorCodeOf([&] { rig.manager->importCardRom(params); }), api::ERROR_CARD_FILE_INVALID);
  params.path = rig.write("Huge.rom", std::vector<std::uint8_t>(4 * 1024 * 1024 + 1, 1));
  EXPECT_EQ(errorCodeOf([&] { rig.manager->importCardRom(params); }), api::ERROR_CARD_FILE_INVALID);
  params.path = (rig.dir.path() / "nowhere.rom").string();
  EXPECT_EQ(errorCodeOf([&] { rig.manager->importCardRom(params); }), api::ERROR_FILE_NOT_FOUND);
  params.path = rig.write("Good.rom", std::vector<std::uint8_t>(16, 1));
  params.slot = 3;
  params.machine = "apple2";
  EXPECT_EQ(errorCodeOf([&] { rig.manager->importCardRom(params); }), api::ERROR_CARD_NOT_ALLOWED);
  params.machine = "pec9588";
  params.slot = 4;
  EXPECT_EQ(errorCodeOf([&] { rig.manager->importCardRom(params); }), api::ERROR_NO_SUCH_SLOT);
  EXPECT_EQ(rig.events->count("machines.changed"), 0);
  EXPECT_TRUE(rig.storage->listCards("pec9588").empty());
}

TEST(MachineManager, BbkYuyin2AcceptsOnly512KilobyteCards) {
  Rig rig;
  const std::vector<std::uint8_t> shortCard(512 * 1024 - 1, 0x11);
  api::MachinesImportCardRomParams importParams;
  importParams.machine = "bbkyuyin2";
  importParams.slot = 1;
  importParams.path = rig.write("short.rom", shortCard);
  EXPECT_EQ(errorCodeOf([&] { rig.manager->importCardRom(importParams); }), api::ERROR_CARD_FILE_INVALID);
  EXPECT_TRUE(rig.storage->listCards("bbkyuyin2").empty());

  /* 卡目录里已有的不合格文件不显示，也不能经调试接口插入。 */
  rig.storage->storeCard("bbkyuyin2", "short.rom", shortCard);
  EXPECT_TRUE(choicesOf(rig.manager->listSlots(slotsOf("bbkyuyin2")).slots, 1).empty());
  api::MachinesInsertCardParams insertParams;
  insertParams.machine = "bbkyuyin2";
  insertParams.slot = 1;
  insertParams.file = "short.rom";
  EXPECT_EQ(errorCodeOf([&] { rig.manager->insertCard(insertParams); }), api::ERROR_CARD_FILE_INVALID);

  /* 从目录批量添加时，不合格文件按认不出跳过。 */
  rig.put("pack/bbkyuyin2/cards/short.rom", shortCard);
  api::MachinesSetRomsParams batchParams;
  batchParams.path = rig.packDirectory();
  const auto batch = rig.manager->setRoms(batchParams);
  EXPECT_EQ(batch.cards, 0);
  ASSERT_EQ(batch.skipped.size(), 1U);
  EXPECT_EQ(batch.skipped[0].reason, "unrecognized");

  importParams.path = rig.write("good.rom", std::vector<std::uint8_t>(512 * 1024, 0x22));
  const auto imported = rig.manager->importCardRom(importParams).slots;
  EXPECT_EQ(cardIn(imported, 1), "rom");
  EXPECT_EQ(choicesOf(imported, 1), std::vector<std::string>{"good.rom"});
}

/* ---------------------------------------------------------------- 端口 */

api::MachinesListPortsParams portsOfMachine(const std::string& machine) {
  api::MachinesListPortsParams params;
  params.machine = machine;
  return params;
}

api::MachinesSetPortDeviceParams setPort(const std::string& machine, const std::string& port, const std::string& device) {
  api::MachinesSetPortDeviceParams params;
  params.machine = machine;
  params.port = port;
  params.device = device;
  return params;
}

/** 端口现在接的设备；机型没有这个端口时为空串。 */
std::string deviceOn(const std::vector<api::PortInfo>& ports, const std::string& port) {
  for (const auto& item : ports) {
    if (item.port == port) return item.device;
  }
  return {};
}

const api::PortInfo* portOf(const std::vector<api::PortInfo>& ports, const std::string& port) {
  for (const auto& item : ports) {
    if (item.port == port) return &item;
  }
  return nullptr;
}

TEST(MachineManager, ListPortsGivesEachMachinesDefaultDevicesAndChoices) {
  Rig rig;
  const auto sb2000 = rig.manager->listPorts(portsOfMachine("sb2000")).ports;
  ASSERT_EQ(sb2000.size(), 4U);
  EXPECT_EQ(deviceOn(sb2000, "pad1"), "joypad");
  EXPECT_EQ(deviceOn(sb2000, "pad2"), "joypad");
  EXPECT_EQ(deviceOn(sb2000, "parallel"), "printer");
  EXPECT_EQ(deviceOn(sb2000, "serial"), "mouse") << "小霸王 2000 的鼠标在串口上，手柄口没有鼠标";
  EXPECT_EQ(portOf(sb2000, "pad1")->choices, (std::vector<std::string>{"joypad", "none"}));
  EXPECT_EQ(portOf(sb2000, "serial")->choices, (std::vector<std::string>{"mouse", "none"}));

  const auto yuxing = rig.manager->listPorts(portsOfMachine("yuxing98")).ports;
  ASSERT_EQ(yuxing.size(), 3U);
  EXPECT_EQ(deviceOn(yuxing, "pad1"), "mouse") << "口 1 默认鼠标（主菜单读口 1），口 2 默认手柄，并口接打印机";
  EXPECT_EQ(deviceOn(yuxing, "pad2"), "joypad");
  EXPECT_EQ(deviceOn(yuxing, "parallel"), "printer");
  EXPECT_EQ(portOf(yuxing, "pad1")->choices, (std::vector<std::string>{"mouse", "joypad", "none"}));
  EXPECT_EQ(portOf(yuxing, "pad2")->choices, (std::vector<std::string>{"joypad", "mouse", "modem", "none"})) << "调制解调器在手柄口 2";
  EXPECT_FALSE(portOf(yuxing, "pad1")->occupiedBy.has_value()) << "并口接打印机不占手柄口";

  const auto sb97 = rig.manager->listPorts(portsOfMachine("sb97")).ports;
  ASSERT_EQ(sb97.size(), 3U) << "小霸王 97：两个手柄口与并口";
  EXPECT_EQ(deviceOn(sb97, "pad2"), "joypad");
  EXPECT_EQ(deviceOn(sb97, "parallel"), "printer");
  const auto bbg98 = rig.manager->listPorts(portsOfMachine("bbg98")).ports;
  ASSERT_EQ(bbg98.size(), 3U) << "步步高：两个手柄口与并口，9 针串口没有产品接过、不做成端口";
  EXPECT_EQ(deviceOn(bbg98, "pad2"), "mouse") << "手柄口 2 默认接鼠标";
  EXPECT_EQ(portOf(bbg98, "pad2")->choices, (std::vector<std::string>{"mouse", "joypad", "none"})) << "鼠标插在 15 针的手柄口 2 上";
  EXPECT_EQ(portOf(bbg98, "serial"), nullptr);
  EXPECT_EQ(rig.manager->listPorts(portsOfMachine("bbg1")).ports.size(), 3U);
  for (const char* id : {"bungv10a", "bungv15a", "bungkw2000", "bungkw3000"}) EXPECT_EQ(rig.manager->listPorts(portsOfMachine(id)).ports.size(), 3U) << id;

  for (const char* id : {"plq", "qls"}) EXPECT_TRUE(rig.manager->listPorts(portsOfMachine(id)).ports.empty()) << "声像卡没有对外的端口，只有磁带机";
  const auto fc = rig.manager->listPorts(portsOfMachine("fc")).ports;
  ASSERT_EQ(fc.size(), 2U);
  EXPECT_EQ(portOf(fc, "pad1")->choices, (std::vector<std::string>{"joypad"})) << "经典 FC 的手柄口不能换设备";
  const auto bit79 = rig.manager->listPorts(portsOfMachine("bit79")).ports;
  ASSERT_EQ(bit79.size(), 3U) << "普泽 Bit 79：两个手柄口与并口";
  EXPECT_EQ(deviceOn(bit79, "pad1"), "joypad");
  EXPECT_EQ(deviceOn(bit79, "pad2"), "joypad");
  EXPECT_EQ(deviceOn(bit79, "parallel"), "printer");
  EXPECT_EQ(errorCodeOf([&] { static_cast<void>(rig.manager->listPorts(portsOfMachine("nope"))); }), api::ERROR_NOT_FOUND);
}

TEST(MachineManager, ThePrinterPortOfTheAppleAndCecMachinesIsOnThePrinterCard) {
  Rig rig;
  EXPECT_EQ(deviceOn(rig.manager->listPorts(portsOfMachine("apple2e")).ports, "parallel"), "printer") << "默认槽 1 插着打印卡";
  api::MachinesRemoveCardParams remove;
  remove.machine = "apple2e";
  remove.slot = 1;
  rig.manager->removeCard(remove);
  const auto without = rig.manager->listPorts(portsOfMachine("apple2e")).ports;
  EXPECT_EQ(portOf(without, "parallel"), nullptr) << "没有打印卡就没有并口";
  EXPECT_NE(portOf(without, "pad1"), nullptr);
  EXPECT_EQ(errorCodeOf([&] { rig.manager->setPortDevice(setPort("apple2e", "parallel", "none")); }), api::ERROR_NO_SUCH_PORT);
  rig.manager->insertCard(builtinCard("apple2e", 3, "printer"));
  EXPECT_EQ(deviceOn(rig.manager->listPorts(portsOfMachine("apple2e")).ports, "parallel"), "printer");
  EXPECT_EQ(deviceOn(rig.manager->listPorts(portsOfMachine("cec2000")).ports, "parallel"), "printer");
}

TEST(MachineManager, ASetPortDeviceIsRememberedPerMachineAndPublishesAnEvent) {
  Rig rig;
  const auto changed = rig.manager->setPortDevice(setPort("sb2000", "pad2", "none")).ports;
  EXPECT_EQ(deviceOn(changed, "pad2"), "none");
  EXPECT_EQ(deviceOn(rig.manager->listPorts(portsOfMachine("sb2000")).ports, "pad2"), "none");
  EXPECT_EQ(deviceOn(rig.manager->listPorts(portsOfMachine("pec9588")).ports, "pad2"), "joypad") << "每个机型各自记住";
  EXPECT_EQ(rig.events->count("machines.portsChanged"), 1);

  rig.manager->setPortDevice(setPort("sb2000", "pad2", "none"));
  EXPECT_EQ(rig.events->count("machines.portsChanged"), 1) << "没有变化时不发事件";
  rig.manager->setPortDevice(setPort("sb2000", "pad2", "joypad"));
  EXPECT_EQ(rig.events->count("machines.portsChanged"), 2);
}

TEST(MachineManager, AMouseOrPrinterIsOnOnePortAndTheOldPortGoesBackToItsDefault) {
  Rig rig;
  auto ports = rig.manager->listPorts(portsOfMachine("yuxing98")).ports;
  EXPECT_EQ(deviceOn(ports, "pad1"), "mouse") << "默认口 1 接鼠标";
  ports = rig.manager->setPortDevice(setPort("yuxing98", "pad2", "mouse")).ports;
  EXPECT_EQ(deviceOn(ports, "pad1"), "joypad") << "口 1 的默认是鼠标，让出后回到手柄而不是鼠标自己";
  EXPECT_EQ(deviceOn(ports, "pad2"), "mouse");
  EXPECT_EQ(deviceOn(ports, "pad1"), "joypad") << "鼠标换到另一个口，原来的口回到手柄";
  ports = rig.manager->setPortDevice(setPort("yuxing98", "parallel", "none")).ports;
  EXPECT_EQ(deviceOn(ports, "parallel"), "none");
  EXPECT_EQ(deviceOn(ports, "pad2"), "mouse") << "并口拔下打印机不影响手柄口上的鼠标";
  ports = rig.manager->setPortDevice(setPort("yuxing98", "parallel", "printer")).ports;
  EXPECT_EQ(deviceOn(ports, "parallel"), "printer");
  EXPECT_EQ(deviceOn(ports, "pad2"), "mouse") << "鼠标与打印机可以同时接着";
  ports = rig.manager->setPortDevice(setPort("yuxing98", "pad1", "mouse")).ports;
  EXPECT_EQ(deviceOn(ports, "pad1"), "mouse");
  EXPECT_EQ(deviceOn(ports, "pad2"), "joypad") << "鼠标换到另一个口，原来的口回到手柄";
  ports = rig.manager->setPortDevice(setPort("yuxing98", "pad2", "modem")).ports;
  EXPECT_EQ(deviceOn(ports, "pad2"), "modem");
  EXPECT_EQ(deviceOn(ports, "pad1"), "mouse") << "调制解调器与鼠标可以同时接着";
}

TEST(MachineManager, SetPortDeviceRejectsAnUnknownPortOrADeviceThePortCannotTake) {
  Rig rig;
  EXPECT_EQ(errorCodeOf([&] { rig.manager->setPortDevice(setPort("sb97", "serial", "mouse")); }), api::ERROR_NO_SUCH_PORT) << "小霸王 97 没有串口";
  EXPECT_EQ(errorCodeOf([&] { rig.manager->setPortDevice(setPort("bbg98", "serial", "mouse")); }), api::ERROR_NO_SUCH_PORT) << "步步高的 9 针串口没有产品接过，不做成端口";
  EXPECT_EQ(errorCodeOf([&] { rig.manager->setPortDevice(setPort("bbg98", "pad1", "mouse")); }), api::ERROR_PORT_DEVICE_NOT_ALLOWED) << "步步高的鼠标只插手柄口 2";
  EXPECT_EQ(errorCodeOf([&] { rig.manager->setPortDevice(setPort("sb2000", "pad1", "mouse")); }), api::ERROR_PORT_DEVICE_NOT_ALLOWED) << "小霸王 2000 的鼠标在串口上";
  EXPECT_EQ(errorCodeOf([&] { rig.manager->setPortDevice(setPort("sb2000", "serial", "joypad")); }), api::ERROR_PORT_DEVICE_NOT_ALLOWED);
  EXPECT_EQ(errorCodeOf([&] { rig.manager->setPortDevice(setPort("fc", "pad1", "none")); }), api::ERROR_PORT_DEVICE_NOT_ALLOWED);
  EXPECT_EQ(errorCodeOf([&] { rig.manager->setPortDevice(setPort("yuxing98", "pad1", "modem")); }), api::ERROR_PORT_DEVICE_NOT_ALLOWED) << "调制解调器只在手柄口 2";
  EXPECT_EQ(errorCodeOf([&] { rig.manager->setPortDevice(setPort("yuxing98", "pad1", "printer")); }), api::ERROR_PORT_DEVICE_NOT_ALLOWED) << "裕兴的打印机接在并口上";
  EXPECT_EQ(errorCodeOf([&] { rig.manager->setPortDevice(setPort("yuxing98", "pad2", "printer")); }), api::ERROR_PORT_DEVICE_NOT_ALLOWED);
  EXPECT_EQ(errorCodeOf([&] { rig.manager->setPortDevice(setPort("nope", "pad1", "joypad")); }), api::ERROR_NOT_FOUND);
  EXPECT_EQ(rig.events->count("machines.portsChanged"), 0);
}

TEST(MachineManager, Bt686ParallelPrinterOccupiesPad2) {
  Rig rig;
  auto ports = rig.manager->listPorts(portsOfMachine("bt686")).ports;
  ASSERT_NE(portOf(ports, "pad2"), nullptr);
  ASSERT_TRUE(portOf(ports, "pad2")->occupiedBy.has_value());
  EXPECT_EQ(*portOf(ports, "pad2")->occupiedBy, "parallel") << "并口接着打印机时占用手柄口 2";
  EXPECT_FALSE(portOf(ports, "pad1")->occupiedBy.has_value());
  EXPECT_EQ(errorCodeOf([&] { rig.manager->setPortDevice(setPort("bt686", "pad2", "none")); }), api::ERROR_PORT_DEVICE_NOT_ALLOWED);
  rig.manager->setPortDevice(setPort("bt686", "parallel", "none"));
  ports = rig.manager->listPorts(portsOfMachine("bt686")).ports;
  EXPECT_FALSE(portOf(ports, "pad2")->occupiedBy.has_value()) << "打印机拔下后手柄口 2 回来";
  EXPECT_EQ(deviceOn(rig.manager->setPortDevice(setPort("bt686", "pad2", "none")).ports, "pad2"), "none");
  const auto bt040 = rig.manager->listPorts(portsOfMachine("bt040")).ports;
  ASSERT_TRUE(portOf(bt040, "pad2")->occupiedBy.has_value()) << "BT040 同样占用";
}

TEST(MachineManager, BbkYuyin2ParallelPrinterOccupiesPad1) {
  Rig rig;
  auto ports = rig.manager->listPorts(portsOfMachine("bbkyuyin2")).ports;
  ASSERT_NE(portOf(ports, "pad1"), nullptr);
  ASSERT_TRUE(portOf(ports, "pad1")->occupiedBy.has_value());
  EXPECT_EQ(*portOf(ports, "pad1")->occupiedBy, "parallel");
  ASSERT_NE(portOf(ports, "pad2"), nullptr);
  EXPECT_FALSE(portOf(ports, "pad2")->occupiedBy.has_value());
  EXPECT_EQ(errorCodeOf([&] { rig.manager->setPortDevice(setPort("bbkyuyin2", "pad1", "none")); }), api::ERROR_PORT_DEVICE_NOT_ALLOWED);
  rig.manager->setPortDevice(setPort("bbkyuyin2", "parallel", "none"));
  ports = rig.manager->listPorts(portsOfMachine("bbkyuyin2")).ports;
  EXPECT_FALSE(portOf(ports, "pad1")->occupiedBy.has_value());
  EXPECT_EQ(deviceOn(rig.manager->setPortDevice(setPort("bbkyuyin2", "pad1", "none")).ports, "pad1"), "none");
}

TEST(MachineManager, PortsReachTheRunningMachineAndTheBootedMachineKeepsThem) {
  Rig rig;
  rig.manager->setRom(rig.setParams("sb2000", rig.write("SB2K.rom", romFile())));
  api::MachinesBootParams boot;
  boot.machine = "sb2000";
  rig.manager->boot(boot);
  ASSERT_TRUE(waitFor([&] { return rig.frames->count() >= 5; }));
  EXPECT_TRUE(rig.runtime->status().mouse) << "默认串口接着鼠标";
  rig.manager->setPortDevice(setPort("sb2000", "serial", "none"));
  EXPECT_FALSE(rig.runtime->status().mouse) << "串口拔下鼠标后，运行中的主机立即没有鼠标";
  rig.manager->boot(boot);
  ASSERT_TRUE(waitFor([&] { return rig.frames->count() >= 10; }));
  EXPECT_FALSE(rig.runtime->status().mouse) << "重新开机沿用记住的接法";
  rig.manager->setPortDevice(setPort("sb2000", "serial", "mouse"));
  EXPECT_TRUE(rig.runtime->status().mouse);
}

TEST(MachineManager, ASavedStateCarriesThePortsAndLoadingItPutsThemBack) {
  Rig rig;
  rig.manager->setRom(rig.setParams("sb2000", rig.write("SB2K.rom", romFile())));
  api::MachinesBootParams boot;
  boot.machine = "sb2000";
  rig.manager->boot(boot);
  ASSERT_TRUE(waitFor([&] { return rig.frames->count() >= 5; }));
  rig.manager->setPortDevice(setPort("sb2000", "serial", "none"));
  rig.runtime->saveState("without-mouse");
  rig.manager->setPortDevice(setPort("sb2000", "serial", "mouse"));
  ASSERT_TRUE(rig.runtime->status().mouse);
  rig.runtime->loadState("without-mouse");
  EXPECT_FALSE(rig.runtime->status().mouse) << "读档按存档里的接法接回设备";
  EXPECT_EQ(deviceOn(rig.manager->listPorts(portsOfMachine("sb2000")).ports, "serial"), "none") << "端口行也跟着恢复";
  rig.manager->boot(boot);
  ASSERT_TRUE(waitFor([&] { return rig.frames->count() >= 10; }));
  EXPECT_FALSE(rig.runtime->status().mouse) << "读档后重新开机沿用存档里的接法";
}

}  /* namespace */
