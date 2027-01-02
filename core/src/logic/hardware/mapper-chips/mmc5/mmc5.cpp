/*
 * ------------------------------------------------------------------------
 * 名称：mmc5.cpp
 * 说明：MMC5 电路的实现，行为见 mmc5.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-31
 * ------------------------------------------------------------------------
 */

#include "logic/hardware/mapper-chips/mmc5/mmc5.hpp"

namespace ember::logic::hardware::mapper_chips {

namespace {

/** $5120-$5127（背景/8x8 精灵组）在图案模式 2 下四个 2K 单元用的寄存器。 */
constexpr std::array<unsigned, 4> CHR_PAIRS_A{1, 3, 5, 7};
/** $5128-$512B（8x16 精灵组）在图案模式 2 下的寄存器（只有两个 2K 页，重复用）。 */
constexpr std::array<unsigned, 4> CHR_PAIRS_B{9, 11, 9, 11};

}  // namespace

Mmc5::Mmc5(contracts::hardware::IrqLine& irq) : irq_(irq), source_(irq.addSource()) {}

void Mmc5::reset() {
  prgMode_ = 0;
  prgBanks_.fill(0);
  protect1_ = 0;
  protect2_ = 0;
  chrMode_ = 0;
  chrUpper_ = 0;
  chrBanks_.fill(0);
  lastChrReg_ = 0;
  prevChrA_ = false;
  appliedChr_.fill(0);
  bankChange_ = false;
  ntMapping_ = 0;
  exRamMode_ = 0;
  fillTile_ = 0;
  fillColor_ = 0;
  /* 扩展 RAM 带电池，上电保持内容（存档文件在装配时读入）。 */
  splitEnabled_ = false;
  splitRightSide_ = false;
  splitDelimiter_ = 0;
  splitScroll_ = 0;
  splitBank_ = 0;
  splitInRegion_ = false;
  splitTile_ = 0;
  splitVScroll_ = 0;
  splitTileNumber_ = 0;
  exAttrFetch_ = 0;
  exAttrCounter_ = 0;
  exAttrBank_ = 0;
  mul1_ = 0;
  mul2_ = 0;
  irqTarget_ = 0;
  irqEnabled_ = false;
  scanlineCounter_ = 0;
  irqPending_ = false;
  needInFrame_ = false;
  inFrame_ = false;
  ppuIdleCounter_ = 0;
  lastReadAddr_ = 0;
  ntReadCounter_ = 0;
  ppuRegs_.fill(0);
  pendingNt_.reset();
  pendingVideo_.reset();
  irq_.set(source_, false);
  /* 上电常见状态：8K 程序模式，最后一页换入 $E000。 */
  writeRegister(0x5100, 0x03);
  writeRegister(0x5117, 0xFF);
  updateChr(true);
}

void Mmc5::resetIrq() {
  irqEnabled_ = false;
  irqPending_ = false;
  scanlineCounter_ = 0;
  irq_.set(source_, false);
}

void Mmc5::disableIrq() {
  irqEnabled_ = false;
  irq_.set(source_, false);
}

void Mmc5::updateChr(bool force) {
  const bool largeSprites = (ppuRegs_[0] & 0x20U) != 0;
  if (!largeSprites) lastChrReg_ = 0;
  const bool chrA = !largeSprites || (splitTileNumber_ >= 32 && splitTileNumber_ < 48) || (!inFrame_ && lastChrReg_ <= 0x5127);
  if (!force && chrA == prevChrA_) return;
  prevChrA_ = chrA;
  std::array<unsigned, 8> pages{};
  switch (chrMode_) {
    case 0: {
      const unsigned base = chrBanks_[chrA ? 7U : 11U] << 3U;
      for (unsigned index = 0; index < 8; ++index) pages[index] = base + index;
      break;
    }
    case 1: {
      const unsigned low = chrBanks_[chrA ? 3U : 11U] << 2U;
      const unsigned high = chrBanks_[chrA ? 7U : 11U] << 2U;
      for (unsigned index = 0; index < 8; ++index) pages[index] = index < 4 ? low + index : high + (index - 4);
      break;
    }
    case 2: {
      for (unsigned index = 0; index < 8; ++index) {
        const unsigned pair = index >> 1U;
        const unsigned reg = chrA ? CHR_PAIRS_A[pair] : CHR_PAIRS_B[pair];
        pages[index] = (chrBanks_[reg] << 1U) + (index & 1U);
      }
      break;
    }
    default: {
      for (unsigned index = 0; index < 8; ++index) {
        const unsigned reg = chrA ? index : (index < 4 ? 8 + index : 4 + index);
        pages[index] = chrBanks_[reg];
      }
      break;
    }
  }
  if (pages != appliedChr_) {
    appliedChr_ = pages;
    bankChange_ = true;
  }
}

void Mmc5::detectScanline(std::uint16_t address) {
  if (ntReadCounter_ >= 2) {
    /* 连续 3 次读同一个名称表地址之后的一次读取：新的一行。 */
    if (!inFrame_ && !needInFrame_) {
      needInFrame_ = true;
      scanlineCounter_ = 0;
    } else {
      ++scanlineCounter_;
      if (irqTarget_ == scanlineCounter_) {
        irqPending_ = true;
        if (irqEnabled_) irq_.set(source_, true);
      }
    }
  } else if (address >= 0x2000 && address <= 0x2FFF) {
    if (lastReadAddr_ == address) {
      ++ntReadCounter_;
      if (ntReadCounter_ >= 2) splitTileNumber_ = 0;
    }
  }
  if (lastReadAddr_ != address) ntReadCounter_ = 0;
}

void Mmc5::writeRegister(std::uint16_t address, std::uint8_t value) {
  if (address >= 0x5C00 && address <= 0x5FFF) {
    /* 扩展 RAM：模式 3 只读；模式 0/1 在帧外写入落 0。 */
    if (exRamMode_ == 3) return;
    if (exRamMode_ <= 1 && !inFrame_) value = 0;
    exRam_[address & 0x3FFU] = value;
    exRamDirty_ = true;
    return;
  }
  if (address >= 0x5113 && address <= 0x5117) {
    prgBanks_[address - 0x5113U] = value;
    return;
  }
  if (address >= 0x5120 && address <= 0x512B) {
    const std::uint16_t page = value | (static_cast<std::uint16_t>(chrUpper_) << 8U);
    if (page != chrBanks_[address - 0x5120U] || lastChrReg_ != address) {
      chrBanks_[address - 0x5120U] = page;
      lastChrReg_ = address;
      updateChr(true);
    }
    return;
  }
  switch (address) {
    case 0x5100:
      prgMode_ = value & 3U;
      break;
    case 0x5101:
      chrMode_ = value & 3U;
      updateChr(true);
      break;
    case 0x5102:
      protect1_ = value & 3U;
      break;
    case 0x5103:
      protect2_ = value & 3U;
      break;
    case 0x5104:
      exRamMode_ = value & 3U;
      break;
    case 0x5105:
      ntMapping_ = value;
      break;
    case 0x5106:
      fillTile_ = value;
      break;
    case 0x5107:
      fillColor_ = value & 3U;
      break;
    case 0x5130:
      chrUpper_ = value & 3U;
      break;
    case 0x5200:
      splitEnabled_ = (value & 0x80U) != 0;
      splitRightSide_ = (value & 0x40U) != 0;
      splitDelimiter_ = value & 0x1FU;
      break;
    case 0x5201:
      splitScroll_ = value;
      break;
    case 0x5202:
      splitBank_ = value;
      break;
    case 0x5203:
      irqTarget_ = value;
      break;
    case 0x5204:
      irqEnabled_ = (value & 0x80U) != 0;
      irq_.set(source_, irqEnabled_ && irqPending_);
      break;
    case 0x5205:
      mul1_ = value;
      break;
    case 0x5206:
      mul2_ = value;
      break;
    default:
      break;
  }
}

std::optional<std::uint8_t> Mmc5::readRegister(std::uint16_t address) {
  if (address >= 0x5C00 && address <= 0x5FFF) {
    if (exRamMode_ <= 1) return std::nullopt;
    return exRam_[address & 0x3FFU];
  }
  switch (address) {
    case 0x5204: {
      const std::uint8_t value = static_cast<std::uint8_t>((inFrame_ ? 0x40U : 0U) | (irqPending_ ? 0x80U : 0U));
      irqPending_ = false;
      irq_.set(source_, false);
      return value;
    }
    case 0x5205:
      return static_cast<std::uint8_t>((mul1_ * mul2_) & 0xFFU);
    case 0x5206:
      return static_cast<std::uint8_t>((mul1_ * mul2_) >> 8U);
    case 0xFFFA:
    case 0xFFFB:
      /* 读 NMI 向量：退出帧内状态。 */
      inFrame_ = false;
      updateChr(true);
      lastReadAddr_ = 0;
      scanlineCounter_ = 0;
      irqPending_ = false;
      irq_.set(source_, false);
      return std::nullopt;
    default:
      return std::nullopt;
  }
}

void Mmc5::onCpuCycle() {
  if (ppuIdleCounter_ != 0 && --ppuIdleCounter_ == 0) {
    inFrame_ = false;
    updateChr(true);
  }
}

void Mmc5::onPpuRegisterWrite(std::uint16_t address, std::uint8_t value) {
  ppuRegs_[address & 7U] = value;
  if ((address & 7U) == 0) updateChr(false);
}

void Mmc5::onVideoRead(std::uint16_t address) {
  pendingNt_.reset();
  pendingVideo_.reset();
  const bool ntFetch = address >= 0x2000 && address <= 0x2FFF && (address & 0x3FFU) < 0x3C0U;
  if (ntFetch) {
    ++splitTileNumber_;
    if (inFrame_) {
      updateChr(false);
    } else if (needInFrame_) {
      needInFrame_ = false;
      inFrame_ = true;
      updateChr(false);
    }
  }
  detectScanline(address);
  ppuIdleCounter_ = 3;
  lastReadAddr_ = address;
  if (exRamMode_ > 1 || !inFrame_) return;
  bool replaced = false;
  if (splitEnabled_) {
    if (address >= 0x2000) {
      const unsigned scanline = splitTileNumber_ >= 49 ? scanlineCounter_ + 1U : scanlineCounter_;
      splitVScroll_ = (scanline + splitScroll_) % 240U;
      const unsigned column = (static_cast<unsigned>(splitTileNumber_) + 2U) % 50U;
      if (ntFetch) {
        if (column == 0) splitInRegion_ = !splitRightSide_;
        if (column == splitDelimiter_ && splitTileNumber_ < 50) {
          splitInRegion_ = !splitInRegion_;
        } else if (column > 32) {
          splitInRegion_ = false;
        }
        if (splitInRegion_) {
          splitTile_ = static_cast<std::uint16_t>(((splitVScroll_ & 0xF8U) << 2U) | column);
          pendingNt_ = exRam_[splitTile_];
          replaced = true;
        }
      } else if ((address & 0x3FFU) >= 0x3C0U && splitInRegion_) {
        const unsigned shift = ((splitTile_ >> 4U) & 0x04U) | (splitTile_ & 0x02U);
        const unsigned atAddress = 0x3C0U | ((splitTile_ & 0x380U) >> 4U) | ((splitTile_ & 0x1FU) >> 2U);
        pendingNt_ = static_cast<std::uint8_t>(((exRam_[atAddress] >> shift) & 3U) * 0x55U);
        replaced = true;
      }
    } else if (splitInRegion_) {
      pendingVideo_ = (static_cast<std::size_t>(splitBank_) << 12U) + (((address & ~7U) | (splitVScroll_ & 7U)) & 0xFFFU);
      replaced = true;
    }
  }
  if (!replaced && exRamMode_ == 1 && (splitTileNumber_ < 32 || splitTileNumber_ >= 48)) {
    if (ntFetch) {
      exAttrFetch_ = address & 0x3FFU;
      exAttrCounter_ = 3;
    } else if (exAttrCounter_ > 0) {
      --exAttrCounter_;
      if (exAttrCounter_ == 2) {
        const std::uint8_t value = exRam_[exAttrFetch_];
        exAttrBank_ = static_cast<std::uint8_t>((value & 0x3FU) | (chrUpper_ << 6U));
        pendingNt_ = static_cast<std::uint8_t>(((value & 0xC0U) >> 6U) * 0x55U);
      } else {
        pendingVideo_ = (static_cast<std::size_t>(exAttrBank_) << 12U) + (address & 0xFFFU);
      }
    }
  }
}

std::optional<std::uint8_t> Mmc5::readNametable(std::uint16_t address, const contracts::hardware::VideoSource& source) const {
  static_cast<void>(source);
  if (pendingNt_ && address == lastReadAddr_) return pendingNt_;
  switch (quadrantSource(address)) {
    case 2:
      /* 扩展 RAM 当名称表（模式 0/1），更高的模式读全 0。 */
      return exRamMode_ <= 1 ? std::optional<std::uint8_t>(exRam_[address & 0x3FFU]) : std::optional<std::uint8_t>(0);
    case 3: {
      if ((address & 0x3FFU) < 0x3C0U) return fillTile_;
      const std::uint8_t color = fillColor_;
      return static_cast<std::uint8_t>(color | (color << 2U) | (color << 4U) | (color << 6U));
    }
    default:
      return std::nullopt;
  }
}

bool Mmc5::writeNametable(std::uint16_t address, std::uint8_t value) {
  switch (quadrantSource(address)) {
    case 2:
      if (exRamMode_ <= 1) {
        exRam_[address & 0x3FFU] = value;
        exRamDirty_ = true;
      }
      return true;
    case 3:
      return true;
    default:
      return false;
  }
}

void Mmc5::loadBatteryData(std::span<const std::uint8_t> data) {
  if (data.size() != exRam_.size()) return;
  std::copy(data.begin(), data.end(), exRam_.begin());
}

std::optional<std::uint8_t> Mmc5::readVideo(std::uint16_t address, const contracts::hardware::VideoSource& source) const {
  if (!pendingVideo_ || address != lastReadAddr_) return std::nullopt;
  if (source.characterRomSize() != 0) return source.characterRom(*pendingVideo_);
  return source.characterRam(*pendingVideo_);
}

bool Mmc5::takeBankChange() {
  const bool changed = bankChange_;
  bankChange_ = false;
  return changed;
}

std::size_t Mmc5::bankSize(contracts::hardware::BankSpace space, std::uint16_t) const { return space == contracts::hardware::BankSpace::Program ? 8U * 1024U : 1024U; }

unsigned Mmc5::bank(contracts::hardware::BankSpace space, std::uint16_t address) const {
  if (space == contracts::hardware::BankSpace::Program) return 0;
  return appliedChr_[(address >> 10) & 7U];
}

std::vector<contracts::hardware::CircuitStateField> Mmc5::state() const {
  std::vector<contracts::hardware::CircuitStateField> fields{
      {"prgMode", prgMode_, "程序页模式（$5100）"},
      {"protect1", protect1_, "RAM 写保护 1（$5102）"},
      {"protect2", protect2_, "RAM 写保护 2（$5103）"},
      {"exRamMode", exRamMode_, "扩展 RAM 模式（$5104）"},
      {"ntMapping", ntMapping_, "名称表映射（$5105）"},
      {"chrMode", chrMode_, "图案页模式（$5101）"},
      {"inFrame", inFrame_ ? 1U : 0U, "PPU 是否在帧内渲染"},
      {"scanlineCounter", scanlineCounter_, "扫描线计数器"},
      {"irqPending", irqPending_ ? 1U : 0U, "IRQ 是否挂起"},
      {"irqEnabled", irqEnabled_ ? 1U : 0U, "IRQ 是否允许"},
      {"splitTileNumber", static_cast<std::uint32_t>(splitTileNumber_), "本行的名称表取指序号"},
      {"multiplier", static_cast<std::uint32_t>(mul1_ * mul2_), "乘法器的积"}};
  for (unsigned index = 0; index < prgBanks_.size(); ++index) {
    fields.push_back({"prg" + std::to_string(index), prgBanks_[index], "$511" + std::to_string(3 + index) + " 的程序页寄存器"});
  }
  return fields;
}

void Mmc5::saveState(contracts::hardware::StateWriter& out) const {
  out.section(contracts::hardware::stateTag("MMC5"));
  out.u8(prgMode_);
  out.bytes(prgBanks_);
  out.u8(protect1_);
  out.u8(protect2_);
  out.u8(chrMode_);
  out.u8(chrUpper_);
  for (const std::uint16_t page : chrBanks_) out.u16(page);
  out.u16(lastChrReg_);
  out.boolean(prevChrA_);
  for (const unsigned page : appliedChr_) out.u32(page);
  out.boolean(bankChange_);
  out.u8(ntMapping_);
  out.u8(exRamMode_);
  out.u8(fillTile_);
  out.u8(fillColor_);
  out.bytes(exRam_);
  out.boolean(splitEnabled_);
  out.boolean(splitRightSide_);
  out.u8(splitDelimiter_);
  out.u8(splitScroll_);
  out.u8(splitBank_);
  out.boolean(splitInRegion_);
  out.u16(splitTile_);
  out.u32(splitVScroll_);
  out.i32(splitTileNumber_);
  out.u16(exAttrFetch_);
  out.u8(static_cast<std::uint8_t>(exAttrCounter_));
  out.u8(exAttrBank_);
  out.u8(mul1_);
  out.u8(mul2_);
  out.u8(irqTarget_);
  out.boolean(irqEnabled_);
  out.u8(scanlineCounter_);
  out.boolean(irqPending_);
  out.boolean(needInFrame_);
  out.boolean(inFrame_);
  out.u8(ppuIdleCounter_);
  out.u16(lastReadAddr_);
  out.u8(ntReadCounter_);
  out.bytes(ppuRegs_);
  out.boolean(pendingNt_.has_value());
  if (pendingNt_) out.u8(*pendingNt_);
  out.boolean(pendingVideo_.has_value());
  if (pendingVideo_) out.u64(static_cast<std::uint64_t>(*pendingVideo_));
}

void Mmc5::loadState(contracts::hardware::StateReader& in) {
  in.section(contracts::hardware::stateTag("MMC5"));
  prgMode_ = in.u8();
  in.bytes(prgBanks_);
  protect1_ = in.u8();
  protect2_ = in.u8();
  chrMode_ = in.u8();
  chrUpper_ = in.u8();
  for (std::uint16_t& page : chrBanks_) page = in.u16();
  lastChrReg_ = in.u16();
  prevChrA_ = in.boolean();
  for (unsigned& page : appliedChr_) page = in.u32();
  bankChange_ = in.boolean();
  ntMapping_ = in.u8();
  exRamMode_ = in.u8();
  fillTile_ = in.u8();
  fillColor_ = in.u8();
  in.bytes(exRam_);
  exRamDirty_ = true;
  splitEnabled_ = in.boolean();
  splitRightSide_ = in.boolean();
  splitDelimiter_ = in.u8();
  splitScroll_ = in.u8();
  splitBank_ = in.u8();
  splitInRegion_ = in.boolean();
  splitTile_ = in.u16();
  splitVScroll_ = in.u32();
  splitTileNumber_ = in.i32();
  exAttrFetch_ = in.u16();
  exAttrCounter_ = static_cast<std::int8_t>(in.u8());
  exAttrBank_ = in.u8();
  mul1_ = in.u8();
  mul2_ = in.u8();
  irqTarget_ = in.u8();
  irqEnabled_ = in.boolean();
  scanlineCounter_ = in.u8();
  irqPending_ = in.boolean();
  needInFrame_ = in.boolean();
  inFrame_ = in.boolean();
  ppuIdleCounter_ = in.u8();
  lastReadAddr_ = in.u16();
  ntReadCounter_ = in.u8();
  in.bytes(ppuRegs_);
  pendingNt_.reset();
  if (in.boolean()) pendingNt_ = in.u8();
  pendingVideo_.reset();
  if (in.boolean()) pendingVideo_ = static_cast<std::size_t>(in.u64());
  if (prgMode_ > 3 || chrMode_ > 3 || exRamMode_ > 3 || chrUpper_ > 3 || splitDelimiter_ > 0x1F || ppuIdleCounter_ > 3) {
    throw contracts::hardware::StateReader::corrupt("MMC5 的状态超出范围");
  }
}

}  // namespace ember::logic::hardware::mapper_chips