/*
 * ------------------------------------------------------------------------
 * 名称：bbk-yuyin2-board.cpp
 * 说明：步步高语音二号主板的总线译码、复位与存读档实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-29
 * 备注：无
 * ------------------------------------------------------------------------
 */

#include "bootstrap/machines/bbk-yuyin2/bbk-yuyin2-board.hpp"

#include <algorithm>
#include <optional>
#include <string>
#include <utility>

#include "contracts/hardware/hardware-error.hpp"
#include "shared/errors/core-error.hpp"
#include "shared/hash/crc32.hpp"

namespace ember::bootstrap {

namespace hw = contracts::hardware;

namespace {

constexpr std::uint16_t PRINTER_DATA_REGISTER = 0x480F;
constexpr std::uint16_t PAGE_REGISTER_FIRST = 0x5000;
constexpr std::uint16_t PAGE_REGISTER_LAST = 0x5003;
constexpr std::uint16_t SPEECH_REGISTER = 0x5007;
constexpr std::uint16_t CONTROL_REGISTER = 0x5027;
constexpr std::uint16_t WORK_RAM_FIRST = 0x6000;
constexpr std::uint16_t PROGRAM_WINDOW_FIRST = 0x8000;
constexpr std::uint8_t CARD_FIRST_PAGE = 0x80;
constexpr std::uint8_t SPEECH_RESET_BIT = 0x01;

}  /* namespace */

BbkYuyin2Board::BbkYuyin2Board(std::vector<std::uint8_t> rom,
                               logic::hardware::SpeechLpc& speech,
                               hw::ParallelPort& printer, const hw::SlotCardConfig& cards)
    : speech_(speech),
      printer_(printer),
      cardSource_(cards.source),
      rom_(std::move(rom)),
      workRam_(WORK_RAM_SIZE, 0),
      characterRam_(CHARACTER_RAM_SIZE, 0) {
  if (rom_.size() != MAIN_ROM_SIZE) {
    throw shared::CoreError(
        hw::ERROR_INVALID_ARGUMENT,
        "步步高语音二号的主 ROM 必须是 " + std::to_string(MAIN_ROM_SIZE) +
            " 字节，收到 " + std::to_string(rom_.size()) + " 字节");
  }
  for (const hw::SlotCard& card : cards.cards) {
    if (card.slot != 1 || card.card != hw::CARD_ROM) continue;
    if (card.rom.size() != CARD_ROM_SIZE) {
      throw shared::CoreError(hw::ERROR_INVALID_ARGUMENT,
                              "槽 1 的 ROM 卡必须是 " +
                                  std::to_string(CARD_ROM_SIZE) + " 字节：" + card.file);
    }
    slot_.present = true;
    slot_.file = card.file;
    slot_.crc = shared::crc32(card.rom);
    slot_.rom = card.rom;
  }
  reset(true);
}

void BbkYuyin2Board::reset(bool power) {
  /* 软复位保持页号、控制寄存器与全部存储。 */
  if (!power) return;
  std::fill(workRam_.begin(), workRam_.end(), std::uint8_t{0});
  std::fill(characterRam_.begin(), characterRam_.end(), std::uint8_t{0});
  nametable_.fill(0);
  pages_.fill(0);
  pages_[WINDOW_COUNT - 1] = static_cast<std::uint8_t>(MAIN_PAGE_COUNT - 1);
  control_ = 0;
}

/* ---------------------------------------------------------------- 存档 */

void BbkYuyin2Board::saveState(hw::StateWriter& out) const {
  out.section(hw::stateTag("BBK2"));
  out.block(workRam_);
  out.block(characterRam_);
  out.bytes(nametable_);
  out.bytes(pages_);
  out.u8(control_);
  out.boolean(slot_.present);
  out.text(slot_.file);
  out.u32(slot_.crc);
}

void BbkYuyin2Board::restoreCard(bool present, const std::string& file, std::uint32_t crc) {
  if (slot_.present == present && slot_.file == file && slot_.crc == crc) return;
  if (!present) {
    slot_ = SlotRom{};
    return;
  }
  const std::string where = "槽 1 的 ROM 卡 " + file;
  if (cardSource_ == nullptr) {
    throw hw::StateReader::corrupt(where + " 与当前不同，且没有卡目录可读");
  }
  const std::optional<std::vector<std::uint8_t>> loaded = cardSource_->load(file);
  if (!loaded.has_value()) throw hw::StateReader::corrupt(where + " 不在卡目录里");
  if (loaded->size() != CARD_ROM_SIZE || shared::crc32(*loaded) != crc) {
    throw hw::StateReader::corrupt(where + " 的内容与存档时不同");
  }
  slot_.present = true;
  slot_.file = file;
  slot_.crc = crc;
  slot_.rom = *loaded;
}

void BbkYuyin2Board::loadState(hw::StateReader& in) {
  in.section(hw::stateTag("BBK2"));
  in.fillBlock(workRam_);
  in.fillBlock(characterRam_);
  in.bytes(nametable_);
  in.bytes(pages_);
  control_ = in.u8();
  const bool present = in.boolean();
  const std::string file = in.text();
  const std::uint32_t crc = in.u32();
  restoreCard(present, file, crc);
}

/* ---------------------------------------------------------------- CPU 译码 */

BbkYuyin2Board::CpuLocation BbkYuyin2Board::locate(std::uint16_t address) const {
  using Kind = CpuLocation::Kind;
  if (address < WORK_RAM_FIRST) {
    if (address == PRINTER_DATA_REGISTER || address == SPEECH_REGISTER ||
        address == CONTROL_REGISTER ||
        (address >= PAGE_REGISTER_FIRST && address <= PAGE_REGISTER_LAST)) {
      return {Kind::Register, address};
    }
    return {};
  }
  if (address < PROGRAM_WINDOW_FIRST) {
    return {Kind::WorkRam, static_cast<std::size_t>(address - WORK_RAM_FIRST)};
  }

  const std::size_t window = (address - PROGRAM_WINDOW_FIRST) / PAGE_SIZE;
  const std::size_t inPage = (address - PROGRAM_WINDOW_FIRST) % PAGE_SIZE;
  const std::uint8_t page = pages_[window];
  if (page < CARD_FIRST_PAGE) {
    return {Kind::MainRom, static_cast<std::size_t>(page) * PAGE_SIZE + inPage};
  }
  if (!slot_.present) return {Kind::OpenBus, 0};
  /* $80-$BF 直接选卡页，$C0-$FF 的低 6 位折回同一组卡页。 */
  const std::size_t cardPage = page & static_cast<std::uint8_t>(CARD_PAGE_COUNT - 1);
  return {Kind::CardRom, cardPage * PAGE_SIZE + inPage};
}

hw::BusRead BbkYuyin2Board::readCpu(std::uint16_t address, bool sideEffects) {
  const CpuLocation where = locate(address);
  switch (where.kind) {
    case CpuLocation::Kind::MainRom:
      return hw::driveBus(rom_[where.offset]);
    case CpuLocation::Kind::CardRom:
      return hw::driveBus(slot_.rom[where.offset]);
    case CpuLocation::Kind::WorkRam:
      return hw::driveBus(workRam_[where.offset]);
    case CpuLocation::Kind::Register:
      if (address == SPEECH_REGISTER) {
        return sideEffects ? speech_.read(address) : speech_.peek(address);
      }
      return hw::releaseBus();
    case CpuLocation::Kind::None:
    case CpuLocation::Kind::OpenBus:
      break;
  }
  return hw::releaseBus();
}

void BbkYuyin2Board::writeCpu(std::uint16_t address, std::uint8_t value) {
  const CpuLocation where = locate(address);
  switch (where.kind) {
    case CpuLocation::Kind::WorkRam:
      workRam_[where.offset] = value;
      break;
    case CpuLocation::Kind::Register:
      if (address == PRINTER_DATA_REGISTER) {
        printer_.writeData(value);
      } else if (address >= PAGE_REGISTER_FIRST && address <= PAGE_REGISTER_LAST) {
        pages_[address - PAGE_REGISTER_FIRST] = value;
      } else if (address == SPEECH_REGISTER) {
        speech_.write(address, value);
      } else if (address == CONTROL_REGISTER) {
        const bool speechReset = (control_ & SPEECH_RESET_BIT) == 0 &&
                                 (value & SPEECH_RESET_BIT) != 0;
        control_ = value;
        if (speechReset) speech_.reset(false);
      }
      break;
    case CpuLocation::Kind::MainRom:
    case CpuLocation::Kind::CardRom:
    case CpuLocation::Kind::None:
    case CpuLocation::Kind::OpenBus:
      break;
  }
}

/* ---------------------------------------------------------------- PPU 译码 */

std::size_t BbkYuyin2Board::nametableOffset(std::uint16_t address) const {
  const unsigned slot = (address >> 10) & 3U;
  const unsigned page = horizontalMirroring() ? (slot >> 1) : (slot & 1U);
  return static_cast<std::size_t>(page) * 1024U + (address & 0x3FFU);
}

std::size_t BbkYuyin2Board::locateVideo(std::uint16_t address, bool& isPattern) const {
  const std::uint16_t masked = address & 0x3FFFU;
  isPattern = masked < 0x2000U;
  return isPattern ? static_cast<std::size_t>(masked) : nametableOffset(masked);
}

hw::BusRead BbkYuyin2Board::VideoSide::read(std::uint16_t address) {
  bool isPattern = false;
  const std::size_t offset = board_.locateVideo(address, isPattern);
  return hw::driveBus(isPattern ? board_.characterRam_[offset]
                                : board_.nametable_[offset]);
}

hw::BusRead BbkYuyin2Board::VideoSide::peek(std::uint16_t address) {
  bool isPattern = false;
  const std::size_t offset = board_.locateVideo(address, isPattern);
  return hw::driveBus(isPattern ? board_.characterRam_[offset]
                                : board_.nametable_[offset]);
}

void BbkYuyin2Board::VideoSide::write(std::uint16_t address, std::uint8_t value) {
  bool isPattern = false;
  const std::size_t offset = board_.locateVideo(address, isPattern);
  if (isPattern) board_.characterRam_[offset] = value;
  else board_.nametable_[offset] = value;
}

/* ---------------------------------------------------------------- 总线设备 */

hw::BusRead BbkYuyin2Board::CpuSide::read(std::uint16_t address) {
  return board_.readCpu(address, true);
}

hw::BusRead BbkYuyin2Board::CpuSide::peek(std::uint16_t address) {
  return board_.readCpu(address, false);
}

void BbkYuyin2Board::CpuSide::write(std::uint16_t address, std::uint8_t value) {
  board_.writeCpu(address, value);
}

}  /* namespace ember::bootstrap */
