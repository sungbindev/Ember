/*
 * ------------------------------------------------------------------------
 * 名称：publish-aliyun.test.ts
 * 说明：阿里云 SSH 发布脚本的凭据解析、路径白名单（含 FC Dev 升级目录、站点根与暂存目录）、
 *       文件顺序与摘要解析测试。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-12
 * 备注：只使用测试内构造的凭据，不访问网络或读取真实密钥。
 * ------------------------------------------------------------------------
 */

import { describe, expect, it } from 'vitest';
import { createFeedUploadPlan, isAllowedRemoteDirectory, parseAliyunCredentials, parseRemoteSha256, remoteFilePath } from '../../tools/release/ember/publish-aliyun.mjs';

const CREDENTIAL_TEXT = '【其他服务】\nother\nvalue\n\n【发布到阿里云】\nroot\ntest-password';

describe('阿里云 SSH 发布脚本', () => {
  it('从阿里云凭据段读取账号与密码', () => {
    expect(parseAliyunCredentials(CREDENTIAL_TEXT)).toEqual({ username: 'root', password: 'test-password' });
  });

  it('拒绝缺少凭据段或非 root 账号', () => {
    expect(() => parseAliyunCredentials('【其他服务】\nroot\nsecret')).toThrow('找不到');
    expect(() => parseAliyunCredentials('【发布到阿里云】\noperator\nsecret')).toThrow('必须是 root');
    expect(() => parseAliyunCredentials('【发布到阿里云】\nroot')).toThrow('缺少登录密码');
  });

  it('版本发布顺序把 latest.json 放在最后', () => {
    expect(createFeedUploadPlan('1.2.3')).toEqual(['Ember-1.2.3.exe', 'Ember-1.2.3.zip', 'latest.json']);
    expect(() => createFeedUploadPlan('1.2')).toThrow('版本号');
  });

  it('远端文件路径只接受单个安全文件名与白名单目录', () => {
    expect(remoteFilePath('Ember-1.2.3.exe')).toBe('/var/www/fcdev.cn/updates/ember/windows/Ember-1.2.3.exe');
    expect(remoteFilePath('roms.zip', '/var/www/fcdev.cn/updates/ember')).toBe('/var/www/fcdev.cn/updates/ember/roms.zip');
    expect(remoteFilePath('fcdev-1.2.3.exe', '/var/www/fcdev.cn/updates/fcdev/windows')).toBe('/var/www/fcdev.cn/updates/fcdev/windows/fcdev-1.2.3.exe');
    expect(() => remoteFilePath('../latest.json')).toThrow('文件名');
    expect(() => remoteFilePath('subdir/file.exe')).toThrow('文件名');
    expect(() => remoteFilePath('roms.zip', '/var/www')).toThrow('目录');
    expect(() => remoteFilePath('index.html', '/var/www/fcdev.cn/updates')).toThrow('目录');
  });

  it('目录白名单：三个更新目录与站点暂存目录允许，updates 及其子树不允许站点写入', () => {
    expect(isAllowedRemoteDirectory('/var/www/fcdev.cn/updates/ember')).toBe(true);
    expect(isAllowedRemoteDirectory('/var/www/fcdev.cn/updates/ember/windows')).toBe(true);
    expect(isAllowedRemoteDirectory('/var/www/fcdev.cn/updates/fcdev/windows')).toBe(true);
    expect(isAllowedRemoteDirectory(`/var/www/fcdev.cn/.site-staging-${'ab12'.repeat(5)}`)).toBe(true);
    expect(isAllowedRemoteDirectory('/var/www/fcdev.cn/help')).toBe(true);
    expect(isAllowedRemoteDirectory('/var/www/fcdev.cn')).toBe(false);
    expect(isAllowedRemoteDirectory('/var/www/fcdev.cn/updates')).toBe(false);
    expect(isAllowedRemoteDirectory('/var/www/fcdev.cn/updates/fcdev')).toBe(false);
    expect(isAllowedRemoteDirectory('/var/www/fcdev.cn/.site-staging-short')).toBe(false);
    expect(isAllowedRemoteDirectory('/var/www/other.cn/help')).toBe(false);
    expect(isAllowedRemoteDirectory('/var/www/fcdev.cn/help/../../etc')).toBe(false);
    expect(isAllowedRemoteDirectory('/var/www/fcdev.cn/..')).toBe(false);
    expect(isAllowedRemoteDirectory('/var/www/fcdev.cn/.')).toBe(false);
  });

  it('解析 sha256sum 输出并拒绝无效哈希', () => {
    const hash = 'a'.repeat(64);
    expect(parseRemoteSha256(`${hash}  Ember-1.2.3.exe`)).toBe(hash);
    expect(() => parseRemoteSha256('not-a-hash')).toThrow('SHA-256');
  });
});