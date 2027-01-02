/*
 * ------------------------------------------------------------------------
 * 名称：json-line-store.cpp
 * 说明：电话线设置的文件存取的实现，见 json-line-store.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * ------------------------------------------------------------------------
 */

#include "infra/modem/json-line-store.hpp"

#include <fstream>
#include <iterator>
#include <stdexcept>
#include <utility>

#include <nlohmann/json.hpp>

#include "shared/i18n/i18n.hpp"

namespace ember::infra::modem {

using ::ember::i18n::tr;
using ::ember::i18n::trf;

namespace api = contracts::modem;
namespace fs = std::filesystem;

namespace {

/** 文件格式的版本。 */
constexpr int FILE_VERSION = 1;

}  // namespace

JsonLineStore::JsonLineStore(fs::path file, std::shared_ptr<platform::ErrorLog> errors) : file_(std::move(file)), errors_(std::move(errors)) {}

bool JsonLineStore::exists() const {
  if (file_.empty()) return true;
  std::error_code error;
  return fs::exists(file_, error);
}

/** 读出设置：文件不存在是没有保存过，读不到、格式或内容不对时记错误日志，都返回空。 */
std::optional<api::LineSetting> JsonLineStore::load() {
  if (file_.empty()) return std::nullopt;
  std::error_code error;
  if (!fs::exists(file_, error)) return std::nullopt;
  std::ifstream stream(file_, std::ios::binary);
  if (!stream) {
    logError("modem.fileUnreadable", tr("无法读取电话线设置文件，按没有设置处理"), error.message());
    return std::nullopt;
  }
  const std::string text((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
  const auto document = nlohmann::json::parse(text, nullptr, false);
  if (!document.is_object() || document.value("version", 0) != FILE_VERSION) {
    logError("modem.fileInvalid", tr("电话线设置文件的格式不对，按没有设置处理"), "");
    return std::nullopt;
  }
  if (!document.contains("line")) return std::nullopt;
  try {
    return api::parseLineSetting(document["line"], "line");
  } catch (const std::exception& exception) {
    logError("modem.fileInvalid", tr("电话线设置文件里的设置不合格，按没有设置处理"), exception.what());
    return std::nullopt;
  }
}

/** 先写临时文件再改名，中途出错不会留下半份文件；失败时记错误日志。 */
bool JsonLineStore::save(const std::optional<api::LineSetting>& line, std::string& failure) {
  if (file_.empty()) return true;
  nlohmann::json document = {{"version", FILE_VERSION}};
  if (line) document["line"] = nlohmann::json(*line);
  try {
    std::error_code error;
    fs::create_directories(file_.parent_path(), error);
    if (error) throw std::runtime_error(trf("无法创建目录：{message}", {{"message", error.message()}}));
    fs::path temporary = file_;
    temporary += ".tmp";
    {
      std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
      const std::string text = document.dump(2);
      stream.write(text.data(), static_cast<std::streamsize>(text.size()));
      stream.flush();
      if (!stream) throw std::runtime_error(tr("无法写入临时文件"));
    }
    fs::rename(temporary, file_, error);
    if (error) {
      fs::remove(temporary, error);
      throw std::runtime_error(tr("无法替换电话线设置文件"));
    }
  } catch (const std::exception& exception) {
    failure = exception.what();
    logError("modem.saveFailed", tr("无法保存电话线设置，设置只在本次运行里有效"), failure);
    return false;
  }
  return true;
}

/** 写一条“modem”模块的错误日志。 */
void JsonLineStore::logError(const std::string& code, const std::string& message, const std::string& reason) const {
  if (errors_ == nullptr) return;
  errors_->write({"modem", code, message, {{"reason", reason}}});
}

}  // namespace ember::infra::modem
