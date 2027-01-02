/*
 * ------------------------------------------------------------------------
 * 名称：bbg.hpp
 * 说明：主机型号 bbg（步步高学习机：软驱一号与 98 两个容量变体）的装配：2A03 的 CPU 与 APU、2C02 的 PPU、精灵 DMA、
 *       手柄口 1 与 2、键盘、鼠标、软驱控制器、并口、语音芯片、MMC3 电路与主板。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-16
 * 备注：时钟：主时钟 26,601,712 Hz，CPU 15 分频（约 1.7734 MHz），
 *       PPU 5 分频（每个 CPU 周期 3 个点），每行 341 点、每帧 312 行、
 *       vblank 从第 291 行起、没有奇数帧跳点（50 Hz，Dendy 时序）；
 *       APU 用 NTSC 周期表；
 *       CPU 总线与 PPU 总线的译码见 bbg.cpp 与 bbg-board.hpp；
 *       整机机型没有卡带，Machine 契约要求的卡槽是一个空的、不挂载的卡槽；
 *       软驱控制器的中断不接 CPU，固件靠查询 $FF98 的位 6 得知；
 *       语音芯片的输出按主时钟时间混进 APU 的声音；
 *       并口接一台虚拟针式打印机（有输出方时），打印机 10 秒没有数据就输出当前页；
 *       具体实现只在这里创建并连线，模块之间不互相引用。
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

#include "bootstrap/hardware/fdc-unit.hpp"
#include "bootstrap/hardware/input-port.hpp"
#include "bootstrap/hardware/mouse-motion.hpp"
#include "bootstrap/hardware/parallel-port-switch.hpp"
#include "bootstrap/hardware/port-devices.hpp"
#include "bootstrap/hardware/ports/keyboard-lines.hpp"
#include "bootstrap/hardware/speech-unit.hpp"
#include "bootstrap/machines/bbg/bbg-board.hpp"
#include "bootstrap/machines/bbg/bbg-input-lines.hpp"
#include "bootstrap/hardware/debug/cpu-debug-kit.hpp"
#include "bootstrap/machines/common/pad-apu-port.hpp"
#include "contracts/hardware/bus-device.hpp"
#include "contracts/hardware/floppy-activity.hpp"
#include "contracts/hardware/interrupt-sink.hpp"
#include "contracts/hardware/machine.hpp"
#include "contracts/hardware/parallel-port.hpp"
#include "logic/hardware/apu-2a03/apu-2a03.hpp"
#include "logic/hardware/bus/mapped-bus.hpp"
#include "logic/hardware/cartridge-slot/standard-cartridge-slot.hpp"
#include "logic/hardware/cpu-6502/cpu-6502.hpp"
#include "logic/hardware/dma-2a03/dma-2a03.hpp"
#include "logic/hardware/floppy-drive/standard-floppy-drive.hpp"
#include "logic/hardware/tape-deck/tape-deck.hpp"
#include "logic/hardware/joypad/joypad.hpp"
#include "logic/hardware/keyboard-matrix/keyboard-matrix.hpp"
#include "logic/hardware/lines/line-output.hpp"
#include "logic/hardware/lines/wired-or-line.hpp"
#include "logic/hardware/mapper-chips/mmc3/mmc3.hpp"
#include "logic/hardware/mouse-bbg/mouse-bbg.hpp"
#include "logic/hardware/pad-2a03/pad-2a03.hpp"
#include "logic/hardware/pclink-cable/pclink-cable.hpp"
#include "logic/hardware/ppu-2c02/ppu-2c02.hpp"
#include "logic/hardware/printer-escp/printer-escp.hpp"
#include "logic/hardware/ram/ram-block.hpp"
#include "logic/hardware/scheduler/master-scheduler.hpp"
#include "logic/hardware/speech-lpc/speech-lpc.hpp"

namespace ember::bootstrap {

/**
 * 原版 BBGDOS 越界写的兼容拦截，只装在步步高 98 上。98 的 DOS 有 RAM 盘 C:（盘号 $80），
 * 切到 RAM 盘时 `sta drive_path_stale,x`（$8298，表 $8025，X=current_drive=$80）越界写到
 * $80A5，恰好改坏 disk_set_unit 里 `LDY drive_info_a`（AC 01 80）的高字节操作数，
 * 变成 `LDY $FF01`；双软驱时若读不到 3，选驱落到 drive_info_a-1=2（不存在的驱动器），
 * 一切软盘访问报错。指令级取证：$8298 STA $8025,X，X=$8005=$80、A=$FF（2026-12-17 实测）。
 * 真机 98 执行同一 DOS 同样写坏，双驱可用时 $FF01 读回什么没有真机数据。
 * 软驱一号的 DOS 没有 RAM 盘，盘号 $80 不出现，$80A5 实测保持 $80，不装本拦截。
 * 拦截条件：目标地址 $80A5、写入值 $FF、且前两字节正是 LDY 绝对寻址的操作码与低操作数
 * （AC 01）时不交给主板，其余读写照常转发；拦回后双驱选驱正常（实测 dir a:/dir b: 各读各盘）。
 */
class BbgDosStrayWriteGuard final : public contracts::hardware::BusDevice {
 public:
  explicit BbgDosStrayWriteGuard(contracts::hardware::BusDevice& inner) : inner_(inner) {}

  contracts::hardware::BusRead read(std::uint16_t address) override { return inner_.read(address); }
  contracts::hardware::BusRead peek(std::uint16_t address) override { return inner_.peek(address); }

  void write(std::uint16_t address, std::uint8_t value) override {
    if (address == 0x80A5 && value == 0xFF && inner_.peek(0x80A3).value == 0xAC && inner_.peek(0x80A4).value == 0x01) return;
    inner_.write(address, value);
  }

 private:
  contracts::hardware::BusDevice& inner_;
};

/** 步步高学习机。 */
class BbgMachine final : public contracts::hardware::Machine, private contracts::hardware::MachineDebugger {
 public:
  /** 主时钟频率（赫兹）。 */
  static constexpr double MASTER_CLOCK_HZ = 26'601'712.0;
  /** 每个 CPU 周期的主时钟周期数。 */
  static constexpr contracts::hardware::MasterTime CPU_TICKS_PER_CYCLE = 15;
  /** 每个 PPU 点的主时钟周期数。 */
  static constexpr contracts::hardware::MasterTime PPU_TICKS_PER_DOT = 5;
  /** 每帧的行数与 vblank 起始行。 */
  static constexpr int SCANLINES_PER_FRAME = 312;
  static constexpr int VBLANK_LINE = 291;

  /**
   * @param variant 机型的容量（软驱一号或 98）。
   * @param bios BIOS ROM 的内容，大小必须等于 variant.romSize（不含 iNES 文件头）。
   * @param printerOutput 打印机输出的页交给它，必须活到主机销毁；为空时并口不接打印机。
   * @param floppyActivity 软驱马达开关变化时通知它，必须活到主机销毁；为空时不通知。
   * @param floppyDrive 软驱 A：独立于主机的设备，由外面创建并在多台主机之间共用，
   *   主机创建时接入、销毁时解除，盘片留在里面；为空时主机自己带一个（测试用）。
   * @param tapeDeck 磁带机：独立于主机的设备，由外面创建并在多台主机之间共用，
   *   主机通电时接上它，机器的声音经它播放磁带、录进磁带；为空时主机自己带一台（测试用）。
   * @param floppyDriveB 软驱 B（同一控制器的驱动器 2）：真机内置一个软驱，可用软驱线外接第二个；用法同 floppyDrive，为空时主机自己带一个（测试用）。
   * @throws shared::CoreError hardware.invalidArgument：BIOS 大小不对。
   */
  BbgMachine(const BbgVariant& variant, std::vector<std::uint8_t> bios, contracts::hardware::PrinterOutput* printerOutput = nullptr, contracts::hardware::FloppyActivity* floppyActivity = nullptr,
             std::shared_ptr<logic::hardware::StandardFloppyDrive> floppyDrive = nullptr, std::shared_ptr<logic::hardware::TapeDeck> tapeDeck = nullptr,
             std::shared_ptr<logic::hardware::StandardFloppyDrive> floppyDriveB = nullptr, contracts::hardware::PcLinkHost* pcLinkHost = nullptr);
  ~BbgMachine() override;

  BbgMachine(const BbgMachine&) = delete;
  BbgMachine& operator=(const BbgMachine&) = delete;

  void powerOn() override;
  void powerOff() override;
  void softReset() override;
  [[nodiscard]] bool isPoweredOn() const override { return poweredOn_; }
  void run(contracts::hardware::MasterTime ticks) override;
  void runFrame() override;
  [[nodiscard]] contracts::hardware::FrameBuffer frame() const override { return ppu_.frame(); }
  [[nodiscard]] double framesPerSecond() const override { return MASTER_CLOCK_HZ / (static_cast<double>(PPU_TICKS_PER_DOT) * 341.0 * SCANLINES_PER_FRAME); }
  [[nodiscard]] std::optional<contracts::hardware::Region> fixedRegion() const override { return contracts::hardware::Region::Dendy; }
  [[nodiscard]] unsigned audioSampleRate() const override { return logic::hardware::Apu2a03::SAMPLE_RATE; }
  void takeAudio(std::vector<float>& samples) override;
  void setButtons(unsigned port, std::uint8_t buttons) override;
  void setPortDevice(std::string_view port, std::string_view device) override;
  [[nodiscard]] unsigned padPortCount() const override { return static_cast<unsigned>(joypads_.size()); }
  void input(const contracts::hardware::InputEvent& event) override;
  /** 步步高的键盘属于机器。 */
  [[nodiscard]] bool keyboardIsMachineInput() const override { return true; }
  /** 步步高的鼠标插在 15 针的手柄口 2 插座上，机内经键盘控制芯片接到 $4016、$4017：口 2 接着鼠标时才有。 */
  [[nodiscard]] bool hasMouse() const override { return mouseLines_.connected(); }
  [[nodiscard]] std::vector<contracts::hardware::PadOccupancy> padOccupancies() const override { return inputPort_.occupancies(); }
  [[nodiscard]] contracts::hardware::CpuRegisters cpuRegisters() const override { return cpu_.registers(); }
  [[nodiscard]] const contracts::hardware::Clock& clock() const override { return scheduler_; }
  contracts::hardware::CartridgeSlot& cartridgeSlot() override { return slot_; }
  contracts::hardware::IrqOutput& cartridgeIrq() override { return cartridgeIrq_; }
  contracts::hardware::MachineDebugger* debugger() override { return this; }
  [[nodiscard]] unsigned floppyDriveCount() const override { return 2; }
  contracts::hardware::FloppyDrive* floppyDrive(unsigned index) override { return index == 0 ? floppy_.get() : (index == 1 ? floppyB_.get() : nullptr); }
  contracts::hardware::PrinterControl* printer() override { return printer_.get(); }
  contracts::hardware::TapeControl* tape() override { return tapeDeck_.get(); }
  [[nodiscard]] bool supportsState() const override { return true; }
  void releaseKeys() override { keyboard_.releaseAll(); }
  [[nodiscard]] std::vector<std::uint8_t> saveState() const override;
  void loadState(std::span<const std::uint8_t> state) override;

  /* 测试与调试用 */
  [[nodiscard]] logic::hardware::Ppu2c02& ppu() { return ppu_; }
  [[nodiscard]] const logic::hardware::Ppu2c02& ppu() const { return ppu_; }
  [[nodiscard]] logic::hardware::Apu2a03& apu() { return apu_; }
  [[nodiscard]] BbgBoard& board() { return board_; }
  [[nodiscard]] const BbgBoard& board() const { return board_; }
  [[nodiscard]] logic::hardware::KeyboardMatrix& keyboard() { return keyboard_; }
  [[nodiscard]] logic::hardware::MouseBbg& mouse() { return mouse_; }
  [[nodiscard]] logic::hardware::SpeechLpc& speech() { return speech_.chip(); }
  /** 2K 内部 RAM。 */
  [[nodiscard]] const contracts::hardware::StorageRegion& internalRam() const { return ram_; }
  /** 不经 CPU 读 CPU 总线，读不改变状态。 */
  std::uint8_t peekCpuBus(std::uint16_t address) { return cpuBus_.peek(address); }

 private:
  /** 软驱控制器的中断不接 CPU：固件查询状态位。 */
  class IgnoredInterrupts final : public contracts::hardware::InterruptSink {
   public:
    void raise(std::uint8_t /*sourceMask*/) override {}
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

  /** 把鼠标事件换算成鼠标的位移与按键。 */
  void applyMouse(const contracts::hardware::MouseInput& mouse);

  logic::hardware::MasterScheduler scheduler_;
  logic::hardware::WiredOrIrqLine irq_;
  logic::hardware::WiredOrIrqLine nmi_;
  logic::hardware::WiredOrRdyLine rdy_;
  /** 卡槽的 IRQ 引脚（整机机型没有卡带，只为满足 Machine 契约）。 */
  logic::hardware::LineIrqOutput cartridgeIrq_;
  /** 空卡槽：不挂载到任何总线。 */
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
  logic::hardware::MouseBbg mouse_;
  /** 手柄口与 APU 的帧计数器共用 $4016-$4017。 */
  PadApuPort padApuPort_;
  /** 键盘的信号线。 */
  hardware::KeyboardLines<logic::hardware::KeyboardMatrix> keyboardLines_;
  /** 鼠标的信号线（插在手柄口 2 上，接着时占用它）。 */
  BbgMouseLines mouseLines_;
  /** 手柄 2 的数据线（读 $4017 位 0，插座上插着鼠标时不驱动）。 */
  BbgPad2Line pad2Line_;
  /** $4016-$4017：按 BBG_INPUT_WIRING 接手柄口，叠加键盘、手柄 2 与鼠标。 */
  hardware::InputPort inputPort_;
  IgnoredInterrupts ignoredInterrupts_;
  std::shared_ptr<logic::hardware::StandardFloppyDrive> floppy_;
  /** 软驱 B：同一控制器的驱动器 2，独立于主机；真机用软驱线外接第二个软驱。 */
  std::shared_ptr<logic::hardware::StandardFloppyDrive> floppyB_;
  /** 磁带机：独立于主机，通电时接上。 */
  std::shared_ptr<logic::hardware::TapeDeck> tapeDeck_;
  hardware::FdcUnit fdc_;
  hardware::SpeechUnit speech_;
  /** 没有接打印机的并口。 */
  contracts::hardware::NullParallelPort nullParallel_;
  /** 虚拟针式打印机；没有输出方时为空。 */
  std::unique_ptr<logic::hardware::PrinterEscp> printer_;
  /** PC 通讯电缆：并口上的 PC 服务端，把电脑目录共享成一个盘；宿主能力为空时不应答。 */
  logic::hardware::PcLinkCable pclink_;
  /** 并口切换器：在打印机与 PC 通讯电缆之间选一个，都没选时是空口。 */
  hardware::ParallelPortSwitch parallelSwitch_;
  /** 并口：固定接切换器，由 setPortDevice 选中打印机或 PC 通讯电缆。 */
  contracts::hardware::ParallelPort& parallel_;
  logic::hardware::mapper_chips::Mmc3 mmc3_;
  BbgBoard board_;
  /** 主板 CPU 侧的兼容拦截：丢弃原版 BBGDOS 改坏自己选驱指令的越界写。 */
  BbgDosStrayWriteGuard dosGuard_;
  logic::hardware::Cpu6502 cpu_;
  /** 断点、记录、代码数据标记与反汇编。 */
  CpuDebugKit debug_;

  /** 鼠标事件到整数位移的换算（留着凑不够 1 个单位的小数）。 */
  hardware::MouseMotion mouseMotion_;
  /** 端口现在接着的设备：手柄口 1 接手柄，手柄口 2 接手柄或鼠标，并口接打印机。 */
  hardware::PortDevices ports_;
  bool poweredOn_{false};
};

}  /* namespace ember::bootstrap */
