/*
 * ------------------------------------------------------------------------
 * 名称：skin-controller.cpp
 * 说明：电视皮肤模块控制器的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-20
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "logic/skins/skin-controller.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <string_view>
#include <vector>

#include "shared/i18n/i18n.hpp"

namespace ember::win32::logic {

using ::ember::i18n::tr;
using ::ember::i18n::trf;
using ::ember::i18n::trNoop;

namespace {

/** 解码时图片最长边的上限：再大的图在窗口里也看不出差别，只会占内存。 */
constexpr int kMaxDecodeExtent = 4096;
/** 添加与导入时没有文件名可用时给皮肤起的名字。 */
constexpr const char* kDefaultName = trNoop("我的电视");
constexpr const char* kAddTitle = trNoop("选择电视机的图片");
constexpr const char* kAddPurpose = "tvSkinAdd";
constexpr const char* kImportTitle = trNoop("选择皮肤包");
constexpr const char* kImportPurpose = "tvSkinImport";
constexpr const char* kRestoreTitle = trNoop("还原皮肤");
constexpr const char* kExportTitle = trNoop("导出皮肤包");
constexpr const char* kExportPurpose = "tvSkinExport";

std::string lowered(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return text;
}

/** 路径里的文件名（最后一个分隔符之后）。 */
std::string fileNameOf(const std::string& path) {
  const std::size_t separator = path.find_last_of("\\/");
  return separator == std::string::npos ? path : path.substr(separator + 1);
}

/** 把皮肤名变成可以做文件名的样子：系统不允许的字符换成下划线。 */
std::string fileSafeName(std::string name) {
  for (char& c : name) {
    if (static_cast<unsigned char>(c) < 0x20 || std::string_view("\\/:*?\"<>|").find(c) != std::string_view::npos) c = '_';
  }
  return name;
}

}  // namespace

SkinController::SkinController(contracts::SkinStore& store, contracts::ImageDecoder& decoder, contracts::SkinPackageCodec& packages, contracts::FileDialog& dialog, contracts::Confirmation& confirmation) : store_(store), decoder_(decoder), packages_(packages), dialog_(dialog), confirmation_(confirmation) {
  reloadEntries();
  selected_ = store_.selected();
  if (selectedEntry() == nullptr) selected_.clear();
  if (Entry* entry = selectedEntry()) {
    ensureImage(*entry);
    lockRatio_ = isScreenRatioLocked(entry->config, imageWidth(), imageHeight());
  }
  rebuildCurrent();
}

std::function<void()> SkinController::attach(contracts::ShellApi& shell) {
  shell_ = &shell;
  return [this] { shell_ = nullptr; };
}

void SkinController::report(const std::string& text) {
  if (shell_ != nullptr) shell_->notify(text, contracts::NotificationLevel::Error);
}

void SkinController::reloadEntries() {
  std::map<std::string, Entry> previous;
  for (Entry& entry : entries_) previous[entry.config.id] = entry;
  entries_.clear();
  for (shared::SkinConfig& config : store_.list()) {
    Entry entry;
    entry.builtIn = store_.isBuiltIn(config.id);
    entry.config = std::move(config);
    if (const auto old = previous.find(entry.config.id); old != previous.end()) {
      entry.image = old->second.image;
      entry.imageFailed = old->second.imageFailed;
    }
    entries_.push_back(std::move(entry));
  }
}

SkinController::Entry* SkinController::selectedEntry() {
  if (selected_.empty()) return nullptr;
  const auto found = std::find_if(entries_.begin(), entries_.end(), [this](const Entry& entry) { return entry.config.id == selected_; });
  return found == entries_.end() ? nullptr : &*found;
}

const SkinController::Entry* SkinController::selectedEntry() const { return const_cast<SkinController*>(this)->selectedEntry(); }

int SkinController::imageWidth() const {
  const Entry* entry = selectedEntry();
  return entry != nullptr && entry->image ? entry->image->width : 0;
}

int SkinController::imageHeight() const {
  const Entry* entry = selectedEntry();
  return entry != nullptr && entry->image ? entry->image->height : 0;
}

void SkinController::ensureImage(Entry& entry) {
  if (entry.image || entry.imageFailed) return;
  entry.imageFailed = true;
  const auto bytes = store_.readImage(entry.config.id);
  shared::SkinImage image;
  std::string error;
  if (!bytes || !decoder_.decode(bytes->data(), bytes->size(), kMaxDecodeExtent, image, error)) {
    report(bytes ? error : trf("读不出皮肤“{name}”的图片", {{"name", entry.config.name}}));
    return;
  }
  entry.image = std::make_shared<const shared::SkinImage>(std::move(image));
  entry.imageFailed = false;
}

void SkinController::rebuildCurrent() {
  const Entry* entry = selectedEntry();
  if (entry != nullptr && entry->image) current_ = std::make_shared<const shared::SkinPackage>(shared::SkinPackage{entry->config, entry->image});
  else current_.reset();
}

void SkinController::changed() {
  rebuildCurrent();
  const auto listeners = listeners_;
  for (const auto& [id, handler] : listeners) handler();
}

std::function<void()> SkinController::subscribe(std::function<void()> handler) {
  const int id = nextListener_++;
  listeners_[id] = std::move(handler);
  return [this, id] { listeners_.erase(id); };
}

std::vector<contracts::SkinListItem> SkinController::menuSkins() const {
  std::vector<contracts::SkinListItem> items;
  for (const Entry& entry : entries_) items.push_back({entry.config.id, entry.config.name, entry.builtIn, entry.config.id == selected_});
  return items;
}

contracts::SkinManagerView SkinController::view() const {
  contracts::SkinManagerView result;
  result.skins.push_back({std::string{}, tr("无（不使用皮肤）"), false, selectedEntry() == nullptr});
  for (const contracts::SkinListItem& item : menuSkins()) result.skins.push_back(item);
  const Entry* entry = selectedEntry();
  if (entry == nullptr) return result;
  const shared::SkinConfig& config = entry->config;
  result.hasSkin = true;
  result.builtIn = entry->builtIn;
  result.modified = entry->builtIn && store_.isModified(config.id);
  result.name = config.name;
  result.imageWidth = imageWidth();
  result.imageHeight = imageHeight();
  result.screen = contracts::SkinPreviewRect{config.screen.x, config.screen.y, config.screen.width, config.screen.height};
  result.screenRoundness = roundnessToSlider(config.screenRadius);
  result.screenRadius = config.screenRadius;
  result.screenBendX = config.screenBendX;
  result.screenBendY = config.screenBendY;
  result.screenBendXSlider = bendToSlider(config.screenBendX);
  result.screenBendYSlider = bendToSlider(config.screenBendY);
  result.bezelLightStrength = config.bezelLightStrength;
  result.bezelLightSpread = config.bezelLightSpread;
  result.bezelLightStrengthSlider = bezelLightStrengthToSlider(config.bezelLightStrength);
  result.bezelLightSpreadSlider = bezelLightSpreadToSlider(config.bezelLightSpread);
  result.lockRatio = lockRatio_;
  result.ledEnabled = config.led.enabled;
  result.ledShape = config.led.shape;
  result.led = ledPreviewRect(config.led, result.imageWidth, result.imageHeight);
  result.ledSize = ledExtentToSlider(config.led.width);
  result.ledColor = config.led.color;
  result.ledOnColor = toArgb(shared::skinLedOnColor(config.led.color), 1.0);
  result.ledOffColor = toArgb(shared::skinLedOffColor(config.led.color), 1.0);
  return result;
}

void SkinController::selectSkin(const std::string& id) {
  drag_.reset();
  if (!id.empty() && std::none_of(entries_.begin(), entries_.end(), [&id](const Entry& entry) { return entry.config.id == id; })) return;
  selected_ = id;
  store_.select(id);
  // 只有选中的皮肤才占着解码后的图片
  for (Entry& entry : entries_) {
    if (entry.config.id == selected_) continue;
    entry.image.reset();
    entry.imageFailed = false;
  }
  if (Entry* entry = selectedEntry()) {
    entry->imageFailed = false;
    ensureImage(*entry);
    lockRatio_ = isScreenRatioLocked(entry->config, imageWidth(), imageHeight());
  }
  changed();
}

void SkinController::addSkin() {
  std::vector<std::string> pictures;
  for (const char* extension : shared::skinImageExtensions()) pictures.push_back(std::string(extension).substr(1));
  const auto path = dialog_.pickFile({tr(kAddTitle), {{tr("图片"), pictures}, {tr("所有文件"), {"*"}}}, kAddPurpose});
  if (path) addPicture(*path);
}

void SkinController::importSkin() {
  const auto path = dialog_.pickFile({tr(kImportTitle), {{tr("电视皮肤包"), {shared::kSkinPackageExtension}}, {tr("所有文件"), {"*"}}}, kImportPurpose});
  if (path) importPackage(*path);
}

void SkinController::addPicture(const std::string& path) {
  std::string error;
  const auto bytes = store_.readFile(path, error);
  if (!bytes) {
    report(error);
    return;
  }
  shared::SkinImage image;
  if (!decoder_.decode(bytes->data(), bytes->size(), kMaxDecodeExtent, image, error)) {
    report(error);
    return;
  }
  const std::string fileName = fileNameOf(path);
  const std::size_t dot = fileName.rfind('.');
  std::string name = dot == std::string::npos ? fileName : fileName.substr(0, dot);
  const std::string extension = dot == std::string::npos ? std::string{} : lowered(fileName.substr(dot));
  shared::SkinConfig config = shared::defaultSkinConfig(store_.newId(), name, "image" + extension, image.width, image.height);
  if (config.name.empty()) config.name = tr(kDefaultName);
  addAndSelect(std::move(config), *bytes, std::move(image));
}

void SkinController::importPackage(const std::string& path) {
  std::string error;
  const auto bytes = store_.readPackageFile(path, error);
  if (!bytes) {
    report(error);
    return;
  }
  contracts::SkinPackageContent content;
  if (!packages_.unpack(bytes->data(), bytes->size(), content, error)) {
    report(error);
    return;
  }
  shared::SkinImage image;
  if (!decoder_.decode(content.image.data(), content.image.size(), kMaxDecodeExtent, image, error)) {
    report(error);
    return;
  }
  shared::SkinConfig config = std::move(content.config);
  config.id = store_.newId();
  addAndSelect(std::move(config), content.image, std::move(image));
}

void SkinController::addAndSelect(shared::SkinConfig config, const std::vector<std::uint8_t>& bytes, shared::SkinImage image) {
  std::string error;
  if (!store_.add(config, bytes, error)) {
    report(error);
    return;
  }
  reloadEntries();
  const auto added = std::find_if(entries_.begin(), entries_.end(), [&config](const Entry& entry) { return entry.config.id == config.id; });
  if (added == entries_.end()) return;
  added->image = std::make_shared<const shared::SkinImage>(std::move(image));
  selectSkin(config.id);
}

void SkinController::exportSelected() {
  const Entry* entry = selectedEntry();
  if (entry == nullptr) return;
  const shared::SkinConfig config = entry->config;
  const auto path = dialog_.pickSaveFile({tr(kExportTitle), {{tr("电视皮肤包"), {shared::kSkinPackageExtension}}}, kExportPurpose, std::nullopt, fileSafeName(config.name) + "." + shared::kSkinPackageExtension});
  if (!path) return;
  const auto image = store_.readImage(config.id);
  if (!image) {
    report(trf("读不出皮肤“{name}”的图片", {{"name", config.name}}));
    return;
  }
  std::string error;
  const auto content = packages_.pack(config, *image, error);
  if (!content || !store_.writePackageFile(*path, *content, error)) {
    report(error);
    return;
  }
  if (shell_ != nullptr) shell_->notify(trf("已导出皮肤“{name}”", {{"name", config.name}}), contracts::NotificationLevel::Success);
}

void SkinController::removeSelected() {
  const Entry* entry = selectedEntry();
  if (entry == nullptr || entry->builtIn) return;
  const std::string id = entry->config.id;
  if (!confirmation_.ask(tr("删除皮肤"), trf("要删除皮肤“{name}”吗？删除后不能恢复。", {{"name", entry->config.name}}))) return;
  std::string error;
  if (!store_.remove(id, error)) {
    report(error);
    return;
  }
  reloadEntries();
  selectSkin(std::string{});
}

void SkinController::restoreSelected() {
  const Entry* entry = selectedEntry();
  if (entry == nullptr || !entry->builtIn) return;
  const std::string id = entry->config.id;
  if (!confirmation_.ask(tr(kRestoreTitle), trf("要把皮肤“{name}”还原成默认的样子吗？你改过的设置都会丢掉。", {{"name", entry->config.name}}))) return;
  std::string error;
  if (!store_.restore(id, error)) {
    report(error);
    return;
  }
  drag_.reset();
  reloadEntries();
  if (const Entry* restored = selectedEntry()) lockRatio_ = isScreenRatioLocked(restored->config, imageWidth(), imageHeight());
  changed();
}

void SkinController::commit(shared::SkinConfig config, bool persist) {
  Entry* entry = selectedEntry();
  if (entry == nullptr) return;
  shared::sanitizeSkinConfig(config);
  if (config.name.empty()) config.name = entry->config.name;
  entry->config = std::move(config);
  if (persist) {
    std::string error;
    if (!store_.save(entry->config, error)) report(error);
  }
  changed();
}

void SkinController::rename(const std::string& name) {
  const Entry* entry = selectedEntry();
  if (entry == nullptr || entry->builtIn || entry->config.name == name) return;
  shared::SkinConfig config = entry->config;
  config.name = name;
  shared::sanitizeSkinConfig(config);
  // 空名字不接受，保持原名
  if (config.name.empty() || config.name == entry->config.name) {
    changed();
    return;
  }
  commit(std::move(config), true);
}

void SkinController::setLockRatio(bool lock) {
  lockRatio_ = lock;
  const Entry* entry = selectedEntry();
  if (!lock || entry == nullptr) {
    changed();
    return;
  }
  commit(lockScreenRatio(entry->config, imageWidth(), imageHeight()), true);
}

void SkinController::setScreenRoundness(int value) {
  const Entry* entry = selectedEntry();
  if (entry == nullptr) return;
  shared::SkinConfig config = entry->config;
  config.screenRadius = sliderToRoundness(value);
  commit(std::move(config), true);
}

void SkinController::setScreenBendX(int value) {
  const Entry* entry = selectedEntry();
  if (entry == nullptr) return;
  shared::SkinConfig config = entry->config;
  config.screenBendX = sliderToBend(value);
  commit(std::move(config), true);
}

void SkinController::setScreenBendY(int value) {
  const Entry* entry = selectedEntry();
  if (entry == nullptr) return;
  shared::SkinConfig config = entry->config;
  config.screenBendY = sliderToBend(value);
  commit(std::move(config), true);
}

void SkinController::setBezelLightStrength(int value) {
  const Entry* entry = selectedEntry();
  if (entry == nullptr) return;
  shared::SkinConfig config = entry->config;
  config.bezelLightStrength = sliderToBezelLightStrength(value);
  commit(std::move(config), true);
}

void SkinController::setBezelLightSpread(int value) {
  const Entry* entry = selectedEntry();
  if (entry == nullptr) return;
  shared::SkinConfig config = entry->config;
  config.bezelLightSpread = sliderToBezelLightSpread(value);
  commit(std::move(config), true);
}

void SkinController::setLedEnabled(bool enabled) {
  const Entry* entry = selectedEntry();
  if (entry == nullptr) return;
  shared::SkinConfig config = entry->config;
  // 第一次启用时给一个合理的位置与大小；之后保留用户调过的位置
  if (enabled && config.led == shared::SkinLed{}) config.led = shared::defaultSkinLed(config, imageWidth(), imageHeight());
  config.led.enabled = enabled;
  commit(std::move(config), true);
}

void SkinController::setLedShape(shared::SkinLedShape shape) {
  const Entry* entry = selectedEntry();
  if (entry == nullptr) return;
  shared::SkinConfig config = entry->config;
  config.led.shape = shape;
  commit(std::move(config), true);
}

void SkinController::setLedSize(int value) {
  const Entry* entry = selectedEntry();
  if (entry == nullptr) return;
  shared::SkinConfig config = entry->config;
  const double extent = sliderToLedExtent(value);
  // 方形保持原来的宽高比
  const double aspect = config.led.width > 0 ? config.led.height / config.led.width : 1.0;
  config.led.width = extent;
  config.led.height = config.led.shape == shared::SkinLedShape::Circle ? extent : extent * aspect;
  commit(std::move(config), true);
}

void SkinController::setLedColor(shared::SkinLedColor color) {
  const Entry* entry = selectedEntry();
  if (entry == nullptr) return;
  shared::SkinConfig config = entry->config;
  config.led.color = color;
  commit(std::move(config), true);
}

contracts::SkinHit SkinController::hit(double x, double y, double tolerance) const {
  const Entry* entry = selectedEntry();
  if (entry == nullptr || !entry->image) return contracts::SkinHit{};
  return hitTestSkin(entry->config, imageWidth(), imageHeight(), x, y, tolerance);
}

void SkinController::beginDrag(const contracts::SkinHit& hit, double x, double y) {
  const Entry* entry = selectedEntry();
  if (entry == nullptr || hit.target == contracts::SkinTarget::None) {
    drag_.reset();
    return;
  }
  drag_ = SkinDragState{hit, x, y, entry->config};
}

void SkinController::dragTo(double x, double y) {
  if (!drag_) return;
  commit(dragSkin(*drag_, x, y, imageWidth(), imageHeight(), lockRatio_), false);
}

void SkinController::endDrag() {
  if (!drag_) return;
  drag_.reset();
  const Entry* entry = selectedEntry();
  if (entry != nullptr) commit(entry->config, true);
}

std::shared_ptr<const contracts::SkinPreviewBitmap> SkinController::previewBitmap(int maxWidth, int maxHeight) const {
  const Entry* entry = selectedEntry();
  if (entry == nullptr || !entry->image || maxWidth <= 0 || maxHeight <= 0) return nullptr;
  const shared::SkinImage& image = *entry->image;
  const double scale = std::min({1.0, static_cast<double>(maxWidth) / image.width, static_cast<double>(maxHeight) / image.height});
  const int width = std::max(1, static_cast<int>(std::lround(image.width * scale)));
  const int height = std::max(1, static_cast<int>(std::lround(image.height * scale)));
  if (preview_.image != entry->image || preview_.width != width || preview_.height != height) {
    preview_.image = entry->image;
    preview_.width = width;
    preview_.height = height;
    const shared::SkinImage scaled = shared::scaleSkinImage(image, width, height);
    preview_.bitmap = std::make_shared<const contracts::SkinPreviewBitmap>(contracts::SkinPreviewBitmap{scaled.width, scaled.height, shared::toPremultipliedBgra(scaled)});
  }
  return preview_.bitmap;
}

}  // namespace ember::win32::logic
