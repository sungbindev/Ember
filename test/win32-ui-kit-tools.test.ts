/*
 * ------------------------------------------------------------------------
 * 名称：win32-ui-kit-tools.test.ts
 * 说明：Win32 控件库的 Node 工具测试：图标与字体生成结果和已提交文件一致、WOFF2 解码。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-19
 * 备注：WOFF2 解码既测正常字体，也测坏数据必须抛出异常（不跳过、不猜测）。
 * ------------------------------------------------------------------------
 */

// @vitest-environment node

import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { describe, expect, it } from 'vitest';
import { DATA_FILE, generate as generateIcons, ID_FILE, RULES_FILE } from '../../win32-ui-kit/tools/gen-icons.mjs';
import { FONT_DATA_FILE, generate as generateFonts } from '../../win32-ui-kit/tools/gen-fonts.mjs';
import { decodeWoff2 } from '../../win32-ui-kit/tools/lib/woff2.mjs';

describe('生成结果与已提交文件', () => {
  it('图标编号与路径数据与生成结果一致', () => {
    const { id, data, rules, count } = generateIcons();
    expect(readFileSync(ID_FILE, 'utf8')).toBe(id);
    expect(readFileSync(DATA_FILE, 'utf8')).toBe(data);
    expect(readFileSync(RULES_FILE, 'utf8')).toBe(rules);
    expect(count).toBeGreaterThan(0);
  });

  it('按文字匹配图标的规则按书写顺序生成，且带位置标记', () => {
    const { rules } = generateIcons();
    expect(rules).toContain('{"^保存", IconId::DeviceFloppy, false},');
    expect(rules).toContain('{"^下一步", IconId::ArrowRight, true},');
    expect(rules.indexOf('"^取消生成"')).toBeLessThan(rules.indexOf('"^(取消|关闭)"'));
  });
});

/** 读出 TrueType 字体的表目录。 */
function tablesOf(font: Buffer): Map<string, { offset: number; length: number }> {
  const tables = new Map<string, { offset: number; length: number }>();
  for (let index = 0; index < font.readUInt16BE(4); index += 1) {
    const at = 12 + index * 16;
    tables.set(font.toString('latin1', at, at + 4), { offset: font.readUInt32BE(at + 8), length: font.readUInt32BE(at + 12) });
  }
  return tables;
}

describe('WOFF2 字体解码与嵌入字体', () => {
  it('嵌入字体数据与生成结果一致', () => {
    expect(readFileSync(FONT_DATA_FILE, 'utf8')).toBe(generateFonts());
  });

  it('解码 Quicksand：表齐全，字形数、度量表与 loca 互相吻合', () => {
    const source = readFileSync(join(__dirname, '..', '..', 'win32-ui-kit', 'third_party', 'quicksand', 'quicksand-latin-700.woff2'));
    const font = decodeWoff2(source);
    const tables = tablesOf(font);
    for (const tag of ['cmap', 'glyf', 'head', 'hhea', 'hmtx', 'loca', 'maxp']) expect(tables.has(tag)).toBe(true);
    const glyphs = font.readUInt16BE((tables.get('maxp')?.offset ?? 0) + 4);
    const metrics = font.readUInt16BE((tables.get('hhea')?.offset ?? 0) + 34);
    expect(glyphs).toBeGreaterThan(100);
    expect(tables.get('hmtx')?.length).toBe(metrics * 4 + (glyphs - metrics) * 2);
    expect(font.readUInt32BE((tables.get('loca')?.offset ?? 0) + glyphs * 4)).toBe(tables.get('glyf')?.length);
    expect(font.readInt16BE((tables.get('head')?.offset ?? 0) + 50)).toBe(1);
  });

  it('不是 WOFF2 或数据被截断时抛出异常', () => {
    expect(() => decodeWoff2(new Uint8Array(64))).toThrow('不是 WOFF2');
    const source = readFileSync(join(__dirname, '..', '..', 'win32-ui-kit', 'third_party', 'quicksand', 'quicksand-latin-500.woff2'));
    expect(() => decodeWoff2(source.subarray(0, 100))).toThrow();
  });
});
