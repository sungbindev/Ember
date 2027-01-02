/*
 * ------------------------------------------------------------------------
 * 名称：bit79-board.hpp
 * 说明：普泽 Bit 79 主板：16K 程序 ROM（$C000-$FFFF）、4K 图案 ROM、2K 名称表显存、
 *       $3800 卡带切换锁存器与 $3000/$3C00 打印接口。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-30
 * 备注：$3800 的位 1 选择 $C000-$FFFF 由卡带还是内置 ROM 响应（复位后是内置 ROM），
 *       位 0 是软件用的标志位，读回锁存器的值；
 *       $8000-$BFFF 始终属于卡带；图案区在内置模式用 4K 图案 ROM（8K 空间里镜像一次），
 *       卡带模式交给卡带；名称表在插着卡带时按卡带的显存控制线镜像，
 *       没有卡带时按 PPU 地址的位 11 分两页（固件的文本屏纵向用满两页）。
 *       打印接口：写 $3000 锁存数据，写 $3C00 的位 0 下降沿把字节交给打印机，
 *       位 1 是打印机的复位线；打印机收到字节后忙一小段时间（$4017 位 2 读 0），之后回到空闲。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "contracts/hardware/bus-device.hpp"
#include "contracts/hardware/cartridge-slot.hpp"
#include "contracts/hardware/clock.hpp"
#include "contracts/hardware/parallel-port.hpp"
#include "contracts/hardware/state-stream.hpp"

namespace ember::bootstrap {

/** 普泽 Bit 79 主板。 */
class Bit79Board final {
 public:
  /** 程序 ROM、图案 ROM 与整个 ROM 文件的容量。 */
  static constexpr std::size_t PROGRAM_ROM_SIZE = 16 * 1024;
  static constexpr std::size_t PATTERN_ROM_SIZE = 4 * 1024;
  static constexpr std::size_t ROM_SIZE = PROGRAM_ROM_SIZE + PATTERN_ROM_SIZE;
  /** 名称表显存的容量。 */
  static constexpr std::size_t NAMETABLE_SIZE = 2048;
  /** 打印机收到一个字节后忙的时长（CPU 周期数）。 */
  static constexpr unsigned PRINTER_BUSY_CYCLES = 32;

  /**
   * @param rom 整个 ROM 文件：前 16K 程序 ROM，后 4K 图案 ROM。
   * @param slot 卡槽：$8000-$BFFF 与卡带模式的 $C000-$FFFF、图案区转给它。
   * @param printer 并口，选通时把锁存的数据交给它。
   * @param clock 主时钟，打印机忙的时间按它算。
   * @param cpuTicksPerCycle 每个 CPU 周期的主时钟周期数。
   * @throws shared::CoreError hardware.invalidArgument：ROM 的大小不对。
   */
  Bit79Board(std::vector<std::uint8_t> rom, contracts::hardware::CartridgeSlot& slot, contracts::hardware::ParallelPort& printer, const contracts::hardware::Clock& clock,
             contracts::hardware::MasterTime cpuTicksPerCycle);

  Bit79Board(const Bit79Board&) = delete;
  Bit79Board& operator=(const Bit79Board&) = delete;

  /** CPU 总线上 $3000-$3FFF 的 I/O 设备。 */
  contracts::hardware::BusDevice& ioSide() { return ioSide_; }
  /** CPU 总线上 $8000-$FFFF 的设备（卡带窗口与内置 ROM 的切换）。 */
  contracts::hardware::BusDevice& cpuSide() { return cpuSide_; }
  /** PPU 总线上 $0000-$3EFF 的设备（图案区与名称表）。 */
  contracts::hardware::BusDevice& videoSide() { return videoSide_; }

  /** 复位清卡带切换锁存器；上电还清名称表显存与打印锁存。 */
  void reset(bool power);

  /** $3800 的位 1：现在是卡带模式（$C000-$FFFF 与图案区属于卡带）。 */
  [[nodiscard]] bool cartridgeMode() const { return (latch_ & 0x02U) != 0; }

  /** 打印机现在忙（收到字节后的一小段时间）；没接打印机时恒为不忙。 */
  [[nodiscard]] bool printerBusy() const;

  /* 调试与测试用。 */
  [[nodiscard]] const std::vector<std::uint8_t>& rom() const { return rom_; }
  [[nodiscard]] std::uint8_t latch() const { return latch_; }
  [[nodiscard]] const std::array<std::uint8_t, NAMETABLE_SIZE>& nametable() const { return nametable_; }
  [[nodiscard]] std::array<std::uint8_t, NAMETABLE_SIZE>& nametable() { return nametable_; }

  /** 存档段标 B79B；ROM 内容不存。 */
  void saveState(contracts::hardware::StateWriter& out) const;
  void loadState(contracts::hardware::StateReader& in);

 private:
  /** $3000-$3FFF 的 I/O 设备。 */
  class IoSide final : public contracts::hardware::BusDevice {
   public:
    explicit IoSide(Bit79Board& board) : board_(board) {}
    contracts::hardware::BusRead read(std::uint16_t address) override;
    contracts::hardware::BusRead peek(std::uint16_t address) override;
    void write(std::uint16_t address, std::uint8_t value) override;

   private:
    Bit79Board& board_;
  };

  /** $8000-$FFFF 的设备。 */
  class CpuSide final : public contracts::hardware::BusDevice {
   public:
    explicit CpuSide(Bit79Board& board) : board_(board) {}
    contracts::hardware::BusRead read(std::uint16_t address) override;
    contracts::hardware::BusRead peek(std::uint16_t address) override;
    void write(std::uint16_t address, std::uint8_t value) override;

   private:
    Bit79Board& board_;
  };

  /** $0000-$3EFF 的 PPU 侧设备。 */
  class VideoSide final : public contracts::hardware::BusDevice {
   public:
    explicit VideoSide(Bit79Board& board) : board_(board) {}
    contracts::hardware::BusRead read(std::uint16_t address) override;
    contracts::hardware::BusRead peek(std::uint16_t address) override;
    void write(std::uint16_t address, std::uint8_t value) override;

   private:
    Bit79Board& board_;
  };

  /** $C000-$FFFF 现在由卡带响应（位 1 已置上；空槽时开放总线）。 */
  [[nodiscard]] bool upperToCartridge() const { return cartridgeMode(); }
  /** 名称表的存储下标：插着卡带按卡带的显存控制线，没有卡带按地址位 11。 */
  [[nodiscard]] std::size_t nametableOffset(std::uint16_t address) const;

  contracts::hardware::CartridgeSlot& slot_;
  contracts::hardware::ParallelPort& printer_;
  const contracts::hardware::Clock& clock_;
  contracts::hardware::MasterTime cpuTicksPerCycle_;

  IoSide ioSide_{*this};
  CpuSide cpuSide_{*this};
  VideoSide videoSide_{*this};

  std::vector<std::uint8_t> rom_;
  std::array<std::uint8_t, NAMETABLE_SIZE> nametable_{};
  /** $3800 锁存器：位 1 卡带切换，位 0 软件标志。 */
  std::uint8_t latch_{0};
  /** $3000 锁存的打印数据。 */
  std::uint8_t printerData_{0};
  /** $3C00 上次写入的值（看位 0 的下降沿）。 */
  std::uint8_t printerControl_{0xFF};
  /** 打印机忙到这个主时钟时刻为止。 */
  contracts::hardware::MasterTime printerBusyUntil_{0};
};

}  /* namespace ember::bootstrap */
