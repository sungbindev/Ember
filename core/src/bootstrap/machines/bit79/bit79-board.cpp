/*
 * ------------------------------------------------------------------------
 * 名称：bit79-board.cpp
 * 说明：普泽 Bit 79 主板的译码实现：I/O、卡带窗口切换、图案区与名称表、打印接口。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-30
 * 备注：$3000-$3FFF 内按地址位 11-10 分四个寄存器，每 $400 镜像一次：
 *       $3000 打印数据、$3400 读（作用未确认，开放总线）、$3800 卡带切换锁存器、$3C00 打印控制。
 * ------------------------------------------------------------------------
 */

#include "bootstrap/machines/bit79/bit79-board.hpp"

#include <algorithm>
#include <utility>

#include "contracts/hardware/hardware-error.hpp"
#include "shared/errors/core-error.hpp"

namespace ember::bootstrap {

namespace hw = contracts::hardware;

namespace {

/** $3000-$3FFF 里四个寄存器由地址位 11-10 选择。 */
constexpr std::uint16_t IO_SELECT_MASK = 0x0C00;
constexpr std::uint16_t IO_PRINTER_DATA = 0x0000;
constexpr std::uint16_t IO_BANK_LATCH = 0x0800;
constexpr std::uint16_t IO_PRINTER_CONTROL = 0x0C00;

/** 打印控制（$3C00）的位 0 是选通（低有效）、位 1 是打印机复位线。 */
constexpr std::uint8_t PRINTER_STROBE_BIT = 0x01;
constexpr std::uint8_t PRINTER_RESET_BIT = 0x02;

}  /* namespace */

Bit79Board::Bit79Board(std::vector<std::uint8_t> rom, hw::CartridgeSlot& slot, hw::ParallelPort& printer, const hw::Clock& clock, hw::MasterTime cpuTicksPerCycle)
    : slot_(slot), printer_(printer), clock_(clock), cpuTicksPerCycle_(cpuTicksPerCycle), rom_(std::move(rom)) {
  if (rom_.size() != ROM_SIZE) {
    throw shared::CoreError(hw::ERROR_INVALID_ARGUMENT, "普泽 Bit 79 的 ROM 必须是 20KB（16K 程序 ROM 加 4K 图案 ROM）");
  }
}

void Bit79Board::reset(bool power) {
  latch_ = 0;
  printerBusyUntil_ = 0;
  if (power) {
    nametable_.fill(0);
    printerData_ = 0;
    printerControl_ = 0xFF;
  }
}

bool Bit79Board::printerBusy() const {
  return printer_.attached() && clock_.now() < printerBusyUntil_;
}

std::size_t Bit79Board::nametableOffset(std::uint16_t address) const {
  if (slot_.occupied()) {
    const hw::CiramControl control = slot_.ciramControl(address);
    return (control.a10 ? 0x400U : 0U) | (address & 0x3FFU);
  }
  /* 没有卡带：按 PPU 地址位 11 分两页，$2000 与 $2800 是不同的页。 */
  return ((address & 0x0800U) != 0 ? 0x400U : 0U) | (address & 0x3FFU);
}

/* ---------------------------------------------------------------- I/O（$3000-$3FFF） */

hw::BusRead Bit79Board::IoSide::read(std::uint16_t address) {
  if ((address & IO_SELECT_MASK) == IO_BANK_LATCH) return hw::driveBus(board_.latch_);
  return hw::releaseBus();
}

hw::BusRead Bit79Board::IoSide::peek(std::uint16_t address) {
  return read(address);
}

void Bit79Board::IoSide::write(std::uint16_t address, std::uint8_t value) {
  switch (address & IO_SELECT_MASK) {
    case IO_PRINTER_DATA:
      board_.printerData_ = value;
      break;
    case IO_BANK_LATCH:
      board_.latch_ = value;
      break;
    case IO_PRINTER_CONTROL: {
      /* 位 0 的下降沿：把锁存的数据交给打印机，打印机忙一小段时间。 */
      const bool strobeFell = (value & PRINTER_STROBE_BIT) == 0 && (board_.printerControl_ & PRINTER_STROBE_BIT) != 0;
      board_.printer_.setStrobeN((value & PRINTER_STROBE_BIT) != 0);
      board_.printer_.setReset((value & PRINTER_RESET_BIT) != 0);
      if (strobeFell && board_.printer_.attached()) {
        board_.printer_.writeData(board_.printerData_);
        board_.printerBusyUntil_ = board_.clock_.now() + static_cast<hw::MasterTime>(PRINTER_BUSY_CYCLES) * board_.cpuTicksPerCycle_;
      }
      board_.printerControl_ = value;
      break;
    }
    default:
      break;
  }
}

/* ---------------------------------------------------------------- 程序窗口（$8000-$FFFF） */

hw::BusRead Bit79Board::CpuSide::read(std::uint16_t address) {
  if (address >= 0xC000U && !board_.upperToCartridge()) {
    return hw::driveBus(board_.rom_[address - 0xC000U]);
  }
  return board_.slot_.cpuSide().read(address);
}

hw::BusRead Bit79Board::CpuSide::peek(std::uint16_t address) {
  if (address >= 0xC000U && !board_.upperToCartridge()) {
    return hw::driveBus(board_.rom_[address - 0xC000U]);
  }
  return board_.slot_.cpuSide().peek(address);
}

void Bit79Board::CpuSide::write(std::uint16_t address, std::uint8_t value) {
  if (address >= 0xC000U && !board_.upperToCartridge()) return;
  board_.slot_.cpuSide().write(address, value);
}

/* ---------------------------------------------------------------- PPU 侧（$0000-$3EFF） */

hw::BusRead Bit79Board::VideoSide::read(std::uint16_t address) {
  if (address < 0x2000U) {
    if (board_.cartridgeMode()) return board_.slot_.ppuSide().read(address);
    return hw::driveBus(board_.rom_[PROGRAM_ROM_SIZE + (address & (PATTERN_ROM_SIZE - 1))]);
  }
  if (board_.slot_.occupied()) {
    const hw::CiramControl control = board_.slot_.ciramControl(address);
    if (!control.enable) return board_.slot_.ppuSide().read(address);
    board_.slot_.videoAddress(address);
  }
  return hw::driveBus(board_.nametable_[board_.nametableOffset(address)]);
}

hw::BusRead Bit79Board::VideoSide::peek(std::uint16_t address) {
  if (address < 0x2000U) {
    if (board_.cartridgeMode()) return board_.slot_.ppuSide().peek(address);
    return hw::driveBus(board_.rom_[PROGRAM_ROM_SIZE + (address & (PATTERN_ROM_SIZE - 1))]);
  }
  if (board_.slot_.occupied()) {
    const hw::CiramControl control = board_.slot_.ciramControl(address);
    if (!control.enable) return board_.slot_.ppuSide().peek(address);
  }
  return hw::driveBus(board_.nametable_[board_.nametableOffset(address)]);
}

void Bit79Board::VideoSide::write(std::uint16_t address, std::uint8_t value) {
  if (address < 0x2000U) {
    if (board_.cartridgeMode()) board_.slot_.ppuSide().write(address, value);
    return;
  }
  if (board_.slot_.occupied()) {
    const hw::CiramControl control = board_.slot_.ciramControl(address);
    if (!control.enable) {
      board_.slot_.ppuSide().write(address, value);
      return;
    }
    board_.slot_.videoAddress(address);
  }
  board_.nametable_[board_.nametableOffset(address)] = value;
}

/* ---------------------------------------------------------------- 存档与读档 */

void Bit79Board::saveState(hw::StateWriter& out) const {
  out.section(hw::stateTag("B79B"));
  out.u32(latch_);
  out.u32(printerData_);
  out.u32(printerControl_);
  out.bytes(nametable_);
}

void Bit79Board::loadState(hw::StateReader& in) {
  in.section(hw::stateTag("B79B"));
  latch_ = static_cast<std::uint8_t>(in.u32());
  printerData_ = static_cast<std::uint8_t>(in.u32());
  printerControl_ = static_cast<std::uint8_t>(in.u32());
  in.bytes(nametable_);
  printerBusyUntil_ = 0;
}

}  /* namespace ember::bootstrap */
