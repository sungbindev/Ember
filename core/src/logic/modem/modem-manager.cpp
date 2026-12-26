/*
 * ------------------------------------------------------------------------
 * 名称：modem-manager.cpp
 * 说明：调制解调器服务的实现，见 modem-manager.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * ------------------------------------------------------------------------
 */

#include "logic/modem/modem-manager.hpp"

#include "shared/errors/core-error.hpp"
#include "shared/i18n/i18n.hpp"

namespace ember::logic::modem {

using ::ember::i18n::tr;
using ::ember::i18n::trf;

namespace api = contracts::modem;

namespace {

/** 调制解调器状态的名字（与 schema 一致）。 */
const char* stateName(contracts::hardware::ModemState state) {
  switch (state) {
    case contracts::hardware::ModemState::NoLine: return "noLine";
    case contracts::hardware::ModemState::OnHook: return "onHook";
    case contracts::hardware::ModemState::Dialing: return "dialing";
    case contracts::hardware::ModemState::Ringing: return "ringing";
    case contracts::hardware::ModemState::Handshaking: return "handshaking";
    case contracts::hardware::ModemState::Connected: return "connected";
  }
  return "noLine";
}

}  // namespace

ModemManager::ModemManager(std::shared_ptr<api::LineStore> store, std::shared_ptr<api::LineConnection> connection, std::shared_ptr<contracts::runtime::RuntimeService> runtime,
                           std::shared_ptr<platform::EventSink> events)
    : store_(std::move(store)), connection_(std::move(connection)), runtime_(std::move(runtime)), events_(std::move(events)) {}

ModemManager::~ModemManager() { shutdown(); }

void ModemManager::start() {
  connection_->setStatusHandler([this] { announce(); });
  std::optional<api::LineSetting> loaded = store_->load();
  // 从来没有保存过设置（没有文件）时按默认设置连接，不写文件；用户保存过“不接电话线”时文件存在，不会再自动连接
  if (!loaded && !store_->exists()) loaded = api::defaultLine();
  {
    std::lock_guard lock(mutex_);
    setting_ = loaded;
  }
  if (loaded) connection_->start(*loaded);
}

void ModemManager::shutdown() {
  {
    std::lock_guard lock(mutex_);
    if (stopped_) return;
    stopped_ = true;
  }
  // 先摘掉状态回调，再停连接，停止过程中的状态变化不再发事件
  connection_->setStatusHandler(nullptr);
  connection_->stop();
}

api::ModemGetLineResult ModemManager::getLine() {
  api::ModemGetLineResult result;
  {
    std::lock_guard lock(mutex_);
    result.line = setting_;
  }
  result.defaultLine = api::defaultLine();
  result.status = connection_->status();
  return result;
}

api::ModemSetLineResult ModemManager::setLine(const api::ModemSetLineParams& params) {
  std::optional<api::LineSetting> next = params.line;
  // 先校验，不合格时什么也不改
  if (next) {
    if (next->host.empty() || next->host.find_first_of(" \t\r\n") != std::string::npos) throw shared::CoreError(std::string(api::ERROR_INVALID_LINE), tr("电话局的地址不能为空，也不能含有空格"));
  }
  bool changed = false;
  {
    std::lock_guard lock(mutex_);
    const auto same = [](const std::optional<api::LineSetting>& a, const std::optional<api::LineSetting>& b) {
      if (a.has_value() != b.has_value()) return false;
      return !a || (a->host == b->host && a->port == b->port);
    };
    changed = !same(setting_, next);
    setting_ = next;
  }
  // 没变化时不写文件、不重连、不发事件
  std::string failure;
  const bool saved = !changed || store_->save(next, failure);
  if (changed) {
    if (next) connection_->start(*next);
    else connection_->stop();
    announce();
  }
  // 保存失败也已经按新设置连接，只是下次启动不会记住
  if (!saved) throw shared::CoreError(api::ERROR_SAVE_FAILED, trf("无法保存电话线设置，设置只在本次运行里有效：{failure}", {{"failure", failure}}));
  api::ModemSetLineResult result;
  result.line = next;
  result.status = connection_->status();
  return result;
}

api::ModemStatusResult ModemManager::status() {
  api::ModemStatusResult result;
  result.line = connection_->status();
  // 调制解调器在主机上，要在模拟线程上读
  std::optional<contracts::hardware::ModemInfo> info;
  runtime_->useMachine([&info](contracts::hardware::Machine& machine) { info = machine.modemInfo(); });
  result.attached = info.has_value();
  if (info) {
    result.state = stateName(info->state);
    result.rate = static_cast<std::int64_t>(info->rate);
    result.number = info->number;
  }
  return result;
}

/** 发 modem.lineChanged；已经关闭或没有事件发布器时不发。 */
void ModemManager::announce() {
  if (events_ == nullptr) return;
  api::ModemLineChangedData data;
  {
    std::lock_guard lock(mutex_);
    if (stopped_) return;
    data.line = setting_;
  }
  data.status = connection_->status();
  events_->publish(api::MODEM_LINE_CHANGED_EVENT, nlohmann::json(data));
}

}  // namespace ember::logic::modem
