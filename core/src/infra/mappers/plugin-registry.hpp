/*
 * ------------------------------------------------------------------------
 * 名称：plugin-registry.hpp
 * 说明：mapper 插件的登记与管理：读取预装目录与用户目录的插件包，
 *       安装、卸载、启停，按卡带描述匹配插件，并用匹配到的插件创建卡带。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-14
 * 备注：规则见 docs/03-mapper插件规范.md 第 4.2、5、7 节。
 *       开发目录里的插件优先于同标识的其他来源，其余版本高的生效，版本相同时用户安装的优先；
 *       用户目录为空时安装只保存在内存里（测试用）。线程安全：请求线程与模拟线程可以同时使用。
 *       后续阶段：冲突时用户选择并记住（本阶段条件数相同即报冲突）。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <vector>

#include "contracts/hardware/mapper-circuit-catalog.hpp"
#include "contracts/mappers/mapper-factory.hpp"
#include "contracts/mappers/mapper-service.hpp"
#include "infra/mappers/emap-package.hpp"
#include "infra/mappers/loaded-plugin.hpp"
#include "infra/mappers/plugin-info.hpp"
#include "infra/mappers/script-runtime.hpp"
#include "platform/events/event-sink.hpp"
#include "platform/logging/error-log.hpp"
#include "contracts/hardware/cartridge-host.hpp"
#include "contracts/hardware/hardware-catalog.hpp"

namespace ember::infra::mappers {

/** 主机型号目录：程序里已有的主机型号名。插件的 host 按它检查。 */
struct HostCatalog {
  std::set<std::string> hosts;
};

/** 插件登记的配置。 */
struct PluginRegistryOptions {
  /** 预装插件目录，只读；不存在时视为没有预装插件。 */
  std::filesystem::path bundledDirectory;
  /** 用户插件目录；为空时安装只保存在内存里。 */
  std::filesystem::path userDirectory;
  /**
   * 取开发目录的函数（每次读取时调用）：
   * 目录下每个子目录是一个未打包的插件；为空函数或返回空路径时不用开发目录。
   */
  std::function<std::filesystem::path()> developmentDirectory;
  HostCatalog hosts;
  /** 错误日志，可以为空；跳过不合格的插件包时写入。 */
  std::shared_ptr<platform::ErrorLog> errors;
  /** 事件发布，可以为空；插件变化时发布 mappers.changed。 */
  std::shared_ptr<platform::EventSink> events;
  /** 创建卡带时脚本的执行限制。 */
  ScriptLimits limits;
  /**
   * 电路目录：插件清单里的 circuits 按它创建主机里已有的 mapper 电路；
   * 为空时引用电路的插件无法安装。
   */
  std::shared_ptr<const contracts::hardware::CircuitCatalog> circuits;
  /** 设备目录：插件清单里的 hardware 按它检查设备类型与选项；为空时声明了设备的插件无法安装。 */
  std::shared_ptr<const contracts::hardware::HardwareCatalog> devices;
  /**
   * 扫描校验结果的缓存文件：记下已通过完整检查（含脚本试创建）的包指纹，
   * 下次启动扫描到同样的包只解析清单，不再逐个创建脚本探针；
   * 安装与开发目录仍每次完整检查。为空时不缓存，扫描也逐个试创建。
   */
  std::filesystem::path validationCacheFile;
};

/** 插件登记。 */
class PluginRegistry final : public contracts::mappers::MapperService, public contracts::mappers::MapperFactory {
 public:
  /** 创建并读取预装目录与用户目录。 */
  explicit PluginRegistry(PluginRegistryOptions options);

  /* MapperService */
  [[nodiscard]] contracts::mappers::MappersListResult list() const override;
  [[nodiscard]] contracts::mappers::MappersInfoResult info(const std::string& id) const override;
  contracts::mappers::MappersInstallResult install(const std::string& path) override;
  void uninstall(const std::string& id) override;
  contracts::mappers::MappersSetEnabledResult setEnabled(const std::string& id, bool enabled) override;
  contracts::mappers::MappersReloadResult reload() override;
  [[nodiscard]] std::vector<std::uint8_t> exportPackage(const std::string& id) const override;

  /* MapperFactory */
  [[nodiscard]] contracts::mappers::MapperMatch match(const contracts::mappers::CartridgeDescription& description) const override;
  [[nodiscard]] contracts::mappers::MapperMatch matchPackage(std::span<const std::uint8_t> package, const contracts::mappers::CartridgeDescription& description) const override;
  [[nodiscard]] std::unique_ptr<contracts::mappers::MapperCartridge> create(const contracts::mappers::MapperMatch& match, const contracts::mappers::CartridgeImage& image,
                                                                            contracts::hardware::IrqOutput& irq, contracts::hardware::CartridgeHost& pads) override;

  /**
   * 安装内存里的插件包：检查全部内容（含试加载脚本），通过后放进用户目录。
   * @throws shared::CoreError mappers.invalidPackage、mappers.hostUnknown、mappers.limitExceeded。
   */
  contracts::mappers::MapperSummary installPackage(std::span<const std::uint8_t> bytes);

 private:
  struct Entry {
    std::shared_ptr<const LoadedPlugin> plugin;
    PluginSource source{PluginSource::User};
    /** 用户安装的插件包文件；开发目录的插件是它的目录；只在内存里的插件与预装插件为空。 */
    std::filesystem::path file;
  };

  [[nodiscard]] std::shared_ptr<const LoadedPlugin> checkPackage(std::span<const std::uint8_t> bytes) const;
  /** 解析清单并检查主机型号与硬件声明，不创建脚本探针。 */
  [[nodiscard]] std::shared_ptr<const LoadedPlugin> preparePlugin(const EmapPackage& package) const;
  /** 完整检查已读出的插件内容（含脚本试创建；安装与开发目录都走这里）。 */
  [[nodiscard]] std::shared_ptr<const LoadedPlugin> checkContents(const EmapPackage& package) const;
  /** 扫描用的检查：包指纹在缓存里时只解析清单，否则完整检查并记入缓存。 */
  [[nodiscard]] std::shared_ptr<const LoadedPlugin> checkScannedPackage(const std::vector<std::uint8_t>& bytes);
  void scanDirectory(const std::filesystem::path& directory, PluginSource source, std::vector<Entry>& into);
  /** 扫描开发目录：每个子目录是一个未打包的插件（每次都完整检查），不合格的跳过并写错误日志。 */
  void scanDevelopmentDirectory(std::vector<Entry>& into) const;
  /** 读校验缓存文件；读不出或格式不对时当作没有缓存。 */
  void loadValidationCache();
  /** 把本次扫描见过的指纹写回缓存文件（淘汰没见过的）；写不出时不影响使用。 */
  void saveValidationCache();
  void loadDisabled();
  void saveDisabled(const std::set<std::string>& disabled) const;
  /**
   * 每个标识生效的条目：开发目录的优先，其余版本高的生效，
   * 版本相同时用户安装的优先，按标识排序。调用方必须持有 mutex_。
   */
  [[nodiscard]] std::vector<Entry> effectiveEntriesLocked() const;
  [[nodiscard]] std::optional<Entry> findEffectiveLocked(const std::string& id) const;
  void publishChanged(const std::string* id) const;
  void logError(const std::string& code, const std::string& message, const std::string& file) const;

  PluginRegistryOptions options_;
  mutable std::mutex mutex_;
  std::vector<Entry> entries_;
  std::set<std::string> disabled_;
  /** 校验缓存的锁：扫描在登记锁之外进行，缓存由它保护。 */
  std::mutex cacheMutex_;
  /** 已通过完整检查的包指纹（从缓存文件读入，本次扫描新通过的也加入）。 */
  std::set<std::string> validatedCache_;
  /** 本次扫描见过的包指纹，写回缓存时只留这些。 */
  std::set<std::string> validatedSeen_;
};

}  /* namespace ember::infra::mappers */
