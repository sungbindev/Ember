// ------------------------------------------------------------------------
// 名称：main.js
// 说明：Sunsoft FME-7（mapper 69）的寄存器逻辑。
// 作者：sungbin
// 邮箱：sungbin@3578.cn
// 日期：2026-12-30
// 备注：5B 音源寄存器（$C000/$E000）交给 sunsoft-5b 电路；
//       16 位递减 IRQ 计数器用 ctx.timer 预测到 0xFFFF 的周期（每 CPU 周期减 1）。
// ------------------------------------------------------------------------

const CHR_IDS = ['chr-0000', 'chr-0400', 'chr-0800', 'chr-0c00', 'chr-1000', 'chr-1400', 'chr-1800', 'chr-1c00'];
const PRG_IDS = ['prg-8000', 'prg-a000', 'prg-c000'];

/** 按命令 8 设 $6000 窗口：位 6 选 RAM 或程序 ROM，位 7 写允许。 */
function updateRam(ctx) {
  const value = ctx.state.ram;
  const window = ctx.window('prg-6000');
  if ((value & 0x40) !== 0) {
    window.select('prg-ram', value & 0x3F);
    window.setAccess((value & 0x80) !== 0 ? 'rw' : 'r');
  } else {
    window.select('prg', value & 0x3F);
    window.setAccess('r');
  }
}

/** 重新预测 IRQ：计数允许时装入计数器并登记到 0xFFFF 的计时。 */
function armIrq(ctx) {
  ctx.timer.cancel('irq');
  ctx.irq.release();
  if (ctx.state.irqCount !== 0) {
    const counter = ctx.state.irqLow | (ctx.state.irqHigh << 8);
    ctx.timer.after('irq', counter + 1);
  }
}

export default {
  reset(ctx) {
    ctx.state.command = 0;
    ctx.state.ram = 0;
    ctx.state.irqEnable = 0;
    ctx.state.irqCount = 0;
    ctx.state.irqLow = 0;
    ctx.state.irqHigh = 0;
    for (let index = 0; index < 8; index += 1) ctx.window(CHR_IDS[index]).setBank(0);
    for (let index = 0; index < 3; index += 1) ctx.window(PRG_IDS[index]).setBank(0);
    ctx.window('prg-e000').setBank(-1);
    updateRam(ctx);
    ctx.timer.cancel('irq');
    ctx.irq.release();
  },
  write(ctx, bus, addr, value) {
    const region = addr & 0xE000;
    if (region === 0x8000) {
      ctx.state.command = value & 0x0F;
      return;
    }
    if (region === 0xC000 || region === 0xE000) {
      ctx.circuit('audio').write(addr, value);
      return;
    }
    if (region !== 0xA000) return;
    const command = ctx.state.command;
    if (command <= 7) {
      ctx.window(CHR_IDS[command]).setBank(value);
      return;
    }
    switch (command) {
      case 8:
        ctx.state.ram = value;
        updateRam(ctx);
        break;
      case 9:
      case 10:
      case 11:
        ctx.window(PRG_IDS[command - 9]).setBank(value & 0x3F);
        break;
      case 12:
        switch (value & 3) {
          case 0: ctx.nametable.set('vertical'); break;
          case 1: ctx.nametable.set('horizontal'); break;
          case 2: ctx.nametable.set('single0'); break;
          default: ctx.nametable.set('single1'); break;
        }
        break;
      case 13:
        ctx.state.irqEnable = value & 1;
        ctx.state.irqCount = (value >> 7) & 1;
        armIrq(ctx);
        break;
      case 14:
        ctx.state.irqLow = value;
        armIrq(ctx);
        break;
      default:
        ctx.state.irqHigh = value;
        armIrq(ctx);
        break;
    }
  },
  onTimer(ctx, name) {
    if (name !== 'irq') return;
    if (ctx.state.irqEnable !== 0) ctx.irq.assert();
  }
};