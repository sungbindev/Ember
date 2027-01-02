/*
 * ------------------------------------------------------------------------
 * 名称：cdn-preload.test.ts
 * 说明：CDN 预热模块的凭据解析、URL 生成（去重、剔除 latest.json）与签名表单测试。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-22
 * 备注：只使用测试内构造的凭据与固定 nonce/时间，不访问网络、不读真实密钥。
 * ------------------------------------------------------------------------
 */

import { createHmac } from 'node:crypto';
import { mkdirSync, mkdtempSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { describe, expect, it } from 'vitest';
import { buildPreloadForm, buildPreloadUrls, buildRefreshForm, collectSitePaths, parseAccessKey } from '../../tools/release/ember/cdn-preload.mjs';

const CREDENTIALS = { accessKeyId: 'test-id', accessKeySecret: 'test-secret' };

/** RFC3986 转义（独立于被测模块的实现，用于复算签名）。 */
const encode = (value: string): string => encodeURIComponent(value).replaceAll(/[!'()*]/gu, (ch) => `%${ch.charCodeAt(0).toString(16).toUpperCase()}`);

describe('CDN 预热', () => {
  it('AccessKey 段取段名后的前两个非空行，缺段或缺行报错', () => {
    const text = '【发布到阿里云】\nroot\npassword\n\n【阿里云 AccessKey】\n\ntest-id\n\ntest-secret\n';
    expect(parseAccessKey(text)).toEqual(CREDENTIALS);
    expect(() => parseAccessKey('【其他服务】\nvalue')).toThrow('找不到');
    expect(() => parseAccessKey('【阿里云 AccessKey】\ntest-id\n')).toThrow('两行');
  });

  it('URL 由站内路径生成，去重保序，剔除 latest.json，相对路径报错', () => {
    expect(buildPreloadUrls([
      '/updates/ember/windows/Ember-1.2.3.exe',
      '/updates/ember/windows/latest.json',
      '/updates/ember/windows/Ember-1.2.3.exe',
      '/index.html'
    ])).toEqual([
      'https://fcdev.cn/updates/ember/windows/Ember-1.2.3.exe',
      'https://fcdev.cn/index.html'
    ]);
    expect(() => buildPreloadUrls(['updates/ember'])).toThrow('/ 开头');
    expect(buildPreloadUrls([])).toEqual([]);
  });

  it('签名表单：POST 方法签名、参数齐全、签名可复算，URL 数量超限报错', () => {
    const urls = ['https://fcdev.cn/updates/ember/windows/Ember-1.2.3.exe'];
    const fixed = { nonce: 'fixed-nonce', timestamp: '2026-12-22T03:00:00Z' };
    const form = buildPreloadForm(urls, CREDENTIALS, fixed);
    expect(form.get('Action')).toBe('PushObjectCache');
    expect(form.get('ObjectPath')).toBe(urls[0]);
    expect(form.get('Area')).toBe('domestic');
    expect(form.get('L2Preload')).toBe('true');
    // 独立复算签名：按 RFC3986 转义排序拼接后 POST&%2F&…
    const entries = [...form.entries()].filter(([key]) => key !== 'Signature').toSorted(([a], [b]) => (a < b ? -1 : 1));
    const canonical = entries.map(([key, value]) => `${encode(key)}=${encode(value)}`).join('&');
    const expected = createHmac('sha1', 'test-secret&').update(`POST&%2F&${encode(canonical)}`).digest('base64');
    expect(form.get('Signature')).toBe(expected);
    expect(() => buildPreloadForm([], CREDENTIALS)).toThrow('1～100');
    expect(() => buildPreloadForm(Array.from({ length: 101 }, (_, index) => `https://fcdev.cn/${index}`), CREDENTIALS)).toThrow('1～100');
  });

  it('刷新表单：RefreshObjectCaches、File 类型，签名可复算，数量超限报错', () => {
    const urls = ['https://fcdev.cn/updates/ember/roms.zip', 'https://fcdev.cn/index.html'];
    const form = buildRefreshForm(urls, CREDENTIALS, { nonce: 'fixed-nonce', timestamp: '2026-12-22T03:00:00Z' });
    expect(form.get('Action')).toBe('RefreshObjectCaches');
    expect(form.get('ObjectType')).toBe('File');
    expect(form.get('ObjectPath')).toBe(urls.join('\n'));
    const entries = [...form.entries()].filter(([key]) => key !== 'Signature').toSorted(([a], [b]) => (a < b ? -1 : 1));
    const canonical = entries.map(([key, value]) => `${encode(key)}=${encode(value)}`).join('&');
    const expected = createHmac('sha1', 'test-secret&').update(`POST&%2F&${encode(canonical)}`).digest('base64');
    expect(form.get('Signature')).toBe(expected);
    expect(() => buildRefreshForm([], CREDENTIALS)).toThrow('1～1000');
  });

  it('站点路径收集：只收 .html，含子目录，排序稳定', () => {
    const directory = mkdtempSync(join(tmpdir(), 'cdn-site-'));
    try {
      mkdirSync(join(directory, 'help'), { recursive: true });
      writeFileSync(join(directory, 'index.html'), 'home');
      writeFileSync(join(directory, 'assets.js'), 'js');
      writeFileSync(join(directory, 'help', 'api.html'), 'api');
      // 根路径 / 与 /index.html 是两个缓存键，有首页时两个都收
      expect(collectSitePaths(directory)).toEqual(['/help/api.html', '/index.html', '/']);
    } finally {
      rmSync(directory, { recursive: true, force: true });
    }
  });
});