/*
 * ------------------------------------------------------------------------
 * 名称：avcard.hpp
 * 说明：声像卡整机装配：NTSC 时序的 FC 芯片组（2K 内部 RAM、2C02 PPU、2A03 APU、
 *       精灵 DMA、双手柄、磁带口、2K 名称表显存），卡槽里固定插着内置的声像卡
 *       （普里奇或奇老师，见 avcard-board）。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-31
 * 备注：NTSC：主时钟 21.477272 MHz，CPU 12 分频、PPU 4 分频，每帧 262 行，
 *       开启背景的奇数帧少一个点。没有键盘、鼠标、软驱与打印机；
 *       磁带机是独立外设，通电时接上，声像磁带的右声道经卡上电路取数据。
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
#include "bootstrap/hardware/ports/tape-port.hpp"
#include "bootstrap/machines/avcard/avcard-board.hpp"
#include "bootstrap/machines/common/pad-apu-port.hpp"
#include "contracts/hardware/machine.hpp"
#include "logic/hardware/apu-2a03/apu-2a03.hpp"
#include "logic/hardware/bus/mapped-bus.hpp"
#include "logic/hardware/cartridge-slot/standard-cartridge-slot.hpp"
#include "logic/hardware/cpu-6502/cpu-6502.hpp"
#include "logic/hardware/dma-2a03/dma-2a03.hpp"
#include "logic/hardware/joypad/joypad.hpp"
#include "logic/hardware/lines/line-output.hpp"
#include "logic/hardware/lines/wired-or-line.hpp"
#include "logic/hardware/nametable-ram/nametable-ram.hpp"
#include "logic/hardware/pad-2a03/pad-2a03.hpp"
#include "logic/hardware/ppu-2c02/ppu-2c02.hpp"
#include "logic/hardware/ram/ram-block.hpp"
#include "logic/hardware/scheduler/master-scheduler.hpp"
#include "logic/hardware/tape-deck/tape-deck.hpp"

namespace ember::bootstrap {

/** 声像卡整机（普里奇 / 奇老师）。 */
class AvcardMachine final : public contracts::hardware::Machine, private contracts::hardware::MachineDebugger {
 public:
  /** NTSC 时序。 */
  static constexpr double MASTER_CLOCK_HZ = 21'477'272.0;
  static constexpr contracts::hardware::MasterTime CPU_TICKS_PER_CYCLE = 12;
  static constexpr contracts::hardware::MasterTime PPU_TICKS_PER_DOT = 4;
  static constexpr int SCANLINES_PER_FRAME = 262;
  static constexpr int VBLANK_LINE = 241;
  /** 上电后 PPU 第 0 点相对时间 0 的延迟（主时钟周期数），决定 CPU 与 PPU 的相位。 */
  static constexpr contracts::hardware::MasterTime PPU_PHASE_TICKS = 1;
  /** 内部 RAM 的容量。 */
  static constexpr std::size_t RAM_SIZE = 2048;

  /**
   * @param variant 声像卡的种类（普里奇 / 奇老师）。
   * @param rom 整个 PRG（普里奇 16K、奇老师 32K，不带文件头）。
   * @param tapeDeck 磁带机：独立于主机的设备，通电时接上；为空时主机自己带一台（测试用）。
   * @throws shared::CoreError hardware.invalidArgument：ROM 的大小不对。
   */
  explicit AvcardMachine(AvcardVariant variant, std::vector<std::uint8_t> rom, std::shared_ptr<logic::hardware::TapeDeck> tapeDeck = nullptr);
  ~AvcardMachine() override;

  AvcardMachine(const AvcardMachine&) = delete;
  AvcardMachine& operator=(const AvcardMachine&) = delete;

  void powerOn() override;
  void powerOff() override;
  void softReset() override;
  [[nodiscard]] bool isPoweredOn() const override { return poweredOn_; }
  void run(contracts::hardware::MasterTime ticks) override;
  void runFrame() override;
  [[nodiscard]] contracts::hardware::FrameBuffer frame() const override { return ppu_.frame(); }
  /** 每帧 262 行，开启背景的奇数帧少一个点，平均每帧 89341.5 个点。 */
  [[nodiscard]] double framesPerSecond() const override { return MASTER_CLOCK_HZ / (static_cast<double>(PPU_TICKS_PER_DOT) * (341.0 * SCANLINES_PER_FRAME - 0.5)); }
  [[nodiscard]] std::optional<contracts::hardware::Region> fixedRegion() const override { return contracts::hardware::Region::Ntsc; }
  [[nodiscard]] unsigned audioSampleRate() const override { return logic::hardware::Apu2a03::SAMPLE_RATE; }
  void takeAudio(std::vector<float>& samples) override;
  void setButtons(unsigned port, std::uint8_t buttons) override;
  [[nodiscard]] unsigned padPortCount() const override { return static_cast<unsigned>(joypads_.size()); }
  void input(const contracts::hardware::InputEvent& event) override { slot_.input(event); }
  /** 没有键盘。 */
  [[nodiscard]] bool keyboardIsMachineInput() const override { return false; }
  /** 没有鼠标。 */
  [[nodiscard]] bool hasMouse() const override { return false; }
  [[nodiscard]] std::vector<contracts::hardware::PadOccupancy> padOccupancies() const override { return inputPort_.occupancies(); }
  [[nodiscard]] contracts::hardware::CpuRegisters cpuRegisters() const override { return cpu_.registers(); }
  [[nodiscard]] const contracts::hardware::Clock& clock() const override { return scheduler_; }
  contracts::hardware::CartridgeSlot& cartridgeSlot() override { return slot_; }
  contracts::hardware::IrqOutput& cartridgeIrq() override { return cartridgeIrq_; }
  contracts::hardware::MachineDebugger* debugger() override { return this; }
  contracts::hardware::TapeControl* tape() override { return tapeDeck_.get(); }
  contracts::hardware::TapeLine* tapeLine() override { return tapeDeck_.get(); }
  [[nodiscard]] std::optional<std::uint8_t> peekWorkRam(std::uint16_t address) override { return address < 0x2000 ? std::optional<std::uint8_t>(ram_.read(address & 0x07FFU)) : std::nullopt; }
  [[nodiscard]] std::uint8_t ciramRead(unsigned page, std::uint16_t offset) override { return nametableRam_.bytes()[(page & 1U) * 1024U + (offset & 0x3FFU)]; }
  [[nodiscard]] std::optional<std::pair<int, int>> videoPosition() override {
    const contracts::hardware::VideoPosition position = ppu_.positionAt(scheduler_.now());
    return std::pair<int, int>{position.scanline, position.dot};
  }
  [[nodiscard]] std::optional<contracts::hardware::MasterTime> nextVideoPoint(int scanline, int dot) override;
  [[nodiscard]] bool supportsState() const override { return true; }
  [[nodiscard]] std::vector<std::uint8_t> saveState() const override;
  void loadState(std::span<const std::uint8_t> state) override;

  /* 测试与调试用。 */
  [[nodiscard]] const AvcardBoard& board() const { return board_; }
  [[nodiscard]] logic::hardware::Ppu2c02& ppu() { return ppu_; }
  [[nodiscard]] logic::hardware::Apu2a03& apu() { return apu_; }

 private:
  /* MachineDebugger */
  [[nodiscard]] std::vector<contracts::hardware::MemorySpace> memorySpaces() const override;
  void readMemory(std::string_view space, std::uint32_t address, std::span<std::uint8_t> out) override;
  void writeMemory(std::string_view space, std::uint32_t address, std::span<const std::uint8_t> bytes) override;
  [[nodiscard]] contracts::hardware::AddressTarget resolve(std::string_view space, std::uint32_t address) const override;
  [[nodiscard]] std::vector<std::string> stateModules() const override;
  [[nodiscard]] std::vector<contracts::hardware::StateField> readState(std::string_view module) const override;
  void writeState(std::string_view module, std::span<const contracts::hardware::StateField> fields) override;
  contracts::hardware::StepResult step(contracts::hardware::StepUnit unit, std::uint64_t count, bool stopAtBreakpoints) override;
  contracts::hardware::Breakpoint addBreakpoint(contracts::hardware::BreakpointKind kind, std::uint16_t first, std::uint16_t last, const std::string& condition) override { return debug_.addBreakpoint(kind, first, last, condition); }
  std::optional<contracts::hardware::Breakpoint> updateBreakpoint(std::uint32_t id, std::optional<bool> enabled, const std::optional<std::string>& condition) override { return debug_.updateBreakpoint(id, enabled, condition); }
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
  [[nodiscard]] std::optional<contracts::hardware::EventLogOutput> eventLog(std::optional<std::uint64_t> fromFrame, std::uint32_t maxEvents) const override { return debug_.eventLog(fromFrame, maxEvents); }
  contracts::hardware::DebugExtensions* extensions() override { return &debug_; }
  [[nodiscard]] std::vector<std::uint32_t> colorTable() const override {
    const auto table = ppu_.colorTable();
    return {table.begin(), table.end()};
  }

  logic::hardware::MasterScheduler scheduler_;
  logic::hardware::WiredOrIrqLine irq_;
  logic::hardware::WiredOrIrqLine nmi_;
  logic::hardware::WiredOrRdyLine rdy_;
  /** 卡槽的 IRQ 引脚，在 IRQ 线上占一个固定来源（奇老师的下降沿经它发中断）。 */
  logic::hardware::LineIrqOutput cartridgeIrq_;
  logic::hardware::CpuAddressBus cpuBus_;
  logic::hardware::PpuAddressBus ppuBus_;

  logic::hardware::RamBlock ram_;
  logic::hardware::MirroredRam ramDevice_;
  logic::hardware::StandardCartridgeSlot slot_;
  logic::hardware::NametableRam nametableRam_;
  logic::hardware::Apu2a03 apu_;
  logic::hardware::Ppu2c02 ppu_;
  logic::hardware::Dma2a03 dma_;
  logic::hardware::Pad2a03 pad_;
  /** 声像磁带：磁带机，信号线接在 $4016-$4017；主机通电时才绑定自己的调度器。 */
  std::shared_ptr<logic::hardware::TapeDeck> tapeDeck_;
  /** $4016-$4017：手柄口与 APU 帧计数器共用，写入同时转给两边。 */
  PadApuPort padApuPort_;
  /** 磁带机的信号线（读回受写 $4016 的位 2 控制）。 */
  hardware::TapePort tapePort_;
  /** $4016-$4017：手柄口与 APU 帧计数器之上接磁带。 */
  hardware::InputPort inputPort_;
  std::array<logic::hardware::Joypad, logic::hardware::Pad2a03::PORT_COUNT> joypads_;
  logic::hardware::Cpu6502 cpu_;
  /** 断点、记录、代码数据标记与反汇编。 */
  CpuDebugKit debug_;
  /** 内置的声像卡，构造时插进卡槽，一直是插着的。 */
  AvcardBoard board_;

  bool poweredOn_{false};
};

}  // namespace ember::bootstrap