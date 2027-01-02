/*
 * ------------------------------------------------------------------------
 * 名称：cartridge-handlers.cpp
 * 说明：cartridges 模块的外壳请求处理的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-19
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "entry/cartridges/cartridge-handlers.hpp"

#include "entry/main-requests/cartridge-loading.hpp"
#include "entry/main-requests/dropped-path.hpp"
#include "entry/main-requests/param-reader.hpp"
#include "shared/i18n/i18n.hpp"

namespace ember::win32::entry {

using ::ember::i18n::tr;

using ::ember::i18n::trNoop;

namespace {

constexpr const char* kTitle = trNoop("打开卡带");
constexpr const char* kFilter = trNoop("NES 卡带与游戏包");
constexpr const char* kDroppedNotFoundMessage = trNoop("拖入的文件已失效或不是 NES 卡带或游戏包，请重新拖入");
constexpr const char* kRecentNotFoundMessage = trNoop("这个卡带已不在最近打开的清单里");
constexpr const char* kDroppedNotFound = "cartridges.droppedNotFound";
constexpr const char* kRecentNotFound = "cartridges.recentNotFound";
constexpr const char* kExportTitle = trNoop("导出游戏包");
constexpr const char* kExportFilter = trNoop("Ember 游戏包");
constexpr const char* kExportPurpose = "cartridgeExport";
constexpr const char* kDefaultExportName = trNoop("游戏.enes");

}  // namespace

MainRequestHandlers createCartridgeHandlers(CartridgeDependencies dependencies) {
  MainRequestHandlers handlers;

  handlers["cartridges.open"] = [dependencies](const nlohmann::json& params, contracts::CoreReplyHandler done) {
    const ParamReader reader(params, {"droppedId"});
    const auto droppedId = reader.integer("droppedId", 1, INT64_MAX);
    std::optional<std::string> path;
    if (!droppedId) {
      path = dependencies.dialog.pickFile({tr(kTitle), {{tr(kFilter), {"nes", "enes"}}}, "cartridge"});
    } else {
      path = resolveDroppedPath(dependencies.dropped, *droppedId, {"nes", "enes"});
      if (!path) {
        done(contracts::CoreReply::failure(kDroppedNotFound, tr(kDroppedNotFoundMessage)));
        return;
      }
    }
    if (!path) {
      done(contracts::CoreReply::success({{"canceled", true}}));
      return;
    }
    loadAndRememberCartridge(dependencies.core, dependencies.recent, *path, [done](contracts::CoreReply reply) {
      done(reply.ok ? contracts::CoreReply::success({{"canceled", false}, {"loaded", std::move(reply.result)}}) : std::move(reply));
    });
  };

  handlers["cartridges.recent"] = [dependencies](const nlohmann::json& params, contracts::CoreReplyHandler done) {
    const ParamReader reader(params, {});
    nlohmann::json items = nlohmann::json::array();
    for (const contracts::RecentCartridge& item : dependencies.recent.list()) items.push_back({{"id", item.id}, {"name", item.name}});
    done(contracts::CoreReply::success({{"items", std::move(items)}}));
  };

  handlers["cartridges.openRecent"] = [dependencies](const nlohmann::json& params, contracts::CoreReplyHandler done) {
    const ParamReader reader(params, {"id"});
    const std::int64_t id = reader.requiredInteger("id", 1, INT64_MAX);
    const auto path = dependencies.recent.resolve(id);
    if (!path) {
      done(contracts::CoreReply::failure(kRecentNotFound, tr(kRecentNotFoundMessage)));
      return;
    }
    loadAndRememberCartridge(dependencies.core, dependencies.recent, *path, [done](contracts::CoreReply reply) {
      done(reply.ok ? contracts::CoreReply::success({{"loaded", std::move(reply.result)}}) : std::move(reply));
    });
  };

  handlers["cartridges.clearRecent"] = [dependencies](const nlohmann::json& params, contracts::CoreReplyHandler done) {
    const ParamReader reader(params, {});
    dependencies.recent.clear();
    done(contracts::CoreReply::success(nlohmann::json::object()));
  };

  handlers["cartridges.openExportFile"] = [dependencies](const nlohmann::json& params, contracts::CoreReplyHandler done) {
    const ParamReader reader(params, {"name"});
    const auto name = reader.string("name");
    // 预填的文件名：当前卡带的文件名去掉扩展名加 .enes；没有卡带名时用默认名
    std::string defaultName = tr(kDefaultExportName);
    if (name && !name->empty()) {
      const std::size_t dot = name->find_last_of('.');
      defaultName = (dot == std::string::npos || dot == 0 ? *name : name->substr(0, dot)) + ".enes";
    }
    const auto path = dependencies.dialog.pickSaveFile({tr(kExportTitle), {{tr(kExportFilter), {"enes"}}}, kExportPurpose, std::nullopt, defaultName});
    if (!path) {
      done(contracts::CoreReply::success({{"canceled", true}}));
      return;
    }
    dependencies.core.request("cartridges.exportPackage", nlohmann::json{{"path", *path}}, [done = std::move(done)](contracts::CoreReply reply) {
      done(reply.ok ? contracts::CoreReply::success({{"canceled", false}}) : std::move(reply));
    });
  };

  return handlers;
}

}  // namespace ember::win32::entry
