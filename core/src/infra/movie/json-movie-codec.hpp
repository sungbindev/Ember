/*
 * ------------------------------------------------------------------------
 * 名称：json-movie-codec.hpp
 * 说明：录像文件编码与解码的 JSON 实现，支持录制起点状态与不带状态的输入录像。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-23
 * 备注：格式为 ember-movie；版本 2 可带初始状态，版本 1 只有输入记录。
 * ------------------------------------------------------------------------
 */

#pragma once

#include "contracts/movie/movie-codec.hpp"

namespace ember::infra::movie {

/** JSON 录像编解码。 */
class JsonMovieCodec final : public contracts::movie::MovieCodec {
 public:
  [[nodiscard]] std::vector<std::uint8_t> encode(const contracts::runtime::MovieData& movie) const override;
  [[nodiscard]] contracts::runtime::MovieData decode(std::span<const std::uint8_t> bytes) const override;
};

}  // namespace ember::infra::movie
