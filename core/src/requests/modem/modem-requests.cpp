/*
 * ------------------------------------------------------------------------
 * 名称：modem-requests.cpp
 * 说明：modem 模块的请求登记实现：校验参数，交给调制解调器服务。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：无
 * ------------------------------------------------------------------------
 */

#include "requests/modem/modem-requests.hpp"

#include "contracts/modem/generated/modem.hpp"

namespace ember::requests::modem {

namespace contract = ::ember::contracts::modem;

void addModemRequests(platform::RequestRouter& router, std::shared_ptr<contract::ModemService> service) {
  router.add("modem", contract::MODEM_GET_LINE_REQUEST, [service](const nlohmann::json& params, const platform::CancellationToken&) {
    static_cast<void>(contract::parseModemGetLineParams(params, "params"));
    return nlohmann::json(service->getLine());
  });
  router.add("modem", contract::MODEM_SET_LINE_REQUEST, [service](const nlohmann::json& params, const platform::CancellationToken&) {
    const auto parsed = contract::parseModemSetLineParams(params, "params");
    return nlohmann::json(service->setLine(parsed));
  });
  router.add("modem", contract::MODEM_STATUS_REQUEST, [service](const nlohmann::json& params, const platform::CancellationToken&) {
    static_cast<void>(contract::parseModemStatusParams(params, "params"));
    return nlohmann::json(service->status());
  });
}

}  // namespace ember::requests::modem
