/*
 * ------------------------------------------------------------------------
 * 名称：sunsoft-5b.cpp
 * 说明：Sunsoft 5B 扩展音源的实现，行为见 sunsoft-5b.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-30
 * ------------------------------------------------------------------------
 */

#include "logic/hardware/mapper-chips/sunsoft-5b/sunsoft-5b.hpp"

#include <cmath>

namespace ember::logic::hardware::mapper_chips {

namespace {

/** 输出电平到主机采样的音量比：三个声道满幅之和约 534，对应约 0.5 的采样幅度（与真机的比例未核实）。 */
constexpr double VOLUME = 0.00094;

/** 音量表：每步约 3 dB（电压 ×1.4125），0 为静音。 */
const std::array<std::uint8_t, 16>& volumeLut() {
  static const std::array<std::uint8_t, 16> lut = [] {
    std::array<std::uint8_t, 16> table{};
    double output = 1.0;
    for (unsigned index = 1; index < 16; ++index) {
      output *= 1.1885022274370184377301224648922 * 1.1885022274370184377301224648922;
      table[index] = static_cast<std::uint8_t>(output);
    }
    return table;
  }();
  return lut;
}

}  // namespace

Sunsoft5b::Sunsoft5b(const contracts::hardware::CircuitOptions& options)
    : audio_(options.scheduler, options.cpuClock, options.cpuFrequencyHz, options.sampleRate, VOLUME) {}

void Sunsoft5b::reset() {
  registers_.fill(0);
  currentRegister_ = 0;
  toneTimer_.fill(0);
  toneStep_.fill(0);
  noiseTimer_ = 0;
  noiseShift_ = 1;
  envelopeTimer_ = 0;
  envelopeStep_ = 0;
  envelopeVolume_ = 0;
  envelopeAttack_ = false;
  envelopeHeld_ = false;
  tickPhase_ = false;
  audio_.reset();
}

void Sunsoft5b::writeEnvelopeShape(std::uint8_t value) {
  envelopeStep_ = 0;
  envelopeAttack_ = (value & 4U) != 0;
  envelopeHeld_ = false;
  envelopeVolume_ = envelopeAttack_ ? 0 : 15;
  envelopeTimer_ = 0;
}

void Sunsoft5b::tick() {
  for (unsigned channel = 0; channel < 3; ++channel) {
    if (--toneTimer_[channel] <= 0) {
      const unsigned period = registers_[channel * 2] | (registers_[channel * 2 + 1] << 8);
      toneTimer_[channel] = period == 0 ? 1 : static_cast<std::int32_t>(period);
      toneStep_[channel] = (toneStep_[channel] + 1) & 0x0FU;
    }
  }
  if (--noiseTimer_ <= 0) {
    const unsigned period = (registers_[6] & 0x1FU) * 2;
    noiseTimer_ = period == 0 ? 1 : static_cast<std::int32_t>(period);
    const std::uint32_t feedback = ((noiseShift_ ^ (noiseShift_ >> 3)) & 1U) << 16;
    noiseShift_ = (noiseShift_ >> 1) | feedback;
  }
  if (--envelopeTimer_ <= 0) {
    const unsigned period = registers_[0x0B] | (registers_[0x0C] << 8);
    envelopeTimer_ = static_cast<std::int32_t>((period == 0 ? 1 : period) * 16);
    if (!envelopeHeld_) {
      envelopeVolume_ = envelopeAttack_ ? envelopeStep_ : 15 - envelopeStep_;
      if (++envelopeStep_ == 16) {
        envelopeStep_ = 0;
        const unsigned shape = registers_[0x0D] & 0x0FU;
        if (shape < 8) {
          envelopeVolume_ = 0;
          envelopeHeld_ = true;
        } else {
          switch (shape) {
            case 9:
              envelopeVolume_ = 0;
              envelopeHeld_ = true;
              break;
            case 11:
            case 13:
              envelopeVolume_ = 15;
              envelopeHeld_ = true;
              break;
            case 15:
              envelopeVolume_ = 0;
              envelopeHeld_ = true;
              break;
            case 10:
            case 14:
              envelopeAttack_ = !envelopeAttack_;
              break;
            default:
              break;  /* 8 与 12：循环 */
          }
        }
      }
    }
  }
}

unsigned Sunsoft5b::level() const {
  unsigned sum = 0;
  for (unsigned channel = 0; channel < 3; ++channel) {
    const bool toneOn = ((registers_[7] >> channel) & 1U) == 0;
    const bool noiseOn = ((registers_[7] >> (channel + 3)) & 1U) == 0;
    const bool high = (!toneOn || toneStep_[channel] < 8) && (!noiseOn || (noiseShift_ & 1U) != 0);
    if (!high) continue;
    const std::uint8_t volumeReg = registers_[8 + channel];
    sum += (volumeReg & 0x10U) != 0 ? envelopeVolume_ : volumeLut()[volumeReg & 0x0FU];
  }
  return sum;
}

void Sunsoft5b::step() {
  tickPhase_ = !tickPhase_;
  if (tickPhase_) tick();
  audio_.setLevel(level());
}

void Sunsoft5b::writeRegister(std::uint16_t address, std::uint8_t value) {
  audio_.catchUp([this] { step(); });
  if ((address & 0xE000U) == 0xC000U) {
    currentRegister_ = value;
    return;
  }
  if ((address & 0xE000U) != 0xE000U || currentRegister_ > 0x0FU) return;
  registers_[currentRegister_] = value;
  if (currentRegister_ == 0x0D) writeEnvelopeShape(value);
}

std::size_t Sunsoft5b::bankSize(contracts::hardware::BankSpace space, std::uint16_t) const { return space == contracts::hardware::BankSpace::Program ? 8U * 1024U : 1024U; }

unsigned Sunsoft5b::bank(contracts::hardware::BankSpace, std::uint16_t) const { return 0; }

void Sunsoft5b::catchUp() { audio_.catchUp([this] { step(); }); }

void Sunsoft5b::mixAudio(std::vector<float>& samples) {
  catchUp();
  audio_.mixInto(samples);
}

std::vector<contracts::hardware::CircuitStateField> Sunsoft5b::state() const {
  return {{"selectedRegister", currentRegister_, "所选的寄存器号"},
          {"outputLevel", level(), "三个声道现在的混音电平"},
          {"envelopeVolume", envelopeVolume_, "包络现在的音量"}};
}

void Sunsoft5b::saveState(contracts::hardware::StateWriter& out) const {
  out.section(contracts::hardware::stateTag("S5B_"));
  audio_.saveState(out);
  out.bytes(registers_);
  out.u8(currentRegister_);
  for (const std::int32_t value : toneTimer_) out.i32(value);
  out.bytes(toneStep_);
  out.i32(noiseTimer_);
  out.u32(noiseShift_);
  out.i32(envelopeTimer_);
  out.u8(static_cast<std::uint8_t>(envelopeStep_));
  out.u8(static_cast<std::uint8_t>(envelopeVolume_));
  out.boolean(envelopeAttack_);
  out.boolean(envelopeHeld_);
  out.boolean(tickPhase_);
}

void Sunsoft5b::loadState(contracts::hardware::StateReader& in) {
  in.section(contracts::hardware::stateTag("S5B_"));
  audio_.loadState(in);
  in.bytes(registers_);
  currentRegister_ = in.u8();
  for (std::int32_t& value : toneTimer_) value = in.i32();
  in.bytes(toneStep_);
  noiseTimer_ = in.i32();
  noiseShift_ = in.u32();
  envelopeTimer_ = in.i32();
  envelopeStep_ = in.u8();
  envelopeVolume_ = in.u8();
  envelopeAttack_ = in.boolean();
  envelopeHeld_ = in.boolean();
  tickPhase_ = in.boolean();
  if (envelopeStep_ > 15 || envelopeVolume_ > 15) throw contracts::hardware::StateReader::corrupt("5B 音源的包络状态超出范围");
}

}  // namespace ember::logic::hardware::mapper_chips