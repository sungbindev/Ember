/*
 * ------------------------------------------------------------------------
 * 名称：sunsoft-5b.hpp
 * 说明：Sunsoft 5B 扩展音源（实现 MapperCircuit 契约）：AY-3-8910 式的 3 个方波声道，
 *       带噪声发生器、包络发生器与逐声道混音；不含存储与页号。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-30
 * 备注：$C000 写寄存器号、$E000 写所选寄存器（0-15）。内部节拍是每 2 个 CPU 周期一次：
 *       方波周期寄存器（0-5，12 位）每拍递减，到 0 重装并走一步（16 步，前 8 步为高）；
 *       噪声周期（6 的低 5 位）×2 拍翻转一次 17 位线性反馈移位寄存器（位 0 与位 3 异或反馈）；
 *       包络周期（11、12，16 位）×16 拍走一步（16 步），形状由寄存器 13 低 4 位定
 *       （持续、攻击、交替、保持）；寄存器 7 位 0-2 关方波、位 3-5 关噪声；
 *       寄存器 8-10 位 4 用包络音量、否则低 4 位查音量表（每步约 3 dB）。
 *       噪声与包络的节拍比例按 AY 的通用行为实现，与真机的比例未核实。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "contracts/hardware/expansion-audio.hpp"
#include "contracts/hardware/mapper-circuit-catalog.hpp"
#include "contracts/hardware/mapper-circuit.hpp"

namespace ember::logic::hardware::mapper_chips {

/** Sunsoft 5B 扩展音源。 */
class Sunsoft5b final : public contracts::hardware::MapperCircuit {
 public:
  explicit Sunsoft5b(const contracts::hardware::CircuitOptions& options);

  void reset() override;
  void writeRegister(std::uint16_t address, std::uint8_t value) override;

  [[nodiscard]] std::size_t bankSize(contracts::hardware::BankSpace space, std::uint16_t address) const override;
  [[nodiscard]] unsigned bank(contracts::hardware::BankSpace space, std::uint16_t address) const override;

  void catchUp() override;
  [[nodiscard]] bool hasAudio() const override { return true; }
  void mixAudio(std::vector<float>& samples) override;

  [[nodiscard]] std::vector<contracts::hardware::CircuitStateField> state() const override;
  void saveState(contracts::hardware::StateWriter& out) const override;
  void loadState(contracts::hardware::StateReader& in) override;

 private:
  /** 推进一个 CPU 周期并报告电平。 */
  void step();
  /** 一个内部节拍（每 2 个 CPU 周期）：方波、噪声、包络。 */
  void tick();
  /** 写包络形状寄存器：复位步数与攻击方向。 */
  void writeEnvelopeShape(std::uint8_t value);
  /** 三个声道现在的混音电平。 */
  [[nodiscard]] unsigned level() const;

  contracts::hardware::ExpansionAudio audio_;
  std::array<std::uint8_t, 16> registers_{};
  std::uint8_t currentRegister_{0};
  std::array<std::int32_t, 3> toneTimer_{};
  std::array<std::uint8_t, 3> toneStep_{};
  std::int32_t noiseTimer_{0};
  std::uint32_t noiseShift_{1};
  std::int32_t envelopeTimer_{0};
  unsigned envelopeStep_{0};
  unsigned envelopeVolume_{0};
  bool envelopeAttack_{false};
  bool envelopeHeld_{false};
  bool tickPhase_{false};
};

}  // namespace ember::logic::hardware::mapper_chips