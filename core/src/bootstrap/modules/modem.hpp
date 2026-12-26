/*
 * ------------------------------------------------------------------------
 * 名称：modem.hpp
 * 说明：调制解调器模块的登记函数声明。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：无
 * ------------------------------------------------------------------------
 */

#pragma once

#include "bootstrap/module-registry.hpp"

namespace ember::bootstrap {

/** 登记调制解调器模块：创建电话线与它的设置存取，把线路绑定到主机型号目录的转接对象，登记 modem.* 请求；须排在 runtime 之后。 */
void registerModem(ModuleRegistry& registry);

}  // namespace ember::bootstrap
