/*
 * ------------------------------------------------------------------------
 * 名称：yuxing-early-board.hpp
 * 说明：裕兴早期学习机（486 的 V4.0C 卡、586 的 V5 卡、BS2in1 卡）主板的存储与寄存器：
 *       系统 ROM、字库、$6000 工作 RAM、字符 RAM、名称表显存，以及 $4800/$5500 两个寄存器
 *       与学习卡上的扩展芯片插座。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-28
 * 备注：这些是早期裕兴主板自己的胶合逻辑，只由 yuxing-early.cpp 创建并挂到总线上。
 *       三个型号共用一块板，按 Variant 区分容量与译码：
 *         V486、BS2： ROM 192K = 64K 系统（2 个 32K 半区）+ 128K 字库芯片；
 *         V586：      ROM 512K = 16 个 32K 页，字库在第 8-15 页。
 *       CPU 地址 $4020-$FFFF：
 *         V586 接软驱控制器时（WPS 芯片的磁盘操作使用，与后期裕兴主板同接法）：
 *           $4200 写软驱寄存器 7（数据率）、$4201 写寄存器 2（DOR）、$4205 写寄存器 5（数据）；
 *           $4304 读寄存器 4（主状态）、$4305 读寄存器 5（数据）；
 *           别名组：地址满足 (地址 & $FE4F) == $4244 时寄存器号由地址位 7、4、5 拼出，
 *           $4205/$4305 修正到寄存器 5；
 *         $4800 写 reg4800：
 *           V486/BS2 位 6/7 选系统 ROM 的 16K 页（$8000 = 位 6 ? C : A，$C000 = 位 6 或 7 ? D : B），
 *           位 0-5 选字库 2K 页，位 7 打开位图文本模式；
 *           V586 位 0-3 选系统 ROM 的 32K 页（位 7 置位，首页 $80）；
 *         $4800-$4FFF 读字库窗口（V486/BS2 是字库芯片的 2K 页，V586 无此窗口）；
 *         $5000-$57FF 全段写 reg5500（三个型号相同，WPS/五笔写 $5555 别名）：
 *           位 0-1 选 $6000 的 8K RAM 页，位 3 为 1 水平镜像，位 2 为 1 时 $8000-$FFFF 接扩展芯片；
 *         $6000-$7FFF：页号取位 0-1 按容量回绕（586 插 WPS 芯片加软驱就是 C 型机，同后期裕兴主板规则）；
 *           V486/BS2 是 32K 四页直取；V586 接 16K（0/2、1/3 镜像）并用页锁存：
 *           写非 $00 值更新页（$04 选第 0 页），写 $00（NMI 取字模）保持上页；
 *         $8000-$FFFF 程序窗口：正常接系统 ROM，reg5500 位 2 为 1 时接扩展芯片。
 *       扩展芯片插座：芯片的最后一页含目录与签名（$FA00='F'、$FA10='K'、$FA20='Y'+文件名）。
 *         三个型号都按 16K 页接：$8000 的页由对 $8000-$FFFF 的写入值锁存（extBank，BIOS 写 $FFFF），
 *         $C000 固定接芯片最后一页；V586 页号取低 3 位、V486/BS2 取低 4 位。
 *         芯片程序自己经 $4800/$5500 换页。
 *       PPU 地址：V486/V586 的 $0000-$1FFF 是 8K 字符 RAM，BS2 接字库 ROM；
 *         $2000-$2FFF 是 2K 名称表显存（水平或垂直镜像）。
 *       上电后寄存器为 $00，存储清零；BS2 的系统半区由 BASIC 版本开关决定。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "bootstrap/machines/common/fdc-port-bridge.hpp"
#include "contracts/hardware/bus-device.hpp"
#include "contracts/hardware/state-stream.hpp"
#include "logic/hardware/mapper-chips/bitmap-text/bitmap-text.hpp"

namespace ember::bootstrap {

/** 裕兴早期学习机主板。 */
class YuxingEarlyBoard final {
 public:
  /** 型号。 */
  enum class Variant : std::uint8_t { V486, V586, BS2 };

  /** 各型号的 ROM 容量（字节）。 */
  static constexpr std::size_t ROM_SIZE_V486 = 192 * 1024;
  static constexpr std::size_t ROM_SIZE_V586 = 512 * 1024;
  /** 32K 程序窗口（V586）、16K 程序页（V486/BS2）与 8K 窗口的大小。 */
  static constexpr std::size_t PROGRAM_WINDOW_SIZE = 32 * 1024;
  static constexpr std::size_t PROGRAM_PAGE_SIZE = 16 * 1024;
  static constexpr std::size_t WINDOW_SIZE = 8 * 1024;
  /** V486/BS2 的工作 RAM（4 个 8K 页；V586 接 16K，页号位 1 回绕）、字符 RAM 与名称表显存的容量。 */
  static constexpr std::size_t WORK_RAM_SIZE = 32 * 1024;
  static constexpr std::size_t CHARACTER_RAM_SIZE = 8 * 1024;
  static constexpr std::size_t NAMETABLE_SIZE = 2048;
  /** 字库芯片容量（V486/BS2）。 */
  static constexpr std::size_t FONT_SIZE = 128 * 1024;

  /** 寄存器的快照，供调试。 */
  struct Registers {
    std::uint8_t reg4800;
    std::uint8_t reg5500;
    unsigned systemBank;
    bool chipWindow;
    unsigned workPage;
    bool horizontalMirroring;
  };

  /**
   * @param rom ROM 内容，大小按型号（V486/BS2 192K，V586 512K）。
   * @param variant 型号。
   * @param basicVersion BS2 的 BASIC 版本开关：0 = BS.2A（系统第 0 半区），1 = BS PLUS（第 1 半区）；其余型号忽略。
   * @param fdc 软驱控制器（仅 V586 接）；为空时没有软驱口。
   * @throws shared::CoreError hardware.invalidArgument：ROM 大小不对。
   */
  YuxingEarlyBoard(std::vector<std::uint8_t> rom, Variant variant, unsigned basicVersion = 0, logic::hardware::FdcUpd765* fdc = nullptr);

  YuxingEarlyBoard(const YuxingEarlyBoard&) = delete;
  YuxingEarlyBoard& operator=(const YuxingEarlyBoard&) = delete;

  /** CPU 总线上 $4020-$FFFF 的设备。 */
  contracts::hardware::BusDevice& cpuSide() { return cpuSide_; }
  /** PPU 总线上 $0000-$3EFF 的设备。 */
  contracts::hardware::BusDevice& videoSide() { return videoSide_; }

  /**
   * 上电复位：存储清零，寄存器回到初始值，程序窗口回到系统 ROM 的首页；
   * 软复位不动主板（寄存器、窗口与存储保持，CPU 按现在的映射取复位向量）。
   */
  void reset(bool power);

  /** 拨动 BASIC 版本开关（只 BS2 有意义）：换系统半区，断电重开后按新半区取复位向量。 */
  void setBasicVersion(unsigned version) { basicVersion_ = version & 1U; }

  /** 插上或拔下扩展芯片（内容为芯片 ROM 原始字节）；空表示没有插芯片。换芯片由外面断电重开。 */
  void setChip(std::optional<std::vector<std::uint8_t>> chip);
  /** 现在插着的扩展芯片内容；没有时为空。 */
  [[nodiscard]] const std::optional<std::vector<std::uint8_t>>& chip() const { return chip_; }

  /** 水平镜像（reg5500 位 3 为 1）。 */
  [[nodiscard]] bool horizontalMirroring() const { return (reg5500_ & 0x08U) != 0; }
  /** 文本位图模式：reg4800 位 7 打开；V586 还要求 reg5500 位 7 为 0（位 7 为 1 是 4 分屏图形）。 */
  [[nodiscard]] bool textMode() const { return (reg4800_ & 0x80U) != 0 && (variant_ != Variant::V586 || (reg5500_ & 0x80U) == 0); }
  /** 位图文本模式下精灵取色整体后移 2 项（同后期裕兴）。 */
  [[nodiscard]] bool spritePaletteShifted() const { return text_.shiftsSpritePalette(); }

  /** 存档与读档。 */
  void saveState(contracts::hardware::StateWriter& out) const;
  void loadState(contracts::hardware::StateReader& in);

  /* 调试与测试用 */
  [[nodiscard]] Registers registers() const;
  [[nodiscard]] const std::vector<std::uint8_t>& rom() const { return rom_; }
  [[nodiscard]] const std::vector<std::uint8_t>& workRam() const { return workRam_; }
  [[nodiscard]] std::vector<std::uint8_t>& workRam() { return workRam_; }
  [[nodiscard]] const std::vector<std::uint8_t>& characterRam() const { return characterRam_; }
  [[nodiscard]] std::vector<std::uint8_t>& characterRam() { return characterRam_; }
  [[nodiscard]] const std::array<std::uint8_t, NAMETABLE_SIZE>& nametable() const { return nametable_; }
  [[nodiscard]] std::array<std::uint8_t, NAMETABLE_SIZE>& nametable() { return nametable_; }
  [[nodiscard]] Variant variant() const { return variant_; }

 private:
  /** CPU 地址对应的存储位置。 */
  struct CpuLocation {
    enum class Kind : std::uint8_t { None, Register, Rom, Chip, Font, WorkRam };
    Kind kind{Kind::None};
    std::size_t offset{0};
  };

  class CpuSide final : public contracts::hardware::BusDevice {
   public:
    explicit CpuSide(YuxingEarlyBoard& board) : board_(board) {}
    contracts::hardware::BusRead read(std::uint16_t address) override { return board_.readCpu(address, true); }
    void write(std::uint16_t address, std::uint8_t value) override { board_.writeCpu(address, value); }
    contracts::hardware::BusRead peek(std::uint16_t address) override { return board_.readCpu(address, false); }
   private:
    YuxingEarlyBoard& board_;
  };

  class VideoSide final : public contracts::hardware::BusDevice {
   public:
    explicit VideoSide(YuxingEarlyBoard& board) : board_(board) {}
    contracts::hardware::BusRead read(std::uint16_t address) override { return board_.readVideo(address, true); }
    void write(std::uint16_t address, std::uint8_t value) override { board_.writeVideo(address, value); }
    contracts::hardware::BusRead peek(std::uint16_t address) override { return board_.readVideo(address, false); }
   private:
    YuxingEarlyBoard& board_;
  };

  /** 现在程序窗口接的系统 ROM 页号。 */
  [[nodiscard]] unsigned currentSystemBank() const;
  /** 现在程序窗口接的扩展芯片页号（芯片模式）。 */
  [[nodiscard]] unsigned currentChipBank() const;
  /** 字库窗口的字节偏移（V486/BS2）。 */
  [[nodiscard]] std::size_t fontOffset(std::uint16_t address) const;
  [[nodiscard]] CpuLocation locate(std::uint16_t address) const;
  contracts::hardware::BusRead readCpu(std::uint16_t address, bool sideEffects);
  void writeCpu(std::uint16_t address, std::uint8_t value);
  contracts::hardware::BusRead readVideo(std::uint16_t address, bool sideEffects);
  void writeVideo(std::uint16_t address, std::uint8_t value);

  Variant variant_;
  unsigned basicVersion_;
  std::vector<std::uint8_t> rom_;
  std::optional<std::vector<std::uint8_t>> chip_;
  std::vector<std::uint8_t> workRam_;
  std::vector<std::uint8_t> characterRam_;
  std::array<std::uint8_t, NAMETABLE_SIZE> nametable_{};
  std::uint8_t reg4800_{0};
  std::uint8_t reg5500_{0};
  /** 软驱控制器的端口转接（仅 V586 接软驱时有）。 */
  std::optional<FdcPortBridge> floppy_;
  /** V586 的 $6000 工作 RAM 页锁存：写非 $00 值取位 0-1，写 $00 保持。 */
  std::uint8_t workPage_{0};
  /** 扩展芯片的 16K 页锁存：对 $8000-$FFFF 的写入值选 $8000 窗口的芯片页；
      V486/BS2 无条件锁存，V586 只在芯片窗口开着时锁存。 */
  std::uint8_t extBank_{0};
  /** 位图文本电路：渲染时按名称表地址重映射背景图案读取（上下半屏独立、列奇偶选平面）。 */
  logic::hardware::mapper_chips::BitmapText text_;
  CpuSide cpuSide_;
  VideoSide videoSide_;
};

}  // namespace ember::bootstrap