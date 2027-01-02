/*
 * ------------------------------------------------------------------------
 * 名称：disk-cartridge-file-writer.cpp
 * 说明：卡带相关文件写入的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-30
 * ------------------------------------------------------------------------
 */

#include "infra/cartridges/disk-cartridge-file-writer.hpp"

#include <filesystem>
#include <fstream>
#include <stdexcept>

#include "contracts/cartridges/cartridge-error.hpp"
#include "shared/errors/core-error.hpp"
#include "shared/i18n/i18n.hpp"

namespace ember::infra::cartridges {

using ::ember::i18n::tr;
using ::ember::i18n::trf;

namespace api = contracts::cartridges;
namespace fs = std::filesystem;

void DiskCartridgeFileWriter::write(const std::string& path, std::span<const std::uint8_t> bytes) const {
  try {
    const fs::path target(std::u8string(path.begin(), path.end()));
    if (target.has_parent_path()) fs::create_directories(target.parent_path());
    fs::path temporary = target;
    temporary += ".tmp";
    {
      std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
      stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
      stream.flush();
      if (!stream) throw std::runtime_error(tr("无法写入文件"));
    }
    fs::rename(temporary, target);
  } catch (const std::exception& error) {
    throw shared::CoreError(api::ERROR_FILE_FAILED, trf("无法保存游戏包：{what}", {{"what", error.what()}}));
  }
}

}  // namespace ember::infra::cartridges