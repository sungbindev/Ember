/*
 * ------------------------------------------------------------------------
 * 名称：gen-tables.mjs
 * 说明：生成 core/third_party/spandsp/generated 里的滤波器与数学表头文件。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：用法 node tools/spandsp/gen-tables.mjs <spandsp 源码目录>；
 *       源码取 FreeSWITCH 的 spandsp（提交 51c5f41），用 MSVC 编译 src 里的三个表生成工具并运行；
 *       需要装有 Visual Studio（C++ 桌面开发）。
 * ------------------------------------------------------------------------
 */

import { execFileSync } from 'node:child_process';
import { existsSync, mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const EMBER_ROOT = resolve(dirname(fileURLToPath(import.meta.url)), '..', '..');
const OUTPUT = join(EMBER_ROOT, 'core', 'third_party', 'spandsp', 'generated');
const VSWHERE = join(process.env['ProgramFiles(x86)'] ?? 'C:\\Program Files (x86)', 'Microsoft Visual Studio', 'Installer', 'vswhere.exe');

/** 要生成的表：输出文件名、生成工具与它的参数。 */
const TABLES = [
  { file: 'v22bis_tx_rrc.h', tool: 'make_modem_filter', args: ['-m', 'V.22bis', '-t'] },
  { file: 'v22bis_rx_1200_rrc.h', tool: 'make_modem_filter', args: ['-m', 'V.22bis1200', '-r'] },
  { file: 'v22bis_rx_2400_rrc.h', tool: 'make_modem_filter', args: ['-m', 'V.22bis2400', '-r'] },
  { file: 'math_fixed_tables.h', tool: 'make_math_fixed_tables', args: [] }
];

/** 生成工具的源文件（相对 spandsp 的 src 目录）；make_modem_filter 在 MSVC 下还要 getopt。 */
const TOOLS = {
  make_modem_filter: ['make_modem_filter.c', 'filter_tools.c', 'msvc/getopt.c'],
  make_math_fixed_tables: ['make_math_fixed_tables.c']
};

/** 取 Visual Studio 的 vcvars64.bat 路径。 */
function vcvars() {
  const root = execFileSync(VSWHERE, ['-latest', '-property', 'installationPath'], { encoding: 'utf8' }).trim();
  const file = join(root, 'VC', 'Auxiliary', 'Build', 'vcvars64.bat');
  if (!existsSync(file)) throw new Error(`找不到 ${file}`);
  return file;
}

/** 在 vcvars64 环境里运行一条命令。 */
function run(bat, command, cwd) {
  return execFileSync('cmd.exe', ['/d', '/s', '/c', `""${bat}" >nul && ${command}"`], { cwd, encoding: 'utf8', windowsVerbatimArguments: true });
}

function main() {
  const source = process.argv[2] ? resolve(process.argv[2]) : undefined;
  if (!source || !existsSync(join(source, 'src', 'make_modem_filter.c'))) throw new Error('用法：node tools/spandsp/gen-tables.mjs <spandsp 源码目录>');
  const bat = vcvars();
  const work = mkdtempSync(join(tmpdir(), 'spandsp-tables-'));
  try {
    const shim = join(work, 'shim');
    mkdirSync(shim, { recursive: true });
    writeFileSync(join(shim, 'config.h'), readFileSync(join(source, 'src', 'msvc', 'config.h'), 'utf8').replace(/^.*(HAVE_LIBTIFF|SPANDSP_USE_EXPORT_CAPABILITY).*$/gm, '') + '\n#ifndef M_PI\n#define M_PI 3.14159265358979323846\n#endif\n');
    writeFileSync(join(shim, 'getopt.h'), '#pragma once\nextern char *optarg;\nextern int optind, opterr, optopt;\nint getopt(int argc, char * const argv[], const char *optstring);\n');
    for (const [tool, files] of Object.entries(TOOLS)) {
      const objects = join(work, tool);
      mkdirSync(objects, { recursive: true });
      const sources = files.map((name) => `"${join(source, 'src', name)}"`).join(' ');
      run(bat, `cl /nologo /O2 /W0 /MT /std:c11 /DHAVE_CONFIG_H /DWIN32 /D_CRT_SECURE_NO_WARNINGS /D__inline__=__inline "/I${shim}" "/I${join(source, 'src', 'msvc')}" "/I${join(source, 'src')}" "/Fo${objects}\\\\" "/Fe${join(work, `${tool}.exe`)}" ${sources}`, work);
    }
    mkdirSync(OUTPUT, { recursive: true });
    for (const table of TABLES) {
      const text = run(bat, `"${join(work, `${table.tool}.exe`)}" ${table.args.join(' ')}`, work);
      writeFileSync(join(OUTPUT, table.file), text.replace(/\r\n/g, '\n'));
      console.log(`${table.file}：${text.length} 字节`);
    }
  } finally {
    rmSync(work, { recursive: true, force: true });
  }
}

main();
