// ------------------------------------------------------------------------
// 名称：main.js
// 说明：Oeka Kids Tablet（mapper 96）的寄存器逻辑。
// 作者：sungbin
// 邮箱：sungbin@3578.cn
// 日期：2026-12-30
// 备注：内层图案页由宿主的显存观察（videoWatch）在进入名称表区时通知。
// ------------------------------------------------------------------------

/** 按外层位与内层页重设两个 4K 图案窗口。 */
function updateChr(ctx) {
  ctx.window('chr-0000').setBank(ctx.state.outer | ctx.state.inner);
  ctx.window('chr-1000').setBank(ctx.state.outer | 3);
}

export default {
  reset(ctx, kind) {
    if (kind !== 'power') return;
    ctx.state.outer = 0;
    ctx.state.inner = 0;
    ctx.window('prg').setBank(0);
    updateChr(ctx);
  },
  write(ctx, bus, addr, value) {
    ctx.window('prg').setBank(value & 3);
    ctx.state.outer = value & 4;
    updateChr(ctx);
  },
  onVideo(ctx, id, addr) {
    ctx.state.inner = (addr >> 8) & 3;
    updateChr(ctx);
  }
};