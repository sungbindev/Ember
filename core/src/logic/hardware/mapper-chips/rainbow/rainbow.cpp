/*
 * ------------------------------------------------------------------------
 * 名称：rainbow.cpp
 * 说明：Rainbow 开发卡电路的实现，行为见 rainbow.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-31
 * ------------------------------------------------------------------------
 */

#include "logic/hardware/mapper-chips/rainbow/rainbow.hpp"

#include <algorithm>

namespace ember::logic::hardware::mapper_chips {

namespace {

/** _mapper 版本号（$4160 读）。 */
constexpr std::uint8_t MAPPER_VERSION = 0x21;
/**
 * 输出电平到主机采样的音量比：三声道满幅之和约 61，乘 75×音量/15（音量最大 15）后约 4575，
 * 对应约 0.5 的采样幅度（与真机的比例未核实）。
 */
constexpr double VOLUME = 0.00011;

}  // namespace

void Rainbow::Pulse::write(unsigned reg, std::uint8_t value) {
  switch (reg & 3U) {
    case 0:
      volume = value & 0x0FU;
      duty = (value >> 4U) & 7U;
      ignoreDuty = (value & 0x80U) != 0;
      break;
    case 1:
      frequency = (frequency & 0x0F00U) | value;
      break;
    default:
      frequency = (frequency & 0xFFU) | ((static_cast<std::uint16_t>(value) & 0x0FU) << 8U);
      enabled = (value & 0x80U) != 0;
      if (!enabled) step = 0;
      break;
  }
}

void Rainbow::Pulse::clock() {
  if (!enabled) return;
  if (--timer == 0) {
    step = (step + 1U) & 0x0FU;
    timer = frequency + 1;
  }
}

unsigned Rainbow::Pulse::output() const {
  if (!enabled) return 0;
  if (ignoreDuty) return volume;
  return step <= duty ? volume : 0;
}

void Rainbow::Saw::write(unsigned reg, std::uint8_t value) {
  switch (reg & 3U) {
    case 0:
      rate = value & 0x3FU;
      break;
    case 1:
      frequency = (frequency & 0x0F00U) | value;
      break;
    default:
      frequency = (frequency & 0xFFU) | ((static_cast<std::uint16_t>(value) & 0x0FU) << 8U);
      enabled = (value & 0x80U) != 0;
      if (!enabled) {
        accumulator = 0;
        step = 0;
      }
      break;
  }
}

void Rainbow::Saw::clock() {
  if (!enabled) return;
  if (--timer == 0) {
    step = (step + 1U) % 14U;
    timer = frequency + 1;
    if (step == 0) accumulator = 0;
    else if ((step & 1U) == 0) accumulator += rate;
  }
}

unsigned Rainbow::Saw::output() const { return enabled ? (accumulator >> 3U) : 0; }

Rainbow::Rainbow(contracts::hardware::IrqLine& irq, const contracts::hardware::CircuitOptions& options)
    : irq_(irq), source_(irq.addSource()), audio_(options.scheduler, options.cpuClock, options.cpuFrequencyHz, options.sampleRate, VOLUME), mapperRamRead_(options.mapperRamRead) {}

void Rainbow::applyResetSequence() {
  writeRegister(0x4100, 0x00);
  writeRegister(0x4108, 0x00);
  writeRegister(0x4118, 0x00);
  writeRegister(0x4120, 0x00);
  writeRegister(0x4130, 0x00);
  writeRegister(0x4140, 0x00);
  writeRegister(0x4126, 0x00);
  writeRegister(0x4127, 0x00);
  writeRegister(0x4128, 0x01);
  writeRegister(0x4129, 0x01);
  writeRegister(0x412E, 0x00);
  writeRegister(0x412A, 0x00);
  writeRegister(0x412B, 0x00);
  writeRegister(0x412C, 0x00);
  writeRegister(0x412D, 0x00);
  writeRegister(0x412F, 0x80);
  writeRegister(0x4241, 0x07);
  writeRegister(0x4242, 0x06);
  writeRegister(0x4152, 0x00);
  writeRegister(0x4153, 0x87);
  writeRegister(0x415A, 0x00);
  writeRegister(0x416B, 0x00);
  writeRegister(0x4190, 0x00);
  writeRegister(0x41A9, 0x00);
  writeRegister(0x41AA, 0x0F);
}

void Rainbow::reset() {
  highBanks_.fill(0);
  lowBanks_.fill(0);
  chrBanks_.fill(0);
  fpgaRamBank_ = 0;
  highMode_ = 0;
  lowMode_ = 0;
  chrMode_ = 0;
  chrSource_ = 0;
  ntBanks_.fill(0);
  for (NtControl& ctrl : ntControl_) ctrl = NtControl{};
  windowEnabled_ = false;
  spriteExtMode_ = false;
  bgExtModeOffset_ = 0;
  fillModeTileIndex_ = 0;
  fillModeAttrIndex_ = 0;
  windowControl_ = NtControl{};
  windowBank_ = 0;
  windowX1_ = 0;
  windowX2_ = 0;
  windowY1_ = 0;
  windowY2_ = 0;
  windowScrollX_ = 0;
  windowScrollY_ = 0;
  inWindow_ = false;
  slIrqEnabled_ = false;
  slIrqPending_ = false;
  slIrqScanline_ = 0;
  slIrqOffset_ = 0;
  cpuIrqCounter_ = 0;
  cpuIrqReloadValue_ = 0;
  cpuIrqEnabled_ = false;
  cpuIrqPending_ = false;
  cpuIrqEnableAfterAck_ = false;
  cpuIrqAckOn4011_ = false;
  lastPpuReadAddr_ = 0;
  scanlineCounter_ = 0;
  ppuIdleCounter_ = 0;
  ntReadCounter_ = 0;
  ppuReadCounter_ = 0;
  inFrame_ = false;
  inHBlank_ = false;
  jitterCounter_ = 0;
  parityCounter_ = false;
  ntFetchCounter_ = 0;
  overrideTileFetch_ = false;
  extData_ = 0;
  spriteExtData_.fill(0);
  oamPosY_.fill(0);
  oamMappings_.fill(0);
  spriteExtBank_ = 0;
  largeSprites_ = false;
  oamAddr_ = 0;
  oamSpriteLimit_ = 0;
  oamExtUpdatePage_ = 0;
  oamSlowUpdatePage_ = 0;
  oamCode_.fill(0);
  oamCodeLocked_ = false;
  nmiVectorEnabled_ = false;
  irqVectorEnabled_ = false;
  nmiVectorAddr_ = 0;
  irqVectorAddr_ = 0;
  espEnabled_ = false;
  wifiIrqEnabled_ = false;
  wifiIrqPending_ = false;
  dataSent_ = false;
  dataReceived_ = false;
  dataReady_ = false;
  sendSrcAddr_ = 0;
  recvDstAddr_ = 0;
  pulse1_ = Pulse{};
  pulse2_ = Pulse{};
  saw_ = Saw{};
  outputExpPin6_ = false;
  outputExpPin9_ = false;
  outputTo4011_ = false;
  volume_ = 0;
  lastOutput_ = 0;
  pendingNt_.reset();
  pendingVideo_.reset();
  ntFetchActive_ = false;
  pendingExtAddr_.reset();
  audio_.reset();
  irq_.set(source_, false);
  applyResetSequence();
}

void Rainbow::softReset() { applyResetSequence(); }

void Rainbow::resetIrq() {
  slIrqEnabled_ = false;
  slIrqPending_ = false;
  cpuIrqEnabled_ = false;
  cpuIrqPending_ = false;
  irq_.set(source_, false);
}

void Rainbow::disableIrq() { resetIrq(); }

void Rainbow::updateIrq() {
  const bool active = (cpuIrqEnabled_ && cpuIrqPending_) || (slIrqEnabled_ && slIrqPending_) || (wifiIrqEnabled_ && wifiIrqPending_);
  if (active && !irq_.active()) jitterCounter_ = 0;
  irq_.set(source_, active);
}

void Rainbow::ackCpuIrq() {
  cpuIrqEnabled_ = cpuIrqEnableAfterAck_;
  cpuIrqPending_ = false;
  updateIrq();
}

void Rainbow::updateInWindow() {
  const unsigned scanline = ntFetchCounter_ >= 49 ? static_cast<unsigned>(scanlineCounter_) + 1U : static_cast<unsigned>(scanlineCounter_);
  bool yMatch;
  if (windowY1_ >= windowY2_) yMatch = scanline <= windowY2_ || scanline > windowY1_;
  else yMatch = scanline >= windowY1_ && scanline <= windowY2_;
  const unsigned column = (ntFetchCounter_ + 1U) % 50U;
  bool xMatch;
  if (windowX1_ >= windowX2_) xMatch = column <= windowX2_ || column > windowX1_;
  else xMatch = column >= windowX1_ && column <= windowX2_;
  inWindow_ = xMatch && yMatch;
}

void Rainbow::processSpriteEval() {
  unsigned spriteCount = 0;
  const int scanline = scanlineCounter_;
  const int height = largeSprites_ ? 16 : 8;
  oamMappings_.fill(0);
  for (unsigned i = 0; i < 64; ++i) {
    const int y = oamPosY_[i];
    if (scanline >= y && scanline < y + height) {
      oamMappings_[spriteCount] = static_cast<std::uint8_t>(i);
      ++spriteCount;
      if (spriteCount >= 8) break;
    }
  }
}

void Rainbow::detectScanline(std::uint16_t address) {
  if (address >= 0x2000 && address <= 0x2FFF) {
    if (lastPpuReadAddr_ == address) {
      ++ntReadCounter_;
      if (ntReadCounter_ >= 2) {
        if (!inFrame_) {
          inFrame_ = true;
          scanlineCounter_ = 0;
        } else {
          ++scanlineCounter_;
        }
        processSpriteEval();
        ntFetchCounter_ = 0;
        ppuReadCounter_ = 0;
        ntReadCounter_ = 0;
        inHBlank_ = false;
      }
    } else {
      ntReadCounter_ = 0;
    }
  } else {
    ntReadCounter_ = 0;
  }
}

void Rainbow::generateOamSlowUpdate() {
  if (oamCodeLocked_) return;
  oamCodeLocked_ = true;
  const unsigned oamIndexLimit = (oamSpriteLimit_ << 2U) | 3U;
  std::size_t i = 0;
  for (unsigned j = 0; j <= oamIndexLimit && i + 5 < oamCode_.size(); ++j) {
    oamCode_[i++] = 0xA9;
    oamCode_[i++] = 0;  // 由读时按 FPGA RAM 页填（见 readRegister）
    oamCode_[i++] = 0x8D;
    oamCode_[i++] = 0x04;
    oamCode_[i++] = 0x20;
  }
  if (i < oamCode_.size()) oamCode_[i++] = 0x60;
}

void Rainbow::generateExtUpdate() {
  if (oamCodeLocked_) return;
  oamCodeLocked_ = true;
  std::size_t i = 2;
  for (unsigned spr = 0; spr <= oamSpriteLimit_ && i + 5 < oamCode_.size(); ++spr) {
    oamCode_[i++] = 0xA9;
    oamCode_[i++] = 0;
    oamCode_[i++] = 0x8D;
    oamCode_[i++] = static_cast<std::uint8_t>(spr);
    oamCode_[i++] = 0x42;
  }
  if (i < oamCode_.size()) oamCode_[i++] = 0x60;
}

void Rainbow::writeRegister(std::uint16_t address, std::uint8_t value) {
  audio_.catchUp([this] { step(); });
  switch (address) {
    case 0x4100:
      highMode_ = value & 7U;
      lowMode_ = (value >> 7U) & 1U;
      return;
    case 0x4115:
      fpgaRamBank_ = value & 1U;
      return;
    case 0x4120:
      chrMode_ = value & 7U;
      windowEnabled_ = (value & 0x10U) != 0;
      spriteExtMode_ = (value & 0x20U) != 0;
      chrSource_ = (value >> 6U) & 3U;
      return;
    case 0x4121:
      bgExtModeOffset_ = value & 0x1FU;
      return;
    case 0x4124:
      fillModeTileIndex_ = value;
      return;
    case 0x4125:
      fillModeAttrIndex_ = value & 3U;
      return;
    case 0x412E:
      windowBank_ = value;
      return;
    case 0x412F:
      windowControl_.fromByte(value);
      return;
    case 0x4150:
      slIrqScanline_ = value;
      return;
    case 0x4151:
      slIrqEnabled_ = true;
      return;
    case 0x4152:
      slIrqEnabled_ = false;
      slIrqPending_ = false;
      updateIrq();
      return;
    case 0x4153:
      slIrqOffset_ = static_cast<std::uint8_t>(std::clamp<unsigned>(value, 1, 170));
      return;
    case 0x4157:
      parityCounter_ = true;
      return;
    case 0x4158:
      cpuIrqReloadValue_ = (cpuIrqReloadValue_ & 0x00FFU) | (static_cast<std::uint16_t>(value) << 8U);
      return;
    case 0x4159:
      cpuIrqReloadValue_ = (cpuIrqReloadValue_ & 0xFF00U) | value;
      return;
    case 0x415A:
      cpuIrqEnabled_ = (value & 1U) != 0;
      cpuIrqEnableAfterAck_ = (value & 2U) != 0;
      cpuIrqAckOn4011_ = (value & 4U) != 0;
      cpuIrqPending_ = false;
      if (cpuIrqEnabled_) cpuIrqCounter_ = cpuIrqReloadValue_;
      updateIrq();
      return;
    case 0x415B:
      ackCpuIrq();
      return;
    case 0x416B:
      nmiVectorEnabled_ = (value & 1U) != 0;
      irqVectorEnabled_ = (value & 2U) != 0;
      return;
    case 0x416C:
      nmiVectorAddr_ = (nmiVectorAddr_ & 0x00FFU) | (static_cast<std::uint16_t>(value) << 8U);
      return;
    case 0x416D:
      nmiVectorAddr_ = (nmiVectorAddr_ & 0xFF00U) | value;
      return;
    case 0x416E:
      irqVectorAddr_ = (irqVectorAddr_ & 0x00FFU) | (static_cast<std::uint16_t>(value) << 8U);
      return;
    case 0x416F:
      irqVectorAddr_ = (irqVectorAddr_ & 0xFF00U) | value;
      return;
    case 0x4170:
      windowX1_ = value & 0x1FU;
      return;
    case 0x4171:
      windowX2_ = value & 0x1FU;
      return;
    case 0x4172:
      windowY1_ = value;
      return;
    case 0x4173:
      windowY2_ = value;
      return;
    case 0x4174:
      windowScrollX_ = value & 0x1FU;
      return;
    case 0x4175:
      windowScrollY_ = value;
      return;
    case 0x4190:
      espEnabled_ = (value & 1U) != 0;
      wifiIrqEnabled_ = (value & 2U) != 0;
      return;
    case 0x4191:
      dataReceived_ = false;
      return;
    case 0x4192:
      dataSent_ = false;
      return;
    case 0x4193:
      recvDstAddr_ = value & 7U;
      return;
    case 0x4194:
      sendSrcAddr_ = value & 7U;
      return;
    case 0x4240:
      spriteExtBank_ = value & 7U;
      return;
    case 0x4241:
      oamSlowUpdatePage_ = value & 7U;
      return;
    case 0x4242:
      oamExtUpdatePage_ = value & 7U;
      return;
    case 0x4243:
      oamSpriteLimit_ = value & 0x3FU;
      return;
    default:
      break;
  }
  if (address >= 0x4106 && address <= 0x4107) {
    lowBanks_[address - 0x4106U] = (lowBanks_[address - 0x4106U] & 0x00FFU) | (static_cast<std::uint16_t>(value) << 8U);
    return;
  }
  if (address >= 0x4116 && address <= 0x4117) {
    lowBanks_[address - 0x4116U] = (lowBanks_[address - 0x4116U] & 0xFF00U) | value;
    return;
  }
  if (address >= 0x4108 && address <= 0x410F) {
    highBanks_[address - 0x4108U] = (highBanks_[address - 0x4108U] & 0x00FFU) | (static_cast<std::uint16_t>(value) << 8U);
    return;
  }
  if (address >= 0x4118 && address <= 0x411F) {
    highBanks_[address - 0x4118U] = (highBanks_[address - 0x4118U] & 0xFF00U) | value;
    return;
  }
  if (address >= 0x4130 && address <= 0x413F) {
    chrBanks_[address - 0x4130U] = (chrBanks_[address - 0x4130U] & 0x00FFU) | (static_cast<std::uint16_t>(value) << 8U);
    return;
  }
  if (address >= 0x4140 && address <= 0x414F) {
    chrBanks_[address - 0x4140U] = (chrBanks_[address - 0x4140U] & 0xFF00U) | value;
    return;
  }
  if (address >= 0x4126 && address <= 0x4129) {
    ntBanks_[address - 0x4126U] = value;
    return;
  }
  if (address >= 0x412A && address <= 0x412D) {
    ntControl_[address - 0x412AU].fromByte(value);
    return;
  }
  if (address >= 0x41A0 && address <= 0x41AA) {
    const unsigned reg = address & 0x0FU;
    if (reg <= 2) pulse1_.write(reg, value);
    else if (reg <= 5) pulse2_.write(reg - 3, value);
    else if (reg <= 8) saw_.write(reg - 6, value);
    else if (reg == 9) {
      outputExpPin6_ = (value & 1U) != 0;
      outputExpPin9_ = (value & 2U) != 0;
      outputTo4011_ = (value & 4U) != 0;
    } else if (reg == 0x0A) volume_ = value & 0x0FU;
    return;
  }
  if (address >= 0x4200 && address <= 0x423F) {
    spriteExtData_[address - 0x4200U] = value;
    return;
  }
}

std::optional<std::uint8_t> Rainbow::readRegister(std::uint16_t address) {
  audio_.catchUp([this] { step(); });
  switch (address) {
    case 0x4100:
      return static_cast<std::uint8_t>(highMode_ | (lowMode_ << 7U));
    case 0x4120:
      return static_cast<std::uint8_t>(chrMode_ | (windowEnabled_ ? 0x10U : 0U) | (spriteExtMode_ ? 0x20U : 0U) | (chrSource_ << 6U));
    case 0x412A:
    case 0x412B:
    case 0x412C:
    case 0x412D:
      return ntControl_[address - 0x412AU].toByte();
    case 0x412F:
      return windowControl_.toByte();
    case 0x4150:
      return static_cast<std::uint8_t>(scanlineCounter_);
    case 0x4151: {
      slIrqPending_ = false;
      updateIrq();
      return static_cast<std::uint8_t>((inHBlank_ ? 0x80U : 0U) | (inFrame_ ? 0x40U : 0U));
    }
    case 0x4154:
      return jitterCounter_;
    case 0x4157:
      return static_cast<std::uint8_t>(parityCounter_ ? 0x80U : 0U);
    case 0x4160:
      return MAPPER_VERSION;
    case 0x4161:
      return static_cast<std::uint8_t>((wifiIrqPending_ ? 1U : 0U) | (cpuIrqPending_ ? 0x40U : 0U) | (slIrqPending_ ? 0x80U : 0U));
    case 0x4190:
      return static_cast<std::uint8_t>((espEnabled_ ? 1U : 0U) | (wifiIrqEnabled_ ? 2U : 0U));
    case 0x4191:
      return static_cast<std::uint8_t>((dataReady_ ? 0x40U : 0U) | (dataReceived_ ? 0x80U : 0U));
    case 0x4192:
      return static_cast<std::uint8_t>(dataSent_ ? 0x80U : 0U);
    case 0x4280:
      generateOamSlowUpdate();
      break;
    case 0x4282:
      generateExtUpdate();
      break;
    case 0xFFFA:
    case 0xFFFB:
      inFrame_ = false;
      lastPpuReadAddr_ = 0;
      scanlineCounter_ = 0;
      slIrqPending_ = false;
      updateIrq();
      if (nmiVectorEnabled_) return static_cast<std::uint8_t>((address & 1U) != 0 ? (nmiVectorAddr_ >> 8U) : (nmiVectorAddr_ & 0xFFU));
      return std::nullopt;
    case 0xFFFE:
    case 0xFFFF:
      if (irqVectorEnabled_) return static_cast<std::uint8_t>((address & 1U) != 0 ? (irqVectorAddr_ >> 8U) : (irqVectorAddr_ & 0xFFU));
      return std::nullopt;
    default:
      break;
  }
  if (address >= 0x4280 && address < 0x4800) {
    if (address >= 0x4282) oamCodeLocked_ = false;
    const std::size_t index = address - 0x4280U;
    if (index < oamCode_.size()) {
      /* LDA 的立即数按 FPGA RAM 页现值填：慢更新写 $2004，扩展更新写 $42xx。 */
      if (index >= 1 && index + 3 < oamCode_.size() && oamCode_[index - 1] == 0xA9 && oamCode_[index + 1] == 0x8D) {
        const bool slow = oamCode_[index + 2] == 0x04 && oamCode_[index + 3] == 0x20;
        const std::size_t entry = (index - 1) / 5;
        const std::size_t page = slow ? oamSlowUpdatePage_ : oamExtUpdatePage_;
        const std::size_t offset = 0x1800 + page * 0x100 + (slow ? entry : entry * 4);
        return mapperRamByte(offset);
      }
      return oamCode_[index];
    }
    return 0;
  }
  return std::nullopt;
}

std::uint8_t Rainbow::mapperRamByte(std::size_t offset) const { return mapperRamRead_ ? mapperRamRead_(offset) : 0; }

void Rainbow::onCpuCycle() {
  ++jitterCounter_;
  parityCounter_ = !parityCounter_;
  if (cpuIrqEnabled_ && cpuIrqCounter_ != 0) {
    if (--cpuIrqCounter_ == 0) {
      cpuIrqCounter_ = cpuIrqReloadValue_;
      cpuIrqPending_ = true;
      updateIrq();
    }
  }
  if (ppuIdleCounter_ != 0 && --ppuIdleCounter_ == 0) {
    inFrame_ = false;
    inHBlank_ = false;
    scanlineCounter_ = -1;
    ntFetchCounter_ = 0;
    ntReadCounter_ = 0;
    oamAddr_ = 0;
  }
}

void Rainbow::onPpuRegisterWrite(std::uint16_t address, std::uint8_t value) {
  switch (address & 7U) {
    case 0:
      largeSprites_ = (value & 0x20U) != 0;
      break;
    case 3:
      oamAddr_ = value;
      break;
    case 4:
      if ((oamAddr_ & 3U) == 0) oamPosY_[oamAddr_ >> 2U] = value;
      ++oamAddr_;
      break;
    default:
      break;
  }
}

void Rainbow::onVideoRead(std::uint16_t address) {
  ++ppuReadCounter_;
  detectScanline(address);
  if (slIrqScanline_ == static_cast<std::uint8_t>(scanlineCounter_) && slIrqOffset_ == ppuReadCounter_) {
    slIrqPending_ = true;
    updateIrq();
  }
  ppuIdleCounter_ = 3;
  lastPpuReadAddr_ = address;
  pendingNt_.reset();
  pendingVideo_.reset();
  ntFetchActive_ = false;
  if (!inFrame_) return;
  const bool isNtFetch = address >= 0x2000 && address <= 0x2FFF;
  if (!isNtFetch) return;
  const bool isAttributeFetch = (address & 0x3FFU) >= 0x3C0U;
  if (!isAttributeFetch) {
    ++ntFetchCounter_;
    if (ntFetchCounter_ == 33) inHBlank_ = true;
    inWindow_ = false;
    if (windowEnabled_) updateInWindow();
  }
  const NtControl& ctrl = inWindow_ ? windowControl_ : ntControl_[(address >> 10) & 3U];
  std::uint16_t mapAddr = address;
  unsigned shift = 0;
  if (inWindow_) {
    const unsigned scanline = ntFetchCounter_ >= 49 ? static_cast<unsigned>(scanlineCounter_) + 1U : static_cast<unsigned>(scanlineCounter_);
    const unsigned windowScanline = (scanline + windowScrollY_) % 240U;
    const unsigned column = (ntFetchCounter_ + 1U) % 50U;
    const std::uint16_t ntAddr = static_cast<std::uint16_t>((windowScanline / 8U) * 32U + ((column + windowScrollX_) & 0x1FU));
    if (!isAttributeFetch) {
      mapAddr = ntAddr;
    } else {
      mapAddr = static_cast<std::uint16_t>(0x3C0U | ((windowScanline >> 2U) & 0xF8U) | (((column + windowScrollX_) & 0x1FU) >> 2U));
      shift = ((ntAddr >> 4U) & 0x04U) | (ntAddr & 0x02U);
    }
  }
  ntFetchActive_ = true;
  ntFetchIsAttr_ = isAttributeFetch;
  ntFetchInWindow_ = inWindow_;
  ntFetchMapAddr_ = mapAddr;
  ntFetchShift_ = shift;
  ntFetchCtrl_ = ctrl;
  pendingExtAddr_.reset();
  if (!isAttributeFetch) {
    overrideTileFetch_ = ctrl.bgExt;
    if (ctrl.attrExt || ctrl.bgExt) pendingExtAddr_ = static_cast<std::size_t>(ctrl.fpgaRamSrc) * 0x400U + (mapAddr & 0x3FFU);
    if (ctrl.fillMode) pendingNt_ = fillModeTileIndex_;
  }
}

std::optional<std::uint8_t> Rainbow::readNametable(std::uint16_t address, const contracts::hardware::VideoSource& source) const {
  if (!ntFetchActive_ || address != lastPpuReadAddr_) return std::nullopt;
  const NtControl& ctrl = ntFetchCtrl_;
  if (ntFetchIsAttr_) {
    if (ctrl.fillMode) return static_cast<std::uint8_t>(fillModeAttrIndex_ * 0x55U);
    if (ctrl.attrExt) {
      const std::uint8_t ext = pendingExtAddr_ ? source.mapperRam(*pendingExtAddr_) : 0;
      return static_cast<std::uint8_t>(((ext & 0xC0U) >> 6U) * 0x55U);
    }
    if (ntFetchInWindow_) {
      const std::uint8_t palette = (source.mapperRam(static_cast<std::size_t>(windowBank_) * 0x400U + ntFetchMapAddr_) >> ntFetchShift_) & 3U;
      return static_cast<std::uint8_t>(palette * 0x55U);
    }
    return std::nullopt;
  }
  if (ctrl.fillMode) return fillModeTileIndex_;
  if (ntFetchInWindow_) return source.mapperRam(static_cast<std::size_t>(windowBank_) * 0x400U + ntFetchMapAddr_);
  return std::nullopt;
}

std::uint8_t Rainbow::readChr(std::uint32_t fetchAddr, std::uint16_t ppuAddr, const contracts::hardware::VideoSource& source) const {
  switch (chrSource_) {
    case 1:
      return source.characterRam(fetchAddr);
    case 2:
      return source.mapperRam(fetchAddr & 0x1FFFU);
    case 3:
      return source.ciram((ppuAddr >> 10) & 1U, ppuAddr & 0x3FFU);
    default:
      return source.characterRom(fetchAddr);
  }
}

std::uint16_t Rainbow::remapVideoRead(std::uint16_t address) const {
  /* 窗口内背景取指（无扩展覆盖）：按窗口纵向滚动改细 Y，页号仍按正常映射。 */
  if (!inFrame_ || !inWindow_ || overrideTileFetch_) return address;
  const bool isBgFetch = ntFetchCounter_ < 33 || ntFetchCounter_ >= 49;
  if (!isBgFetch) return address;
  const unsigned scanline = ntFetchCounter_ >= 49 ? static_cast<unsigned>(scanlineCounter_) + 1U : static_cast<unsigned>(scanlineCounter_);
  const unsigned windowScanline = (scanline + windowScrollY_) % 240U;
  return static_cast<std::uint16_t>((address & 0x1FF8U) | (windowScanline & 7U));
}

std::optional<std::uint8_t> Rainbow::readVideo(std::uint16_t address, const contracts::hardware::VideoSource& source) const {
  if (!inFrame_ || address != lastPpuReadAddr_) return std::nullopt;
  const bool isBgFetch = ntFetchCounter_ < 33 || ntFetchCounter_ >= 49;
  const unsigned scanline = ntFetchCounter_ >= 49 ? static_cast<unsigned>(scanlineCounter_) + 1U : static_cast<unsigned>(scanlineCounter_);
  const unsigned windowScanline = (scanline + windowScrollY_) % 240U;
  if (inWindow_ && isBgFetch) {
    if (overrideTileFetch_) {
      const std::uint8_t ext = pendingExtAddr_ ? source.mapperRam(*pendingExtAddr_) : 0;
      const std::uint32_t fetchAddr = (address & 0xFF8U) | (windowScanline & 7U) | ((ext & 0x3FU) << 12U) | (static_cast<std::uint32_t>(bgExtModeOffset_) << 18U);
      return readChr(fetchAddr, address, source);
    }
    return std::nullopt;  /* 细 Y 滚动已由 remapVideoRead 处理，按正常映射读。 */
  }
  if (overrideTileFetch_ && isBgFetch) {
    const std::uint8_t ext = pendingExtAddr_ ? source.mapperRam(*pendingExtAddr_) : 0;
    const std::uint32_t fetchAddr = (address & 0xFFFU) | ((ext & 0x3FU) << 12U) | (static_cast<std::uint32_t>(bgExtModeOffset_) << 18U);
    return readChr(fetchAddr, address, source);
  }
  if (spriteExtMode_ && !isBgFetch) {
    const std::uint8_t spriteIndex = oamMappings_[(ntFetchCounter_ - 33) >> 1U];
    std::uint32_t fetchAddr;
    if (largeSprites_) fetchAddr = (static_cast<std::uint32_t>(spriteExtBank_) << 21U) | (static_cast<std::uint32_t>(spriteExtData_[spriteIndex]) << 13U) | (address & 0x1FFFU);
    else fetchAddr = (static_cast<std::uint32_t>(spriteExtBank_) << 20U) | (static_cast<std::uint32_t>(spriteExtData_[spriteIndex]) << 12U) | (address & 0xFFFU);
    return readChr(fetchAddr, address, source);
  }
  return std::nullopt;
}

std::optional<std::uint8_t> Rainbow::readCpuAddress(std::uint16_t address) {
  if (address != 0x4011) return std::nullopt;
  audio_.catchUp([this] { step(); });
  if (cpuIrqAckOn4011_) ackCpuIrq();
  return static_cast<std::uint8_t>(lastOutput_ << 1U);
}

void Rainbow::step() {
  pulse1_.clock();
  pulse2_.clock();
  saw_.clock();
  const unsigned sum = pulse1_.output() + pulse2_.output() + saw_.output();
  lastOutput_ = static_cast<std::uint8_t>(sum);
  if (outputExpPin6_ || outputExpPin9_) audio_.setLevel(static_cast<double>(sum) * 75.0 * volume_ / 15.0);
}

void Rainbow::catchUp() { audio_.catchUp([this] { step(); }); }

void Rainbow::mixAudio(std::vector<float>& samples) {
  catchUp();
  audio_.mixInto(samples);
}

std::size_t Rainbow::bankSize(contracts::hardware::BankSpace space, std::uint16_t) const { return space == contracts::hardware::BankSpace::Program ? 4U * 1024U : 512U; }

unsigned Rainbow::bank(contracts::hardware::BankSpace, std::uint16_t) const { return 0; }

std::optional<std::uint32_t> Rainbow::stateValue(std::string_view name) const {
  if (name == "highMode") return highMode_;
  if (name == "lowMode") return lowMode_;
  if (name == "chrMode") return chrMode_;
  if (name == "chrSource") return chrSource_;
  if (name == "fpgaRamBank") return fpgaRamBank_;
  if (name == "windowEnabled") return windowEnabled_ ? 1U : 0U;
  if (name == "inFrame") return inFrame_ ? 1U : 0U;
  if (name == "scanlineCounter") return static_cast<std::uint32_t>(scanlineCounter_);
  if (name == "slIrqPending") return slIrqPending_ ? 1U : 0U;
  if (name == "cpuIrqPending") return cpuIrqPending_ ? 1U : 0U;
  if (name == "cpuIrqCounter") return cpuIrqCounter_;
  if (name == "volume") return volume_;
  if (name.size() >= 4 && name.substr(0, 4) == "high" && name.size() == 5) {
    const unsigned i = name[4] - '0';
    if (i < 8) return highBanks_[i];
  }
  if (name.size() == 4 && name.substr(0, 3) == "low") {
    const unsigned i = name[3] - '0';
    if (i < 2) return lowBanks_[i];
  }
  if (name.size() >= 4 && name.substr(0, 3) == "chr") {
    const std::string_view num = name.substr(3);
    unsigned i = 0;
    for (const char c : num) {
      if (c < '0' || c > '9') return std::nullopt;
      i = i * 10 + (c - '0');
    }
    if (i < 16) return chrBanks_[i];
  }
  if (name.size() == 3 && name.substr(0, 2) == "nt") {
    const unsigned i = name[2] - '0';
    if (i < 4) return ntBanks_[i];
  }
  if (name.size() == 5 && name.substr(0, 4) == "ntct") {
    const unsigned i = name[4] - '0';
    if (i < 4) return ntControl_[i].toByte();
  }
  return std::nullopt;
}

std::vector<contracts::hardware::CircuitStateField> Rainbow::state() const {
  std::vector<contracts::hardware::CircuitStateField> fields{
      {"highMode", highMode_, "程序页模式（$4100 位 0-2）"},
      {"lowMode", lowMode_, "$6000 页模式（$4100 位 7）"},
      {"chrMode", chrMode_, "图案页模式（$4120 位 0-2）"},
      {"chrSource", chrSource_, "图案来源（$4120 位 6-7）"},
      {"fpgaRamBank", fpgaRamBank_, "FPGA RAM 页（$4115）"},
      {"windowEnabled", windowEnabled_ ? 1U : 0U, "窗口分屏是否打开"},
      {"inFrame", inFrame_ ? 1U : 0U, "PPU 是否在帧内渲染"},
      {"scanlineCounter", static_cast<std::uint32_t>(scanlineCounter_), "扫描线计数器"},
      {"slIrqPending", slIrqPending_ ? 1U : 0U, "扫描线 IRQ 是否挂起"},
      {"cpuIrqPending", cpuIrqPending_ ? 1U : 0U, "CPU IRQ 是否挂起"},
      {"cpuIrqCounter", cpuIrqCounter_, "CPU IRQ 计数器"},
      {"volume", volume_, "音源音量"}};
  for (unsigned i = 0; i < 8; ++i) fields.push_back({"high" + std::to_string(i), highBanks_[i], "程序页寄存器 " + std::to_string(i)});
  for (unsigned i = 0; i < 2; ++i) fields.push_back({"low" + std::to_string(i), lowBanks_[i], "$6000 页寄存器 " + std::to_string(i)});
  for (unsigned i = 0; i < 16; ++i) fields.push_back({"chr" + std::to_string(i), chrBanks_[i], "图案页寄存器 " + std::to_string(i)});
  for (unsigned i = 0; i < 4; ++i) fields.push_back({"nt" + std::to_string(i), ntBanks_[i], "名称表页 " + std::to_string(i)});
  for (unsigned i = 0; i < 4; ++i) fields.push_back({"ntct" + std::to_string(i), ntControl_[i].toByte(), "名称表控制 " + std::to_string(i)});
  return fields;
}

void Rainbow::saveState(contracts::hardware::StateWriter& out) const {
  out.section(contracts::hardware::stateTag("RNBO"));
  audio_.saveState(out);
  for (const std::uint16_t v : highBanks_) out.u16(v);
  for (const std::uint16_t v : lowBanks_) out.u16(v);
  for (const std::uint16_t v : chrBanks_) out.u16(v);
  out.u8(fpgaRamBank_);
  out.u8(highMode_);
  out.u8(lowMode_);
  out.u8(chrMode_);
  out.u8(chrSource_);
  for (const std::uint8_t v : ntBanks_) out.u8(v);
  for (const NtControl& c : ntControl_) out.u8(c.toByte());
  out.boolean(windowEnabled_);
  out.boolean(spriteExtMode_);
  out.u8(bgExtModeOffset_);
  out.u8(fillModeTileIndex_);
  out.u8(fillModeAttrIndex_);
  out.u8(windowControl_.toByte());
  out.u8(windowBank_);
  out.u8(windowX1_);
  out.u8(windowX2_);
  out.u8(windowY1_);
  out.u8(windowY2_);
  out.u8(windowScrollX_);
  out.u8(windowScrollY_);
  out.boolean(inWindow_);
  out.boolean(slIrqEnabled_);
  out.boolean(slIrqPending_);
  out.u8(slIrqScanline_);
  out.u8(slIrqOffset_);
  out.u16(cpuIrqCounter_);
  out.u16(cpuIrqReloadValue_);
  out.boolean(cpuIrqEnabled_);
  out.boolean(cpuIrqPending_);
  out.boolean(cpuIrqEnableAfterAck_);
  out.boolean(cpuIrqAckOn4011_);
  out.u16(lastPpuReadAddr_);
  out.i32(scanlineCounter_);
  out.u8(ppuIdleCounter_);
  out.u8(ntReadCounter_);
  out.u8(ppuReadCounter_);
  out.boolean(inFrame_);
  out.boolean(inHBlank_);
  out.u8(jitterCounter_);
  out.boolean(parityCounter_);
  out.u8(ntFetchCounter_);
  out.boolean(overrideTileFetch_);
  out.u8(extData_);
  out.bytes(spriteExtData_);
  out.bytes(oamPosY_);
  out.bytes(oamMappings_);
  out.u8(spriteExtBank_);
  out.boolean(largeSprites_);
  out.u8(oamAddr_);
  out.u8(oamSpriteLimit_);
  out.u8(oamExtUpdatePage_);
  out.u8(oamSlowUpdatePage_);
  out.bytes(oamCode_);
  out.boolean(oamCodeLocked_);
  out.boolean(nmiVectorEnabled_);
  out.boolean(irqVectorEnabled_);
  out.u16(nmiVectorAddr_);
  out.u16(irqVectorAddr_);
  out.boolean(espEnabled_);
  out.boolean(wifiIrqEnabled_);
  out.boolean(wifiIrqPending_);
  out.boolean(dataSent_);
  out.boolean(dataReceived_);
  out.boolean(dataReady_);
  out.u8(sendSrcAddr_);
  out.u8(recvDstAddr_);
  const auto pulse = [&](const Pulse& p) {
    out.u8(p.volume);
    out.u8(p.duty);
    out.boolean(p.ignoreDuty);
    out.u16(p.frequency);
    out.boolean(p.enabled);
    out.i32(p.timer);
    out.u8(p.step);
  };
  pulse(pulse1_);
  pulse(pulse2_);
  out.u8(saw_.rate);
  out.u8(saw_.accumulator);
  out.u16(saw_.frequency);
  out.boolean(saw_.enabled);
  out.i32(saw_.timer);
  out.u8(saw_.step);
  out.boolean(outputExpPin6_);
  out.boolean(outputExpPin9_);
  out.boolean(outputTo4011_);
  out.u8(volume_);
  out.u8(lastOutput_);
}

void Rainbow::loadState(contracts::hardware::StateReader& in) {
  in.section(contracts::hardware::stateTag("RNBO"));
  audio_.loadState(in);
  for (std::uint16_t& v : highBanks_) v = in.u16();
  for (std::uint16_t& v : lowBanks_) v = in.u16();
  for (std::uint16_t& v : chrBanks_) v = in.u16();
  fpgaRamBank_ = in.u8();
  highMode_ = in.u8();
  lowMode_ = in.u8();
  chrMode_ = in.u8();
  chrSource_ = in.u8();
  for (std::uint8_t& v : ntBanks_) v = in.u8();
  for (NtControl& c : ntControl_) c.fromByte(in.u8());
  windowEnabled_ = in.boolean();
  spriteExtMode_ = in.boolean();
  bgExtModeOffset_ = in.u8();
  fillModeTileIndex_ = in.u8();
  fillModeAttrIndex_ = in.u8();
  windowControl_.fromByte(in.u8());
  windowBank_ = in.u8();
  windowX1_ = in.u8();
  windowX2_ = in.u8();
  windowY1_ = in.u8();
  windowY2_ = in.u8();
  windowScrollX_ = in.u8();
  windowScrollY_ = in.u8();
  inWindow_ = in.boolean();
  slIrqEnabled_ = in.boolean();
  slIrqPending_ = in.boolean();
  slIrqScanline_ = in.u8();
  slIrqOffset_ = in.u8();
  cpuIrqCounter_ = in.u16();
  cpuIrqReloadValue_ = in.u16();
  cpuIrqEnabled_ = in.boolean();
  cpuIrqPending_ = in.boolean();
  cpuIrqEnableAfterAck_ = in.boolean();
  cpuIrqAckOn4011_ = in.boolean();
  lastPpuReadAddr_ = in.u16();
  scanlineCounter_ = static_cast<std::int16_t>(in.i32());
  ppuIdleCounter_ = in.u8();
  ntReadCounter_ = in.u8();
  ppuReadCounter_ = in.u8();
  inFrame_ = in.boolean();
  inHBlank_ = in.boolean();
  jitterCounter_ = in.u8();
  parityCounter_ = in.boolean();
  ntFetchCounter_ = in.u8();
  overrideTileFetch_ = in.boolean();
  extData_ = in.u8();
  in.bytes(spriteExtData_);
  in.bytes(oamPosY_);
  in.bytes(oamMappings_);
  spriteExtBank_ = in.u8();
  largeSprites_ = in.boolean();
  oamAddr_ = in.u8();
  oamSpriteLimit_ = in.u8();
  oamExtUpdatePage_ = in.u8();
  oamSlowUpdatePage_ = in.u8();
  in.bytes(oamCode_);
  oamCodeLocked_ = in.boolean();
  nmiVectorEnabled_ = in.boolean();
  irqVectorEnabled_ = in.boolean();
  nmiVectorAddr_ = in.u16();
  irqVectorAddr_ = in.u16();
  espEnabled_ = in.boolean();
  wifiIrqEnabled_ = in.boolean();
  wifiIrqPending_ = in.boolean();
  dataSent_ = in.boolean();
  dataReceived_ = in.boolean();
  dataReady_ = in.boolean();
  sendSrcAddr_ = in.u8();
  recvDstAddr_ = in.u8();
  const auto pulse = [&](Pulse& p) {
    p.volume = in.u8();
    p.duty = in.u8();
    p.ignoreDuty = in.boolean();
    p.frequency = in.u16();
    p.enabled = in.boolean();
    p.timer = in.i32();
    p.step = in.u8();
  };
  pulse(pulse1_);
  pulse(pulse2_);
  saw_.rate = in.u8();
  saw_.accumulator = in.u8();
  saw_.frequency = in.u16();
  saw_.enabled = in.boolean();
  saw_.timer = in.i32();
  saw_.step = in.u8();
  outputExpPin6_ = in.boolean();
  outputExpPin9_ = in.boolean();
  outputTo4011_ = in.boolean();
  volume_ = in.u8();
  lastOutput_ = in.u8();
  pendingNt_.reset();
  pendingVideo_.reset();
  ntFetchActive_ = false;
  pendingExtAddr_.reset();
  if (highMode_ > 7 || chrMode_ > 7 || chrSource_ > 3) throw contracts::hardware::StateReader::corrupt("Rainbow 的状态超出范围");
}

}  // namespace ember::logic::hardware::mapper_chips