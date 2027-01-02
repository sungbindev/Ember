/*
 * ------------------------------------------------------------------------
 * 名称：gen-apple2e-charset.mjs
 * 说明：从苹果 IIe 的两份视频 ROM 生成两个机型的字符发生器数据源文件：node gen-apple2e-charset.mjs
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-08
 * 备注：输入是 reference/study_roms/apple2 里的 Apple2e_Video.rom（未增强）与 Apple2e_Enhanced_Video.rom（增强），
 *       只用每个 ROM 的前 2048 字节（256 个字模，每个 8 行，ROM 里的点阵是反的）；
 *       输出每个机型 2 套字符集 × 256 个字符码 × 8 行，每行低 7 位是亮点（位 0 在最左），
 *       集 0 是主字符集：字符码小于 $80 取低 6 位对应的字模（$00-$3F 反相、$40-$7F 闪烁，两段用同一批反相字模），
 *       $80 以上取字符码对应的字模；集 1 是备用字符集：字符码直接对应字模；
 *       写入 core/src/bootstrap/machines/apple2e/apple2e-charset.cpp。
 * ------------------------------------------------------------------------
 */
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const GLYPH_HEIGHT = 8;
const CODE_COUNT = 256;
const ROM_USED_SIZE = CODE_COUNT * GLYPH_HEIGHT;

const here = path.dirname(fileURLToPath(import.meta.url));
const romDir = path.resolve(here, '../../../reference/study_roms/apple2');

const readRom = (name) => {
  const rom = fs.readFileSync(path.join(romDir, name));
  if (rom.length !== 4096) throw new Error(`${name} 的大小不对：${rom.length}`);
  return rom;
};

// 一个机型的字符发生器：下标是（集号 × 256 + 字符码）× 8 + 行。
const buildCharset = (rom) => {
  const out = [];
  for (let set = 0; set < 2; set += 1) {
    for (let code = 0; code < CODE_COUNT; code += 1) {
      const index = set === 1 || code >= 0x80 ? code : code & 0x3f;
      for (let row = 0; row < GLYPH_HEIGHT; row += 1) {
        out.push(~rom[index * GLYPH_HEIGHT + row] & 0x7f);
      }
    }
  }
  if (out.length !== 2 * ROM_USED_SIZE) throw new Error('字符发生器的大小不对');
  return out;
};

const format = (bytes) => {
  const lines = [];
  for (let offset = 0; offset < bytes.length; offset += 16) {
    const row = bytes.slice(offset, offset + 16).map((byte) => `0x${byte.toString(16).padStart(2, '0')}`);
    lines.push(`    ${row.join(', ')},`);
  }
  return lines.join('\n');
};

const original = buildCharset(readRom('Apple2e_Video.rom'));
const enhanced = buildCharset(readRom('Apple2e_Enhanced_Video.rom'));

const source = `/*
 * ------------------------------------------------------------------------
 * 名称：apple2e-charset.cpp
 * 说明：苹果 IIe 两个机型的字符发生器数据：每个机型主、备用两套字符集，每套 256 个字符码。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-08
 * 备注：由 tools/dev/gen-apple2e-charset.mjs 生成，不手改，布局见 apple2e-charset.hpp。
 * ------------------------------------------------------------------------
 */

#include "bootstrap/machines/apple2e/apple2e-charset.hpp"

namespace ember::bootstrap::apple2e_charset {

const std::array<std::uint8_t, CHARSET_SIZE> ORIGINAL_CHARSET = {
${format(original)}
};

const std::array<std::uint8_t, CHARSET_SIZE> ENHANCED_CHARSET = {
${format(enhanced)}
};

}  // namespace ember::bootstrap::apple2e_charset
`;

const target = path.resolve(here, '../../core/src/bootstrap/machines/apple2e/apple2e-charset.cpp');
fs.mkdirSync(path.dirname(target), { recursive: true });
fs.writeFileSync(target, source, 'utf8');
console.log(`已写入 ${target}`);
