/*
 * ------------------------------------------------------------------------
 * 名称：skin-source.hpp
 * 说明：当前电视皮肤的来源：
 *       运行模块经它取得正在使用的皮肤（配置加解码后的图片），并在皮肤变化时得到通知。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-13
 * 备注：由皮肤模块的控制器实现；皮肤的选择、导入与编辑都在皮肤模块里，运行模块只读取。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <functional>
#include <memory>

#include "shared/skin/skin-image.hpp"

namespace ember::win32::contracts {

/** 当前电视皮肤的来源。 */
class SkinSource {
 public:
  virtual ~SkinSource() = default;

  /** 正在使用的皮肤；没有使用皮肤（选了“无”，或所选皮肤读不出来）时为空。 */
  [[nodiscard]] virtual std::shared_ptr<const shared::SkinPackage> current() const = 0;

  /** 订阅皮肤的变化（换了皮肤、改了皮肤的配置）；返回取消订阅的函数。 */
  [[nodiscard]] virtual std::function<void()> subscribe(std::function<void()> handler) = 0;
};

}  // namespace ember::win32::contracts
