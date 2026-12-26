/*
 * ------------------------------------------------------------------------
 * 名称：movie-requests.cpp
 * 说明：movie 模块的请求登记实现，见 movie-requests.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-23
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "requests/movie/movie-requests.hpp"

namespace ember::requests::movie {

namespace contract = contracts::movie;

void addMovieRequests(platform::RequestRouter& router, std::shared_ptr<contract::MovieService> service) {
  router.add("movie", contract::MOVIE_RECORD_REQUEST, [service](const nlohmann::json& params, const platform::CancellationToken&) {
    const auto parsed = contract::parseMovieRecordParams(params, "params");
    return nlohmann::json(contract::MovieRecordResult{service->record(parsed.restart.value_or(false))});
  });
  router.add("movie", contract::MOVIE_STOP_REQUEST, [service](const nlohmann::json& params, const platform::CancellationToken&) {
    static_cast<void>(contract::parseMovieStopParams(params, "params"));
    return nlohmann::json(contract::MovieStopResult{service->stop()});
  });
  router.add("movie", contract::MOVIE_PLAY_REQUEST, [service](const nlohmann::json& params, const platform::CancellationToken&) {
    const auto parsed = contract::parseMoviePlayParams(params, "params");
    return nlohmann::json(contract::MoviePlayResult{service->play(parsed.restart.value_or(false))});
  });
  router.add("movie", contract::MOVIE_STATUS_REQUEST, [service](const nlohmann::json& params, const platform::CancellationToken&) {
    static_cast<void>(contract::parseMovieStatusParams(params, "params"));
    return nlohmann::json(contract::MovieStatusResult{service->status()});
  });
  router.add("movie", contract::MOVIE_SAVE_REQUEST, [service](const nlohmann::json& params, const platform::CancellationToken&) {
    const auto parsed = contract::parseMovieSaveParams(params, "params");
    return nlohmann::json(contract::MovieSaveResult{service->save(parsed.file)});
  });
  router.add("movie", contract::MOVIE_LOAD_REQUEST, [service](const nlohmann::json& params, const platform::CancellationToken&) {
    const auto parsed = contract::parseMovieLoadParams(params, "params");
    return nlohmann::json(contract::MovieLoadResult{service->load(parsed.file)});
  });
  router.add("movie", contract::MOVIE_IMPORT_FILE_REQUEST, [service](const nlohmann::json& params, const platform::CancellationToken&) {
    const auto parsed = contract::parseMovieImportFileParams(params, "params");
    return nlohmann::json(contract::MovieImportFileResult{service->importFile(parsed.path)});
  });
  router.add("movie", contract::MOVIE_EXPORT_FILE_REQUEST, [service](const nlohmann::json& params, const platform::CancellationToken&) {
    const auto parsed = contract::parseMovieExportFileParams(params, "params");
    return nlohmann::json(contract::MovieExportFileResult{service->exportFile(parsed.path)});
  });
}

}  // namespace ember::requests::movie
