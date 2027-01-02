// ------------------------------------------------------------------------
// 名称：main.js
// 说明：Dragon Fighter（mapper 292）的寄存器逻辑。
// 作者：sungbin
// 邮箱：sungbin@3578.cn
// 日期：2026-12-30
// 备注：$8000 以上的写入先交给 MMC3 电路，再按外层寄存器重算各窗口；
//       $6000-$6FFF 偶地址读把主机工作 RAM 的单元取进外层寄存器，读出值为 0。
// ------------------------------------------------------------------------

/** 设置窗口的页：0xFFFE、0xFFFF 表示倒数第 2、第 1 页。 */
function setPage(ctx, id, page) {
  const window = ctx.window(id);
  let bank = page & 0xFFFF;
  if (bank >= 0x8000) bank -= 0x10000;
  if (bank < 0) bank += window.bankCount;
  window.setBank(bank);
}

/** 按电路的 R0-R7、选择位与外层寄存器重算全部窗口。 */
function update(ctx) {
  const circuit = ctx.circuit('mmc3');
  const selector = circuit.get('selector');
  const r6 = circuit.get('r6');
  const r7 = circuit.get('r7');
  const ex0 = ctx.state.ex0;
  const ex1 = ctx.state.ex1;
  const ex2 = ctx.state.ex2;
  // $8000 恒为外层寄存器 0 的低 5 位；其余三个 8K 窗口同 MMC3。
  setPage(ctx, 'prg-8000', ex0 & 0x1F);
  setPage(ctx, 'prg-a000', r7 & 0x3F);
  setPage(ctx, 'prg-c000', selector & 0x40 ? r6 & 0x3F : 0xFFFE);
  setPage(ctx, 'prg-e000', 0xFFFF);
  // 图案：反转位交换两个半区的寄存器来源；左两个 2K 窗口、右一个 4K 窗口。
  const inverted = (selector & 0x80) !== 0;
  const leftPage = inverted ? circuit.get('r2') : circuit.get('r0');
  const midPage = inverted ? circuit.get('r4') : circuit.get('r1');
  ctx.window('chr-0000').setBank(((leftPage >> 1) ^ ex1) & 0xFF);
  ctx.window('chr-0800').setBank(((midPage >> 1) | ((ex2 & 0x40) << 1)) & 0xFF);
  ctx.window('chr-1000').setBank(ex2 & 0x3F);
}

export default {
  reset(ctx, kind) {
    if (kind !== 'power') return;
    ctx.state.ex0 = 0;
    ctx.state.ex1 = 0;
    ctx.state.ex2 = 0;
    update(ctx);
  },
  read(ctx, bus, addr) {
    if ((addr & 1) === 0) {
      if ((ctx.state.ex0 & 0xE0) === 0xC0) {
        const value = ctx.workRam.read(0x6A);
        ctx.state.ex1 = value === undefined ? 0 : value;
      } else {
        const value = ctx.workRam.read(0xFF);
        ctx.state.ex2 = value === undefined ? 0 : value;
      }
      update(ctx);
    }
    return 0;
  },
  write(ctx, bus, addr, value) {
    if (addr < 0x8000) {
      if ((addr & 1) === 0) {
        ctx.state.ex0 = value;
        update(ctx);
      }
      return;
    }
    ctx.circuit('mmc3').write(addr, value);
    update(ctx);
  }
};