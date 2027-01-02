// ------------------------------------------------------------------------
// 名称：main.js
// 说明：Nintendo MMC5（mapper 5）的寄存器逻辑。
// 作者：sungbin
// 邮箱：sungbin@3578.cn
// 日期：2026-12-31
// 备注：换页/IRQ/显示/扩展 RAM 由 mmc5 电路实现，音源由 mmc5-audio 电路实现；
//       脚本按电路的状态设程序窗口（模式与 ROM/RAM 选择）与名称表映射。
//       MMC5 没有复位引脚：软复位保持寄存器，上电由电路回到默认（$5100=3、$5117=$FF）。
// ------------------------------------------------------------------------

const PRG_IDS = ['prg-8000', 'prg-a000', 'prg-c000', 'prg-e000'];

/** $5113+index 的页寄存器落到哪块存储、哪一页、可不可写（位 7 选 ROM/RAM；$5113 恒 RAM、$5117 恒 ROM）。 */
function prgInfo(ctx, index) {
  const value = ctx.circuit('bank').get('prg' + index);
  if (!(((value & 0x80) === 0 && index !== 4) || index === 0)) {
    return { storage: 'prg', bank: value & 0x7F, writable: false, present: true };
  }
  const writable = ctx.circuit('bank').get('protect1') === 2 && ctx.circuit('bank').get('protect2') === 1;
  if (ctx.header.nes20) {
    const size = (ctx.header.prgRamSize || 0) + (ctx.header.prgNvramSize || 0);
    if (size >= 65536) return { storage: 'prg-ram', bank: value & 0x0F, writable, present: true };
    const bank = value & 7;
    return { storage: 'prg-ram', bank, writable, present: size === 16384 || bank < 4 };
  }
  return { storage: 'prg-ram', bank: value & 0x0F, writable, present: true };
}

function setWindow(ctx, id, info) {
  const window = ctx.window(id);
  if (!info.present) {
    window.unmap();
    return;
  }
  window.select(info.storage, info.bank);
  window.setAccess(info.writable ? 'rw' : 'r');
}

function setRom(ctx, index, page) {
  const window = ctx.window(PRG_IDS[index]);
  window.select('prg', page);
  window.setAccess('r');
}

/** 按程序页模式设 4 个 8K 窗口与 $6000 的 RAM 窗口。 */
function updatePrg(ctx) {
  const mode = ctx.circuit('bank').get('prgMode');
  const prg2 = ctx.circuit('bank').get('prg2');
  const prg4 = ctx.circuit('bank').get('prg4');
  if (mode === 0) {
    const page = prg4 & 0x7C;
    for (let index = 0; index < 4; index += 1) setRom(ctx, index, page + index);
  } else if (mode === 1) {
    const low = prg2 & 0xFE;
    const high = prg4 & 0x7E;
    setRom(ctx, 0, low);
    setRom(ctx, 1, low + 1);
    setRom(ctx, 2, high);
    setRom(ctx, 3, high + 1);
  } else if (mode === 2) {
    const low = prg2 & 0xFE;
    setRom(ctx, 0, low);
    setRom(ctx, 1, low + 1);
    setWindow(ctx, PRG_IDS[2], prgInfo(ctx, 3));
    setWindow(ctx, PRG_IDS[3], prgInfo(ctx, 4));
  } else {
    for (let index = 0; index < 4; index += 1) setWindow(ctx, PRG_IDS[index], prgInfo(ctx, index + 1));
  }
  setWindow(ctx, 'prg-6000', prgInfo(ctx, 0));
}

/** 名称表映射：每象限选主板显存页；扩展 RAM/填充象限的读写由电路拦截。 */
function updateNametable(ctx) {
  const mapping = ctx.circuit('bank').get('ntMapping');
  for (let quadrant = 0; quadrant < 4; quadrant += 1) {
    const source = (mapping >> (quadrant * 2)) & 3;
    ctx.nametable.map(quadrant, source === 1 ? 'ciram1' : 'ciram0', 0);
  }
}

/** $E000-$FFFF 当前的 ROM 页（$5117 恒 ROM），读 NMI 向量时取它下面的字节。 */
function lastPage(ctx) {
  const mode = ctx.circuit('bank').get('prgMode');
  const prg4 = ctx.circuit('bank').get('prg4');
  if (mode === 0) return (prg4 & 0x7C) + 3;
  if (mode === 1) return (prg4 & 0x7E) + 1;
  return prg4 & 0x7F;
}

export default {
  reset(ctx, kind) {
    if (kind !== 'power') return;
    updatePrg(ctx);
    updateNametable(ctx);
  },
  write(ctx, bus, addr, value) {
    if (addr <= 0x5015) {
      ctx.circuit('audio').write(addr, value);
      return;
    }
    ctx.circuit('bank').write(addr, value);
    if (addr === 0x5105) {
      updateNametable(ctx);
      return;
    }
    if (addr === 0x5100 || addr === 0x5102 || addr === 0x5103 || (addr >= 0x5113 && addr <= 0x5117)) updatePrg(ctx);
  },
  read(ctx, bus, addr) {
    if (addr === 0x5010 || addr === 0x5015) {
      const value = ctx.circuit('audio').read(addr);
      return addr === 0x5015 ? { value, mask: 3 } : value;
    }
    if (addr === 0x5204) return { value: ctx.circuit('bank').read(addr), mask: 0xC0 };
    if (addr === 0x5205 || addr === 0x5206) return ctx.circuit('bank').read(addr);
    if (addr >= 0x5C00 && addr <= 0x5FFF) return ctx.circuit('bank').read(addr);
    if (addr === 0xFFFA || addr === 0xFFFB) {
      ctx.circuit('bank').read(addr);
      const banks = Math.max(1, Math.floor(ctx.header.prgSize / 8192));
      const offset = (lastPage(ctx) % banks) * 8192 + (addr & 0x1FFF);
      return ctx.storage('prg').read(offset % ctx.header.prgSize);
    }
    return undefined;
  }
};