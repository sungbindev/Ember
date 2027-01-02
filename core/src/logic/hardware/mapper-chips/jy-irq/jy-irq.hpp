/*
 * ------------------------------------------------------------------------
 * 名称：jy-irq.hpp
 * 说明：JY 公司 ASIC 的 IRQ 计数器（实现 MapperCircuit 契约）：mapper 电路（装在卡带上），
 *       $C000-$C007 的 8 个寄存器与带预分频的 8 位 IRQ 计数器；不含存储、不给页号。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-30
 * 备注：计数源四选一：CPU 的每个总线周期、PPU 地址线 A12 的上升沿（不滤波）、
 *       PPU 对显存的每次读、CPU 的每个写周期；由宿主逐次通知，原生计数，不进脚本。
 *       寄存器（按地址低 3 位）：0 位 0 允许 IRQ（为 0 关闭并撤销）；1 位 7-6 计数方向（1 递增、2 递减）、
 *       位 2 预分频只取低 3 位、位 1-0 计数源、位 3 特别模式；2 关闭并撤销；3 允许；
 *       4 预分频初值（写入值与异或寄存器相异或）；5 计数器初值（同样相异或）；6 异或寄存器；7 特别模式寄存器。
 *       每个计数事件：预分频按方向走一步（递增到 0 或递减到 0 时计数器走一步，预分频按位宽回绕）；
 *       计数器递增到 0 或递减到 $FF 且允许时拉低 IRQ 线。特别模式与它的寄存器保存但不影响计数（行为未确认）。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <vector>

#include "contracts/hardware/irq-line.hpp"
#include "contracts/hardware/mapper-circuit.hpp"
#include "contracts/hardware/state-stream.hpp"

namespace ember::logic::hardware::mapper_chips {

/** JY 公司 ASIC 的 IRQ 计数器（不含存储与页号）。 */
class JyIrq final : public contracts::hardware::MapperCircuit {
 public:
  /** @param irq IRQ 线，本芯片在其上登记一个来源。 */
  explicit JyIrq(contracts::hardware::IrqLine& irq);

  /** 上电：全部寄存器与计数器清零，撤销 IRQ。 */
  void reset() override;

  /** 清允许位并撤销 IRQ，计数器保持。 */
  void resetIrq() override;

  /** 关闭 IRQ 并撤销（等同写寄存器 2）。 */
  void disableIrq() override;

  /** 对 $C000-$C007 的写入：按地址低 3 位分到各寄存器。 */
  void writeRegister(std::uint16_t address, std::uint8_t value) override;

  /** 没有页号：程序页与图案页都给出 8K/1K 的固定页 0（本电路不参与换页，接线里不引用它）。 */
  [[nodiscard]] std::size_t bankSize(contracts::hardware::BankSpace space, std::uint16_t address) const override;
  [[nodiscard]] unsigned bank(contracts::hardware::BankSpace space, std::uint16_t address) const override;

  /** A12 上升沿（不滤波）：计数源为 A12 时走一步。 */
  void onVideoAddress(std::uint16_t address) override;

  [[nodiscard]] bool watchesVideoRead() const override { return true; }
  void onVideoRead(std::uint16_t address) override;
  [[nodiscard]] bool watchesCpuCycle() const override { return true; }
  void onCpuCycle() override;
  [[nodiscard]] bool watchesCpuWrite() const override { return true; }
  void onCpuWrite(std::uint16_t address) override;

  /** 内部状态：irqEnabled、irqSource、irqDirection、irqPrescaler、irqCounter、irqXor。 */
  [[nodiscard]] std::vector<contracts::hardware::CircuitStateField> state() const override;

  /** 存档：全部寄存器、计数器与 A12 电平。 */
  void saveState(contracts::hardware::StateWriter& out) const override {
    out.section(contracts::hardware::stateTag("JYIQ"));
    out.boolean(enabled_);
    out.u8(source_);
    out.u8(direction_);
    out.boolean(smallPrescaler_);
    out.u8(prescaler_);
    out.u8(counter_);
    out.u8(xor_);
    out.boolean(funkyMode_);
    out.u8(funkyReg_);
    out.boolean(a12High_);
  }

  void loadState(contracts::hardware::StateReader& in) override {
    in.section(contracts::hardware::stateTag("JYIQ"));
    enabled_ = in.boolean();
    source_ = in.u8();
    direction_ = in.u8();
    smallPrescaler_ = in.boolean();
    prescaler_ = in.u8();
    counter_ = in.u8();
    xor_ = in.u8();
    funkyMode_ = in.boolean();
    funkyReg_ = in.u8();
    a12High_ = in.boolean();
    if (source_ > 3 || direction_ > 3) throw contracts::hardware::StateReader::corrupt("JY IRQ 的计数源或方向超出范围");
  }

 private:
  /** 一个计数事件：预分频走一步，到点时计数器走一步并按条件发 IRQ。 */
  void tick();

  contracts::hardware::IrqLine& irq_;
  contracts::hardware::SignalSource sourceSignal_;
  bool enabled_{false};
  /** 计数源：0 CPU 周期、1 A12 上升沿、2 PPU 读、3 CPU 写。 */
  std::uint8_t source_{0};
  /** 计数方向：1 递增、2 递减，其余不动计数器。 */
  std::uint8_t direction_{0};
  bool smallPrescaler_{false};
  std::uint8_t prescaler_{0};
  std::uint8_t counter_{0};
  std::uint8_t xor_{0};
  bool funkyMode_{false};
  std::uint8_t funkyReg_{0};
  bool a12High_{false};
};

}  // namespace ember::logic::hardware::mapper_chips