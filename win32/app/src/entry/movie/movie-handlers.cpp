/*
 * ------------------------------------------------------------------------
 * 名称：movie-handlers.cpp
 * 说明：movie 模块外壳请求处理的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-23
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "entry/movie/movie-handlers.hpp"

#include <utility>

#include "entry/main-requests/param-reader.hpp"
#include "shared/i18n/i18n.hpp"

namespace ember::win32::entry {

using ::ember::i18n::tr;
using ::ember::i18n::trNoop;

namespace {

constexpr const char* kSaveTitle = trNoop("保存录像");
constexpr const char* kLoadTitle = trNoop("打开录像");
constexpr const char* kFilter = trNoop("Ember 输入录像");
constexpr const char* kExtension = "emov";
constexpr const char* kSavePurpose = "movieSave";
constexpr const char* kLoadPurpose = "movieLoad";
constexpr const char* kDefaultFileName = trNoop("录像.emov");

}  // namespace

MainRequestHandlers createMovieHandlers(MovieDependencies dependencies) {
  MainRequestHandlers handlers;

  handlers["movie.openSaveFile"] = [dependencies](const nlohmann::json& params, contracts::CoreReplyHandler done) {
    const ParamReader reader(params, {});
    const auto path = dependencies.dialog.pickSaveFile({tr(kSaveTitle), {{tr(kFilter), {kExtension}}}, kSavePurpose, std::nullopt, std::string(tr(kDefaultFileName))});
    if (!path) {
      done(contracts::CoreReply::success({{"canceled", true}}));
      return;
    }
    dependencies.core.request("movie.exportFile", nlohmann::json{{"path", *path}}, [done = std::move(done)](contracts::CoreReply reply) {
      done(reply.ok ? contracts::CoreReply::success({{"canceled", false}, {"movie", reply.result["movie"]}}) : std::move(reply));
    });
  };

  handlers["movie.openLoadFile"] = [dependencies](const nlohmann::json& params, contracts::CoreReplyHandler done) {
    const ParamReader reader(params, {});
    const auto path = dependencies.dialog.pickFile({tr(kLoadTitle), {{tr(kFilter), {kExtension}}}, kLoadPurpose});
    if (!path) {
      done(contracts::CoreReply::success({{"canceled", true}}));
      return;
    }
    dependencies.core.request("movie.importFile", nlohmann::json{{"path", *path}}, [done = std::move(done)](contracts::CoreReply reply) {
      done(reply.ok ? contracts::CoreReply::success({{"canceled", false}, {"movie", reply.result["movie"]}}) : std::move(reply));
    });
  };

  return handlers;
}

}  // namespace ember::win32::entry
