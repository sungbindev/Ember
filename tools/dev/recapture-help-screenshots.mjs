/*
 * ------------------------------------------------------------------------
 * 名称：recapture-help-screenshots.mjs
 * 说明：按浅色主题重截 Ember 使用手册、FC Dev 原生程序与 fcdev.cn 站点的截图。
 *       模拟器点击坐标按 3x 窗口的 588×548 逻辑像素校准。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-25
 * 备注：输出到 help/manual/img 与 site/public/assets/shots；帮助 PNG 再运行
 *       node tools/dev/compress-manual-images.mjs 压缩。--install 同时更新 README 资源目录 docs/readme-img
 *       里 README 实际引用的四张图的副本。仅结束脚本自己启动的模拟器与 FC Dev。
 * ------------------------------------------------------------------------
 */

import { copyFileSync, existsSync, mkdirSync, mkdtempSync, rmSync, writeFileSync } from 'node:fs';
import { execFileSync, spawn } from 'node:child_process';
import { tmpdir } from 'node:os';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { debugCall, drive, executablePath, removeUserData, sleep, startApp } from './win32-dev-support.mjs';

/** Ember 项目目录。 */
const EMBER_ROOT = resolve(dirname(fileURLToPath(import.meta.url)), '..', '..');
/** famiclone 仓库目录。 */
const REPO_ROOT = resolve(EMBER_ROOT, '..');
/** 使用手册截图目录。 */
const MANUAL_IMAGES = join(EMBER_ROOT, 'help', 'manual', 'img');
/** 官网截图目录。 */
const SITE_IMAGES = join(REPO_ROOT, 'site', 'public', 'assets', 'shots');
/** README 资源目录：README 引用的图的副本。 */
const README_IMAGES = join(EMBER_ROOT, 'docs', 'readme-img');
/** 3x 画面尺寸下窗口的逻辑尺寸；截图坐标均按此尺寸校准。 */
const WINDOW_3X = { width: 588, height: 548 };
/** 标准 3x 窗口里的固定控件坐标（逻辑像素）。 */
const POINTS = {
  fileMenu: [114, 19],
  machineMenu: [173, 19],
  settingsMenu: [232, 19],
  settingsGamepad: [260, 84],
  settingsRoms: [260, 133],
  runPanel: [24, 534],
  devicePanel: [56, 534],
  screen: [300, 240]
};
/** 已登记的真实素材。 */
const ASSETS = {
  nesDemo: join(REPO_ROOT, 'reference', 'mario.nes'),
  sb2000Rom: join(REPO_ROOT, 'ember-roms', 'sb2000', 'sb2000_bios.rom'),
  sb2000Disk: join(REPO_ROOT, 'apps', 'sb2000', 'memtest', 'build', 'sb2000', 'MEMTEST.img'),
  cecIRom: join(REPO_ROOT, 'ember-roms', 'cec1', 'cec-v1.21.rom'),
  cecTape: join(REPO_ROOT, 'reference', 'tapes', '中华学习机 警察抓小偷', '中华学习机 警察抓小偷', 'Face A.wav')
};

/** 启动前初始化首选项与外壳状态，确保主题和 3x 尺寸在首帧前生效。 */
function prepareUserData(userData, options = {}) {
  const config = join(userData, 'config');
  mkdirSync(config, { recursive: true });
  if (options.machine === 'sb2000') {
    const rom = join(userData, 'roms', 'sb2000', 'SB2K_ROM.rom');
    mkdirSync(dirname(rom), { recursive: true });
    copyFileSync(ASSETS.sb2000Rom, rom);
    writeFileSync(join(userData, 'roms', 'selection.json'), JSON.stringify({ sb2000: 'SB2K_ROM.rom' }));
  }
  if (options.machine === 'cec1') {
    const rom = join(userData, 'roms', 'cec1', 'CEC-I.rom');
    mkdirSync(dirname(rom), { recursive: true });
    copyFileSync(ASSETS.cecIRom, rom);
    writeFileSync(join(userData, 'roms', 'selection.json'), JSON.stringify({ cec1: 'CEC-I.rom' }));
  }
  writeFileSync(join(config, 'preferences.json'), JSON.stringify({
    version: 1,
    values: {
      'appearance.theme': 'light',
      'appearance.language': 'zh-CN'
    }
  }));
  const layout = {
    screenSize: 3,
    windowSize: WINDOW_3X,
    windowPosition: { x: 80, y: 80 },
    autoCollapseOffPanels: options.panels ?? []
  };
  if (options.machine) layout.selectedMachine = options.machine;
  if (options.fileManagerOpen) layout.fileManagerOpen = true;
  const state = { layout };
  if (options.fileManagerRoot) state.fileManagerRoot = options.fileManagerRoot;
  writeFileSync(join(config, 'shell-state.json'), JSON.stringify(state));
}

/** 启动浅色主题、固定 3x 窗口的实例。 */
function startLight(options = {}) {
  return startApp({
    romPath: options.romPath,
    args: options.args ?? [],
    prepareUserData: (userData) => prepareUserData(userData, options)
  });
}

/** 读取并验证窗口尺寸，确保当前校准坐标对应实际 3x 窗口。 */
function verifyWindow3x(app) {
  const raw = drive(app.pid, ['style:window']).get('window') ?? '';
  const values = raw.split(/\s+/).map(Number);
  const width = values[1];
  const height = values[2];
  const scale = width / WINDOW_3X.width;
  const logicalHeight = height / scale;
  console.log(`3x 校准：逻辑 ${WINDOW_3X.width}×${WINDOW_3X.height}，设备 ${width}×${height}，缩放 ${scale.toFixed(3)}`);
  if (!Number.isFinite(scale) || Math.abs(logicalHeight - WINDOW_3X.height) > 3) {
    throw new Error(`窗口没有按 3x 尺寸启动：${raw}`);
  }
  return { width, height, scale, logicalHeight };
}

/** 当前窗口状态栏中心的逻辑 y 坐标；打开底部面板后窗口高度随之变化。 */
function statusBarY(app) {
  return Math.round(verifyWindow3x(app).logicalHeight - 14);
}

/** 保存主窗口截图。 */
function capture(app, path) {
  mkdirSync(dirname(path), { recursive: true });
  drive(app.pid, [`shot:${path}`]);
}

/** 保存当前独立对话框截图。 */
function captureDialog(app, path) {
  mkdirSync(dirname(path), { recursive: true });
  const result = drive(app.pid, ['dlgfind:shot', 'dlgwidth:0', `dshot:${path}`]);
  if (result.get('shot') !== 'True') throw new Error(`没有找到截图对话框：${path}`);
}

/** 启动窗口并确认 3x 逻辑尺寸，供 --probe 校准。 */
async function probe() {
  const app = startLight({ romPath: ASSETS.nesDemo });
  try {
    await sleep(2500);
    verifyWindow3x(app);
    capture(app, join(REPO_ROOT, 'build', 'reshot', 'probe-3x.png'));
  } finally {
    app.stop();
    await sleep(400);
    removeUserData(app);
  }
}

/** 重截文件菜单与机型子菜单；机型子菜单原图供快速开始拼图使用。 */
async function captureMenus() {
  const app = startLight({ romPath: ASSETS.nesDemo, machine: 'sb2000' });
  const out = join(REPO_ROOT, 'build', 'reshot', 'raw');
  try {
    await sleep(2200);
    verifyWindow3x(app);
    drive(app.pid, [`click:${POINTS.fileMenu[0]}:${POINTS.fileMenu[1]}`, 'wait:700']);
    capture(app, join(out, 'menu-file.png'));
    drive(app.pid, ['key:ESC', 'wait:300']);
    drive(app.pid, [`click:${POINTS.machineMenu[0]}:${POINTS.machineMenu[1]}`, 'wait:600', 'click:230:50', 'wait:800']);
    capture(app, join(out, 'menu-machines-crop.png'));
  } finally {
    app.stop();
    await sleep(400);
    removeUserData(app);
  }
}

/** 重截运行面板与站点使用的 NES 截图；关机运行面板原图供快速开始拼图使用。 */
async function capturePanels() {
  const out = join(REPO_ROOT, 'build', 'reshot', 'raw');
  const off = startLight({ romPath: ASSETS.nesDemo, panels: ['runtime.panel', 'media.devices'] });
  try {
    await sleep(1800);
    verifyWindow3x(off);
    drive(off.pid, ['chord:CTRL:F9', 'wait:800', `click:${POINTS.runPanel[0]}:${statusBarY(off)}`, 'wait:700']);
    capture(off, join(out, 'panel-run-off.png'));
  } finally {
    off.stop();
    await sleep(400);
    removeUserData(off);
  }

  const running = startLight({ romPath: ASSETS.nesDemo, panels: ['runtime.panel', 'media.devices'] });
  try {
    await sleep(1800);
    verifyWindow3x(running);
    capture(running, join(out, 'ember-nes.png'));
    drive(running.pid, [`click:${POINTS.runPanel[0]}:${statusBarY(running)}`, 'wait:700']);
    capture(running, join(out, 'panel-run.png'));
  } finally {
    running.stop();
    await sleep(400);
    removeUserData(running);
  }
}

/** 重截使用手册的首选项、手柄与 ROM 对话框。 */
async function captureDialogs() {
  const out = join(REPO_ROOT, 'build', 'reshot', 'raw');
  const app = startLight({ romPath: ASSETS.nesDemo, machine: 'sb2000' });
  try {
    await sleep(1800);
    verifyWindow3x(app);
    drive(app.pid, ['chord:CTRL:COMMA', 'wait:1300']);
    captureDialog(app, join(out, 'dlg-preferences.png'));
    drive(app.pid, ['key:ESC', 'wait:500']);

    const dialogs = [
      ['dlg-input', POINTS.settingsGamepad],
      ['dlg-roms', POINTS.settingsRoms]
    ];
    for (const [name, point] of dialogs) {
      drive(app.pid, [`click:${POINTS.settingsMenu[0]}:${POINTS.settingsMenu[1]}`, 'wait:450', `click:${point[0]}:${point[1]}`, 'wait:1200']);
      captureDialog(app, join(out, `${name}.png`));
      drive(app.pid, ['key:ESC', 'wait:500']);
    }
  } finally {
    app.stop();
    await sleep(400);
    removeUserData(app);
  }
}

/** 调试请求重试到本机端点就绪。 */
async function request(app, method, ...params) {
  let lastError;
  for (let attempt = 0; attempt < 20; attempt++) {
    try {
      return debugCall(app, method, ...params);
    } catch (error) {
      lastError = error;
      await sleep(400);
    }
  }
  throw lastError;
}

/** 给 SB2000 添加 ROM、装入软盘并上电。 */
async function startSb2000(app) {
  await request(app, 'machines.setRom', 'machine=sb2000', `path=${ASSETS.sb2000Rom.replaceAll('\\', '/')}`);
  await request(app, 'media.floppyInsert', 'drive=0', `path=${ASSETS.sb2000Disk.replaceAll('\\', '/')}`, 'writeProtected=true');
  await request(app, 'machines.boot', 'machine=sb2000', 'powerOn=true', 'resume=true');
}

/** 按固定起步顺序跳过日期时间与清屏，进入 SB-DOS 提示符。 */
async function enterSbDos(app) {
  await request(app, 'runtime.run', 'frames=900', 'wait=true');
  for (let attempt = 0; attempt < 2; attempt++) {
    await request(app, 'input.key', 'code=Enter', 'down=true');
    await request(app, 'runtime.run', 'frames=8', 'wait=true');
    await request(app, 'input.key', 'code=Enter', 'down=false');
    await request(app, 'runtime.run', 'frames=8', 'wait=true');
  }
  for (const code of ['KeyC', 'KeyL', 'KeyS', 'Enter']) {
    await request(app, 'input.key', `code=${code}`, 'down=true');
    await request(app, 'runtime.run', 'frames=8', 'wait=true');
    await request(app, 'input.key', `code=${code}`, 'down=false');
    await request(app, 'runtime.run', 'frames=8', 'wait=true');
  }
  await request(app, 'runtime.resume');
  await sleep(600);
}

/** 重截 SB2000 进入 SB-DOS 后的画面与键盘独占提示。 */
async function captureSb2000() {
  const out = join(REPO_ROOT, 'build', 'reshot', 'raw');
  const app = startLight({ machine: 'sb2000', args: ['--debug-port=5861'], panels: ['runtime.panel', 'media.devices'] });
  try {
    await sleep(1200);
    verifyWindow3x(app);
    await startSb2000(app);
    await sleep(250);
    drive(app.pid, [`click:${POINTS.screen[0]}:${POINTS.screen[1]}`, 'wait:100', `shot:${join(out, 'keyboard-exclusive.png')}`]);
    await enterSbDos(app);
    await sleep(250);
    capture(app, join(out, 'ember-sb2000.png'));
  } finally {
    app.stop();
    await sleep(400);
    removeUserData(app);
  }
}

/** 重截媒体库；启动前准备好软盘与卡带文件夹。 */
async function captureMediaLibrary() {
  const out = join(REPO_ROOT, 'build', 'reshot', 'raw');
  const root = join(REPO_ROOT, 'build', 'reshot', 'media');
  mkdirSync(root, { recursive: true });
  copyFileSync(ASSETS.sb2000Disk, join(root, 'MEMTEST.img'));
  copyFileSync(ASSETS.nesDemo, join(root, 'Mario.nes'));
  const app = startLight({ romPath: ASSETS.nesDemo, fileManagerOpen: true, fileManagerRoot: root });
  try {
    await sleep(2200);
    verifyWindow3x(app);
    drive(app.pid, ['dlgfind:media', 'dlgwidth:0', 'dclick:90:96', 'wait:500', 'dclick:252:50', 'wait:700']);
    captureDialog(app, join(out, 'media-library.png'));
  } finally {
    app.stop();
    await sleep(400);
    removeUserData(app);
  }
}

/** 重截中华学习机的磁带设备面板和时间轴。 */
async function captureTapeTimeline() {
  const out = join(REPO_ROOT, 'build', 'reshot', 'raw');
  const tape = join(REPO_ROOT, 'build', 'reshot', 'assets', 'face-a.wav');
  mkdirSync(dirname(tape), { recursive: true });
  copyFileSync(ASSETS.cecTape, tape);
  const app = startLight({ machine: 'cec1', args: ['--debug-port=5862'], panels: ['media.devices'] });
  try {
    await sleep(1000);
    verifyWindow3x(app);
    await request(app, 'machines.boot', 'machine=cec1', 'powerOn=true', 'resume=true');
    await request(app, 'runtime.run', 'frames=120', 'wait=true');
    await request(app, 'media.tapeLoad', `path=${tape.replaceAll('\\', '/')}`);
    for (let attempt = 0; attempt < 30; attempt++) {
      const result = await request(app, 'media.tapeTimeline');
      if (result.timeline?.state === 'ready') break;
      await sleep(300);
    }
    await request(app, 'runtime.resume');
    drive(app.pid, [`click:${POINTS.devicePanel[0]}:${statusBarY(app)}`, 'wait:900', 'move:300:300', 'wait:300']);
    capture(app, join(out, 'panel-devices-cec.png'));
    drive(app.pid, ['click:275:466', 'wait:700', 'move:300:300', 'wait:250']);
    capture(app, join(out, 'tape-timeline.png'));
  } finally {
    app.stop();
    await sleep(400);
    removeUserData(app);
  }
}

/** 用新拍的菜单与运行面板截图重新合成快速开始拼图。 */
function composeStepStack() {
  const raw = join(REPO_ROOT, 'build', 'reshot', 'raw');
  const output = join(raw, 'step2-stack.png');
  execFileSync(process.env.FFMPEG_PATH ?? 'ffmpeg', [
    '-hide_banner', '-loglevel', 'error', '-y',
    '-i', join(raw, 'menu-machines-crop.png'),
    '-i', join(raw, 'panel-run-off.png'),
    '-filter_complex', '[0:v]scale=640:-2:flags=neighbor,crop=640:140:0:0[top];[1:v]scale=640:-2:flags=neighbor,crop=640:118:0:478[bottom];[top][bottom]vstack=inputs=2[out]',
    '-map', '[out]', '-frames:v', '1', output
  ]);
}

/** 用独立临时配置启动当前 FC Dev 原生程序，截取项目页后只结束自己的进程。 */
async function captureFcdevDesktop() {
  const executable = join(REPO_ROOT, 'build', 'fcdev', 'Release', 'fcdev.exe');
  if (!existsSync(executable)) throw new Error(`找不到 FC Dev：${executable}（先构建原生程序）`);
  const userData = mkdtempSync(join(tmpdir(), 'fcdev-desktop-shot-'));
  const roaming = join(userData, 'Roaming');
  const local = join(userData, 'Local');
  const portablePath = (path) => path.replaceAll('\\', '/');
  mkdirSync(join(roaming, 'FCDev'), { recursive: true });
  writeFileSync(join(roaming, 'FCDev', 'settings.json'), JSON.stringify({
    projectFile: portablePath(ASSETS.nesDemo),
    authorizedDirectories: [portablePath(dirname(ASSETS.nesDemo))],
    emberExecutable: portablePath(executablePath()),
    emberDebugPort: 5688,
    mcpPort: 5758,
    theme: 'light'
  }, null, 2));
  const child = spawn(executable, [], {
    env: { ...process.env, APPDATA: roaming, LOCALAPPDATA: local },
    stdio: 'ignore'
  });
  const exited = new Promise((done) => child.once('exit', done));
  try {
    await sleep(6000);
    const result = drive(child.pid, ['style:window']);
    if (result.get('foreground') !== 'True') throw new Error('FC Dev 窗口没有进入前台，停止截图');
    capture(child, join(REPO_ROOT, 'build', 'reshot', 'raw', 'fcdev-desktop.png'));
  } finally {
    try {
      execFileSync('taskkill', ['/PID', String(child.pid), '/T', '/F'], { stdio: 'ignore' });
    } catch {
      // 进程已经退出。
    }
    await Promise.race([exited, sleep(2000)]);
    rmSync(userData, { recursive: true, force: true, maxRetries: 20, retryDelay: 250 });
  }
}

/** 把所有新图放进源目录：帮助图片随后压缩成 WebP，站点图片保留 PNG；同时更新 README 资源目录里的副本。 */
function installImages() {
  const raw = join(REPO_ROOT, 'build', 'reshot', 'raw');
  composeStepStack();
  const helpNames = [
    'dlg-input', 'dlg-preferences', 'dlg-roms', 'keyboard-exclusive', 'media-library',
    'menu-file', 'panel-devices', 'panel-run', 'step2-stack', 'tape-timeline'
  ];
  const required = [
    ...helpNames.map((name) => (name === 'panel-devices' ? 'panel-devices-cec.png' : `${name}.png`)),
    'menu-machines-crop.png', 'panel-run-off.png',
    'ember-nes.png', 'ember-sb2000.png', 'fcdev-desktop.png'
  ];
  const missing = required.filter((name) => !existsSync(join(raw, name)));
  if (missing.length > 0) throw new Error(`缺少新截图：${missing.join('、')}`);
  mkdirSync(MANUAL_IMAGES, { recursive: true });
  mkdirSync(SITE_IMAGES, { recursive: true });
  mkdirSync(README_IMAGES, { recursive: true });
  for (const name of helpNames) {
    const source = name === 'panel-devices' ? 'panel-devices-cec.png' : `${name}.png`;
    copyFileSync(join(raw, source), join(MANUAL_IMAGES, `${name}.png`));
  }
  for (const name of ['ember-nes.png', 'ember-sb2000.png', 'fcdev-desktop.png']) copyFileSync(join(raw, name), join(SITE_IMAGES, name));
  // README 引用的两张整窗图：同步副本
  for (const name of ['ember-nes.png', 'ember-sb2000.png']) copyFileSync(join(raw, name), join(README_IMAGES, name));
  execFileSync(process.execPath, [join(EMBER_ROOT, 'tools', 'dev', 'compress-manual-images.mjs')], { cwd: EMBER_ROOT, stdio: 'inherit' });
  // README 引用的两张手册图：压缩后同步副本
  for (const name of ['dlg-roms.webp', 'panel-devices.webp']) copyFileSync(join(MANUAL_IMAGES, name), join(README_IMAGES, name));
}

if (process.argv.includes('--probe')) await probe();
else if (process.argv.includes('--menus')) await captureMenus();
else if (process.argv.includes('--panels')) await capturePanels();
else if (process.argv.includes('--dialogs')) await captureDialogs();
else if (process.argv.includes('--sb2000')) await captureSb2000();
else if (process.argv.includes('--media-library')) await captureMediaLibrary();
else if (process.argv.includes('--tape')) await captureTapeTimeline();
else if (process.argv.includes('--fcdev')) await captureFcdevDesktop();
else if (process.argv.includes('--compose')) composeStepStack();
else if (process.argv.includes('--install')) installImages();
else throw new Error('用法：node tools/dev/recapture-help-screenshots.mjs --probe|--menus|--panels|--dialogs|--sb2000|--media-library|--tape|--fcdev|--compose|--install');