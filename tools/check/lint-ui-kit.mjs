/*
 * ------------------------------------------------------------------------
 * 名称：lint-ui-kit.mjs
 * 说明：对仓库根目录 win32-ui-kit/tools 运行 oxlint（与 ember 的 lint 同一套规则与版本）。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-19
 * 备注：oxlint 的路径参数不允许含 ".."，所以在控件库目录下用 ember 安装的 oxlint 运行。
 * ------------------------------------------------------------------------
 */

import { execFileSync } from 'node:child_process';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = resolve(dirname(fileURLToPath(import.meta.url)), '..', '..');
const oxlint = join(root, 'node_modules', '.bin', 'oxlint.cmd');
execFileSync(oxlint, ['--deny-warnings', 'tools'], {
  cwd: join(root, '..', 'win32-ui-kit'),
  stdio: 'inherit',
  shell: true
});