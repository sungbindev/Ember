/*
 * ------------------------------------------------------------------------
 * 名称：cheats.cpp
 * 说明：金手指模块的登记：创建金手指服务，登记 cheats.* 请求。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-10
 * 备注：总开关由外壳保存在界面状态里，经 cheats.setEnabled 交给核心，核心不保存它。
 * ------------------------------------------------------------------------
 */

#include "bootstrap/modules/cheats.hpp"

#include <memory>

#include "contracts/cheats/cheat-service.hpp"
#include "contracts/inspector/inspector-service.hpp"
#include "contracts/runtime/runtime-service.hpp"
#include "infra/cheats/disk-cheat-store.hpp"
#include "infra/cheats/json-cheat-codec.hpp"
#include "logic/cheats/local-cheat-service.hpp"
#include "requests/cheats/cheats-requests.hpp"

namespace ember::bootstrap {

void registerCheats(ModuleRegistry& registry) {
  auto runtime = registry.services.require<contracts::runtime::RuntimeService>();
  auto inspector = registry.services.require<contracts::inspector::InspectorService>();
  auto store = std::make_shared<infra::cheats::DiskCheatStore>(registry.userDataPath / "config" / "cheats");
  auto codec = std::make_shared<infra::cheats::JsonCheatCodec>();
  auto service = std::make_shared<logic::cheats::LocalCheatService>(std::move(runtime), std::move(inspector), std::move(store), std::move(codec), registry.events);
  registry.services.provide<contracts::cheats::CheatService>(service);
  requests::cheats::addCheatsRequests(registry.requests, service);
}

}  // namespace ember::bootstrap
