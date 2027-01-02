// ------------------------------------------------------------------------
// 名称：main.js
// 说明：BMC 70-in-1（mapper 236）的寄存器逻辑。
// 作者：sungbin
// 邮箱：sungbin@3578.cn
// 日期：2026-12-30
// 备注：模式 1 读 ROM 的地址低 4 位被 DIP 替换，由清单的窗口 remap 原生执行；
//       复位（上电与软）清模式与外层块，内层页与图案页保持。
// ------------------------------------------------------------------------

/** 按模式、外层块与内层页重设两个 16K 程序窗口与图案页。 */
function update(ctx) {
  const outer = ctx.state.outer;
  const prg = ctx.state.prg;
  const low = ctx.window('prg-8000');
  const high = ctx.window('prg-c000');
  switch (ctx.state.mode) {
    case 0x20: {
      const base = (outer | prg) & 0xFE;
      low.setBank(base);
      high.setBank(base + 1);
      break;
    }
    case 0x30:
      low.setBank(outer | prg);
      high.setBank(outer | prg);
      break;
    default:
      low.setBank(outer | prg);
      high.setBank(outer | 7);
      break;
  }
  if (ctx.header.chrSize !== 0) ctx.window('chr').setBank(ctx.state.chrReg);
}

export default {
  reset(ctx, kind) {
    ctx.state.mode = 0;
    ctx.state.outer = 0;
    if (kind === 'power') {
      ctx.state.prg = 0;
      ctx.state.chrReg = 0;
      ctx.state.dip = Number.parseInt(ctx.settings.get('dip'), 10) & 0x0F;
    }
    update(ctx);
  },
  write(ctx, bus, addr) {
    if ((addr & 0x4000) !== 0) {
      ctx.state.mode = addr & 0x30;
      ctx.state.prg = addr & 0x07;
    } else {
      ctx.nametable.set((addr & 0x20) !== 0 ? 'horizontal' : 'vertical');
      if (ctx.header.chrSize === 0) {
        ctx.state.outer = (addr & 0x03) << 3;
      } else {
        ctx.state.chrReg = addr & 0x07;
      }
    }
    update(ctx);
  }
};