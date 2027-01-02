/*
 * ------------------------------------------------------------------------
 * 名称：modem-requests.hpp
 * 说明：modem 模块的请求登记：把 modem.* 请求名映射到调制解调器服务的方法。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：无
 * ------------------------------------------------------------------------
 */

#pragma once

#include <memory>

#include "contracts/modem/modem-service.hpp"
#include "platform/requests/request-router.hpp"

namespace ember::requests::modem {

/** 登记 modem 模块的请求：读取与替换电话线设置、读取调制解调器状态。 */
void addModemRequests(platform::RequestRouter& router, std::shared_ptr<contracts::modem::ModemService> service);

}  // namespace ember::requests::modem
