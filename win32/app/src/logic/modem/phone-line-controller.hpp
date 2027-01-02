/*
 * ------------------------------------------------------------------------
 * 名称：phone-line-controller.hpp
 * 说明：电话线模块的控制器：核心就绪后读取电话线的设置与连接状态，订阅 modem.lineChanged 保持最新，核心重启后重新读取；执行“保存并连接”。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：保存不在本地先改：请求结束后以核心给出的结果为准，无论成功失败都通知界面刷新（失败时输入框要回到核心的内容），失败用通知给出说明；规则见 phone-line-rules.hpp。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "contracts/core-gateway/core-gateway.hpp"
#include "contracts/modem/phone-line-model.hpp"
#include "contracts/shell/request-broker.hpp"
#include "contracts/system/external-links.hpp"
#include "contracts/shell/shell-registry.hpp"
#include "logic/modem/phone-line-rules.hpp"

namespace ember::win32::logic {

/** 电话线模块的控制器。 */
class PhoneLineController final : public contracts::PhoneLineModel {
 public:
  /**
   * @param broker 请求中转：电话线的设置经它读取与保存。
   * @param core 核心网关：订阅核心事件与核心运行状态。
   * @param links 外部链接：打开官方注册页面。
   */
  PhoneLineController(contracts::RequestBroker& broker, contracts::CoreGateway& core, contracts::ExternalLinks& links);
  ~PhoneLineController() override;
  PhoneLineController(const PhoneLineController&) = delete;
  PhoneLineController& operator=(const PhoneLineController&) = delete;

  /**
   * 接上外壳：订阅核心事件与核心运行状态，并读取电话线。
   * @returns 断开的函数。
   */
  std::function<void()> attach(contracts::ShellApi& shell);

  // ---- PhoneLineModel ----
  [[nodiscard]] contracts::PhoneLineView view() const override;
  void connect(const std::string& host, const std::string& port) override;
  void openRegistration() override;
  [[nodiscard]] std::function<void()> subscribe(std::function<void()> handler) override;

  /** 界面语言切换后重新取数据（状态说明随语言变）。 */
  void reload() { load(); }

 private:
  /** 读取核心里的电话线（modem.getLine）。 */
  void load();
  /** 换成新读到的状态，沿用原来的默认设置。 */
  void replaceState(std::optional<PhoneLineState> next);
  /** 处理 modem.lineChanged。 */
  void handleEvent(const std::string& name, const nlohmann::json& data);
  /** 核心运行状态变了：运行时重新读取，否则清空。 */
  void handleCoreStatus(const contracts::CoreStatus& status);
  /** 用通知说明保存失败的原因。 */
  void report(const std::string& text);
  /** 内容变了才通知订阅者；force 为 true 时内容没变也通知。 */
  void changed(bool force = false);
  /** 经请求中转问核心，回复在控制器还在、还接着同一个外壳时才调 done。 */
  void ask(const std::string& name, nlohmann::json params, std::function<void(const contracts::CoreReply&)> done);

  contracts::RequestBroker& broker_;
  contracts::CoreGateway& core_;
  contracts::ExternalLinks& links_;
  contracts::ShellApi* shell_{nullptr};
  /** 取消核心事件与核心状态订阅的函数。 */
  std::vector<std::function<void()>> stops_;
  /** 控制器是否还活着：给延后回来的回调用。 */
  std::shared_ptr<bool> alive_{std::make_shared<bool>(true)};
  /** 接上外壳的次数：断开过之前发出的请求的回复作废。 */
  std::uint64_t generation_{0};
  /** 最近一次读取的序号：只认最后一次的回复。 */
  std::uint64_t loadRequest_{0};

  /** 核心给出的电话线状态；还没读到时没有值。 */
  std::optional<PhoneLineState> state_;
  /** 上一次通知订阅者的内容：用来判断有没有变化。 */
  contracts::PhoneLineView shown_;
  std::map<int, std::function<void()>> listeners_;
  int nextListener_{1};
};

}  // namespace ember::win32::logic
