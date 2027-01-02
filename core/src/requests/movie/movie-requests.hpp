/*
 * ------------------------------------------------------------------------
 * 名称：movie-requests.hpp
 * 说明：movie 模块的请求登记：校验参数并调用输入录像服务。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-23
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <memory>

#include "contracts/movie/movie-service.hpp"
#include "platform/requests/request-router.hpp"

namespace ember::requests::movie {

/** 登记 movie.* 核心请求。 */
void addMovieRequests(platform::RequestRouter& router, std::shared_ptr<contracts::movie::MovieService> service);

}  // namespace ember::requests::movie
