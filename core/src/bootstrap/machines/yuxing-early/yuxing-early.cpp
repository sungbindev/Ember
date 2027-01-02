/*
 * ------------------------------------------------------------------------
 * 名称：yuxing-early.cpp
 * 说明：裕兴早期学习机的装配、电源、运行、输入、存档与调试接口。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-27
 * 备注：CPU 总线：$0000-$1FFF 内部 RAM（2K 镜像）、$2000-$3FFF PPU、$4000-$4013 与 $4015 APU、
 *       $4014 精灵 DMA、$4016-$4017 手柄、XT 键盘、磁带与打印机（写 $4017 转给 APU 的帧计数器）、
 *       $4020-$FFFF 主板；$4018-$401F 无设备（开放总线）；
 *       PPU 总线：$0000-$3EFF 由主板译码（字符 RAM 与名称表显存），调色板在 PPU 内。
 * ------------------------------------------------------------------------
 */

#include "bootstrap/machines/yuxing-early/yuxing-early.hpp"

#include <algorithm>
#include <functional>
#include <string>
#include <variant>

#include "bootstrap/hardware/media-identity.hpp"
#include "bootstrap/hardware/peripheral-timing.hpp"
#include "contracts/hardware/hardware-error.hpp"
#include "contracts/hardware/state-stream.hpp"
#include "shared/errors/core-error.hpp"
#include "shared/hash/crc32.hpp"

namespace ember::bootstrap {

namespace hw = contracts::hardware;

namespace {

using debugging::checkRange;
using debugging::field;
using debugging::unknownSpace;

constexpr std::size_t INTERNAL_RAM_SIZE = 2048;
/** 扩展芯片 ROM 的字节数上限（与其他机型的 ROM 卡一致）。 */
constexpr std::size_t CHIP_MAX_SIZE = 4 * 1024 * 1024;
constexpr std::size_t CPU_SPACE_SIZE = 0x10000;
constexpr std::size_t PPU_SPACE_SIZE = 0x4000;
constexpr std::size_t OAM_SIZE = 256;
constexpr std::size_t PALETTE_SIZE = 32;

/** 调色板的存储下标：$3F10、$3F14、$3F18、$3F1C 镜像 $3F00、$3F04、$3F08、$3F0C。 */
std::size_t paletteSlot(std::uint32_t address) {
  std::size_t index = address & 0x1FU;
  if ((index & 0x13U) == 0x10U) index &= ~std::size_t{0x10U};
  return index;
}

/** 存档里主机型号的名字。 */
constexpr std::string_view EARLY_YUXING_STATE_MACHINE = "yuxing-early";

}  /* namespace */

/* ---------------------------------------------------------------- XT 键盘的信号线 */

void YuxingEarlyMachine::KeyboardLines::write(std::uint16_t address, std::uint8_t value) {
  if (address != hardware::PORT_4016_ADDRESS) return;
  syncIfDue();
  keyboard_.write(value);
}

hw::BusRead YuxingEarlyMachine::KeyboardLines::read(std::uint16_t address) {
  syncIfDue();
  std::uint8_t value = 0;
  if (address == hardware::PORT_4016_ADDRESS) value = keyboard_.read4016();
  else if (address == hardware::PORT_4017_ADDRESS) value = keyboard_.read4017();
  return value != 0 ? hw::driveBus(value, value) : hw::releaseBus();
}

void YuxingEarlyMachine::KeyboardLines::syncIfDue() {
  /* 采样锚定视频帧：每个帧序号只采样一次，采样相位固定在上电时刻，不随访问时刻漂移。 */
  const std::int64_t frame = static_cast<std::int64_t>(scheduler_.now() / framePeriod_);
  if (frame == lastFrame_) return;
  keyboard_.sync();
  lastFrame_ = frame;
}

void YuxingEarlyMachine::KeyboardLines::saveState(hw::StateWriter& out) const {
  out.section(hw::stateTag("EKXL"));
  out.i64(lastFrame_);
}

void YuxingEarlyMachine::KeyboardLines::loadState(hw::StateReader& in) {
  in.section(hw::stateTag("EKXL"));
  lastFrame_ = in.i64();
}

/* ---------------------------------------------------------------- 装配 */

namespace {

/** 从扩展槽配置里取槽 1 的 ROM 卡（扩展芯片）；没有时为空。 */
const hw::SlotCard* chipCardOf(const hw::SlotCardConfig& cards) {
  for (const hw::SlotCard& card : cards.cards) {
    if (card.slot == 1 && card.card == hw::CARD_ROM && !card.rom.empty()) return &card;
  }
  return nullptr;
}

}  /* namespace */

YuxingEarlyMachine::YuxingEarlyMachine(std::vector<std::uint8_t> rom, YuxingEarlyBoard::Variant variant, unsigned basicVersion,
                                       std::shared_ptr<logic::hardware::TapeDeck> tapeDeck, hw::PrinterOutput* printerOutput,
                                       const hw::SlotCardConfig& cards, hw::FloppyActivity* floppyActivity,
                                       std::shared_ptr<logic::hardware::StandardFloppyDrive> floppyDrive)
    : variant_(variant),
      cpuTicks_(cpuTicksFor(variant)),
      basicVersion_(variant == YuxingEarlyBoard::Variant::BS2 ? (basicVersion & 1U) : 0U),
      cartridgeIrq_(irq_),
      ram_(INTERNAL_RAM_SIZE),
      ramDevice_(ram_),
      apu_(cpuBus_, scheduler_, irq_, rdy_, hw::ClockDomain{cpuTicks_}, MASTER_CLOCK_HZ / static_cast<double>(cpuTicks_), false),
      ppu_(scheduler_, ppuBus_, nmi_, hw::ClockDomain{PPU_TICKS_PER_DOT}, PPU_PHASE_TICKS, [this] {
        logic::hardware::Ppu2c02::Options options{scanlinesFor(variant_), false, vblankLineFor(variant_)};
        /* BIOS 用 7 周期循环轮询 $2002 等 vblank，定长帧下压制竞争会让它一直等不到，须关掉。 */
        options.nmiSuppressRace = false;
        /* 位图文本模式下精灵取色整体后移 2 项（同后期裕兴）。 */
        options.spritePaletteShifted = [this] { return board_.spritePaletteShifted(); };
        return options;
      }()),
      dma_(cpuBus_, scheduler_, rdy_, hw::ClockDomain{cpuTicks_}),
      tapeDeck_(tapeDeck != nullptr ? std::move(tapeDeck) : std::make_shared<logic::hardware::TapeDeck>()),
      floppy_(variant == YuxingEarlyBoard::Variant::V586 ? (floppyDrive != nullptr ? std::move(floppyDrive) : std::make_shared<logic::hardware::StandardFloppyDrive>()) : nullptr),
      fdc_(floppy_ != nullptr ? std::make_unique<hardware::FdcUnit>(scheduler_, ignoredInterrupts_, MASTER_CLOCK_HZ, *floppy_) : nullptr),
      printer_(printerOutput != nullptr ? std::make_unique<logic::hardware::PrinterEscp>(scheduler_, *printerOutput, hardware::printerTimeoutTicks(MASTER_CLOCK_HZ)) : nullptr),
      printerPort_(printer_.get()),
      tapePort_(*tapeDeck_, false),
      padApuPort_(pad_, apu_),
      keyboardLines_(keyboard_, scheduler_, MASTER_CLOCK_HZ, framesPerSecond()),
      inputPort_(padApuPort_),
      board_(std::move(rom), variant_, basicVersion_, fdc_ != nullptr ? &fdc_->controller() : nullptr),
      cpu_(cpuBus_, scheduler_, hw::ClockDomain{cpuTicks_}, irq_, nmi_, rdy_),
      debug_(cpuBus_, cpu_) {
  /* BS2in1 真机没有扩展芯片插座，忽略芯片卡；486/586 的槽 1 ROM 卡插进插座。 */
  if (variant != YuxingEarlyBoard::Variant::BS2) {
    if (const hw::SlotCard* card = chipCardOf(cards); card != nullptr) {
      if (card->rom.size() > CHIP_MAX_SIZE) throw shared::CoreError(hw::ERROR_INVALID_ARGUMENT, "槽 1 的芯片 ROM 不合格：" + card->file);
      chip_ = card->rom;
      chipFile_ = card->file;
    }
  }
  cardSource_ = cards.source;
  debug_.setVideoPosition([this] { return ppu_.positionAt(scheduler_.now()); });
  cpuBus_.mount(0x0000, 0x1FFF, ramDevice_);
  cpuBus_.mount(0x2000, 0x3FFF, ppu_);
  cpuBus_.mount(0x4000, 0x4013, apu_);
  cpuBus_.mount(0x4014, 0x4014, dma_);
  cpuBus_.mount(0x4015, 0x4015, apu_);
  debug_.setAudioDebug(&apu_);
  /* 键盘、磁带与打印机就绪都接在 $4016/$4017 的扩展线上，按线或合并：
     486/586 用 XT 键盘（串行握手），BS2 用半边矩阵键盘（keyboard-matrix，Bs2 键位表，$4016 选行、$4017 读列）。 */
  if (variant_ == YuxingEarlyBoard::Variant::BS2) {
    bs2Keyboard_.setLayout(logic::hardware::KeyboardMatrix::Layout::Reduced);
    inputPort_.setLayers({&bs2KeyboardLines_, &tapePort_, &printerPort_});
  } else {
    inputPort_.setLayers({&keyboardLines_, &tapePort_, &printerPort_});
  }
  cpuBus_.mount(0x4016, 0x4017, inputPort_);
  cpuBus_.mount(0x4020, 0xFFFF, board_.cpuSide());
  ppuBus_.mount(0x0000, 0x3EFF, board_.videoSide());
  for (unsigned index = 0; index < joypads_.size(); ++index) pad_.port(index).plug(&joypads_[index]);
  board_.setChip(chip_);
  if (floppy_ != nullptr) {
    floppy_->attach(this, floppyActivity == nullptr ? std::function<void(bool)>() : [floppyActivity](bool on) { floppyActivity->motorChanged(0, on); });
  }
}

YuxingEarlyMachine::~YuxingEarlyMachine() {
  /* 软驱在主机之外继续存在：只解除自己的接入，盘片留在里面。 */
  if (floppy_ != nullptr) floppy_->detach(this);
  try {
    tapeDeck_->unbind(scheduler_);
  } catch (...) {
    /* 析构时无法再报告，录音文件保留已写入的部分。 */
  }
}

void YuxingEarlyMachine::powerOn() {
  tapeDeck_->unbind(scheduler_);
  scheduler_.reset();
  tapeDeck_->bind(scheduler_, MASTER_CLOCK_HZ);
  tapeDeck_->setAudioRate(logic::hardware::Apu2a03::SAMPLE_RATE);
  ram_.fill(0);
  keyboard_.reset();
  keyboard_.releaseAll();
  keyboardLines_.reset();
  bs2Keyboard_.reset();
  bs2Keyboard_.releaseAll();
  if (fdc_ != nullptr) fdc_->reset(true);
  apu_.reset(true);
  dma_.reset(true);
  ppu_.reset(true);
  cartridgeIrq_.set(false);
  board_.reset(true);
  printerPort_.reset();
  if (printer_ != nullptr) printer_->reset();
  poweredOn_ = true;
  debug_.clearStopState();
  cpu_.reset(true);
  debug_.discardPendingHit();
}

void YuxingEarlyMachine::powerOff() {
  poweredOn_ = false;
  tapeDeck_->unbind(scheduler_);
}

void YuxingEarlyMachine::softReset() {
  if (!poweredOn_) return;
  keyboard_.reset();
  keyboardLines_.reset();
  bs2Keyboard_.reset();
  if (fdc_ != nullptr) fdc_->reset(false);
  apu_.reset(false);
  dma_.reset(false);
  ppu_.reset(false);
  board_.reset(false);
  printerPort_.reset();
  if (printer_ != nullptr) printer_->reset();
  cpu_.reset(false);
  debug_.clearStopState();
}

void YuxingEarlyMachine::run(hw::MasterTime ticks) {
  if (!poweredOn_ || ticks <= 0) return;
  const hw::MasterTime cycles = (ticks + cpuTicks_ - 1) / cpuTicks_;
  cpu_.run(static_cast<std::uint32_t>(cycles));
  ppu_.catchUp(scheduler_.now());
  apu_.catchUp(scheduler_.now());
}

void YuxingEarlyMachine::runFrame() {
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

void YuxingEarlyMachine::takeAudio(std::vector<float>& samples) {
  if (poweredOn_) apu_.catchUp(scheduler_.now());
  apu_.takeAudio(samples);
  tapeDeck_->mixAudio(samples);
}

void YuxingEarlyMachine::setButtons(unsigned port, std::uint8_t buttons) {
  if (port >= joypads_.size()) throw shared::CoreError(hw::ERROR_PORT_NOT_FOUND, "手柄口只有 2 个，编号为 0 与 1");
  joypads_[port].setButtons(ports_.padPlugged(port) ? buttons : 0);
}

void YuxingEarlyMachine::setPortDevice(std::string_view port, std::string_view device) {
  if (port != hw::PORT_PAD1 && port != hw::PORT_PAD2 && port != hw::PORT_PARALLEL) return;
  ports_.set(port, device);
  for (unsigned index = 0; index < joypads_.size(); ++index) {
    if (!ports_.padPlugged(index)) joypads_[index].setButtons(0);
  }
  if (printer_ != nullptr) printer_->setConnected(ports_.at(hw::PORT_PARALLEL) == hw::DEVICE_PRINTER);
}

void YuxingEarlyMachine::input(const hw::InputEvent& event) {
  if (const auto* key = std::get_if<hw::KeyInput>(&event)) {
    if (variant_ == YuxingEarlyBoard::Variant::BS2) bs2Keyboard_.setKey(key->code, key->down);
    else keyboard_.setKey(key->code, key->down);
  }
}

std::vector<hw::SlotCard> YuxingEarlyMachine::slotCards() const {
  if (!chip_.has_value()) return {};
  hw::SlotCard card;
  card.slot = 1;
  card.card = std::string(hw::CARD_ROM);
  card.file = chipFile_;
  card.rom = *chip_;
  return {card};
}

/** 读档把芯片放回插座：同一张（文件名与 CRC 都同）沿用现在的，换了的从卡目录读回。 */
void YuxingEarlyMachine::restoreChip(bool present, const std::string& file, std::uint32_t crc) {
  if (!present) {
    chip_.reset();
    chipFile_.clear();
    board_.setChip(chip_);
    return;
  }
  if (chip_.has_value() && chipFile_ == file && shared::crc32(*chip_) == crc) return;
  const std::string where = "槽 1 的芯片 ROM " + file;
  if (cardSource_ == nullptr) throw hw::StateReader::corrupt(where + " 与当前不同，且没有卡目录可读");
  const std::optional<std::vector<std::uint8_t>> loaded = cardSource_->load(file);
  if (!loaded.has_value()) throw hw::StateReader::corrupt(where + " 不在卡目录里");
  if (loaded->empty() || loaded->size() > CHIP_MAX_SIZE || shared::crc32(*loaded) != crc) throw hw::StateReader::corrupt(where + " 的内容与存档时不同");
  chip_ = *loaded;
  chipFile_ = file;
  board_.setChip(chip_);
}

void YuxingEarlyMachine::setBasicVersion(unsigned version) {
  if (!hasBasicVersionSwitch()) return;
  basicVersion_ = version & 1U;
  board_.setBasicVersion(basicVersion_);
}

/* ---------------------------------------------------------------- 存档与读档 */

std::vector<std::uint8_t> YuxingEarlyMachine::saveState() const {
  if (!poweredOn_) throw shared::CoreError(hw::ERROR_STATE_UNSUPPORTED, "主机没有通电，不能存档");
  hw::StateWriter out;
  out.section(hw::stateTag("YXEM"));
  out.text(std::string(EARLY_YUXING_STATE_MACHINE));
  out.u8(static_cast<std::uint8_t>(variant_));
  out.u8(static_cast<std::uint8_t>(basicVersion_));
  out.boolean(chip_.has_value());
  out.text(chipFile_);
  out.u32(chip_.has_value() ? shared::crc32(*chip_) : 0U);
  if (floppy_ != nullptr) saveFloppyIdentity(out, *floppy_);
  out.i64(scheduler_.now());
  out.u64(scheduler_.nextEventId());
  saveTapeIdentity(out, *tapeDeck_);
  if (floppy_ != nullptr) saveFloppyMechanics(out, *floppy_);
  irq_.saveState(out);
  nmi_.saveState(out);
  rdy_.saveState(out);
  cpuBus_.saveState(out);
  ppuBus_.saveState(out);
  ram_.saveState(out);
  apu_.saveState(out);
  ppu_.saveState(out);
  dma_.saveState(out);
  for (const logic::hardware::Joypad& joypad : joypads_) joypad.saveState(out);
  if (variant_ == YuxingEarlyBoard::Variant::BS2) {
    bs2Keyboard_.saveState(out);
  } else {
    keyboard_.saveState(out);
    keyboardLines_.saveState(out);
  }
  tapePort_.saveState(out);
  if (fdc_ != nullptr) fdc_->controller().saveState(out);
  board_.saveState(out);
  cpu_.saveState(out);
  return out.take();
}

void YuxingEarlyMachine::loadState(std::span<const std::uint8_t> state) {
  hw::StateReader in(state);
  in.section(hw::stateTag("YXEM"));
  if (in.text() != EARLY_YUXING_STATE_MACHINE) throw hw::StateReader::corrupt("存档不是裕兴早期学习机的存档");
  const auto variant = static_cast<YuxingEarlyBoard::Variant>(in.u8());
  if (variant != variant_) throw hw::StateReader::corrupt("存档的机型与现在不同");
  basicVersion_ = in.u8();
  board_.setBasicVersion(basicVersion_);
  const bool chipPresent = in.boolean();
  const std::string chipFile = in.text();
  const std::uint32_t chipCrc = in.u32();
  /* 盘片身份的检查在改动任何状态之前。 */
  if (floppy_ != nullptr) checkFloppyIdentity(in, *floppy_, "软驱");
  restoreChip(chipPresent, chipFile, chipCrc);
  const hw::MasterTime now = in.i64();
  const hw::EventId nextEventId = in.u64();
  if (printer_ != nullptr) printer_->reset();
  tapeDeck_->unbind(scheduler_);
  const TapeIdentity tape = loadTapeIdentity(in, *tapeDeck_);
  scheduler_.restoreClock(now, nextEventId);
  if (floppy_ != nullptr) loadFloppyMechanics(in, *floppy_);
  irq_.loadState(in);
  nmi_.loadState(in);
  rdy_.loadState(in);
  cpuBus_.loadState(in);
  ppuBus_.loadState(in);
  ram_.loadState(in);
  apu_.loadState(in);
  ppu_.loadState(in);
  dma_.loadState(in);
  for (logic::hardware::Joypad& joypad : joypads_) joypad.loadState(in);
  if (variant_ == YuxingEarlyBoard::Variant::BS2) {
    bs2Keyboard_.loadState(in);
  } else {
    keyboard_.loadState(in);
    keyboardLines_.loadState(in);
  }
  tapePort_.loadState(in);
  if (fdc_ != nullptr) fdc_->controller().loadState(in);
  board_.loadState(in);
  cpu_.loadState(in);
  in.finish();
  tapeDeck_->bind(scheduler_, MASTER_CLOCK_HZ);
  tapeDeck_->setAudioRate(logic::hardware::Apu2a03::SAMPLE_RATE);
  applyTapeIdentity(tape, *tapeDeck_);
  poweredOn_ = true;
  debug_.clearStopState();
  debug_.discardPendingHit();
}

/* ---------------------------------------------------------------- 调试接口 */

std::vector<hw::MemorySpace> YuxingEarlyMachine::memorySpaces() const {
  return {
      {"cpu", "CPU 总线 $0000-$FFFF：读不产生副作用，寄存器类地址读出 0；写经真实的总线，与 CPU 写一样有副作用", CPU_SPACE_SIZE, true},
      {"ppu", "PPU 总线 $0000-$3FFF：图案区是字符 RAM，$2000 起是名称表显存，$3F00 起是调色板；读不产生副作用", PPU_SPACE_SIZE, true},
      {"board.ram", "内部 RAM（2K，$0000-$1FFF 每 2K 镜像一次）", INTERNAL_RAM_SIZE, true},
      {"board.rom", "ROM（只读，不含文件头）", board_.rom().size(), false},
      {"board.workRam", "工作 RAM（V586 16K 两页镜像，其余 32K 四页；$6000 窗口按页接到这里）", board_.workRam().size(), true},
      {"board.characterRam", "字符 RAM（8K，接到图案区）", YuxingEarlyBoard::CHARACTER_RAM_SIZE, true},
      {"board.nametable", "名称表显存（2K）", YuxingEarlyBoard::NAMETABLE_SIZE, true},
      {"chip.oam", "PPU 的精灵属性存储（OAM）", OAM_SIZE, true},
      {"chip.palette", "PPU 的调色板（32 字节，$3F10、$3F14、$3F18、$3F1C 是 $3F00、$3F04、$3F08、$3F0C 的镜像，这里是未镜像的存储）", PALETTE_SIZE, true},
  };
}

void YuxingEarlyMachine::readMemory(std::string_view space, std::uint32_t address, std::span<std::uint8_t> out) {
  const auto copyFrom = [&](const std::vector<std::uint8_t>& bytes) {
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
    checkRange(space, INTERNAL_RAM_SIZE, address, out.size());
    ram_.readBlock(address, out);
  } else if (space == "board.rom") {
    copyFrom(board_.rom());
  } else if (space == "board.workRam") {
    copyFrom(board_.workRam());
  } else if (space == "board.characterRam") {
    copyFrom(board_.characterRam());
  } else if (space == "board.nametable") {
    checkRange(space, YuxingEarlyBoard::NAMETABLE_SIZE, address, out.size());
    std::copy_n(board_.nametable().begin() + address, out.size(), out.begin());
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

void YuxingEarlyMachine::writeMemory(std::string_view space, std::uint32_t address, std::span<const std::uint8_t> bytes) {
  const CpuDebugKit::Suspend suspend(debug_, true);
  const auto copyTo = [&](std::vector<std::uint8_t>& target) {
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
    checkRange(space, INTERNAL_RAM_SIZE, address, bytes.size());
    for (std::size_t index = 0; index < bytes.size(); ++index) ram_.write(address + index, bytes[index]);
  } else if (space == "board.rom") {
    throw shared::CoreError(hw::ERROR_SPACE_READ_ONLY, "空间 board.rom 是只读的");
  } else if (space == "board.workRam") {
    copyTo(board_.workRam());
  } else if (space == "board.characterRam") {
    copyTo(board_.characterRam());
  } else if (space == "board.nametable") {
    checkRange(space, YuxingEarlyBoard::NAMETABLE_SIZE, address, bytes.size());
    std::copy(bytes.begin(), bytes.end(), board_.nametable().begin() + address);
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

hw::AddressTarget YuxingEarlyMachine::resolve(std::string_view space, std::uint32_t address) const {
  if (space == "cpu") {
    checkRange(space, CPU_SPACE_SIZE, address, 1);
    if (address < 0x2000U) return {"ram", "board.ram", address & (INTERNAL_RAM_SIZE - 1), "内部 RAM，$0000-$1FFF 每 2K 镜像一次"};
    if (address < 0x4000U) return {"register", "chip.ppu", address & 7U, "PPU 寄存器，$2000-$3FFF 每 8 字节镜像一次"};
    if (address == 0x4014U) return {"register", "chip.dma", 0, "精灵 DMA"};
    if (address <= 0x4013U || address == 0x4015U) return {"register", "chip.apu", address - 0x4000U, "APU 寄存器"};
    if (address <= 0x4017U) return {"register", "chip.input", address - 0x4016U, "手柄 1 与 2、XT 键盘、磁带与打印机（写 $4017 同时属于 APU 的帧计数器）"};
    if (address < 0x4020U) return {"none", "", 0, "没有设备，读到总线上最近的值"};
    return {"register", "board.registers", address, "主板存储与寄存器"};
  }
  if (space == "ppu") {
    checkRange(space, PPU_SPACE_SIZE, address, 1);
    if (address >= 0x3F00U) return {"ram", "chip.palette", paletteSlot(address), "调色板（每 32 字节镜像一次）"};
    if (address < 0x2000U) return {"ram", "board.characterRam", address & (YuxingEarlyBoard::CHARACTER_RAM_SIZE - 1), "图案区，字符 RAM"};
    return {"ram", "board.nametable", address & 0x7FFU, "名称表，主板的显存"};
  }
  unknownSpace(space);
}

std::vector<std::string> YuxingEarlyMachine::stateModules() const { return {"cpu", "ppu", "board"}; }

std::vector<hw::StateField> YuxingEarlyMachine::readState(std::string_view module) const {
  if (module == "cpu") return debug_.readCpuState();
  if (module == "ppu") {
    return {field("scanline", ppu_.scanline(), "当前扫描线"),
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
            field("status", ppu_.status(), "$2002 的当前取值")};
  }
  if (module == "board") {
    const YuxingEarlyBoard::Registers registers = board_.registers();
    return {field("reg4800", registers.reg4800, "$4800：系统 ROM 页与字库页"),
            field("reg5500", registers.reg5500, "$5500：位 0-1 $6000 窗口，位 2 扩展芯片窗口，位 3 水平镜像"),
            field("systemBank", registers.systemBank, "现在程序窗口接的系统 ROM 页"),
            field("chipWindow", registers.chipWindow ? 1 : 0, "程序窗口是否接扩展芯片"),
            field("workPage", registers.workPage, "$6000 窗口的工作 RAM 页"),
            field("horizontalMirroring", registers.horizontalMirroring ? 1 : 0, "名称表水平镜像"),
            field("basicVersion", basicVersion_, "BS2 的 BASIC 版本（0 = BS.2A，1 = BS PLUS）")};
  }
  throw shared::CoreError(hw::ERROR_INVALID_STATE, "没有这个状态模块：" + std::string(module));
}

void YuxingEarlyMachine::writeState(std::string_view module, std::span<const hw::StateField> fields) {
  if (module == "ppu" || module == "board") throw shared::CoreError(hw::ERROR_INVALID_STATE, std::string(module) + " 的状态只读");
  if (module != "cpu") throw shared::CoreError(hw::ERROR_INVALID_STATE, "没有这个状态模块：" + std::string(module));
  debug_.writeCpuState(fields);
}

hw::StepResult YuxingEarlyMachine::step(hw::StepUnit unit, std::uint64_t count, bool stopAtBreakpoints) {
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

}  /* namespace ember::bootstrap */