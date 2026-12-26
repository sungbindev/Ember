/*
 * ------------------------------------------------------------------------
 * 名称：build-help.mjs
 * 说明：构建 Ember 的帮助站点（只有使用手册）：用 VitePress 把 help/ 构建成静态站点，
 *       输出到 build/ember/help。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-12
 * 备注：不再依赖 VS Code 扩展的编译产物（插件、调试接口与 FC Dev 的开发手册在 fcdev.cn 站点，
 *       由 site 的构建脚本生成）；npm run package:win 与 npm run check 会先运行本脚本；
 *       站点由 resources:pack 打进资源包，嵌进可执行文件。
 * ------------------------------------------------------------------------
 */

import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { build } from 'vitepress';
import { HELP_BUILD_DIRECTORY } from './build-paths.mjs';

const root = resolve(dirname(fileURLToPath(import.meta.url)), '..', '..');
const helpRoot = join(root, 'help');

try {
  await build(helpRoot);
  console.log(`帮助站点：已生成 ${HELP_BUILD_DIRECTORY}`);
} catch (error) {
  console.error(error instanceof Error ? error.message : String(error));
  process.exit(1);
}