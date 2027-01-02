// ------------------------------------------------------------------------
// 名称：main.js
// 说明：VRC6（mapper 24、26）的寄存器逻辑。
// 作者：sungbin
// 邮箱：sungbin@3578.cn
// 日期：2026-12-30
// 备注：音源寄存器交给 vrc6-audio 电路，IRQ 寄存器交给 vrc-irq 电路；
//       26 号（VRC6b）的寄存器地址线 A0/A1 对调。
// ------------------------------------------------------------------------

const CHR_IDS = ['chr-0000', 'chr-0400', 'chr-0800', 'chr-0c00', 'chr-1000', 'chr-1400', 'chr-1800', 'chr-1c00'];

function chrRegs(ctx) {
  return [0, 1, 2, 3, 4, 5, 6, 7].map((index) => ctx.state['chr' + index]);
}

/** 按图案模式算出 8 个 1K 图案页并设窗口。 */
function updateChr(ctx) {
  const regs = chrRegs(ctx);
  const banking = ctx.state.banking;
  const mask = (banking & 0x20) !== 0 ? 0xFE : 0xFF;
  const orMask = (banking & 0x20) !== 0 ? 1 : 0;
  const pages = [];
  switch (banking & 3) {
    case 1:
      for (let k = 0; k < 4; k += 1) {
        pages.push(regs[k] & mask, (regs[k] & mask) | orMask);
      }
      break;
    case 2:
    case 3:
      pages.push(regs[0], regs[1], regs[2], regs[3], regs[4] & mask, (regs[4] & mask) | orMask, regs[5] & mask, (regs[5] & mask) | orMask);
      break;
    default:
      for (let k = 0; k < 8; k += 1) pages.push(regs[k]);
      break;
  }
  for (let index = 0; index < 8; index += 1) ctx.window(CHR_IDS[index]).setBank(pages[index]);
}

/** 名称表：图案 ROM 名称表（模式位 4）或主板显存连法。 */
function updateNametable(ctx) {
  const regs = chrRegs(ctx);
  const banking = ctx.state.banking;
  const mapChr = (slot, page) => ctx.nametable.map(slot, 'chr', page);
  const mapCiram = (slot, page) => ctx.nametable.map(slot, page !== 0 ? 'ciram1' : 'ciram0', 0);
  if ((banking & 0x10) !== 0) {
    switch (banking & 0x2F) {
      case 0x20:
      case 0x27:
        mapChr(0, regs[6] & 0xFE); mapChr(1, (regs[6] & 0xFE) | 1); mapChr(2, regs[7] & 0xFE); mapChr(3, (regs[7] & 0xFE) | 1);
        return;
      case 0x23:
      case 0x24:
        mapChr(0, regs[6] & 0xFE); mapChr(1, regs[7] & 0xFE); mapChr(2, (regs[6] & 0xFE) | 1); mapChr(3, (regs[7] & 0xFE) | 1);
        return;
      case 0x28:
      case 0x2F:
        mapChr(0, regs[6] & 0xFE); mapChr(1, regs[6] & 0xFE); mapChr(2, regs[7] & 0xFE); mapChr(3, regs[7] & 0xFE);
        return;
      case 0x2B:
      case 0x2C:
        mapChr(0, (regs[6] & 0xFE) | 1); mapChr(1, (regs[7] & 0xFE) | 1); mapChr(2, (regs[6] & 0xFE) | 1); mapChr(3, (regs[7] & 0xFE) | 1);
        return;
      default:
        switch (banking & 7) {
          case 1:
          case 5:
            mapChr(0, regs[4]); mapChr(1, regs[5]); mapChr(2, regs[6]); mapChr(3, regs[7]);
            return;
          case 2:
          case 3:
          case 4:
            mapChr(0, regs[6]); mapChr(1, regs[7]); mapChr(2, regs[6]); mapChr(3, regs[7]);
            return;
          default:
            mapChr(0, regs[6]); mapChr(1, regs[6]); mapChr(2, regs[7]); mapChr(3, regs[7]);
            return;
        }
    }
  }
  switch (banking & 0x2F) {
    case 0x20:
    case 0x27:
      ctx.nametable.set('vertical');
      return;
    case 0x23:
    case 0x24:
      ctx.nametable.set('horizontal');
      return;
    case 0x28:
    case 0x2F:
      ctx.nametable.set('single0');
      return;
    case 0x2B:
    case 0x2C:
      ctx.nametable.set('single1');
      return;
    default:
      switch (banking & 7) {
        case 1:
        case 5:
          mapCiram(0, regs[4] & 1); mapCiram(1, regs[5] & 1); mapCiram(2, regs[6] & 1); mapCiram(3, regs[7] & 1);
          return;
        case 2:
        case 3:
        case 4:
          mapCiram(0, regs[6] & 1); mapCiram(1, regs[7] & 1); mapCiram(2, regs[6] & 1); mapCiram(3, regs[7] & 1);
          return;
        default:
          mapCiram(0, regs[6] & 1); mapCiram(1, regs[6] & 1); mapCiram(2, regs[7] & 1); mapCiram(3, regs[7] & 1);
          return;
      }
  }
}

function updateRam(ctx) {
  if ((ctx.state.banking & 0x80) !== 0) ctx.window('prg-ram').setBank(0);
  else ctx.window('prg-ram').unmap();
}

function updatePpu(ctx) {
  updateChr(ctx);
  updateNametable(ctx);
  updateRam(ctx);
}

export default {
  reset(ctx) {
    ctx.state.prg0 = 0;
    ctx.state.prg2 = 0;
    ctx.state.banking = 0;
    for (let index = 0; index < 8; index += 1) ctx.state['chr' + index] = 0;
    ctx.window('prg-8000').setBank(0);
    ctx.window('prg-a000').setBank(1);
    ctx.window('prg-c000').setBank(-2);
    ctx.window('prg-e000').setBank(-1);
    updatePpu(ctx);
  },
  write(ctx, bus, addr, value) {
    let address = addr;
    if (ctx.header.mapper === 26) address = (addr & 0xFFFC) | ((addr & 1) << 1) | ((addr & 2) >> 1);
    const key = address & 0xF003;
    if (key >= 0x8000 && key <= 0x8003) {
      const page = (value & 0x0F) << 1;
      ctx.state.prg0 = value & 0x0F;
      ctx.window('prg-8000').setBank(page);
      ctx.window('prg-a000').setBank(page + 1);
      return;
    }
    if (key >= 0xC000 && key <= 0xC003) {
      ctx.state.prg2 = value & 0x1F;
      ctx.window('prg-c000').setBank(value & 0x1F);
      return;
    }
    if (key >= 0xD000 && key <= 0xD003) {
      ctx.state['chr' + (address & 3)] = value;
      updatePpu(ctx);
      return;
    }
    if (key >= 0xE000 && key <= 0xE003) {
      ctx.state['chr' + (4 + (address & 3))] = value;
      updatePpu(ctx);
      return;
    }
    if (key === 0xB003) {
      ctx.state.banking = value;
      updatePpu(ctx);
      return;
    }
    if (key >= 0xF000 && key <= 0xF002) {
      ctx.circuit('irq').write(address, value);
      return;
    }
    // 其余（$9000-$B002）是音源寄存器。
    ctx.circuit('audio').write(address, value);
  }
};