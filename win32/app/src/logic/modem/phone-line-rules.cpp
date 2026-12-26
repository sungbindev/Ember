/*
 * ------------------------------------------------------------------------
 * 名称：phone-line-rules.cpp
 * 说明：电话线模块纯规则的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "logic/modem/phone-line-rules.hpp"

#include <algorithm>

#include "shared/i18n/i18n.hpp"

namespace ember::win32::logic {

using ::ember::i18n::tr;
using ::ember::i18n::trf;

namespace {

/** 取对象里的文字项；没有或不是文字时返回空。 */
std::string stringOf(const nlohmann::json& object, const char* key) {
  const auto found = object.find(key);
  return found != object.end() && found->is_string() ? found->get<std::string>() : std::string();
}

/** 去掉两端的空格与制表符。 */
std::string trim(const std::string& text) {
  const auto first = text.find_first_not_of(" \t");
  if (first == std::string::npos) return {};
  return text.substr(first, text.find_last_not_of(" \t") - first + 1);
}

}  // namespace

std::optional<PhoneLineState> parsePhoneLine(const nlohmann::json& data) {
  if (!data.is_object()) return std::nullopt;
  const auto status = data.find("status");
  if (status == data.end() || !status->is_object()) return std::nullopt;
  PhoneLineState result;
  result.state = stringOf(*status, "state");
  if (result.state.empty()) return std::nullopt;
  result.reason = stringOf(*status, "reason");
  result.number = stringOf(*status, "number");
  const auto line = data.find("line");
  if (line != data.end() && line->is_object()) {
    const auto port = line->find("port");
    result.configured = true;
    result.host = stringOf(*line, "host");
    result.port = port != line->end() && port->is_number_integer() ? port->get<int>() : 0;
  }
  const auto fallback = data.find("defaultLine");
  if (fallback != data.end() && fallback->is_object()) {
    const auto port = fallback->find("port");
    result.hasDefault = true;
    result.defaultHost = stringOf(*fallback, "host");
    result.defaultPort = port != fallback->end() && port->is_number_integer() ? port->get<int>() : 0;
  }
  return result;
}

std::optional<nlohmann::json> phoneLineParams(const std::string& host, const std::string& port, std::string& problem) {
  const std::string hostText = trim(host);
  const std::string portText = trim(port);
  // 地址与端口都空：不带 line 项，表示不接电话线
  if (hostText.empty() && portText.empty()) return nlohmann::json::object();
  if (hostText.empty() || hostText.find_first_of(" \t") != std::string::npos) {
    problem = tr("电话局的地址不能为空，也不能含有空格");
    return std::nullopt;
  }
  int portValue = kDefaultPhoneLinePort;
  if (!portText.empty()) {
    // 最多 5 位的纯数字才转换，避免 stoi 溢出或抛异常
    const bool digits = portText.size() <= 5 && std::all_of(portText.begin(), portText.end(), [](char c) { return c >= '0' && c <= '9'; });
    portValue = digits ? std::stoi(portText) : 0;
    if (portValue < 1 || portValue > 65535) {
      problem = tr("电话局的端口要写 1 到 65535 之间的数字");
      return std::nullopt;
    }
  }
  return nlohmann::json{{"line", {{"host", hostText}, {"port", portValue}}}};
}

contracts::PhoneLineView buildPhoneLineView(const std::optional<PhoneLineState>& state) {
  contracts::PhoneLineView view;
  if (!state) return view;
  if (state->configured) {
    view.host = state->host;
    view.port = std::to_string(state->port);
  }
  if (state->hasDefault) {
    view.defaultHost = state->defaultHost;
    view.defaultPort = std::to_string(state->defaultPort);
  }
  const std::string& reason = state->reason;
  // 状态说明里写上连接的电话局地址与端口
  const std::string address = state->host + ":" + std::to_string(state->port);
  if (state->state == "connecting") {
    view.status = trf("正在连接电话局 {address}。", {{"address", address}});
  } else if (state->state == "registered") {
    view.status = state->number.empty() ? trf("电话线已连接到 {address}。", {{"address", address}}) : trf("电话线已连接到 {address}，本线号码 {number}。", {{"address", address}, {"number", state->number}});
  } else if (state->state == "rejected") {
    view.status = reason.empty() ? trf("电话局 {address} 拒绝了连接。", {{"address", address}}) : trf("电话局 {address} 拒绝了连接：{reason}", {{"address", address}, {"reason", reason}});
  } else if (state->state == "disconnected") {
    view.status = reason.empty() ? trf("没有连上电话局 {address}，5 秒后重试。", {{"address", address}}) : trf("没有连上电话局 {address}：{reason}，5 秒后重试。", {{"address", address}, {"reason", reason}});
  } else {
    view.status = tr("没有设置电话线。");
  }
  return view;
}

}  // namespace ember::win32::logic
