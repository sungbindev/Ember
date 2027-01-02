/*
 * ------------------------------------------------------------------------
 * 名称：vrc6-audio.hpp
 * 说明：VRC6 的扩展音源（实现 MapperCircuit 契约）：2 个方波声道与 1 个锯齿波声道；不含存储与页号。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-30
 * 备注：寄存器按地址 & $F003 译码：$9000-$9002 方波 1、$A000-$A002 方波 2、$B000-$B002 锯齿波、
 *       $9003 位 0 暂停全部声道、位 2-1 频率移位（0/4/8 位，三个声道共用）。
 *       方波：寄存器 0 位 3-0 音量、位 6-4 占空、位 7 忽略占空（恒输出音量）；
 *       寄存器 1 周期低 8 位、寄存器 2 位 3-0 周期高 4 位、位 7 允许（清除时相位归零）；
 *       每（周期>>移位）+1 个 CPU 周期相位走一步（16 步），相位不大于占空时输出音量。
 *       锯齿波：寄存器 0 位 5-0 累加速率；每（周期>>移位）+1 个周期相位走一步（14 步），
 *       第 0 步累加器清零、偶数步加速率，输出累加器高 5 位；清除允许位时累加器与相位归零。
 *       输出电平是三个声道之和，经采样管线混入主机的声音。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <vector>

#include "contracts/hardware/expansion-audio.hpp"
#include "contracts/hardware/mapper-circuit-catalog.hpp"
#include "contracts/hardware/mapper-circuit.hpp"

namespace ember::logic::hardware::mapper_chips {

/** VRC6 的扩展音源。 */
class Vrc6Audio final : public contracts::hardware::MapperCircuit {
 public:
  explicit Vrc6Audio(const contracts::hardware::CircuitOptions& options);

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
  /** 一个方波声道。 */
  struct Pulse {
    std::uint8_t volume{0};
    std::uint8_t duty{0};
    bool ignoreDuty{false};
    std::uint16_t frequency{0};
    bool enabled{false};
    std::int32_t timer{1};
    std::uint8_t step{0};

    void clock(unsigned shift);
    [[nodiscard]] unsigned output() const;
  };

  /** 推进一个 CPU 周期并报告电平。 */
  void step();

  contracts::hardware::ExpansionAudio audio_;
  Pulse pulse1_;
  Pulse pulse2_;
  struct {
    std::uint8_t rate{0};
    std::uint8_t accumulator{0};
    std::uint16_t frequency{0};
    bool enabled{false};
    std::int32_t timer{1};
    std::uint8_t step{0};
  } saw_;
  unsigned shift_{0};
  bool halt_{false};
};

}  // namespace ember::logic::hardware::mapper_chips