/*
 * ------------------------------------------------------------------------
 * 名称：zip-skin-package.cpp
 * 说明：皮肤包编码与解码的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-13
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "infra/skins/zip-skin-package.hpp"

#include <miniz.h>

#include "shared/i18n/i18n.hpp"

namespace ember::win32::infra {

using ::ember::i18n::tr;

namespace {

/** 用完自动结束的内存 zip 读取器。 */
class ZipReader {
 public:
  ZipReader(const std::uint8_t* data, std::size_t size) { open_ = mz_zip_reader_init_mem(&zip_, data, size, 0) != MZ_FALSE; }
  ~ZipReader() {
    if (open_) mz_zip_reader_end(&zip_);
  }
  ZipReader(const ZipReader&) = delete;
  ZipReader& operator=(const ZipReader&) = delete;

  [[nodiscard]] bool open() const { return open_; }

  /** 按名字取一个文件的内容：必须存在、不是目录、解压后的大小在 1 到 limit 字节之间。 */
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> read(const std::string& name, std::uintmax_t limit) {
    const int index = mz_zip_reader_locate_file(&zip_, name.c_str(), nullptr, 0);
    if (index < 0) return std::nullopt;
    mz_zip_archive_file_stat stat{};
    if (mz_zip_reader_file_stat(&zip_, static_cast<mz_uint>(index), &stat) == MZ_FALSE || stat.m_is_directory != MZ_FALSE) return std::nullopt;
    if (stat.m_uncomp_size == 0 || stat.m_uncomp_size > limit) return std::nullopt;
    std::size_t size = 0;
    void* heap = mz_zip_reader_extract_to_heap(&zip_, static_cast<mz_uint>(index), &size, 0);
    if (heap == nullptr) return std::nullopt;
    std::vector<std::uint8_t> content(static_cast<const std::uint8_t*>(heap), static_cast<const std::uint8_t*>(heap) + size);
    mz_free(heap);
    return content;
  }

 private:
  mz_zip_archive zip_{};
  bool open_{false};
};

}  // namespace

std::optional<std::vector<std::uint8_t>> ZipSkinPackageCodec::pack(const shared::SkinConfig& config, const std::vector<std::uint8_t>& image, std::string& error) {
  const std::string json = shared::skinConfigToJson(config).dump(2) + "\n";
  mz_zip_archive zip{};
  if (mz_zip_writer_init_heap(&zip, 0, 0) == MZ_FALSE) {
    error = tr("无法创建皮肤包");
    return std::nullopt;
  }
  const bool added = mz_zip_writer_add_mem(&zip, shared::kSkinPackageConfigEntry, json.data(), json.size(), MZ_DEFAULT_LEVEL) != MZ_FALSE && mz_zip_writer_add_mem(&zip, config.image.c_str(), image.data(), image.size(), MZ_DEFAULT_LEVEL) != MZ_FALSE;
  void* buffer = nullptr;
  std::size_t size = 0;
  const bool finished = added && mz_zip_writer_finalize_heap_archive(&zip, &buffer, &size) != MZ_FALSE;
  std::optional<std::vector<std::uint8_t>> result;
  if (finished) result = std::vector<std::uint8_t>(static_cast<const std::uint8_t*>(buffer), static_cast<const std::uint8_t*>(buffer) + size);
  mz_zip_writer_end(&zip);
  if (!result) error = tr("无法创建皮肤包");
  return result;
}

bool ZipSkinPackageCodec::unpack(const std::uint8_t* data, std::size_t size, contracts::SkinPackageContent& content, std::string& error) {
  const std::string invalid = tr("这不是有效的皮肤包，或文件已损坏");
  ZipReader reader(data, size);
  if (!reader.open()) {
    error = invalid;
    return false;
  }
  const auto configBytes = reader.read(shared::kSkinPackageConfigEntry, shared::kSkinMaxConfigBytes);
  if (!configBytes) {
    error = invalid;
    return false;
  }
  const nlohmann::json json = nlohmann::json::parse(configBytes->begin(), configBytes->end(), nullptr, false);
  // 配置里没有标识，用一个占位标识解析，导入时由调用方换成新的
  auto config = shared::parseSkinConfig(json, "package");
  if (!config) {
    error = invalid;
    return false;
  }
  auto image = reader.read(config->image, shared::kSkinMaxImageBytes);
  if (!image) {
    error = invalid;
    return false;
  }
  content.config = std::move(*config);
  content.image = std::move(*image);
  return true;
}

}  // namespace ember::win32::infra
