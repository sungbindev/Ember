/*
 * ------------------------------------------------------------------------
 * 名称：phone-line-controller.cpp
 * 说明：电话线模块控制器的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "logic/modem/phone-line-controller.hpp"

#include "shared/i18n/i18n.hpp"

namespace ember::win32::logic {

using ::ember::i18n::tr;
using ::ember::i18n::trNoop;

namespace {

/** 失败时没有原因文字的通用说明。 */
constexpr const char* kFailed = trNoop("操作失败。");
/** 保存失败通知的前缀。 */
constexpr const char* kSaveFailedPrefix = trNoop("电话线设置失败：");
/** 官方测试电话局的注册账号页面。 */
constexpr const char* kRegistrationUrl = "http://112.126.58.130:8080/";
/** 打开注册页面失败的通知前缀。 */
constexpr const char* kOpenRegistrationFailed = trNoop("无法打开注册页面");

/** 核心返回的错误说明；没有说明时用通用说明。 */
std::string errorText(const contracts::CoreError& error) { return error.message.empty() ? std::string(tr(kFailed)) : error.message; }

}  // namespace

PhoneLineController::PhoneLineController(contracts::RequestBroker& broker, contracts::CoreGateway& core, contracts::ExternalLinks& links) : broker_(broker), core_(core), links_(links) {}

PhoneLineController::~PhoneLineController() {
  // 让还没回来的请求回复不再处理
  *alive_ = false;
  for (const auto& stop : stops_) stop();
}

std::function<void()> PhoneLineController::attach(contracts::ShellApi& shell) {
  // 断开：取消订阅，并让旧的请求回复作废
  const auto stopAll = [this] {
    for (const auto& stop : stops_) stop();
    stops_.clear();
    shell_ = nullptr;
    ++generation_;
    ++loadRequest_;
  };
  stopAll();
  shell_ = &shell;
  stops_.push_back(core_.onEvent([this](const std::string& name, const nlohmann::json& data) { handleEvent(name, data); }));
  stops_.push_back(core_.onStatusChange([this](const contracts::CoreStatus& status) { handleCoreStatus(status); }));
  load();
  return stopAll;
}

contracts::PhoneLineView PhoneLineController::view() const { return buildPhoneLineView(state_); }

void PhoneLineController::openRegistration() {
  if (shell_ == nullptr) return;
  const std::string error = links_.open(kRegistrationUrl);
  if (!error.empty()) shell_->notify(std::string(tr(kOpenRegistrationFailed)) + "：" + error, contracts::NotificationLevel::Error);
}

/** 内容变了（或 force）才通知订阅者。 */
void PhoneLineController::changed(bool force) {
  const contracts::PhoneLineView now = view();
  if (now == shown_ && !force) return;
  shown_ = now;
  // 回调里可能取消订阅，先复制一份再逐个调用
  const auto listeners = listeners_;
  for (const auto& [id, listener] : listeners) {
    if (listeners_.find(id) != listeners_.end()) listener();
  }
}

std::function<void()> PhoneLineController::subscribe(std::function<void()> handler) {
  const int id = nextListener_++;
  listeners_[id] = std::move(handler);
  // 取消订阅的函数可能在控制器销毁后才被调用
  const auto alive = alive_;
  return [this, alive, id] {
    if (*alive) listeners_.erase(id);
  };
}

/** 经请求中转问核心；回复回来时控制器还在、还接着同一个外壳才处理。 */
void PhoneLineController::ask(const std::string& name, nlohmann::json params, std::function<void(const contracts::CoreReply&)> done) {
  const auto alive = alive_;
  const auto generation = generation_;
  broker_.request(name, std::move(params), [this, alive, generation, done = std::move(done)](contracts::CoreReply reply) {
    // 控制器已经销毁，或这之间断开过、重新接上过：旧的回复不处理
    if (!*alive || generation != generation_ || shell_ == nullptr) return;
    done(reply);
  });
}

/** 用通知告诉用户保存失败的原因。 */
void PhoneLineController::report(const std::string& text) {
  if (shell_ != nullptr) shell_->notify(tr(kSaveFailedPrefix) + text, contracts::NotificationLevel::Error);
}

/** 读取电话线；连续读取时只认最后一次的回复。 */
void PhoneLineController::load() {
  if (shell_ == nullptr) return;
  const auto current = ++loadRequest_;
  ask("modem.getLine", nlohmann::json::object(), [this, current](const contracts::CoreReply& reply) {
    if (loadRequest_ != current || !reply.ok) return;
    state_ = parsePhoneLine(reply.result);
    changed();
  });
}

/** 换成新读到的状态；只有 modem.getLine 的结果带默认设置，其余的沿用原来的。 */
void PhoneLineController::replaceState(std::optional<PhoneLineState> next) {
  if (!next) return;
  if (!next->hasDefault && state_ && state_->hasDefault) {
    next->hasDefault = true;
    next->defaultHost = state_->defaultHost;
    next->defaultPort = state_->defaultPort;
  }
  state_ = std::move(next);
}

void PhoneLineController::handleEvent(const std::string& name, const nlohmann::json& data) {
  if (name != "modem.lineChanged") return;
  replaceState(parsePhoneLine(data));
  changed();
}

/** 核心运行时重新读取；其他状态下清空，并让还没回来的读取作废。 */
void PhoneLineController::handleCoreStatus(const contracts::CoreStatus& status) {
  if (status.state == contracts::CoreState::Running) {
    load();
    return;
  }
  ++loadRequest_;
  state_.reset();
  changed();
}

void PhoneLineController::connect(const std::string& host, const std::string& port) {
  if (shell_ == nullptr) return;
  std::string problem;
  const auto params = phoneLineParams(host, port, problem);
  if (!params) {
    report(problem);
    // 输入框里的文字不合格，回到核心保存的内容
    changed(true);
    return;
  }
  ask("modem.setLine", *params, [this](const contracts::CoreReply& reply) {
    if (!reply.ok) {
      report(errorText(reply.error));
    } else {
      replaceState(parsePhoneLine(reply.result));
    }
    // 无论成功失败都通知界面，输入框回到核心保存的内容
    changed(true);
  });
}

}  // namespace ember::win32::logic
