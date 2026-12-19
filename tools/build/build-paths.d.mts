/*
 * ------------------------------------------------------------------------
 * 名称：build-paths.d.mts
 * 说明：build-paths.mjs 的类型声明，供脚本与 VitePress 配置引用。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-13
 * ------------------------------------------------------------------------
 */

/** 构建产物的根目录：<仓库根>/build/ember。 */
export const BUILD_ROOT: string;
/** C++ 测试的构建目录。 */
export const CORE_TEST_BUILD_DIRECTORY: string;
/** 电话局程序的发布构建目录与测试构建目录。 */
export const EXCHANGE_BUILD_DIRECTORY: string;
export const EXCHANGE_TEST_BUILD_DIRECTORY: string;
/** Win32 原生外壳的构建目录（与 win32/CMakePresets.json 的 binaryDir 一致）。 */
export const WIN32_BUILD_DIRECTORY: string;
/** 用 Win32 原生外壳的工具链构建核心测试的目录。 */
export const WIN32_TEST_BUILD_DIRECTORY: string;
/** 打好的预装插件包目录。 */
export const PLUGINS_BUILD_DIRECTORY: string;
/** 第三方开源代码许可全文的输出目录。 */
export const THIRD_PARTY_BUILD_DIRECTORY: string;
/** 帮助文档站点（help/ 由 VitePress 构建）的输出目录。 */
export const HELP_BUILD_DIRECTORY: string;
/**
 * 随程序分发的资源包（预装插件、帮助文档、许可全文）的输出目录，CMake 把它嵌进 ember-win32.exe。
 */
export const RESOURCES_BUILD_DIRECTORY: string;
/** 发布包（可执行文件与压缩包）的输出目录。 */
export const RELEASE_BUILD_DIRECTORY: string;