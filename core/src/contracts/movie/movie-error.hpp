/*
 * ------------------------------------------------------------------------
 * 名称：movie-error.hpp
 * 说明：movie 模块的错误码：没有录像、录像文件不合格、录像与当前游戏不符和文件读写失败。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-23
 * 备注：错误码以模块名 movie 开头，取值与 schema/movie.schema.json 登记的一致。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <string_view>

namespace ember::contracts::movie {

/** 还没有装入卡带或整机开机。 */
inline constexpr std::string_view ERROR_NO_MACHINE = "movie.noMachine";
/** 主机没有通电。 */
inline constexpr std::string_view ERROR_NOT_POWERED = "movie.notPowered";
/** 当前主机或卡带不支持状态恢复。 */
inline constexpr std::string_view ERROR_STATE_UNSUPPORTED = "movie.stateUnsupported";
/** 录制起点与当前主机不兼容。 */
inline constexpr std::string_view ERROR_STATE_INCOMPATIBLE = "movie.stateIncompatible";
/** 没有可操作的录像，或没有在录制与回放。 */
inline constexpr std::string_view ERROR_NO_MOVIE = "movie.noMovie";
/** 录像文件的内容不合格。 */
inline constexpr std::string_view ERROR_INVALID_MOVIE = "movie.invalidMovie";
/** 录像的机型或卡带与当前主机不一致。 */
inline constexpr std::string_view ERROR_INCOMPATIBLE = "movie.incompatible";
/** 用户选定的录像文件读写失败。 */
inline constexpr std::string_view ERROR_FILE_FAILED = "movie.fileFailed";
/** 调试输出文件名不合格。 */
inline constexpr std::string_view ERROR_INVALID_FILE_NAME = "movie.invalidFileName";
/** 调试输出文件不存在。 */
inline constexpr std::string_view ERROR_FILE_NOT_FOUND = "movie.fileNotFound";

}  // namespace ember::contracts::movie
