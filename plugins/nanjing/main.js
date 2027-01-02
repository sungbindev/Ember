// ------------------------------------------------------------------------
// 名称：main.js
// 说明：南京板（mapper 163）的寄存器逻辑。
// 作者：sungbin
// 邮箱：sungbin@3578.cn
// 日期：2026-12-30
// 备注：扫描线自动切图案页用宿主的画面定时（ctx.timer.atVideo）：
//       每次到期后登记下一帧的同一时刻，触发时按 r0 位 7 决定是否切页。
// ------------------------------------------------------------------------

/** 32K 程序页 = r0 低 4 位 | r2 低 4 位 << 4。 */
function updatePrg(ctx) {
  ctx.window('prg').setBank((ctx.state.r0 & 0x0F) | ((ctx.state.r2 & 0x0F) << 4));
}

/** 两个 4K 图案区切到同一页。 */
function setChr(ctx, page) {
  ctx.window('chr-0000').setBank(page);
  ctx.window('chr-1000').setBank(page);
}

/** 登记下一帧的扫描线定时（127 行与 239 行的点 257）。 */
function schedule(ctx) {
  ctx.timer.atVideo('line127', 127, 257);
  ctx.timer.atVideo('line239', 239, 257);
}

export default {
  reset(ctx) {
    ctx.state.r0 = 0;
    ctx.state.r1 = 0;
    ctx.state.r2 = 0;
    ctx.state.r3 = 0;
    ctx.state.r4 = 0;
    ctx.state.toggle = 1;
    ctx.window('prg').setBank(0);
    setChr(ctx, 0);
    schedule(ctx);
  },
  write(ctx, bus, addr, value) {
    if (addr === 0x5101) {
      if (ctx.state.r4 !== 0 && value === 0) ctx.state.toggle ^= 1;
      ctx.state.r4 = value;
      return;
    }
    if (addr === 0x5100 && value === 6) {
      ctx.window('prg').setBank(3);
      return;
    }
    switch (addr & 0x7300) {
      case 0x5000:
        ctx.state.r0 = value;
        if ((value & 0x80) === 0 && ctx.ppu.scanline < 128) {
          ctx.window('chr-0000').setBank(0);
          ctx.window('chr-1000').setBank(1);
        }
        updatePrg(ctx);
        break;
      case 0x5100:
        ctx.state.r1 = value;
        if (value === 6) ctx.window('prg').setBank(3);
        break;
      case 0x5200:
        ctx.state.r2 = value;
        updatePrg(ctx);
        break;
      case 0x5300:
        ctx.state.r3 = value;
        break;
    }
  },
  read(ctx, bus, addr) {
    switch (addr & 0x7700) {
      case 0x5100:
        return (ctx.state.r3 | ctx.state.r1 | ctx.state.r0 | (ctx.state.r2 ^ 0xFF)) & 0xFF;
      case 0x5500:
        return ctx.state.toggle !== 0 ? (ctx.state.r3 | ctx.state.r0) & 0xFF : 0;
      default:
        return 4;
    }
  },
  onTimer(ctx, name) {
    if ((ctx.state.r0 & 0x80) !== 0) setChr(ctx, name === 'line127' ? 1 : 0);
    ctx.timer.atVideo(name, name === 'line127' ? 127 : 239, 257);
  }
};