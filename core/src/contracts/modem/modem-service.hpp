/*
 * ------------------------------------------------------------------------
 * 名称：modem-service.hpp
 * 说明：modem 模块的契约：电话线设置的读取与替换、调制解调器与电话线的状态，以及电话线的存取与连接两个抽象。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：数据类型由 schema/modem.schema.json 生成到 generated/；请求层只经本接口使用 modem 模块；可在任意线程调用。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "contracts/modem/generated/modem.hpp"

namespace ember::contracts::modem {

/** 电话线设置不合格：号码不是 1 到 16 位数字，或地址为空。 */
inline constexpr std::string_view ERROR_INVALID_LINE = "modem.invalidLine";
/** 电话线设置写不进文件（设置仍在本次运行里生效）。 */
inline constexpr std::string_view ERROR_SAVE_FAILED = "modem.saveFailed";

/** 默认的电话局地址：从来没有保存过设置时按它连接。 */
inline constexpr std::string_view DEFAULT_LINE_HOST = "112.126.58.130";
/** 默认的电话局端口。 */
inline constexpr int DEFAULT_LINE_PORT = 6860;

/** 默认的电话线设置。 */
[[nodiscard]] inline LineSetting defaultLine() {
  LineSetting line;
  line.host = std::string(DEFAULT_LINE_HOST);
  line.port = DEFAULT_LINE_PORT;
  return line;
}

/** 电话线设置的存取。 */
class LineStore {
 public:
  virtual ~LineStore() = default;

  /** 读出保存的设置；没有保存过、读不到或内容不合格时返回空。 */
  [[nodiscard]] virtual std::optional<LineSetting> load() = 0;

  /** 是否保存过设置（设置文件存在）；没有保存过时核心按默认设置连接。 */
  [[nodiscard]] virtual bool exists() const = 0;

  /**
   * 保存设置；空表示不接电话线。
   * @param failure 写不进去时写入原因。
   */
  virtual bool save(const std::optional<LineSetting>& line, std::string& failure) = 0;
};

/** 到电话局的连接：按设置连接，状态变化时通知。 */
class LineConnection {
 public:
  virtual ~LineConnection() = default;

  /** 按设置开始连接；已在连接时先停掉旧的。 */
  virtual void start(const LineSetting& line) = 0;
  /** 停止连接。 */
  virtual void stop() = 0;
  [[nodiscard]] virtual LineStatus status() const = 0;
  /** 设置状态变化时调用的函数（可能在后台线程上调用）。 */
  virtual void setStatusHandler(std::function<void()> handler) = 0;
};

/** 调制解调器服务。 */
class ModemService {
 public:
  virtual ~ModemService() = default;

  /** 电话线的设置与连接状态。 */
  [[nodiscard]] virtual ModemGetLineResult getLine() = 0;

  /**
   * 整体替换电话线的设置：校验、保存、按新设置连接，变化时发 modem.lineChanged。
   * @throws shared::CoreError modem.invalidLine；保存失败时 modem.saveFailed（设置仍然生效）。
   */
  virtual ModemSetLineResult setLine(const ModemSetLineParams& params) = 0;

  /** 调制解调器的状态与电话线的连接状态。 */
  [[nodiscard]] virtual ModemStatusResult status() = 0;
};

}  // namespace ember::contracts::modem
