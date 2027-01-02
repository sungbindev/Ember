/*
 * ------------------------------------------------------------------------
 * 名称：bbk-yuyin2.cpp
 * 说明：步步高语音二号整机的装配、电源、运行、输入、存读档与调试接口。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-29
 * 备注：CPU 总线 $4020-$FFFF 与 PPU 总线 $0000-$3EFF 由主板译码。
 * ------------------------------------------------------------------------
 */

#include "bootstrap/machines/bbk-yuyin2/bbk-yuyin2.hpp"

#include <algorithm>
#include <string>
#include <variant>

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

constexpr std::size_t INTERNAL_RAM_SIZE = 2048;
constexpr std::size_t CPU_SPACE_SIZE = 0x10000;
constexpr std::size_t PPU_SPACE_SIZE = 0x4000;
constexpr std::size_t OAM_SIZE = 256;
constexpr std::size_t PALETTE_SIZE = 32;
constexpr std::uint8_t PAD_DATA_BIT = 0x01;
constexpr std::uint8_t KEYBOARD_IDLE_BITS = 0xE0;
constexpr std::uint8_t PRINTER_READY_BIT = 0x01;
constexpr std::string_view STATE_MACHINE = "bbkyuyin2";

/** $4016 位 0 是手柄 1；$4017 位 0 是手柄 2，位 5-7 恒为 1。 */
constexpr std::array<hardware::InputPortWiring, 2> INPUT_WIRING{{
    {PAD_DATA_BIT, 0x00, 0x00},
    {PAD_DATA_BIT, 0xFE, KEYBOARD_IDLE_BITS},
}};

/** 调色板的存储下标，处理精灵调色板第一项的镜像。 */
std::size_t paletteSlot(std::uint32_t address) {
  std::size_t index = address & 0x1FU;
  if ((index & 0x13U) == 0x10U) index &= ~std::size_t{0x10U};
  return index;
}

}  /* namespace */

/* ---------------------------------------------------------------- 输入口 */

hw::BusRead BbkYuyin2Machine::PrinterReadyLine::read(std::uint16_t address) {
  if (address != hardware::PORT_4016_ADDRESS) return hw::releaseBus();
  return port_.busyN() ? hw::driveBus(PRINTER_READY_BIT, PRINTER_READY_BIT)
                       : hw::releaseBus();
}

/* ---------------------------------------------------------------- 装配 */

BbkYuyin2Machine::BbkYuyin2Machine(std::vector<std::uint8_t> rom,
                                   hw::PrinterOutput* printerOutput,
                                   const hw::SlotCardConfig& cards)
    : cartridgeIrq_(irq_),
      ram_(INTERNAL_RAM_SIZE),
      ramDevice_(ram_),
      apu_(cpuBus_, scheduler_, irq_, rdy_, hw::ClockDomain{CPU_TICKS_PER_CYCLE},
           MASTER_CLOCK_HZ / static_cast<double>(CPU_TICKS_PER_CYCLE), false),
      ppu_(scheduler_, ppuBus_, nmi_, hw::ClockDomain{PPU_TICKS_PER_DOT}, 0,
           logic::hardware::Ppu2c02::Options{
               SCANLINES_PER_FRAME, false, VBLANK_LINE}),
      dma_(cpuBus_, scheduler_, rdy_, hw::ClockDomain{CPU_TICKS_PER_CYCLE}),
      padApuPort_(pad_, apu_),
      keyboardLines_(keyboard_),
      speech_(scheduler_, MASTER_CLOCK_HZ, logic::hardware::SpeechLpc::Variant::Bbg),
      printer_(printerOutput != nullptr
                   ? std::make_unique<logic::hardware::PrinterEscp>(
                         scheduler_, *printerOutput,
                         hardware::printerTimeoutTicks(MASTER_CLOCK_HZ))
                   : nullptr),
      parallel_(printer_ != nullptr ? static_cast<hw::ParallelPort&>(*printer_)
                                    : static_cast<hw::ParallelPort&>(nullParallel_)),
      printerReadyLine_(parallel_),
      inputPort_(padApuPort_, INPUT_WIRING),
      board_(std::move(rom), speech_.chip(), parallel_, cards),
      cpu_(cpuBus_, scheduler_, hw::ClockDomain{CPU_TICKS_PER_CYCLE}, irq_, nmi_, rdy_),
      debug_(cpuBus_, cpu_) {
  debug_.setVideoPosition([this] { return ppu_.positionAt(scheduler_.now()); });
  cpuBus_.mount(0x0000, 0x1FFF, ramDevice_);
  cpuBus_.mount(0x2000, 0x3FFF, ppu_);
  cpuBus_.mount(0x4000, 0x4013, apu_);
  cpuBus_.mount(0x4014, 0x4014, dma_);
  cpuBus_.mount(0x4015, 0x4015, apu_);
  debug_.setAudioDebug(&apu_);
  inputPort_.setLayers({&keyboardLines_, &printerReadyLine_});
  cpuBus_.mount(0x4016, 0x4017, inputPort_);
  cpuBus_.mount(0x4020, 0xFFFF, board_.cpuSide());
  ppuBus_.mount(0x0000, 0x3EFF, board_.videoSide());

  for (unsigned index = 0; index < joypads_.size(); ++index) {
    pad_.port(index).plug(&joypads_[index]);
  }
}

/* ---------------------------------------------------------------- 电源与运行 */

void BbkYuyin2Machine::powerOn() {
  /* 时钟先归零，各部件再登记事件；CPU 最后复位。 */
  scheduler_.reset();
  ram_.fill(0);
  keyboard_.reset();
  keyboard_.releaseAll();
  for (auto& joypad : joypads_) {
    joypad.setButtons(0);
    joypad.setLatch(true);
    joypad.setLatch(false);
  }
  speech_.reset(true);
  parallel_.reset();
  apu_.reset(true);
  dma_.reset(true);
  ppu_.reset(true);
  cartridgeIrq_.set(false);
  board_.reset(true);
  poweredOn_ = true;
  debug_.clearStopState();
  cpu_.reset(true);
  debug_.discardPendingHit();
}

void BbkYuyin2Machine::powerOff() { poweredOn_ = false; }

void BbkYuyin2Machine::softReset() {
  if (!poweredOn_) return;
  keyboard_.reset();
  speech_.reset(false);
  apu_.reset(false);
  dma_.reset(false);
  ppu_.reset(false);
  board_.reset(false);
  cpu_.reset(false);
  debug_.clearStopState();
}

void BbkYuyin2Machine::run(hw::MasterTime ticks) {
  if (!poweredOn_ || ticks <= 0) return;
  const hw::MasterTime cycles = (ticks + CPU_TICKS_PER_CYCLE - 1) / CPU_TICKS_PER_CYCLE;
  cpu_.run(static_cast<std::uint32_t>(cycles));
  ppu_.catchUp(scheduler_.now());
  apu_.catchUp(scheduler_.now());
}

void BbkYuyin2Machine::runFrame() {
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

double BbkYuyin2Machine::framesPerSecond() const {
  return MASTER_CLOCK_HZ /
         (static_cast<double>(PPU_TICKS_PER_DOT) * 341.0 * SCANLINES_PER_FRAME);
}

void BbkYuyin2Machine::takeAudio(std::vector<float>& samples) {
  if (poweredOn_) apu_.catchUp(scheduler_.now());
  apu_.takeAudio(samples);
  speech_.mixInto(samples);
}

/* ---------------------------------------------------------------- 端口与输入 */

void BbkYuyin2Machine::setButtons(unsigned port, std::uint8_t buttons) {
  if (port >= joypads_.size()) {
    throw shared::CoreError(hw::ERROR_PORT_NOT_FOUND,
                            "手柄口只有 2 个，编号为 0 与 1");
  }
  joypads_[port].setButtons(ports_.padPlugged(port) ? buttons : 0);
}

void BbkYuyin2Machine::setPortDevice(std::string_view port, std::string_view device) {
  if (port != hw::PORT_PAD1 && port != hw::PORT_PAD2 && port != hw::PORT_PARALLEL) {
    return;
  }
  ports_.set(port, device);
  for (unsigned index = 0; index < joypads_.size(); ++index) {
    if (!ports_.padPlugged(index)) joypads_[index].setButtons(0);
  }
  if (printer_ != nullptr) {
    printer_->setConnected(ports_.at(hw::PORT_PARALLEL) == hw::DEVICE_PRINTER);
  }
}

std::vector<hw::SlotCard> BbkYuyin2Machine::slotCards() const {
  std::vector<hw::SlotCard> cards;
  const BbkYuyin2Board::SlotRom& slot = board_.slotCard();
  if (slot.present) cards.push_back({1, std::string(hw::CARD_ROM), slot.file, {}});
  return cards;
}

void BbkYuyin2Machine::input(const hw::InputEvent& event) {
  /* 鼠标事件与键位表里没有的键丢弃。 */
  if (const auto* key = std::get_if<hw::KeyInput>(&event)) {
    keyboard_.setKey(key->code, key->down);
  }
}

/* ---------------------------------------------------------------- 存档与读档 */

std::vector<std::uint8_t> BbkYuyin2Machine::saveState() const {
  if (!poweredOn_) {
    throw shared::CoreError(hw::ERROR_STATE_UNSUPPORTED, "主机没有通电，不能存档");
  }
  hw::StateWriter out;
  out.section(hw::stateTag("BY2M"));
  out.text(std::string(STATE_MACHINE));
  out.i64(scheduler_.now());
  out.u64(scheduler_.nextEventId());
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
  speech_.saveState(out);
  board_.saveState(out);
  cpu_.saveState(out);
  return out.take();
}

void BbkYuyin2Machine::loadState(std::span<const std::uint8_t> state) {
  hw::StateReader in(state);
  in.section(hw::stateTag("BY2M"));
  if (in.text() != STATE_MACHINE) {
    throw hw::StateReader::corrupt("存档不是步步高语音二号的存档");
  }
  const hw::MasterTime now = in.i64();
  const hw::EventId nextEventId = in.u64();
  /* 打印机进行中的页不存，恢复时钟前先复位并取消超时事件。 */
  parallel_.reset();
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
  speech_.loadState(in);
  board_.loadState(in);
  cpu_.loadState(in);
  in.finish();
  poweredOn_ = true;
  debug_.clearStopState();
  debug_.discardPendingHit();
}

/* ---------------------------------------------------------------- 调试存储空间 */

std::vector<hw::MemorySpace> BbkYuyin2Machine::memorySpaces() const {
  std::vector<hw::MemorySpace> spaces = {
      {"cpu",
       "CPU 总线 $0000-$FFFF：读不产生副作用，写经真实总线",
       CPU_SPACE_SIZE, true},
      {"ppu",
       "PPU 总线 $0000-$3FFF：图案区、名称表与调色板；读不产生副作用",
       PPU_SPACE_SIZE, true},
      {"board.ram", "内部 RAM（2K，$0000-$1FFF 每 2K 镜像一次）",
       INTERNAL_RAM_SIZE, true},
      {"board.rom", "主 ROM（1MiB，只读，不含 iNES 文件头）",
       BbkYuyin2Board::MAIN_ROM_SIZE, false},
  };
  const BbkYuyin2Board::SlotRom& slot = board_.slotCard();
  if (slot.present) {
    spaces.push_back({"board.slot1", "槽 1 里的 ROM 卡（512KiB，只读）：" + slot.file,
                      BbkYuyin2Board::CARD_ROM_SIZE, false});
  }
  spaces.push_back({"board.workRam", "工作 RAM（8K，$6000-$7FFF）",
                    BbkYuyin2Board::WORK_RAM_SIZE, true});
  spaces.push_back({"board.characterRam", "字符 RAM（8K，图案区）",
                    BbkYuyin2Board::CHARACTER_RAM_SIZE, true});
  spaces.push_back({"board.nametable", "名称表显存（2K，按 $5027 位 1 镜像）",
                    BbkYuyin2Board::NAMETABLE_SIZE, true});
  spaces.push_back({"chip.oam", "PPU 的精灵属性存储（OAM）", OAM_SIZE, true});
  spaces.push_back({"chip.palette", "PPU 的调色板（32 字节，未镜像的存储）",
                    PALETTE_SIZE, true});
  return spaces;
}

void BbkYuyin2Machine::readMemory(std::string_view space, std::uint32_t address,
                                  std::span<std::uint8_t> out) {
  const auto copyFrom = [&](const auto& bytes) {
    checkRange(space, bytes.size(), address, out.size());
    std::copy_n(bytes.begin() + address, out.size(), out.begin());
  };
  if (space == "cpu") {
    checkRange(space, CPU_SPACE_SIZE, address, out.size());
    for (std::size_t index = 0; index < out.size(); ++index) {
      out[index] = cpuBus_.peek(static_cast<std::uint16_t>(address + index));
    }
  } else if (space == "ppu") {
    checkRange(space, PPU_SPACE_SIZE, address, out.size());
    for (std::size_t index = 0; index < out.size(); ++index) {
      const auto target = static_cast<std::uint16_t>(address + index);
      out[index] = target < 0x3F00U ? ppuBus_.peek(target)
                                    : ppu_.palette()[paletteSlot(target)];
    }
  } else if (space == "board.ram") {
    checkRange(space, INTERNAL_RAM_SIZE, address, out.size());
    ram_.readBlock(address, out);
  } else if (space == "board.rom") {
    copyFrom(board_.rom());
  } else if (space == "board.slot1" && board_.slotCard().present) {
    copyFrom(board_.slotCard().rom);
  } else if (space == "board.workRam") {
    copyFrom(board_.workRam());
  } else if (space == "board.characterRam") {
    copyFrom(board_.characterRam());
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

void BbkYuyin2Machine::writeMemory(std::string_view space, std::uint32_t address,
                                   std::span<const std::uint8_t> bytes) {
  /* 调试写入不触发读写断点，也不进记录。 */
  const CpuDebugKit::Suspend suspend(debug_, true);
  const auto copyTo = [&](auto& target) {
    checkRange(space, target.size(), address, bytes.size());
    std::copy(bytes.begin(), bytes.end(), target.begin() + address);
  };
  if (space == "cpu") {
    checkRange(space, CPU_SPACE_SIZE, address, bytes.size());
    for (std::size_t index = 0; index < bytes.size(); ++index) {
      cpuBus_.write(static_cast<std::uint16_t>(address + index), bytes[index]);
    }
  } else if (space == "ppu") {
    checkRange(space, PPU_SPACE_SIZE, address, bytes.size());
    for (std::size_t index = 0; index < bytes.size(); ++index) {
      const auto target = static_cast<std::uint16_t>(address + index);
      if (target < 0x3F00U) ppuBus_.write(target, bytes[index]);
      else ppu_.pokePalette(paletteSlot(target), bytes[index]);
    }
  } else if (space == "board.ram") {
    checkRange(space, INTERNAL_RAM_SIZE, address, bytes.size());
    for (std::size_t index = 0; index < bytes.size(); ++index) {
      ram_.write(address + index, bytes[index]);
    }
  } else if (space == "board.rom" ||
             (space == "board.slot1" && board_.slotCard().present)) {
    throw shared::CoreError(hw::ERROR_SPACE_READ_ONLY,
                            "空间 " + std::string(space) + " 是只读的");
  } else if (space == "board.workRam") {
    copyTo(board_.workRam());
  } else if (space == "board.characterRam") {
    copyTo(board_.characterRam());
  } else if (space == "board.nametable") {
    copyTo(board_.nametable());
  } else if (space == "chip.oam") {
    checkRange(space, OAM_SIZE, address, bytes.size());
    for (std::size_t index = 0; index < bytes.size(); ++index) {
      ppu_.pokeOam(address + index, bytes[index]);
    }
  } else if (space == "chip.palette") {
    checkRange(space, PALETTE_SIZE, address, bytes.size());
    for (std::size_t index = 0; index < bytes.size(); ++index) {
      ppu_.pokePalette(address + index, bytes[index]);
    }
  } else {
    unknownSpace(space);
  }
}

hw::AddressTarget BbkYuyin2Machine::resolve(std::string_view space,
                                             std::uint32_t address) const {
  if (space == "cpu") {
    checkRange(space, CPU_SPACE_SIZE, address, 1);
    if (address < 0x2000U) {
      return {"ram", "board.ram", address & (INTERNAL_RAM_SIZE - 1),
              "内部 RAM，$0000-$1FFF 每 2K 镜像一次"};
    }
    if (address < 0x4000U) {
      return {"register", "chip.ppu", address & 7U,
              "PPU 寄存器，$2000-$3FFF 每 8 字节镜像一次"};
    }
    if (address == 0x4014U) return {"register", "chip.dma", 0, "精灵 DMA"};
    if (address <= 0x4013U || address == 0x4015U) {
      return {"register", "chip.apu", address - 0x4000U, "APU 寄存器"};
    }
    if (address <= 0x4017U) {
      return {"register", "chip.input", address - 0x4016U,
              "手柄口、键盘与打印机就绪线；写 $4017 同时属于 APU 帧计数器"};
    }
    if (address < 0x4020U) return {"none", "", 0, "没有设备，读到总线上最近的值"};
    const BbkYuyin2Board::CpuLocation where =
        board_.locate(static_cast<std::uint16_t>(address));
    switch (where.kind) {
      case BbkYuyin2Board::CpuLocation::Kind::Register:
        return {"register", "board.registers", where.offset,
                "$480F 打印数据、$5000-$5003 页号、$5007 语音、$5027 控制"};
      case BbkYuyin2Board::CpuLocation::Kind::MainRom:
        return {"rom", "board.rom", where.offset, "主 ROM"};
      case BbkYuyin2Board::CpuLocation::Kind::CardRom:
        return {"rom", "board.slot1", where.offset, "槽 1 里的 ROM 卡"};
      case BbkYuyin2Board::CpuLocation::Kind::WorkRam:
        return {"ram", "board.workRam", where.offset, "工作 RAM"};
      case BbkYuyin2Board::CpuLocation::Kind::None:
      case BbkYuyin2Board::CpuLocation::Kind::OpenBus:
        break;
    }
    return {"none", "", 0, "没有设备，读到总线上最近的值"};
  }
  if (space == "ppu") {
    checkRange(space, PPU_SPACE_SIZE, address, 1);
    if (address >= 0x3F00U) {
      return {"ram", "chip.palette", paletteSlot(address),
              "调色板（每 32 字节镜像一次）"};
    }
    bool isPattern = false;
    const std::size_t offset =
        board_.locateVideo(static_cast<std::uint16_t>(address), isPattern);
    if (isPattern) return {"ram", "board.characterRam", offset, "图案区，字符 RAM"};
    return {"ram", "board.nametable", offset, "名称表，主板的显存"};
  }
  unknownSpace(space);
}

/* ---------------------------------------------------------------- 调试状态与单步 */

std::vector<std::string> BbkYuyin2Machine::stateModules() const {
  return {"cpu", "ppu", "board"};
}

std::vector<hw::StateField> BbkYuyin2Machine::readState(std::string_view module) const {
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
        field("page0", board_.page(0), "$5000：$8000-$9FFF 的页号"),
        field("page1", board_.page(1), "$5001：$A000-$BFFF 的页号"),
        field("page2", board_.page(2), "$5002：$C000-$DFFF 的页号"),
        field("page3", board_.page(3), "$5003：$E000-$FFFF 的页号"),
        field("control", board_.control(), "$5027 整机控制"),
        field("horizontalMirroring", board_.horizontalMirroring() ? 1 : 0,
              "$5027 位 1：名称表水平镜像"),
        field("cardPresent", board_.slotCard().present ? 1 : 0, "槽 1 插着 ROM 卡"),
    };
  }
  throw shared::CoreError(hw::ERROR_INVALID_STATE,
                          "没有这个状态模块：" + std::string(module));
}

void BbkYuyin2Machine::writeState(std::string_view module,
                                  std::span<const hw::StateField> fields) {
  if (module == "ppu" || module == "board") {
    throw shared::CoreError(hw::ERROR_INVALID_STATE,
                            std::string(module) + " 的状态只读");
  }
  if (module != "cpu") {
    throw shared::CoreError(hw::ERROR_INVALID_STATE,
                            "没有这个状态模块：" + std::string(module));
  }
  debug_.writeCpuState(fields);
}

hw::StepResult BbkYuyin2Machine::step(hw::StepUnit unit, std::uint64_t count,
                                      bool stopAtBreakpoints) {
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
