/*
 * ------------------------------------------------------------------------
 * 名称：vrc7-audio.hpp
 * 说明：VRC7 的扩展音源（实现 MapperCircuit 契约）：6 声道 FM 合成（OPLL/YM2413，VRC7 乐器组），
 *       合成核用第三方库 emu2413；不含存储与页号。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-30
 * 备注：寄存器按地址 & $F030 译码：$9010 选音源寄存器号，$9030 把数据写进选中的寄存器，
 *       静音期间这两个写入被忽略；$E000 是控制字的转发（位 6 静音，其余位由插件处理），
 *       静音期间输出电平冻结，解除静音后从冻结的电平继续。
 *       合成器每秒产出 49716 个采样（与 CPU 制式无关），每个 CPU 周期按频率比折算推进，
 *       输出电平经采样管线混入主机的声音。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "contracts/hardware/expansion-audio.hpp"
#include "contracts/hardware/mapper-circuit-catalog.hpp"
#include "contracts/hardware/mapper-circuit.hpp"

struct __OPLL;

namespace ember::logic::hardware::mapper_chips {

/** VRC7 的扩展音源。 */
class Vrc7Audio final : public contracts::hardware::MapperCircuit {
 public:
  explicit Vrc7Audio(const contracts::hardware::CircuitOptions& options);
  ~Vrc7Audio() override;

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
  /** 第三方合成核的释放器。 */
  struct OpllDeleter {
    void operator()(__OPLL* opll) const;
  };

  /** 推进一个 CPU 周期并报告电平。 */
  void step();

  contracts::hardware::ExpansionAudio audio_;
  std::unique_ptr<__OPLL, OpllDeleter> opll_;
  /** 每个 CPU 周期折算的合成器采样数。 */
  double samplesPerCycle_{0};
  /** 不足一个采样的零头。 */
  double sampleClock_{0};
  std::uint8_t currentReg_{0};
  std::int16_t lastOutput_{0};
  bool muted_{false};
};

}  // namespace ember::logic::hardware::mapper_chips