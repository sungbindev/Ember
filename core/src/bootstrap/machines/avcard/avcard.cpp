/*
 * ------------------------------------------------------------------------
 * 名称：avcard.cpp
 * 说明：声像卡整机的装配、电源、运行、存读档与调试接口。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-31
 * 备注：CPU 总线：$0000-$1FFF 内部 RAM（2K 镜像）、$2000-$3FFF PPU（每 8 字节镜像）、
 *       $4000-$4013 与 $4015 APU、$4014 精灵 DMA、$4016-$4017 手柄口与磁带、
 *       $4020-$FFFF 卡槽（内置声像卡）；$4018-$401F 无设备（开放总线）。
 *       PPU 总线：$0000-$1FFF 图案表（卡的 CHR RAM）、$2000-$3EFF 名称表（主板显存）。
 * ------------------------------------------------------------------------
 */

#include "bootstrap/machines/avcard/avcard.hpp"

#include <algorithm>
#include <string>
#include <utility>

#include "bootstrap/hardware/media-identity.hpp"
#include "contracts/hardware/hardware-error.hpp"
#include "contracts/hardware/state-stream.hpp"
#include "shared/errors/core-error.hpp"

namespace ember::bootstrap {

namespace hw = contracts::hardware;

namespace {

constexpr std::size_t CPU_SPACE_SIZE = 0x10000;
constexpr std::size_t PPU_SPACE_SIZE = 0x4000;
constexpr std::size_t NAMETABLE_SIZE = 2048;
constexpr std::size_t OAM_SIZE = 256;
constexpr std::size_t PALETTE_SIZE = 32;
constexpr std::string_view STATE_MACHINE = "avcard";

/** 调色板的存储下标：$3F10、$3F14、$3F18、$3F1C 镜像 $3F00、$3F04、$3F08、$3F0C。 */
std::size_t paletteSlot(std::uint32_t address) {
  std::size_t index = address & 0x1FU;
  if ((index & 0x13U) == 0x10U) index &= ~std::size_t{0x10U};
  return index;
}

using debugging::checkRange;
using debugging::field;
using debugging::unknownSpace;

}  // namespace

/* ---------------------------------------------------------------- 装配 */

AvcardMachine::AvcardMachine(AvcardVariant variant, std::vector<std::uint8_t> rom, std::shared_ptr<logic::hardware::TapeDeck> tapeDeck)
    : cartridgeIrq_(irq_),
      ram_(RAM_SIZE),
      ramDevice_(ram_),
      nametableRam_(slot_),
      apu_(cpuBus_, scheduler_, irq_, rdy_, hw::ClockDomain{CPU_TICKS_PER_CYCLE}, MASTER_CLOCK_HZ / static_cast<double>(CPU_TICKS_PER_CYCLE), false),
      ppu_(scheduler_, ppuBus_, nmi_, hw::ClockDomain{PPU_TICKS_PER_DOT}, PPU_PHASE_TICKS, logic::hardware::Ppu2c02::Options{SCANLINES_PER_FRAME, true, VBLANK_LINE}),
      dma_(cpuBus_, scheduler_, rdy_, hw::ClockDomain{CPU_TICKS_PER_CYCLE}),
      tapeDeck_(tapeDeck != nullptr ? std::move(tapeDeck) : std::make_shared<logic::hardware::TapeDeck>()),
      padApuPort_(pad_, apu_),
      tapePort_(*tapeDeck_, true),
      inputPort_(padApuPort_),
      cpu_(cpuBus_, scheduler_, hw::ClockDomain{CPU_TICKS_PER_CYCLE}, irq_, nmi_, rdy_),
      debug_(cpuBus_, cpu_),
      board_(variant, std::move(rom), *tapeDeck_, cartridgeIrq_) {
  debug_.setVideoPosition([this] { return ppu_.positionAt(scheduler_.now()); });
  cpuBus_.mount(0x0000, 0x1FFF, ramDevice_);
  cpuBus_.mount(0x2000, 0x3FFF, ppu_);
  cpuBus_.mount(0x4000, 0x4013, apu_);
  cpuBus_.mount(0x4014, 0x4014, dma_);
  cpuBus_.mount(0x4015, 0x4015, apu_);
  debug_.setAudioDebug(&apu_);
  inputPort_.setLayers({&tapePort_});
  cpuBus_.mount(0x4016, 0x4017, inputPort_);
  cpuBus_.mount(0x4020, 0xFFFF, slot_.cpuSide());
  ppuBus_.mount(0x0000, 0x1FFF, slot_.ppuSide());
  ppuBus_.mount(0x2000, 0x3EFF, nametableRam_);
  slot_.insert(board_);

  for (unsigned index = 0; index < joypads_.size(); ++index) pad_.port(index).plug(&joypads_[index]);
}

AvcardMachine::~AvcardMachine() {
  /* 磁带机在主机之外继续存在：只解除自己的调度器。 */
  try {
    tapeDeck_->unbind(scheduler_);
  } catch (...) {
    /* 析构时无法再报告，录音文件保留已写入的部分。 */
  }
}

/* ---------------------------------------------------------------- 电源与运行 */

void AvcardMachine::powerOn() {
  /* 磁带机先从旧时钟上解除（先停止，录音在这里写完）。 */
  tapeDeck_->unbind(scheduler_);
  /* 时钟先归零并丢弃旧事件，各设备复位时再登记自己的事件；CPU 最后复位，复位序列会推进时钟。 */
  scheduler_.reset();
  /* 磁带机在时钟归零之后再接上，它的时间基准才随时钟一起归零。 */
  tapeDeck_->bind(scheduler_, MASTER_CLOCK_HZ);
  tapeDeck_->setAudioRate(logic::hardware::Apu2a03::SAMPLE_RATE);
  ram_.fill(0);
  nametableRam_.fill(0);
  for (auto& joypad : joypads_) {
    joypad.setButtons(0);
    joypad.setLatch(true);
    joypad.setLatch(false);
  }
  apu_.reset(true);
  dma_.reset(true);
  ppu_.reset(true);
  cartridgeIrq_.set(false);
  slot_.reset(true);
  poweredOn_ = true;
  debug_.clearStopState();
  cpu_.reset(true);
  debug_.discardPendingHit();
}

void AvcardMachine::powerOff() {
  poweredOn_ = false;
  /* 断电时磁带机停止并断开，磁带留在里面。 */
  tapeDeck_->unbind(scheduler_);
}

void AvcardMachine::softReset() {
  if (!poweredOn_) return;
  apu_.reset(false);
  dma_.reset(false);
  ppu_.reset(false);
  slot_.reset(false);
  cpu_.reset(false);
  debug_.clearStopState();
}

void AvcardMachine::run(hw::MasterTime ticks) {
  if (!poweredOn_ || ticks <= 0) return;
  const hw::MasterTime cycles = (ticks + CPU_TICKS_PER_CYCLE - 1) / CPU_TICKS_PER_CYCLE;
  cpu_.run(static_cast<std::uint32_t>(cycles));
  ppu_.catchUp(scheduler_.now());
  apu_.catchUp(scheduler_.now());
}

void AvcardMachine::runFrame() {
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

void AvcardMachine::takeAudio(std::vector<float>& samples) {
  if (poweredOn_) apu_.catchUp(scheduler_.now());
  apu_.takeAudio(samples);
  slot_.mixAudio(samples);
  tapeDeck_->mixAudio(samples);
}

void AvcardMachine::setButtons(unsigned port, std::uint8_t buttons) {
  if (port >= joypads_.size()) throw shared::CoreError(hw::ERROR_PORT_NOT_FOUND, "手柄口只有 2 个，编号为 0 与 1");
  joypads_[port].setButtons(buttons);
}

std::optional<hw::MasterTime> AvcardMachine::nextVideoPoint(int scanline, int dot) {
  if (scanline < 0 || scanline >= SCANLINES_PER_FRAME || dot < 0 || dot >= logic::hardware::Ppu2c02::DOTS_PER_SCANLINE) return std::nullopt;
  const hw::VideoPosition position = ppu_.positionAt(scheduler_.now());
  const int total = SCANLINES_PER_FRAME * logic::hardware::Ppu2c02::DOTS_PER_SCANLINE;
  const int current = position.scanline * logic::hardware::Ppu2c02::DOTS_PER_SCANLINE + position.dot;
  const int target = scanline * logic::hardware::Ppu2c02::DOTS_PER_SCANLINE + dot;
  int delta = (target - current + total) % total;
  if (delta == 0) delta = total;
  return scheduler_.now() + static_cast<hw::MasterTime>(delta) * PPU_TICKS_PER_DOT;
}

/* ---------------------------------------------------------------- 存档与读档 */

/**
 * 存档的写入顺序与读档的读取顺序必须一致：先是卡的种类与时钟，再是信号线、总线、
 * 各片存储与芯片、卡槽（内置卡的状态在卡槽段里），最后是 CPU；顺序错位时读档立即报错。
 */
std::vector<std::uint8_t> AvcardMachine::saveState() const {
  if (!poweredOn_) throw shared::CoreError(hw::ERROR_STATE_UNSUPPORTED, "主机没有通电，不能存档");
  hw::StateWriter out;
  out.section(hw::stateTag("AVCM"));
  out.text(std::string(STATE_MACHINE));
  out.text(board_.variant() == AvcardVariant::Plq ? "plq" : "qls");
  out.i64(scheduler_.now());
  out.u64(scheduler_.nextEventId());
  saveTapeIdentity(out, *tapeDeck_);
  irq_.saveState(out);
  nmi_.saveState(out);
  rdy_.saveState(out);
  cpuBus_.saveState(out);
  ppuBus_.saveState(out);
  ram_.saveState(out);
  nametableRam_.saveState(out);
  apu_.saveState(out);
  ppu_.saveState(out);
  dma_.saveState(out);
  for (const logic::hardware::Joypad& joypad : joypads_) joypad.saveState(out);
  tapePort_.saveState(out);
  slot_.saveState(out);
  cpu_.saveState(out);
  return out.take();
}

void AvcardMachine::loadState(std::span<const std::uint8_t> state) {
  hw::StateReader in(state);
  in.section(hw::stateTag("AVCM"));
  if (in.text() != STATE_MACHINE) throw hw::StateReader::corrupt("存档不是声像卡的存档");
  if (in.text() != (board_.variant() == AvcardVariant::Plq ? "plq" : "qls")) throw hw::StateReader::corrupt("存档不是同一种声像卡的存档");
  const hw::MasterTime now = in.i64();
  const hw::EventId nextEventId = in.u64();
  /* 磁带机先从旧时钟上解除，时钟恢复后再按新时间接上（停止状态，磁带留在里面）。 */
  tapeDeck_->unbind(scheduler_);
  const TapeIdentity tape = loadTapeIdentity(in, *tapeDeck_);
  scheduler_.restoreClock(now, nextEventId);
  irq_.loadState(in);
  nmi_.loadState(in);
  rdy_.loadState(in);
  cpuBus_.loadState(in);
  ppuBus_.loadState(in);
  ram_.loadState(in);
  nametableRam_.loadState(in);
  apu_.loadState(in);
  ppu_.loadState(in);
  dma_.loadState(in);
  for (logic::hardware::Joypad& joypad : joypads_) joypad.loadState(in);
  tapePort_.loadState(in);
  slot_.loadState(in);
  cpu_.loadState(in);
  in.finish();
  tapeDeck_->bind(scheduler_, MASTER_CLOCK_HZ);
  tapeDeck_->setAudioRate(logic::hardware::Apu2a03::SAMPLE_RATE);
  applyTapeIdentity(tape, *tapeDeck_);
  poweredOn_ = true;
  debug_.clearStopState();
  debug_.discardPendingHit();
}

/* ---------------------------------------------------------------- 调试存储空间 */

std::vector<hw::MemorySpace> AvcardMachine::memorySpaces() const {
  return {
      {"cpu", "CPU 总线 $0000-$FFFF：读不产生副作用，写经真实总线", CPU_SPACE_SIZE, true},
      {"ppu", "PPU 总线 $0000-$3FFF：图案表与名称表经卡槽，$3F00 起是调色板；读不产生副作用", PPU_SPACE_SIZE, true},
      {"board.ram", "主板的内部 RAM（2K）", RAM_SIZE, true},
      {"board.nametable", "主板的名称表显存（2K）", NAMETABLE_SIZE, true},
      {"card.ram", board_.variant() == AvcardVariant::Plq ? "声像卡的工作 RAM（8K，$C000-$DFFF）" : "声像卡的工作 RAM（1K，$8000-$8FFF 镜像）", board_.ram().size(), true},
      {"card.chr", "声像卡的 CHR RAM（8K）", AvcardBoard::CHR_RAM_SIZE, true},
      {"card.rom", "声像卡的程序 ROM（只读）", board_.rom().size(), false},
      {"chip.oam", "PPU 的精灵属性存储（OAM）", OAM_SIZE, true},
      {"chip.palette", "PPU 的调色板（32 字节，未镜像的存储）", PALETTE_SIZE, true},
  };
}

void AvcardMachine::readMemory(std::string_view space, std::uint32_t address, std::span<std::uint8_t> out) {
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
  } else if (space == "board.nametable") {
    copyFrom(nametableRam_.bytes());
  } else if (space == "card.ram") {
    checkRange(space, board_.ram().size(), address, out.size());
    board_.ram().readBlock(address, out);
  } else if (space == "card.chr") {
    checkRange(space, AvcardBoard::CHR_RAM_SIZE, address, out.size());
    board_.chrRam().readBlock(address, out);
  } else if (space == "card.rom") {
    copyFrom(board_.rom());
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

void AvcardMachine::writeMemory(std::string_view space, std::uint32_t address, std::span<const std::uint8_t> bytes) {
  /* 调试写入不触发读写断点，也不进记录。 */
  const CpuDebugKit::Suspend suspend(debug_, true);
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
  } else if (space == "board.nametable") {
    checkRange(space, NAMETABLE_SIZE, address, bytes.size());
    for (std::size_t index = 0; index < bytes.size(); ++index) nametableRam_.poke(address + index, bytes[index]);
  } else if (space == "card.ram") {
    checkRange(space, board_.ram().size(), address, bytes.size());
    for (std::size_t index = 0; index < bytes.size(); ++index) board_.ram().write(address + index, bytes[index]);
  } else if (space == "card.chr") {
    checkRange(space, AvcardBoard::CHR_RAM_SIZE, address, bytes.size());
    for (std::size_t index = 0; index < bytes.size(); ++index) board_.chrRam().write(address + index, bytes[index]);
  } else if (space == "card.rom") {
    throw shared::CoreError(hw::ERROR_SPACE_READ_ONLY, "空间 card.rom 是只读的");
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

hw::AddressTarget AvcardMachine::resolve(std::string_view space, std::uint32_t address) const {
  if (space == "cpu") {
    checkRange(space, CPU_SPACE_SIZE, address, 1);
    if (address < 0x2000U) return {"ram", "board.ram", address & (RAM_SIZE - 1), "内部 RAM，$0000-$1FFF 每 2K 镜像一次"};
    if (address < 0x4000U) return {"register", "chip.ppu", address & 7U, "PPU 寄存器，$2000-$3FFF 每 8 字节镜像一次"};
    if (address == 0x4014U) return {"register", "chip.dma", 0, "精灵 DMA"};
    if (address <= 0x4013U || address == 0x4015U) return {"register", "chip.apu", address - 0x4000U, "APU 寄存器"};
    if (address <= 0x4017U) return {"register", "chip.pad", address - 0x4016U, "手柄口与磁带（写 $4017 同时属于 APU 的帧计数器）"};
    if (address < 0x4020U) return {"none", "", 0, "没有设备，读到总线上最近的值"};
    return {"cartridge", "", address, "由内置的声像卡响应"};
  }
  if (space == "ppu") {
    checkRange(space, PPU_SPACE_SIZE, address, 1);
    if (address < 0x2000U) return {"ram", "card.chr", address, "图案表，声像卡的 CHR RAM"};
    if (address < 0x3F00U) return {"ram", "board.nametable", ((address & 0x800U) != 0 ? 0x400U : 0U) | (address & 0x3FFU), "名称表，主板的显存（水平镜像）"};
    return {"ram", "chip.palette", paletteSlot(address), "调色板（每 32 字节镜像一次）"};
  }
  unknownSpace(space);
}

/* ---------------------------------------------------------------- 调试状态与单步 */

std::vector<std::string> AvcardMachine::stateModules() const { return {"cpu", "ppu", "card"}; }

std::vector<hw::StateField> AvcardMachine::readState(std::string_view module) const {
  if (module == "cpu") return debug_.readCpuState();
  if (module == "ppu") {
    return {field("scanline", ppu_.scanline(), "当前扫描线（0 到 261，261 是预渲染行）"),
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
            field("status", ppu_.status(), "$2002 的当前取值（位 7 垂直消隐、位 6 精灵 0 命中、位 5 精灵溢出）")};
  }
  if (module == "card") {
    if (board_.variant() == AvcardVariant::Plq) {
      return {field("pal", board_.pal(), "PAL 逻辑的输出锁存（$A000-$BFFF 读出）")};
    }
    return {field("tickCount", board_.tickCount(), "累计的计时（$9000-$9FFF 读出并撤销中断）"),
            field("sampleCount", static_cast<std::int64_t>(board_.sampleCount()), "距上一次下降沿的磁带时间（1/8 个 96 kHz 采样）"),
            field("irq", board_.irqActive() ? 1 : 0, "中断线拉低")};
  }
  throw shared::CoreError(hw::ERROR_INVALID_STATE, "没有这个状态模块：" + std::string(module));
}

void AvcardMachine::writeState(std::string_view module, std::span<const hw::StateField> fields) {
  if (module == "ppu" || module == "card") throw shared::CoreError(hw::ERROR_INVALID_STATE, std::string(module) + " 的状态只读");
  if (module != "cpu") throw shared::CoreError(hw::ERROR_INVALID_STATE, "没有这个状态模块：" + std::string(module));
  debug_.writeCpuState(fields);
}

hw::StepResult AvcardMachine::step(hw::StepUnit unit, std::uint64_t count, bool stopAtBreakpoints) {
  if (!poweredOn_ || count == 0) return {};
  const hw::StepResult result = debug_.step(unit, count, stopAtBreakpoints,
                                            {[&] {
                                               cpu_.run(1);
                                               ppu_.catchUp(scheduler_.now());
                                             },
                                             [&] { return cpu_.registers().cycles; }, [&] { return ppu_.frameCount(); }, [&] { return ppu_.scanline(); }});
  apu_.catchUp(scheduler_.now());
  return result;
}

}  // namespace ember::bootstrap