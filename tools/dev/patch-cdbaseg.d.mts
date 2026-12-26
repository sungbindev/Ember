/*
 * ------------------------------------------------------------------------
 * 名称：patch-cdbaseg.d.mts
 * 说明：patch-cdbaseg.mjs 的类型声明，供测试引用。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-13
 * ------------------------------------------------------------------------
 */

/** 修正镜像里的 CDBASEG.COM，返回新镜像；改动处的原内容不对时抛出错误。 */
export function patchCdbaseg(image: Uint8Array): Uint8Array;