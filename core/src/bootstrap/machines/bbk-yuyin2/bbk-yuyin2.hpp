/*
 * ------------------------------------------------------------------------
 * 名称：bbk-yuyin2.hpp
 * 说明：步步高语音二号整机装配：CPU、PPU、APU、键盘、手柄、语音、打印与主板。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-29
 * 备注：Dendy 时序；主时钟 26,601,712Hz，CPU 15 分频，PPU 5 分频。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <array>
#include <cstddef>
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
#include "bootstrap/hardware/ports/keyboard-lines.hpp"
#include "bootstrap/hardware/speech-unit.hpp"
#include "bootstrap/machines/bbk-yuyin2/bbk-yuyin2-board.hpp"
#include "bootstrap/machines/common/pad-apu-port.hpp"
#include "contracts/hardware/machine.hpp"
#include "contracts/hardware/parallel-port.hpp"
#include "logic/hardware/apu-2a03/apu-2a03.hpp"
#include "logic/hardware/bus/mapped-bus.hpp"
#include "logic/hardware/cartridge-slot/standard-cartridge-slot.hpp"
#include "logic/hardware/cpu-6502/cpu-6502.hpp"
#include "logic/hardware/dma-2a03/dma-2a03.hpp"
#include "logic/hardware/joypad/joypad.hpp"
#include "logic/hardware/keyboard-matrix/keyboard-matrix.hpp"
#include "logic/hardware/lines/line-output.hpp"
#include "logic/hardware/lines/wired-or-line.hpp"
#include "logic/hardware/pad-2a03/pad-2a03.hpp"
#include "logic/hardware/ppu-2c02/ppu-2c02.hpp"
#include "logic/hardware/printer-escp/printer-escp.hpp"
#include "logic/hardware/ram/ram-block.hpp"
#include "logic/hardware/scheduler/master-scheduler.hpp"
#include "logic/hardware/speech-lpc/speech-lpc.hpp"

namespace ember::bootstrap {

/** 步步高语音二号学习机。 */
class BbkYuyin2Machine final : public contracts::hardware::Machine,
                               private contracts::hardware::MachineDebugger {
 public:
  /** 主时钟频率与芯片分频。 */
  static constexpr double MASTER_CLOCK_HZ = 26'601'712.0;
  static constexpr contracts::hardware::MasterTime CPU_TICKS_PER_CYCLE = 15;
  static constexpr contracts::hardware::MasterTime PPU_TICKS_PER_DOT = 5;
  /** 每帧 312 行，vblank 从第 291 行起。 */
  static constexpr int SCANLINES_PER_FRAME = 312;
  static constexpr int VBLANK_LINE = 291;

  /**
   * @param rom 主 ROM，大小必须为 1MiB，不含 iNES 文件头。
   * @param printerOutput 打印页输出方，必须活到主机销毁；为空时不接打印机。
   * @param cards 槽 1 的 ROM 卡配置与读档用的卡目录。
   * @throws shared::CoreError hardware.invalidArgument：主 ROM 或卡的大小不对。
   */
  explicit BbkYuyin2Machine(
      std::vector<std::uint8_t> rom,
      contracts::hardware::PrinterOutput* printerOutput = nullptr,
      const contracts::hardware::SlotCardConfig& cards = {});
  ~BbkYuyin2Machine() override = default;

  BbkYuyin2Machine(const BbkYuyin2Machine&) = delete;
  BbkYuyin2Machine& operator=(const BbkYuyin2Machine&) = delete;

  void powerOn() override;
  void powerOff() override;
  void softReset() override;
  [[nodiscard]] bool isPoweredOn() const override { return poweredOn_; }
  void run(contracts::hardware::MasterTime ticks) override;
  void runFrame() override;
  [[nodiscard]] contracts::hardware::FrameBuffer frame() const override { return ppu_.frame(); }
  [[nodiscard]] double framesPerSecond() const override;
  [[nodiscard]] std::optional<contracts::hardware::Region> fixedRegion() const override {
    return contracts::hardware::Region::Dendy;
  }
  [[nodiscard]] unsigned audioSampleRate() const override {
    return logic::hardware::Apu2a03::SAMPLE_RATE;
  }
  void takeAudio(std::vector<float>& samples) override;
  void setButtons(unsigned port, std::uint8_t buttons) override;
  void setPortDevice(std::string_view port, std::string_view device) override;
  [[nodiscard]] std::vector<contracts::hardware::SlotCard> slotCards() const override;
  [[nodiscard]] unsigned padPortCount() const override {
    return static_cast<unsigned>(joypads_.size());
  }
  void input(const contracts::hardware::InputEvent& event) override;
  /** 机器自带的步步高矩阵键盘接收全部键盘输入。 */
  [[nodiscard]] bool keyboardIsMachineInput() const override { return true; }
  /** 没有鼠标。 */
  [[nodiscard]] bool hasMouse() const override { return false; }
  [[nodiscard]] std::vector<contracts::hardware::PadOccupancy> padOccupancies() const override {
    return inputPort_.occupancies();
  }
  [[nodiscard]] contracts::hardware::CpuRegisters cpuRegisters() const override {
    return cpu_.registers();
  }
  [[nodiscard]] const contracts::hardware::Clock& clock() const override { return scheduler_; }
  contracts::hardware::CartridgeSlot& cartridgeSlot() override { return slot_; }
  contracts::hardware::IrqOutput& cartridgeIrq() override { return cartridgeIrq_; }
  contracts::hardware::MachineDebugger* debugger() override { return this; }
  /** 没有软驱与磁带接口。 */
  [[nodiscard]] unsigned floppyDriveCount() const override { return 0; }
  contracts::hardware::FloppyDrive* floppyDrive(unsigned /*index*/) override { return nullptr; }
  contracts::hardware::PrinterControl* printer() override { return printer_.get(); }
  contracts::hardware::TapeControl* tape() override { return nullptr; }
  [[nodiscard]] bool supportsState() const override { return true; }
  void releaseKeys() override { keyboard_.releaseAll(); }
  [[nodiscard]] std::vector<std::uint8_t> saveState() const override;
  void loadState(std::span<const std::uint8_t> state) override;

  /* 测试与调试用。 */
  [[nodiscard]] logic::hardware::Ppu2c02& ppu() { return ppu_; }
  [[nodiscard]] const logic::hardware::Ppu2c02& ppu() const { return ppu_; }
  [[nodiscard]] logic::hardware::Apu2a03& apu() { return apu_; }
  [[nodiscard]] BbkYuyin2Board& board() { return board_; }
  [[nodiscard]] const BbkYuyin2Board& board() const { return board_; }
  [[nodiscard]] logic::hardware::KeyboardMatrix& keyboard() { return keyboard_; }
  [[nodiscard]] logic::hardware::SpeechLpc& speech() { return speech_.chip(); }
  /** 2K 内部 RAM。 */
  [[nodiscard]] const contracts::hardware::StorageRegion& internalRam() const { return ram_; }
  /** 无副作用地读 CPU 或 PPU 总线。 */
  std::uint8_t peekCpuBus(std::uint16_t address) { return cpuBus_.peek(address); }
  std::uint8_t peekPpuBus(std::uint16_t address) { return ppuBus_.peek(address); }

 private:
  /** 打印机的 busyN 线接 $4016 位 0，高电平驱动该位。 */
  class PrinterReadyLine final : public contracts::hardware::InputPortDevice {
   public:
    explicit PrinterReadyLine(const contracts::hardware::ParallelPort& port) : port_(port) {}
    void write(std::uint16_t /*address*/, std::uint8_t /*value*/) override {}
    contracts::hardware::BusRead read(std::uint16_t address) override;
    /** 接打印机时占用手柄口 1，拔下后手柄恢复。 */
    [[nodiscard]] std::optional<contracts::hardware::PadSocket> padSocket() const override {
      return contracts::hardware::PadSocket{
          0U, contracts::hardware::PadOccupant::Printer, port_.attached()};
    }

   private:
    const contracts::hardware::ParallelPort& port_;
  };

  /* MachineDebugger */
  [[nodiscard]] std::vector<contracts::hardware::MemorySpace> memorySpaces() const override;
  void readMemory(std::string_view space, std::uint32_t address,
                  std::span<std::uint8_t> out) override;
  void writeMemory(std::string_view space, std::uint32_t address,
                   std::span<const std::uint8_t> bytes) override;
  [[nodiscard]] contracts::hardware::AddressTarget resolve(
      std::string_view space, std::uint32_t address) const override;
  [[nodiscard]] std::vector<std::string> stateModules() const override;
  [[nodiscard]] std::vector<contracts::hardware::StateField> readState(
      std::string_view module) const override;
  void writeState(std::string_view module,
                  std::span<const contracts::hardware::StateField> fields) override;
  contracts::hardware::StepResult step(contracts::hardware::StepUnit unit,
                                       std::uint64_t count,
                                       bool stopAtBreakpoints) override;
  contracts::hardware::Breakpoint addBreakpoint(
      contracts::hardware::BreakpointKind kind, std::uint16_t first, std::uint16_t last,
      const std::string& condition) override {
    return debug_.addBreakpoint(kind, first, last, condition);
  }
  std::optional<contracts::hardware::Breakpoint> updateBreakpoint(
      std::uint32_t id, std::optional<bool> enabled,
      const std::optional<std::string>& condition) override {
    return debug_.updateBreakpoint(id, enabled, condition);
  }
  bool removeBreakpoint(std::uint32_t id) override { return debug_.removeBreakpoint(id); }
  std::size_t clearBreakpoints() override { return debug_.clearBreakpoints(); }
  [[nodiscard]] std::vector<contracts::hardware::Breakpoint> breakpoints() const override {
    return debug_.breakpoints();
  }
  std::optional<contracts::hardware::BreakpointHit> takeBreakpointHit() override {
    return debug_.takeBreakpointHit();
  }
  std::uint32_t startRecorder(
      const contracts::hardware::RecorderSpec& spec) override {
    return debug_.startRecorder(spec);
  }
  contracts::hardware::RecorderOutput stopRecorder(std::uint32_t id) override {
    return debug_.stopRecorder(id);
  }
  [[nodiscard]] contracts::hardware::RecorderSlice readRecorder(
      std::uint32_t id, std::uint64_t from, std::uint32_t maxLines) const override {
    return debug_.readRecorder(id, from, maxLines);
  }
  [[nodiscard]] std::vector<contracts::hardware::DisassembledInstruction> disassemble(
      std::uint16_t address, std::uint32_t count) override {
    return debug_.disassemble(address, count);
  }
  void startCdl(std::size_t size,
                contracts::hardware::CdlResolver resolver) override {
    debug_.startCdl(size, std::move(resolver));
  }
  void stopCdl() override { debug_.stopCdl(); }
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> cdlFlags() const override {
    return debug_.cdlFlags();
  }
  [[nodiscard]] std::vector<contracts::hardware::CallFrame> callStack() const override {
    return debug_.callStack();
  }
  void startProfiler() override { debug_.startProfiler(); }
  void stopProfiler() override { debug_.stopProfiler(); }
  [[nodiscard]] std::optional<contracts::hardware::ProfileReport> profile() const override {
    return debug_.profile();
  }
  void startEventLog(std::uint32_t maxEvents) override { debug_.startEventLog(maxEvents); }
  void stopEventLog() override { debug_.stopEventLog(); }
  [[nodiscard]] std::optional<contracts::hardware::EventLogOutput> eventLog(
      std::optional<std::uint64_t> fromFrame,
      std::uint32_t maxEvents) const override {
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
  /** 空卡槽与其 IRQ 引脚只用于满足 Machine 契约，不挂到总线上。 */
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
  logic::hardware::KeyboardMatrix keyboard_{logic::hardware::KeyboardMatrix::KeyTable::Bbg};
  PadApuPort padApuPort_;
  hardware::KeyboardLines<logic::hardware::KeyboardMatrix> keyboardLines_;
  hardware::SpeechUnit speech_;
  contracts::hardware::NullParallelPort nullParallel_;
  std::unique_ptr<logic::hardware::PrinterEscp> printer_;
  contracts::hardware::ParallelPort& parallel_;
  PrinterReadyLine printerReadyLine_;
  hardware::InputPort inputPort_;
  BbkYuyin2Board board_;
  logic::hardware::Cpu6502 cpu_;
  CpuDebugKit debug_;

  /** 默认两个手柄口接手柄，并口接打印机。 */
  hardware::PortDevices ports_;
  bool poweredOn_{false};
};

}  /* namespace ember::bootstrap */
