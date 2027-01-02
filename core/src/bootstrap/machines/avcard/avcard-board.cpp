/*
 * ------------------------------------------------------------------------
 * 名称：avcard-board.cpp
 * 说明：声像卡卡上电路的实现：地址译码、普里奇的 PAL 逻辑、奇老师的边沿计时与中断、
 *       磁带比较器与存读档。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-31
 * 备注：PAL 逻辑按地址位 2、1 分四种写法：0 直接锁存低 4 位；1 异或；2 相或；
 *       3 数据位 0 为 1 时保持并翻转对应高位、为 0 时清位且位 4 取磁带电平。
 *       输出的位 4 至 7 是方程的 q7、q6、q5、q4，下一次写入按位号当 Q4 至 Q7 读回。
 * ------------------------------------------------------------------------
 */

#include "bootstrap/machines/avcard/avcard-board.hpp"

#include <algorithm>
#include <functional>
#include <string>
#include <utility>

#include "contracts/hardware/hardware-error.hpp"
#include "contracts/hardware/state-stream.hpp"
#include "shared/errors/core-error.hpp"

namespace ember::bootstrap {

namespace hw = contracts::hardware;

namespace {

std::string variantName(AvcardVariant variant) { return variant == AvcardVariant::Plq ? "plq" : "qls"; }

std::uint8_t bit(std::uint8_t value, unsigned index) { return static_cast<std::uint8_t>((value >> index) & 1U); }

}  // namespace

AvcardBoard::AvcardBoard(AvcardVariant variant, std::vector<std::uint8_t> rom, hw::TapeLine& tape, hw::IrqOutput& irq)
    : variant_(variant),
      tape_(tape),
      irq_(irq),
      tapeListening_(variant == AvcardVariant::Qls),
      prg_(std::move(rom)),
      ram_(variant == AvcardVariant::Plq ? PLQ_RAM_SIZE : QLS_RAM_SIZE),
      chrRam_(CHR_RAM_SIZE) {
  const std::size_t expected = variant == AvcardVariant::Plq ? PLQ_ROM_SIZE : QLS_ROM_SIZE;
  if (prg_.size() != expected) {
    throw shared::CoreError(hw::ERROR_INVALID_ARGUMENT, "声像卡的 ROM 必须是 " + std::to_string(expected / 1024) + "KB，这个文件是 " + std::to_string(prg_.size()) + " 字节");
  }
  if (tapeListening_) tape_.setEdgeListener([this](bool level, std::uint32_t units) { onTapeEdge(level, units); });
  applyComparator();
}

AvcardBoard::~AvcardBoard() {
  /* 磁带机在主机之外继续存在：只取消自己的翻转监听。 */
  if (tapeListening_) tape_.setEdgeListener({});
}

void AvcardBoard::applyComparator() {
  /* 门限紧挨着（-1000 与 -999）：归一后的采样一过中点就翻转；输出取反。 */
  tape_.setComparator(hw::TapeComparator{-1000, -999, true, static_cast<std::uint16_t>(variant_ == AvcardVariant::Plq ? 20 : 0)});
}

/* ---------------------------------------------------------------- 地址译码 */

hw::BusRead AvcardBoard::readCpu(std::uint16_t address, bool release) {
  if (variant_ == AvcardVariant::Plq) {
    if (address >= 0x8000 && address <= 0x9FFF) return hw::driveBus(0);
    if (address >= 0xA000 && address <= 0xBFFF) return hw::driveBus(pal_);
    if (address >= 0xC000 && address <= 0xDFFF) return hw::driveBus(ram_.read(address & 0x1FFFU));
    if (address >= 0xE000) return hw::driveBus(prg_[0x2000U + (address & 0x1FFFU)]);
    return hw::releaseBus();
  }
  if (address >= 0x8000 && address <= 0x8FFF) return hw::driveBus(ram_.read(address & (QLS_RAM_SIZE - 1)));
  if (address >= 0x9000 && address <= 0x9FFF) {
    if (release && irqActive_) {
      irqActive_ = false;
      irq_.set(false);
    }
    return hw::driveBus(tickCount_);
  }
  if (address >= 0xA000 && address <= 0xB7FF) return hw::driveBus(0);
  if (address >= 0xC000) return hw::driveBus(prg_[0x4000U + (address & 0x3FFFU)]);
  return hw::releaseBus();
}

hw::BusRead AvcardBoard::CpuSide::read(std::uint16_t address) { return board_.readCpu(address, true); }

hw::BusRead AvcardBoard::CpuSide::peek(std::uint16_t address) { return board_.readCpu(address, false); }

void AvcardBoard::CpuSide::write(std::uint16_t address, std::uint8_t value) {
  if (board_.variant_ == AvcardVariant::Plq) {
    if (address >= 0x8000 && address <= 0x9FFF) {
      board_.pal_ = board_.nextPal(board_.pal_, static_cast<std::uint8_t>((address >> 1) & 3U), static_cast<std::uint8_t>(value & 0x0FU), board_.tape_.level());
      return;
    }
    if (address >= 0xC000 && address <= 0xDFFF) board_.ram_.write(address & 0x1FFFU, value);
    return;
  }
  if (address >= 0x8000 && address <= 0x8FFF) board_.ram_.write(address & (QLS_RAM_SIZE - 1), value);
}

hw::BusRead AvcardBoard::PpuSide::read(std::uint16_t address) {
  if (address <= 0x1FFF) return hw::driveBus(board_.chrRam_.read(address));
  return hw::releaseBus();
}

hw::BusRead AvcardBoard::PpuSide::peek(std::uint16_t address) { return read(address); }

void AvcardBoard::PpuSide::write(std::uint16_t address, std::uint8_t value) {
  if (address <= 0x1FFF) board_.chrRam_.write(address, value);
}

hw::CiramControl AvcardBoard::ciramControl(std::uint16_t ppuAddress) const {
  /* 水平镜像：$2000/$2800 一页，$2400/$2C00 另一页。 */
  return hw::CiramControl{true, (ppuAddress & 0x800U) != 0};
}

/* ---------------------------------------------------------------- PAL 逻辑 */

std::uint8_t AvcardBoard::nextPal(std::uint8_t reg, std::uint8_t sel, std::uint8_t data, bool tape) const {
  const std::uint8_t d = static_cast<std::uint8_t>(data & 0x0FU);
  const std::uint8_t old = static_cast<std::uint8_t>(reg & 0x0FU);
  std::uint8_t low = 0;
  std::uint8_t n4 = 0;
  std::uint8_t n5 = 0;
  std::uint8_t n6 = 0;
  std::uint8_t n7 = 0;
  switch (sel) {
    case 0:
      /* 低 4 位直接锁存，其余保持。 */
      low = d;
      n4 = bit(reg, 4);
      n5 = bit(reg, 5);
      n6 = bit(reg, 6);
      n7 = bit(reg, 7);
      break;
    case 1:
      /* 与原值异或。 */
      low = static_cast<std::uint8_t>(d ^ old);
      n4 = bit(low, 3);
      n5 = bit(low, 2);
      n6 = bit(low, 1);
      n7 = bit(low, 0);
      break;
    case 2:
      /* 与原值相或。 */
      low = static_cast<std::uint8_t>(d | old);
      n4 = static_cast<std::uint8_t>(bit(reg, 4) | bit(d, 3));
      n5 = static_cast<std::uint8_t>(bit(reg, 5) | bit(d, 2));
      n6 = static_cast<std::uint8_t>(bit(reg, 6) | bit(d, 1));
      n7 = static_cast<std::uint8_t>(bit(reg, 7) | bit(d, 1));
      break;
    default:
      /* 数据位 0 为 1 时原值保持、位 4 至 7 翻转对应位；
         为 0 时清掉没有对应数据位的位，位 4 取磁带电平。 */
      low = (d & 1U) != 0 ? old : static_cast<std::uint8_t>(old & d & 0x0EU);
      n4 = (d & 1U) != 0 ? static_cast<std::uint8_t>(bit(reg, 3) ^ bit(reg, 4)) : static_cast<std::uint8_t>(tape ? 1 : 0);
      n5 = static_cast<std::uint8_t>((d & 1U) & (bit(reg, 2) ^ bit(reg, 5)));
      n6 = static_cast<std::uint8_t>((d & 1U) & (bit(reg, 1) ^ bit(reg, 6)));
      n7 = static_cast<std::uint8_t>((d & 1U) & (bit(reg, 0) ^ bit(reg, 7)));
      break;
  }
  return static_cast<std::uint8_t>(low | (n7 << 4) | (n6 << 5) | (n5 << 6) | (n4 << 7));
}

/* ---------------------------------------------------------------- 边沿计时 */

void AvcardBoard::onTapeEdge(bool level, std::uint32_t units) {
  sampleCount_ += units;
  if (level) return;
  /* 下降沿：把累加的磁带时间折成计时加进计数（8 位回绕），清零并发中断。 */
  const std::uint64_t ticks = std::uint64_t{sampleCount_} * TICK_SCALE_NUMERATOR / (std::uint64_t{TICK_SCALE_DENOMINATOR} * hw::TapeLine::EDGE_UNITS_PER_SAMPLE);
  tickCount_ = static_cast<std::uint8_t>(tickCount_ + ticks);
  sampleCount_ = 0;
  irqActive_ = true;
  irq_.set(true);
}

/* ---------------------------------------------------------------- 复位 */

void AvcardBoard::reset(bool power) {
  if (power) {
    ram_.fill(0);
    chrRam_.fill(0);
  }
  pal_ = 0xFF;
  tickCount_ = 0;
  sampleCount_ = 0;
  irqActive_ = false;
  irq_.set(false);
  applyComparator();
}

/* ---------------------------------------------------------------- 存读档 */

void AvcardBoard::saveState(hw::StateWriter& out) const {
  out.section(hw::stateTag("AVDB"));
  out.text(variantName(variant_));
  ram_.saveState(out);
  chrRam_.saveState(out);
  out.u32(pal_);
  out.u32(tickCount_);
  out.u32(sampleCount_);
  out.boolean(irqActive_);
}

void AvcardBoard::loadState(hw::StateReader& in) {
  in.section(hw::stateTag("AVDB"));
  if (in.text() != variantName(variant_)) throw hw::StateReader::corrupt("存档不是同一种声像卡的存档");
  ram_.loadState(in);
  chrRam_.loadState(in);
  pal_ = static_cast<std::uint8_t>(in.u32());
  tickCount_ = static_cast<std::uint8_t>(in.u32());
  sampleCount_ = in.u32();
  irqActive_ = in.boolean();
  applyComparator();
  irq_.set(irqActive_);
}

}  // namespace ember::bootstrap