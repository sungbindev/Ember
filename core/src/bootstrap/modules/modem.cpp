/*
 * ------------------------------------------------------------------------
 * 名称：modem.cpp
 * 说明：调制解调器模块的登记：创建电话线（经 TCP 连到电话局程序）与设置的文件存取（config/modem.json），
 *       把线路绑定到 runtime 模块提供的转接对象，创建调制解调器服务并登记 modem.* 请求。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：取用 runtime 模块提供的运行服务与电话线转接对象，须排在 runtime 之后；核心停止时先断开电话线，再停模拟线程。
 * ------------------------------------------------------------------------
 */

#include "bootstrap/modules/modem.hpp"

#include <memory>

#include "bootstrap/machines/common/phone-line-relay.hpp"
#include "contracts/modem/modem-service.hpp"
#include "contracts/runtime/runtime-service.hpp"
#include "infra/modem/json-line-store.hpp"
#include "infra/modem/tcp-line-connection.hpp"
#include "infra/modem/tcp-phone-line.hpp"
#include "logic/modem/modem-manager.hpp"
#include "requests/modem/modem-requests.hpp"

namespace ember::bootstrap {

void registerModem(ModuleRegistry& registry) {
  auto line = std::make_shared<infra::phoneline::TcpPhoneLine>();
  registry.services.require<PhoneLineRelay>()->bind(line);
  auto store = std::make_shared<infra::modem::JsonLineStore>(registry.userDataPath / "config" / "modem.json", registry.errors);
  auto connection = std::make_shared<infra::phoneline::TcpLineConnection>(line);
  auto service = std::make_shared<logic::modem::ModemManager>(store, connection, registry.services.require<contracts::runtime::RuntimeService>(), registry.events);
  registry.services.provide<contracts::modem::ModemService>(service);
  requests::modem::addModemRequests(registry.requests, service);
  service->start();
  // 后登记的先停：本模块排在运行模块之后，所以核心停止时先断开电话线，再停模拟线程。
  registry.stopHandlers.push_back([service] { service->shutdown(); });
}

}  // namespace ember::bootstrap
