/*
 * ------------------------------------------------------------------------
 * 名称：url.hpp
 * 说明：网址的解析与相对网址的合并：只认 http 与 https，拒绝带用户名口令的网址；网页浏览与站点共用。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：解析结果的主机名是小写，路径加查询部分总以 / 开头，片段（# 之后）丢弃；
 *       用户输入的没有协议的地址（如 www.bta.net.cn）按 http 处理。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace ember::exchange {

/** 一个 http 或 https 网址。 */
struct Url {
  bool secure{false};
  std::string host;
  std::uint16_t port{80};
  /** 路径加查询，以 / 开头。 */
  std::string target{"/"};

  /** 完整网址文字（默认端口省略）。 */
  [[nodiscard]] std::string text() const;
  /** 路径部分（不含查询）。 */
  [[nodiscard]] std::string path() const;
};

/** 解析绝对网址；不是 http 或 https、主机名不合格、带用户信息时没有值。 */
[[nodiscard]] std::optional<Url> parseUrl(const std::string& text);

/** 解析用户输入：没有 :// 的当作 http 网址。 */
[[nodiscard]] std::optional<Url> parseTypedUrl(const std::string& text);

/** 相对 base 解析 reference（绝对网址、//主机、/路径、相对路径、?查询、#片段都认）；结果不是 http 或 https 时没有值。 */
[[nodiscard]] std::optional<Url> resolveUrl(const Url& base, const std::string& reference);

}  // namespace ember::exchange
