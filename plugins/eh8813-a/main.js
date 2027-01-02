// ------------------------------------------------------------------------
// 名称：main.js
// 说明：EH8813-A（mapper 519）的寄存器逻辑。
// 作者：sungbin
// 邮箱：sungbin@3578.cn
// 日期：2026-12-30
// 备注：读地址低 4 位被 DIP 替换由清单的窗口 remap 原生执行。
// ------------------------------------------------------------------------

export default {
  reset(ctx, kind) {
    if (kind === 'power') ctx.state.dip = Number.parseInt(ctx.settings.get('dip'), 10) & 0x0F;
    ctx.state.alter = 0;
    ctx.window('prg-8000').setBank(0);
    ctx.window('prg-c000').setBank(1);
    ctx.window('chr').setBank(0);
  },
  write(ctx, bus, addr, value) {
    if ((addr & 0x0100) !== 0) return;
    ctx.state.alter = (addr >> 6) & 1;
    if ((addr & 0x80) !== 0) {
      ctx.window('prg-8000').setBank(addr & 7);
      ctx.window('prg-c000').setBank(addr & 7);
    } else {
      const base = addr & 6;
      ctx.window('prg-8000').setBank(base);
      ctx.window('prg-c000').setBank(base + 1);
    }
    ctx.window('chr').setBank(value & 0x0F);
  }
};