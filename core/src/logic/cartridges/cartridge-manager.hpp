/*
 * ------------------------------------------------------------------------
 * 名称：cartridge-manager.hpp
 * 说明：卡带服务的实现：读取 NES 文件或 .enes 游戏包、解析并匹配插件、交给运行服务装配主机并插入卡槽，装配完成后发 cartridges.loaded；
 *       也负责把当前卡带与开机插件导出成 .enes 游戏包。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-14
 * 备注：读文件、解析与匹配在请求线程完成，不碰硬件状态；装配主机与插入卡槽由运行服务在模拟线程完成。
 *       .enes 只用包内插件匹配与开机；导出材料在加载时记住，取出卡带时清空。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "contracts/cartridges/cartridge-file-reader.hpp"
#include "contracts/cartridges/cartridge-file-writer.hpp"
#include "contracts/cartridges/cartridge-loader.hpp"
#include "contracts/cartridges/cartridge-package.hpp"
#include "contracts/cartridges/cartridge-service.hpp"
#include "contracts/mappers/mapper-service.hpp"
#include "contracts/runtime/runtime-service.hpp"
#include "platform/events/event-sink.hpp"

namespace ember::logic::cartridges {

/**
 * 认出 NES 的程序区是整机机型的 BIOS：是则给出版本名，不是则为空。
 * 由装配注入（对照 logic/machines/known-roms 的已知 ROM 表）；为空时不做这项检查。
 */
using MachineRomRecognizer = std::function<std::optional<std::string>(std::uint32_t crc32)>;

/** 卡带服务。 */
class CartridgeManager final : public contracts::cartridges::CartridgeService {
 public:
  CartridgeManager(std::shared_ptr<contracts::cartridges::CartridgeFileReader> files, std::shared_ptr<contracts::cartridges::CartridgeFileWriter> writer,
                   std::shared_ptr<contracts::cartridges::CartridgePackageCodec> packages, std::shared_ptr<contracts::cartridges::CartridgeLoader> loader,
                   std::shared_ptr<contracts::mappers::MapperService> mappers, std::shared_ptr<contracts::runtime::RuntimeService> runtime,
                   std::shared_ptr<platform::EventSink> events, MachineRomRecognizer machineRom = {});

  contracts::cartridges::CartridgesLoadResult load(const contracts::cartridges::CartridgesLoadParams& params) override;
  contracts::cartridges::CartridgesExportPackageResult exportPackage(const contracts::cartridges::CartridgesExportPackageParams& params) override;
  contracts::cartridges::CartridgesEjectResult eject() override;
  contracts::cartridges::CartridgesParseHeaderResult parseHeader(const contracts::cartridges::CartridgesParseHeaderParams& params) override;
  [[nodiscard]] contracts::cartridges::CartridgesInfoResult info() const override;

 private:
  /** 当前卡带的导出材料：加载时记住，取出卡带时清空。 */
  struct ExportMaterial {
    /** 加载时的路径（.nes 或 .enes）。 */
    std::string source;
    /** 游戏包里的 NES 文件名。 */
    std::string nesName;
    /** .enes 解出的 NES 内容；普通 .nes 为空，导出时重读文件。 */
    std::optional<std::vector<std::uint8_t>> nes;
    /** 游戏包里的插件包文件名。 */
    std::string emapName;
    /** .enes 解出的插件包；普通 .nes 为空，导出时从插件登记取。 */
    std::optional<std::vector<std::uint8_t>> emap;
    /** 普通 .nes 加载时的开机插件标识。 */
    std::string pluginId;
  };

  /** 程序区是已知整机 BIOS 时报错，提示用机型开机。 */
  void checkMachineRom(std::uint32_t crc32Prg) const;

  std::shared_ptr<contracts::cartridges::CartridgeFileReader> files_;
  std::shared_ptr<contracts::cartridges::CartridgeFileWriter> writer_;
  std::shared_ptr<contracts::cartridges::CartridgePackageCodec> packages_;
  std::shared_ptr<contracts::cartridges::CartridgeLoader> loader_;
  std::shared_ptr<contracts::mappers::MapperService> mappers_;
  std::shared_ptr<contracts::runtime::RuntimeService> runtime_;
  std::shared_ptr<platform::EventSink> events_;
  MachineRomRecognizer machineRom_;
  /** 导出材料的锁：加载、导出与取出卡带可能在不同请求线程。 */
  std::mutex materialMutex_;
  std::optional<ExportMaterial> material_;
};

}  // namespace ember::logic::cartridges
