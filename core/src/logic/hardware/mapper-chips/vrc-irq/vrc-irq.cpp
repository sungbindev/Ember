/*
 * ------------------------------------------------------------------------
 * 名称：vrc-irq.cpp
 * 说明：VRC 系列 IRQ 计数器的实现，行为见 vrc-irq.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-30
 * ------------------------------------------------------------------------
 */

#include "logic/hardware/mapper-chips/vrc-irq/vrc-irq.hpp"

namespace ember::logic::hardware::mapper_chips {

VrcIrq::VrcIrq(contracts::hardware::IrqLine& irq, const contracts::hardware::CircuitOptions& options)
    : irq_(irq), source_(irq.addSource()), clock_(options.scheduler), domain_(options.cpuClock) {}

void VrcIrq::reset() {
  cycles_ = clock_ != nullptr ? static_cast<std::int64_t>(domain_.toCycles(clock_->now())) : 0;
  reload_ = 0;
  counter_ = 0;
  prescaler_ = 0;
  enabled_ = false;
  enabledAfterAck_ = false;
  cycleMode_ = false;
  irq_.set(source_, false);
}

void VrcIrq::resetIrq() {
  enabled_ = false;
  irq_.set(source_, false);
}

void VrcIrq::disableIrq() { resetIrq(); }

void VrcIrq::step() {
  if (!enabled_) return;
  prescaler_ -= 3;
  if (cycleMode_ || prescaler_ <= 0) {
    if (counter_ == 0xFF) {
      counter_ = reload_;
      irq_.set(source_, true);
    } else {
      ++counter_;
    }
    prescaler_ += 341;
  }
}

void VrcIrq::catchUp() {
  if (clock_ == nullptr) return;
  const std::int64_t target = static_cast<std::int64_t>(domain_.toCycles(clock_->now()));
  while (cycles_ < target) {
    ++cycles_;
    step();
  }
}

void VrcIrq::writeRegister(std::uint16_t address, std::uint8_t value) {
  catchUp();
  switch (address & 3U) {
    case 0:
      reload_ = value;
      break;
    case 1:
      enabledAfterAck_ = (value & 1U) != 0;
      enabled_ = (value & 2U) != 0;
      cycleMode_ = (value & 4U) != 0;
      if (enabled_) {
        counter_ = reload_;
        prescaler_ = 341;
      }
      irq_.set(source_, false);
      break;
    default:
      enabled_ = enabledAfterAck_;
      irq_.set(source_, false);
      break;
  }
}

std::size_t VrcIrq::bankSize(contracts::hardware::BankSpace space, std::uint16_t) const { return space == contracts::hardware::BankSpace::Program ? 8U * 1024U : 1024U; }

unsigned VrcIrq::bank(contracts::hardware::BankSpace, std::uint16_t) const { return 0; }

std::vector<contracts::hardware::CircuitStateField> VrcIrq::state() const {
  return {{"irqEnabled", enabled_ ? 1U : 0U, "IRQ 是否允许"},
          {"irqCounter", counter_, "IRQ 计数器"},
          {"irqReload", reload_, "重装值"},
          {"irqCycleMode", cycleMode_ ? 1U : 0U, "是否周期模式"}};
}

void VrcIrq::saveState(contracts::hardware::StateWriter& out) const {
  out.section(contracts::hardware::stateTag("VRIQ"));
  out.i64(cycles_);
  out.u8(reload_);
  out.u8(counter_);
  out.i32(prescaler_);
  out.boolean(enabled_);
  out.boolean(enabledAfterAck_);
  out.boolean(cycleMode_);
}

void VrcIrq::loadState(contracts::hardware::StateReader& in) {
  in.section(contracts::hardware::stateTag("VRIQ"));
  cycles_ = in.i64();
  reload_ = in.u8();
  counter_ = in.u8();
  prescaler_ = in.i32();
  enabled_ = in.boolean();
  enabledAfterAck_ = in.boolean();
  cycleMode_ = in.boolean();
}

}  // namespace ember::logic::hardware::mapper_chips