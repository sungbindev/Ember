// ------------------------------------------------------------------------
// 名称：main.js
// 说明：Dance 2000（mapper 518）的寄存器逻辑。
// 作者：sungbin
// 邮箱：sungbin@3578.cn
// 日期：2026-12-30
// 备注：程序页寄存器位 6 为 1 时取消两个程序窗口的映射（读到开放总线）；
//       名称表位 11 变化切图案页由宿主的显存观察（videoWatch）通知。
// ------------------------------------------------------------------------

/** 按程序页寄存器与模式重设程序窗口与镜像。 */
function update(ctx) {
  const prg = ctx.state.prgReg;
  const mode = ctx.state.mode;
  const low = ctx.window('prg-8000');
  const high = ctx.window('prg-c000');
  if ((prg & 0x40) !== 0) {
    low.unmap();
    high.unmap();
  } else if ((mode & 4) !== 0) {
    const base = (prg & 7) << 1;
    low.setBank(base);
    high.setBank(base + 1);
  } else {
    low.setBank(prg & 0x0F);
    high.setBank(0);
  }
  ctx.nametable.set((mode & 1) !== 0 ? 'horizontal' : 'vertical');
}

export default {
  reset(ctx, kind) {
    if (kind !== 'power') return;
    ctx.state.prgReg = 0;
    ctx.state.mode = 0;
    ctx.window('chr-0000').setBank(0);
    ctx.window('chr-1000').setBank(1);
    update(ctx);
  },
  write(ctx, bus, addr, value) {
    if (addr === 0x5000) {
      ctx.state.prgReg = value;
      update(ctx);
    } else if (addr === 0x5200) {
      ctx.state.mode = value;
      if ((value & 2) === 0) ctx.window('chr-0000').setBank(0);
      if ((value & 4) !== 0) update(ctx);
    }
  },
  onVideo(ctx, id, addr) {
    ctx.window('chr-0000').setBank((addr >> 11) & 1);
  }
};