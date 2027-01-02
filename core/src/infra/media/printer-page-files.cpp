/*
 * ------------------------------------------------------------------------
 * 名称：printer-page-files.cpp
 * 说明：打印页文件写入的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-26
 * 备注：无
 * ------------------------------------------------------------------------
 */

#include "infra/media/printer-page-files.hpp"

#include <filesystem>
#include <fstream>

#include "contracts/media/media-error.hpp"
#include "shared/errors/core-error.hpp"
#include "shared/i18n/i18n.hpp"

namespace ember::infra::media {

using ::ember::i18n::trf;

namespace api = contracts::media;
namespace fs = std::filesystem;

namespace {

fs::path toPath(const std::string& text) { return fs::path(std::u8string(text.begin(), text.end())); }

[[noreturn]] void saveFailed(const std::string& what) { throw shared::CoreError(api::ERROR_SAVE_FAILED, what); }

/** 先写临时文件再改名成 name（替换已有的同名文件）。 */
void writeFile(const fs::path& folder, const std::string& name, const std::vector<std::uint8_t>& bytes) {
  std::error_code error;
  const fs::path target = folder / toPath(name);
  fs::path temporary = target;
  temporary += ".tmp";
  {
    std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    stream.flush();
    if (!stream) {
      stream.close();
      fs::remove(temporary, error);
      saveFailed(trf("无法写入打印页：{name}", {{"name", name}}));
    }
  }
  fs::rename(temporary, target, error);
  if (error) {
    fs::remove(temporary, error);
    saveFailed(trf("无法保存打印页：{name}", {{"name", name}}));
  }
}

fs::path createFolder(const std::string& directory) {
  const fs::path folder = toPath(directory);
  std::error_code error;
  fs::create_directories(folder, error);
  if (error) saveFailed(trf("无法创建保存目录：{directory}", {{"directory", directory}}));
  return folder;
}

}  // namespace

std::string savePageFile(const std::string& directory, const std::string& baseName, const std::string& extension, const std::vector<std::uint8_t>& bytes) {
  const fs::path folder = createFolder(directory);
  std::error_code error;

  // 同名文件已存在时在文件名后加 -2、-3……
  std::string name = baseName + extension;
  for (unsigned serial = 2; fs::exists(folder / toPath(name), error) && serial < 10000; ++serial) name = baseName + "-" + std::to_string(serial) + extension;

  writeFile(folder, name, bytes);
  return name;
}

void replacePageFile(const std::string& directory, const std::string& fileName, const std::vector<std::uint8_t>& bytes) { writeFile(createFolder(directory), fileName, bytes); }

}  // namespace ember::infra::media