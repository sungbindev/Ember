/*
 * ------------------------------------------------------------------------
 * 名称：jy-irq.cpp
 * 说明：JY 公司 ASIC 的 IRQ 计数器的实现，行为见 jy-irq.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-30
 * ------------------------------------------------------------------------
 */

#include "logic/hardware/mapper-chips/jy-irq/jy-irq.hpp"

namespace ember::logic::hardware::mapper_chips {

JyIrq::JyIrq(contracts::hardware::IrqLine& irq) : irq_(irq), sourceSignal_(irq.addSource()) {}

void JyIrq::reset() {
  enabled_ = false;
  source_ = 0;
  direction_ = 0;
  smallPrescaler_ = false;
  prescaler_ = 0;
  counter_ = 0;
  xor_ = 0;
  funkyMode_ = false;
  funkyReg_ = 0;
  a12High_ = false;
  irq_.set(sourceSignal_, false);
}

void JyIrq::resetIrq() {
  enabled_ = false;
  irq_.set(sourceSignal_, false);
}

void JyIrq::disableIrq() { resetIrq(); }

void JyIrq::writeRegister(std::uint16_t address, std::uint8_t value) {
  switch (address & 7U) {
    case 0:
      enabled_ = (value & 1U) != 0;
      if (!enabled_) irq_.set(sourceSignal_, false);
      break;
    case 1:
      direction_ = (value >> 6) & 3U;
      funkyMode_ = (value & 0x08U) != 0;
      smallPrescaler_ = (value & 0x04U) != 0;
      source_ = value & 3U;
      break;
    case 2:
      resetIrq();
      break;
    case 3:
      enabled_ = true;
      break;
    case 4:
      prescaler_ = value ^ xor_;
      break;
    case 5:
      counter_ = value ^ xor_;
      break;
    case 6:
      xor_ = value;
      break;
    default:
      funkyReg_ = value;
      break;
  }
}

std::size_t JyIrq::bankSize(contracts::hardware::BankSpace space, std::uint16_t) const { return space == contracts::hardware::BankSpace::Program ? 8U * 1024U : 1024U; }

unsigned JyIrq::bank(contracts::hardware::BankSpace, std::uint16_t) const { return 0; }

void JyIrq::onVideoAddress(std::uint16_t address) {
  const bool high = (address & 0x1000U) != 0;
  if (source_ == 1 && high && !a12High_) tick();
  a12High_ = high;
}

void JyIrq::onVideoRead(std::uint16_t) {
  if (source_ == 2) tick();
}

void JyIrq::onCpuCycle() {
  if (source_ == 0) tick();
}

void JyIrq::onCpuWrite(std::uint16_t) {
  if (source_ == 3) tick();
}

void JyIrq::tick() {
  const std::uint8_t mask = smallPrescaler_ ? 0x07U : 0xFFU;
  std::uint8_t prescaler = prescaler_ & mask;
  bool clock = false;
  if (direction_ == 1) {
    ++prescaler;
    clock = (prescaler & mask) == 0;
  } else if (direction_ == 2) {
    --prescaler;
    clock = prescaler == 0;
  }
  prescaler_ = static_cast<std::uint8_t>((prescaler_ & ~mask) | (prescaler & mask));
  if (!clock) return;
  if (direction_ == 1) {
    ++counter_;
    if (counter_ == 0 && enabled_) irq_.set(sourceSignal_, true);
  } else if (direction_ == 2) {
    --counter_;
    if (counter_ == 0xFF && enabled_) irq_.set(sourceSignal_, true);
  }
}

std::vector<contracts::hardware::CircuitStateField> JyIrq::state() const {
  return {{"irqEnabled", enabled_ ? 1U : 0U, "IRQ 是否允许"},
          {"irqSource", source_, "计数源（0 CPU 周期、1 A12 上升沿、2 PPU 读、3 CPU 写）"},
          {"irqDirection", direction_, "计数方向（1 递增、2 递减）"},
          {"irqPrescaler", prescaler_, "预分频计数器"},
          {"irqCounter", counter_, "IRQ 计数器"},
          {"irqXor", xor_, "写初值时的异或寄存器"}};
}

}  // namespace ember::logic::hardware::mapper_chips