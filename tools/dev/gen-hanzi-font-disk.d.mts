/*
 * ------------------------------------------------------------------------
 * 名称：gen-hanzi-font-disk.d.mts
 * 说明：gen-hanzi-font-disk.mjs 的类型声明，供测试引用。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-13
 * ------------------------------------------------------------------------
 */

/** 镜像的道数。 */
export const TRACKS: number;
/** 每道的扇区数。 */
export const SECTORS_PER_TRACK: number;
/** 每扇区的字节数。 */
export const SECTOR_SIZE: number;

/** 槽号对应的字模记录在 .dsk 文件里的偏移。 */
export function slotOffset(slot: number): number;

/** 把按槽号排列的字库摆成 40 道的 .dsk 镜像。 */
export function buildFontDisk(library: Uint8Array): Uint8Array;