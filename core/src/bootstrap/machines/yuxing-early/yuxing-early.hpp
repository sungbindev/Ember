/*
 * ------------------------------------------------------------------------
 * 名称：yuxing-early.hpp
 * 说明：裕兴早期学习机（486 的 V4.0C 卡、586 的 V5 卡、BS2in1 卡）的装配：
 *       2A03 的 CPU 与 APU、2C02 的 PPU、精灵 DMA、手柄口 1 与 2、XT 键盘、
 *       磁带机、打印机与早期主板。三个型号共用一个主机类，按 Variant 区分。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-27
 * 备注：时钟与制式同裕兴后期整机（主时钟 26,601,712 Hz，CPU 15 分频，Dendy 时序）；
 *       V586 接软驱 A（WPS 芯片的磁盘操作使用，软驱口与后期裕兴同接法）；486/BS2 没有软驱；
 *       三个型号都没有语音芯片、鼠标与调制解调器（反汇编核实，见 docs/16-裕兴早期机型.md）；
 *       键盘是 XT 协议（$4016/$4017），磁带与打印机接在 $4016 的扩展线上；
 *       486/586 学习卡上的扩展芯片插座经扩展槽框架插拔（一槽一卡，换卡断电重开），BS2in1 没有扩展芯片插座；
 *       BS2in1 的 BASIC 版本开关（BS.2A / BS PLUS）由 hasBasicVersionSwitch/setBasicVersion 控制。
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
#include <vector>

#include "bootstrap/hardware/debug/cpu-debug-kit.hpp"
#include "bootstrap/hardware/fdc-unit.hpp"
#include "bootstrap/hardware/input-port.hpp"
#include "bootstrap/hardware/port-devices.hpp"
#include "bootstrap/hardware/ports/keyboard-lines.hpp"
#include "bootstrap/hardware/ports/tape-port.hpp"
#include "bootstrap/machines/common/pad-apu-port.hpp"
#include "bootstrap/machines/yuxing-early/yuxing-early-board.hpp"
#include "bootstrap/machines/common/yuxing-printer-port.hpp"
#include "contracts/hardware/floppy-activity.hpp"
#include "contracts/hardware/input-event.hpp"
#include "contracts/hardware/machine.hpp"
#include "contracts/hardware/printer-output.hpp"
#include "contracts/hardware/slot-cards.hpp"
#include "logic/hardware/apu-2a03/apu-2a03.hpp"
#include "logic/hardware/bus/mapped-bus.hpp"
#include "logic/hardware/cartridge-slot/standard-cartridge-slot.hpp"
#include "logic/hardware/cpu-6502/cpu-6502.hpp"
#include "logic/hardware/dma-2a03/dma-2a03.hpp"
#include "logic/hardware/floppy-drive/standard-floppy-drive.hpp"
#include "logic/hardware/joypad/joypad.hpp"
#include "logic/hardware/keyboard-matrix/keyboard-matrix.hpp"
#include "logic/hardware/keyboard-xt/keyboard-xt.hpp"
#include "logic/hardware/lines/line-output.hpp"
#include "logic/hardware/lines/wired-or-line.hpp"
#include "logic/hardware/pad-2a03/pad-2a03.hpp"
#include "logic/hardware/ppu-2c02/ppu-2c02.hpp"
#include "logic/hardware/printer-escp/printer-escp.hpp"
#include "logic/hardware/ram/ram-block.hpp"
#include "logic/hardware/scheduler/master-scheduler.hpp"
#include "logic/hardware/tape-deck/tape-deck.hpp"

namespace ember::bootstrap {

/** 裕兴早期学习机。 */
class YuxingEarlyMachine final : public contracts::hardware::Machine, private contracts::hardware::MachineDebugger {
 public:
  /** 主时钟频率（赫兹）。 */
  static constexpr double MASTER_CLOCK_HZ = 26'601'712.0;
  /** 每个 PPU 点的主时钟周期数。 */
  static constexpr contracts::hardware::MasterTime PPU_TICKS_PER_DOT = 5;
  /* V486/BS2 跑 NTSC 行数的时序（CPU 分频 15、PPU 分频 5，3 点/周期，262 行，vblank 241 行，约 60Hz）：
     每帧 CPU 周期数不是整数，BIOS 轮询 $2002 的相位逐帧漂移，轮询能等到 vblank。
     不能用 PAL 312 行：F5 进 BG 环境（$C400）时，从字模上传的 vblank 同步到 $C436 开 NMI
     是一段固定周期数的路径，PAL 帧长让它总落在 vblank 里、中断向量还没装好就触发 NMI 跑飞复位；
     NTSC 帧长让这段路径落在渲染区，开 NMI 时不在 vblank，向量装好后下一个 vblank 才进 NMI。
     V586 是后期 mapper 169 板，跑 Dendy 时序（313 行，vblank 292 行）。 */
  static constexpr contracts::hardware::MasterTime cpuTicksFor(YuxingEarlyBoard::Variant v) { static_cast<void>(v); return 15; }
  static constexpr int scanlinesFor(YuxingEarlyBoard::Variant v) { return v == YuxingEarlyBoard::Variant::V586 ? 313 : 262; }
  static constexpr int vblankLineFor(YuxingEarlyBoard::Variant v) { return v == YuxingEarlyBoard::Variant::V586 ? 292 : 241; }
  /** 上电后 PPU 第 0 点相对时间 0 的延迟（主时钟周期数）。 */
  static constexpr contracts::hardware::MasterTime PPU_PHASE_TICKS = 1;

  /**
   * @param rom ROM 内容，大小按型号（V486/BS2 192K，V586 512K）。
   * @param variant 型号。
   * @param basicVersion BS2 的 BASIC 版本开关（0 = BS.2A，1 = BS PLUS）；其余型号忽略。
   * @param tapeDeck 磁带机：独立于主机的设备，由外面创建并共用；为空时主机自己带一台（测试用）。
   * @param printerOutput 打印机输出的页交给它；为空时不接打印机。
   * @param cards 扩展槽配置：槽 1 的 ROM 卡插进扩展芯片插座（仅 486/586，BS2in1 没有插座、忽略）；来源供读档时把芯片放回。
   * @param floppyActivity 软驱马达开关变化时通知它，必须活到主机销毁；为空时不通知。仅 V586 使用。
   * @param floppyDrive 软驱 A：独立于主机的设备，由外面创建并在多台主机之间共用，
   *   主机创建时接入、销毁时解除，盘片留在里面；为空时 V586 自己带一个（测试用）。486/BS2 忽略。
   * @throws shared::CoreError hardware.invalidArgument：ROM 大小不对，或芯片 ROM 不合格。
   */
  explicit YuxingEarlyMachine(std::vector<std::uint8_t> rom, YuxingEarlyBoard::Variant variant, unsigned basicVersion = 0,
                              std::shared_ptr<logic::hardware::TapeDeck> tapeDeck = nullptr, contracts::hardware::PrinterOutput* printerOutput = nullptr,
                              const contracts::hardware::SlotCardConfig& cards = {}, contracts::hardware::FloppyActivity* floppyActivity = nullptr,
                              std::shared_ptr<logic::hardware::StandardFloppyDrive> floppyDrive = nullptr);
  ~YuxingEarlyMachine() override;

  YuxingEarlyMachine(const YuxingEarlyMachine&) = delete;
  YuxingEarlyMachine& operator=(const YuxingEarlyMachine&) = delete;

  void powerOn() override;
  void powerOff() override;
  void softReset() override;
  [[nodiscard]] bool isPoweredOn() const override { return poweredOn_; }
  void run(contracts::hardware::MasterTime ticks) override;
  void runFrame() override;
  [[nodiscard]] contracts::hardware::FrameBuffer frame() const override { return ppu_.frame(); }
  [[nodiscard]] double framesPerSecond() const override { return MASTER_CLOCK_HZ / (static_cast<double>(PPU_TICKS_PER_DOT) * 341.0 * scanlinesFor(variant_)); }
  [[nodiscard]] std::optional<contracts::hardware::Region> fixedRegion() const override { return variant_ == YuxingEarlyBoard::Variant::V586 ? contracts::hardware::Region::Dendy : contracts::hardware::Region::Ntsc; }
  [[nodiscard]] unsigned audioSampleRate() const override { return logic::hardware::Apu2a03::SAMPLE_RATE; }
  void takeAudio(std::vector<float>& samples) override;
  void setButtons(unsigned port, std::uint8_t buttons) override;
  void setPortDevice(std::string_view port, std::string_view device) override;
  [[nodiscard]] unsigned padPortCount() const override { return static_cast<unsigned>(joypads_.size()); }
  void input(const contracts::hardware::InputEvent& event) override;
  [[nodiscard]] bool keyboardIsMachineInput() const override { return true; }
  [[nodiscard]] std::vector<contracts::hardware::PadOccupancy> padOccupancies() const override { return inputPort_.occupancies(); }
  [[nodiscard]] contracts::hardware::CpuRegisters cpuRegisters() const override { return cpu_.registers(); }
  [[nodiscard]] const contracts::hardware::Clock& clock() const override { return scheduler_; }
  contracts::hardware::CartridgeSlot& cartridgeSlot() override { return slot_; }
  contracts::hardware::IrqOutput& cartridgeIrq() override { return cartridgeIrq_; }
  contracts::hardware::MachineDebugger* debugger() override { return this; }
  [[nodiscard]] unsigned floppyDriveCount() const override { return variant_ == YuxingEarlyBoard::Variant::V586 ? 1 : 0; }
  contracts::hardware::FloppyDrive* floppyDrive(unsigned index) override { return floppy_ != nullptr && index == 0 ? floppy_.get() : nullptr; }
  contracts::hardware::PrinterControl* printer() override { return printer_.get(); }
  contracts::hardware::TapeControl* tape() override { return tapeDeck_.get(); }
  [[nodiscard]] std::vector<contracts::hardware::SlotCard> slotCards() const override;
  [[nodiscard]] bool hasColorSwitch() const override { return false; }
  /** BS2in1 是否有 BASIC 版本拨动开关。 */
  [[nodiscard]] bool hasBasicVersionSwitch() const override { return variant_ == YuxingEarlyBoard::Variant::BS2; }
  /** 现在的 BASIC 版本（0 = BS.2A，1 = BS PLUS）；没有开关的机型恒为 0。 */
  [[nodiscard]] unsigned basicVersion() const override { return basicVersion_; }
  /** 拨动 BASIC 版本开关；没有开关的机型没有效果。换版本由外面断电重开生效。 */
  void setBasicVersion(unsigned version) override;
  [[nodiscard]] bool supportsState() const override { return true; }
  void releaseKeys() override {
    keyboard_.releaseAll();
    bs2Keyboard_.releaseAll();
  }
  [[nodiscard]] std::vector<std::uint8_t> saveState() const override;
  void loadState(std::span<const std::uint8_t> state) override;

  /* 测试与调试用 */
  [[nodiscard]] logic::hardware::Ppu2c02& ppu() { return ppu_; }
  [[nodiscard]] YuxingEarlyBoard& board() { return board_; }
  [[nodiscard]] const YuxingEarlyBoard& board() const { return board_; }
  [[nodiscard]] logic::hardware::KeyboardXt& keyboard() { return keyboard_; }
  [[nodiscard]] logic::hardware::KeyboardMatrix& bs2Keyboard() { return bs2Keyboard_; }
  [[nodiscard]] const contracts::hardware::StorageRegion& internalRam() const { return ram_; }
  std::uint8_t peekCpuBus(std::uint16_t address) { return cpuBus_.peek(address); }

 private:
  /** 软驱控制器的中断不接 CPU：程序查询状态。 */
  class IgnoredInterrupts final : public contracts::hardware::InterruptSink {
   public:
    void raise(std::uint8_t /*sourceMask*/) override {}
  };

  /** XT 键盘在输入口上的信号线：写 $4016 交给键盘，读 $4016 位 1 是握手、$4017 是被要的半字节。 */
  class KeyboardLines final : public contracts::hardware::InputPortDevice {
   public:
    KeyboardLines(logic::hardware::KeyboardXt& keyboard, logic::hardware::MasterScheduler& scheduler, double masterClockHz, double framesPerSecond)
        : keyboard_(keyboard),
          scheduler_(scheduler),
          framePeriod_(static_cast<contracts::hardware::MasterTime>(masterClockHz / framesPerSecond)) {}
    void write(std::uint16_t address, std::uint8_t value) override;
    contracts::hardware::BusRead read(std::uint16_t address) override;
    void reset() { lastFrame_ = -1; }
    void saveState(contracts::hardware::StateWriter& out) const;
    void loadState(contracts::hardware::StateReader& in);

   private:
    void syncIfDue();
    logic::hardware::KeyboardXt& keyboard_;
    logic::hardware::MasterScheduler& scheduler_;
    contracts::hardware::MasterTime framePeriod_;
    /* 上次采样的帧序号（从上电起算）；-1 表示还没采样过。 */
    std::int64_t lastFrame_{-1};
  };

  /** 读档：按存档记下的有无、文件名与 CRC 把芯片放回插座；内容从卡目录读回。 */
  void restoreChip(bool present, const std::string& file, std::uint32_t crc);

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
  contracts::hardware::RecorderSlice readRecorder(std::uint32_t id, std::uint64_t from, std::uint32_t maxLines) const override { return debug_.readRecorder(id, from, maxLines); }
  std::vector<contracts::hardware::DisassembledInstruction> disassemble(std::uint16_t address, std::uint32_t count) override { return debug_.disassemble(address, count); }
  void startCdl(std::size_t size, contracts::hardware::CdlResolver resolver) override { debug_.startCdl(size, std::move(resolver)); }
  void stopCdl() override { debug_.stopCdl(); }
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> cdlFlags() const override { return debug_.cdlFlags(); }
  std::vector<contracts::hardware::CallFrame> callStack() const override { return debug_.callStack(); }
  void startProfiler() override { debug_.startProfiler(); }
  void stopProfiler() override { debug_.stopProfiler(); }
  std::optional<contracts::hardware::ProfileReport> profile() const override { return debug_.profile(); }
  void startEventLog(std::uint32_t maxEvents) override { debug_.startEventLog(maxEvents); }
  void stopEventLog() override { debug_.stopEventLog(); }
  std::optional<contracts::hardware::EventLogOutput> eventLog(std::optional<std::uint64_t> fromFrame, std::uint32_t maxEvents) const override { return debug_.eventLog(fromFrame, maxEvents); }
  contracts::hardware::DebugExtensions* extensions() override { return &debug_; }
  [[nodiscard]] std::vector<std::uint32_t> colorTable() const override {
    const auto table = ppu_.colorTable();
    return {table.begin(), table.end()};
  }

  YuxingEarlyBoard::Variant variant_;
  /** 每个 CPU 周期的主时钟周期数（按机型的时序）。 */
  contracts::hardware::MasterTime cpuTicks_;
  unsigned basicVersion_;
  std::optional<std::vector<std::uint8_t>> chip_;
  /** 插着的芯片 ROM 的文件名（卡目录里的 .rom 文件）；没有插芯片时为空。 */
  std::string chipFile_;
  /** 读档时按存档记下的文件名把芯片 ROM 读回；为空时读档不能换回不同的芯片。 */
  std::shared_ptr<const contracts::hardware::CardRomSource> cardSource_;
  logic::hardware::MasterScheduler scheduler_;
  logic::hardware::WiredOrIrqLine irq_;
  logic::hardware::WiredOrIrqLine nmi_;
  logic::hardware::WiredOrRdyLine rdy_;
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
  std::shared_ptr<logic::hardware::TapeDeck> tapeDeck_;
  /** 软驱 A（仅 V586）；486/BS2 为空。 */
  std::shared_ptr<logic::hardware::StandardFloppyDrive> floppy_;
  IgnoredInterrupts ignoredInterrupts_;
  /** 软驱控制器（仅 V586）。 */
  std::unique_ptr<hardware::FdcUnit> fdc_;
  std::unique_ptr<logic::hardware::PrinterEscp> printer_;
  YuxingPrinterPort printerPort_;
  hardware::TapePort tapePort_;
  PadApuPort padApuPort_;
  logic::hardware::KeyboardXt keyboard_;
  KeyboardLines keyboardLines_;
  /** BS2 的矩阵键盘（keyboard-matrix、Bs2 键位表，接 $4016/$4017）；486/586 用上面的 XT 键盘。 */
  logic::hardware::KeyboardMatrix bs2Keyboard_{logic::hardware::KeyboardMatrix::KeyTable::Bs2};
  hardware::KeyboardLines<logic::hardware::KeyboardMatrix> bs2KeyboardLines_{bs2Keyboard_};
  hardware::InputPort inputPort_;
  hardware::PortDevices ports_;
  YuxingEarlyBoard board_;
  logic::hardware::Cpu6502 cpu_;
  CpuDebugKit debug_;
  bool poweredOn_{false};
};

}  // namespace ember::bootstrap