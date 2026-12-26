/*
 * ------------------------------------------------------------------------
 * 名称：gen-builtin-skin.mjs
 * 说明：生成内置的电视皮肤“显像管电视机”：用代码画出一台显像管电视机的正面（机身、
 *       屏幕凹槽、玻璃、扬声器格栅、按键、电源键与电源指示灯的灯罩），
 *       写成 win32/app/resources/skins/trinitron/image.png 与 skin.json。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-20
 * 备注：只在要改动内置皮肤的外观时手动运行（node tools/build/gen-builtin-skin.mjs），
 *       生成结果提交进仓库；
 *       图片是原创绘制，不含任何品牌标志；只用 Node 自带的 zlib，不引入依赖；
 *       屏幕区域与指示灯的位置、大小取自下面的常量，与画的图一致。
 * ------------------------------------------------------------------------
 */

import { mkdirSync, writeFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { crc32, deflateSync } from 'node:zlib';

const EMBER_ROOT = join(dirname(fileURLToPath(import.meta.url)), '..', '..');
const OUTPUT_DIRECTORY = join(EMBER_ROOT, 'win32', 'app', 'resources', 'skins', 'trinitron');

const WIDTH = 1600;
const HEIGHT = 1280;
/** 玻璃屏幕：4:3，几乎铺满屏幕凹槽（凹槽黑边四周只留 10 到 12 像素），圆角半径。 */
const GLASS = { cx: 800, cy: 560, hw: 608, hh: 456, radius: 48 };
/** 电源指示灯的灯罩。 */
const LED = { cx: 1370, cy: 1082, radius: 13 };

const pixels = new Float32Array(WIDTH * HEIGHT * 3);

const clamp = (value, low = 0, high = 1) => Math.min(high, Math.max(low, value));
const mix = (a, b, t) => a + (b - a) * t;
const rgb = (hex) => [(hex >> 16) & 255, (hex >> 8) & 255, hex & 255];
const mixColor = (from, to, t) => [mix(from[0], to[0], t), mix(from[1], to[1], t), mix(from[2], to[2], t)];

/** 圆角矩形的有符号距离：里面为负，外面为正。 */
function roundedBox(x, y, cx, cy, hw, hh, radius) {
  const qx = Math.abs(x - cx) - (hw - radius);
  const qy = Math.abs(y - cy) - (hh - radius);
  return Math.hypot(Math.max(qx, 0), Math.max(qy, 0)) + Math.min(Math.max(qx, qy), 0) - radius;
}

/** 在包围盒内逐像素画一个形状：distance 给距离，color 给颜色与不透明度，边缘半个像素抗锯齿。 */
function paint(area, distance, color) {
  const left = Math.max(0, Math.floor(area.left));
  const right = Math.min(WIDTH - 1, Math.ceil(area.right));
  const top = Math.max(0, Math.floor(area.top));
  const bottom = Math.min(HEIGHT - 1, Math.ceil(area.bottom));
  for (let y = top; y <= bottom; y += 1) {
    for (let x = left; x <= right; x += 1) {
      const coverage = clamp(0.5 - distance(x + 0.5, y + 0.5));
      if (coverage <= 0) continue;
      const [r, g, b, alpha = 1] = color(x + 0.5, y + 0.5);
      const weight = coverage * alpha;
      const index = (y * WIDTH + x) * 3;
      pixels[index] = mix(pixels[index], r, weight);
      pixels[index + 1] = mix(pixels[index + 1], g, weight);
      pixels[index + 2] = mix(pixels[index + 2], b, weight);
    }
  }
}

/** 画圆角矩形：垂直渐变色。 */
function box(cx, cy, hw, hh, radius, top, bottom) {
  const from = rgb(top);
  const to = rgb(bottom);
  paint(
    { left: cx - hw - 1, right: cx + hw + 1, top: cy - hh - 1, bottom: cy + hh + 1 },
    (x, y) => roundedBox(x, y, cx, cy, hw, hh, radius),
    (x, y) => mixColor(from, to, clamp((y - (cy - hh)) / (2 * hh)))
  );
}

/** 画圆。 */
function disc(cx, cy, radius, hex) {
  const color = rgb(hex);
  paint(
    { left: cx - radius - 1, right: cx + radius + 1, top: cy - radius - 1, bottom: cy + radius + 1 },
    (x, y) => Math.hypot(x - cx, y - cy) - radius,
    () => color
  );
}

// 背景
box(WIDTH / 2, HEIGHT / 2, WIDTH / 2, HEIGHT / 2, 0, 0x0d0d0f, 0x0a0a0b);
// 机身：外沿的高光边，里面是上亮下暗的深灰塑料
box(800, 640, 790, 630, 100, 0x4a4b50, 0x202125);
box(800, 640, 783, 623, 94, 0x2d2e32, 0x17181b);
// 前面板：先画一圈暗边，再画略亮的面
box(800, 640, 740, 592, 70, 0x0f1012, 0x0f1012);
box(800, 640, 737, 589, 68, 0x26272b, 0x1b1c1f);
// 屏幕凹槽：亮边加纯黑的凹槽
box(GLASS.cx, GLASS.cy, 628, 478, 64, 0x35363b, 0x2a2b2f);
box(GLASS.cx, GLASS.cy, 618, 468, 56, 0x050506, 0x050506);
// 玻璃：中间略亮，四周暗
{
  const center = rgb(0x15171c);
  const edge = rgb(0x08090b);
  paint(
    { left: GLASS.cx - GLASS.hw - 1, right: GLASS.cx + GLASS.hw + 1, top: GLASS.cy - GLASS.hh - 1, bottom: GLASS.cy + GLASS.hh + 1 },
    (x, y) => roundedBox(x, y, GLASS.cx, GLASS.cy, GLASS.hw, GLASS.hh, GLASS.radius),
    (x, y) => {
      const distance = Math.hypot((x - GLASS.cx) / GLASS.hw, (y - GLASS.cy) / GLASS.hh) / Math.SQRT2;
      return mixColor(center, edge, clamp(distance) ** 1.5);
    }
  );
}
// 下方的控制条：暗边加凹进去的面
box(800, 1135, 650, 78, 24, 0x2c2d31, 0x1a1b1e);
box(800, 1135, 646, 74, 22, 0x121316, 0x0e0f11);
// 左边的扬声器格栅：一排排细缝，下沿有一条淡淡的亮边
for (let slit = 0; slit < 9; slit += 1) {
  const y = 1096 + slit * 11;
  box(375, y + 1.5, 170, 2, 2, 0x2f3035, 0x2f3035);
  box(375, y, 170, 2, 2, 0x050506, 0x050506);
}
// 中间五个小按键
for (let index = 0; index < 5; index += 1) {
  box(900 + index * 88, 1135, 34, 19, 7, 0x44454a, 0x2a2b2f);
}
// 电源键与它上面的指示灯灯罩
box(1370, 1148, 54, 26, 12, 0x4c4d52, 0x2d2e32);
disc(LED.cx, LED.cy, LED.radius + 7, 0x2b2c30);
disc(LED.cx, LED.cy, LED.radius, 0x0d0e10);

/** PNG 的一个数据块：长度、类型加内容、CRC。 */
function chunk(type, data) {
  const body = Buffer.concat([Buffer.from(type, 'ascii'), data]);
  const length = Buffer.alloc(4);
  length.writeUInt32BE(data.length);
  const checksum = Buffer.alloc(4);
  checksum.writeUInt32BE(crc32(body) >>> 0);
  return Buffer.concat([length, body, checksum]);
}

/** 把画好的图编成 PNG（RGB，每行用 Sub 滤波）。 */
function encodePng() {
  const rowBytes = WIDTH * 3;
  const raw = Buffer.alloc((rowBytes + 1) * HEIGHT);
  for (let y = 0; y < HEIGHT; y += 1) {
    const start = y * (rowBytes + 1);
    raw[start] = 1;
    for (let offset = 0; offset < rowBytes; offset += 1) {
      const value = Math.round(clamp(pixels[y * rowBytes + offset], 0, 255));
      const left = offset >= 3 ? Math.round(clamp(pixels[y * rowBytes + offset - 3], 0, 255)) : 0;
      raw[start + 1 + offset] = (value - left) & 255;
    }
  }
  const header = Buffer.alloc(13);
  header.writeUInt32BE(WIDTH, 0);
  header.writeUInt32BE(HEIGHT, 4);
  header[8] = 8;
  header[9] = 2;
  return Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk('IHDR', header), chunk('IDAT', deflateSync(raw, { level: 9 })), chunk('IEND', Buffer.alloc(0))]);
}

const round = (value) => Math.round(value * 100000) / 100000;
const config = {
  version: 1,
  name: '显像管电视机',
  image: 'image.png',
  screen: {
    x: round((GLASS.cx - GLASS.hw) / WIDTH),
    y: round((GLASS.cy - GLASS.hh) / HEIGHT),
    width: round((2 * GLASS.hw) / WIDTH),
    height: round((2 * GLASS.hh) / HEIGHT),
    radius: round(GLASS.radius / (2 * GLASS.hh)),
    bendX: 0,
    bendY: 0,
    lightStrength: 0.35,
    lightSpread: 0.08
  },
  led: {
    enabled: true,
    shape: 'circle',
    x: round(LED.cx / WIDTH),
    y: round(LED.cy / HEIGHT),
    width: round((2 * LED.radius) / WIDTH),
    height: round((2 * LED.radius) / WIDTH),
    color: 'green'
  }
};

mkdirSync(OUTPUT_DIRECTORY, { recursive: true });
writeFileSync(join(OUTPUT_DIRECTORY, 'image.png'), encodePng());
writeFileSync(join(OUTPUT_DIRECTORY, 'skin.json'), `${JSON.stringify(config, null, 2)}\n`, 'utf8');
console.log(`已生成 ${OUTPUT_DIRECTORY}`);
