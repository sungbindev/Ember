/*
 * ------------------------------------------------------------------------
 * 名称：bit79.cpp
 * 说明：普泽 Bit 79 整机的装配、电源、运行、输入、存读档与调试接口。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-30
 * 备注：CPU 总线：$0000-$1FFF 工作 RAM（8K）、$2000-$2FFF PPU、$3000-$3FFF 主板 I/O、
 *       $4000-$4017 APU/精灵 DMA/输入口、$4020-$7FFF 卡槽、$8000-$FFFF 主板（卡带窗口与内置 ROM）。
 *       PPU 总线 $0000-$3EFF 由主板译码（图案区与名称表）。
 * ------------------------------------------------------------------------
 */

#include "bootstrap/machines/bit79/bit79.hpp"

#include <algorithm>
#include <string>
#include <variant>

#include "bootstrap/hardware/media-identity.hpp"
#include "bootstrap/hardware/peripheral-timing.hpp"
#include "contracts/hardware/hardware-error.hpp"
#include "contracts/hardware/state-stream.hpp"
#include "shared/errors/core-error.hpp"

namespace ember::bootstrap {

namespace hw = contracts::hardware;

namespace {

using debugging::checkRange;
using debugging::field;
using debugging::unknownSpace;

constexpr std::size_t CPU_SPACE_SIZE = 0x10000;
constexpr std::size_t PPU_SPACE_SIZE = 0x4000;
constexpr std::size_t OAM_SIZE = 256;
constexpr std::size_t PALETTE_SIZE = 32;
constexpr std::string_view STATE_MACHINE = "bit79";

/** $4016 位 0 是手柄 1，$4017 位 0 是手柄 2；其余位由键盘、磁带与打印机忙线驱动或不驱动。 */
constexpr std::array<hardware::InputPortWiring, 2> INPUT_WIRING{{
    {0x01, 0x00, 0x00},
    {0x01, 0x00, 0x00},
}};

/** 写 $4016 的位 1 送给磁带；读 $4016 的位 2、$4017 的位 1 是磁带送回的信号。 */
constexpr std::uint8_t TAPE_OUTPUT_BIT = 0x02;
constexpr std::uint8_t TAPE_INPUT_4016_BIT = 0x04;
constexpr std::uint8_t TAPE_INPUT_4017_BIT = 0x02;
/** 读 $4017 的位 2 是打印机忙线（空闲为 1）。 */
constexpr std::uint8_t PRINTER_BUSY_BIT = 0x04;

/** 调色板的存储下标，处理精灵调色板第一项的镜像。 */
std::size_t paletteSlot(std::uint32_t address) {
  std::size_t index = address & 0x1FU;
  if ((index & 0x13U) == 0x10U) index &= ~std::size_t{0x10U};
  return index;
}

}  /* namespace */

/* ---------------------------------------------------------------- 输入口 */

void Bit79Machine::KeyboardLine::write(std::uint16_t address, std::uint8_t value) {
  if (address == hardware::PORT_4016_ADDRESS) keyboard_.write(value);
}

hw::BusRead Bit79Machine::KeyboardLine::read(std::uint16_t address) {
  if (address != hardware::PORT_4016_ADDRESS) return hw::releaseBus();
  return hw::driveBus(keyboard_.read(), logic::hardware::KeyboardBit79::DATA_MASK);
}

void Bit79Machine::TapeLines::write(std::uint16_t address, std::uint8_t value) {
  if (address == hardware::PORT_4016_ADDRESS) tape_.drive((value & TAPE_OUTPUT_BIT) != 0);
}

hw::BusRead Bit79Machine::TapeLines::read(std::uint16_t address) {
  if (address == hardware::PORT_4016_ADDRESS) {
    return hw::driveBus(tape_.level() ? TAPE_INPUT_4016_BIT : std::uint8_t{0}, TAPE_INPUT_4016_BIT);
  }
  if (address == hardware::PORT_4017_ADDRESS) {
    return hw::driveBus(tape_.level() ? TAPE_INPUT_4017_BIT : std::uint8_t{0}, TAPE_INPUT_4017_BIT);
  }
  return hw::releaseBus();
}

hw::BusRead Bit79Machine::PrinterBusyLine::read(std::uint16_t address) {
  if (address != hardware::PORT_4017_ADDRESS) return hw::releaseBus();
  const bool idle = port_.attached() && !board_.printerBusy();
  return hw::driveBus(idle ? PRINTER_BUSY_BIT : std::uint8_t{0}, PRINTER_BUSY_BIT);
}

/* ---------------------------------------------------------------- 装配 */

Bit79Machine::Bit79Machine(std::vector<std::uint8_t> rom, std::shared_ptr<logic::hardware::TapeDeck> tapeDeck, hw::PrinterOutput* printerOutput)
    : cartridgeIrq_(irq_),
      ram_(RAM_SIZE),
      ramDevice_(ram_),
      apu_(cpuBus_, scheduler_, irq_, rdy_, hw::ClockDomain{CPU_TICKS_PER_CYCLE}, MASTER_CLOCK_HZ / static_cast<double>(CPU_TICKS_PER_CYCLE), true),
      ppu_(scheduler_, ppuBus_, nmi_, hw::ClockDomain{PPU_TICKS_PER_DOT}, 1,
           [this] {
             logic::hardware::Ppu2c02::Options options{SCANLINES_PER_FRAME, false, VBLANK_LINE};
             options.spritePaletteShifted = [this] { return slot_.shiftsSpritePalette(); };
             return options;
           }()),
      dma_(cpuBus_, scheduler_, rdy_, hw::ClockDomain{CPU_TICKS_PER_CYCLE}),
      padApuPort_(pad_, apu_),
      tapeDeck_(tapeDeck != nullptr ? std::move(tapeDeck) : std::make_shared<logic::hardware::TapeDeck>()),
      tapeLines_(*tapeDeck_),
      keyboardLine_(keyboard_),
      printer_(printerOutput != nullptr ? std::make_unique<logic::hardware::PrinterEscp>(scheduler_, *printerOutput, hardware::printerTimeoutTicks(MASTER_CLOCK_HZ)) : nullptr),
      parallel_(printer_ != nullptr ? static_cast<hw::ParallelPort&>(*printer_) : static_cast<hw::ParallelPort&>(nullParallel_)),
      inputPort_(padApuPort_, INPUT_WIRING),
      board_(std::move(rom), slot_, parallel_, scheduler_, CPU_TICKS_PER_CYCLE),
      printerBusyLine_(board_, parallel_),
      cpu_(cpuBus_, scheduler_, hw::ClockDomain{CPU_TICKS_PER_CYCLE}, irq_, nmi_, rdy_),
      debug_(cpuBus_, cpu_) {
  debug_.setVideoPosition([this] { return ppu_.positionAt(scheduler_.now()); });
  cpuBus_.mount(0x0000, 0x1FFF, ramDevice_);
  cpuBus_.mount(0x2000, 0x2FFF, ppu_);
  cpuBus_.mount(0x3000, 0x3FFF, board_.ioSide());
  cpuBus_.mount(0x4000, 0x4013, apu_);
  cpuBus_.mount(0x4014, 0x4014, dma_);
  cpuBus_.mount(0x4015, 0x4015, apu_);
  debug_.setAudioDebug(&apu_);
  inputPort_.setLayers({&keyboardLine_, &tapeLines_, &printerBusyLine_});
  cpuBus_.mount(0x4016, 0x4017, inputPort_);
  cpuBus_.mount(0x4020, 0x7FFF, slot_.cpuSide());
  cpuBus_.mount(0x8000, 0xFFFF, board_.cpuSide());
  ppuBus_.mount(0x0000, 0x3EFF, board_.videoSide());

  for (unsigned index = 0; index < joypads_.size(); ++index) pad_.port(index).plug(&joypads_[index]);
}

Bit79Machine::~Bit79Machine() {
  /* 磁带机在主机之外继续存在：只解除自己的调度器。 */
  try {
    tapeDeck_->unbind(scheduler_);
  } catch (...) {
    /* 析构时无法再报告，录音文件保留已写入的部分。 */
  }
}

/* ---------------------------------------------------------------- 电源与运行 */

void Bit79Machine::powerOn() {
  tapeDeck_->unbind(scheduler_);
  /* 时钟先归零，各部件再登记事件；CPU 最后复位。 */
  scheduler_.reset();
  tapeDeck_->bind(scheduler_, MASTER_CLOCK_HZ);
  tapeDeck_->setAudioRate(logic::hardware::Apu2a03::SAMPLE_RATE);
  ram_.fill(0);
  keyboard_.reset();
  keyboard_.releaseAll();
  for (auto& joypad : joypads_) {
    joypad.setButtons(0);
    joypad.setLatch(true);
    joypad.setLatch(false);
  }
  parallel_.reset();
  apu_.reset(true);
  dma_.reset(true);
  ppu_.reset(true);
  cartridgeIrq_.set(false);
  board_.reset(true);
  slot_.reset(true);
  poweredOn_ = true;
  debug_.clearStopState();
  cpu_.reset(true);
  debug_.discardPendingHit();
}

void Bit79Machine::powerOff() {
  poweredOn_ = false;
  tapeDeck_->unbind(scheduler_);
}

void Bit79Machine::softReset() {
  if (!poweredOn_) return;
  keyboard_.reset();
  apu_.reset(false);
  dma_.reset(false);
  ppu_.reset(false);
  board_.reset(false);
  slot_.reset(false);
  cpu_.reset(false);
  debug_.clearStopState();
}

void Bit79Machine::run(hw::MasterTime ticks) {
  if (!poweredOn_ || ticks <= 0) return;
  const hw::MasterTime cycles = (ticks + CPU_TICKS_PER_CYCLE - 1) / CPU_TICKS_PER_CYCLE;
  cpu_.run(static_cast<std::uint32_t>(cycles));
  ppu_.catchUp(scheduler_.now());
  apu_.catchUp(scheduler_.now());
}

void Bit79Machine::runFrame() {
  if (!poweredOn_) return;
  const std::uint64_t target = ppu_.frameCount() + 1;
  while (ppu_.frameCount() < target) {
    if (debug_.stopAtExecuteBreakpoint()) return;
    debug_.beforeInstruction();
    cpu_.run(1);
    ppu_.catchUp(scheduler_.now());
    if (debug_.hasPendingHit()) return;
  }
  apu_.catchUp(scheduler_.now());
}

double Bit79Machine::framesPerSecond() const {
  return MASTER_CLOCK_HZ / (static_cast<double>(PPU_TICKS_PER_DOT) * 341.0 * SCANLINES_PER_FRAME);
}

void Bit79Machine::takeAudio(std::vector<float>& samples) {
  if (poweredOn_) apu_.catchUp(scheduler_.now());
  apu_.takeAudio(samples);
  slot_.mixAudio(samples);
  tapeDeck_->mixAudio(samples);
}

/* ---------------------------------------------------------------- 端口与输入 */

void Bit79Machine::setButtons(unsigned port, std::uint8_t buttons) {
  if (port >= joypads_.size()) throw shared::CoreError(hw::ERROR_PORT_NOT_FOUND, "手柄口只有 2 个，编号为 0 与 1");
  joypads_[port].setButtons(ports_.padPlugged(port) ? buttons : 0);
}

void Bit79Machine::setPortDevice(std::string_view port, std::string_view device) {
  if (port != hw::PORT_PAD1 && port != hw::PORT_PAD2 && port != hw::PORT_PARALLEL) return;
  ports_.set(port, device);
  for (unsigned index = 0; index < joypads_.size(); ++index) {
    if (!ports_.padPlugged(index)) joypads_[index].setButtons(0);
  }
  if (printer_ != nullptr) printer_->setConnected(ports_.at(hw::PORT_PARALLEL) == hw::DEVICE_PRINTER);
}

void Bit79Machine::input(const hw::InputEvent& event) {
  /* 键盘矩阵一直跟着按键走；卡带模式下事件同时交给卡带的脚本。 */
  if (const auto* key = std::get_if<hw::KeyInput>(&event)) {
    keyboard_.setKey(key->code, key->down);
    if (board_.cartridgeMode()) slot_.input(event);
    return;
  }
  if (board_.cartridgeMode()) slot_.input(event);
}

void Bit79Machine::applyCartridgeHardware(const hw::CartridgeHardware& hardware) {
  if (hardware.region != hw::Region::Ntsc && hardware.region != hw::Region::Pal) {
    throw shared::CoreError(hw::ERROR_INVALID_ARGUMENT, "普泽 Bit 79 是 PAL 制式的主机，不能应用这个卡带声明的时序");
  }
  ppu_.setNmiSuppressRace(hardware.nmiSuppressRace);
  if (!hardware.ports.empty() || !hardware.bus.empty()) {
    throw shared::CoreError(hw::ERROR_DEVICE_UNKNOWN, "普泽 Bit 79 不支持卡带声明的设备");
  }
}

/* ---------------------------------------------------------------- 存档与读档 */

std::vector<std::uint8_t> Bit79Machine::saveState() const {
  if (!poweredOn_) throw shared::CoreError(hw::ERROR_STATE_UNSUPPORTED, "主机没有通电，不能存档");
  hw::StateWriter out;
  out.section(hw::stateTag("B79M"));
  out.text(std::string(STATE_MACHINE));
  out.i64(scheduler_.now());
  out.u64(scheduler_.nextEventId());
  saveTapeIdentity(out, *tapeDeck_);
  irq_.saveState(out);
  nmi_.saveState(out);
  rdy_.saveState(out);
  cpuBus_.saveState(out);
  ppuBus_.saveState(out);
  ram_.saveState(out);
  apu_.saveState(out);
  ppu_.saveState(out);
  dma_.saveState(out);
  for (const auto& joypad : joypads_) joypad.saveState(out);
  keyboard_.saveState(out);
  board_.saveState(out);
  slot_.saveState(out);
  cpu_.saveState(out);
  return out.take();
}

void Bit79Machine::loadState(std::span<const std::uint8_t> state) {
  hw::StateReader in(state);
  in.section(hw::stateTag("B79M"));
  if (in.text() != STATE_MACHINE) throw hw::StateReader::corrupt("存档不是普泽 Bit 79 的存档");
  const hw::MasterTime now = in.i64();
  const hw::EventId nextEventId = in.u64();
  /* 打印机进行中的页不存，恢复时钟前先复位并取消超时事件。 */
  parallel_.reset();
  tapeDeck_->unbind(scheduler_);
  const TapeIdentity tapeIdentity = loadTapeIdentity(in, *tapeDeck_);
  scheduler_.restoreClock(now, nextEventId);
  irq_.loadState(in);
  nmi_.loadState(in);
  rdy_.loadState(in);
  cpuBus_.loadState(in);
  ppuBus_.loadState(in);
  ram_.loadState(in);
  apu_.loadState(in);
  ppu_.loadState(in);
  dma_.loadState(in);
  for (auto& joypad : joypads_) joypad.loadState(in);
  keyboard_.loadState(in);
  board_.loadState(in);
  slot_.loadState(in);
  cpu_.loadState(in);
  in.finish();
  tapeDeck_->bind(scheduler_, MASTER_CLOCK_HZ);
  tapeDeck_->setAudioRate(logic::hardware::Apu2a03::SAMPLE_RATE);
  applyTapeIdentity(tapeIdentity, *tapeDeck_);
  poweredOn_ = true;
  debug_.clearStopState();
  debug_.discardPendingHit();
}

/* ---------------------------------------------------------------- 调试存储空间 */

std::vector<hw::MemorySpace> Bit79Machine::memorySpaces() const {
  return {
      {"cpu", "CPU 总线 $0000-$FFFF：读不产生副作用，写经真实总线", CPU_SPACE_SIZE, true},
      {"ppu", "PPU 总线 $0000-$3FFF：图案区、名称表与调色板；读不产生副作用", PPU_SPACE_SIZE, true},
      {"board.ram", "工作 RAM（8K，$0000-$1FFF）", RAM_SIZE, true},
      {"board.rom", "整机 ROM（20KB：16K 程序 ROM 加 4K 图案 ROM，只读）", Bit79Board::ROM_SIZE, false},
      {"board.nametable", "名称表显存（2K）", Bit79Board::NAMETABLE_SIZE, true},
      {"chip.oam", "PPU 的精灵属性存储（OAM）", OAM_SIZE, true},
      {"chip.palette", "PPU 的调色板（32 字节，未镜像的存储）", PALETTE_SIZE, true},
  };
}

void Bit79Machine::readMemory(std::string_view space, std::uint32_t address, std::span<std::uint8_t> out) {
  const auto copyFrom = [&](const auto& bytes) {
    checkRange(space, bytes.size(), address, out.size());
    std::copy_n(bytes.begin() + address, out.size(), out.begin());
  };
  if (space == "cpu") {
    checkRange(space, CPU_SPACE_SIZE, address, out.size());
    for (std::size_t index = 0; index < out.size(); ++index) out[index] = cpuBus_.peek(static_cast<std::uint16_t>(address + index));
  } else if (space == "ppu") {
    checkRange(space, PPU_SPACE_SIZE, address, out.size());
    for (std::size_t index = 0; index < out.size(); ++index) {
      const auto target = static_cast<std::uint16_t>(address + index);
      out[index] = target < 0x3F00U ? ppuBus_.peek(target) : ppu_.palette()[paletteSlot(target)];
    }
  } else if (space == "board.ram") {
    checkRange(space, RAM_SIZE, address, out.size());
    ram_.readBlock(address, out);
  } else if (space == "board.rom") {
    copyFrom(board_.rom());
  } else if (space == "board.nametable") {
    copyFrom(board_.nametable());
  } else if (space == "chip.oam") {
    checkRange(space, OAM_SIZE, address, out.size());
    std::copy_n(ppu_.oam().begin() + address, out.size(), out.begin());
  } else if (space == "chip.palette") {
    checkRange(space, PALETTE_SIZE, address, out.size());
    std::copy_n(ppu_.palette().begin() + address, out.size(), out.begin());
  } else {
    unknownSpace(space);
  }
}

void Bit79Machine::writeMemory(std::string_view space, std::uint32_t address, std::span<const std::uint8_t> bytes) {
  /* 调试写入不触发读写断点，也不进记录。 */
  const CpuDebugKit::Suspend suspend(debug_, true);
  const auto copyTo = [&](auto& target) {
    checkRange(space, target.size(), address, bytes.size());
    std::copy(bytes.begin(), bytes.end(), target.begin() + address);
  };
  if (space == "cpu") {
    checkRange(space, CPU_SPACE_SIZE, address, bytes.size());
    for (std::size_t index = 0; index < bytes.size(); ++index) cpuBus_.write(static_cast<std::uint16_t>(address + index), bytes[index]);
  } else if (space == "ppu") {
    checkRange(space, PPU_SPACE_SIZE, address, bytes.size());
    for (std::size_t index = 0; index < bytes.size(); ++index) {
      const auto target = static_cast<std::uint16_t>(address + index);
      if (target < 0x3F00U) ppuBus_.write(target, bytes[index]);
      else ppu_.pokePalette(paletteSlot(target), bytes[index]);
    }
  } else if (space == "board.ram") {
    checkRange(space, RAM_SIZE, address, bytes.size());
    for (std::size_t index = 0; index < bytes.size(); ++index) ram_.write(address + index, bytes[index]);
  } else if (space == "board.rom") {
    throw shared::CoreError(hw::ERROR_SPACE_READ_ONLY, "空间 board.rom 是只读的");
  } else if (space == "board.nametable") {
    copyTo(board_.nametable());
  } else if (space == "chip.oam") {
    checkRange(space, OAM_SIZE, address, bytes.size());
    for (std::size_t index = 0; index < bytes.size(); ++index) ppu_.pokeOam(address + index, bytes[index]);
  } else if (space == "chip.palette") {
    checkRange(space, PALETTE_SIZE, address, bytes.size());
    for (std::size_t index = 0; index < bytes.size(); ++index) ppu_.pokePalette(address + index, bytes[index]);
  } else {
    unknownSpace(space);
  }
}

hw::AddressTarget Bit79Machine::resolve(std::string_view space, std::uint32_t address) const {
  if (space == "cpu") {
    checkRange(space, CPU_SPACE_SIZE, address, 1);
    if (address < 0x2000U) return {"ram", "board.ram", address, "工作 RAM（8K）"};
    if (address < 0x3000U) return {"register", "chip.ppu", address & 7U, "PPU 寄存器，$2000-$2FFF 每 8 字节镜像一次"};
    if (address < 0x4000U) return {"register", "board.io", address & 0x0C00U, "$3000 打印数据、$3800 卡带切换、$3C00 打印控制"};
    if (address == 0x4014U) return {"register", "chip.dma", 0, "精灵 DMA"};
    if (address <= 0x4013U || address == 0x4015U) return {"register", "chip.apu", address - 0x4000U, "APU 寄存器"};
    if (address <= 0x4017U) return {"register", "chip.input", address - 0x4016U, "手柄口、键盘、磁带与打印机忙线；写 $4017 同时属于 APU 帧计数器"};
    if (address < 0x8000U) return {"cartridge", "", address, "由卡槽里的卡带响应"};
    if (address >= 0xC000U && !board_.cartridgeMode()) return {"rom", "board.rom", address - 0xC000U, "内置程序 ROM"};
    return {"cartridge", "", address, "由卡槽里的卡带响应"};
  }
  if (space == "ppu") {
    checkRange(space, PPU_SPACE_SIZE, address, 1);
    if (address >= 0x3F00U) return {"ram", "chip.palette", paletteSlot(address), "调色板（每 32 字节镜像一次）"};
    if (address < 0x2000U) {
      if (board_.cartridgeMode()) return {"cartridge", "", address, "图案表，由卡槽里的卡带响应"};
      return {"rom", "board.rom", Bit79Board::PROGRAM_ROM_SIZE + (address & (Bit79Board::PATTERN_ROM_SIZE - 1)), "内置图案 ROM（4K，镜像一次）"};
    }
    return {"ram", "board.nametable", 0, "名称表，主板的显存"};
  }
  unknownSpace(space);
}

/* ---------------------------------------------------------------- 调试状态与单步 */

std::vector<std::string> Bit79Machine::stateModules() const {
  return {"cpu", "ppu", "board"};
}

std::vector<hw::StateField> Bit79Machine::readState(std::string_view module) const {
  if (module == "cpu") return debug_.readCpuState();
  if (module == "ppu") {
    return {
        field("scanline", ppu_.scanline(), "当前扫描线（0 到 311，311 是预渲染行）"),
        field("dot", ppu_.dot(), "当前点（0 到 340）"),
        field("frame", static_cast<std::int64_t>(ppu_.frameCount()), "已完成的帧数"),
        field("vramAddress", ppu_.vramAddress(), "当前的显存地址 v（15 位）"),
        field("tempAddress", ppu_.tempAddress(), "临时显存地址 t（15 位）"),
        field("fineX", ppu_.fineX(), "精细 X 滚动（0 到 7）"),
        field("writeToggle", ppu_.writeToggle() ? 1 : 0, "写锁存 w"),
        field("vblank", ppu_.vblankFlag() ? 1 : 0, "vblank 标志"),
        field("spriteZeroHit", ppu_.spriteZeroHit() ? 1 : 0, "精灵 0 命中标志"),
        field("spriteOverflow", ppu_.spriteOverflow() ? 1 : 0, "精灵溢出标志"),
        field("control", ppu_.control(), "$2000 的值"),
        field("mask", ppu_.mask(), "$2001 的值"),
        field("status", ppu_.status(), "$2002 的当前取值"),
    };
  }
  if (module == "board") {
    return {
        field("latch", board_.latch(), "$3800 锁存器"),
        field("cartridgeMode", board_.cartridgeMode() ? 1 : 0, "$3800 位 1：$C000-$FFFF 与图案区属于卡带"),
        field("cartridgeInserted", slot_.occupied() ? 1 : 0, "卡槽里插着卡带"),
        field("printerBusy", board_.printerBusy() ? 1 : 0, "打印机忙（$4017 位 2 读 0）"),
    };
  }
  throw shared::CoreError(hw::ERROR_INVALID_STATE, "没有这个状态模块：" + std::string(module));
}

void Bit79Machine::writeState(std::string_view module, std::span<const hw::StateField> fields) {
  if (module == "ppu" || module == "board") throw shared::CoreError(hw::ERROR_INVALID_STATE, std::string(module) + " 的状态只读");
  if (module != "cpu") throw shared::CoreError(hw::ERROR_INVALID_STATE, "没有这个状态模块：" + std::string(module));
  debug_.writeCpuState(fields);
}

hw::StepResult Bit79Machine::step(hw::StepUnit unit, std::uint64_t count, bool stopAtBreakpoints) {
  if (!poweredOn_ || count == 0) return {};
  const hw::StepResult result = debug_.step(
      unit, count, stopAtBreakpoints,
      {[&] {
         cpu_.run(1);
         ppu_.catchUp(scheduler_.now());
       },
       [&] { return cpu_.registers().cycles; },
       [&] { return ppu_.frameCount(); },
       [&] { return ppu_.scanline(); }});
  apu_.catchUp(scheduler_.now());
  return result;
}

}  /* namespace ember::bootstrap */
