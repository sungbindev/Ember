// 中华学习机字库芯片 U33、U34 的字模换成汉字程序用的字库记录：
// 字库是 GB2312 一级汉字（16 到 55 区，每区 94 个，共 3755 个）按区位顺序存放，
// 每区占 100 个槽：槽号 = (区号 - 16) × 100 + (位号 - 1)，每个槽 32 字节，
// 槽 4000 以后没有内容。依据：对 DBASEMSG.COM 里汉化提示的 153 个汉字码，
// 124 个与这条规律完全吻合，不吻合的是当初按语义猜错的字；
// 又把中文 dBASE 字库盘里的 3755 个槽逐个与按这条规律取的中华学习机字模比较，
// 到字模的平均距离只有随机字模的约六成。
// 汉字码是两个字节：E = 第 1 字节（$80-$9F），D = 第 2 字节，
// 槽号 = 组 × 512 + 段 × 128 + 行 × 4 + 序，组 = (E & $1F) >> 2，段 = (E & $1F) & 3，
// 行 = D & $1F，序 = (D >> 5) & 3。
// 字模取自 U33、U34 两块字库芯片（GB2312 点阵，布局与 gen-cec-font.mjs 相同）。
// 字模记录是列优先：每列 2 个字节，先上半 8 行、再下半 8 行，位 0 是最上一行；
// 画字例程跳过记录前 2 字节再取 30 字节，所以记录第 c + 1 列放字模第 c 列，
// 记录第 0 列留空。
import fs from 'node:fs';

export const CHIP_SIZE = 128 * 1024;
export const GLYPH_BYTES = 32;
export const FIRST_ZONE = 16;
export const LAST_ZONE = 55;
export const SLOTS_PER_ZONE = 100;
export const CHARS_PER_ZONE = 94;
export const SLOT_COUNT = (LAST_ZONE - FIRST_ZONE + 1) * SLOTS_PER_ZONE;
const ROW_COUNT = 16;

/** 读出两块字库芯片，大小不对时抛出错误。 */
export function readChips(u33Path, u34Path) {
  const chips = [['U33', fs.readFileSync(u33Path)], ['U34', fs.readFileSync(u34Path)]];
  for (const [name, chip] of chips) {
    if (chip.length !== CHIP_SIZE) throw new Error(`${name} 的大小应为 ${CHIP_SIZE} 字节，实际 ${chip.length}`);
  }
  return { u33: chips[0][1], u34: chips[1][1] };
}

const reverseBits = (value) => {
  let result = 0;
  for (let bit = 0; bit < 8; bit += 1) if ((value >> bit) & 1) result |= 0x80 >> bit;
  return result;
};

/** 按槽号排列的全部字模记录：SLOT_COUNT 个槽，每槽 GLYPH_BYTES 字节，没有字的槽是 0。 */
export function buildLibrary(u33, u34) {
  /** 取字模第 row 行的 16 个点（位 0 在最左，先左半后右半）。 */
  const glyphRow = (index, row) => reverseBits(u33[index * ROW_COUNT + row]) | (reverseBits(u34[index * ROW_COUNT + row]) << 8);
  const library = new Uint8Array(SLOT_COUNT * GLYPH_BYTES);
  for (let zone = FIRST_ZONE; zone <= LAST_ZONE; zone += 1) {
    for (let position = 1; position <= CHARS_PER_ZONE; position += 1) {
      // 字模序号：256 + 94 × 区序号 + 位 - 1，16 到 87 区的区序号是 9 到 80
      const index = 256 + CHARS_PER_ZONE * (zone - 7) + position - 1;
      const slot = (zone - FIRST_ZONE) * SLOTS_PER_ZONE + position - 1;
      const base = slot * GLYPH_BYTES;
      for (let column = 0; column < 15; column += 1) {
        let top = 0;
        let bottom = 0;
        for (let row = 0; row < 8; row += 1) {
          if ((glyphRow(index, row) >> column) & 1) top |= 1 << row;
          if ((glyphRow(index, row + 8) >> column) & 1) bottom |= 1 << row;
        }
        library[base + (column + 1) * 2] = top;
        library[base + (column + 1) * 2 + 1] = bottom;
      }
    }
  }
  return library;
}
