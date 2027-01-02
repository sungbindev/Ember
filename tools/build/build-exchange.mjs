/*
 * ------------------------------------------------------------------------
 * 名称：build-exchange.mjs
 * 说明：构建电话局的命令行程序 ember-exchange：用 CMake 在 build/ember/exchange 中构建 Release 版，成品是 ember-exchange（Windows 上是 .exe）；Windows 上还会经 WSL 在 build/ember/exchange-linux 中构建 Linux 版。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-20
 * 备注：Windows 与 Linux 都能构建；Linux 服务器上要有 cmake 与 g++；Windows 上的 WSL 里也要有 cmake 与 g++，没有 WSL 或 WSL 里没有 cmake 时提示后只构建 Windows 版，WSL 里构建失败则整个构建失败；
 *       WSL 里链接到带版本符号的 libcurl（如 Ubuntu 的 CURL_OPENSSL_4）时，构建后用 patchelf 清除符号的版本引用，再用 strip-curl-verneed.mjs 删掉残留的版本需求项，成品在没有版本符号的 libcurl（如 CentOS 的 NSS 版）上运行不报警告，WSL 里要有 patchelf；
 *       可以被 build-win32.mjs、发布打包脚本引用（buildExchange、exchangeBuilt 与两个成品路径）。
 * ------------------------------------------------------------------------
 */

import { execFileSync } from 'node:child_process';
import { existsSync } from 'node:fs';
import { cpus } from 'node:os';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
import { findCmake } from './find-cmake.mjs';
import { EXCHANGE_BUILD_DIRECTORY, EXCHANGE_LINUX_BUILD_DIRECTORY } from './build-paths.mjs';

const root = resolve(dirname(fileURLToPath(import.meta.url)), '..', '..');

/** Windows 路径转成 WSL 路径：D:\a\b → /mnt/d/a/b。 */
function toWslPath(path) {
  const match = /^([A-Za-z]):[\\/](.*)$/.exec(path);
  if (!match) throw new Error(`不是磁盘路径，不能转成 WSL 路径：${path}`);
  return `/mnt/${match[1].toLowerCase()}/${match[2].replaceAll('\\', '/')}`;
}

/** 经 WSL 运行 cmake。 */
function wsl(args) {
  execFileSync('wsl', ['-e', 'cmake', ...args], { stdio: 'inherit' });
}

/** 经 WSL 构建 Linux 版；WSL 或 WSL 里的 cmake 不可用时提示并跳过。 */
function buildLinuxInWsl() {
  try {
    execFileSync('wsl', ['-e', 'cmake', '--version'], { stdio: 'ignore' });
  } catch {
    console.log('没有可用的 WSL（或 WSL 里没有 cmake），没有构建 Linux 版。');
    return;
  }
  const source = toWslPath(resolve(root, 'exchange'));
  const build = toWslPath(EXCHANGE_LINUX_BUILD_DIRECTORY);
  // 清掉缓存里的构建时间，每次构建重新配置，启动时显示的构建时间才是本次的
  wsl(['-S', source, '-B', build, '-DCMAKE_BUILD_TYPE=Release', '-UEXCHANGE_BUILD_DATE', '-UEXCHANGE_BUILD_CLOCK']);
  wsl(['--build', build, '--parallel', String(cpus().length)]);
  clearCurlSymbolVersions(`${build}/ember-exchange`);
  // patchelf 清符号版本后 verneed 里 libcurl 的记录仍残留，删掉它才不会报“no version information available”
  execFileSync(process.execPath, [resolve(root, 'tools', 'build', 'strip-curl-verneed.mjs'), EXCHANGE_LINUX_BINARY], { stdio: 'inherit' });
}

/** 清除成品里 libcurl 符号的版本引用（如 CURL_OPENSSL_4），在没有版本符号的 libcurl 上也能运行。 */
function clearCurlSymbolVersions(wslBinary) {
  // objdump 里带版本引用的行形如 “… (CURL_OPENSSL_4) curl_easy_setopt”，最后一列是符号名
  const listed = execFileSync('wsl', ['-e', 'bash', '-c', `objdump -T '${wslBinary}' | grep 'CURL_' | awk '{print $NF}' || true`], { encoding: 'utf8' });
  const symbols = [...new Set(listed.split('\n').map((line) => line.trim()).filter((name) => name.startsWith('curl_')))];
  if (symbols.length === 0) return;
  try {
    execFileSync('wsl', ['-e', 'patchelf', '--version'], { stdio: 'ignore' });
  } catch {
    throw new Error('WSL 里没有 patchelf，先安装（Ubuntu：sudo apt install patchelf）再重新构建。');
  }
  const args = symbols.flatMap((name) => ['--clear-symbol-version', name]);
  execFileSync('wsl', ['-e', 'patchelf', ...args, wslBinary], { stdio: 'inherit' });
}

/** 电话局的成品：Windows 窗口程序与 Linux 命令行程序（Windows 上的 Linux 版在 WSL 的构建目录里）。 */
export const EXCHANGE_WINDOWS_EXE = join(EXCHANGE_BUILD_DIRECTORY, 'Release', 'ember-exchange-win.exe');
export const EXCHANGE_LINUX_BINARY = join(process.platform === 'win32' ? EXCHANGE_LINUX_BUILD_DIRECTORY : EXCHANGE_BUILD_DIRECTORY, 'ember-exchange');

/** 电话局是否已经构建过：成品文件都在。 */
export function exchangeBuilt() {
  return (process.platform !== 'win32' || existsSync(EXCHANGE_WINDOWS_EXE)) && existsSync(EXCHANGE_LINUX_BINARY);
}

/** 构建电话局：本机的版本，Windows 上再经 WSL 构建 Linux 版；某一步失败就抛出。 */
export function buildExchange() {
  const { cmake } = findCmake();
  const run = (args) => execFileSync(cmake, args, { cwd: root, stdio: 'inherit' });
  // 清掉缓存里的构建时间，每次构建重新配置，启动时显示的构建时间才是本次的
  run(['-S', 'exchange', '-B', EXCHANGE_BUILD_DIRECTORY, '-UEXCHANGE_BUILD_DATE', '-UEXCHANGE_BUILD_CLOCK', ...(process.platform === 'win32' ? [] : ['-DCMAKE_BUILD_TYPE=Release'])]);
  run(['--build', EXCHANGE_BUILD_DIRECTORY, '--config', 'Release', '--parallel']);
  if (process.platform === 'win32') buildLinuxInWsl();
}

// 直接运行（npm run exchange:build）时构建；被别的脚本引用时不运行
if (process.argv[1] && pathToFileURL(resolve(process.argv[1])).href === import.meta.url) {
  try {
    buildExchange();
  } catch (error) {
    console.error(error instanceof Error ? error.message : String(error));
    process.exit(1);
  }
}
