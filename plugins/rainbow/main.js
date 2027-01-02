// ------------------------------------------------------------------------
// 名称：main.js
// 说明：Rainbow 开发卡（mapper 682）的寄存器逻辑。
// 作者：sungbin
// 邮箱：sungbin@3578.cn
// 日期：2026-12-31
// 备注：显示/IRQ/音源/OAM/向量由 rainbow 电路实现；脚本按电路状态设程序/图案/名称表窗口，
//       处理 FPGA RAM 指针（$415C-$415F）与 $6000 起的闪存/RAM 写入，读 NMI/IRQ 向量时回退到映射内容。
// ------------------------------------------------------------------------

const LOW_IDS = ['prg-6000', 'prg-7000'];
const HIGH_IDS = ['prg-8000', 'prg-9000', 'prg-a000', 'prg-b000', 'prg-c000', 'prg-d000', 'prg-e000', 'prg-f000'];
const CHR_IDS = [];
for (let j = 0; j < 16; j += 1) CHR_IDS.push('chr-' + (j * 0x200).toString(16).padStart(4, '0'));

/** 算出 10 个 4K 程序窗口（2 个 $6000 低页 + 8 个 $8000 高页）各自的存储区与字节偏移。 */
function cpuMap(ctx) {
  const c = ctx.circuit('bank');
  const high = (i) => c.get('high' + i);
  const low = (i) => c.get('low' + i);
  const highMode = c.get('highMode');
  const lowMode = c.get('lowMode');
  const map = [];
  const lowSrc = (b) => { const s = (b >> 14) & 3; return s <= 1 ? 'prg' : (s === 2 ? 'prg-ram' : 'fpga'); };
  if (lowMode === 0) {
    const b = low(0);
    const base = (b & 0x3FFF) * 0x2000;
    map.push({ start: 0x6000, storage: lowSrc(b), offset: base });
    map.push({ start: 0x7000, storage: lowSrc(b), offset: base + 0x1000 });
  } else {
    for (let i = 0; i < 2; i += 1) {
      const b = low(i);
      map.push({ start: 0x6000 + i * 0x1000, storage: lowSrc(b), offset: (b & 0x3FFF) * 0x1000 });
    }
  }
  const highSrc = (b) => ((b & 0x8000) ? 'prg-ram' : 'prg');
  for (let i = 0; i < 8; i += 1) {
    let b;
    let offset;
    if (highMode === 0) { b = high(0); offset = (b & 0x7FFF) * 0x8000 + i * 0x1000; }
    else if (highMode === 1) { b = i < 2 ? high(0) : high(4); offset = (b & 0x7FFF) * 0x4000 + (i % 2) * 0x1000; }
    else if (highMode === 2) { b = i < 2 ? high(0) : (i === 2 ? high(4) : high(6)); offset = (b & 0x7FFF) * (i < 2 ? 0x4000 : 0x2000) + (i < 2 ? i * 0x1000 : 0); }
    else if (highMode === 3) { b = high(2 * i); offset = (b & 0x7FFF) * 0x2000; }
    else { b = high(i); offset = (b & 0x7FFF) * 0x1000; }
    map.push({ start: 0x8000 + i * 0x1000, storage: highSrc(b), offset });
  }
  return map;
}

function updatePrg(ctx) {
  const map = cpuMap(ctx);
  for (let i = 0; i < 2; i += 1) {
    const w = ctx.window(LOW_IDS[i]);
    w.select(map[i].storage, Math.floor(map[i].offset / 0x1000));
    w.setAccess(map[i].storage === 'prg' ? 'r' : 'rw');
  }
  for (let i = 0; i < 8; i += 1) {
    const m = map[2 + i];
    const w = ctx.window(HIGH_IDS[i]);
    w.select(m.storage, Math.floor(m.offset / 0x1000));
    w.setAccess(m.storage === 'prg' ? 'r' : 'rw');
  }
  ctx.window('fpga-5000').setBank(ctx.circuit('bank').get('fpgaRamBank'));
}

function updateChr(ctx) {
  const c = ctx.circuit('bank');
  const chrSource = c.get('chrSource');
  const chrMode = c.get('chrMode');
  if (chrSource === 3) {
    for (let j = 0; j < 16; j += 1) ctx.window(CHR_IDS[j]).unmap();
    return;
  }
  const pageSize = 0x2000 >> chrMode;
  for (let j = 0; j < 16; j += 1) {
    const w = ctx.window(CHR_IDS[j]);
    if (chrSource === 2) {
      w.select('fpga', j & 7);
    } else {
      const start = j * 512;
      const i = Math.floor(start / pageSize);
      const local = start - i * pageSize;
      w.select('chr', c.get('chr' + i) * (pageSize / 512) + local / 512);
    }
    w.setAccess('rw');
  }
}

function updateNametable(ctx) {
  const c = ctx.circuit('bank');
  for (let q = 0; q < 4; q += 1) {
    const src = (c.get('ntct' + q) >> 6) & 3;
    const bank = c.get('nt' + q);
    if (src === 0) ctx.nametable.map(q, (bank & 1) ? 'ciram1' : 'ciram0', 0);
    else if (src === 2) ctx.nametable.map(q, 'fpga', bank & 3);
    else ctx.nametable.map(q, 'chr', bank);
  }
}

function updateAll(ctx) {
  updatePrg(ctx);
  updateChr(ctx);
  updateNametable(ctx);
}

/** $6000 起的写入：落到闪存则发闪存命令，落到 RAM 则写存储区。 */
function routeWrite(ctx, addr, value) {
  const map = cpuMap(ctx);
  for (const m of map) {
    if (addr >= m.start && addr < m.start + 0x1000) {
      const offset = m.offset + (addr - m.start);
      if (m.storage === 'prg') ctx.storage('prg').flashCommand(offset, value);
      else ctx.storage(m.storage).write(offset % ctx.storage(m.storage).size, value);
      return;
    }
  }
}

function isBanking(addr) {
  if (addr === 0x4100 || addr === 0x4115 || addr === 0x4120) return true;
  if (addr >= 0x4106 && addr <= 0x410F) return true;
  if (addr >= 0x4116 && addr <= 0x411F) return true;
  if (addr >= 0x4126 && addr <= 0x412D) return true;
  if (addr >= 0x4130 && addr <= 0x414F) return true;
  return false;
}

export default {
  reset(ctx, kind) {
    if (kind === 'power') {
      ctx.state.fpgaPtr = 0;
      ctx.state.fpgaInc = 0;
    }
    updateAll(ctx);
  },
  write(ctx, bus, addr, value) {
    if (addr >= 0x6000) {
      routeWrite(ctx, addr, value);
      return;
    }
    if (addr === 0x415C) { ctx.state.fpgaPtr = (ctx.state.fpgaPtr & 0xFF) | ((value & 0x1F) << 8); return; }
    if (addr === 0x415D) { ctx.state.fpgaPtr = (ctx.state.fpgaPtr & 0x1F00) | value; return; }
    if (addr === 0x415E) { ctx.state.fpgaInc = value; return; }
    if (addr === 0x415F) {
      ctx.storage('fpga').write(ctx.state.fpgaPtr, value);
      ctx.state.fpgaPtr = (ctx.state.fpgaPtr + ctx.state.fpgaInc) & 0x1FFF;
      return;
    }
    ctx.circuit('bank').write(addr, value);
    if (isBanking(addr)) updateAll(ctx);
  },
  read(ctx, bus, addr) {
    if (addr === 0x415F) {
      const value = ctx.storage('fpga').read(ctx.state.fpgaPtr);
      ctx.state.fpgaPtr = (ctx.state.fpgaPtr + ctx.state.fpgaInc) & 0x1FFF;
      return value;
    }
    const value = ctx.circuit('bank').read(addr);
    if (value !== undefined) return value;
    if (addr >= 0xFFFA) return ctx.peek(addr);
    return undefined;
  }
};