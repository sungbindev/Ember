/*
 * ------------------------------------------------------------------------
 * 名称：hanzi-glyphs.d.mts
 * 说明：hanzi-glyphs.mjs 的类型声明，供测试引用。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-13
 * ------------------------------------------------------------------------
 */

/** 一块字库芯片的字节数。 */
export const CHIP_SIZE: number;
/** 一个字模记录的字节数。 */
export const GLYPH_BYTES: number;
/** 字库覆盖的起始区号。 */
export const FIRST_ZONE: number;
/** 字库覆盖的末尾区号。 */
export const LAST_ZONE: number;
/** 每区的槽数。 */
export const SLOTS_PER_ZONE: number;
/** 每区的字符数。 */
export const CHARS_PER_ZONE: number;
/** 全部槽数。 */
export const SLOT_COUNT: number;

/** 读出两块字库芯片，大小不对时抛出错误。 */
export function readChips(u33Path: string, u34Path: string): { u33: Buffer; u34: Buffer };

/** 按槽号排列的全部字模记录：SLOT_COUNT 个槽，每槽 GLYPH_BYTES 字节，没有字的槽是 0。 */
export function buildLibrary(u33: Uint8Array, u34: Uint8Array): Uint8Array;