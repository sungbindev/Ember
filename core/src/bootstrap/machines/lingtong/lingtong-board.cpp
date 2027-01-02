/*
 * ------------------------------------------------------------------------
 * 名称：lingtong-board.cpp
 * 说明：灵童 SMART-128B 主板的实现：分页、位图显示、寄存器与软驱、语音、打印、游戏 IRQ 的接线。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-25
 * 备注：无
 * ------------------------------------------------------------------------
 */

#include "bootstrap/machines/lingtong/lingtong-board.hpp"

#include <algorithm>
#include <utility>

#include "contracts/hardware/hardware-error.hpp"
#include "shared/errors/core-error.hpp"

namespace ember::bootstrap {

namespace hw = contracts::hardware;

namespace {

constexpr std::uint16_t MIRROR_FIRST = 0x4000;
constexpr std::uint16_t RAM_LOW_FIRST = 0x4100;
constexpr std::uint16_t RAM_LOW_LAST = 0x4FFF;
constexpr std::uint16_t REGISTER_FIRST = 0x5000;
constexpr std::uint16_t REGISTER_LAST = 0x57FF;
constexpr std::uint16_t RAM_HIGH_FIRST = 0x5800;
constexpr std::uint16_t RAM_HIGH_LAST = 0x5FFF;
constexpr std::uint16_t WORK_RAM_FIRST = 0x6000;
constexpr std::uint16_t WINDOW_FIRST = 0x8000;
constexpr std::uint16_t DISK_FIRST = 0x5600;
constexpr std::uint8_t PRINTER_READY_BIT = 0x80;
constexpr std::uint8_t NO_DISK_BIT = 0x08;
constexpr std::uint8_t SERIAL_CLOCK_BIT = 0x10;
constexpr std::uint8_t SPEECH_READY_BIT = 0x80;
constexpr std::uint8_t PRINTER_STROBE_BIT = 0x01;
constexpr std::size_t WINDOW_SIZE = 0x2000;
constexpr std::size_t ROM_PAGE_SIZE = 0x4000;

/** $5000 低 4 位各布局对应的程序 RAM 大小；0 表示按整块 2MB 折回。 */
constexpr std::size_t DRAM_SIZES[16] = {0, 0x200000, 0x20000, 0x40000, 0x80000, 0x80000, 0x100000, 0x100000, 0, 0, 0, 0x80000, 0x80000, 0x80000, 0x80000, 0};

}  /* namespace */

LingtongBoard::LingtongBoard(std::vector<std::uint8_t> rom, logic::hardware::ShugartFloppy& floppy, logic::hardware::SpeechLpc& speech, hw::ParallelPort& printer,
                             logic::hardware::mapper_chips::Mmc3& mmc3)
    : floppy_(floppy), speech_(speech), printer_(printer), mmc3_(mmc3), rom_(std::move(rom)), dram_(DRAM_SIZE, 0), workRam_(WORK_RAM_SIZE, 0), characterRam_(CHARACTER_RAM_SIZE, 0), mirror_(MIRROR_SIZE, 0) {
  if (rom_.size() != ROM_SIZE && rom_.size() != BOOT_ROM_SIZE) throw shared::CoreError(hw::ERROR_INVALID_ARGUMENT, "灵童 SMART-128B 的 ROM 必须是 " + std::to_string(ROM_SIZE) + " 或 " + std::to_string(BOOT_ROM_SIZE) + " 字节，收到 " + std::to_string(rom_.size()) + " 字节");
  reset(true);
}

void LingtongBoard::reset(bool power) {
  if (power) {
    std::fill(dram_.begin(), dram_.end(), std::uint8_t{0});
    std::fill(workRam_.begin(), workRam_.end(), std::uint8_t{0});
    std::fill(characterRam_.begin(), characterRam_.end(), std::uint8_t{0});
    std::fill(mirror_.begin(), mirror_.end(), std::uint8_t{0});
    nametable_.fill(0);
  }
  reg5000_ = 0;
  reg5080_ = 0;
  reg5100_ = 0x1F;
  reg5180_ = 0;
  reg5388_ = 0;
  reg5400_ = 0;
  reg5580_ = 0;
  cartBank_ = 0;
  prgBank_.fill(0);
  chrBank_.fill(0);
  status5300_ = 0;
  cartRegs_ = false;
  dramWrite_ = false;
  dramOffset_.fill(0);
  mirroring_ = 0;
  quarter_.reset();
  updateProgram();
  updateCharacter();
}

/* ---------------------------------------------------------------- 分页与显示 */

void LingtongBoard::mapDram(unsigned index, std::size_t offset) {
  dramOffset_[index] = static_cast<std::uint32_t>(offset & (DRAM_SIZE - 1));
  windowSource_[index] = 1;
}

void LingtongBoard::updateProgram() {
  cartRegs_ = false;
  dramWrite_ = false;
  if ((reg5000_ & 0x40) != 0) {
    const unsigned mode = reg5000_ & 0x0FU;
    if (mode == 0x00) {
      for (unsigned i = 0; i < 4; ++i) {
        const std::size_t bank = ((static_cast<std::size_t>(reg5400_) * 4 | i) & ~static_cast<std::size_t>(reg5580_)) | (prgBank_[i] & reg5580_);
        mapDram(i, bank * WINDOW_SIZE);
      }
      dramWrite_ = true;
    } else if (mode == 0x08) {
      for (unsigned i = 0; i < 4; ++i) mapDram(i, static_cast<std::size_t>(cartBank_) * 0x8000 + i * WINDOW_SIZE);
      cartRegs_ = true;
    } else if (mode == 0x0A || mode == 0x0B) {
      const std::size_t size = mode == 0x0A ? 0x20000 : 0x40000;
      const std::size_t low = (static_cast<std::size_t>(cartBank_) * 0x4000) & (size - 1);
      mapDram(0, low);
      mapDram(1, low + WINDOW_SIZE);
      mapDram(2, size - 0x4000);
      mapDram(3, size - WINDOW_SIZE);
      cartRegs_ = true;
    } else {
      const std::size_t lastBank = (DRAM_SIZES[mode] != 0 ? DRAM_SIZES[mode] : DRAM_SIZE) / WINDOW_SIZE - 1;
      const std::size_t defaults[4] = {static_cast<std::size_t>(reg5400_) * 2, static_cast<std::size_t>(reg5400_) * 2 + 1, lastBank - 1, lastBank};
      for (unsigned i = 0; i < 4; ++i) {
        const std::size_t bank = ((defaults[i] & ~static_cast<std::size_t>(reg5580_)) | (prgBank_[i] & reg5580_)) & lastBank;
        mapDram(i, bank * WINDOW_SIZE);
      }
      dramWrite_ = true;
    }
    return;
  }
  if ((reg5080_ & 0x03) != 0) {
    windowSource_.fill(2);
    return;
  }
  const std::size_t quarter = ((reg5100_ & 0x10) != 0 ? 0x40 : 0) | ((reg5100_ & 0x04) != 0 ? 0x20 : 0);
  const std::size_t lowPage = quarter | ((reg5000_ & 0x20) != 0 ? 0x10 : 0) | (reg5000_ & 0x0FU);
  const std::size_t highPage = quarter | 0x1FU;
  for (unsigned i = 0; i < 4; ++i) {
    windowSource_[i] = 0;
    windowRomOffset_[i] = ((i < 2 ? lowPage : highPage) * ROM_PAGE_SIZE + (i & 1U) * WINDOW_SIZE) & (rom_.size() - 1);
  }
}

void LingtongBoard::updateCharacter() { quarter_.writeRegister(0, bitmapMode() ? 1 : 0); }

std::size_t LingtongBoard::cpuChrAddress(std::uint16_t address) const {
  if (bitmapMode()) return ((address & 0x1000U) != 0 ? 0x4000 : 0) | ((reg5388_ & 0x03U) << 12) | (address & 0x0FFFU);
  return (static_cast<std::size_t>(reg5388_) * 0x1000 + address) & 0x7FFFU;
}

std::size_t LingtongBoard::gameChrAddress(std::uint16_t address) const { return (static_cast<std::size_t>(chrBank_[address >> 10]) * 0x400 + (address & 0x3FFU)) & 0x7FFFU; }

std::size_t LingtongBoard::mirrorOffset(std::uint16_t index) const {
  const std::uint16_t low = index & 0x3FFU;
  switch (mirroring_) {
    case 1: return low | ((index & 0x800U) != 0 ? 0x400 : 0);
    case 2: return low;
    case 3: return 0x400 | low;
    default: return low | ((index & 0x400U) != 0 ? 0x400 : 0);
  }
}

unsigned LingtongBoard::band() const {
  const auto fields = quarter_.state();
  return fields.size() > 1 ? fields[1].value : 0;
}

/* ---------------------------------------------------------------- 寄存器 */

std::uint8_t LingtongBoard::readRegister(std::uint16_t address) {
  if (address == 0x5300) {
    status5300_ ^= SERIAL_CLOCK_BIT;
    const std::uint8_t ready = printer_.busyN() ? PRINTER_READY_BIT : 0;
    const std::uint8_t empty = floppy_.hasDisk() ? 0 : NO_DISK_BIT;
    return static_cast<std::uint8_t>(ready | empty | status5300_);
  }
  if (address == 0x50C0 || address == 0x50C1) return 0;
  if (address == 0x5700) return speech_.ready() ? SPEECH_READY_BIT : 0;
  if (address >= DISK_FIRST && address <= 0x56FF) return floppy_.read(address & 0x0FU);
  return mirror_[address - MIRROR_FIRST];
}

void LingtongBoard::writeRegister(std::uint16_t address, std::uint8_t value) {
  mirror_[address - MIRROR_FIRST] = value;
  if (address >= DISK_FIRST && address <= 0x56FF) {
    floppy_.write(address & 0x0FU, value);
    return;
  }
  if (address >= 0x5280 && address <= 0x5283) {
    mmc3_.writeRegister(static_cast<std::uint16_t>(((address & 2U) != 0 ? 0xE000 : 0xC000) | (address & 1U)), value);
    return;
  }
  if (address >= 0x5380 && address <= 0x5387) {
    chrBank_[address & 7U] = value;
    return;
  }
  switch (address) {
    case 0x5000: reg5000_ = value; updateProgram(); break;
    case 0x5080: reg5080_ = value; updateProgram(); break;
    case 0x5100:
      if ((reg5100_ & PRINTER_STROBE_BIT) != 0 && (value & PRINTER_STROBE_BIT) == 0) printer_.writeData(mirror_[0x5200 - MIRROR_FIRST]);
      reg5100_ = value;
      updateProgram();
      break;
    case 0x5180: reg5180_ = value; updateCharacter(); break;
    case 0x5300: mirroring_ = value == 0x02 ? 2 : value == 0x03 ? 3 : ((value & 0x80) != 0 ? 1 : 0); break;
    case 0x5388:
    case 0x538C: reg5388_ = value; updateCharacter(); break;
    case 0x5400: reg5400_ = value; updateProgram(); break;
    case 0x5580: reg5580_ = value; updateProgram(); break;
    case 0x5700: speech_.write(0, value); break;
    case 0x55C0:
    case 0x55C1:
    case 0x55C2:
    case 0x55C3: prgBank_[address & 3U] = value; updateProgram(); break;
    default: break;
  }
}

/* ---------------------------------------------------------------- 存储译码 */

LingtongBoard::CpuLocation LingtongBoard::locateCpu(std::uint16_t address) const {
  if (address >= RAM_LOW_FIRST && address <= RAM_LOW_LAST) return {CpuLocation::Kind::Mirror, static_cast<std::size_t>(address - MIRROR_FIRST)};
  if (address >= REGISTER_FIRST && address <= REGISTER_LAST) return {CpuLocation::Kind::Register, static_cast<std::size_t>(address - MIRROR_FIRST)};
  if (address >= RAM_HIGH_FIRST && address <= RAM_HIGH_LAST) return {CpuLocation::Kind::Mirror, static_cast<std::size_t>(address - MIRROR_FIRST)};
  if (address >= WORK_RAM_FIRST && address < WINDOW_FIRST) return {CpuLocation::Kind::WorkRam, static_cast<std::size_t>(address - WORK_RAM_FIRST)};
  if (address >= WINDOW_FIRST) {
    const unsigned i = (address - WINDOW_FIRST) >> 13;
    if (windowSource_[i] == 1) return {CpuLocation::Kind::Dram, dramOffset_[i] + (address & (WINDOW_SIZE - 1))};
    if (windowSource_[i] == 0) return {CpuLocation::Kind::Rom, windowRomOffset_[i] + (address & (WINDOW_SIZE - 1))};
    return {CpuLocation::Kind::OpenBus, 0};
  }
  return {CpuLocation::Kind::None, 0};
}

std::size_t LingtongBoard::locateVideo(std::uint16_t address, bool& isPattern) const {
  const std::uint16_t masked = address & 0x3FFFU;
  isPattern = masked < 0x2000U;
  if (!isPattern) return mirrorOffset(masked);
  if (gameChrMode()) return gameChrAddress(masked);
  return cpuChrAddress(masked);
}

hw::BusRead LingtongBoard::CpuSide::read(std::uint16_t address) {
  const CpuLocation where = board_.locateCpu(address);
  switch (where.kind) {
    case CpuLocation::Kind::Mirror: return hw::driveBus(board_.mirror_[where.offset]);
    case CpuLocation::Kind::WorkRam: return hw::driveBus(board_.workRam_[where.offset]);
    case CpuLocation::Kind::Dram: return hw::driveBus(board_.dram_[where.offset]);
    case CpuLocation::Kind::Rom: return hw::driveBus(board_.rom_[where.offset]);
    case CpuLocation::Kind::Register: return hw::driveBus(board_.readRegister(address));
    case CpuLocation::Kind::OpenBus:
    case CpuLocation::Kind::None: break;
  }
  return hw::releaseBus();
}

hw::BusRead LingtongBoard::CpuSide::peek(std::uint16_t address) {
  const CpuLocation where = board_.locateCpu(address);
  switch (where.kind) {
    case CpuLocation::Kind::Mirror: return hw::driveBus(board_.mirror_[where.offset]);
    case CpuLocation::Kind::WorkRam: return hw::driveBus(board_.workRam_[where.offset]);
    case CpuLocation::Kind::Dram: return hw::driveBus(board_.dram_[where.offset]);
    case CpuLocation::Kind::Rom: return hw::driveBus(board_.rom_[where.offset]);
    case CpuLocation::Kind::Register: return hw::driveBus(board_.mirror_[address - MIRROR_FIRST]);
    case CpuLocation::Kind::OpenBus:
    case CpuLocation::Kind::None: break;
  }
  return hw::releaseBus();
}

void LingtongBoard::CpuSide::write(std::uint16_t address, std::uint8_t value) {
  if (address >= RAM_LOW_FIRST && address <= RAM_LOW_LAST) {
    board_.mirror_[address - MIRROR_FIRST] = value;
    return;
  }
  if (address >= REGISTER_FIRST && address <= REGISTER_LAST) {
    board_.writeRegister(address, value);
    return;
  }
  if (address >= RAM_HIGH_FIRST && address <= RAM_HIGH_LAST) {
    board_.mirror_[address - MIRROR_FIRST] = value;
    return;
  }
  if (address >= WORK_RAM_FIRST && address < WINDOW_FIRST) {
    board_.workRam_[address - WORK_RAM_FIRST] = value;
    return;
  }
  if (address >= WINDOW_FIRST) {
    if (board_.cartRegs_) {
      board_.cartBank_ = value;
      board_.updateProgram();
    } else if (board_.dramWrite_) {
      const unsigned i = (address - WINDOW_FIRST) >> 13;
      board_.dram_[board_.dramOffset_[i] + (address & (WINDOW_SIZE - 1))] = value;
    }
  }
}

hw::BusRead LingtongBoard::VideoSide::read(std::uint16_t address) {
  const std::uint16_t masked = address & 0x3FFFU;
  board_.quarter_.onVideoAddress(masked);
  board_.mmc3_.onVideoAddress(masked);
  if (masked < 0x2000U) {
    if (board_.gameChrMode()) return hw::driveBus(board_.characterRam_[board_.gameChrAddress(masked)]);
    if (const auto value = board_.quarter_.readVideo(masked, board_.videoSource_); value.has_value()) return hw::driveBus(*value);
    return hw::driveBus(board_.characterRam_[board_.cpuChrAddress(masked)]);
  }
  return hw::driveBus(board_.nametable_[board_.mirrorOffset(masked)]);
}

hw::BusRead LingtongBoard::VideoSide::peek(std::uint16_t address) {
  const std::uint16_t masked = address & 0x3FFFU;
  if (masked < 0x2000U) {
    if (board_.gameChrMode()) return hw::driveBus(board_.characterRam_[board_.gameChrAddress(masked)]);
    if (const auto value = board_.quarter_.readVideo(masked, board_.videoSource_); value.has_value()) return hw::driveBus(*value);
    return hw::driveBus(board_.characterRam_[board_.cpuChrAddress(masked)]);
  }
  return hw::driveBus(board_.nametable_[board_.mirrorOffset(masked)]);
}

void LingtongBoard::VideoSide::write(std::uint16_t address, std::uint8_t value) {
  const std::uint16_t masked = address & 0x3FFFU;
  board_.quarter_.onVideoAddress(masked);
  board_.mmc3_.onVideoAddress(masked);
  if (masked < 0x2000U) {
    const std::size_t offset = board_.gameChrMode() ? board_.gameChrAddress(masked) : board_.cpuChrAddress(masked);
    board_.characterRam_[offset] = value;
  } else {
    board_.nametable_[board_.mirrorOffset(masked)] = value;
  }
}

/* ---------------------------------------------------------------- 存档 */

void LingtongBoard::saveState(hw::StateWriter& out) const {
  out.section(hw::stateTag("LTBD"));
  out.block(dram_);
  out.block(workRam_);
  out.block(characterRam_);
  out.block(mirror_);
  out.bytes(nametable_);
  out.u8(reg5000_);
  out.u8(reg5080_);
  out.u8(reg5100_);
  out.u8(reg5180_);
  out.u8(reg5388_);
  out.u8(reg5400_);
  out.u8(reg5580_);
  out.u8(cartBank_);
  out.bytes(prgBank_);
  out.bytes(chrBank_);
  out.u8(status5300_);
  out.boolean(cartRegs_);
  out.boolean(dramWrite_);
  for (const std::uint32_t offset : dramOffset_) out.u32(offset);
  out.u32(mirroring_);
  for (const unsigned source : windowSource_) out.u32(source);
  for (const std::size_t offset : windowRomOffset_) out.u64(offset);
  quarter_.saveState(out);
}

void LingtongBoard::loadState(hw::StateReader& in) {
  in.section(hw::stateTag("LTBD"));
  in.fillBlock(dram_);
  in.fillBlock(workRam_);
  in.fillBlock(characterRam_);
  in.fillBlock(mirror_);
  in.bytes(nametable_);
  reg5000_ = in.u8();
  reg5080_ = in.u8();
  reg5100_ = in.u8();
  reg5180_ = in.u8();
  reg5388_ = in.u8();
  reg5400_ = in.u8();
  reg5580_ = in.u8();
  cartBank_ = in.u8();
  in.bytes(prgBank_);
  in.bytes(chrBank_);
  status5300_ = in.u8();
  cartRegs_ = in.boolean();
  dramWrite_ = in.boolean();
  for (std::uint32_t& offset : dramOffset_) offset = in.u32();
  mirroring_ = in.u32();
  for (unsigned& source : windowSource_) source = in.u32();
  for (std::size_t& offset : windowRomOffset_) offset = static_cast<std::size_t>(in.u64());
  quarter_.loadState(in);
  if (mirroring_ > 3) throw hw::StateReader::corrupt("灵童主板的镜像方式超出范围");
}

}  /* namespace ember::bootstrap */