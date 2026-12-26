/*
 * ------------------------------------------------------------------------
 * 名称：lingtong-board.hpp
 * 说明：灵童 SMART-128B 主板的存储与寄存器：2MB 闪存（含电子盘）或 32K 引导 BIOS、1MB 程序 RAM、8K 工作 RAM、
 *       32K 图案 RAM、2K 名称表显存、寄存器镜像，以及分页、位图显示、游戏卡槽、
 *       软驱、语音、打印机与 MMC3 游戏IRQ 计数器的接线。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-25
 * 备注：这是机型自己的胶合逻辑，只由 lingtong.cpp 创建并挂到总线上。
 *       CPU $4020-$FFFF：$4100-$4FFF 与 $5800-$5FFF 是寄存器镜像区里的普通 RAM；
 *       $5000-$57FF 寄存器（写入同时记进镜像，没有接输入的地址读出镜像）；
 *       $6000-$7FFF 工作 RAM；$8000-$FFFF 四个 8K 窗口按 $5000 选程序 ROM 页或程序 RAM 布局。
 *       分页与位图显示见 lingtong-board.cpp；软驱 $5600-$56FF 低 4 位是开关号；
 *       语音 $5700 写数据、读位 7 就绪；打印机 $5200 数据、$5100 位 0 下降沿送出、$5300 位 7 就绪；
 *       $5300 位 3 无盘、位 4 串行键盘时钟（每次读翻转）；$5280-$5283 是 MMC3 的 IRQ 寄存器；
 *       $5180 位 1 打开游戏图案模式（$5380-$5387 八个 1K 图案页）。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "contracts/hardware/bus-device.hpp"
#include "contracts/hardware/mapper-circuit.hpp"
#include "contracts/hardware/parallel-port.hpp"
#include "contracts/hardware/state-stream.hpp"
#include "logic/hardware/mapper-chips/mmc3/mmc3.hpp"
#include "logic/hardware/mapper-chips/nametable-quarter/nametable-quarter.hpp"
#include "logic/hardware/shugart-floppy/shugart-floppy.hpp"
#include "logic/hardware/speech-lpc/speech-lpc.hpp"

namespace ember::bootstrap {

/** 灵童 SMART-128B 主板。 */
class LingtongBoard final {
 public:
  static constexpr std::size_t ROM_SIZE = 2 * 1024 * 1024;
  /** 32K 引导 BIOS（lingtong32k，不含电子盘，靠软盘引导 DOS）的容量。 */
  static constexpr std::size_t BOOT_ROM_SIZE = 32 * 1024;
  /** 程序 RAM：真机的 2MB 是 RAM 与电子盘合计，RAM 只有 1MB；2M 版另有闪存里的 1MB 电子盘，32K 版没有电子盘。 */
  static constexpr std::size_t DRAM_SIZE = 1 * 1024 * 1024;
  static constexpr std::size_t WORK_RAM_SIZE = 8 * 1024;
  static constexpr std::size_t CHARACTER_RAM_SIZE = 32 * 1024;
  static constexpr std::size_t NAMETABLE_SIZE = 2048;
  /** 寄存器镜像区（$4000-$5FFF）。 */
  static constexpr std::size_t MIRROR_SIZE = 8 * 1024;

  /** CPU 地址对应的存储位置。 */
  struct CpuLocation {
    enum class Kind : std::uint8_t { None, Register, Mirror, WorkRam, Dram, Rom, OpenBus };
    Kind kind{Kind::None};
    std::size_t offset{0};
  };

  /**
   * @param rom 机型 ROM：2MB 闪存或 32K 引导 BIOS，不含 iNES 文件头；ROM 页偏移按 ROM 容量回绕。
   * @param floppy 标准接口软驱控制器。
   * @param speech 语音芯片（灵童变体）。
   * @param printer 并口打印机。
   * @param mmc3 游戏 IRQ 计数器（只用它的 IRQ 与 A12 计数）。
   * @throws shared::CoreError hardware.invalidArgument：ROM 大小不对。
   */
  LingtongBoard(std::vector<std::uint8_t> rom, logic::hardware::ShugartFloppy& floppy, logic::hardware::SpeechLpc& speech, contracts::hardware::ParallelPort& printer,
                logic::hardware::mapper_chips::Mmc3& mmc3);

  LingtongBoard(const LingtongBoard&) = delete;
  LingtongBoard& operator=(const LingtongBoard&) = delete;

  contracts::hardware::BusDevice& cpuSide() { return cpuSide_; }
  contracts::hardware::BusDevice& videoSide() { return videoSide_; }

  void reset(bool power);
  void saveState(contracts::hardware::StateWriter& out) const;
  void loadState(contracts::hardware::StateReader& in);

  /** $2006 装入 v 之后总线上出现的名称表地址也决定分带的当前带。 */
  void onVideoAddressLoaded(std::uint16_t address) {
    quarter_.onVideoAddress(address);
    mmc3_.onVideoAddress(address);
  }

  /** CPU 地址的存储位置（调试 resolve 用）。 */
  [[nodiscard]] CpuLocation locateCpu(std::uint16_t address) const;
  /** PPU 地址的存储位置与是否图案区（调试 resolve 用）。 */
  [[nodiscard]] std::size_t locateVideo(std::uint16_t address, bool& isPattern) const;

  /* 调试与测试用。 */
  [[nodiscard]] const std::vector<std::uint8_t>& rom() const { return rom_; }
  [[nodiscard]] const std::vector<std::uint8_t>& dram() const { return dram_; }
  [[nodiscard]] std::vector<std::uint8_t>& dram() { return dram_; }
  [[nodiscard]] const std::vector<std::uint8_t>& workRam() const { return workRam_; }
  [[nodiscard]] std::vector<std::uint8_t>& workRam() { return workRam_; }
  [[nodiscard]] const std::vector<std::uint8_t>& characterRam() const { return characterRam_; }
  [[nodiscard]] std::vector<std::uint8_t>& characterRam() { return characterRam_; }
  [[nodiscard]] const std::array<std::uint8_t, NAMETABLE_SIZE>& nametable() const { return nametable_; }
  [[nodiscard]] std::array<std::uint8_t, NAMETABLE_SIZE>& nametable() { return nametable_; }
  [[nodiscard]] const std::vector<std::uint8_t>& mirror() const { return mirror_; }
  [[nodiscard]] std::vector<std::uint8_t>& mirror() { return mirror_; }
  [[nodiscard]] std::uint8_t reg5000() const { return reg5000_; }
  [[nodiscard]] std::uint8_t reg5100() const { return reg5100_; }
  [[nodiscard]] std::uint8_t reg5180() const { return reg5180_; }
  [[nodiscard]] std::uint8_t reg5388() const { return reg5388_; }
  [[nodiscard]] std::uint8_t reg5400() const { return reg5400_; }
  [[nodiscard]] unsigned band() const;
  [[nodiscard]] bool bitmapMode() const { return (reg5180_ & 0x01) != 0; }
  [[nodiscard]] bool gameChrMode() const { return (reg5180_ & 0x02) != 0; }
  [[nodiscard]] std::array<std::uint32_t, 4> dramOffsets() const { return dramOffset_; }

 private:
  /** CPU 侧：$4020-$FFFF。 */
  class CpuSide final : public contracts::hardware::BusDevice {
   public:
    explicit CpuSide(LingtongBoard& board) : board_(board) {}
    contracts::hardware::BusRead read(std::uint16_t address) override;
    contracts::hardware::BusRead peek(std::uint16_t address) override;
    void write(std::uint16_t address, std::uint8_t value) override;

   private:
    LingtongBoard& board_;
  };

  /** PPU 侧：图案区与名称表。 */
  class VideoSide final : public contracts::hardware::BusDevice {
   public:
    explicit VideoSide(LingtongBoard& board) : board_(board) {}
    contracts::hardware::BusRead read(std::uint16_t address) override;
    contracts::hardware::BusRead peek(std::uint16_t address) override;
    void write(std::uint16_t address, std::uint8_t value) override;

   private:
    LingtongBoard& board_;
  };

  /** 分带电路读图案 RAM 的取数口。 */
  class VideoSource final : public contracts::hardware::VideoSource {
   public:
    explicit VideoSource(const LingtongBoard& board) : board_(board) {}
    [[nodiscard]] std::uint8_t nametable(std::uint16_t address) const override { return board_.nametable_[board_.mirrorOffset(address)]; }
    [[nodiscard]] std::uint8_t characterRom(std::size_t /*offset*/) const override { return 0; }
    [[nodiscard]] std::uint8_t characterRam(std::size_t offset) const override { return board_.characterRam_[offset % CHARACTER_RAM_SIZE]; }

   private:
    const LingtongBoard& board_;
  };

  void updateProgram();
  void updateCharacter();
  [[nodiscard]] std::size_t cpuChrAddress(std::uint16_t address) const;
  [[nodiscard]] std::size_t gameChrAddress(std::uint16_t address) const;
  [[nodiscard]] std::size_t mirrorOffset(std::uint16_t index) const;
  void mapDram(unsigned index, std::size_t offset);
  [[nodiscard]] std::uint8_t readRegister(std::uint16_t address);
  void writeRegister(std::uint16_t address, std::uint8_t value);

  logic::hardware::ShugartFloppy& floppy_;
  logic::hardware::SpeechLpc& speech_;
  contracts::hardware::ParallelPort& printer_;
  logic::hardware::mapper_chips::Mmc3& mmc3_;
  logic::hardware::mapper_chips::NametableQuarter quarter_;

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> dram_;
  std::vector<std::uint8_t> workRam_;
  std::vector<std::uint8_t> characterRam_;
  std::array<std::uint8_t, NAMETABLE_SIZE> nametable_{};
  std::vector<std::uint8_t> mirror_;

  std::uint8_t reg5000_{0};
  std::uint8_t reg5080_{0};
  std::uint8_t reg5100_{0x1F};
  std::uint8_t reg5180_{0};
  std::uint8_t reg5388_{0};
  std::uint8_t reg5400_{0};
  std::uint8_t reg5580_{0};
  std::uint8_t cartBank_{0};
  std::array<std::uint8_t, 4> prgBank_{};
  std::array<std::uint8_t, 8> chrBank_{};
  std::uint8_t status5300_{0};
  bool cartRegs_{false};
  bool dramWrite_{false};
  std::array<std::uint32_t, 4> dramOffset_{};
  /** 名称表镜像：0 水平、1 垂直、2 单 0、3 单 1。 */
  unsigned mirroring_{0};
  /** 四个 8K 窗口当前接的来源：0 程序 ROM、1 程序 RAM、2 空（卡槽）。 */
  std::array<unsigned, 4> windowSource_{};
  /** 窗口接程序 ROM 时的字节偏移。 */
  std::array<std::size_t, 4> windowRomOffset_{};

  CpuSide cpuSide_{*this};
  VideoSide videoSide_{*this};
  VideoSource videoSource_{*this};
};

}  /* namespace ember::bootstrap */