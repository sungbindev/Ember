/*
 * ------------------------------------------------------------------------
 * 名称：battery-files.hpp
 * 说明：mapper 契约：卡带存档文件的读写。带电池的 RAM（含电路的电池数据）拼成一份 .sav，
 *       闪存 ROM 相对原文的差异存成一份 .ips；由运行服务在装入卡带时读入、
 *       在改动后与换卡带、取出、断电、停止时写回。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-31
 * 备注：标识由卡带文件名与内容校验值组成；读写失败抛出 shared::CoreError，
 *       由运行服务写入系统错误日志，不影响模拟。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace ember::contracts::mappers {

/** 卡带存档文件。 */
class BatteryFiles {
 public:
  virtual ~BatteryFiles() = default;

  /** 这份卡带的存档文件路径；extension 是 sav 或 ips。 */
  [[nodiscard]] virtual std::string pathFor(const std::string& identity, const std::string& extension) const = 0;

  /** 原子写入（先写临时文件再改名）。 */
  virtual void write(const std::string& path, std::span<const std::uint8_t> bytes) = 0;

  /** 读取；文件不存在时返回空，超过 maxBytes 或读不了时抛出。 */
  [[nodiscard]] virtual std::optional<std::vector<std::uint8_t>> read(const std::string& path, std::size_t maxBytes) = 0;

  /** 删除文件（闪存恢复原样后清掉旧的差异文件）；文件不存在时什么也不做，删不了时抛出。 */
  virtual void remove(const std::string& path) = 0;
};

}  // namespace ember::contracts::mappers