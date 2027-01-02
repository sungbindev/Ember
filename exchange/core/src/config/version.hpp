/*
 * ------------------------------------------------------------------------
 * 名称：version.hpp
 * 说明：电话局程序的版本号与构建时间：启动时显示、写进日志，help 的第一行也带版本。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-15
 * 备注：版本号在这里改（Windows 窗口程序的版本资源 exchange.rc 同步改）；
 *       构建时间由 CMake 配置时给出（EXCHANGE_BUILD_DATE、EXCHANGE_BUILD_CLOCK 两个编译定义，取配置工程的时刻），
 *       没有定义时（如手工编译）写“未知”。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <string>

namespace ember::exchange {

/** 电话局程序的版本号。 */
inline constexpr const char* kExchangeVersion = "0.1.0";

/** 版本一行：如“Ember 仿真电话局 0.1.0（构建于 2026-12-15 08:33:46）”。 */
[[nodiscard]] inline std::string exchangeVersionLine() {
#if defined(EXCHANGE_BUILD_DATE) && defined(EXCHANGE_BUILD_CLOCK)
  return std::string("Ember 仿真电话局 ") + kExchangeVersion + "（构建于 " + EXCHANGE_BUILD_DATE + " " + EXCHANGE_BUILD_CLOCK + "）";
#else
  return std::string("Ember 仿真电话局 ") + kExchangeVersion + "（构建时间未知）";
#endif
}

}  // namespace ember::exchange