/*
 * ------------------------------------------------------------------------
 * 名称：yuxing-early-board.cpp
 * 说明：裕兴早期学习机主板的实现：CPU 与 PPU 两侧的存储译码、$4800/$5500 寄存器与扩展芯片插座。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-28
 * 备注：无
 * ------------------------------------------------------------------------
 */

#include "bootstrap/machines/yuxing-early/yuxing-early-board.hpp"

#include <algorithm>
#include <string>
#include <utility>

#include "contracts/hardware/hardware-error.hpp"
#include "shared/errors/core-error.hpp"

namespace ember::bootstrap {

namespace hw = contracts::hardware;

namespace {

/** 8K 窗口内偏移的掩码。 */
constexpr std::uint16_t WINDOW_MASK = 0x1FFF;
/** 32K 程序窗口内偏移的掩码。 */
constexpr std::uint16_t PROGRAM_WINDOW_MASK = 0x7FFF;

/** 名称表 1K 页的大小。 */
constexpr std::size_t NAMETABLE_PAGE_SIZE = 1024;

/** $5500 的地址译码：三个型号都认 $5000-$57FF 全段（WPS 存盘恢复写 $5555、五笔交接也写 $5555）。 */
bool isRegister5500(YuxingEarlyBoard::Variant, std::uint16_t address) { return address >= 0x5000U && address <= 0x57FFU; }

/** 软驱寄存器的别名地址：(地址 & $FE4F) == $4244，与后期裕兴主板同译码。 */
bool isFloppyAlias(std::uint16_t address) { return (address & 0xFE4FU) == 0x4244U; }

/** 别名地址对应的软驱寄存器号：位 0 取地址位 7，位 1 取地址位 4，位 2 取地址位 5。 */
unsigned floppyAliasRegister(std::uint16_t address) { return ((address >> 7) & 1U) | ((address >> 3) & 2U) | ((address >> 3) & 4U); }

/** 软驱数据寄存器：写走 $4205、读走 $4305；别名译码的位拼法对这两个地址给出 3，须修正到 5。 */
unsigned floppyDataRegister(std::uint16_t address) {
  if (address == 0x4205 || address == 0x4305) return 5;
  return floppyAliasRegister(address);
}

}  /* namespace */

YuxingEarlyBoard::YuxingEarlyBoard(std::vector<std::uint8_t> rom, Variant variant, unsigned basicVersion, logic::hardware::FdcUpd765* fdc)
    : variant_(variant),
      basicVersion_(basicVersion),
      rom_(std::move(rom)),
      workRam_(variant == Variant::V586 ? 2 * WINDOW_SIZE : WORK_RAM_SIZE, 0),
      characterRam_(CHARACTER_RAM_SIZE, 0),
      cpuSide_(*this),
      videoSide_(*this) {
  const std::size_t expected = variant_ == Variant::V586 ? ROM_SIZE_V586 : ROM_SIZE_V486;
  if (rom_.size() != expected) {
    throw shared::CoreError(hw::ERROR_INVALID_ARGUMENT, "裕兴早期机型的 ROM 必须是 " + std::to_string(expected) + " 字节，收到 " + std::to_string(rom_.size()) + " 字节");
  }
  if (fdc != nullptr && variant_ == Variant::V586) floppy_.emplace(*fdc);
  reset(true);
}

unsigned YuxingEarlyBoard::currentSystemBank() const {
  if (variant_ == Variant::V586) return reg4800_ & 0x0FU;
  /* $C000 窗口接的页（调试快照用）：BS2 半区内固定后 16K；V486 按 reg4800 位 6/7 选 D 或 B。 */
  if (variant_ == Variant::BS2) return 1U + (basicVersion_ & 1U) * 2U;
  return ((reg4800_ & 0xC0U) != 0 ? 3U : 1U) + (basicVersion_ & 1U) * 4U;
}

unsigned YuxingEarlyBoard::currentChipBank() const {
  if (!chip_.has_value() || chip_->empty()) return 0;
  /* 三个型号的 $8000 芯片窗口都接 16K 页，页号是对 $8000-$FFFF 写入锁存的值（extBank）：
     V586 取低 3 位（128K 芯片 8 页），V486/BS2 取低 4 位。 */
  const std::size_t pages = chip_->size() / PROGRAM_PAGE_SIZE;
  if (pages == 0) return 0;
  const std::uint8_t mask = variant_ == Variant::V586 ? 0x07U : 0x0FU;
  return static_cast<unsigned>((extBank_ & mask) % pages);
}

std::size_t YuxingEarlyBoard::fontOffset(std::uint16_t address) const {
  /* V486/BS2 的字库读窗 $4800-$4FFF：reg4800 位 0-5 选字库芯片的 2K 页，窗口内偏移线性叠加。 */
  return ((static_cast<std::size_t>(reg4800_ & 0x3FU) << 11) | (address & 0x7FFU)) & (FONT_SIZE - 1);
}

void YuxingEarlyBoard::reset(bool power) {
  /* 软复位不动主板：寄存器、窗口与存储保持，CPU 按现在的映射取复位向量。 */
  if (!power) return;
  std::fill(workRam_.begin(), workRam_.end(), std::uint8_t{0});
  std::fill(characterRam_.begin(), characterRam_.end(), std::uint8_t{0});
  nametable_.fill(0);
  reg4800_ = 0;
  reg5500_ = 0;
  workPage_ = 0;
  extBank_ = 0;
  text_.reset();
  text_.setBitmapMode(textMode());
}

void YuxingEarlyBoard::setChip(std::optional<std::vector<std::uint8_t>> chip) { chip_ = std::move(chip); }

YuxingEarlyBoard::Registers YuxingEarlyBoard::registers() const {
  const unsigned workPage = variant_ == Variant::V586 ? workPage_ : static_cast<unsigned>(reg5500_ & 0x03U);
  return Registers{reg4800_, reg5500_, currentSystemBank(), (reg5500_ & 0x04U) != 0, workPage, horizontalMirroring()};
}

/* ---------------------------------------------------------------- 存档 */

void YuxingEarlyBoard::saveState(hw::StateWriter& out) const {
  out.section(hw::stateTag("YXEB"));
  out.block(workRam_);
  out.block(characterRam_);
  out.bytes(nametable_);
  out.u8(reg4800_);
  out.u8(reg5500_);
  out.u8(workPage_);
  out.u8(extBank_);
  text_.saveState(out);
}

void YuxingEarlyBoard::loadState(hw::StateReader& in) {
  in.section(hw::stateTag("YXEB"));
  in.fillBlock(workRam_);
  in.fillBlock(characterRam_);
  in.bytes(nametable_);
  reg4800_ = in.u8();
  reg5500_ = in.u8();
  workPage_ = in.u8();
  extBank_ = in.u8();
  text_.loadState(in);
}

/* ---------------------------------------------------------------- 存储译码 */

YuxingEarlyBoard::CpuLocation YuxingEarlyBoard::locate(std::uint16_t address) const {
  using Kind = CpuLocation::Kind;
  if (address < 0x4020U) return {};
  if (address < 0x6000U) {
    /* V486/BS2 的字库读窗 $4800-$4FFF（$4800 的写是寄存器，读是字库）。 */
    if (variant_ != Variant::V586 && address >= 0x4800U && address <= 0x4FFFU) return {Kind::Font, fontOffset(address)};
    /* reg5500 只写，读是开放总线。 */
    if (isRegister5500(variant_, address)) return {Kind::Register, address};
    if (address == 0x4800U) return {Kind::Register, address};
    return {};
  }
  /* 同一套胶水逻辑（586 插 WPS 芯片加软驱就是 C 型机）：页号取 reg5500 位 0-1，按容量回绕。
     V486/BS2 是 32K 四页、直取；V586 接 16K（0/2、1/3 镜像）并用页锁存 workPage_：
     写非 $00 值更新页（$04 选第 0 页），写 $00（NMI 取字模借用窗口）保持上页。
     菜单 $8D 与方向键 $07 同页（B010）；WPS 编辑/存盘 $04 与读盘 $04 同第 0 页、
     清文档 $05 在第 1 页互不清掉（B014）。 */
  const std::size_t workPage = variant_ == Variant::V586 ? workPage_ : static_cast<std::size_t>(reg5500_ & 0x03U);
  const std::size_t workOffset = (workPage * WINDOW_SIZE + (address & WINDOW_MASK)) & (workRam_.size() - 1);
  if (address < 0x8000U) return {Kind::WorkRam, workOffset};
  if (variant_ == Variant::V586) {
    /* V586：reg5500 位 2 为 1 时 $8000-$FFFF 接扩展芯片的 16K 页（$8000 = extBank 低 3 位选的页，
       $C000 = 芯片最后一页），空插座读 $FF；位 2 为 0 时接系统 ROM 的 32K 页（reg4800 位 0-3）。 */
    if ((reg5500_ & 0x04U) != 0) {
      if (chip_.has_value() && !chip_->empty()) {
        const std::size_t pages = chip_->size() / PROGRAM_PAGE_SIZE;
        if (pages != 0) {
          const std::size_t page = address < 0xC000U ? static_cast<std::size_t>((extBank_ & 0x07U) % pages) : pages - 1;
          return {Kind::Chip, page * PROGRAM_PAGE_SIZE + (address & (PROGRAM_PAGE_SIZE - 1))};
        }
      }
      return {};
    }
    return {Kind::Rom, static_cast<std::size_t>(currentSystemBank()) * PROGRAM_WINDOW_SIZE + (address & PROGRAM_WINDOW_MASK)};
  }
  /* V486/BS2：两个 16K 页。reg5500 位 2 为 1 且插了芯片时接扩展芯片：
     $8000 = 对 $8000-$FFFF 写入锁存的值（extBank）选的 16K 页（BIOS 写 $FFFF），
     $C000 = 芯片最后一页（目录所在）。位 2 为 0 时仍接系统 ROM。 */
  if ((reg5500_ & 0x04U) != 0 && chip_.has_value() && !chip_->empty()) {
    const std::size_t pages = chip_->size() / PROGRAM_PAGE_SIZE;
    if (pages != 0) {
      const std::size_t page = address < 0xC000U ? static_cast<std::size_t>((extBank_ & 0x0FU) % pages) : pages - 1;
      return {Kind::Chip, page * PROGRAM_PAGE_SIZE + (address & (PROGRAM_PAGE_SIZE - 1))};
    }
  }
  /* 系统 ROM 的 16K 页 A-D：$8000 = 位 6 ? C : A；$C000 = （位 6 或位 7）? D : B。
     BS2 的 BASIC 版本开关选 32K 半区（BS.2A 在前 32K、BS PLUS 在后 32K，各占 2 个 16K 页，
     两档的复位向量分别在各自半区的 $FFFC）；半区内 $8000/$C000 固定接前/后 16K，
     reg4800 位 6/7 不参与选页（位 7 只开位图显示）。 */
  if (variant_ == Variant::BS2) {
    const std::size_t base = static_cast<std::size_t>(basicVersion_ & 1U) * 2U;
    const std::size_t page = address < 0xC000U ? 0U : 1U;
    return {Kind::Rom, (base + page) * PROGRAM_PAGE_SIZE + (address & (PROGRAM_PAGE_SIZE - 1))};
  }
  const std::size_t base = static_cast<std::size_t>(basicVersion_ & 1U) * 4U;
  const std::size_t page = address < 0xC000U ? ((reg4800_ & 0x40U) != 0 ? 2U : 0U) : ((reg4800_ & 0xC0U) != 0 ? 3U : 1U);
  return {Kind::Rom, (base + page) * PROGRAM_PAGE_SIZE + (address & (PROGRAM_PAGE_SIZE - 1))};
}

hw::BusRead YuxingEarlyBoard::readCpu(std::uint16_t address, bool sideEffects) {
  /* V586 的软驱口：$4304 主状态、$4305 数据与别名组可读；$4200/$4201/$4205 只写。 */
  if (floppy_.has_value() && address >= 0x4200U && address < 0x4400U) {
    if (isFloppyAlias(address)) return hw::driveBus(floppy_->readRegister(floppyDataRegister(address), sideEffects));
    if (address == 0x4304U) return hw::driveBus(floppy_->readRegister(4, sideEffects));
    if (address == 0x4305U) return hw::driveBus(floppy_->readRegister(5, sideEffects));
  }
  /* 芯片窗口开着但没插芯片：复位向量上拉读 $FF（BIOS 据此判定没有芯片）；
     V586 整个窗口读 $FF，V486/BS2 其余地址回落系统 ROM（读字代码在 D 页）。 */
  const bool chipWindow = (reg5500_ & 0x04U) != 0;
  if (address >= 0x8000U && chipWindow && (!chip_.has_value() || chip_->empty())) {
    if (variant_ == Variant::V586 || address == 0xFFFCU || address == 0xFFFDU) return hw::driveBus(0xFF);
  }
  const CpuLocation where = locate(address);
  switch (where.kind) {
    case CpuLocation::Kind::Rom:
      return hw::driveBus(rom_[where.offset]);
    case CpuLocation::Kind::Chip:
      return hw::driveBus((*chip_)[where.offset]);
    case CpuLocation::Kind::Font: {
      /* 字库在 ROM 的后 128K（V486/BS2 的 ROM 布局：64K 系统 + 128K 字库）。 */
      const std::size_t fontBase = rom_.size() - FONT_SIZE;
      return hw::driveBus(rom_[fontBase + where.offset]);
    }
    case CpuLocation::Kind::WorkRam:
      return hw::driveBus(workRam_[where.offset]);
    case CpuLocation::Kind::Register:
    case CpuLocation::Kind::None:
      break;
  }
  return hw::releaseBus();
}

void YuxingEarlyBoard::writeCpu(std::uint16_t address, std::uint8_t value) {
  if (address < 0x4020U) return;
  if (address < 0x6000U) {
    /* V586 的软驱口：$4200 数据率、$4201 DOR、$4205 数据与别名组可写。 */
    if (floppy_.has_value() && address >= 0x4200U && address < 0x4400U) {
      if (isFloppyAlias(address)) {
        floppy_->writeRegister(floppyDataRegister(address), value);
        return;
      }
      if (address == 0x4200U) {
        floppy_->writeRegister(7, value);
        return;
      }
      if (address == 0x4201U) {
        floppy_->writeRegister(2, value);
        return;
      }
      if (address == 0x4205U) {
        floppy_->writeRegister(5, value);
        return;
      }
    }
    if (address == 0x4800U) {
      reg4800_ = value;
      text_.setBitmapMode(textMode());
      return;
    }
    if (isRegister5500(variant_, address)) {
      /* V586 页锁存：写非 $00 值更新页号（$04 选第 0 页）；写 $00 保持上页。 */
      if (variant_ == Variant::V586 && value != 0) workPage_ = value & 0x03U;
      reg5500_ = value;
      text_.setBitmapMode(textMode());
      return;
    }
    return;
  }
  if (address < 0x8000U) {
    const CpuLocation where = locate(address);
    if (where.kind == CpuLocation::Kind::WorkRam) workRam_[where.offset] = value;
    return;
  }
  /* 对 $8000-$FFFF 的写把写入值锁存进 extBank，选 $8000 芯片窗口的 16K 页：
     V486/BS2 无条件锁存；V586 只在 reg5500 位 2 为 1（芯片窗口开着）时锁存。 */
  if (variant_ != Variant::V586) extBank_ = value;
  else if ((reg5500_ & 0x04U) != 0) extBank_ = value;
}

/* ---------------------------------------------------------------- PPU 侧 */

contracts::hardware::BusRead YuxingEarlyBoard::readVideo(std::uint16_t address, bool sideEffects) {
  const std::uint16_t masked = address & 0x3FFFU;
  if (sideEffects) text_.onVideoAddress(masked);
  if (masked < 0x2000U) {
    /* 位图文本模式：背景图案读按名称表地址重映射——图案表位（A12）取屏幕上下半（名称表地址位 9），
       平面位（A3）取列奇偶，与后期裕兴同一电路；CPU 写入不重映射。 */
    const std::uint16_t remapped = text_.remapVideoRead(masked);
    if (variant_ == Variant::BS2) {
      /* BS2 的图案区直接接字库 ROM（CHR-ROM），BIOS 不往字符 RAM 拷字库。
         BS.2A 用前 8K，由 PPUCTRL 位 4 选框线/面板字模。
         BS PLUS 的名称表页 0 存字模低 8 位，页 1 的位 0-4 存高 5 位。
         中文由页 1 位 5 选择字库低/高位平面，字模只送 PPU 低位平面，
         PPU 高位平面读 0；ASCII 仍按图案地址分别读取两个平面。 */
      const std::size_t fontBase = rom_.size() - FONT_SIZE;
      if (basicVersion_ == 1) {
        const std::size_t tile = text_.tileAddress() & (NAMETABLE_PAGE_SIZE - 1);
        const std::uint8_t code = nametable_[NAMETABLE_PAGE_SIZE + tile];
        std::size_t offset = (static_cast<std::size_t>(code & 0x1FU) << 12) | (remapped & 0x0FFFU);
        if ((code & 0x80U) != 0) {
          offset = (offset & ~0x08U) | ((code & 0x20U) >> 2);
          if ((remapped & 0x08U) != 0) return hw::driveBus(0);
        }
        return hw::driveBus(rom_[fontBase + offset]);
      }
      return hw::driveBus(rom_[fontBase + (remapped & 0x1FFFU)]);
    }
    return hw::driveBus(characterRam_[remapped & (CHARACTER_RAM_SIZE - 1)]);
  }
  const unsigned slot = (masked >> 10) & 3U;
  const unsigned page = horizontalMirroring() ? (slot >> 1) : (slot & 1U);
  return hw::driveBus(nametable_[static_cast<std::size_t>(page) * NAMETABLE_PAGE_SIZE + (masked & 0x3FFU)]);
}

void YuxingEarlyBoard::writeVideo(std::uint16_t address, std::uint8_t value) {
  const std::uint16_t masked = address & 0x3FFFU;
  if (masked < 0x2000U) {
    /* BS2 的图案区是字库 ROM，CPU 写不进去；其余型号写字符 RAM。 */
    if (variant_ != Variant::BS2) characterRam_[masked & (CHARACTER_RAM_SIZE - 1)] = value;
    return;
  }
  const unsigned slot = (masked >> 10) & 3U;
  const unsigned page = horizontalMirroring() ? (slot >> 1) : (slot & 1U);
  nametable_[static_cast<std::size_t>(page) * NAMETABLE_PAGE_SIZE + (masked & 0x3FFU)] = value;
}

}  /* namespace ember::bootstrap */