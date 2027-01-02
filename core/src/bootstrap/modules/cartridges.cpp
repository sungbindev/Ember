/*
 * ------------------------------------------------------------------------
 * 名称：cartridges.cpp
 * 说明：卡带模块的登记：创建 NES 文件与 .enes 游戏包的装载实现、游戏包编解码与卡带服务，登记 cartridges.* 请求。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-14
 * 备注：取用 mappers 模块的卡带工厂与插件管理、runtime 模块的运行服务，须排在它们之后登记。
 * ------------------------------------------------------------------------
 */

#include "bootstrap/modules/cartridges.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include "contracts/cartridges/cartridge-loader.hpp"
#include "contracts/cartridges/cartridge-service.hpp"
#include "contracts/mappers/mapper-factory.hpp"
#include "contracts/mappers/mapper-service.hpp"
#include "contracts/runtime/runtime-service.hpp"
#include "infra/cartridges/disk-cartridge-file-reader.hpp"
#include "infra/cartridges/disk-cartridge-file-writer.hpp"
#include "infra/cartridges/enes-package.hpp"
#include "logic/cartridges/cartridge-manager.hpp"
#include "logic/cartridges/ines-cartridge-loader.hpp"
#include "contracts/machines/known-roms.hpp"
#include "requests/cartridges/cartridges-requests.hpp"

namespace ember::bootstrap {

void registerCartridges(ModuleRegistry& registry) {
  auto loader = std::make_shared<logic::cartridges::InesCartridgeLoader>(registry.services.require<contracts::mappers::MapperFactory>());
  registry.services.provide<contracts::cartridges::CartridgeLoader>(loader);
  // 程序区是已知整机 BIOS 的 NES 不当卡带载入，提示用机型开机（已知 ROM 表在 contracts/machines/known-roms）。
  auto machineRom = [](std::uint32_t crc32) -> std::optional<std::string> {
    if (!contracts::machines::findKnownRom(crc32)) return std::nullopt;
    return contracts::machines::romLabel(crc32, std::string());
  };
  auto service = std::make_shared<logic::cartridges::CartridgeManager>(
      std::make_shared<infra::cartridges::DiskCartridgeFileReader>(), std::make_shared<infra::cartridges::DiskCartridgeFileWriter>(),
      std::make_shared<infra::cartridges::EnesPackageCodec>(), loader, registry.services.require<contracts::mappers::MapperService>(),
      registry.services.require<contracts::runtime::RuntimeService>(), registry.events, machineRom);
  registry.services.provide<contracts::cartridges::CartridgeService>(service);
  requests::cartridges::addCartridgeRequests(registry.requests, service);
}

}  // namespace ember::bootstrap
