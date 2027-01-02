/*
 * ------------------------------------------------------------------------
 * 名称：plugin-registry.cpp
 * 说明：mapper 插件的登记与管理的实现：目录扫描、安装检查、卸载、启停、匹配与创建卡带。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-14
 * 备注：安装检查按 docs/03 第 7 节：包结构与大小、清单符合规范、
 *       apiVersion 受支持、host 里至少有一个存在的主机型号、
 *       main.js 能加载并导出声明的函数（用空卡带试创建一次）。
 *       插件包来自外部：用户目录里的文件名只由插件标识生成（小写字母、
 *       数字与 -），不会写到目录之外。
 * ------------------------------------------------------------------------
 */

#include "infra/mappers/plugin-registry.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <utility>

#include <nlohmann/json.hpp>

#include "contracts/mappers/mapper-error.hpp"
#include "infra/mappers/emap-package.hpp"
#include "infra/mappers/mapper-chip.hpp"
#include "shared/errors/core-error.hpp"
#include "shared/hash/crc32.hpp"
#include "contracts/hardware/cartridge-host.hpp"
#include "shared/i18n/i18n.hpp"

namespace ember::infra::mappers {

using ::ember::i18n::tr;
using ::ember::i18n::trf;

namespace {

namespace fs = std::filesystem;
namespace api = contracts::mappers;
namespace hw = contracts::hardware;

constexpr const char* PACKAGE_EXTENSION = ".emap";
constexpr const char* STATE_FILE = "state.json";

/** 试创建卡带时用的空 IRQ 引脚。 */
class NullIrqOutput final : public contracts::hardware::IrqOutput {
 public:
  void set(bool) override {}
};

/** 试创建卡带时用的空主机：有两个手柄口，设置的按键直接丢弃。 */
class NullCartridgeHost final : public contracts::hardware::CartridgeHost {
 public:
  [[nodiscard]] unsigned padPortCount() const override { return 2; }
  void setButtons(unsigned, std::uint8_t) override {}
};

std::string toUtf8(const fs::path& path) {
  const auto text = path.u8string();
  return std::string(text.begin(), text.end());
}

fs::path fromUtf8(const std::string& text) { return fs::path(std::u8string(text.begin(), text.end())); }

bool isPackageFile(const fs::path& path) {
  std::string extension = toUtf8(path.extension());
  std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return extension == PACKAGE_EXTENSION;
}

std::string join(const std::vector<std::string>& items) {
  std::string text;
  for (const std::string& item : items) text += (text.empty() ? "" : "、") + item;
  return text;
}

/** 读文件，超过 limit 字节或读不了时抛出 mappers.invalidPackage。 */
std::vector<std::uint8_t> readFile(const fs::path& path, std::size_t limit) {
  std::error_code error;
  const auto size = fs::file_size(path, error);
  if (error) throw shared::CoreError(api::ERROR_INVALID_PACKAGE, trf("无法读取插件包：{filename}（{message}）", {{"filename", toUtf8(path.filename())}, {"message", error.message()}}));
  if (size > limit) throw shared::CoreError(api::ERROR_INVALID_PACKAGE, trf("插件包超过 {limit} MB 的上限：{filename}", {{"limit", limit / 1024 / 1024}, {"filename", toUtf8(path.filename())}}));
  std::ifstream stream(path, std::ios::binary);
  if (!stream) throw shared::CoreError(api::ERROR_INVALID_PACKAGE, trf("无法打开插件包：{filename}", {{"filename", toUtf8(path.filename())}}));
  std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
  stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  if (static_cast<std::size_t>(stream.gcount()) != bytes.size()) throw shared::CoreError(api::ERROR_INVALID_PACKAGE, trf("读取插件包时文件被截断：{filename}", {{"filename", toUtf8(path.filename())}}));
  return bytes;
}

/** 先写临时文件再改名，避免写到一半留下半个文件。 */
void writeFileAtomically(const fs::path& path, const std::string& content) {
  std::error_code error;
  fs::create_directories(path.parent_path(), error);
  if (error) throw std::runtime_error(trf("无法创建目录：{message}", {{"message", error.message()}}));
  fs::path temporary = path;
  temporary += ".tmp";
  {
    std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
    stream.write(content.data(), static_cast<std::streamsize>(content.size()));
    stream.flush();
    if (!stream) throw std::runtime_error(trf("无法写入文件：{filename}", {{"filename", toUtf8(path.filename())}}));
  }
  fs::rename(temporary, path, error);
  if (error) {
    fs::remove(temporary, error);
    throw std::runtime_error(trf("无法保存文件：{filename}", {{"filename", toUtf8(path.filename())}}));
  }
}

/** 检查清单里的硬件声明（顶层与全部命名配置）：设备类型在目录里，选项、键位与寄存器名都合格。 */
void checkDeclaredHardware(const Manifest& manifest, const hw::HardwareCatalog* catalog) {
  const auto checkOne = [&](const hw::CartridgeHardware& hardware, const std::string& where) {
    const auto checkDevices = [&](hw::DeviceRole role, const std::vector<hw::HardwareDevice>& devices) {
      for (const hw::HardwareDevice& device : devices) {
        if (catalog == nullptr || !catalog->knows(role, device.type)) {
          throw shared::CoreError(api::ERROR_INVALID_PACKAGE, trf("插件 {id} 的 {where} 里的设备 {id2} 用了主机里没有的类型：{type}", {{"id", manifest.id}, {"where", where}, {"id2", device.id}, {"type", device.type}}));
        }
        const std::string problem = catalog->check(role, device);
        if (!problem.empty()) throw shared::CoreError(api::ERROR_INVALID_PACKAGE, trf("插件 {id} 的 {where} 里的设备 {id2}：{problem}", {{"id", manifest.id}, {"where", where}, {"id2", device.id}, {"problem", problem}}));
      }
    };
    checkDevices(hw::DeviceRole::Port, hardware.ports);
    checkDevices(hw::DeviceRole::Bus, hardware.bus);
  };
  checkOne(manifest.hardware, "hardware");
  for (const auto& [name, profile] : manifest.profiles) checkOne(profile, "profiles." + name);
}

}  /* namespace */

PluginRegistry::PluginRegistry(PluginRegistryOptions options) : options_(std::move(options)) {
  loadDisabled();
  loadValidationCache();
  scanDirectory(options_.bundledDirectory, PluginSource::Bundled, entries_);
  scanDirectory(options_.userDirectory, PluginSource::User, entries_);
  scanDevelopmentDirectory(entries_);
  saveValidationCache();
}

/* ---------------------------------------------------------------- 检查与读取 */

std::shared_ptr<const LoadedPlugin> PluginRegistry::checkPackage(std::span<const std::uint8_t> bytes) const { return checkContents(readEmapPackage(bytes)); }

std::shared_ptr<const LoadedPlugin> PluginRegistry::preparePlugin(const EmapPackage& package) const {
  auto plugin = std::make_shared<LoadedPlugin>();
  plugin->manifest = parseManifest(package.manifestText);
  plugin->script = package.scriptText;
  plugin->hasIcon = package.hasIcon;
  const Manifest& manifest = plugin->manifest;

  std::vector<std::string> knownHosts;
  for (const std::string& host : manifest.host) {
    if (options_.hosts.hosts.contains(host)) knownHosts.push_back(host);
  }
  if (knownHosts.empty()) {
    std::vector<std::string> available;
    for (const auto& host : options_.hosts.hosts) available.push_back(host);
    throw shared::CoreError(api::ERROR_HOST_UNKNOWN, trf("插件 {id} 要求的主机型号 {host} 都不存在；程序支持的型号：{available}", {{"id", manifest.id}, {"host", join(manifest.host)}, {"available", join(available)}}));
  }
  checkDeclaredHardware(manifest, options_.devices.get());
  return plugin;
}

std::shared_ptr<const LoadedPlugin> PluginRegistry::checkContents(const EmapPackage& package) const {
  const std::shared_ptr<const LoadedPlugin> plugin = preparePlugin(package);
  /* 用空卡带试创建一次：检查脚本能加载并导出了清单声明的函数。 */
  NullIrqOutput irq;
  NullCartridgeHost pads;
  const MapperChip probe(plugin, api::CartridgeImage{}, irq, pads, options_.limits, options_.circuits.get());
  return plugin;
}

std::shared_ptr<const LoadedPlugin> PluginRegistry::checkScannedPackage(const std::vector<std::uint8_t>& bytes) {
  if (options_.validationCacheFile.empty()) return checkContents(readEmapPackage(bytes));
  /* 指纹是包内容的 CRC-32 加字节数：内容变了就重新完整检查。 */
  const std::string key = std::to_string(shared::crc32(bytes)) + ":" + std::to_string(bytes.size());
  bool cached = false;
  {
    const std::lock_guard lock(cacheMutex_);
    cached = validatedCache_.contains(key);
  }
  const EmapPackage package = readEmapPackage(bytes);
  /* 缓存命中：同样的字节上次已完整检查过，只解析清单，不再创建脚本探针。 */
  const std::shared_ptr<const LoadedPlugin> plugin = cached ? preparePlugin(package) : checkContents(package);
  {
    const std::lock_guard lock(cacheMutex_);
    validatedCache_.insert(key);
    validatedSeen_.insert(key);
  }
  return plugin;
}

void PluginRegistry::loadValidationCache() {
  if (options_.validationCacheFile.empty()) return;
  std::ifstream stream(options_.validationCacheFile, std::ios::binary);
  if (!stream) return;
  const nlohmann::json raw = nlohmann::json::parse(stream, nullptr, false);
  if (raw.is_discarded() || !raw.is_object() || raw.value("version", 0) != 1 || !raw.contains("hashes") || !raw["hashes"].is_array()) return;
  for (const nlohmann::json& item : raw["hashes"]) {
    if (item.is_string()) validatedCache_.insert(item.get<std::string>());
  }
}

void PluginRegistry::saveValidationCache() {
  if (options_.validationCacheFile.empty()) return;
  const nlohmann::json raw{{"version", 1}, {"hashes", validatedSeen_}};
  std::error_code error;
  fs::create_directories(options_.validationCacheFile.parent_path(), error);
  std::ofstream stream(options_.validationCacheFile, std::ios::binary | std::ios::trunc);
  if (!stream) return;
  const std::string text = raw.dump();
  stream.write(text.data(), static_cast<std::streamsize>(text.size()));
  validatedSeen_.clear();
}

void PluginRegistry::scanDirectory(const fs::path& directory, PluginSource source, std::vector<Entry>& into) {
  std::error_code error;
  if (directory.empty() || !fs::is_directory(directory, error)) return;
  std::vector<fs::path> files;
  for (fs::directory_iterator it(directory, error), end; !error && it != end; it.increment(error)) {
    if (it->is_regular_file(error) && isPackageFile(it->path())) files.push_back(it->path());
  }
  std::sort(files.begin(), files.end());
  for (const fs::path& file : files) {
    try {
      into.push_back(Entry{checkScannedPackage(readFile(file, MAX_PACKAGE_BYTES)), source, source == PluginSource::User ? file : fs::path()});
    } catch (const shared::CoreError& failure) {
      logError(failure.code(), failure.what(), toUtf8(file.filename()));
    }
  }
}

void PluginRegistry::scanDevelopmentDirectory(std::vector<Entry>& into) const {
  if (!options_.developmentDirectory) return;
  const fs::path directory = options_.developmentDirectory();
  std::error_code error;
  if (directory.empty() || !fs::is_directory(directory, error)) return;
  std::vector<fs::path> children;
  for (fs::directory_iterator it(directory, error), end; !error && it != end; it.increment(error)) {
    if (it->is_directory(error)) children.push_back(it->path());
  }
  std::sort(children.begin(), children.end());
  for (const fs::path& child : children) {
    try {
      into.push_back(Entry{checkContents(readEmapDirectory(child)), PluginSource::Development, child});
    } catch (const shared::CoreError& failure) {
      logError(failure.code(), failure.what(), toUtf8(child.filename()));
    }
  }
}

void PluginRegistry::loadDisabled() {
  disabled_.clear();
  if (options_.userDirectory.empty()) return;
  const fs::path file = options_.userDirectory / STATE_FILE;
  std::error_code error;
  if (!fs::is_regular_file(file, error)) return;
  std::ifstream stream(file, std::ios::binary);
  const std::string text((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
  const nlohmann::json state = nlohmann::json::parse(text, nullptr, false);
  if (state.is_object() && state.contains("disabled") && state["disabled"].is_array()) {
    for (const auto& item : state["disabled"]) {
      if (item.is_string()) disabled_.insert(item.get<std::string>());
    }
  } else {
    logError("mappers.invalidState", tr("插件状态文件无法识别，已按全部启用处理"), STATE_FILE);
  }
}

void PluginRegistry::saveDisabled(const std::set<std::string>& disabled) const {
  if (options_.userDirectory.empty()) return;
  const nlohmann::json state{{"disabled", std::vector<std::string>(disabled.begin(), disabled.end())}};
  writeFileAtomically(options_.userDirectory / STATE_FILE, state.dump(2));
}

void PluginRegistry::logError(const std::string& code, const std::string& message, const std::string& file) const {
  if (options_.errors) options_.errors->write({"mappers", code, message, {{"file", file}}});
}

void PluginRegistry::publishChanged(const std::string* id) const {
  if (!options_.events) return;
  options_.events->publish(api::MAPPERS_CHANGED_EVENT, nlohmann::json{{"id", id != nullptr ? nlohmann::json(*id) : nlohmann::json(nullptr)}});
}

std::vector<PluginRegistry::Entry> PluginRegistry::effectiveEntriesLocked() const {
  std::map<std::string, Entry> best;
  for (const Entry& entry : entries_) {
    const std::string& id = entry.plugin->manifest.id;
    const auto found = best.find(id);
    if (found == best.end()) {
      best.emplace(id, entry);
      continue;
    }
    /* 开发目录里的插件优先，不比版本。 */
    const bool candidateDevelopment = entry.source == PluginSource::Development;
    if (candidateDevelopment != (found->second.source == PluginSource::Development)) {
      if (candidateDevelopment) found->second = entry;
      continue;
    }
    const Version& current = found->second.plugin->manifest.versionNumber;
    const Version& candidate = entry.plugin->manifest.versionNumber;
    if (candidate > current || (candidate == current && entry.source == PluginSource::User && found->second.source == PluginSource::Bundled)) found->second = entry;
  }
  std::vector<Entry> result;
  for (auto& item : best) result.push_back(std::move(item.second));
  return result;
}

std::optional<PluginRegistry::Entry> PluginRegistry::findEffectiveLocked(const std::string& id) const {
  for (Entry& entry : effectiveEntriesLocked()) {
    if (entry.plugin->manifest.id == id) return std::move(entry);
  }
  return std::nullopt;
}

/* ---------------------------------------------------------------- MapperService */

api::MappersListResult PluginRegistry::list() const {
  const std::lock_guard lock(mutex_);
  api::MappersListResult result;
  for (const Entry& entry : effectiveEntriesLocked()) result.plugins.push_back(makeSummary(*entry.plugin, entry.source, !disabled_.contains(entry.plugin->manifest.id)));
  return result;
}

api::MappersInfoResult PluginRegistry::info(const std::string& id) const {
  const std::lock_guard lock(mutex_);
  const auto entry = findEffectiveLocked(id);
  if (!entry) throw shared::CoreError(api::ERROR_NOT_FOUND, trf("没有标识为 {id} 的插件", {{"id", id}}));
  api::MappersInfoResult result;
  result.plugin = makeDetail(*entry->plugin, entry->source, !disabled_.contains(id));
  return result;
}

api::MapperSummary PluginRegistry::installPackage(std::span<const std::uint8_t> bytes) {
  const std::shared_ptr<const LoadedPlugin> plugin = checkPackage(bytes);
  const std::string id = plugin->manifest.id;
  fs::path file;
  if (!options_.userDirectory.empty()) {
    file = options_.userDirectory / (id + PACKAGE_EXTENSION);
    writeFileAtomically(file, std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
  }
  api::MapperSummary summary;
  {
    const std::lock_guard lock(mutex_);
    std::erase_if(entries_, [&](const Entry& entry) { return entry.source == PluginSource::User && entry.plugin->manifest.id == id; });
    entries_.push_back(Entry{plugin, PluginSource::User, file});
    summary = makeSummary(*plugin, PluginSource::User, !disabled_.contains(id));
  }
  publishChanged(&id);
  return summary;
}

api::MappersInstallResult PluginRegistry::install(const std::string& path) {
  const fs::path file = fromUtf8(path);
  if (!isPackageFile(file)) throw shared::CoreError(api::ERROR_INVALID_PACKAGE, trf("插件包的扩展名应为 .emap：{filename}", {{"filename", toUtf8(file.filename())}}));
  const std::vector<std::uint8_t> bytes = readFile(file, MAX_PACKAGE_BYTES);
  api::MappersInstallResult result;
  result.plugin = installPackage(bytes);
  return result;
}

void PluginRegistry::uninstall(const std::string& id) {
  {
    const std::lock_guard lock(mutex_);
    const bool anyUser = std::any_of(entries_.begin(), entries_.end(), [&](const Entry& entry) { return entry.source == PluginSource::User && entry.plugin->manifest.id == id; });
    if (!anyUser) {
      const bool anyDevelopment = std::any_of(entries_.begin(), entries_.end(), [&](const Entry& entry) { return entry.source == PluginSource::Development && entry.plugin->manifest.id == id; });
      if (anyDevelopment) throw shared::CoreError(api::ERROR_DEVELOPMENT_READONLY, trf("开发目录里的插件 {id} 不能卸载，从开发目录里删除它的目录后重新加载", {{"id", id}}));
      const bool anyBundled = std::any_of(entries_.begin(), entries_.end(), [&](const Entry& entry) { return entry.plugin->manifest.id == id; });
      if (anyBundled) throw shared::CoreError(api::ERROR_BUNDLED_READONLY, trf("预装的插件 {id} 只能停用，不能卸载", {{"id", id}}));
      throw shared::CoreError(api::ERROR_NOT_FOUND, trf("没有标识为 {id} 的插件", {{"id", id}}));
    }
    for (const Entry& entry : entries_) {
      if (entry.source != PluginSource::User || entry.plugin->manifest.id != id || entry.file.empty()) continue;
      std::error_code error;
      fs::remove(entry.file, error);
      if (error) throw std::runtime_error(trf("无法删除插件文件：{message}", {{"message", error.message()}}));
    }
    std::erase_if(entries_, [&](const Entry& entry) { return entry.source == PluginSource::User && entry.plugin->manifest.id == id; });
    const bool remains = std::any_of(entries_.begin(), entries_.end(), [&](const Entry& entry) { return entry.plugin->manifest.id == id; });
    if (!remains && disabled_.contains(id)) {
      std::set<std::string> disabled = disabled_;
      disabled.erase(id);
      saveDisabled(disabled);
      disabled_ = std::move(disabled);
    }
  }
  publishChanged(&id);
}

api::MappersSetEnabledResult PluginRegistry::setEnabled(const std::string& id, bool enabled) {
  api::MappersSetEnabledResult result;
  {
    const std::lock_guard lock(mutex_);
    const auto entry = findEffectiveLocked(id);
    if (!entry) throw shared::CoreError(api::ERROR_NOT_FOUND, trf("没有标识为 {id} 的插件", {{"id", id}}));
    std::set<std::string> disabled = disabled_;
    if (enabled) disabled.erase(id);
    else disabled.insert(id);
    saveDisabled(disabled);
    disabled_ = std::move(disabled);
    result.plugin = makeSummary(*entry->plugin, entry->source, enabled);
  }
  publishChanged(&id);
  return result;
}

std::vector<std::uint8_t> PluginRegistry::exportPackage(const std::string& id) const {
  Entry entry;
  {
    const std::lock_guard lock(mutex_);
    const auto found = findEffectiveLocked(id);
    if (!found) throw shared::CoreError(api::ERROR_NOT_FOUND, trf("没有标识为 {id} 的插件", {{"id", id}}));
    entry = *found;
  }
  /* 开发目录里的插件没有包文件，把目录内容现打成 .emap。 */
  if (entry.source == PluginSource::Development) return writeEmapPackage(readEmapDirectory(entry.file));
  fs::path file = entry.file;
  if (file.empty()) {
    const fs::path& directory = entry.source == PluginSource::Bundled ? options_.bundledDirectory : options_.userDirectory;
    file = directory / (id + PACKAGE_EXTENSION);
  }
  return readFile(file, MAX_PACKAGE_BYTES);
}

api::MappersReloadResult PluginRegistry::reload() {
  std::vector<Entry> fresh;
  scanDirectory(options_.bundledDirectory, PluginSource::Bundled, fresh);
  scanDirectory(options_.userDirectory, PluginSource::User, fresh);
  scanDevelopmentDirectory(fresh);
  saveValidationCache();
  api::MappersReloadResult result;
  {
    const std::lock_guard lock(mutex_);
    /* 没有用户目录时，用户安装的插件只在内存里，重新读取时保留。 */
    if (options_.userDirectory.empty()) {
      for (const Entry& entry : entries_) {
        if (entry.source == PluginSource::User) fresh.push_back(entry);
      }
    }
    entries_ = std::move(fresh);
    loadDisabled();
    for (const Entry& entry : effectiveEntriesLocked()) result.plugins.push_back(makeSummary(*entry.plugin, entry.source, !disabled_.contains(entry.plugin->manifest.id)));
  }
  publishChanged(nullptr);
  return result;
}

/* ---------------------------------------------------------------- MapperFactory */

api::MapperMatch PluginRegistry::match(const api::CartridgeDescription& description) const {
  struct Candidate {
    int conditions;
    Entry entry;
    /** 满足条件最多的匹配项，指向插件清单里的一项，随 entry 一起保活。 */
    const MatchRule* rule;
  };
  std::vector<Candidate> candidates;
  std::vector<std::string> disabledMatches;
  {
    const std::lock_guard lock(mutex_);
    for (Entry& entry : effectiveEntriesLocked()) {
      int conditions = 0;
      const MatchRule* best = nullptr;
      for (const MatchRule& rule : entry.plugin->manifest.match) {
        if (rule.matches(description) && rule.conditionCount() > conditions) {
          conditions = rule.conditionCount();
          best = &rule;
        }
      }
      if (conditions == 0) continue;
      if (disabled_.contains(entry.plugin->manifest.id)) disabledMatches.push_back(entry.plugin->manifest.id);
      else candidates.push_back(Candidate{conditions, std::move(entry), best});
    }
  }
  const std::string subject = trf("mapper 号 {mapper}、变体 {variant}", {{"mapper", description.mapper}, {"variant", description.variant}});
  if (candidates.empty()) {
    std::string message = trf("缺少 {subject} 的插件，请在“mapper 插件”页安装", {{"subject", subject}});
    if (!disabledMatches.empty()) message = trf("{subject} 的插件 {disabledMatches} 已被停用，请在“mapper 插件”页启用", {{"subject", subject}, {"disabledMatches", join(disabledMatches)}});
    throw shared::CoreError(api::ERROR_NO_MATCH, message);
  }
  const int best = std::max_element(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) { return a.conditions < b.conditions; })->conditions;
  std::vector<const Candidate*> top;
  for (const Candidate& candidate : candidates) {
    if (candidate.conditions == best) top.push_back(&candidate);
  }
  if (top.size() > 1) {
    std::vector<std::string> ids;
    for (const Candidate* candidate : top) ids.push_back(candidate->entry.plugin->manifest.id);
    throw shared::CoreError(api::ERROR_CONFLICT, trf("{subject} 有 {top} 个插件同样匹配：{ids}，请停用不需要的插件", {{"subject", subject}, {"top", top.size()}, {"ids", join(ids)}}));
  }
  const Manifest& manifest = top.front()->entry.plugin->manifest;
  const auto host = std::find_if(manifest.host.begin(), manifest.host.end(), [&](const std::string& name) { return options_.hosts.hosts.contains(name); });
  if (host == manifest.host.end()) throw shared::CoreError(api::ERROR_HOST_UNKNOWN, trf("插件 {id} 要求的主机型号 {host} 都不存在", {{"id", manifest.id}, {"host", join(manifest.host)}}));
  return api::MapperMatch{manifest.id, manifest.name, manifest.version, *host, manifest.devices, manifest.hardwareFor(*top.front()->rule)};
}

api::MapperMatch PluginRegistry::matchPackage(std::span<const std::uint8_t> bytes, const api::CartridgeDescription& description) const {
  /* 包内插件完整检查（含脚本试创建），不查登记表，也不看启停状态。 */
  const EmapPackage package = readEmapPackage(bytes);
  const std::shared_ptr<const LoadedPlugin> plugin = checkContents(package);
  const Manifest& manifest = plugin->manifest;
  int conditions = 0;
  const MatchRule* best = nullptr;
  for (const MatchRule& rule : manifest.match) {
    if (rule.matches(description) && rule.conditionCount() > conditions) {
      conditions = rule.conditionCount();
      best = &rule;
    }
  }
  if (best == nullptr) {
    throw shared::CoreError(api::ERROR_NO_MATCH,
                            trf("游戏包里的 mapper 插件 {id} 不匹配 mapper 号 {mapper}、变体 {variant}", {{"id", manifest.id}, {"mapper", description.mapper}, {"variant", description.variant}}));
  }
  const auto host = std::find_if(manifest.host.begin(), manifest.host.end(), [&](const std::string& name) { return options_.hosts.hosts.contains(name); });
  if (host == manifest.host.end()) throw shared::CoreError(api::ERROR_HOST_UNKNOWN, trf("插件 {id} 要求的主机型号 {host} 都不存在", {{"id", manifest.id}, {"host", join(manifest.host)}}));
  api::MapperMatch result{manifest.id, manifest.name, manifest.version, *host, manifest.devices, manifest.hardwareFor(*best)};
  result.package = api::MapperPluginPackage{package.manifestText, package.scriptText, package.hasScript, package.hasIcon};
  return result;
}

std::unique_ptr<api::MapperCartridge> PluginRegistry::create(const api::MapperMatch& match, const api::CartridgeImage& image, contracts::hardware::IrqOutput& irq,
                                                             contracts::hardware::CartridgeHost& pads) {
  std::shared_ptr<const LoadedPlugin> plugin;
  if (match.package) {
    /* 游戏包里的插件：匹配时已完整检查，这里只解析清单与核对硬件声明，不查登记表。 */
    EmapPackage package;
    package.manifestText = match.package->manifestText;
    package.scriptText = match.package->script;
    package.hasScript = match.package->hasScript;
    package.hasIcon = match.package->hasIcon;
    plugin = preparePlugin(package);
  } else {
    const std::lock_guard lock(mutex_);
    const auto entry = findEffectiveLocked(match.pluginId);
    if (!entry || disabled_.contains(match.pluginId)) throw shared::CoreError(api::ERROR_NOT_FOUND, trf("插件 {pluginId} 已被卸载或停用", {{"pluginId", match.pluginId}}));
    plugin = entry->plugin;
  }
  return std::make_unique<MapperChip>(std::move(plugin), image, irq, pads, options_.limits, options_.circuits.get(), &match.hardware);
}

}  /* namespace ember::infra::mappers */
