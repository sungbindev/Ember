// 生成中文 dBASE 的 CDBASEG 用的汉字字库盘（放进软驱 B，CP/M 的 B: 盘）：
//   node gen-hanzi-font-disk.mjs <U33 文件> <U34 文件> <输出 .dsk>
// 字库数据与汉卡相同（见 hanzi-glyphs.mjs），这里只负责摆到盘上。
// 读字模时 CDBASEG 经 CP/M 的 BIOS 读盘：磁道 = 汉字码第 1 字节的低 7 位，
// 记录（128 字节，每道 32 个）= 第 2 字节的低 5 位，
// 记录里第几个 32 字节的字模 = 第 2 字节的位 5 到 6，所以槽号 = 磁道 × 128 + 记录 × 4 + 序，
// 与汉卡里槽号乘 32 就是字模偏移的排列相同。
// CP/M 的逻辑扇区在磁道上隔两个排放：第 n 个 256 字节逻辑扇区在物理扇区 (3 × n) 除以 16 的余数，
// 每个扇区放两条记录；镜像是 DOS 顺序的 .dsk，物理扇区 p 是文件里第 DOS_ORDER_INVERSE[p] 个扇区。
// 盘是 40 道、160 KB：前 32 道放字库，其余是 0；盘上没有 CP/M 目录，不是文件盘。
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { buildLibrary, GLYPH_BYTES, readChips, SLOT_COUNT } from './hanzi-glyphs.mjs';

export const TRACKS = 40;
export const SECTORS_PER_TRACK = 16;
export const SECTOR_SIZE = 256;
const RECORD_SIZE = 128;
const RECORDS_PER_TRACK = 32;
const GLYPHS_PER_RECORD = RECORD_SIZE / GLYPH_BYTES;
/** DOS 顺序的逆表：物理扇区号到文件里的扇区序号。 */
const DOS_ORDER_INVERSE = [0, 7, 14, 6, 13, 5, 12, 4, 11, 3, 10, 2, 9, 1, 8, 15];

/** 槽号对应的字模记录在 .dsk 文件里的偏移。 */
export function slotOffset(slot) {
  const track = Math.floor(slot / (RECORDS_PER_TRACK * GLYPHS_PER_RECORD));
  const record = Math.floor(slot / GLYPHS_PER_RECORD) % RECORDS_PER_TRACK;
  const physical = (Math.floor(record / 2) * 3) % SECTORS_PER_TRACK;
  const sector = DOS_ORDER_INVERSE[physical];
  return (track * SECTORS_PER_TRACK + sector) * SECTOR_SIZE + (record % 2) * RECORD_SIZE + (slot % GLYPHS_PER_RECORD) * GLYPH_BYTES;
}

/** 把按槽号排列的字库摆成 40 道的 .dsk 镜像。 */
export function buildFontDisk(library) {
  const image = new Uint8Array(TRACKS * SECTORS_PER_TRACK * SECTOR_SIZE);
  for (let slot = 0; slot < SLOT_COUNT; slot += 1) {
    image.set(library.subarray(slot * GLYPH_BYTES, (slot + 1) * GLYPH_BYTES), slotOffset(slot));
  }
  return image;
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const [u33Path, u34Path, outPath] = process.argv.slice(2);
  if (!u33Path || !u34Path || !outPath) {
    console.error('用法：node gen-hanzi-font-disk.mjs <U33 文件> <U34 文件> <输出 .dsk>');
    process.exit(1);
  }
  const { u33, u34 } = readChips(u33Path, u34Path);
  fs.mkdirSync(path.dirname(path.resolve(outPath)), { recursive: true });
  fs.writeFileSync(outPath, buildFontDisk(buildLibrary(u33, u34)));
  console.log(`已生成 ${outPath}（${TRACKS} 道，字库 ${SLOT_COUNT} 个槽）`);
}
