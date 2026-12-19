// 生成中华学习机汉卡（128K）的字库数据：
//   node gen-hanzi-library.mjs <U33 文件> <U34 文件> <输出目录>
// 字库的排列规律与字模记录的格式见 hanzi-glyphs.mjs。
import fs from 'node:fs';
import path from 'node:path';
import { buildLibrary, GLYPH_BYTES, readChips, SLOT_COUNT } from './hanzi-glyphs.mjs';

const [u33Path, u34Path, outDir] = process.argv.slice(2);
if (!u33Path || !u34Path || !outDir) {
  console.error('用法：node gen-hanzi-library.mjs <U33 文件> <U34 文件> <输出目录>');
  process.exit(1);
}

const { u33, u34 } = readChips(u33Path, u34Path);
const library = buildLibrary(u33, u34);

const header = `/*
 * ------------------------------------------------------------------------
 * 名称：hanzi-library.hpp
 * 说明：中华学习机汉卡（槽 4 的 128K 内存卡，上电预装）的字库：GB2312 一级汉字的字模。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-03
 * 备注：数据在 hanzi-library.cpp，由 tools/dev/gen-hanzi-library.mjs 从 U33、U34
 *       字库芯片生成，不手改。
 *       16 到 55 区共 3755 个字按区位顺序存放，每区占 100 个槽：
 *       槽号 = (区号 - 16) × 100 + (位号 - 1)，每个槽 32 字节，下标 = 槽号 × 32 + 字节号；
 *       记录是列优先点阵，细节见生成脚本。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace ember::bootstrap::hanzi_library {

/** 每个字模占的字节数。 */
inline constexpr std::size_t GLYPH_BYTES = ${GLYPH_BYTES};
/** 字库占的槽数：从 16 区起 40 个区，每区 100 个槽。 */
inline constexpr std::size_t SLOT_COUNT = ${SLOT_COUNT};

extern const std::array<std::uint8_t, SLOT_COUNT * GLYPH_BYTES> LIBRARY;

}  // namespace ember::bootstrap::hanzi_library
`;

const lines = [];
for (let offset = 0; offset < library.length; offset += GLYPH_BYTES) {
  lines.push('    ' + Array.from(library.subarray(offset, offset + GLYPH_BYTES), (value) => `0x${value.toString(16).padStart(2, '0')}`).join(', ') + ',');
}
const source = `/*
 * ------------------------------------------------------------------------
 * 名称：hanzi-library.cpp
 * 说明：中华学习机汉卡的字库数据（GB2312 一级汉字的字模，共 ${SLOT_COUNT} 个槽）。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-03
 * 备注：由 tools/dev/gen-hanzi-library.mjs 生成，不手改。
 * ------------------------------------------------------------------------
 */

#include "hanzi-library.hpp"

namespace ember::bootstrap::hanzi_library {

const std::array<std::uint8_t, SLOT_COUNT * GLYPH_BYTES> LIBRARY{{
${lines.join('\n')}
}};

}  // namespace ember::bootstrap::hanzi_library
`;

fs.mkdirSync(outDir, { recursive: true });
fs.writeFileSync(path.join(outDir, 'hanzi-library.hpp'), header);
fs.writeFileSync(path.join(outDir, 'hanzi-library.cpp'), source);
console.log(`已生成 ${SLOT_COUNT} 个槽`);
