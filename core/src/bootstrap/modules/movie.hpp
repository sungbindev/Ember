/*
 * ------------------------------------------------------------------------
 * 名称：movie.hpp
 * 说明：输入录像模块的登记函数声明。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-23
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#pragma once

#include "bootstrap/module-registry.hpp"

namespace ember::bootstrap {

/** 登记输入录像模块；须排在 runtime 与 output 之后、inspector 之前。 */
void registerMovie(ModuleRegistry& registry);

}  // namespace ember::bootstrap
