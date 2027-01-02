/*
 * ------------------------------------------------------------------------
 * 名称：avcard-board.hpp
 * 说明：声像卡的卡上电路：普里奇（PRG 16K）与奇老师（PRG 32K）两种。
 *       磁带机放出声像磁带，右声道是数据线，卡上的电路取数据。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-31
 * 备注：普里奇：$8000-$9FFF 写入时按（原输出、地址位 2 与 1、数据低 4 位、
 *       磁带电平）算出 PAL 逻辑的新输出并锁存（读恒为 0），$A000-$BFFF 读出锁存值；
 *       $C000-$DFFF 是 8K RAM；$E000-$FFFF 是 PRG 的后 8K；CHR 用 8K CHR RAM。
 *       奇老师：数据线每个下降沿向 CPU 发一次中断，$9000-$9FFF 读到累计的计时并撤销
 *       中断；$A000-$B7FF 读 0；$8000-$8FFF 是 1K RAM（镜像）；$C000-$FFFF 是 PRG 的
 *       后 16K；CHR 用 8K CHR RAM。两种都是水平名称表镜像。
 *       复位（软、硬）都把逻辑状态回初始值并重设磁带比较器；上电另清 RAM 与 CHR RAM。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "contracts/hardware/cartridge.hpp"
#include "contracts/hardware/irq-output.hpp"
#include "contracts/hardware/tape-deck.hpp"
#include "logic/hardware/ram/ram-block.hpp"

namespace ember::bootstrap {

/** 声像卡的两种卡。 */
enum class AvcardVariant : std::uint8_t {
  /** 普里奇：PAL 逻辑锁存，PRG 16K。 */
  Plq,
  /** 奇老师：下降沿计时与中断，PRG 32K。 */
  Qls
};

/** 声像卡的卡上电路，作为卡带插在主机自己的卡槽里。 */
class AvcardBoard final : public contracts::hardware::Cartridge {
 public:
  /** PRG 与 CHR RAM 的容量。 */
  static constexpr std::size_t PLQ_ROM_SIZE = 16 * 1024;
  static constexpr std::size_t QLS_ROM_SIZE = 32 * 1024;
  static constexpr std::size_t PLQ_RAM_SIZE = 8 * 1024;
  static constexpr std::size_t QLS_RAM_SIZE = 1024;
  static constexpr std::size_t CHR_RAM_SIZE = 8 * 1024;
  /** 奇老师的计时折算：磁带时间按 1764/960 折成计时（采样通知的单位是 1/8 个采样）。 */
  static constexpr std::uint32_t TICK_SCALE_NUMERATOR = 1764;
  static constexpr std::uint32_t TICK_SCALE_DENOMINATOR = 960;

  /**
   * @param variant 卡的种类。
   * @param rom 整个 PRG（普里奇 16K、奇老师 32K，不带文件头）。
   * @param tape 磁带机的数据线，必须活到板卡销毁。
   * @param irq 卡槽的中断引脚（奇老师的下降沿经它发中断）。
   * @throws shared::CoreError hardware.invalidArgument：ROM 的大小不对。
   */
  AvcardBoard(AvcardVariant variant, std::vector<std::uint8_t> rom, contracts::hardware::TapeLine& tape, contracts::hardware::IrqOutput& irq);
  ~AvcardBoard() override;

  AvcardBoard(const AvcardBoard&) = delete;
  AvcardBoard& operator=(const AvcardBoard&) = delete;

  contracts::hardware::BusDevice& cpuSide() override { return cpuSide_; }
  contracts::hardware::BusDevice& ppuSide() override { return ppuSide_; }
  [[nodiscard]] contracts::hardware::CiramControl ciramControl(std::uint16_t ppuAddress) const override;
  void reset(bool power) override;
  void input(const contracts::hardware::InputEvent& event) override { static_cast<void>(event); }
  /** 存档段标 AVDB；ROM 内容不存。 */
  void saveState(contracts::hardware::StateWriter& out) const override;
  void loadState(contracts::hardware::StateReader& in) override;

  /* 调试与测试用。 */
  [[nodiscard]] AvcardVariant variant() const { return variant_; }
  [[nodiscard]] std::uint8_t pal() const { return pal_; }
  [[nodiscard]] std::uint8_t tickCount() const { return tickCount_; }
  [[nodiscard]] std::uint32_t sampleCount() const { return sampleCount_; }
  [[nodiscard]] bool irqActive() const { return irqActive_; }
  [[nodiscard]] const std::vector<std::uint8_t>& rom() const { return prg_; }
  [[nodiscard]] const logic::hardware::RamBlock& ram() const { return ram_; }
  [[nodiscard]] logic::hardware::RamBlock& ram() { return ram_; }
  [[nodiscard]] const logic::hardware::RamBlock& chrRam() const { return chrRam_; }
  [[nodiscard]] logic::hardware::RamBlock& chrRam() { return chrRam_; }

 private:
  /** CPU 总线上 $4020-$FFFF 的设备。 */
  class CpuSide final : public contracts::hardware::BusDevice {
   public:
    explicit CpuSide(AvcardBoard& board) : board_(board) {}
    contracts::hardware::BusRead read(std::uint16_t address) override;
    contracts::hardware::BusRead peek(std::uint16_t address) override;
    void write(std::uint16_t address, std::uint8_t value) override;

   private:
    AvcardBoard& board_;
  };

  /** PPU 总线上图案区的设备（CHR RAM）；名称表由主板显存响应。 */
  class PpuSide final : public contracts::hardware::BusDevice {
   public:
    explicit PpuSide(AvcardBoard& board) : board_(board) {}
    contracts::hardware::BusRead read(std::uint16_t address) override;
    contracts::hardware::BusRead peek(std::uint16_t address) override;
    void write(std::uint16_t address, std::uint8_t value) override;

   private:
    AvcardBoard& board_;
  };

  /** 普里奇写 $8000-$9FFF 时 PAL 的新输出：sel 是地址位 2、1，data 是数据低 4 位，tape 是磁带电平。 */
  [[nodiscard]] std::uint8_t nextPal(std::uint8_t reg, std::uint8_t sel, std::uint8_t data, bool tape) const;
  /** 奇老师：数据线翻转的时刻累加时间，下降沿折成计时并发中断。 */
  void onTapeEdge(bool level, std::uint32_t units);
  /** 按卡的种类设置磁带数据线的比较器（普里奇带 20 毫秒的自适应归一）。 */
  void applyComparator();
  /** 读寄存器；release 为 false 时不撤销中断（调试 peek 用）。 */
  [[nodiscard]] contracts::hardware::BusRead readCpu(std::uint16_t address, bool release);

  const AvcardVariant variant_;
  contracts::hardware::TapeLine& tape_;
  contracts::hardware::IrqOutput& irq_;
  /** 奇老师的数据线翻转监听挂上了（析构时取消）。 */
  const bool tapeListening_;

  CpuSide cpuSide_{*this};
  PpuSide ppuSide_{*this};

  std::vector<std::uint8_t> prg_;
  logic::hardware::RamBlock ram_;
  logic::hardware::RamBlock chrRam_;
  /** 普里奇：PAL 逻辑的输出锁存，初始 0xFF。 */
  std::uint8_t pal_{0xFF};
  /** 奇老师：累计的计时（8 位回绕）与距上一次下降沿的磁带时间（1/8 个 96 kHz 采样）。 */
  std::uint8_t tickCount_{0};
  std::uint32_t sampleCount_{0};
  /** 奇老师：中断线现在是拉低的。 */
  bool irqActive_{false};
};

}  // namespace ember::bootstrap