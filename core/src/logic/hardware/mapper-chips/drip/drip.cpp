/*
 * ------------------------------------------------------------------------
 * 名称：drip.cpp
 * 说明：Drip Game 卡带电路的实现，行为见 drip.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-30
 * ------------------------------------------------------------------------
 */

#include "logic/hardware/mapper-chips/drip/drip.hpp"

namespace ember::logic::hardware::mapper_chips {

namespace {

/** 输出电平到主机采样的音量比：两个声道满幅之和约 3810，对应约 0.5 的采样幅度（与真机的比例未核实）。 */
constexpr double VOLUME = 0.000131;

}  // namespace

void Drip::Channel::clock() {
  if (empty) return;
  if (--timer == 0) {
    timer = frequency;
    if (readPos == writePos) full = false;
    ++readPos;
    output = (static_cast<int>(buffer[readPos]) - 0x80) * volume;
    if (readPos == writePos) empty = true;
  }
}

void Drip::Channel::write(std::uint16_t addr, std::uint8_t value) {
  switch (addr & 3U) {
    case 0:
      buffer.fill(0);
      readPos = 0;
      writePos = 0;
      full = false;
      empty = true;
      output = 0;
      timer = frequency;
      break;
    case 1:
      if (readPos == writePos && empty) {
        empty = false;
        output = (static_cast<int>(value) - 0x80) * volume;
        timer = frequency;
      }
      buffer[writePos++] = value;
      if (readPos == writePos) full = true;
      break;
    case 2:
      frequency = (frequency & 0x0F00U) | value;
      break;
    default:
      frequency = (frequency & 0xFFU) | ((value & 0x0FU) << 8);
      volume = (value >> 4) & 0x0FU;
      if (!empty) output = (static_cast<int>(buffer[readPos]) - 0x80) * volume;
      break;
  }
}

Drip::Drip(const contracts::hardware::CircuitOptions& options)
    : audio_(options.scheduler, options.cpuClock, options.cpuFrequencyHz, options.sampleRate, VOLUME) {}

void Drip::reset() {
  channels_ = {};
  for (auto& table : attributes_) table.fill(0);
  mirroring_ = 0;
  extEnabled_ = false;
  lastFetch_ = 0;
  audio_.reset();
}

void Drip::step() {
  channels_[0].clock();
  channels_[1].clock();
  audio_.setLevel(channels_[0].output + channels_[1].output);
}

void Drip::writeRegister(std::uint16_t address, std::uint8_t value) {
  audio_.catchUp([this] { step(); });
  if (address >= 0xC000U) {
    attributes_[(address & 0x400U) != 0 ? 1 : 0][address & 0x3FFU] = value;
    return;
  }
  switch (address & 0x800FU) {
    case 0x8000:
    case 0x8001:
    case 0x8002:
    case 0x8003:
      channels_[0].write(address, value);
      break;
    case 0x8004:
    case 0x8005:
    case 0x8006:
    case 0x8007:
      channels_[1].write(address, value);
      break;
    case 0x800A:
      mirroring_ = value & 3U;
      extEnabled_ = (value & 4U) != 0;
      break;
    default:
      break;
  }
}

std::optional<std::uint8_t> Drip::readRegister(std::uint16_t address) {
  switch (address & 0x5800U) {
    case 0x5000:
      return channels_[0].status();
    case 0x5800:
      return channels_[1].status();
    default:
      return std::nullopt;
  }
}

std::size_t Drip::bankSize(contracts::hardware::BankSpace space, std::uint16_t) const { return space == contracts::hardware::BankSpace::Program ? 16U * 1024U : 2048U; }

unsigned Drip::bank(contracts::hardware::BankSpace, std::uint16_t) const { return 0; }

void Drip::onVideoAddress(std::uint16_t address) {
  if (address >= 0x2000U && (address & 0x3FFU) < 0x3C0U) lastFetch_ = address & 0x3FFU;
}

std::optional<std::uint8_t> Drip::readNametable(std::uint16_t address, const contracts::hardware::VideoSource& source) const {
  static_cast<void>(source);
  if (!extEnabled_ || address < 0x2000U || (address & 0x3FFU) < 0x3C0U) return std::nullopt;
  unsigned bank = 0;
  switch (mirroring_) {
    case 1:
      bank = (address & 0x800U) != 0 ? 1 : 0;
      break;
    case 0:
      bank = (address & 0x400U) != 0 ? 1 : 0;
      break;
    case 3:
      bank = 1;
      break;
    default:
      bank = 0;
      break;
  }
  const unsigned value = attributes_[bank][lastFetch_ & 0x3FFU] & 3U;
  return static_cast<std::uint8_t>((value << 6) | (value << 4) | (value << 2) | value);
}

void Drip::catchUp() { audio_.catchUp([this] { step(); }); }

void Drip::mixAudio(std::vector<float>& samples) {
  catchUp();
  audio_.mixInto(samples);
}

std::vector<contracts::hardware::CircuitStateField> Drip::state() const {
  return {{"extAttributes", extEnabled_ ? 1U : 0U, "扩展属性是否打开"},
          {"mirroring", mirroring_, "镜像方式（0 垂直 1 水平 2 单屏 0 3 单屏 1）"},
          {"channel0Status", channels_[0].status(), "声道 0 的 FIFO 状态"},
          {"channel1Status", channels_[1].status(), "声道 1 的 FIFO 状态"}};
}

void Drip::saveState(contracts::hardware::StateWriter& out) const {
  out.section(contracts::hardware::stateTag("DRIP"));
  audio_.saveState(out);
  for (const Channel& channel : channels_) {
    out.bytes(channel.buffer);
    out.u8(channel.readPos);
    out.u8(channel.writePos);
    out.boolean(channel.full);
    out.boolean(channel.empty);
    out.u16(channel.frequency);
    out.u16(channel.timer);
    out.u8(channel.volume);
    out.i32(channel.output);
  }
  for (const auto& table : attributes_) out.bytes(table);
  out.u8(static_cast<std::uint8_t>(mirroring_));
  out.boolean(extEnabled_);
  out.u16(static_cast<std::uint16_t>(lastFetch_));
}

void Drip::loadState(contracts::hardware::StateReader& in) {
  in.section(contracts::hardware::stateTag("DRIP"));
  audio_.loadState(in);
  for (Channel& channel : channels_) {
    in.bytes(channel.buffer);
    channel.readPos = in.u8();
    channel.writePos = in.u8();
    channel.full = in.boolean();
    channel.empty = in.boolean();
    channel.frequency = in.u16();
    channel.timer = in.u16();
    channel.volume = in.u8();
    channel.output = in.i32();
  }
  for (auto& table : attributes_) in.bytes(table);
  mirroring_ = in.u8();
  extEnabled_ = in.boolean();
  lastFetch_ = in.u16();
  if (mirroring_ > 3 || lastFetch_ > 0x3FF) throw contracts::hardware::StateReader::corrupt("Drip 电路的状态超出范围");
}

}  // namespace ember::logic::hardware::mapper_chips