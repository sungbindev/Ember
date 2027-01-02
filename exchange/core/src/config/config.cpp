/*
 * ------------------------------------------------------------------------
 * 名称：config.cpp
 * 说明：电话局配置的实现，见 config.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * ------------------------------------------------------------------------
 */

#include "config/config.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <set>

#include <nlohmann/json.hpp>

#include "shared/phone-line/line-protocol.hpp"

namespace ember::exchange {

using nlohmann::json;

namespace {

constexpr int FILE_VERSION = 1;

}  // namespace

bool validateConfig(const Config& config, std::string& problem) {
  if (config.listenAddress.empty()) {
    problem = "监听地址不能为空";
    return false;
  }
  if (config.port == 0) {
    problem = "端口要在 1 到 65535 之间";
    return false;
  }
  if (config.firstUserNumber < 1 || config.firstUserNumber > 99999999) {
    problem = "用户线的起始号码要在 1 到 99999999 之间";
    return false;
  }
  if (config.maxLines < 1 || config.maxLines > 10000) {
    problem = "最大线路数要在 1 到 10000 之间";
    return false;
  }
  if (config.maxLinesPerAddress < 1 || config.maxLinesPerAddress > config.maxLines) {
    problem = "同一地址的最大活跃线路数要在 1 到最大线路数之间";
    return false;
  }
  if (config.maxIdlePerAddress < config.maxLinesPerAddress || config.maxIdlePerAddress > config.maxLines) {
    problem = "同一地址的最大登记线路数要在最大活跃线路数到最大线路数之间";
    return false;
  }
  if (config.sitePort != 0 && config.sitePort == config.port) {
    problem = "站点端口不能和线路端口相同";
    return false;
  }
  std::set<std::string> numbers;
  for (const ServiceConfig& service : config.services) {
    if (!shared::phoneline::validNumber(service.number)) {
      problem = "服务号码“" + service.number + "”要写 1 到 16 位数字";
      return false;
    }
    if (service.modems < 1 || service.modems > 64) {
      problem = "服务号码 " + service.number + " 的应答调制解调器数量要在 1 到 64 之间";
      return false;
    }
    if (!numbers.insert(service.number).second) {
      problem = "服务号码 " + service.number + " 重复了";
      return false;
    }
  }
  return true;
}

std::optional<Config> parseConfig(const std::string& text, std::string& error) {
  const json document = json::parse(text, nullptr, false);
  if (!document.is_object()) {
    error = "配置文件不是合法的 JSON 对象";
    return std::nullopt;
  }
  Config config;
  try {
    if (const auto listen = document.find("listen"); listen != document.end() && listen->is_object()) {
      config.listenAddress = listen->value("address", config.listenAddress);
      config.port = static_cast<std::uint16_t>(listen->value("port", static_cast<int>(config.port)));
      if (listen->value("port", 1) < 1 || listen->value("port", 1) > 65535) config.port = 0;
    }
    if (const auto lines = document.find("lines"); lines != document.end() && lines->is_object()) {
      config.firstUserNumber = lines->value("firstNumber", config.firstUserNumber);
      config.maxLines = lines->value("max", config.maxLines);
      config.maxLinesPerAddress = lines->value("maxPerAddress", config.maxLinesPerAddress);
      config.maxIdlePerAddress = lines->value("maxIdlePerAddress", config.maxIdlePerAddress);
    }
    if (const auto site = document.find("site"); site != document.end() && site->is_object()) {
      const int port = site->value("port", static_cast<int>(config.sitePort));
      if (port < 0 || port > 65535) {
        error = "站点端口要在 0 到 65535 之间（0 表示不开站点）";
        return std::nullopt;
      }
      config.sitePort = static_cast<std::uint16_t>(port);
      config.browsePrivateAddresses = site->value("browsePrivateAddresses", config.browsePrivateAddresses);
    }
    if (const auto services = document.find("services"); services != document.end()) {
      if (!services->is_array()) {
        error = "services 要写成数组";
        return std::nullopt;
      }
      config.services.clear();
      for (const json& item : *services) {
        if (!item.is_object()) {
          error = "services 里的每一项都要写成对象";
          return std::nullopt;
        }
        config.services.push_back({item.value("number", std::string()), item.value("modems", 4U)});
      }
    }
  } catch (const json::exception&) {
    error = "配置里有类型不对的项";
    return std::nullopt;
  }
  if (!validateConfig(config, error)) return std::nullopt;
  return config;
}

std::string configToJson(const Config& config) {
  json services = json::array();
  for (const ServiceConfig& service : config.services) services.push_back({{"number", service.number}, {"modems", service.modems}});
  const json document = {{"version", FILE_VERSION},
                         {"listen", {{"address", config.listenAddress}, {"port", config.port}}},
                         {"lines", {{"firstNumber", config.firstUserNumber}, {"max", config.maxLines}, {"maxPerAddress", config.maxLinesPerAddress}, {"maxIdlePerAddress", config.maxIdlePerAddress}}},
                         {"site", {{"port", config.sitePort}, {"browsePrivateAddresses", config.browsePrivateAddresses}}},
                         {"services", services}};
  return document.dump(2) + "\n";
}

std::optional<Config> loadConfig(const std::filesystem::path& file, bool& exists, std::string& error) {
  std::error_code code;
  exists = std::filesystem::exists(file, code);
  if (!exists) return Config{};
  std::ifstream stream(file, std::ios::binary);
  if (!stream) {
    error = "无法读取配置文件 " + file.string();
    return std::nullopt;
  }
  const std::string text((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
  return parseConfig(text, error);
}

bool saveConfig(const std::filesystem::path& file, const Config& config, std::string& error) {
  std::string problem;
  if (!validateConfig(config, problem)) {
    error = problem;
    return false;
  }
  std::filesystem::path temporary = file;
  temporary += ".tmp";
  {
    std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
    const std::string text = configToJson(config);
    stream.write(text.data(), static_cast<std::streamsize>(text.size()));
    stream.flush();
    if (!stream) {
      error = "无法写入 " + temporary.string();
      return false;
    }
  }
  std::error_code code;
  std::filesystem::rename(temporary, file, code);
  if (code) {
    std::filesystem::remove(temporary, code);
    error = "无法替换配置文件 " + file.string();
    return false;
  }
  return true;
}

}  // namespace ember::exchange
