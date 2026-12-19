/*
 * ------------------------------------------------------------------------
 * 名称：gen-hanzi-font-disk.test.ts
 * 说明：汉字字库盘生成脚本的测试：字模按槽号换成列优先的记录并跳过留空的第 0 列，字库在 .dsk 里的位置与 CP/M 的 BIOS 按汉字码读盘的位置一致，镜像大小与没用到的道为 0。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-06
 * 备注：用合成的字库芯片与字库数据，不依赖仓库里的芯片文件；读盘位置按 CDBASEG 的取字方式独立算一遍。
 * ------------------------------------------------------------------------
 */

import { describe, expect, it } from 'vitest';
import { buildFontDisk, SECTOR_SIZE, SECTORS_PER_TRACK, TRACKS } from '../tools/dev/gen-hanzi-font-disk.mjs';
import { buildLibrary, CHIP_SIZE, GLYPH_BYTES, SLOT_COUNT } from '../tools/dev/hanzi-glyphs.mjs';

/** DOS 3.3 顺序：逻辑扇区号到物理扇区号；.dsk 文件里按这个顺序排扇区。 */
const DOS_ORDER = [0, 13, 11, 9, 7, 5, 3, 1, 14, 12, 10, 8, 6, 4, 2, 15];

/** 按 CDBASEG 取字的方式，从镜像里读汉字码 (e, d) 的 32 字节字模：磁道、记录、记录里第几个字模，再经 CP/M 的扇区交错找到物理扇区。 */
function readGlyph(image: Uint8Array, e: number, d: number): Uint8Array {
  const track = e & 0x7f;
  const record = d & 0x1f;
  const index = (d >> 5) & 3;
  const physical = ((record >> 1) * 3) % 16;
  const fileSector = DOS_ORDER.indexOf(physical);
  const offset = (track * SECTORS_PER_TRACK + fileSector) * SECTOR_SIZE + (record % 2) * 128 + index * GLYPH_BYTES;
  return image.subarray(offset, offset + GLYPH_BYTES);
}

describe('字库记录', () => {
  it('字模第 c 列放在记录第 c + 1 列，记录第 0 列留空', () => {
    const u33 = new Uint8Array(CHIP_SIZE);
    const u34 = new Uint8Array(CHIP_SIZE);
    // 16 区 1 位的字模序号是 256 + 94 × 9；左半第 0 行的最高位是第 0 列，右半第 8 行的次高位是第 14 列
    const index = 256 + 94 * 9;
    u33[index * 16] = 0x80;
    u34[index * 16 + 8] = 0x02;
    const library = buildLibrary(u33, u34);
    expect(library.length).toBe(SLOT_COUNT * GLYPH_BYTES);
    expect(Array.from(library.subarray(0, 2))).toEqual([0, 0]);
    expect(library[2]).toBe(0x01);
    expect(library[31]).toBe(0x01);
    expect(library.subarray(0, 32).reduce((sum, value) => sum + value, 0)).toBe(2);
    // 一区的第 95 个槽起没有字
    expect(library.subarray(94 * GLYPH_BYTES, 100 * GLYPH_BYTES).every((value) => value === 0)).toBe(true);
  });
});

describe('字库盘', () => {
  const library = new Uint8Array(SLOT_COUNT * GLYPH_BYTES);
  for (let slot = 0; slot < SLOT_COUNT; slot += 1) {
    for (let byte = 0; byte < GLYPH_BYTES; byte += 1) library[slot * GLYPH_BYTES + byte] = (slot * 7 + byte * 13 + 1) & 0xff;
  }
  const image = buildFontDisk(library);

  it('是 40 道、160 KB 的镜像，字库之后没有用到的部分是 0', () => {
    expect(image.length).toBe(TRACKS * SECTORS_PER_TRACK * SECTOR_SIZE);
    expect(image.length).toBe(163840);
    // 4000 个槽占前 31 道多一点，最后一个槽之后到镜像末尾都是 0
    const lastTrackStart = 31 * SECTORS_PER_TRACK * SECTOR_SIZE;
    const written = image.subarray(lastTrackStart, lastTrackStart + SECTORS_PER_TRACK * SECTOR_SIZE).reduce((count, value) => count + (value !== 0 ? 1 : 0), 0);
    expect(written).toBeGreaterThan(0);
    expect(image.subarray(32 * SECTORS_PER_TRACK * SECTOR_SIZE).every((value) => value === 0)).toBe(true);
  });

  it('汉字码 $80 $E4 的字模是槽 19，按 CDBASEG 的方式读到的就是它', () => {
    expect(Array.from(readGlyph(image, 0x80, 0xe4))).toEqual(Array.from(library.subarray(19 * GLYPH_BYTES, 20 * GLYPH_BYTES)));
  });

  it('逐个汉字码读回的字模都与字库里的槽一致', () => {
    // 槽号 = (E & $1F) × 128 + (D & $1F) × 4 + ((D >> 5) & 3)
    for (let e = 0x80; e <= 0x9f; e += 1) {
      for (let d = 0; d < 0x80; d += 1) {
        const slot = (e & 0x1f) * 128 + (d & 0x1f) * 4 + ((d >> 5) & 3);
        if (slot >= SLOT_COUNT) continue;
        const expected = library.subarray(slot * GLYPH_BYTES, (slot + 1) * GLYPH_BYTES);
        expect(Array.from(readGlyph(image, e, d))).toEqual(Array.from(expected));
      }
    }
  });
});
