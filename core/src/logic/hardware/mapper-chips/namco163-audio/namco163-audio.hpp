/*
 * ------------------------------------------------------------------------
 * 名称：namco163-audio.hpp
 * 说明：Namco 163 的扩展音源（实现 MapperCircuit 契约）：8 个波形声道，
 *       波形与寄存器共用芯片内 128 字节 RAM；不含存储与页号。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-30
 * 备注：$F800 写 RAM 地址（位 6-0）与自动递增（位 7），$4800 读写 RAM（自动递增时地址加 1，
 *       到 $7F 停），$E000 位 6 关声音。每 15 个 CPU 周期更新一个声道（从 7 往下，
 *       声道数由 $7F 位 6-4 定）：24 位相位加 18 位频率，对波形长度×2^16 取模，
 *       取波形 RAM 的 4 位采样（减 8）乘音量；输出是各声道之和 ×20/(声道数+1)。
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

/** Namco 163 的扩展音源。 */
class Namco163Audio final : public contracts::hardware::MapperCircuit {
 public:
  explicit Namco163Audio(const contracts::hardware::CircuitOptions& options);

  void reset() override;
  void writeRegister(std::uint16_t address, std::uint8_t value) override;
  [[nodiscard]] std::optional<std::uint8_t> readRegister(std::uint16_t address) override;

  [[nodiscard]] std::size_t bankSize(contracts::hardware::BankSpace space, std::uint16_t address) const override;
  [[nodiscard]] unsigned bank(contracts::hardware::BankSpace space, std::uint16_t address) const override;

  void catchUp() override;
  [[nodiscard]] bool hasAudio() const override { return true; }
  void mixAudio(std::vector<float>& samples) override;

  [[nodiscard]] std::vector<contracts::hardware::CircuitStateField> state() const override;
  void saveState(contracts::hardware::StateWriter& out) const override;
  void loadState(contracts::hardware::StateReader& in) override;

 private:
  void step();
  void updateChannel(unsigned channel);
  void updateLevel();
  [[nodiscard]] unsigned channelCount() const { return (ram_[0x7F] >> 4) & 7U; }
  [[nodiscard]] std::uint32_t phase(unsigned channel) const;
  void setPhase(unsigned channel, std::uint32_t value);

  contracts::hardware::ExpansionAudio audio_;
  std::array<std::uint8_t, 0x80> ram_{};
  std::array<int, 8> output_{};
  std::uint8_t ramPosition_{0};
  bool autoIncrement_{false};
  unsigned updateCounter_{0};
  int currentChannel_{7};
  bool disableSound_{false};
};

}  // namespace ember::logic::hardware::mapper_chips