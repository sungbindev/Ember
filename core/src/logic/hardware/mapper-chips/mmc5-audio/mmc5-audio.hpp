/*
 * ------------------------------------------------------------------------
 * 名称：mmc5-audio.hpp
 * 说明：MMC5 的扩展音源（实现 MapperCircuit 契约）：2 个方波声道与 1 路 PCM；不含存储与页号。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-31
 * 备注：方波寄存器 $5000-$5003/$5004-$5007 与 APU 相同但没有扫频单元（$5001/$5005 无效），
 *       计时器每个 CPU 周期走一步（周期小于 8 不静音），长度计数器到 0 静音；
 *       包络与长度计数器约每 1/240 秒走一步。$5015 位 0/1 允许两个声道，读返回长度状态。
 *       PCM：$5010 位 0 选读模式——CPU 读 $8000-$BFFF 读到非零字节直接作为输出；
 *       写模式（位 0 为 0）写 $5011 的非零值作为输出；写 0 不改变输出。PCM 的 IRQ 没有做。
 *       输出极性与 APU 相反，电平是三个声道之和取负，经采样管线混入主机的声音。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <vector>

#include "contracts/hardware/expansion-audio.hpp"
#include "contracts/hardware/mapper-circuit-catalog.hpp"
#include "contracts/hardware/mapper-circuit.hpp"

namespace ember::logic::hardware::mapper_chips {

/** MMC5 的扩展音源。 */
class Mmc5Audio final : public contracts::hardware::MapperCircuit {
 public:
  explicit Mmc5Audio(const contracts::hardware::CircuitOptions& options);

  void reset() override;
  void writeRegister(std::uint16_t address, std::uint8_t value) override;
  [[nodiscard]] std::optional<std::uint8_t> readRegister(std::uint16_t address) override;

  [[nodiscard]] bool watchesCpuRead() const override { return true; }
  void onCpuRead(std::uint16_t address, std::uint8_t value) override;

  [[nodiscard]] std::size_t bankSize(contracts::hardware::BankSpace space, std::uint16_t address) const override;
  [[nodiscard]] unsigned bank(contracts::hardware::BankSpace space, std::uint16_t address) const override;

  void catchUp() override;
  [[nodiscard]] bool hasAudio() const override { return true; }
  void mixAudio(std::vector<float>& samples) override;

  [[nodiscard]] std::vector<contracts::hardware::CircuitStateField> state() const override;
  void saveState(contracts::hardware::StateWriter& out) const override;
  void loadState(contracts::hardware::StateReader& in) override;

 private:
  /** 一个方波声道（无扫频）。 */
  struct Pulse {
    std::uint8_t duty{0};
    bool lengthHalt{false};
    bool constantVolume{false};
    std::uint8_t volumePeriod{0};
    std::uint16_t period{0};
    std::int32_t timer{0};
    std::uint8_t dutyPos{0};
    std::uint8_t length{0};
    bool enabled{false};
    bool envelopeStart{false};
    std::uint8_t envelopeDivider{0};
    std::uint8_t envelopeDecay{0};

    void write(unsigned reg, std::uint8_t value);
    void clock();
    void tickEnvelope();
    void tickLength();
    [[nodiscard]] unsigned output() const;
    [[nodiscard]] unsigned volume() const { return constantVolume ? volumePeriod : envelopeDecay; }
  };

  /** 推进一个 CPU 周期并报告电平。 */
  void step();

  contracts::hardware::ExpansionAudio audio_;
  Pulse pulse1_;
  Pulse pulse2_;
  std::int32_t frameCounter_{0};
  std::int32_t frameReload_{7457};
  bool pcmReadMode_{false};
  bool pcmIrqEnabled_{false};
  std::uint8_t pcmOutput_{0};
};

}  // namespace ember::logic::hardware::mapper_chips