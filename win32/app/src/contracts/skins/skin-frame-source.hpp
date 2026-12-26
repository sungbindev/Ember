/*
 * ------------------------------------------------------------------------
 * 名称：skin-frame-source.hpp
 * 说明：皮肤对话框预览用的“正在运行的画面”：取主窗口里最近显示的一帧，
 *       让用户在预览里调整屏幕方框时看到真实的画面。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-13
 * 备注：像素格式同预览位图（SkinPreviewBitmap：0xAARRGGBB，行优先）；
 *       帧已按“显示全部 240 行”裁好上下的行；机器没有开机或没有画面时没有值；
 *       具体实现在 infra/display（画面宿主），由组装根注入。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <memory>

#include "contracts/skins/skin-manager-model.hpp"

namespace ember::win32::contracts {

/** 正在运行的画面的来源。 */
class SkinFrameSource {
 public:
  virtual ~SkinFrameSource() = default;

  /** 最近显示的一帧；没有画面时为空。同一帧重复取到的是同一个对象。 */
  [[nodiscard]] virtual std::shared_ptr<const SkinPreviewBitmap> latestFrame() = 0;
};

}  // namespace ember::win32::contracts
