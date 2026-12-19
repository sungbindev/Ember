/*
 * ------------------------------------------------------------------------
 * 名称：update-signing.test.ts
 * 说明：升级签名与发布脚本的测试：被签名的文字格式、清单的生成与签名能用公钥校验、
 *       改动任何一项签名都对不上、复制顺序（程序文件在前、清单在最后）、公钥头文件的生成与比对、
 *       不合格的版本号被拒绝；部署目录的组装只含当前版本、旧版本不上传、缓存配置正确、
 *       EdgeOne 凭据段的解析与缺失报错。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-21
 * 备注：用测试里现生成的小密钥（2048 位）与临时目录，不读用户目录里的私钥，不访问网络。
 * ------------------------------------------------------------------------
 */

import { createHash, createPublicKey, createVerify, generateKeyPairSync } from 'node:crypto';
import { existsSync, mkdirSync, mkdtempSync, readFileSync, readdirSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { afterEach, describe, expect, it } from 'vitest';
import { assembleDeployDirectory, buildDeployConfig, parseEdgeoneCredentials } from '../../tools/release/ember/edgeone-publish.mjs';
import { buildLatest, planFeedFiles, publicKeyMatches } from '../../tools/release/ember/publish-update.mjs';
import { buildManifest, digestOf, formatPublicKeyHeader, publicKeyParts, signedMessage } from '../../tools/release/ember/update-signing.mjs';

const { privateKey } = generateKeyPairSync('rsa', { modulusLength: 2048 });
const CONTENT = Buffer.from('MZ-fake-ember-exe');

describe('升级签名', () => {
  it('被签名的文字是五行，换行分隔，结尾没有换行', () => {
    expect(signedMessage({ version: '1.2.3', file: 'Ember-1.2.3.exe', size: 17, sha256: 'ab' })).toBe('ember-update\n1.2.3\nEmber-1.2.3.exe\n17\nab');
  });

  it('清单里的大小与 SHA-256 取自程序文件，签名能用公钥校验', () => {
    const manifest = buildManifest(privateKey, { version: '0.3.0', content: CONTENT });
    expect(manifest.file).toBe('Ember-0.3.0.exe');
    expect(manifest.size).toBe(CONTENT.length);
    expect(manifest.sha256).toBe(createHash('sha256').update(CONTENT).digest('hex'));
    expect(digestOf(CONTENT)).toEqual({ sha256: manifest.sha256, size: CONTENT.length });
    const verify = (fields: typeof manifest): boolean => createVerify('sha256').update(signedMessage(fields)).verify(createPublicKey(privateKey), Buffer.from(manifest.signature, 'base64'));
    expect(verify(manifest)).toBe(true);
    expect(verify({ ...manifest, version: '0.3.1' })).toBe(false);
    expect(verify({ ...manifest, size: manifest.size + 1 })).toBe(false);
    expect(verify({ ...manifest, sha256: '0'.repeat(64) })).toBe(false);
    expect(verify({ ...manifest, file: 'Ember-9.9.9.exe' })).toBe(false);
  });

  it('latest.json 是带换行结尾的 JSON，字段齐全', () => {
    const text = buildLatest(privateKey, '0.3.0', CONTENT);
    expect(text.endsWith('\n')).toBe(true);
    const json = JSON.parse(text) as Record<string, unknown>;
    expect(Object.keys(json).toSorted()).toEqual(['file', 'sha256', 'signature', 'size', 'version']);
  });

  it('版本号必须是主.次.修订', () => {
    for (const version of ['1.2', '1.2.3.4', 'v1.2.3', '1.2.x', '']) expect(() => buildLatest(privateKey, version, CONTENT)).toThrow('版本号');
  });

  it('先复制程序文件、最后复制清单', () => {
    expect(planFeedFiles('0.3.0')).toEqual(['Ember-0.3.0.exe', 'Ember-0.3.0.zip', 'latest.json']);
  });

  it('公钥头文件与私钥一致才算对得上', () => {
    const header = formatPublicKeyHeader(publicKeyParts(privateKey));
    expect(header).toContain('kUpdatePublicModulus');
    expect(header).toContain('kUpdatePublicExponent');
    expect(header).toContain('RSA 2048 位');
    expect(publicKeyMatches(privateKey, header)).toBe(true);
    expect(publicKeyMatches(privateKey, header.replaceAll('\n', '\r\n'))).toBe(true);
    const other = generateKeyPairSync('rsa', { modulusLength: 2048 }).privateKey;
    expect(publicKeyMatches(other, header)).toBe(false);
  });

  it('公钥的指数是 0x010001', () => {
    expect([...publicKeyParts(privateKey).exponent]).toEqual([1, 0, 1]);
  });
});

const directories: string[] = [];

/** 建一个临时目录并登记，用例结束后删除。 */
function makeDirectory(): string {
  const directory = mkdtempSync(join(tmpdir(), 'ember-deploy-'));
  directories.push(directory);
  return directory;
}

afterEach(() => {
  for (const directory of directories.splice(0)) rmSync(directory, { recursive: true, force: true });
});

/** 递归列出目录里全部文件的相对路径（用 / 分隔）。 */
function listFiles(directory: string, prefix = ''): string[] {
  return readdirSync(directory, { withFileTypes: true }).flatMap((entry) => {
    const relative = prefix ? `${prefix}/${entry.name}` : entry.name;
    return entry.isDirectory() ? listFiles(join(directory, entry.name), relative) : [relative];
  });
}

/** 准备站点、升级目录（含旧版本）与 ROM 包，返回组装函数的参数。 */
function prepare() {
  const base = makeDirectory();
  const siteDirectory = join(base, 'site');
  const feedDirectory = join(base, 'windows');
  mkdirSync(join(siteDirectory, 'help'), { recursive: true });
  mkdirSync(feedDirectory, { recursive: true });
  writeFileSync(join(siteDirectory, 'index.html'), '<html>fcdev</html>');
  writeFileSync(join(siteDirectory, 'help', 'api.html'), '<html>api</html>');
  for (const name of planFeedFiles('1.2.3')) writeFileSync(join(feedDirectory, name), `new-${name}`);
  // 旧版本的程序与压缩包留在本地升级目录里，不得进入部署目录（清单只有一份，是当前的）
  for (const name of ['Ember-1.2.2.exe', 'Ember-1.2.2.zip']) writeFileSync(join(feedDirectory, name), `old-${name}`);
  const romPackFile = join(base, 'roms.zip');
  writeFileSync(romPackFile, 'rom-pack');
  return {
    siteDirectory,
    feedDirectory,
    feedFiles: planFeedFiles('1.2.3'),
    romPackFile,
    deployDirectory: join(base, 'deploy')
  };
}

describe('部署目录的组装', () => {
  it('站点在根目录，只含当前版本的升级文件与 ROM 包，旧版本不上传', () => {
    const options = prepare();
    // 预先放一个旧文件，验证重复组装会先清空部署目录
    mkdirSync(options.deployDirectory, { recursive: true });
    writeFileSync(join(options.deployDirectory, 'stale.txt'), 'stale');
    expect(assembleDeployDirectory(options)).toBe(options.deployDirectory);
    expect(listFiles(options.deployDirectory).toSorted()).toEqual([
      'edgeone.json',
      'help/api.html',
      'index.html',
      'updates/ember/roms.zip',
      'updates/ember/windows/Ember-1.2.3.exe',
      'updates/ember/windows/Ember-1.2.3.zip',
      'updates/ember/windows/latest.json'
    ]);
    expect(readFileSync(join(options.deployDirectory, 'updates', 'ember', 'windows', 'latest.json'), 'utf8')).toBe('new-latest.json');
    expect(readFileSync(join(options.deployDirectory, 'updates', 'ember', 'roms.zip'), 'utf8')).toBe('rom-pack');
  });

  it('缺少站点首页、升级文件或 ROM 包时报错，不写部署目录', () => {
    const options = prepare();
    rmSync(join(options.siteDirectory, 'index.html'));
    expect(() => assembleDeployDirectory(options)).toThrow('index.html');
    const second = prepare();
    rmSync(join(second.feedDirectory, 'Ember-1.2.3.exe'));
    expect(() => assembleDeployDirectory(second)).toThrow('Ember-1.2.3.exe');
    const third = prepare();
    rmSync(third.romPackFile);
    expect(() => assembleDeployDirectory(third)).toThrow('ROM 包');
    expect(existsSync(options.deployDirectory)).toBe(false);
  });

  it('缓存配置：带版本号的文件缓存一年，清单与 ROM 包缓存 60 秒', () => {
    const options = prepare();
    assembleDeployDirectory(options);
    const config = JSON.parse(readFileSync(join(options.deployDirectory, 'edgeone.json'), 'utf8')) as { headers: { source: string; headers: { key: string; value: string }[] }[] };
    expect(config).toEqual(buildDeployConfig());
    const bySource = new Map(config.headers.map((rule) => [rule.source, rule.headers[0]?.value]));
    expect(bySource.get('/updates/ember/windows/*.exe')).toBe('public, max-age=31536000');
    expect(bySource.get('/updates/ember/windows/*.zip')).toBe('public, max-age=31536000');
    expect(bySource.get('/updates/ember/windows/latest.json')).toBe('public, max-age=60');
    expect(bySource.get('/updates/ember/roms.zip')).toBe('public, max-age=60');
  });

  it('EdgeOne 凭据段：取段名后的第一个非空行，缺段或缺值报错', () => {
    const text = '【发布到阿里云】\nroot\nsecret\n\n【EdgeOne 令牌】\n\ntest-token\n';
    expect(parseEdgeoneCredentials(text)).toEqual({ edgeoneToken: 'test-token' });
    expect(() => parseEdgeoneCredentials('【其他服务】\nvalue')).toThrow('找不到');
    expect(() => parseEdgeoneCredentials('【EdgeOne 令牌】\n')).toThrow('缺少令牌');
  });
});
