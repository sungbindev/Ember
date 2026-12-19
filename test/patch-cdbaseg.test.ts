/*
 * ------------------------------------------------------------------------
 * 名称：patch-cdbaseg.test.ts
 * 说明：CDBASEG.COM 修正脚本的测试：只改指定位置的两个字节、改前内容不对时拒绝、盘里没有这个程序时报错。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-06
 * 备注：用合成的 CP/M 盘（一个 CDBASEG.COM 的第 0 个范围），不依赖仓库里的盘片。
 * ------------------------------------------------------------------------
 */

import { describe, expect, it } from 'vitest';
import { patchCdbaseg } from '../tools/dev/patch-cdbaseg.mjs';

const SECTOR_SIZE = 256;
const TRACK_SIZE = 16 * SECTOR_SIZE;
/** DOS 3.3 顺序：逻辑扇区号到物理扇区号。 */
const DOS_ORDER = [0, 13, 11, 9, 7, 5, 3, 1, 14, 12, 10, 8, 6, 4, 2, 15];

/** CP/M 第 track 道第 record 条记录在镜像里的偏移（独立算一遍：逻辑扇区隔两个排放，.dsk 按 DOS 顺序）。 */
function recordOffset(track: number, record: number): number {
  const physical = ((record >> 1) * 3) % 16;
  return track * TRACK_SIZE + DOS_ORDER.indexOf(physical) * SECTOR_SIZE + (record % 2) * 128;
}

/** 40 道的空盘：目录全是空项，可选放一个 CDBASEG.COM，它的第 2 个数据块里放着要改的三个字节。 */
function makeDisk(options: { withProgram: boolean; original?: number[] }): Uint8Array {
  const image = new Uint8Array(40 * TRACK_SIZE);
  for (let record = 0; record < 16; record += 1) image.fill(0xe5, recordOffset(3, record), recordOffset(3, record) + 128);
  if (!options.withProgram) return image;
  const entry = recordOffset(3, 0);
  image.fill(0, entry, entry + 32);
  image.set(Buffer.from('CDBASEG COM', 'latin1'), entry + 1);
  image[entry + 15] = 40;
  // 块 4、5 属于程序，其余块号为 0
  image[entry + 16] = 4;
  image[entry + 17] = 5;
  // 文件偏移 $4EF 在第 9 条记录（块表第 2 项即块 5 的第 2 条记录），记录内偏移 $6F
  const at = recordOffset(3 + (5 >> 2), (5 % 4) * 8 + 1) + 0x6f;
  image.set(options.original ?? [0x0a, 0x3f, 0x69], at);
  return image;
}

/** 要改的位置在合成盘里的偏移。 */
const PATCH_AT = recordOffset(3 + (5 >> 2), (5 % 4) * 8 + 1) + 0x6f;

describe('修正 CDBASEG.COM', () => {
  it('把 0A 3F 改成 3E 20，其余字节不动', () => {
    const original = makeDisk({ withProgram: true });
    const patched = patchCdbaseg(original);
    expect(Array.from(patched.subarray(PATCH_AT, PATCH_AT + 3))).toEqual([0x3e, 0x20, 0x69]);
    const changed = original.reduce((list: number[], value, index) => (value !== patched[index] ? [...list, index] : list), []);
    expect(changed).toEqual([PATCH_AT, PATCH_AT + 1]);
  });

  it('改前的内容不对时拒绝，不改盘', () => {
    const disk = makeDisk({ withProgram: true, original: [0x00, 0x00, 0x00] });
    expect(() => patchCdbaseg(disk)).toThrow('内容不对');
  });

  it('盘里没有 CDBASEG.COM 时报错', () => {
    expect(() => patchCdbaseg(makeDisk({ withProgram: false }))).toThrow('没有找到 CDBASEG.COM');
  });
});
