/*
 * ------------------------------------------------------------------------
 * 名称：cheat-handlers.cpp
 * 说明：cheats 模块外壳请求处理的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-10
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "entry/cheats/cheat-handlers.hpp"

#include <utility>

#include "entry/main-requests/param-reader.hpp"
#include "shared/i18n/i18n.hpp"

namespace ember::win32::entry {

using ::ember::i18n::tr;
using ::ember::i18n::trNoop;

namespace {

constexpr const char* kImportTitle = trNoop("导入金手指");
constexpr const char* kExportTitle = trNoop("导出金手指");
constexpr const char* kJsonFilter = trNoop("Ember 金手指文件");
constexpr const char* kTextFilter = trNoop("金手指文本清单");
constexpr const char* kImportPurpose = "cheatsImport";
constexpr const char* kExportPurpose = "cheatsExport";
constexpr const char* kDefaultFileName = trNoop("金手指.json");

}  // namespace

MainRequestHandlers createCheatHandlers(CheatDependencies dependencies) {
  MainRequestHandlers handlers;

  handlers["cheats.openImportFile"] = [dependencies](const nlohmann::json& params, contracts::CoreReplyHandler done) {
    const ParamReader reader(params, {});
    const auto path = dependencies.dialog.pickFile({tr(kImportTitle), {{tr(kJsonFilter), {"json"}}, {tr(kTextFilter), {"txt"}}}, kImportPurpose});
    if (!path) {
      done(contracts::CoreReply::success({{"canceled", true}}));
      return;
    }
    dependencies.core.request("cheats.importFile", nlohmann::json{{"path", *path}}, [done = std::move(done)](contracts::CoreReply reply) {
      if (!reply.ok) {
        done(std::move(reply));
        return;
      }
      done(contracts::CoreReply::success({{"canceled", false}, {"added", reply.result.value("added", 0)}, {"skipped", reply.result.value("skipped", 0)}}));
    });
  };

  handlers["cheats.openExportFile"] = [dependencies](const nlohmann::json& params, contracts::CoreReplyHandler done) {
    const ParamReader reader(params, {});
    const auto path = dependencies.dialog.pickSaveFile({tr(kExportTitle), {{tr(kJsonFilter), {"json"}}}, kExportPurpose, std::nullopt, std::string(tr(kDefaultFileName))});
    if (!path) {
      done(contracts::CoreReply::success({{"canceled", true}}));
      return;
    }
    dependencies.core.request("cheats.exportFile", nlohmann::json{{"path", *path}}, [done = std::move(done)](contracts::CoreReply reply) {
      if (!reply.ok) {
        done(std::move(reply));
        return;
      }
      done(contracts::CoreReply::success({{"canceled", false}, {"count", reply.result.value("count", 0)}}));
    });
  };

  return handlers;
}

}  // namespace ember::win32::entry
