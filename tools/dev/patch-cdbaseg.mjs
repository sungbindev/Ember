// 修正中文硬汉字 dBASE 盘里的 CDBASEG.COM：日期提示之后多出一个小图案的问题。
//   node patch-cdbaseg.mjs <原盘 .dsk> <输出 .dsk>
// 原因：CDBASEG.COM 里 $C92F 到 $C941 是夹带的 CP/M 目录残留（不是代码），
// 常驻的键盘输入分支 `JP $C8EA` 经 `JR NZ` 落到这里，把残留的 `0A 3F`（LD A,(BC)；CCF）当指令执行，
// 读出地址 0 处的 `C3`（JP 的操作码），随后进入 $C942 的输入例程，被当作字符回显一次，
// 这个字符码超出 5×7 字模表，画出的是表后面代码字节的图形。
// 修正：把这两个字节改成 `3E 20`（LD A,20H），回显的是空格，其余字节不动。
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const SECTOR_SIZE = 256;
const SECTORS_PER_TRACK = 16;
const TRACK_SIZE = SECTORS_PER_TRACK * SECTOR_SIZE;
const RECORD_SIZE = 128;
const RESERVED_TRACKS = 3;
const DIRECTORY_RECORDS = 16;
/** DOS 顺序的逆表：物理扇区号到 .dsk 文件里的扇区序号。 */
const DOS_ORDER_INVERSE = [0, 7, 14, 6, 13, 5, 12, 4, 11, 3, 10, 2, 9, 1, 8, 15];
const PROGRAM = 'CDBASEG COM';
/** 要改的两个字节在 CDBASEG.COM 里的偏移，及改前、改后的内容。 */
const PATCH_OFFSET = 0x4ef;
const BEFORE = [0x0a, 0x3f, 0x69];
const AFTER = [0x3e, 0x20];

/** CP/M 第 track 道第 record 条记录（128 字节）在镜像里的偏移：逻辑扇区隔两个排放。 */
function recordOffset(track, record) {
  const physical = ((record >> 1) * 3) % SECTORS_PER_TRACK;
  return track * TRACK_SIZE + DOS_ORDER_INVERSE[physical] * SECTOR_SIZE + (record % 2) * RECORD_SIZE;
}

/** 数据块（1024 字节，8 条记录）里第 index 条记录的偏移。 */
function blockRecordOffset(block, index) {
  return recordOffset(RESERVED_TRACKS + (block >> 2), (block % 4) * 8 + index);
}

/** 在目录里找程序的第 0 个范围，返回它的块号表。 */
function findFirstExtentBlocks(image) {
  for (let record = 0; record < DIRECTORY_RECORDS; record += 1) {
    const base = recordOffset(RESERVED_TRACKS, record);
    for (let entry = 0; entry < RECORD_SIZE; entry += 32) {
      const at = base + entry;
      if (image[at] !== 0) continue;
      const name = Buffer.from(image.subarray(at + 1, at + 12)).toString('latin1');
      if (name === PROGRAM && image[at + 12] === 0) return Array.from(image.subarray(at + 16, at + 32));
    }
  }
  throw new Error('盘里没有找到 CDBASEG.COM');
}

/** 修正镜像里的 CDBASEG.COM，返回新镜像；改动处的原内容不对时抛出错误。 */
export function patchCdbaseg(image) {
  const blocks = findFirstExtentBlocks(image);
  const record = PATCH_OFFSET >> 7;
  const block = blocks[record >> 3];
  if (!block) throw new Error('CDBASEG.COM 的长度不够，找不到要改的位置');
  const at = blockRecordOffset(block, record & 7) + (PATCH_OFFSET & (RECORD_SIZE - 1));
  const found = Array.from(image.subarray(at, at + BEFORE.length));
  if (found.join() !== BEFORE.join()) throw new Error(`要改的位置内容不对：应为 ${BEFORE.map((b) => b.toString(16)).join(' ')}，实际 ${found.map((b) => b.toString(16)).join(' ')}`);
  const patched = Uint8Array.from(image);
  patched.set(AFTER, at);
  return patched;
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const [inPath, outPath] = process.argv.slice(2);
  if (!inPath || !outPath) {
    console.error('用法：node patch-cdbaseg.mjs <原盘 .dsk> <输出 .dsk>');
    process.exit(1);
  }
  fs.writeFileSync(outPath, patchCdbaseg(fs.readFileSync(inPath)));
  console.log(`已生成 ${outPath}`);
}
