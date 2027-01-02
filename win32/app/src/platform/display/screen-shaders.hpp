/*
 * ------------------------------------------------------------------------
 * 名称：screen-shaders.hpp
 * 说明：运行画面着色器的字节码（由 screen.hlsl 编译，定义在 screen-shaders.generated.cpp）。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-20
 * 备注：重新生成的办法见 ember/tools/build/gen-screen-shaders.mjs。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstddef>

namespace ember::win32::platform {

extern const unsigned char kScreenVertexShader[];
extern const std::size_t kScreenVertexShaderSize;
extern const unsigned char kScreenPixelShader[];
extern const std::size_t kScreenPixelShaderSize;
extern const unsigned char kScreenGreenShader[];
extern const std::size_t kScreenGreenShaderSize;
extern const unsigned char kScreenGrayShader[];
extern const std::size_t kScreenGrayShaderSize;
extern const unsigned char kScreenGlassShader[];
extern const std::size_t kScreenGlassShaderSize;
extern const unsigned char kScreenScanlineShader[];
extern const std::size_t kScreenScanlineShaderSize;
extern const unsigned char kScreenSkinWarpShader[];
extern const std::size_t kScreenSkinWarpShaderSize;
extern const unsigned char kScreenBezelShader[];
extern const std::size_t kScreenBezelShaderSize;
extern const unsigned char kScreenDecorationShader[];
extern const std::size_t kScreenDecorationShaderSize;
extern const unsigned char kScreenSkinLedShader[];
extern const std::size_t kScreenSkinLedShaderSize;
extern const unsigned char kScreenCrtShader[];
extern const std::size_t kScreenCrtShaderSize;

}  // namespace ember::win32::platform
