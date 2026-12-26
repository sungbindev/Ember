/*
 * ------------------------------------------------------------------------
 * 名称：modem-module.cpp
 * 说明：电话线模块登记项的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "logic/modem/modem-module.hpp"

namespace ember::win32::logic {

contracts::ShellModule createModemModule(PhoneLineController& controller) {
  contracts::ShellModule module;
  module.name = "modem";
  module.attach = [&controller](contracts::ShellApi& shell) { return controller.attach(shell); };
  return module;
}

}  // namespace ember::win32::logic
