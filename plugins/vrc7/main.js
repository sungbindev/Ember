// ------------------------------------------------------------------------
// 名称：main.js
// 说明：Konami VRC7（mapper 85）的寄存器逻辑。
// 作者：sungbin
// 邮箱：sungbin@3578.cn
// 日期：2026-12-30
// 备注：音源寄存器（$9010/$9030）与控制字的静音位交给 vrc7-audio 电路；
//       IRQ 寄存器（$E008/$F000/$F008）交给 vrc-irq 电路，按它的低 2 位译码换算地址。
// ------------------------------------------------------------------------

const CHR_IDS = ['chr-0000', 'chr-0400', 'chr-0800', 'chr-0c00', 'chr-1000', 'chr-1400', 'chr-1800', 'chr-1c00'];

/** 按控制字设镜像、$6000 RAM 允许与音源静音。 */
function updateControl(ctx) {
  const control = ctx.state.control;
  switch (control & 3) {
    case 0: ctx.nametable.set('vertical'); break;
    case 1: ctx.nametable.set('horizontal'); break;
    case 2: ctx.nametable.set('single0'); break;
    default: ctx.nametable.set('single1'); break;
  }
  if ((control & 0x80) !== 0) ctx.window('prg-ram').setBank(0);
  else ctx.window('prg-ram').unmap();
  ctx.circuit('audio').write(0xE000, control);
}

export default {
  reset(ctx) {
    ctx.state.prg0 = 0;
    ctx.state.prg1 = 0;
    ctx.state.prg2 = 0;
    ctx.state.control = 0;
    for (let index = 0; index < 8; index += 1) {
      ctx.state['chr' + index] = 0;
      ctx.window(CHR_IDS[index]).setBank(0);
    }
    ctx.window('prg-8000').setBank(0);
    ctx.window('prg-a000').setBank(1);
    ctx.window('prg-c000').setBank(2);
    ctx.window('prg-e000').setBank(-1);
    updateControl(ctx);
  },
  write(ctx, bus, addr, value) {
    let address = addr;
    if ((address & 0x10) !== 0 && (address & 0xF010) !== 0x9010) address = (address | 0x08) & ~0x10;
    const key = address & 0xF038;
    switch (key) {
      case 0x8000:
        ctx.state.prg0 = value;
        ctx.window('prg-8000').setBank(value & 0x3F);
        return;
      case 0x8008:
        ctx.state.prg1 = value;
        ctx.window('prg-a000').setBank(value & 0x3F);
        return;
      case 0x9000:
        ctx.state.prg2 = value;
        ctx.window('prg-c000').setBank(value & 0x3F);
        return;
      case 0x9010:
      case 0x9030:
        ctx.circuit('audio').write(address, value);
        return;
      case 0xE000:
        ctx.state.control = value;
        updateControl(ctx);
        return;
      case 0xE008:
        ctx.circuit('irq').write(0xF000, value);
        return;
      case 0xF000:
        ctx.circuit('irq').write(0xF001, value);
        return;
      case 0xF008:
        ctx.circuit('irq').write(0xF002, value);
        return;
      default:
        break;
    }
    if (key >= 0xA000 && key <= 0xD008) {
      const index = ((key >> 12) - 0xA) * 2 + ((key >> 3) & 1);
      ctx.state['chr' + index] = value;
      ctx.window(CHR_IDS[index]).setBank(value);
    }
  }
};