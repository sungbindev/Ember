/*
 * ------------------------------------------------------------------------
 * 名称：i18n-stub.cpp
 * 说明：测试用的翻译函数：核心里的电话线客户端只调用 tr，这里原样返回原文，不用链接整套语言包。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * ------------------------------------------------------------------------
 */

#include "shared/i18n/i18n.hpp"

namespace ember::i18n {

const char* tr(const char* source) { return source; }

}  // namespace ember::i18n
