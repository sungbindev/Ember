/*
 * ------------------------------------------------------------------------
 * 名称：drip.hpp
 * 说明：Drip Game 的卡带电路（实现 MapperCircuit 契约）：2 个 FIFO 采样声道、
 *       2 组各 1K 的扩展属性表与名称表属性字节的替换；不含程序/图案页号。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-30
 * 备注：声道寄存器（按地址 & 3，声道 0 在 $8000-$8003、声道 1 在 $8004-$8007）：
 *       0 清 FIFO 并静音、1 写入 FIFO（空时立即开始播放）、2 周期低 8 位、3 周期高 4 位与音量；
 *       每周期个 CPU 周期从 FIFO 取一个字节输出（$80 为中心电平）乘音量。
 *       $800A 写镜像（低 2 位：0 垂直 1 水平 2 单屏 0 3 单屏 1）与扩展属性允许（位 2）。
 *       $C000-$FFFF 写扩展属性表（$C000-$C7FF 的镜像，位 10 选组）。
 *       扩展属性打开时，PPU 取属性字节（名称表内偏移 $3C0-$3FF）返回按镜像选组的
 *       最近一次名称表取指地址对应的表项（低 2 位复制到四个调色板位置）。
 *       IRQ 计数器与换页由插件脚本处理，不在本电路。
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

/** Drip Game 的卡带电路（声音与扩展属性）。 */
class Drip final : public contracts::hardware::MapperCircuit {
 public:
  explicit Drip(const contracts::hardware::CircuitOptions& options);

  void reset() override;
  void writeRegister(std::uint16_t address, std::uint8_t value) override;
  [[nodiscard]] std::optional<std::uint8_t> readRegister(std::uint16_t address) override;

  [[nodiscard]] std::size_t bankSize(contracts::hardware::BankSpace space, std::uint16_t address) const override;
  [[nodiscard]] unsigned bank(contracts::hardware::BankSpace space, std::uint16_t address) const override;

  void onVideoAddress(std::uint16_t address) override;
  [[nodiscard]] bool readsNametable() const override { return true; }
  [[nodiscard]] std::optional<std::uint8_t> readNametable(std::uint16_t address, const contracts::hardware::VideoSource& source) const override;

  void catchUp() override;
  [[nodiscard]] bool hasAudio() const override { return true; }
  void mixAudio(std::vector<float>& samples) override;

  [[nodiscard]] std::vector<contracts::hardware::CircuitStateField> state() const override;
  void saveState(contracts::hardware::StateWriter& out) const override;
  void loadState(contracts::hardware::StateReader& in) override;

 private:
  /** 一个 FIFO 采样声道。 */
  struct Channel {
    std::array<std::uint8_t, 256> buffer{};
    std::uint8_t readPos{0};
    std::uint8_t writePos{0};
    bool full{false};
    bool empty{true};
    std::uint16_t frequency{0};
    std::uint16_t timer{0};
    std::uint8_t volume{0};
    int output{0};

    void clock();
    void write(std::uint16_t addr, std::uint8_t value);
    [[nodiscard]] std::uint8_t status() const { return (full ? 0x80U : 0U) | (empty ? 0x40U : 0U); }
  };

  void step();

  contracts::hardware::ExpansionAudio audio_;
  std::array<Channel, 2> channels_{};
  std::array<std::array<std::uint8_t, 0x400>, 2> attributes_{};
  unsigned mirroring_{0};
  bool extEnabled_{false};
  unsigned lastFetch_{0};
};

}  // namespace ember::logic::hardware::mapper_chips