/*
 * ------------------------------------------------------------------------
 * 名称：state-handlers.cpp
 * 说明：states 模块的外壳请求处理的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-09
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "entry/states/state-handlers.hpp"

#include <utility>

#include "entry/main-requests/param-reader.hpp"
#include "shared/i18n/i18n.hpp"

namespace ember::win32::entry {

using ::ember::i18n::tr;

using ::ember::i18n::trNoop;

namespace {

constexpr const char* kSaveTitle = trNoop("保存即时存档");
constexpr const char* kLoadTitle = trNoop("读取即时存档");
constexpr const char* kFilter = trNoop("Ember 即时存档");
constexpr const char* kExtension = "es";
constexpr const char* kSavePurpose = "stateSave";
constexpr const char* kLoadPurpose = "stateLoad";
constexpr const char* kDefaultFileName = trNoop("存档.es");

}  // namespace

MainRequestHandlers createStateHandlers(StateDependencies dependencies) {
  MainRequestHandlers handlers;

  handlers["states.openSaveFile"] = [dependencies](const nlohmann::json& params, contracts::CoreReplyHandler done) {
    const ParamReader reader(params, {});
    const auto path = dependencies.dialog.pickSaveFile({tr(kSaveTitle), {{tr(kFilter), {kExtension}}}, kSavePurpose, std::nullopt, std::string(tr(kDefaultFileName))});
    if (!path) {
      done(contracts::CoreReply::success({{"canceled", true}}));
      return;
    }
    dependencies.core.request("states.saveFile", nlohmann::json{{"path", *path}}, [done = std::move(done)](contracts::CoreReply reply) {
      done(reply.ok ? contracts::CoreReply::success({{"canceled", false}}) : std::move(reply));
    });
  };

  handlers["states.openLoadFile"] = [dependencies](const nlohmann::json& params, contracts::CoreReplyHandler done) {
    const ParamReader reader(params, {});
    const auto path = dependencies.dialog.pickFile({tr(kLoadTitle), {{tr(kFilter), {kExtension}}}, kLoadPurpose});
    if (!path) {
      done(contracts::CoreReply::success({{"canceled", true}}));
      return;
    }
    dependencies.core.request("states.loadFile", nlohmann::json{{"path", *path}}, [done = std::move(done)](contracts::CoreReply reply) {
      done(reply.ok ? contracts::CoreReply::success({{"canceled", false}}) : std::move(reply));
    });
  };

  return handlers;
}

}  // namespace ember::win32::entry
