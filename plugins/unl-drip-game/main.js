// ------------------------------------------------------------------------
// 名称：main.js
// 说明：Drip Game（mapper 284）的寄存器逻辑。
// 作者：sungbin
// 邮箱：sungbin@3578.cn
// 日期：2026-12-30
// 备注：声道、扩展属性与镜像 bank 选择交给 drip 电路；换页、IRQ 与工作 RAM 写允许在这里。
// ------------------------------------------------------------------------

const CHR_IDS = ['chr-0000', 'chr-0800', 'chr-1000', 'chr-1800'];

function updateRam(ctx) {
  ctx.window('prg-ram').setAccess(ctx.state.wramWrite !== 0 ? 'rw' : 'r');
}

function armIrq(ctx, counter) {
  ctx.timer.cancel('irq');
  ctx.irq.release();
  if (ctx.state.irqEnable !== 0 && counter > 0) ctx.timer.after('irq', counter);
}

export default {
  reset(ctx) {
    ctx.state.irqLow = 0;
    ctx.state.irqEnable = 0;
    ctx.state.wramWrite = 0;
    ctx.state.dip = ctx.settings.get('dip') === 'true' || ctx.settings.get('dip') === true ? 1 : 0;
    ctx.window('prg-8000').setBank(0);
    ctx.window('prg-c000').setBank(-1);
    for (let index = 0; index < 4; index += 1) ctx.window(CHR_IDS[index]).setBank(0);
    updateRam(ctx);
    ctx.timer.cancel('irq');
    ctx.irq.release();
  },
  read(ctx, bus, addr) {
    switch (addr & 0x5800) {
      case 0x4800:
        return (ctx.state.dip !== 0 ? 0x80 : 0) | 0x64;
      case 0x5000:
      case 0x5800:
        return ctx.circuit('drip').read(addr);
      default:
        return 0;
    }
  },
  write(ctx, bus, addr, value) {
    if (addr >= 0xC000) {
      ctx.circuit('drip').write(addr, value);
      return;
    }
    if (addr < 0x8000) return;
    switch (addr & 0x800F) {
      case 0x8000:
      case 0x8001:
      case 0x8002:
      case 0x8003:
      case 0x8004:
      case 0x8005:
      case 0x8006:
      case 0x8007:
        ctx.circuit('drip').write(addr, value);
        break;
      case 0x8008:
        ctx.state.irqLow = value;
        break;
      case 0x8009: {
        const counter = ((value & 0x7F) << 8) | ctx.state.irqLow;
        ctx.state.irqEnable = (value >> 7) & 1;
        armIrq(ctx, counter);
        break;
      }
      case 0x800A:
        ctx.circuit('drip').write(addr, value);
        switch (value & 3) {
          case 0: ctx.nametable.set('vertical'); break;
          case 1: ctx.nametable.set('horizontal'); break;
          case 2: ctx.nametable.set('single0'); break;
          default: ctx.nametable.set('single1'); break;
        }
        ctx.state.wramWrite = (value >> 3) & 1;
        updateRam(ctx);
        break;
      case 0x800B:
        ctx.window('prg-8000').setBank(value & 0x0F);
        break;
      case 0x800C:
      case 0x800D:
      case 0x800E:
      case 0x800F:
        ctx.window(CHR_IDS[(addr & 0x800F) - 0x800C]).setBank(value & 0x0F);
        break;
      default:
        break;
    }
  },
  onTimer(ctx, name) {
    if (name !== 'irq') return;
    ctx.irq.assert();
    ctx.state.irqEnable = 0;
  }
};