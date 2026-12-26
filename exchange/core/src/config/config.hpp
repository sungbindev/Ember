/*
 * ------------------------------------------------------------------------
 * 名称：config.hpp
 * 说明：电话局程序的配置：监听地址与端口、用户线的号码与数量限制、服务号码表、站点端口；JSON 的读取、校验与保存。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：Windows 版与 Linux 版共用同一个文件 config.json（在服务数据目录里，格式见 docs/14-调制解调器与联网.md 第 5.1 节）；
 *       手写时缺少的项用默认值，不认识的项忽略；值不合格时整份配置作废并说明原因。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace ember::exchange {

/** 一个服务号码：拨到它时由应答调制解调器接听，同时能接的线数是 modems。 */
struct ServiceConfig {
  std::string number;
  unsigned modems{4};

  friend bool operator==(const ServiceConfig&, const ServiceConfig&) = default;
};

/** 电话局的配置。 */
struct Config {
  /** 监听的 IPv4 地址：默认 0.0.0.0（所有网卡），只让本机能连时改成 127.0.0.1。 */
  std::string listenAddress{"0.0.0.0"};
  std::uint16_t port{6860};
  /** 用户线的起始号码：按登记顺序从它往后分配。 */
  unsigned firstUserNumber{8001};
  /** 同时登记的用户线上限。 */
  unsigned maxLines{200};
  /** 同一个 IP 地址同时活跃（摩机、拨号、振铃、通话、听忙音）的用户线上限；空闲挂机不占这个额度。 */
  unsigned maxLinesPerAddress{4};
  /** 同一个 IP 地址同时登记的用户线总数上限（含空闲，防恶意挂空连接占资源）。 */
  unsigned maxIdlePerAddress{50};
  /** 站点（HTTP）的端口，监听地址同线路；0 表示不开站点。 */
  std::uint16_t sitePort{8080};
  /** 学习机上的网页浏览能不能取本机与内网地址（默认不能）。 */
  bool browsePrivateAddresses{false};
  std::vector<ServiceConfig> services{{"68571133", 4}};

  friend bool operator==(const Config&, const Config&) = default;
};

/** 检查配置；不合格时 problem 写入说明。 */
[[nodiscard]] bool validateConfig(const Config& config, std::string& problem);

/** 从 JSON 文字读出配置；格式不对或值不合格时没有值，error 写入说明。 */
[[nodiscard]] std::optional<Config> parseConfig(const std::string& text, std::string& error);

/** 配置的 JSON 文字。 */
[[nodiscard]] std::string configToJson(const Config& config);

/** 读配置文件：文件不存在时给默认配置（exists 为假）；读不出或不合格时没有值。 */
[[nodiscard]] std::optional<Config> loadConfig(const std::filesystem::path& file, bool& exists, std::string& error);

/** 保存配置文件（先写临时文件再改名）。 */
[[nodiscard]] bool saveConfig(const std::filesystem::path& file, const Config& config, std::string& error);

}  // namespace ember::exchange
