/*
 * ------------------------------------------------------------------------
 * 名称：movie.cpp
 * 说明：输入录像模块的登记：创建录像服务并登记 movie.* 请求。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-23
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "bootstrap/modules/movie.hpp"

#include <memory>

#include "contracts/movie/movie-service.hpp"
#include "contracts/output/debug-file-writer.hpp"
#include "contracts/runtime/runtime-service.hpp"
#include "infra/movie/disk-movie-file-store.hpp"
#include "infra/movie/json-movie-codec.hpp"
#include "logic/movie/local-movie-service.hpp"
#include "requests/movie/movie-requests.hpp"

namespace ember::bootstrap {

void registerMovie(ModuleRegistry& registry) {
  auto service = std::make_shared<logic::movie::LocalMovieService>(registry.services.require<contracts::runtime::RuntimeService>(),
                                                                   std::make_shared<infra::movie::JsonMovieCodec>(),
                                                                   std::make_shared<infra::movie::DiskMovieFileStore>(),
                                                                   registry.services.require<contracts::output::DebugFileWriter>(), registry.events);
  registry.services.provide<contracts::movie::MovieService>(service);
  requests::movie::addMovieRequests(registry.requests, service);
}

}  // namespace ember::bootstrap
