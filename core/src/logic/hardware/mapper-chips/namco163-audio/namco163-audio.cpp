/*
 * ------------------------------------------------------------------------
 * 名称：namco163-audio.cpp
 * 说明：Namco 163 扩展音源的实现，行为见 namco163-audio.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-30
 * ------------------------------------------------------------------------
 */

#include "logic/hardware/mapper-chips/namco163-audio/namco163-audio.hpp"

namespace ember::logic::hardware::mapper_chips {

namespace {

/** 输出电平到主机采样的音量比：8 声道满幅约 2100，对应约 0.5 的采样幅度（与真机的比例未核实）。 */
constexpr double VOLUME = 0.00024;

}  // namespace

Namco163Audio::Namco163Audio(const contracts::hardware::CircuitOptions& options)
    : audio_(options.scheduler, options.cpuClock, options.cpuFrequencyHz, options.sampleRate, VOLUME) {}

void Namco163Audio::reset() {
  ram_.fill(0);
  output_.fill(0);
  ramPosition_ = 0;
  autoIncrement_ = false;
  updateCounter_ = 0;
  currentChannel_ = 7;
  disableSound_ = false;
  audio_.reset();
}

std::uint32_t Namco163Audio::phase(unsigned channel) const {
  const unsigned base = 0x40 + channel * 8;
  return (static_cast<std::uint32_t>(ram_[base + 5]) << 16) | (static_cast<std::uint32_t>(ram_[base + 3]) << 8) | ram_[base + 1];
}

void Namco163Audio::setPhase(unsigned channel, std::uint32_t value) {
  const unsigned base = 0x40 + channel * 8;
  ram_[base + 5] = static_cast<std::uint8_t>(value >> 16);
  ram_[base + 3] = static_cast<std::uint8_t>(value >> 8);
  ram_[base + 1] = static_cast<std::uint8_t>(value);
}

void Namco163Audio::updateChannel(unsigned channel) {
  const unsigned base = 0x40 + channel * 8;
  const std::uint32_t frequency = ((ram_[base + 4] & 0x03U) << 16) | (static_cast<std::uint32_t>(ram_[base + 2]) << 8) | ram_[base];
  const unsigned length = 256 - (ram_[base + 4] & 0xFCU);
  const std::uint32_t next = (phase(channel) + frequency) % (static_cast<std::uint32_t>(length) << 16);
  const unsigned position = ((next >> 16) + ram_[base + 6]) & 0xFFU;
  const unsigned nibble = (position & 1U) != 0 ? (ram_[position / 2] >> 4) : (ram_[position / 2] & 0x0FU);
  output_[channel] = (static_cast<int>(nibble) - 8) * (ram_[base + 7] & 0x0FU);
  setPhase(channel, next);
  updateLevel();
}

void Namco163Audio::updateLevel() {
  int sum = 0;
  const unsigned count = channelCount();
  for (unsigned channel = 7 - count; channel <= 7; ++channel) sum += output_[channel];
  audio_.setLevel(static_cast<double>(sum * 20) / static_cast<double>(count + 1));
}

void Namco163Audio::step() {
  if (disableSound_) return;
  if (++updateCounter_ == 15) {
    updateCounter_ = 0;
    updateChannel(static_cast<unsigned>(currentChannel_));
    --currentChannel_;
    if (currentChannel_ < 7 - static_cast<int>(channelCount())) currentChannel_ = 7;
  }
}

void Namco163Audio::writeRegister(std::uint16_t address, std::uint8_t value) {
  audio_.catchUp([this] { step(); });
  switch (address & 0xF800U) {
    case 0x4800:
      ram_[ramPosition_] = value;
      if (autoIncrement_ && ramPosition_ != 0x7F) ++ramPosition_;
      break;
    case 0xE000:
      disableSound_ = (value & 0x40U) != 0;
      break;
    case 0xF800:
      ramPosition_ = value & 0x7FU;
      autoIncrement_ = (value & 0x80U) != 0;
      break;
    default:
      break;
  }
}

std::optional<std::uint8_t> Namco163Audio::readRegister(std::uint16_t address) {
  if ((address & 0xF800U) != 0x4800U) return std::nullopt;
  audio_.catchUp([this] { step(); });
  const std::uint8_t value = ram_[ramPosition_];
  if (autoIncrement_ && ramPosition_ != 0x7F) ++ramPosition_;
  return value;
}

std::size_t Namco163Audio::bankSize(contracts::hardware::BankSpace space, std::uint16_t) const { return space == contracts::hardware::BankSpace::Program ? 8U * 1024U : 1024U; }

unsigned Namco163Audio::bank(contracts::hardware::BankSpace, std::uint16_t) const { return 0; }

void Namco163Audio::catchUp() { audio_.catchUp([this] { step(); }); }

void Namco163Audio::mixAudio(std::vector<float>& samples) {
  catchUp();
  audio_.mixInto(samples);
}

std::vector<contracts::hardware::CircuitStateField> Namco163Audio::state() const {
  return {{"ramPosition", ramPosition_, "RAM 地址指针"},
          {"channels", channelCount() + 1, "启用的声道数"},
          {"currentChannel", static_cast<std::uint32_t>(currentChannel_), "下一个要更新的声道"}};
}

void Namco163Audio::saveState(contracts::hardware::StateWriter& out) const {
  out.section(contracts::hardware::stateTag("N163"));
  audio_.saveState(out);
  out.bytes(ram_);
  for (const int value : output_) out.i32(value);
  out.u8(ramPosition_);
  out.boolean(autoIncrement_);
  out.u8(static_cast<std::uint8_t>(updateCounter_));
  out.i32(currentChannel_);
  out.boolean(disableSound_);
}

void Namco163Audio::loadState(contracts::hardware::StateReader& in) {
  in.section(contracts::hardware::stateTag("N163"));
  audio_.loadState(in);
  in.bytes(ram_);
  for (int& value : output_) value = in.i32();
  ramPosition_ = in.u8();
  autoIncrement_ = in.boolean();
  updateCounter_ = in.u8();
  currentChannel_ = in.i32();
  disableSound_ = in.boolean();
  if (ramPosition_ > 0x7F || currentChannel_ < 0 || currentChannel_ > 7) throw contracts::hardware::StateReader::corrupt("Namco 163 音源的状态超出范围");
}

}  // namespace ember::logic::hardware::mapper_chips