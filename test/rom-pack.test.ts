/*
 * ------------------------------------------------------------------------
 * 名称：rom-pack.test.ts
 * 说明：ROM 包打包的测试：只收 .rom、条目按名排序且内容可解出、输出可重现、目录缺失或为空报错。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-25
 * 备注：用测试内构造的小数据与临时目录，不读仓库真实 ROM。
 * ------------------------------------------------------------------------
 */

import { mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { dirname, join } from 'node:path';
import { inflateRawSync } from 'node:zlib';
import { afterEach, describe, expect, it } from 'vitest';
import { packRomPack } from '../../tools/release/ember/rom-pack.mjs';

const directories: string[] = [];

/** 建一个临时目录并登记，用例结束后删除。 */
function makeDirectory(): string {
  const directory = mkdtempSync(join(tmpdir(), 'ember-rom-pack-'));
  directories.push(directory);
  return directory;
}

afterEach(() => {
  for (const directory of directories.splice(0)) rmSync(directory, { recursive: true, force: true });
});

/** 在源目录里写一个文件（相对路径含机型目录），目录不存在时先建。 */
function put(source: string, relative: string, content: string): void {
  const file = join(source, relative);
  mkdirSync(dirname(file), { recursive: true });
  writeFileSync(file, Buffer.from(content));
}

/** 解出 zip 的全部条目（本地文件头逐个读，deflate 条目解压），返回名称到内容的映射。 */
function readZipEntries(zip: Buffer): Map<string, Buffer> {
  const entries = new Map<string, Buffer>();
  let offset = 0;
  while (offset + 4 <= zip.length && zip.readUInt32LE(offset) === 0x04034b50) {
    const method = zip.readUInt16LE(offset + 8);
    const compressedSize = zip.readUInt32LE(offset + 18);
    const nameLength = zip.readUInt16LE(offset + 26);
    const extraLength = zip.readUInt16LE(offset + 28);
    const nameStart = offset + 30;
    const bodyStart = nameStart + nameLength + extraLength;
    const name = zip.subarray(nameStart, nameStart + nameLength).toString('utf8');
    const body = zip.subarray(bodyStart, bodyStart + compressedSize);
    entries.set(name, method === 8 ? inflateRawSync(body) : Buffer.from(body));
    offset = bodyStart + compressedSize;
  }
  return entries;
}

describe('ROM 包打包', () => {
  it('把各机型目录里的 .rom 按名排序平铺进包，内容能解出且输出可重现', () => {
    const source = makeDirectory();
    put(source, 'yuxingd/b.rom', 'rom-b');
    put(source, 'sb97/a.rom', 'rom-a');
    const out = join(makeDirectory(), 'roms.zip');

    const result = packRomPack(source, out);
    expect(result.name).toBe('roms.zip');
    expect(result.count).toBe(2);
    const entries = readZipEntries(readFileSync(out));
    expect([...entries.keys()]).toEqual(['a.rom', 'b.rom']);
    expect(entries.get('a.rom')?.toString()).toBe('rom-a');
    expect(entries.get('b.rom')?.toString()).toBe('rom-b');

    const first = readFileSync(out);
    packRomPack(source, out);
    expect(readFileSync(out).equals(first)).toBe(true);
  });

  it('机型目录里有非 .rom 内容、根下有文件或文件名重复时报错', () => {
    const withNotes = makeDirectory();
    put(withNotes, 'sb97/a.rom', 'rom-a');
    put(withNotes, 'sb97/readme.txt', 'notes');
    expect(() => packRomPack(withNotes, join(makeDirectory(), 'roms.zip'))).toThrow('只允许 .rom 文件');

    const withLooseFile = makeDirectory();
    put(withLooseFile, 'sb97/a.rom', 'rom-a');
    put(withLooseFile, 'loose.rom', 'rom');
    expect(() => packRomPack(withLooseFile, join(makeDirectory(), 'roms.zip'))).toThrow('只允许机型目录');

    const duplicated = makeDirectory();
    put(duplicated, 'sb97/a.rom', 'rom-a');
    put(duplicated, 'sb2000/a.rom', 'rom-a2');
    expect(() => packRomPack(duplicated, join(makeDirectory(), 'roms.zip'))).toThrow('重复');
  });

  it('全部机型的 ROM 与扩展卡都进包，扩展卡条目带机型与 cards 路径', () => {
    const source = makeDirectory();
    put(source, 'sb97/a.rom', 'rom-a');
    const machines: [string, string][] = [['pec9388', 'pec9388.rom'], ['pec9588', 'pec9588.rom'], ['bt686', 'bt686.rom'], ['bt040', 'bt686-bt040.rom']];
    for (const [machine, name] of machines) put(source, `${machine}/${name}`, name);
    put(source, 'pec9588/cards/PB学习卡.rom', 'card');
    put(source, 'bt686/cards/System V3.0.rom', 'card');
    put(source, 'bt040/cards/System V3.0.rom', 'card');
    const out = join(makeDirectory(), 'roms.zip');
    expect(packRomPack(source, out).count).toBe(8);
    expect([...readZipEntries(readFileSync(out)).keys()]).toEqual(['a.rom', 'bt040/cards/System V3.0.rom', 'bt686-bt040.rom', 'bt686.rom', 'bt686/cards/System V3.0.rom', 'pec9388.rom', 'pec9588.rom', 'pec9588/cards/PB学习卡.rom']);
  });

  it('cards 目录里有非 .rom 内容时报错', () => {
    const source = makeDirectory();
    put(source, 'sb97/a.rom', 'rom-a');
    put(source, 'sb97/cards/readme.txt', 'notes');
    expect(() => packRomPack(source, join(makeDirectory(), 'roms.zip'))).toThrow('只允许 .rom 文件');
  });

  it('目录不存在或没有可打包的 ROM 时报错', () => {
    const missing = join(makeDirectory(), 'missing');
    expect(() => packRomPack(missing, join(makeDirectory(), 'roms.zip'))).toThrow('找不到 ROM 目录');
    expect(() => packRomPack(makeDirectory(), join(makeDirectory(), 'roms.zip'))).toThrow('空的');
  });
});