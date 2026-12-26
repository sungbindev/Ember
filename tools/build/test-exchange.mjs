/*
 * ------------------------------------------------------------------------
 * 名称：test-exchange.mjs
 * 说明：构建并运行电话局程序的测试：用 CMake 在 build/ember/exchange-test 中构建 Debug 版测试并经 CTest 运行。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：命令行里多出的参数原样交给 CTest，如 `npm run exchange:test -- -R LineServer`；不需要生成 Schema 代码（电话局程序不用它）。
 * ------------------------------------------------------------------------
 */

import { execFileSync } from 'node:child_process';
import { dirname, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { findCmake } from './find-cmake.mjs';
import { EXCHANGE_TEST_BUILD_DIRECTORY } from './build-paths.mjs';

const root = resolve(dirname(fileURLToPath(import.meta.url)), '..', '..');

/** 运行命令，失败时抛出异常。 */
function run(command, args) {
  execFileSync(command, args, { cwd: root, stdio: 'inherit' });
}

try {
  const { cmake, ctest } = findCmake();
  run(cmake, ['-S', 'exchange', '-B', EXCHANGE_TEST_BUILD_DIRECTORY, '-DEMBER_BUILD_TESTS=ON', ...(process.platform === 'win32' ? [] : ['-DCMAKE_BUILD_TYPE=Debug'])]);
  run(cmake, ['--build', EXCHANGE_TEST_BUILD_DIRECTORY, '--config', 'Debug', '--parallel']);
  run(ctest, ['--test-dir', EXCHANGE_TEST_BUILD_DIRECTORY, '-C', 'Debug', '--output-on-failure', ...process.argv.slice(2)]);
} catch (error) {
  console.error(error instanceof Error ? error.message : String(error));
  process.exit(1);
}
