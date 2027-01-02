// ------------------------------------------------------------------------
// 名称：main.js
// 说明：UNROM 512的寄存器逻辑。
// 作者：sungbin
// 邮箱：sungbin@3578.cn
// 日期：2026-11-17
// 备注：总线冲突按子 mapper 决定（子 mapper 0 且不带电池、或子 mapper 2 时有）；
//       带电池时 $8000-$BFFF 的写入交给闪存（SST39SF040 命令序列，厂商 ID 读由宿主处理），
//       芯片内偏移 = 当前 16K 页 << 14 | 地址低 14 位。
// ------------------------------------------------------------------------

let enableMirroringBit = false;

export default {
  reset(ctx, kind) {
    const header = ctx.header;
    ctx.busConflict.set((header.variant === 0 && !header.battery) || header.variant === 2);
    if (kind !== 'power') return;
    enableMirroringBit = header.variant === 3;
    if (enableMirroringBit) ctx.nametable.set('vertical');
    ctx.state.prgBank = 0;
    ctx.window('prg-8000-16k').setBank(0);
    ctx.window('prg-c000-16k').setBank(ctx.window('prg-c000-16k').bankCount - 1);
    ctx.window('chr-0000').setBank(0);
  },
  write(ctx, bus, addr, value) {
    const header = ctx.header;
    if (header.battery && addr < 0xC000) {
      ctx.storage('prg').flashCommand((ctx.state.prgBank << 14) | (addr & 0x3FFF), value);
      return;
    }
    if (header.variant === 4 && addr < 0xC000) return;
    ctx.state.prgBank = value & 0x1F;
    ctx.window('prg-8000-16k').setBank(value & 0x1F);
    ctx.window('chr-0000').setBank((value >> 5) & 0x03);
    if (enableMirroringBit) ctx.nametable.set(value & 0x80 ? 'vertical' : 'horizontal');
  }
};
