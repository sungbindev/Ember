/*
 * ------------------------------------------------------------------------
 * 名称：cartridge-manager.cpp
 * 说明：卡带服务的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-14
 * ------------------------------------------------------------------------
 */

#include "logic/cartridges/cartridge-manager.hpp"

#include <algorithm>
#include <cctype>
#include <optional>
#include <utility>

#include "contracts/cartridges/cartridge-error.hpp"
#include "shared/errors/core-error.hpp"
#include "shared/hash/crc32.hpp"
#include "shared/i18n/i18n.hpp"

namespace ember::logic::cartridges {

using ::ember::i18n::tr;
using ::ember::i18n::trf;

namespace api = contracts::cartridges;

namespace {

/** 8 位大写十六进制，与卡带描述里的写法一致。 */
std::string hex8(std::uint32_t value) {
  static constexpr char DIGITS[] = "0123456789ABCDEF";
  std::string text(8, '0');
  for (int index = 7; index >= 0; --index, value >>= 4) text[static_cast<std::size_t>(index)] = DIGITS[value & 0xFU];
  return text;
}

/** 路径的扩展名是 .enes（不分大小写）。 */
bool isEnesPath(const std::string& path) {
  constexpr std::string_view extension = ".enes";
  if (path.size() <= extension.size()) return false;
  return std::equal(extension.begin(), extension.end(), path.end() - static_cast<std::ptrdiff_t>(extension.size()), [](char expected, char actual) {
    return std::tolower(static_cast<unsigned char>(actual)) == expected;
  });
}

/** 路径里的文件名。 */
std::string fileNameOf(const std::string& path) {
  const std::size_t separator = path.find_last_of("\\/");
  return separator == std::string::npos ? path : path.substr(separator + 1);
}

}  // namespace

CartridgeManager::CartridgeManager(std::shared_ptr<api::CartridgeFileReader> files, std::shared_ptr<api::CartridgeFileWriter> writer,
                                   std::shared_ptr<api::CartridgePackageCodec> packages, std::shared_ptr<api::CartridgeLoader> loader,
                                   std::shared_ptr<contracts::mappers::MapperService> mappers, std::shared_ptr<contracts::runtime::RuntimeService> runtime,
                                   std::shared_ptr<platform::EventSink> events, MachineRomRecognizer machineRom)
    : files_(std::move(files)), writer_(std::move(writer)), packages_(std::move(packages)), loader_(std::move(loader)), mappers_(std::move(mappers)),
      runtime_(std::move(runtime)), events_(std::move(events)), machineRom_(std::move(machineRom)) {}

void CartridgeManager::checkMachineRom(std::uint32_t crc32Prg) const {
  // 程序区是整机机型的 BIOS 时不当卡带载入：这类文件要用“机型”开机。
  // 先于插件匹配判断，免得这类文件因 mapper 号没有插件而报成“没有匹配的插件”。
  if (!machineRom_) return;
  if (const auto version = machineRom_(crc32Prg)) {
    throw shared::CoreError(api::ERROR_MACHINE_ROM,
                            trf("这个 NES 的程序是整机机型的 BIOS（{version}），请在“机型”里选用对应机型开机，不能当作卡带载入", {{"version", *version}}));
  }
}

api::CartridgesLoadResult CartridgeManager::load(const api::CartridgesLoadParams& params) {
  const auto file = files_->read(params.path);
  contracts::runtime::CartridgeInsertion insertion;
  ExportMaterial material;
  material.source = params.path;
  if (isEnesPath(params.path)) {
    /* 游戏包：只用包内插件匹配与开机，不用已安装的插件。 */
    const api::CartridgePackage package = packages_->read(file);
    auto image = loader_->parse(package.nes);
    checkMachineRom(image.description.crc32Prg);
    insertion.match = loader_->matchInPackage(package.emap, image.description);
    insertion.image = std::move(image);
    material.nesName = package.nesName;
    material.nes = package.nes;
    material.emapName = package.emapName;
    material.emap = package.emap;
  } else {
    const auto parsed = loader_->parse(file);
    checkMachineRom(parsed.description.crc32Prg);
    auto plan = loader_->plan(file);
    insertion.image = std::move(plan.image);
    insertion.match = std::move(plan.match);
    material.nesName = fileNameOf(params.path);
    material.pluginId = insertion.match.pluginId;
    material.emapName = insertion.match.pluginId + ".emap";
  }
  insertion.source = params.path;
  insertion.powerOn = params.powerOn.value_or(true);
  insertion.resume = params.resume.value_or(true);
  auto inserted = runtime_->insertCartridge(std::move(insertion));
  {
    const std::lock_guard lock(materialMutex_);
    material_ = std::move(material);
  }
  events_->publish(api::CARTRIDGES_LOADED_EVENT, nlohmann::json(api::CartridgesLoadedData{inserted.cartridge}));
  return api::CartridgesLoadResult{std::move(inserted.cartridge), std::move(inserted.state)};
}

api::CartridgesExportPackageResult CartridgeManager::exportPackage(const api::CartridgesExportPackageParams& params) {
  const auto current = runtime_->cartridge();
  if (!current) throw shared::CoreError(api::ERROR_EMPTY, tr("卡槽是空的，没有插入卡带"));
  ExportMaterial material;
  {
    const std::lock_guard lock(materialMutex_);
    if (!material_ || material_->source != current->path) throw shared::CoreError(api::ERROR_EMPTY, tr("卡槽是空的，没有插入卡带"));
    material = *material_;
  }
  api::CartridgePackage package;
  package.nesName = material.nesName;
  package.nes = material.nes ? *material.nes : files_->read(material.source);
  package.emapName = material.emapName;
  package.emap = material.emap ? *material.emap : mappers_->exportPackage(material.pluginId);
  writer_->write(params.path, packages_->write(package));
  return api::CartridgesExportPackageResult{};
}

api::CartridgesEjectResult CartridgeManager::eject() {
  auto result = api::CartridgesEjectResult{runtime_->ejectCartridge()};
  {
    const std::lock_guard lock(materialMutex_);
    material_.reset();
  }
  return result;
}

api::CartridgesParseHeaderResult CartridgeManager::parseHeader(const api::CartridgesParseHeaderParams& params) {
  const auto file = files_->read(params.path);
  const bool isPackage = isEnesPath(params.path);
  // 游戏包：解析包里的 NES，只用包内插件预览匹配。
  const std::optional<api::CartridgePackage> package = isPackage ? std::optional<api::CartridgePackage>(packages_->read(file)) : std::nullopt;
  const auto image = loader_->parse(package ? package->nes : file);
  const auto& description = image.description;
  api::CartridgesParseHeaderResult result;
  result.package = isPackage;
  result.header.path = params.path;
  result.header.mapper = description.mapper;
  result.header.variant = description.variant;
  result.header.prgSize = static_cast<std::int64_t>(description.prgSize);
  result.header.chrSize = static_cast<std::int64_t>(description.chrSize);
  result.header.mirroring = std::string(contracts::mappers::mirroringName(description.mirroring));
  result.header.battery = description.battery;
  result.header.crc32Prg = hex8(description.crc32Prg);
  result.header.crc32All = hex8(description.crc32All);
  result.header.fileSize = static_cast<std::int64_t>(file.size());
  result.header.crc32File = hex8(shared::crc32(file));
  // 匹配失败是预览的一部分，不当作请求失败。
  try {
    const auto match = package ? loader_->matchInPackage(package->emap, description) : loader_->match(description);
    result.match = api::HeaderMatch{match.pluginId, match.pluginName, match.version, match.host, match.devices};
  } catch (const shared::CoreError& failure) {
    result.matchError = api::MatchFailure{failure.code(), failure.what()};
  }
  return result;
}

api::CartridgesInfoResult CartridgeManager::info() const {
  auto current = runtime_->cartridge();
  if (!current) throw shared::CoreError(api::ERROR_EMPTY, tr("卡槽是空的，没有插入卡带"));
  return api::CartridgesInfoResult{std::move(*current)};
}

}  // namespace ember::logic::cartridges
