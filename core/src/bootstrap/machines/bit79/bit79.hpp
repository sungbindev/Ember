/*
 * ------------------------------------------------------------------------
 * 名称：bit79.hpp
 * 说明：普泽 Bit 79 学习机整机装配：8K RAM、16K 程序 ROM 与 4K 图案 ROM、2C02 PPU（PAL）、
 *       2A03 APU、精灵 DMA、双手柄、矩阵键盘、磁带与打印接口、NES 卡槽。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-30
 * 备注：PAL 时序：主时钟 26,601,712Hz，CPU 16 分频（约 1.66MHz），PPU 5 分频，
 *       每帧 312 行、vblank 从第 241 行起，APU 用 PAL 周期表。
 *       复位进引导菜单：按 1 进内置 BASIC，按 2 经 $3800 切到卡带；
 *       内置模式键盘属于机器，卡带模式键盘按键按手柄绑定使用。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "bootstrap/hardware/debug/cpu-debug-kit.hpp"
#include "bootstrap/hardware/input-port.hpp"
#include "bootstrap/hardware/port-devices.hpp"
#include "bootstrap/machines/bit79/bit79-board.hpp"
#include "bootstrap/machines/common/pad-apu-port.hpp"
#include "contracts/hardware/machine.hpp"
#include "contracts/hardware/parallel-port.hpp"
#include "logic/hardware/apu-2a03/apu-2a03.hpp"
#include "logic/hardware/bus/mapped-bus.hpp"
#include "logic/hardware/cartridge-slot/standard-cartridge-slot.hpp"
#include "logic/hardware/cpu-6502/cpu-6502.hpp"
#include "logic/hardware/dma-2a03/dma-2a03.hpp"
#include "logic/hardware/joypad/joypad.hpp"
#include "logic/hardware/keyboard-bit79/keyboard-bit79.hpp"
#include "logic/hardware/lines/line-output.hpp"
#include "logic/hardware/lines/wired-or-line.hpp"
#include "logic/hardware/pad-2a03/pad-2a03.hpp"
#include "logic/hardware/ppu-2c02/ppu-2c02.hpp"
#include "logic/hardware/printer-escp/printer-escp.hpp"
#include "logic/hardware/ram/ram-block.hpp"
#include "logic/hardware/scheduler/master-scheduler.hpp"
#include "logic/hardware/tape-deck/tape-deck.hpp"

namespace ember::bootstrap {

/** 普泽 Bit 79 学习机。 */
class Bit79Machine final : public contracts::hardware::Machine, private contracts::hardware::MachineDebugger {
 public:
  /** 主时钟频率与芯片分频（PAL）。 */
  static constexpr double MASTER_CLOCK_HZ = 26'601'712.0;
  static constexpr contracts::hardware::MasterTime CPU_TICKS_PER_CYCLE = 16;
  static constexpr contracts::hardware::MasterTime PPU_TICKS_PER_DOT = 5;
  /** 每帧 312 行，vblank 从第 241 行起。 */
  static constexpr int SCANLINES_PER_FRAME = 312;
  static constexpr int VBLANK_LINE = 241;
  /** 工作 RAM 的容量。 */
  static constexpr std::size_t RAM_SIZE = 8 * 1024;

  /**
   * @param rom 整个 ROM 文件（20KB：16K 程序 ROM 加 4K 图案 ROM）。
   * @param tapeDeck 磁带机：独立于主机的设备，通电时接上；为空时主机自己带一台（测试用）。
   * @param printerOutput 打印页输出方，必须活到主机销毁；为空时不接打印机。
   * @throws shared::CoreError hardware.invalidArgument：ROM 的大小不对。
   */
  explicit Bit79Machine(std::vector<std::uint8_t> rom, std::shared_ptr<logic::hardware::TapeDeck> tapeDeck = nullptr, contracts::hardware::PrinterOutput* printerOutput = nullptr);
  ~Bit79Machine() override;

  Bit79Machine(const Bit79Machine&) = delete;
  Bit79Machine& operator=(const Bit79Machine&) = delete;

  void powerOn() override;
  void powerOff() override;
  void softReset() override;
  [[nodiscard]] bool isPoweredOn() const override { return poweredOn_; }
  void run(contracts::hardware::MasterTime ticks) override;
  void runFrame() override;
  [[nodiscard]] contracts::hardware::FrameBuffer frame() const override { return ppu_.frame(); }
  [[nodiscard]] double framesPerSecond() const override;
  [[nodiscard]] std::optional<contracts::hardware::Region> fixedRegion() const override { return contracts::hardware::Region::Pal; }
  [[nodiscard]] unsigned audioSampleRate() const override { return logic::hardware::Apu2a03::SAMPLE_RATE; }
  void takeAudio(std::vector<float>& samples) override;
  void setButtons(unsigned port, std::uint8_t buttons) override;
  void setPortDevice(std::string_view port, std::string_view device) override;
  [[nodiscard]] unsigned padPortCount() const override { return static_cast<unsigned>(joypads_.size()); }
  void input(const contracts::hardware::InputEvent& event) override;
  /** 内置模式（引导菜单与 BASIC）键盘属于机器；卡带模式键盘按键可以按手柄绑定当手柄用。 */
  [[nodiscard]] bool keyboardIsMachineInput() const override { return !board_.cartridgeMode(); }
  /** 没有鼠标。 */
  [[nodiscard]] bool hasMouse() const override { return false; }
  [[nodiscard]] std::vector<contracts::hardware::PadOccupancy> padOccupancies() const override { return inputPort_.occupancies(); }
  [[nodiscard]] contracts::hardware::CpuRegisters cpuRegisters() const override { return cpu_.registers(); }
  [[nodiscard]] const contracts::hardware::Clock& clock() const override { return scheduler_; }
  contracts::hardware::CartridgeSlot& cartridgeSlot() override { return slot_; }
  contracts::hardware::IrqOutput& cartridgeIrq() override { return cartridgeIrq_; }
  contracts::hardware::MachineDebugger* debugger() override { return this; }
  /** 没有软驱。 */
  [[nodiscard]] unsigned floppyDriveCount() const override { return 0; }
  contracts::hardware::PrinterControl* printer() override { return printer_.get(); }
  contracts::hardware::TapeControl* tape() override { return tapeDeck_.get(); }
  contracts::hardware::TapeLine* tapeLine() override { return tapeDeck_.get(); }
  contracts::hardware::Scheduler* cartridgeScheduler() override { return &scheduler_; }
  [[nodiscard]] contracts::hardware::ClockDomain cartridgeCpuClock() const override { return contracts::hardware::ClockDomain{CPU_TICKS_PER_CYCLE}; }
  [[nodiscard]] double cartridgeCpuFrequencyHz() const override { return MASTER_CLOCK_HZ / static_cast<double>(CPU_TICKS_PER_CYCLE); }
  /** 应用卡带声明的硬件：只接受制式与 NMI 竞争开关，不支持卡带声明的设备。 */
  void applyCartridgeHardware(const contracts::hardware::CartridgeHardware& hardware) override;
  [[nodiscard]] bool supportsState() const override { return true; }
  void releaseKeys() override { keyboard_.releaseAll(); }
  [[nodiscard]] std::vector<std::uint8_t> saveState() const override;
  void loadState(std::span<const std::uint8_t> state) override;

  /* 测试与调试用。 */
  [[nodiscard]] logic::hardware::Ppu2c02& ppu() { return ppu_; }
  [[nodiscard]] const logic::hardware::Ppu2c02& ppu() const { return ppu_; }
  [[nodiscard]] logic::hardware::Apu2a03& apu() { return apu_; }
  [[nodiscard]] Bit79Board& board() { return board_; }
  [[nodiscard]] const Bit79Board& board() const { return board_; }
  [[nodiscard]] logic::hardware::KeyboardBit79& keyboard() { return keyboard_; }
  /** 8K 工作 RAM。 */
  [[nodiscard]] const contracts::hardware::StorageRegion& ram() const { return ram_; }
  /** 无副作用地读 CPU 或 PPU 总线。 */
  std::uint8_t peekCpuBus(std::uint16_t address) { return cpuBus_.peek(address); }
  std::uint8_t peekPpuBus(std::uint16_t address) { return ppuBus_.peek(address); }

 private:
  /** 键盘的信号线：写 $4016 交给键盘，读 $4016 驱动位 1。 */
  class KeyboardLine final : public contracts::hardware::InputPortDevice {
   public:
    explicit KeyboardLine(logic::hardware::KeyboardBit79& keyboard) : keyboard_(keyboard) {}
    void write(std::uint16_t address, std::uint8_t value) override;
    contracts::hardware::BusRead read(std::uint16_t address) override;

   private:
    logic::hardware::KeyboardBit79& keyboard_;
  };

  /** 磁带机的信号线：写 $4016 的位 1 送给磁带，读 $4016 的位 2 与 $4017 的位 1 是磁带送回的信号。 */
  class TapeLines final : public contracts::hardware::InputPortDevice {
   public:
    explicit TapeLines(contracts::hardware::TapeLine& tape) : tape_(tape) {}
    void write(std::uint16_t address, std::uint8_t value) override;
    contracts::hardware::BusRead read(std::uint16_t address) override;

   private:
    contracts::hardware::TapeLine& tape_;
  };

  /** 打印机的忙线：读 $4017 的位 2，空闲为 1、忙为 0；没接打印机时恒为 0。 */
  class PrinterBusyLine final : public contracts::hardware::InputPortDevice {
   public:
    explicit PrinterBusyLine(const Bit79Board& board, const contracts::hardware::ParallelPort& port) : board_(board), port_(port) {}
    void write(std::uint16_t /*address*/, std::uint8_t /*value*/) override {}
    contracts::hardware::BusRead read(std::uint16_t address) override;

   private:
    const Bit79Board& board_;
    const contracts::hardware::ParallelPort& port_;
  };

  /* MachineDebugger */
  [[nodiscard]] std::vector<contracts::hardware::MemorySpace> memorySpaces() const override;
  void readMemory(std::string_view space, std::uint32_t address, std::span<std::uint8_t> out) override;
  void writeMemory(std::string_view space, std::uint32_t address, std::span<const std::uint8_t> bytes) override;
  [[nodiscard]] contracts::hardware::AddressTarget resolve(std::string_view space, std::uint32_t address) const override;
  [[nodiscard]] std::vector<std::string> stateModules() const override;
  [[nodiscard]] std::vector<contracts::hardware::StateField> readState(std::string_view module) const override;
  void writeState(std::string_view module, std::span<const contracts::hardware::StateField> fields) override;
  contracts::hardware::StepResult step(contracts::hardware::StepUnit unit, std::uint64_t count, bool stopAtBreakpoints) override;
  contracts::hardware::Breakpoint addBreakpoint(contracts::hardware::BreakpointKind kind, std::uint16_t first, std::uint16_t last, const std::string& condition) override {
    return debug_.addBreakpoint(kind, first, last, condition);
  }
  std::optional<contracts::hardware::Breakpoint> updateBreakpoint(std::uint32_t id, std::optional<bool> enabled, const std::optional<std::string>& condition) override {
    return debug_.updateBreakpoint(id, enabled, condition);
  }
  bool removeBreakpoint(std::uint32_t id) override { return debug_.removeBreakpoint(id); }
  std::size_t clearBreakpoints() override { return debug_.clearBreakpoints(); }
  [[nodiscard]] std::vector<contracts::hardware::Breakpoint> breakpoints() const override { return debug_.breakpoints(); }
  std::optional<contracts::hardware::BreakpointHit> takeBreakpointHit() override { return debug_.takeBreakpointHit(); }
  std::uint32_t startRecorder(const contracts::hardware::RecorderSpec& spec) override { return debug_.startRecorder(spec); }
  contracts::hardware::RecorderOutput stopRecorder(std::uint32_t id) override { return debug_.stopRecorder(id); }
  [[nodiscard]] contracts::hardware::RecorderSlice readRecorder(std::uint32_t id, std::uint64_t from, std::uint32_t maxLines) const override { return debug_.readRecorder(id, from, maxLines); }
  [[nodiscard]] std::vector<contracts::hardware::DisassembledInstruction> disassemble(std::uint16_t address, std::uint32_t count) override { return debug_.disassemble(address, count); }
  void startCdl(std::size_t size, contracts::hardware::CdlResolver resolver) override { debug_.startCdl(size, std::move(resolver)); }
  void stopCdl() override { debug_.stopCdl(); }
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> cdlFlags() const override { return debug_.cdlFlags(); }
  [[nodiscard]] std::vector<contracts::hardware::CallFrame> callStack() const override { return debug_.callStack(); }
  void startProfiler() override { debug_.startProfiler(); }
  void stopProfiler() override { debug_.stopProfiler(); }
  [[nodiscard]] std::optional<contracts::hardware::ProfileReport> profile() const override { return debug_.profile(); }
  void startEventLog(std::uint32_t maxEvents) override { debug_.startEventLog(maxEvents); }
  void stopEventLog() override { debug_.stopEventLog(); }
  [[nodiscard]] std::optional<contracts::hardware::EventLogOutput> eventLog(std::optional<std::uint64_t> fromFrame, std::uint32_t maxEvents) const override {
    return debug_.eventLog(fromFrame, maxEvents);
  }
  contracts::hardware::DebugExtensions* extensions() override { return &debug_; }
  [[nodiscard]] std::vector<std::uint32_t> colorTable() const override {
    const auto table = ppu_.colorTable();
    return {table.begin(), table.end()};
  }

  logic::hardware::MasterScheduler scheduler_;
  logic::hardware::WiredOrIrqLine irq_;
  logic::hardware::WiredOrIrqLine nmi_;
  logic::hardware::WiredOrRdyLine rdy_;
  /** 卡槽的 IRQ 引脚，在 IRQ 线上占一个固定来源。 */
  logic::hardware::LineIrqOutput cartridgeIrq_;
  logic::hardware::StandardCartridgeSlot slot_;
  logic::hardware::CpuAddressBus cpuBus_;
  logic::hardware::PpuAddressBus ppuBus_;

  logic::hardware::RamBlock ram_;
  logic::hardware::MirroredRam ramDevice_;
  logic::hardware::Apu2a03 apu_;
  logic::hardware::Ppu2c02 ppu_;
  logic::hardware::Dma2a03 dma_;
  logic::hardware::Pad2a03 pad_;
  std::array<logic::hardware::Joypad, logic::hardware::Pad2a03::PORT_COUNT> joypads_;
  logic::hardware::KeyboardBit79 keyboard_;
  PadApuPort padApuPort_;
  /** 磁带机：独立于主机的设备，通电时接上自己的调度器。 */
  std::shared_ptr<logic::hardware::TapeDeck> tapeDeck_;
  TapeLines tapeLines_;
  KeyboardLine keyboardLine_;
  contracts::hardware::NullParallelPort nullParallel_;
  std::unique_ptr<logic::hardware::PrinterEscp> printer_;
  contracts::hardware::ParallelPort& parallel_;
  hardware::InputPort inputPort_;
  Bit79Board board_;
  /** 打印机忙线要读主板的状态，在主板之后构造。 */
  PrinterBusyLine printerBusyLine_;
  logic::hardware::Cpu6502 cpu_;
  CpuDebugKit debug_;

  /** 默认两个手柄口接手柄，并口接打印机。 */
  hardware::PortDevices ports_;
  bool poweredOn_{false};
};

}  /* namespace ember::bootstrap */
