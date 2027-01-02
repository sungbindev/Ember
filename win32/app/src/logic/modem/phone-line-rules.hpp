/*
 * ------------------------------------------------------------------------
 * 名称：phone-line-rules.hpp
 * 说明：电话线模块用到的纯规则：从核心回复读出电话线的设置与连接状态，把输入框里的文字写成 modem.setLine 的参数，得出设置页里的状态说明。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：规则见 docs/05-界面.md 第 4.5 节的“调制解调器”分组与 docs/14-调制解调器与联网.md 第 4 节：端口留空用默认端口 6860，地址与端口都留空表示不接电话线。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <optional>
#include <string>

#include <nlohmann/json.hpp>

#include "contracts/modem/phone-line-model.hpp"

namespace ember::win32::logic {

/** 电话局的默认端口：端口输入框留空时用它。 */
inline constexpr int kDefaultPhoneLinePort = 6860;

/** 电话线的设置与连接状态（modem.getLine、modem.setLine 的结果与 modem.lineChanged 的数据）。 */
struct PhoneLineState {
  /** 是否设置了电话线。 */
  bool configured{false};
  std::string host;
  int port{0};
  /** 核心给出了默认设置（只有 modem.getLine 的结果带）。 */
  bool hasDefault{false};
  std::string defaultHost;
  int defaultPort{0};
  /** 连接状态：stopped、connecting、registered、rejected、disconnected。 */
  std::string state;
  std::string reason;
  /** 电话局分配给本线的号码；只在 registered 时有。 */
  std::string number;
  bool operator==(const PhoneLineState&) const = default;
};

/** 读出电话线的状态；缺少连接状态或格式不对时没有值。 */
[[nodiscard]] std::optional<PhoneLineState> parsePhoneLine(const nlohmann::json& data);

/**
 * 把输入框里的文字写成 modem.setLine 的参数：地址与端口都为空是不接电话线（没有 line 项）；端口为空用默认端口。
 * @param problem 文字不合格时写入要提示的说明；合格时不动。
 * @returns 参数；文字不合格时没有值。
 */
[[nodiscard]] std::optional<nlohmann::json> phoneLineParams(const std::string& host, const std::string& port, std::string& problem);

/** 对话框此刻的内容；还没读到时各项为空。 */
[[nodiscard]] contracts::PhoneLineView buildPhoneLineView(const std::optional<PhoneLineState>& state);

}  // namespace ember::win32::logic
