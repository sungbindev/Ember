// ------------------------------------------------------------------------
// 名称：main.js
// 说明：JY Company ASIC（mapper 90、209、211）的寄存器逻辑。
// 作者：sungbin
// 邮箱：sungbin@3578.cn
// 日期：2026-12-30
// 备注：IRQ 计数器（$C000-$C007）交给主机的 jy-irq 电路；
//       209 号的图案锁存由宿主的显存观察（videoWatch）通知；
//       名称表逐槽控制用 custom 名称表映射，映射到图案 ROM 的槽写入被丢弃。
// ------------------------------------------------------------------------

const PRG_IDS = ['prg-8000', 'prg-a000', 'prg-c000', 'prg-e000'];
const CHR_IDS = ['chr-0000', 'chr-0400', 'chr-0800', 'chr-0c00', 'chr-1000', 'chr-1400', 'chr-1800', 'chr-1c00'];

/** 程序模式 3 的页号位序反转（位 0 与 6、1 与 5、2 与 4 对调）。 */
function invertPrgBits(value, invert) {
  if (!invert) return value;
  return ((value & 0x01) << 6) | ((value & 0x02) << 4) | ((value & 0x04) << 2) | ((value & 0x10) >> 2) | ((value & 0x20) >> 4) | ((value & 0x40) >> 6);
}

/** 设置窗口的页：0xFFFE、0xFFFF 等负数写法表示倒数第 n 页。 */
function setPage(ctx, id, page) {
  const window = ctx.window(id);
  let bank = page & 0xFFFF;
  if (bank >= 0x8000) bank -= 0x10000;
  if (bank < 0) bank += window.bankCount;
  window.setBank(bank);
}

function updatePrg(ctx) {
  const mode = ctx.state.prgMode;
  const invert = (mode & 3) === 3;
  const regs = [0, 1, 2, 3].map((index) => invertPrgBits(ctx.state['prg' + index], invert));
  switch (mode & 3) {
    case 0: {
      const base = (mode & 4) !== 0 ? regs[3] * 4 : -4;
      for (let index = 0; index < 4; index += 1) setPage(ctx, PRG_IDS[index], base + index);
      if (ctx.state.enable6000 !== 0) setPage(ctx, 'prg-6000', regs[3] * 4 + 3);
      break;
    }
    case 1: {
      setPage(ctx, PRG_IDS[0], regs[1] * 2);
      setPage(ctx, PRG_IDS[1], regs[1] * 2 + 1);
      const base = (mode & 4) !== 0 ? regs[3] * 2 : -2;
      setPage(ctx, PRG_IDS[2], base);
      setPage(ctx, PRG_IDS[3], base + 1);
      if (ctx.state.enable6000 !== 0) setPage(ctx, 'prg-6000', regs[3] * 2 + 1);
      break;
    }
    default:
      setPage(ctx, PRG_IDS[0], regs[0]);
      setPage(ctx, PRG_IDS[1], regs[1]);
      setPage(ctx, PRG_IDS[2], regs[2]);
      setPage(ctx, PRG_IDS[3], (mode & 4) !== 0 ? regs[3] : -1);
      if (ctx.state.enable6000 !== 0) setPage(ctx, 'prg-6000', regs[3]);
      break;
  }
  if (ctx.state.enable6000 === 0) ctx.window('prg-6000').unmap();
}

/** 图案页寄存器的 16 位值（块模式时低位加块号，高位按模式截断）。 */
function chrReg(ctx, index) {
  let slot = index;
  if (ctx.state.chrMode >= 2 && ctx.state.mirrorChr !== 0 && (slot === 2 || slot === 3)) slot -= 2;
  const low = ctx.state['chrLo' + slot];
  if (ctx.state.blockMode !== 0) {
    const masks = [0x1F, 0x3F, 0x7F, 0xFF];
    const shifts = [5, 6, 7, 8];
    const mode = ctx.state.chrMode;
    return (low & masks[mode]) | (ctx.state.block << shifts[mode]);
  }
  return low | (ctx.state['chrHi' + slot] << 8);
}

function updateChr(ctx) {
  const regs = [0, 1, 2, 3, 4, 5, 6, 7].map((index) => chrReg(ctx, index));
  switch (ctx.state.chrMode) {
    case 0:
      for (let index = 0; index < 8; index += 1) setPage(ctx, CHR_IDS[index], regs[0] * 8 + index);
      break;
    case 1:
      for (let index = 0; index < 4; index += 1) {
        setPage(ctx, CHR_IDS[index], regs[ctx.state.latch0] * 4 + index);
        setPage(ctx, CHR_IDS[index + 4], regs[ctx.state.latch1] * 4 + index);
      }
      break;
    case 2:
      for (let pair = 0; pair < 4; pair += 1) {
        setPage(ctx, CHR_IDS[pair * 2], regs[pair * 2] * 2);
        setPage(ctx, CHR_IDS[pair * 2 + 1], regs[pair * 2] * 2 + 1);
      }
      break;
    default:
      for (let index = 0; index < 8; index += 1) setPage(ctx, CHR_IDS[index], regs[index]);
      break;
  }
}

/** 名称表：211 恒用逐槽控制，90 恒不用，209 按 $D000 位 5。 */
function updateNametable(ctx) {
  const mapper = ctx.header.mapper;
  const advanced = mapper === 211 || (mapper !== 90 && ctx.state.advanced !== 0);
  if (advanced) {
    for (let slot = 0; slot < 4; slot += 1) {
      const low = ctx.state['ntLo' + slot];
      if (ctx.state.disableNtRam !== 0 || (low & 0x80) !== (ctx.state.ntRamSelect & 0x80)) {
        ctx.nametable.map(slot, 'chr', low | (ctx.state['ntHi' + slot] << 8));
      } else {
        ctx.nametable.map(slot, (low & 1) !== 0 ? 'ciram1' : 'ciram0', 0);
      }
    }
    return;
  }
  switch (ctx.state.mirroringReg) {
    case 1:
      ctx.nametable.set('horizontal');
      break;
    case 2:
      ctx.nametable.set('single0');
      break;
    case 3:
      ctx.nametable.set('single1');
      break;
    default:
      ctx.nametable.set('vertical');
      break;
  }
}

function update(ctx) {
  updatePrg(ctx);
  updateChr(ctx);
  updateNametable(ctx);
}

export default {
  reset(ctx) {
    for (let index = 0; index < 4; index += 1) ctx.state['prg' + index] = 0;
    for (let index = 0; index < 8; index += 1) {
      ctx.state['chrLo' + index] = 0;
      ctx.state['chrHi' + index] = 0;
    }
    for (let slot = 0; slot < 4; slot += 1) {
      ctx.state['ntLo' + slot] = 0;
      ctx.state['ntHi' + slot] = 0;
    }
    ctx.state.latch0 = 0;
    ctx.state.latch1 = 4;
    ctx.state.prgMode = 0;
    ctx.state.chrMode = 0;
    ctx.state.blockMode = 0;
    ctx.state.block = 0;
    ctx.state.mirrorChr = 0;
    ctx.state.mirroringReg = 0;
    ctx.state.advanced = 0;
    ctx.state.disableNtRam = 0;
    ctx.state.ntRamSelect = 0;
    ctx.state.enable6000 = 0;
    ctx.state.mul1 = 0;
    ctx.state.mul2 = 0;
    ctx.state.regRam = 0;
    update(ctx);
  },
  read(ctx, bus, addr) {
    switch (addr & 0xF803) {
      case 0x5000:
        return 0;
      case 0x5800:
        return (ctx.state.mul1 * ctx.state.mul2) & 0xFF;
      case 0x5801:
        return ((ctx.state.mul1 * ctx.state.mul2) >> 8) & 0xFF;
      case 0x5803:
        return ctx.state.regRam;
      default:
        return undefined;
    }
  },
  write(ctx, bus, addr, value) {
    if (addr < 0x8000) {
      switch (addr & 0xF803) {
        case 0x5800:
          ctx.state.mul1 = value;
          break;
        case 0x5801:
          ctx.state.mul2 = value;
          break;
        case 0x5803:
          ctx.state.regRam = value;
          break;
      }
      return;
    }
    const key = addr & 0xF007;
    if (key >= 0x8000 && key <= 0x8007) {
      ctx.state['prg' + (addr & 3)] = value & 0x7F;
    } else if (key >= 0x9000 && key <= 0x9007) {
      ctx.state['chrLo' + (addr & 7)] = value;
    } else if (key >= 0xA000 && key <= 0xA007) {
      ctx.state['chrHi' + (addr & 7)] = value;
    } else if (key >= 0xB000 && key <= 0xB003) {
      ctx.state['ntLo' + (addr & 3)] = value;
    } else if (key >= 0xB004 && key <= 0xB007) {
      ctx.state['ntHi' + (addr & 3)] = value;
    } else if (key >= 0xC000 && key <= 0xC007) {
      ctx.circuit('irq').write(addr, value);
      return;
    } else {
      switch (key) {
        case 0xD000:
          ctx.state.prgMode = value & 7;
          ctx.state.chrMode = (value >> 3) & 3;
          ctx.state.advanced = (value >> 5) & 1;
          ctx.state.disableNtRam = (value >> 6) & 1;
          ctx.state.enable6000 = (value >> 7) & 1;
          break;
        case 0xD001:
          ctx.state.mirroringReg = value & 3;
          break;
        case 0xD002:
          ctx.state.ntRamSelect = value & 0x80;
          break;
        case 0xD003:
          ctx.state.mirrorChr = (value >> 7) & 1;
          ctx.state.blockMode = (value & 0x20) === 0 ? 1 : 0;
          ctx.state.block = ((value & 0x18) >> 2) | (value & 1);
          break;
      }
    }
    update(ctx);
  },
  onVideo(ctx, id, addr) {
    if (ctx.header.mapper !== 209) return;
    ctx.state['latch' + ((addr >> 12) & 1)] = (addr >> 4) & (((addr >> 10) & 4) | 2);
    updateChr(ctx);
  }
};