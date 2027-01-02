/*
 * ------------------------------------------------------------------------
 * 名称：bbk-yuyin2-board.hpp
 * 说明：步步高语音二号主板的存储、分页、语音、打印与扩展卡译码。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-29
 * 备注：主 ROM 为 1MiB，槽 1 的 ROM 卡为 512KiB，两者独立存放。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "contracts/hardware/bus-device.hpp"
#include "contracts/hardware/parallel-port.hpp"
#include "contracts/hardware/slot-cards.hpp"
#include "contracts/hardware/state-stream.hpp"
#include "logic/hardware/speech-lpc/speech-lpc.hpp"

namespace ember::bootstrap {

/** 步步高语音二号主板。 */
class BbkYuyin2Board final {
 public:
  /** 一个程序页与程序窗口的大小。 */
  static constexpr std::size_t PAGE_SIZE = 8 * 1024;
  /** 主 ROM 的容量与 8K 页数。 */
  static constexpr std::size_t MAIN_ROM_SIZE = 1024 * 1024;
  static constexpr std::size_t MAIN_PAGE_COUNT = MAIN_ROM_SIZE / PAGE_SIZE;
  /** 槽 1 ROM 卡的容量与 8K 页数。 */
  static constexpr std::size_t CARD_ROM_SIZE = 512 * 1024;
  static constexpr std::size_t CARD_PAGE_COUNT = CARD_ROM_SIZE / PAGE_SIZE;
  /** 四个程序窗口。 */
  static constexpr std::size_t WINDOW_COUNT = 4;
  /** 工作 RAM、字符 RAM 与名称表显存的容量。 */
  static constexpr std::size_t WORK_RAM_SIZE = 8 * 1024;
  static constexpr std::size_t CHARACTER_RAM_SIZE = 8 * 1024;
  static constexpr std::size_t NAMETABLE_SIZE = 2048;

  /** 槽 1 里的 ROM 卡。 */
  struct SlotRom {
    bool present{false};
    /** 卡目录里的文件名与内容的 CRC-32。 */
    std::string file;
    std::uint32_t crc{0};
    std::vector<std::uint8_t> rom;
  };

  /** CPU 地址对应的存储位置。 */
  struct CpuLocation {
    enum class Kind : std::uint8_t { None, Register, MainRom, CardRom, WorkRam, OpenBus };
    Kind kind{Kind::None};
    std::size_t offset{0};
  };

  /**
   * @param rom 主 ROM，大小必须为 1MiB，不含 iNES 文件头。
   * @param speech 步步高变体的语音芯片。
   * @param printer 并口，写 $480F 的字节交给它。
   * @param cards 扩展槽配置，只使用槽 1 的 ROM 卡；source 供读档恢复卡身份。
   * @throws shared::CoreError hardware.invalidArgument：主 ROM 或卡的大小不对。
   */
  BbkYuyin2Board(std::vector<std::uint8_t> rom, logic::hardware::SpeechLpc& speech,
                 contracts::hardware::ParallelPort& printer,
                 const contracts::hardware::SlotCardConfig& cards = {});

  BbkYuyin2Board(const BbkYuyin2Board&) = delete;
  BbkYuyin2Board& operator=(const BbkYuyin2Board&) = delete;

  /** CPU 总线上 $4020-$FFFF 的设备。 */
  contracts::hardware::BusDevice& cpuSide() { return cpuSide_; }
  /** PPU 总线上 $0000-$3EFF 的设备。 */
  contracts::hardware::BusDevice& videoSide() { return videoSide_; }

  /** 上电清零存储并恢复页号与控制寄存器；软复位保持主板状态。 */
  void reset(bool power);

  /* 调试与测试用。 */
  [[nodiscard]] const std::vector<std::uint8_t>& rom() const { return rom_; }
  [[nodiscard]] const SlotRom& slotCard() const { return slot_; }
  [[nodiscard]] const std::vector<std::uint8_t>& workRam() const { return workRam_; }
  [[nodiscard]] std::vector<std::uint8_t>& workRam() { return workRam_; }
  [[nodiscard]] const std::vector<std::uint8_t>& characterRam() const { return characterRam_; }
  [[nodiscard]] std::vector<std::uint8_t>& characterRam() { return characterRam_; }
  [[nodiscard]] const std::array<std::uint8_t, NAMETABLE_SIZE>& nametable() const {
    return nametable_;
  }
  [[nodiscard]] std::array<std::uint8_t, NAMETABLE_SIZE>& nametable() { return nametable_; }
  /** 窗口 index（0 到 3）的页号。 */
  [[nodiscard]] std::uint8_t page(std::size_t index) const { return pages_[index]; }
  [[nodiscard]] std::uint8_t control() const { return control_; }
  [[nodiscard]] bool horizontalMirroring() const { return (control_ & 0x02U) != 0; }
  /** CPU 地址当前对应的存储位置。 */
  [[nodiscard]] CpuLocation locate(std::uint16_t address) const;
  /** PPU 地址对应字符 RAM 或名称表显存的偏移。 */
  [[nodiscard]] std::size_t locateVideo(std::uint16_t address, bool& isPattern) const;

  /** 存档段标 BBK2；主 ROM 与卡内容不存，卡只存文件名与 CRC-32。 */
  void saveState(contracts::hardware::StateWriter& out) const;
  void loadState(contracts::hardware::StateReader& in);

 private:
  /** CPU 侧总线设备。 */
  class CpuSide final : public contracts::hardware::BusDevice {
   public:
    explicit CpuSide(BbkYuyin2Board& board) : board_(board) {}
    contracts::hardware::BusRead read(std::uint16_t address) override;
    contracts::hardware::BusRead peek(std::uint16_t address) override;
    void write(std::uint16_t address, std::uint8_t value) override;

   private:
    BbkYuyin2Board& board_;
  };

  /** PPU 侧总线设备。 */
  class VideoSide final : public contracts::hardware::BusDevice {
   public:
    explicit VideoSide(BbkYuyin2Board& board) : board_(board) {}
    contracts::hardware::BusRead read(std::uint16_t address) override;
    contracts::hardware::BusRead peek(std::uint16_t address) override;
    void write(std::uint16_t address, std::uint8_t value) override;

   private:
    BbkYuyin2Board& board_;
  };

  /** sideEffects 为 false 时不触发语音寄存器的读副作用。 */
  contracts::hardware::BusRead readCpu(std::uint16_t address, bool sideEffects);
  void writeCpu(std::uint16_t address, std::uint8_t value);
  /** 读档时从卡目录恢复 ROM 卡，并核对大小与 CRC-32。 */
  void restoreCard(bool present, const std::string& file, std::uint32_t crc);
  [[nodiscard]] std::size_t nametableOffset(std::uint16_t address) const;

  logic::hardware::SpeechLpc& speech_;
  contracts::hardware::ParallelPort& printer_;
  std::shared_ptr<const contracts::hardware::CardRomSource> cardSource_;

  CpuSide cpuSide_{*this};
  VideoSide videoSide_{*this};

  std::vector<std::uint8_t> rom_;
  SlotRom slot_;
  std::vector<std::uint8_t> workRam_;
  std::vector<std::uint8_t> characterRam_;
  std::array<std::uint8_t, NAMETABLE_SIZE> nametable_{};

  std::array<std::uint8_t, WINDOW_COUNT> pages_{};
  std::uint8_t control_{0};
};

}  /* namespace ember::bootstrap */
