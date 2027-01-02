/*
 * ------------------------------------------------------------------------
 * 名称：vrc-irq.hpp
 * 说明：VRC 系列的 IRQ 计数器（实现 MapperCircuit 契约）：VRC6 与 VRC7 共用；不含存储与页号。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-30
 * 备注：寄存器（按地址低 2 位）：0 重装值；1 控制（位 0 应答后仍允许、位 1 允许、位 2 周期模式），
 *       允许时装入重装值、预分频置 341 并撤销 IRQ；2 应答（允许位回到“应答后仍允许”，撤销 IRQ）。
 *       每个 CPU 周期预分频减 3；周期模式每周期走一步，扫描线模式预分频到 0 以下才走一步并加 341；
 *       计数器递增到 $FF 时装入重装值并拉低 IRQ。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <vector>

#include "contracts/hardware/irq-line.hpp"
#include "contracts/hardware/mapper-circuit-catalog.hpp"
#include "contracts/hardware/mapper-circuit.hpp"

namespace ember::logic::hardware::mapper_chips {

/** VRC 系列的 IRQ 计数器。 */
class VrcIrq final : public contracts::hardware::MapperCircuit {
 public:
  VrcIrq(contracts::hardware::IrqLine& irq, const contracts::hardware::CircuitOptions& options);

  void reset() override;
  void resetIrq() override;
  void disableIrq() override;
  void writeRegister(std::uint16_t address, std::uint8_t value) override;

  [[nodiscard]] std::size_t bankSize(contracts::hardware::BankSpace space, std::uint16_t address) const override;
  [[nodiscard]] unsigned bank(contracts::hardware::BankSpace space, std::uint16_t address) const override;

  void catchUp() override;

  [[nodiscard]] std::vector<contracts::hardware::CircuitStateField> state() const override;
  void saveState(contracts::hardware::StateWriter& out) const override;
  void loadState(contracts::hardware::StateReader& in) override;

 private:
  void step();

  contracts::hardware::IrqLine& irq_;
  contracts::hardware::SignalSource source_;
  contracts::hardware::Scheduler* clock_{nullptr};
  contracts::hardware::ClockDomain domain_{1};
  std::int64_t cycles_{0};
  std::uint8_t reload_{0};
  std::uint8_t counter_{0};
  std::int32_t prescaler_{0};
  bool enabled_{false};
  bool enabledAfterAck_{false};
  bool cycleMode_{false};
};

}  // namespace ember::logic::hardware::mapper_chips