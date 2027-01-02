// ------------------------------------------------------------------------
// 名称：main.js
// 说明：Namco 163/175/340（mapper 19、210）的寄存器逻辑。
// 作者：sungbin
// 邮箱：sungbin@3578.cn
// 日期：2026-12-30
// 备注：变体按 mapper 号与子编号在复位时定（19=163，210 子编号 1=175、2=340、其余=163）；
//       波形音源寄存器交给 namco163-audio 电路；15 位递增 IRQ 用 ctx.timer 预测到 $7FFF。
//       图案页号 $E0 以上用主板显存页（ciram 存储区近似），名称表槽映射到图案 ROM 或显存。
// ------------------------------------------------------------------------

const CHR_IDS = ['chr-0000', 'chr-0400', 'chr-0800', 'chr-0c00', 'chr-1000', 'chr-1400', 'chr-1800', 'chr-1c00'];
const RAM_IDS = ['ram-6000', 'ram-6800', 'ram-7000', 'ram-7800'];

/** 设一个 1K 图案页：$E0 以上且允许时用显存页，否则图案 ROM。 */
function setChr(ctx, bank, value) {
  const ntAllowed = bank < 4 ? ctx.state.lowNt === 0 : ctx.state.highNt === 0;
  const window = ctx.window(CHR_IDS[bank]);
  if (ctx.state.variant === 0 && value >= 0xE0 && ntAllowed) window.select('ciram', value & 1);
  else window.select('chr', value);
}

/** RAM 写保护：163 全局位 6 加各块位 0-3（0 可写），175 位 0（1 可写），340 不可写。 */
function updateRam(ctx) {
  const protect = ctx.state.writeProtect;
  for (let block = 0; block < 4; block += 1) {
    let writable = false;
    if (ctx.state.variant === 0) writable = (protect & 0x40) !== 0 && (protect & (1 << block)) === 0;
    else if (ctx.state.variant === 1) writable = (protect & 1) !== 0;
    ctx.window(RAM_IDS[block]).setAccess(writable ? 'rw' : 'r');
  }
}

function armIrq(ctx) {
  ctx.timer.cancel('irq');
  ctx.irq.release();
  const counter = ctx.state.irqLow | (ctx.state.irqHigh << 8);
  if ((counter & 0x8000) !== 0 && (counter & 0x7FFF) !== 0x7FFF) {
    ctx.timer.after('irq', 0x7FFF - (counter & 0x7FFF));
  }
}

export default {
  reset(ctx) {
    if (ctx.header.mapper === 210) {
      ctx.state.variant = ctx.header.variant === 1 ? 1 : (ctx.header.variant === 2 ? 2 : 0);
    } else {
      ctx.state.variant = 0;
    }
    ctx.state.writeProtect = 0;
    ctx.state.lowNt = 0;
    ctx.state.highNt = 0;
    ctx.state.irqLow = 0;
    ctx.state.irqHigh = 0;
    for (let bank = 0; bank < 8; bank += 1) ctx.window(CHR_IDS[bank]).select('chr', 0);
    for (let slot = 0; slot < 4; slot += 1) ctx.nametable.map(slot, 'ciram0', 0);
    ctx.window('prg-8000').setBank(0);
    ctx.window('prg-a000').setBank(0);
    ctx.window('prg-c000').setBank(0);
    ctx.window('prg-e000').setBank(-1);
    updateRam(ctx);
    ctx.timer.cancel('irq');
    ctx.irq.release();
  },
  read(ctx, bus, addr) {
    const key = addr & 0xF800;
    if (key === 0x4800) return ctx.circuit('audio').read(addr);
    if (key === 0x5000) return ctx.state.irqLow;
    if (key === 0x5800) return ctx.state.irqHigh;
    return undefined;
  },
  write(ctx, bus, addr, value) {
    const key = addr & 0xF800;
    switch (key) {
      case 0x4800:
        ctx.circuit('audio').write(addr, value);
        return;
      case 0x5000:
        ctx.state.irqLow = value;
        armIrq(ctx);
        return;
      case 0x5800:
        ctx.state.irqHigh = value;
        armIrq(ctx);
        return;
      case 0xE000:
        ctx.window('prg-8000').setBank(value & 0x3F);
        if (ctx.state.variant === 2) {
          switch ((value >> 6) & 3) {
            case 0: ctx.nametable.set('single0'); break;
            case 1: ctx.nametable.set('vertical'); break;
            case 2: ctx.nametable.set('single1'); break;
            default: ctx.nametable.set('horizontal'); break;
          }
        } else if (ctx.state.variant === 0) {
          ctx.circuit('audio').write(addr, value);
        }
        return;
      case 0xE800:
        ctx.window('prg-a000').setBank(value & 0x3F);
        if (ctx.state.variant === 0) {
          ctx.state.lowNt = (value >> 6) & 1;
          ctx.state.highNt = (value >> 7) & 1;
        }
        return;
      case 0xF000:
        ctx.window('prg-c000').setBank(value & 0x3F);
        return;
      case 0xF800:
        if (ctx.state.variant === 0) {
          ctx.state.writeProtect = value;
          updateRam(ctx);
          ctx.circuit('audio').write(addr, value);
        }
        return;
      default:
        break;
    }
    if (key >= 0x8000 && key <= 0xB800) {
      setChr(ctx, (addr - 0x8000) >> 11, value);
      return;
    }
    if (key >= 0xC000 && key <= 0xD800) {
      const slot = (addr - 0xC000) >> 11;
      if (ctx.state.variant === 1) {
        ctx.state.writeProtect = value;
        updateRam(ctx);
        return;
      }
      if (value >= 0xE0) ctx.nametable.map(slot, 'ciram', value & 1);
      else ctx.nametable.map(slot, 'chr', value);
    }
  },
  onTimer(ctx, name) {
    if (name === 'irq') ctx.irq.assert();
  }
};