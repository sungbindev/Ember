/*
 * ------------------------------------------------------------------------
 * 名称：mmc5.hpp
 * 说明：MMC5 电路（实现 MapperCircuit 契约）：程序页寄存器（页号与 RAM 选择由脚本经状态取走）、
 *       图案页寄存器（8 个 1K 页，背景/精灵两组按 PPU 取指自动切换）、扫描线 IRQ、硬件乘法器、
 *       1K 扩展 RAM（可当名称表或扩展属性）、填充模式名称表、垂直分屏；不含存储与音源。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-31
 * 备注：寄存器 $5100-$5206 与 $5C00-$5FFF（扩展 RAM）、读 $5204-$5206、$FFFA/$FFFB；
 *       音源寄存器 $5000-$5015 由 mmc5-audio 电路处理。
 *       扫描线判定：连续 3 次读同一个名称表地址视为新的一行（$5203 目标行、$5204 位 7 允许，
 *       读 $5204 取行内标志与 IRQ 挂起并清除，读 $FFFA/$FFFB 退出帧内状态）；
 *       帧内状态在 3 个 CPU 周期没有显存读时清除。
 *       图案组：8x8 精灵恒用 $5120-$5127；8x16 精灵按取指序号在两组间切换，
 *       帧外且最后写的是 $5120-$5127 时用第一组；页号带 $5130 的高 2 位。
 *       扩展 RAM 模式（$5104）：0/1 CPU 只写（帧外写入落 0）、2 读写、3 只读；
 *       名称表映射（$5105）每象限 2 位：0/1 主板显存页、2 扩展 RAM（模式 0/1）或全 0、3 填充模式。
 *       模式 1 的扩展属性：属性取指换成扩展 RAM 字节（高 2 位调色板复制到全部位），
 *       随后两次图案取指用它的低 6 位加 $5130 高 2 位选 4K 图案页。
 *       垂直分屏（$5200-$5202）：按取指列号与分界列进入/退出分屏区，区内名称表与属性取自
 *       扩展 RAM（纵向滚动 $5201），图案取 $5202 指定的 4K 页。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "contracts/hardware/irq-line.hpp"
#include "contracts/hardware/mapper-circuit-catalog.hpp"
#include "contracts/hardware/mapper-circuit.hpp"

namespace ember::logic::hardware::mapper_chips {

/** MMC5 电路。 */
class Mmc5 final : public contracts::hardware::MapperCircuit {
 public:
  explicit Mmc5(contracts::hardware::IrqLine& irq);

  void reset() override;
  void resetIrq() override;
  void disableIrq() override;
  void writeRegister(std::uint16_t address, std::uint8_t value) override;
  [[nodiscard]] std::optional<std::uint8_t> readRegister(std::uint16_t address) override;

  [[nodiscard]] std::vector<std::uint8_t> batteryData() const override { return {exRam_.begin(), exRam_.end()}; }
  void loadBatteryData(std::span<const std::uint8_t> data) override;
  [[nodiscard]] bool batteryDirty() const override { return exRamDirty_; }
  void clearBatteryDirty() override { exRamDirty_ = false; }

  [[nodiscard]] bool watchesCpuCycle() const override { return true; }
  void onCpuCycle() override;
  [[nodiscard]] bool watchesPpuRegisters() const override { return true; }
  void onPpuRegisterWrite(std::uint16_t address, std::uint8_t value) override;
  [[nodiscard]] bool watchesVideoRead() const override { return true; }
  void onVideoRead(std::uint16_t address) override;

  [[nodiscard]] bool readsNametable() const override { return true; }
  [[nodiscard]] std::optional<std::uint8_t> readNametable(std::uint16_t address, const contracts::hardware::VideoSource& source) const override;
  [[nodiscard]] bool takesNametableWrites() const override { return true; }
  [[nodiscard]] bool writeNametable(std::uint16_t address, std::uint8_t value) override;
  [[nodiscard]] bool readsVideo() const override { return true; }
  [[nodiscard]] std::optional<std::uint8_t> readVideo(std::uint16_t address, const contracts::hardware::VideoSource& source) const override;

  [[nodiscard]] bool takeBankChange() override;
  [[nodiscard]] std::size_t bankSize(contracts::hardware::BankSpace space, std::uint16_t address) const override;
  [[nodiscard]] unsigned bank(contracts::hardware::BankSpace space, std::uint16_t address) const override;

  [[nodiscard]] std::vector<contracts::hardware::CircuitStateField> state() const override;
  void saveState(contracts::hardware::StateWriter& out) const override;
  void loadState(contracts::hardware::StateReader& in) override;

 private:
  /** 按当前图案模式与组算出 8 个 1K 页；变化时置页号已变标志。force 为 false 时组没变就不重算。 */
  void updateChr(bool force);
  /** 扫描线判定与 IRQ 计数（每次显存读）。 */
  void detectScanline(std::uint16_t address);
  /** 名称表象限（0 到 3）在 $5105 里的映射编号。 */
  [[nodiscard]] unsigned quadrantSource(std::uint16_t address) const { return (ntMapping_ >> (((address >> 10) & 3U) * 2U)) & 3U; }

  contracts::hardware::IrqLine& irq_;
  contracts::hardware::SignalSource source_;

  std::uint8_t prgMode_{3};
  std::array<std::uint8_t, 5> prgBanks_{};
  std::uint8_t protect1_{0};
  std::uint8_t protect2_{0};

  std::uint8_t chrMode_{0};
  std::uint8_t chrUpper_{0};
  std::array<std::uint16_t, 12> chrBanks_{};
  std::uint16_t lastChrReg_{0};
  bool prevChrA_{false};
  std::array<unsigned, 8> appliedChr_{};
  bool bankChange_{false};

  std::uint8_t ntMapping_{0};
  std::uint8_t exRamMode_{0};
  std::uint8_t fillTile_{0};
  std::uint8_t fillColor_{0};
  std::array<std::uint8_t, 1024> exRam_{};
  /** 扩展 RAM 自上次清除以来被写过（随卡带存档文件保存）。 */
  bool exRamDirty_{false};

  bool splitEnabled_{false};
  bool splitRightSide_{false};
  std::uint8_t splitDelimiter_{0};
  std::uint8_t splitScroll_{0};
  std::uint8_t splitBank_{0};
  bool splitInRegion_{false};
  std::uint16_t splitTile_{0};
  std::uint32_t splitVScroll_{0};
  std::int32_t splitTileNumber_{0};

  std::uint16_t exAttrFetch_{0};
  std::int8_t exAttrCounter_{0};
  std::uint8_t exAttrBank_{0};

  std::uint8_t mul1_{0};
  std::uint8_t mul2_{0};

  std::uint8_t irqTarget_{0};
  bool irqEnabled_{false};
  std::uint8_t scanlineCounter_{0};
  bool irqPending_{false};
  bool needInFrame_{false};
  bool inFrame_{false};
  std::uint8_t ppuIdleCounter_{0};
  std::uint16_t lastReadAddr_{0};
  std::uint8_t ntReadCounter_{0};

  std::array<std::uint8_t, 8> ppuRegs_{};

  /** 最近一次显存读要替换的名称表字节（分屏/扩展属性），空表示不替换。 */
  std::optional<std::uint8_t> pendingNt_;
  /** 最近一次显存读要替换的图案字节在图案存储里的偏移，空表示不替换。 */
  std::optional<std::size_t> pendingVideo_;
};

}  // namespace ember::logic::hardware::mapper_chips