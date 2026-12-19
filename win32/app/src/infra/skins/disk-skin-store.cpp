/*
 * ------------------------------------------------------------------------
 * 名称：disk-skin-store.cpp
 * 说明：电视皮肤存储的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-13
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "infra/skins/disk-skin-store.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <system_error>

#include "platform/files/json-file-reader.hpp"
#include "platform/text/wide-text.hpp"
#include "shared/i18n/i18n.hpp"

namespace ember::win32::infra {

using ::ember::i18n::tr;
using ::ember::i18n::trf;

namespace {

namespace fs = std::filesystem;

constexpr const char* kBuiltInPrefix = "skins/";
constexpr const char* kConfigName = "skin.json";
constexpr const char* kSelectionKey = "selected";

/** 内置皮肤在资源包里的条目名：skins/<id>/<file>。 */
std::string builtInEntry(const std::string& id, const std::string& file) { return std::string(kBuiltInPrefix) + id + "/" + file; }

std::optional<nlohmann::json> parseBytes(const std::vector<std::uint8_t>& bytes) {
  nlohmann::json json = nlohmann::json::parse(bytes.begin(), bytes.end(), nullptr, false);
  if (json.is_discarded()) return std::nullopt;
  return json;
}

std::optional<std::vector<std::uint8_t>> readWholeFile(const fs::path& path) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) return std::nullopt;
  return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
}

/** 先写同目录的临时文件再改名，已有的同名文件被替换；失败时返回原因，成功返回空串。 */
std::string writeFileAtomic(const fs::path& path, const char* data, std::size_t size) {
  const fs::path temporary = fs::path(path.wstring() + L".tmp");
  {
    std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
    stream.write(data, static_cast<std::streamsize>(size));
    if (!stream) return tr("写文件失败");
  }
  std::error_code failure;
  fs::rename(temporary, path, failure);
  if (failure) {
    const std::string reason = failure.message();
    fs::remove(temporary, failure);
    return reason;
  }
  return {};
}

/** 读用户选的文件：大小不超过 limit 字节、不为空；失败时 tooLarge 为真表示是因为太大。 */
std::optional<std::vector<std::uint8_t>> readLimitedFile(const fs::path& file, std::uintmax_t limit, bool& tooLarge) {
  tooLarge = false;
  std::error_code failure;
  const std::uintmax_t size = fs::file_size(file, failure);
  if (failure) return std::nullopt;
  if (size > limit) {
    tooLarge = true;
    return std::nullopt;
  }
  auto bytes = readWholeFile(file);
  if (!bytes || bytes->empty()) return std::nullopt;
  return bytes;
}

}  // namespace

DiskSkinStore::DiskSkinStore(fs::path directory, const contracts::ResourceArchive* builtIn, platform::JsonFileStore& selection) : directory_(std::move(directory)), builtIn_(builtIn), selection_(selection) {}

std::vector<shared::SkinConfig> DiskSkinStore::builtInConfigs() const {
  std::vector<shared::SkinConfig> result;
  if (builtIn_ == nullptr) return result;
  const std::string prefix = kBuiltInPrefix;
  const std::string suffix = std::string("/") + kConfigName;
  for (const std::string& name : builtIn_->names()) {
    if (name.size() <= prefix.size() + suffix.size() || name.rfind(prefix, 0) != 0 || name.compare(name.size() - suffix.size(), suffix.size(), suffix) != 0) continue;
    const std::string id = name.substr(prefix.size(), name.size() - prefix.size() - suffix.size());
    if (const auto config = builtInConfig(id)) result.push_back(*config);
  }
  return result;
}

std::vector<shared::SkinConfig> DiskSkinStore::userConfigs() const {
  std::vector<shared::SkinConfig> result;
  std::error_code failure;
  for (fs::directory_iterator it(directory_, failure), end; !failure && it != end; it.increment(failure)) {
    std::error_code kind;
    if (!it->is_directory(kind)) continue;
    const std::string id = platform::pathToUtf8(it->path().filename());
    if (const auto config = userConfig(id)) result.push_back(*config);
  }
  std::sort(result.begin(), result.end(), [](const shared::SkinConfig& left, const shared::SkinConfig& right) { return left.name != right.name ? left.name < right.name : left.id < right.id; });
  return result;
}

std::optional<shared::SkinConfig> DiskSkinStore::builtInConfig(const std::string& id) const {
  if (builtIn_ == nullptr || !shared::isSkinId(id)) return std::nullopt;
  const auto bytes = builtIn_->read(builtInEntry(id, kConfigName));
  if (!bytes) return std::nullopt;
  const auto json = parseBytes(*bytes);
  if (!json) return std::nullopt;
  auto config = shared::parseSkinConfig(*json, id);
  if (!config || !builtIn_->read(builtInEntry(id, config->image))) return std::nullopt;
  // 用户改过的设置存在用户目录的 <id>/skin.json 里（那里没有图片），覆盖内置的设置；图片仍用内置的
  if (const auto saved = platform::readJsonFile(directory_ / platform::pathFromUtf8(id) / kConfigName)) {
    if (auto edited = shared::parseSkinConfig(*saved, id)) {
      edited->image = config->image;
      return edited;
    }
  }
  return config;
}

std::optional<shared::SkinConfig> DiskSkinStore::userConfig(const std::string& id) const {
  if (!shared::isSkinId(id)) return std::nullopt;
  const fs::path folder = directory_ / platform::pathFromUtf8(id);
  const auto json = platform::readJsonFile(folder / kConfigName);
  if (!json) return std::nullopt;
  auto config = shared::parseSkinConfig(*json, id);
  std::error_code failure;
  if (!config || !fs::is_regular_file(folder / platform::pathFromUtf8(config->image), failure)) return std::nullopt;
  return config;
}

std::optional<shared::SkinConfig> DiskSkinStore::configOf(const std::string& id) const {
  if (auto config = builtInConfig(id)) return config;
  return userConfig(id);
}

std::vector<shared::SkinConfig> DiskSkinStore::list() {
  std::vector<shared::SkinConfig> result = builtInConfigs();
  for (shared::SkinConfig& config : userConfigs()) {
    if (std::none_of(result.begin(), result.end(), [&config](const shared::SkinConfig& existing) { return existing.id == config.id; })) result.push_back(std::move(config));
  }
  return result;
}

bool DiskSkinStore::isBuiltIn(const std::string& id) const { return builtInConfig(id).has_value(); }

bool DiskSkinStore::isModified(const std::string& id) const {
  if (!isBuiltIn(id)) return false;
  std::error_code failure;
  return fs::is_regular_file(directory_ / platform::pathFromUtf8(id) / kConfigName, failure);
}

std::optional<std::vector<std::uint8_t>> DiskSkinStore::readImage(const std::string& id) {
  if (const auto config = builtInConfig(id)) return builtIn_->read(builtInEntry(id, config->image));
  const auto config = userConfig(id);
  if (!config) return std::nullopt;
  return readWholeFile(directory_ / platform::pathFromUtf8(id) / platform::pathFromUtf8(config->image));
}

std::optional<std::vector<std::uint8_t>> DiskSkinStore::readFile(const std::string& path, std::string& error) {
  const fs::path file = platform::pathFromUtf8(path);
  if (!shared::isSkinImageName(platform::pathToUtf8(file.filename()))) {
    error = tr("只能添加图片（PNG、JPG、BMP、GIF、TIFF）");
    return std::nullopt;
  }
  bool tooLarge = false;
  auto bytes = readLimitedFile(file, shared::kSkinMaxImageBytes, tooLarge);
  if (!bytes) error = tooLarge ? trf("图片文件太大，不能超过 {size} MB", {{"size", std::to_string(shared::kSkinMaxImageBytes / (1024 * 1024))}}) : tr("读不出这个图片文件");
  return bytes;
}

std::optional<std::vector<std::uint8_t>> DiskSkinStore::readPackageFile(const std::string& path, std::string& error) {
  const fs::path file = platform::pathFromUtf8(path);
  if (!shared::isSkinPackageName(platform::pathToUtf8(file.filename()))) {
    error = tr("只能导入皮肤包（.emberskin）");
    return std::nullopt;
  }
  bool tooLarge = false;
  auto bytes = readLimitedFile(file, shared::kSkinMaxPackageBytes, tooLarge);
  if (!bytes) error = tooLarge ? trf("皮肤包太大，不能超过 {size} MB", {{"size", std::to_string(shared::kSkinMaxPackageBytes / (1024 * 1024))}}) : tr("读不出这个皮肤包文件");
  return bytes;
}

bool DiskSkinStore::writePackageFile(const std::string& path, const std::vector<std::uint8_t>& content, std::string& error) {
  const std::string reason = writeFileAtomic(platform::pathFromUtf8(path), reinterpret_cast<const char*>(content.data()), content.size());
  if (!reason.empty()) error = trf("无法导出皮肤包：{message}", {{"message", reason}});
  return reason.empty();
}

std::string DiskSkinStore::newId() {
  const auto stamp = static_cast<unsigned long long>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count());
  for (;;) {
    char text[32];
    std::snprintf(text, sizeof(text), "u-%llx%x", stamp, counter_++);
    const std::string id = text;
    std::error_code failure;
    if (!fs::exists(directory_ / platform::pathFromUtf8(id), failure) && !isBuiltIn(id)) return id;
  }
}

bool DiskSkinStore::writeConfig(const shared::SkinConfig& config, std::string& error) const {
  const std::string content = shared::skinConfigToJson(config).dump(2) + "\n";
  const std::string reason = writeFileAtomic(directory_ / platform::pathFromUtf8(config.id) / kConfigName, content.data(), content.size());
  if (!reason.empty()) error = trf("无法保存皮肤：{message}", {{"message", reason}});
  return reason.empty();
}

bool DiskSkinStore::add(const shared::SkinConfig& config, const std::vector<std::uint8_t>& image, std::string& error) {
  if (!shared::isSkinId(config.id) || !shared::isSkinImageName(config.image) || isBuiltIn(config.id)) {
    error = tr("皮肤的标识或图片文件名不合格");
    return false;
  }
  const fs::path folder = directory_ / platform::pathFromUtf8(config.id);
  std::error_code failure;
  if (fs::exists(folder, failure)) {
    error = tr("皮肤的标识已被占用");
    return false;
  }
  fs::create_directories(folder, failure);
  bool done = !failure;
  if (done) {
    std::ofstream stream(folder / platform::pathFromUtf8(config.image), std::ios::binary | std::ios::trunc);
    stream.write(reinterpret_cast<const char*>(image.data()), static_cast<std::streamsize>(image.size()));
    done = static_cast<bool>(stream);
    if (!done) error = trf("无法保存皮肤：{message}", {{"message", tr("写文件失败")}});
  } else {
    error = trf("无法保存皮肤：{message}", {{"message", failure.message()}});
  }
  if (done) done = writeConfig(config, error);
  if (!done) fs::remove_all(folder, failure);
  return done;
}

bool DiskSkinStore::save(const shared::SkinConfig& config, std::string& error) {
  if (isBuiltIn(config.id)) {
    std::error_code failure;
    fs::create_directories(directory_ / platform::pathFromUtf8(config.id), failure);
    if (failure) {
      error = trf("无法保存皮肤：{message}", {{"message", failure.message()}});
      return false;
    }
    return writeConfig(config, error);
  }
  if (!userConfig(config.id)) {
    error = tr("皮肤不存在");
    return false;
  }
  return writeConfig(config, error);
}

bool DiskSkinStore::restore(const std::string& id, std::string& error) {
  if (!isBuiltIn(id)) {
    error = tr("只有内置皮肤才能还原");
    return false;
  }
  std::error_code failure;
  fs::remove_all(directory_ / platform::pathFromUtf8(id), failure);
  if (failure) {
    error = trf("无法还原皮肤：{message}", {{"message", failure.message()}});
    return false;
  }
  return true;
}

bool DiskSkinStore::remove(const std::string& id, std::string& error) {
  if (!shared::isSkinId(id) || isBuiltIn(id)) {
    error = tr("内置皮肤不能删除");
    return false;
  }
  std::error_code failure;
  fs::remove_all(directory_ / platform::pathFromUtf8(id), failure);
  if (failure) {
    error = trf("无法删除皮肤：{message}", {{"message", failure.message()}});
    return false;
  }
  return true;
}

std::string DiskSkinStore::selected() {
  const auto json = selection_.read();
  if (!json || !json->is_object() || !json->contains(kSelectionKey) || !(*json)[kSelectionKey].is_string()) return {};
  const std::string id = (*json)[kSelectionKey].get<std::string>();
  return shared::isSkinId(id) ? id : std::string{};
}

void DiskSkinStore::select(const std::string& id) { selection_.write(nlohmann::json{{kSelectionKey, id}}); }

}  // namespace ember::win32::infra
