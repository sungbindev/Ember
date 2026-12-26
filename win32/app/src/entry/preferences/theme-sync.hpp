/*
 * ------------------------------------------------------------------------
 * 名称：theme-sync.hpp
 * 说明：主题与界面大小同步：核心就绪后读取首选项里的主题与界面大小，之后每次变化都交给应用，界面随之变化。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-19
 * 备注：主题设置项是 appearance.theme，取值 system（跟随系统）、dark、light；界面大小设置项是 appearance.zoom，取值 system（系数 1）、large（系数 1.25）、larger（系数 1.5），取值不认识时不改动；
 *       主窗口启动时按首选项文件里的外观立即显示，不等本同步；本同步在核心就绪后核对一次并跟随后续改动；
 *       onFirst 在第一次读到并应用（或读取失败）时调用一次，可以为空；核心重启后重新读取。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <functional>
#include <string>

#include "contracts/core-gateway/core-gateway.hpp"

namespace ember::win32::entry {

/** 主题来源。 */
enum class ThemeSource { System, Dark, Light };

/** 主题同步。 */
class ThemeSync {
 public:
  /**
   * @param core 核心网关。
   * @param apply 应用主题来源。
   * @param onError 读取首选项失败时调用，不影响运行；可以为空。
   * @param onFirst 第一次读到并应用主题（或读取失败）时调用一次；可以为空。
   * @param applyZoom 应用界面的缩放系数（1、1.25 或 1.5）；可以为空。
   */
  ThemeSync(contracts::CoreGateway& core, std::function<void(ThemeSource)> apply, std::function<void(const std::string&)> onError, std::function<void()> onFirst, std::function<void(double)> applyZoom = nullptr);
  ~ThemeSync();
  ThemeSync(const ThemeSync&) = delete;
  ThemeSync& operator=(const ThemeSync&) = delete;

 private:
  void refresh();
  void settle();

  contracts::CoreGateway& core_;
  std::function<void(ThemeSource)> apply_;
  std::function<void(const std::string&)> onError_;
  std::function<void()> onFirst_;
  std::function<void(double)> applyZoom_;
  std::function<void()> stopEvents_;
  std::function<void()> stopStatus_;
  /** 回调里确认同步对象还在。 */
  std::shared_ptr<bool> alive_;
  bool settled_{false};
};

}  // namespace ember::win32::entry
