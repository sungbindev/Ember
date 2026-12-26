/*
 * ------------------------------------------------------------------------
 * 名称：shugart-floppy.cpp
 * 说明：标准接口软驱位流控制器的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-25
 * 备注：无
 * ------------------------------------------------------------------------
 */

#include "logic/hardware/shugart-floppy/shugart-floppy.hpp"

#include <algorithm>
#include <cstring>

namespace ember::logic::hardware {

namespace hw = contracts::hardware;

ShugartFloppy::ShugartFloppy(hw::Scheduler& scheduler, double masterHz) : scheduler_(scheduler), masterHz_(masterHz) {}

void ShugartFloppy::reset(bool power) {
  q6_ = false;
  q7_ = false;
  latch_ = 0;
  latchFull_ = false;
  latchRead_ = false;
  shift_ = 0;
  writeReg_ = 0;
  stepLine_ = false;
  altMode_ = false;
  motor_ = false;
  if (power) {
    cylinder_ = 0;
    head_ = 0;
    dirOut_ = false;
    bitPos_ = 0;
    bitPhase_ = 0;
  }
  lastTick_ = scheduler_.now();
  if (drive_ != nullptr) drive_->setMotor(false);
  refreshMedia();
}

bool ShugartFloppy::hasDisk() const { return drive_ != nullptr && drive_->inserted() && woz_.has_value(); }

bool ShugartFloppy::writeProtected() const { return (drive_ != nullptr && drive_->writeProtected()) || (woz_.has_value() && woz_->writeProtected); }

int ShugartFloppy::trackIndex() const {
  if (!woz_.has_value()) return -1;
  const unsigned slot = woz_->diskType == 1 ? cylinder_ * 4 : cylinder_ * 2 + head_;
  if (slot >= TRACK_SLOTS) return -1;
  return woz_->trackMap[slot];
}

void ShugartFloppy::refreshMedia() {
  if (drive_ == nullptr) {
    woz_.reset();
    return;
  }
  const std::vector<std::uint8_t>& image = drive_->image();
  const bool inserted = drive_->inserted();
  const std::uint64_t changes = drive_->hostChangeCount();
  const bool sameMedia = image.data() == imageData_ && image.size() == imageSize_ && inserted == imageInserted_;
  /* 正在写盘（Q7）时不刷新：写盘自己也会让 hostChangeCount 增加，当成外部修改重新解析
     会把写位置与移位器重置、甚至因盘内容改到一半而解析失败，写操作因此被中断。 */
  if (sameMedia && (changes == hostChanges_ || q7_)) return;
  imageData_ = image.data();
  imageSize_ = image.size();
  imageInserted_ = inserted;
  hostChanges_ = changes;
  woz_ = inserted ? shared::disk::parseWozImage(image) : std::nullopt;
  if (woz_.has_value()) ticksPerBit_ = woz_->bitCellNs * 1e-9 * masterHz_;
  bitPos_ = 0;
  bitPhase_ = 0;
  shift_ = 0;
  latchFull_ = false;
  latchRead_ = false;
}

std::uint8_t ShugartFloppy::bitAt(const shared::disk::WozTrack& track, std::size_t pos) const {
  const std::vector<std::uint8_t>& image = drive_->image();
  return static_cast<std::uint8_t>((image[track.offset + (pos >> 3)] >> (7 - (pos & 7))) & 1U);
}

void ShugartFloppy::setBit(const shared::disk::WozTrack& track, std::size_t pos, bool bit) {
  const std::size_t offset = track.offset + (pos >> 3);
  const std::vector<std::uint8_t>& image = drive_->image();
  const std::uint8_t before = image[offset];
  const std::uint8_t mask = static_cast<std::uint8_t>(0x80U >> (pos & 7));
  const std::uint8_t after = bit ? static_cast<std::uint8_t>(before | mask) : static_cast<std::uint8_t>(before & ~mask);
  if (after != before) drive_->writeFromHost(offset, std::span<const std::uint8_t>(&after, 1));
}

void ShugartFloppy::clockBit(const shared::disk::WozTrack* track, std::size_t count) {
  const bool bit = track != nullptr && count != 0 && bitAt(*track, bitPos_) != 0;
  if (q7_) {
    if (track != nullptr && count != 0 && !writeProtected()) setBit(*track, bitPos_, (writeReg_ & 0x80U) != 0);
    writeReg_ = static_cast<std::uint8_t>(writeReg_ << 1);
  } else {
    if (latchFull_ && latchRead_) latchFull_ = false;
    if (shift_ != 0 || bit) {
      shift_ = static_cast<std::uint8_t>((shift_ << 1) | (bit ? 1U : 0U));
      if ((shift_ & 0x80U) != 0) {
        latch_ = shift_;
        latchFull_ = true;
        latchRead_ = false;
        shift_ = 0;
      }
    }
  }
  bitPos_ = count != 0 ? (bitPos_ + 1) % count : 0;
}

void ShugartFloppy::advance(hw::MasterTime now) {
  const hw::MasterTime elapsed = now - lastTick_;
  lastTick_ = now;
  if (!motor_ || !hasDisk()) return;
  const double cells = static_cast<double>(elapsed) / ticksPerBit_ + bitPhase_;
  std::uint64_t n = static_cast<std::uint64_t>(cells);
  bitPhase_ = cells - static_cast<double>(n);
  const int index = trackIndex();
  const shared::disk::WozTrack* track = index >= 0 ? &woz_->tracks[static_cast<std::size_t>(index)] : nullptr;
  const std::size_t count = track != nullptr ? track->bitCount : 0;
  /* 长时间空闲：只有最后几个字节的位决定锁存器，前面的直接跳过。 */
  if (n > 256 && count != 0) {
    const std::uint64_t skip = n - 256;
    if (q7_) {
      for (std::uint64_t i = 0; i < skip && i < count; ++i) clockBit(track, count);
    } else {
      bitPos_ = static_cast<std::size_t>((bitPos_ + skip) % count);
    }
    n = 256;
  }
  for (std::uint64_t i = 0; i < n; ++i) clockBit(track, count);
}

void ShugartFloppy::changeTrack(int before) {
  const int after = trackIndex();
  if (before == after) return;
  const std::size_t oldCount = before >= 0 ? woz_->tracks[static_cast<std::size_t>(before)].bitCount : 0;
  const std::size_t newCount = after >= 0 ? woz_->tracks[static_cast<std::size_t>(after)].bitCount : 0;
  bitPos_ = oldCount != 0 && newCount != 0 ? static_cast<std::size_t>(static_cast<std::uint64_t>(bitPos_) * newCount / oldCount) : 0;
  shift_ = 0;
}

void ShugartFloppy::switchRegister(unsigned registerNumber) {
  const int before = trackIndex();
  switch (registerNumber) {
    case 0x00: head_ = 1; break;
    case 0x01: head_ = 0; break;
    case 0x02: stepLine_ = false; break;
    case 0x03:
      if (!stepLine_) {
        if (dirOut_) {
          if (cylinder_ > 0) --cylinder_;
        } else if (cylinder_ < MAX_CYLINDER) {
          ++cylinder_;
        }
      }
      stepLine_ = true;
      break;
    case 0x04: dirOut_ = false; break;
    case 0x05: dirOut_ = true; break;
    case 0x06: altMode_ = true; break;
    case 0x07: altMode_ = false; break;
    case 0x08:
      motor_ = false;
      if (drive_ != nullptr) drive_->setMotor(false);
      break;
    case 0x09:
      motor_ = true;
      if (drive_ != nullptr) drive_->setMotor(true);
      break;
    case 0x0C: q6_ = false; break;
    case 0x0D: q6_ = true; break;
    case 0x0E: q7_ = false; break;
    case 0x0F: q7_ = true; break;
    default: break;
  }
  if (drive_ != nullptr) drive_->setCylinder(cylinder_);
  changeTrack(before);
}

std::uint8_t ShugartFloppy::access(unsigned registerNumber, bool isWrite, std::uint8_t value) {
  refreshMedia();
  advance(scheduler_.now());
  switchRegister(registerNumber & 0x0FU);
  if (isWrite) {
    if (q6_ && q7_) writeReg_ = value;
    return 0;
  }
  if (q6_ && !q7_) return writeProtected() || !hasDisk() ? 0x80 : 0x00;
  if (!hasDisk() || !motor_) return static_cast<std::uint8_t>(latch_ & 0x7FU);
  if (latchFull_) {
    latchRead_ = true;
    return latch_;
  }
  return shift_;
}

void ShugartFloppy::saveState(hw::StateWriter& out) const {
  out.section(hw::stateTag("SHUG"));
  out.u32(cylinder_);
  out.u32(head_);
  out.boolean(dirOut_);
  out.boolean(stepLine_);
  out.boolean(motor_);
  out.boolean(altMode_);
  out.boolean(q6_);
  out.boolean(q7_);
  out.u8(latch_);
  out.boolean(latchFull_);
  out.boolean(latchRead_);
  out.u8(shift_);
  out.u8(writeReg_);
  out.u64(static_cast<std::uint64_t>(bitPos_));
  std::uint64_t phase = 0;
  std::memcpy(&phase, &bitPhase_, sizeof(phase));
  out.u64(phase);
}

void ShugartFloppy::loadState(hw::StateReader& in) {
  in.section(hw::stateTag("SHUG"));
  cylinder_ = in.u32();
  head_ = in.u32();
  dirOut_ = in.boolean();
  stepLine_ = in.boolean();
  motor_ = in.boolean();
  altMode_ = in.boolean();
  q6_ = in.boolean();
  q7_ = in.boolean();
  latch_ = in.u8();
  latchFull_ = in.boolean();
  latchRead_ = in.boolean();
  shift_ = in.u8();
  writeReg_ = in.u8();
  bitPos_ = static_cast<std::size_t>(in.u64());
  const std::uint64_t phase = in.u64();
  std::memcpy(&bitPhase_, &phase, sizeof(bitPhase_));
  if (cylinder_ > MAX_CYLINDER || head_ > 1) throw hw::StateReader::corrupt("软驱的读头位置超出范围");
  lastTick_ = scheduler_.now();
  refreshMedia();
  if (drive_ != nullptr) {
    drive_->setMotor(motor_);
    drive_->setCylinder(cylinder_);
  }
}

}  /* namespace ember::logic::hardware */