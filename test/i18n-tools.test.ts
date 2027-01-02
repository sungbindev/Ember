/*
 * ------------------------------------------------------------------------
 * 名称：i18n-tools.test.ts
 * 说明：多语言 Node 工具的测试：C++ 字面量扫描、语言包生成、检查规则。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-10
 * 备注：检查规则用临时目录里的小工程验证，不依赖真实的语言包与源码。
 * ------------------------------------------------------------------------
 */

// @vitest-environment node

import { mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { afterEach, describe, expect, it } from 'vitest';
import { analyze, tokenize } from '../tools/i18n/cpp-literals.mjs';
import { check } from '../tools/i18n/i18n-check.mjs';
import { generateCatalogs, PLURAL_SEPARATOR, readLocale } from '../tools/i18n/i18n-gen.mjs';

const directories: string[] = [];

afterEach(() => {
  for (const directory of directories.splice(0)) rmSync(directory, { recursive: true, force: true });
});

/** 建一个临时的 ember 目录：范围配置、源码与语言包。 */
function project(sources: Record<string, string>, locales: Record<string, unknown>): string {
  const root = mkdtempSync(join(tmpdir(), 'ember-i18n-'));
  directories.push(root);
  mkdirSync(join(root, 'tools', 'i18n'), { recursive: true });
  mkdirSync(join(root, 'locales'), { recursive: true });
  writeFileSync(join(root, 'tools', 'i18n', 'i18n-scope.json'), JSON.stringify({ include: ['src'], exclude: ['skipped/'] }));
  for (const [path, text] of Object.entries(sources)) {
    mkdirSync(join(root, 'src', ...path.split('/').slice(0, -1)), { recursive: true });
    writeFileSync(join(root, 'src', path), text);
  }
  for (const [tag, data] of Object.entries(locales)) writeFileSync(join(root, 'locales', `${tag}.json`), JSON.stringify(data));
  return root;
}

describe('C++ 字面量扫描', () => {
  it('跳过注释、字符常量与 #include，合并相邻的字面量', () => {
    const tokens = tokenize('#include "路径/含汉字.hpp"\n// "注释里的字"\n/* "块注释" */ char c = \'"\'; const char* s = "甲" "乙";');
    expect(tokens.filter((token) => token.kind === 'string').map((token) => token.value)).toEqual(['甲乙']);
  });

  it('识别原始字符串与转义', () => {
    const tokens = tokenize('auto a = R"x(含 "引号" 与 \\n)x"; auto b = "行\\n尾\\"";');
    expect(tokens.filter((token) => token.kind === 'string').map((token) => token.value)).toEqual(['含 "引号" 与 \\n', '行\n尾"']);
  });

  it('区分 tr 系列调用里的键与遗漏的汉字字面量', () => {
    const result = analyze('auto a = tr("已翻译"); auto b = trf("共 {n} 个", {{"n", 1}}); auto c = trn("{count} 项", 2); constexpr auto d = trNoop("常量"); auto e = "遗漏"; auto f = "English";');
    expect(result.translated.map((item) => [item.function, item.key])).toEqual([
      ['tr', '已翻译'],
      ['trf', '共 {n} 个'],
      ['trn', '{count} 项'],
      ['trNoop', '常量']
    ]);
    expect(result.untranslated.map((item) => item.value)).toEqual(['遗漏']);
  });

  it('同一行带 i18n-ignore 的字面量不算遗漏', () => {
    const result = analyze('static_assert(true, "给开发者");  // i18n-ignore：编译期提示\nauto a = "遗漏";');
    expect(result.untranslated.map((item) => item.value)).toEqual(['遗漏']);
  });
});

describe('语言包生成', () => {
  it('展开复数形式，条目按键的字节顺序排序，没有源文件的语言生成空语言包', () => {
    const root = project({}, { en: { 再见: 'Goodbye', 你好: 'Hello', 文件数: { one: '{count} file', other: '{count} files' } } });
    expect(generateCatalogs(root)).toBe(4);
    const english = readFileSync(join(root, 'core', 'src', 'shared', 'i18n', 'generated', 'catalog-en.cpp'), 'utf8');
    const positions = ['你好', '再见', `文件数${PLURAL_SEPARATOR}one`.replace(PLURAL_SEPARATOR, '\\037'), '文件数\\037other'].map((key) => english.indexOf(`{"${key}`));
    expect(positions.every((position) => position >= 0)).toBe(true);
    expect(positions.toSorted((a, b) => a - b)).toEqual(positions);
    expect(english).toContain('kCatalogEn = {kEntries, 4}');
    const japanese = readFileSync(join(root, 'core', 'src', 'shared', 'i18n', 'generated', 'catalog-ja.cpp'), 'utf8');
    expect(japanese).toContain('kCatalogJa = {kEntries, 0}');
  });

  it('值不是文字也不是复数形式时抛出异常', () => {
    const root = project({}, { en: { 你好: 5 } });
    expect(() => readLocale(root, 'en')).toThrow('既不是文字也不是复数形式');
  });
});

describe('语言包检查', () => {
  const allLanguages = ['zh-Hant', 'en', 'ja', 'ko', 'de', 'fr', 'ru'];

  it('译全且占位符一致时没有问题', () => {
    const root = project({ 'a.cpp': 'auto a = tr("你好"); auto b = trf("欢迎 {name}", {{"name", 1}});' }, Object.fromEntries(allLanguages.map((tag) => [tag, { 你好: 'x', '欢迎 {name}': 'y {name}' }])));
    expect(check(root).problems).toEqual([]);
  });

  it('报告缺译文、多余的键与占位符不一致', () => {
    const locales: Record<string, Record<string, string>> = Object.fromEntries(allLanguages.map((tag) => [tag, { 你好: 'x', '欢迎 {name}': 'y {name}' }]));
    locales.en = { 你好: 'x', '欢迎 {name}': 'y {other}', 多余: 'z' };
    delete locales['ja']?.['你好'];
    const root = project({ 'a.cpp': 'auto a = tr("你好"); auto b = trf("欢迎 {name}", {{"name", 1}});' }, locales);
    const problems = check(root).problems.join('\n');
    expect(problems).toContain('en：多余的键');
    expect(problems).toContain('en：“欢迎 {name}”的占位符与原文不一致');
    expect(problems).toContain('ja：还有 1 条没有译文');
  });

  it('allowMissing 时缺译文不算问题', () => {
    const root = project({ 'a.cpp': 'auto a = tr("你好");' }, {});
    expect(check(root, { allowMissing: true }).problems).toEqual([]);
    expect(check(root).problems.length).toBe(7);
  });

  it('复数键要写复数形式并带齐该语言的类别', () => {
    const locales = Object.fromEntries(
      allLanguages.map((tag) => [tag, { '{count} 项': tag === 'ru' ? { one: '{count} а', few: '{count} б', many: '{count} в' } : tag === 'en' || tag === 'de' || tag === 'fr' ? { one: '{count} i', other: '{count} s' } : { other: '{count} 项' } }])
    );
    const source = { 'a.cpp': 'auto a = trn("{count} 项", 2);' };
    expect(check(project(source, locales)).problems).toEqual([]);
    locales.en = { '{count} 项': '{count} items' } as never;
    locales.ru = { '{count} 项': { one: '{count} а', few: '{count} б' } } as never;
    const problems = check(project(source, locales)).problems.join('\n');
    expect(problems).toContain('en：“{count} 项”用于复数');
    expect(problems).toContain('ru：“{count} 项”缺复数形式 many');
  });

  it('报告范围内遗漏的汉字字面量，排除目录里的不算', () => {
    const root = project({ 'a.cpp': 'auto a = "遗漏";', 'skipped/b.cpp': 'auto b = "被排除";' }, {});
    const problems = check(root, { allowMissing: true }).problems;
    expect(problems).toHaveLength(1);
    expect(problems[0]).toContain('a.cpp:1');
    expect(check(root, { allowMissing: true, leftover: false }).problems).toEqual([]);
  });

  it('同一个键不能既用 tr 又用 trn', () => {
    const root = project({ 'a.cpp': 'auto a = tr("{count} 项"); auto b = trn("{count} 项", 1);' }, {});
    expect(check(root, { allowMissing: true }).problems.join('\n')).toContain('既用于 tr 又用于 trn');
  });
});
