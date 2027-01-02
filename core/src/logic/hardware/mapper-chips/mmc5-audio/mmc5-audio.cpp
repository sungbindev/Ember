/*
 * ------------------------------------------------------------------------
 * 名称：mmc5-audio.cpp
 * 说明：MMC5 扩展音源的实现，行为见 mmc5-audio.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-31
 * ------------------------------------------------------------------------
 */

#include "logic/hardware/mapper-chips/mmc5-audio/mmc5-audio.hpp"

#include <array>
#include <cmath>

namespace ember::logic::hardware::mapper_chips {

namespace {

/**
 * 输出电平到主机采样的音量比：两个方波满幅（45+45）乘 14 再乘 0.0002 约 0.25，
 * 与主机 APU 两个方波满幅（约 0.26）等响；与真机的比例未核实。
 */
constexpr double VOLUME = 0.0028;

/** 长度计数器的重装表（与 APU 相同）。 */
constexpr std::array<std::uint8_t, 32> LENGTH_TABLE{10, 254, 20, 2,  40, 4,  80, 6,  160, 8,  60, 10, 14, 12, 26, 14,
                                                  12, 16,  24, 18, 48, 20, 96, 22, 192, 24, 72, 26, 16, 28, 32, 30};

/** 四种占空比的 8 步序列。 */
constexpr std::array<std::array<std::uint8_t, 8>, 4> DUTY_SEQUENCES{{{0, 1, 0, 0, 0, 0, 0, 0},
                                                                    {0, 1, 1, 0, 0, 0, 0, 0},
                                                                    {0, 1, 1, 1, 1, 0, 0, 0},
                                                                    {1, 0, 0, 1, 1, 1, 1, 1}}};

}  // namespace

void Mmc5Audio::Pulse::write(unsigned reg, std::uint8_t value) {
  switch (reg) {
    case 0:
      duty = value >> 6U;
      lengthHalt = (value & 0x20U) != 0;
      constantVolume = (value & 0x10U) != 0;
      volumePeriod = value & 0x0FU;
      break;
    case 1:
      /* 没有扫频单元。 */
      break;
    case 2:
      period = (period & 0x0700U) | value;
      break;
    default:
      period = (period & 0xFFU) | ((static_cast<std::uint16_t>(value) & 7U) << 8U);
      if (enabled) length = LENGTH_TABLE[value >> 3U];
      envelopeStart = true;
      dutyPos = 0;
      break;
  }
}

void Mmc5Audio::Pulse::clock() {
  if (timer == 0) {
    timer = period;
    dutyPos = static_cast<std::uint8_t>((dutyPos - 1U) & 7U);
  } else {
    --timer;
  }
}

void Mmc5Audio::Pulse::tickEnvelope() {
  if (envelopeStart) {
    envelopeStart = false;
    envelopeDecay = 15;
    envelopeDivider = volumePeriod;
  } else if (envelopeDivider == 0) {
    envelopeDivider = volumePeriod;
    if (envelopeDecay > 0) {
      --envelopeDecay;
    } else if (lengthHalt) {
      envelopeDecay = 15;
    }
  } else {
    --envelopeDivider;
  }
}

void Mmc5Audio::Pulse::tickLength() {
  if (!lengthHalt && length > 0) --length;
}

unsigned Mmc5Audio::Pulse::output() const {
  if (!enabled || length == 0) return 0;
  return DUTY_SEQUENCES[duty][dutyPos] * volume() * 3U;
}

Mmc5Audio::Mmc5Audio(const contracts::hardware::CircuitOptions& options)
    : audio_(options.scheduler, options.cpuClock, options.cpuFrequencyHz, options.sampleRate, VOLUME) {
  if (options.cpuFrequencyHz > 0) frameReload_ = static_cast<std::int32_t>(std::lround(options.cpuFrequencyHz / 240.0));
}

void Mmc5Audio::reset() {
  pulse1_ = Pulse{};
  pulse2_ = Pulse{};
  frameCounter_ = frameReload_;
  pcmReadMode_ = false;
  pcmIrqEnabled_ = false;
  pcmOutput_ = 0;
  audio_.reset();
}

void Mmc5Audio::step() {
  pulse1_.clock();
  pulse2_.clock();
  if (--frameCounter_ <= 0) {
    frameCounter_ = frameReload_;
    pulse1_.tickLength();
    pulse1_.tickEnvelope();
    pulse2_.tickLength();
    pulse2_.tickEnvelope();
  }
  audio_.setLevel(-static_cast<double>(pulse1_.output() + pulse2_.output() + pcmOutput_));
}

void Mmc5Audio::writeRegister(std::uint16_t address, std::uint8_t value) {
  audio_.catchUp([this] { step(); });
  if (address >= 0x5000 && address <= 0x5003) {
    pulse1_.write(address & 3U, value);
    return;
  }
  if (address >= 0x5004 && address <= 0x5007) {
    pulse2_.write(address & 3U, value);
    return;
  }
  switch (address) {
    case 0x5010:
      pcmReadMode_ = (value & 1U) != 0;
      pcmIrqEnabled_ = (value & 0x80U) != 0;
      break;
    case 0x5011:
      if (!pcmReadMode_ && value != 0) pcmOutput_ = value;
      break;
    case 0x5015:
      pulse1_.enabled = (value & 1U) != 0;
      if (!pulse1_.enabled) pulse1_.length = 0;
      pulse2_.enabled = (value & 2U) != 0;
      if (!pulse2_.enabled) pulse2_.length = 0;
      break;
    default:
      break;
  }
}

std::optional<std::uint8_t> Mmc5Audio::readRegister(std::uint16_t address) {
  audio_.catchUp([this] { step(); });
  switch (address) {
    case 0x5010:
      return 0;
    case 0x5015:
      return static_cast<std::uint8_t>((pulse1_.length > 0 ? 1U : 0U) | (pulse2_.length > 0 ? 2U : 0U));
    default:
      return std::nullopt;
  }
}

void Mmc5Audio::onCpuRead(std::uint16_t address, std::uint8_t value) {
  if (!pcmReadMode_ || (address & 0xC000U) != 0x8000U || value == 0) return;
  audio_.catchUp([this] { step(); });
  pcmOutput_ = value;
}

std::size_t Mmc5Audio::bankSize(contracts::hardware::BankSpace space, std::uint16_t) const { return space == contracts::hardware::BankSpace::Program ? 8U * 1024U : 1024U; }

unsigned Mmc5Audio::bank(contracts::hardware::BankSpace, std::uint16_t) const { return 0; }

void Mmc5Audio::catchUp() { audio_.catchUp([this] { step(); }); }

void Mmc5Audio::mixAudio(std::vector<float>& samples) {
  catchUp();
  audio_.mixInto(samples);
}

std::vector<contracts::hardware::CircuitStateField> Mmc5Audio::state() const {
  return {{"pulse1Volume", pulse1_.output(), "方波 1 现在的输出电平"},
          {"pulse2Volume", pulse2_.output(), "方波 2 现在的输出电平"},
          {"pcmOutput", pcmOutput_, "PCM 的输出字节"},
          {"pcmReadMode", pcmReadMode_ ? 1U : 0U, "PCM 是否读模式"}};
}

void Mmc5Audio::saveState(contracts::hardware::StateWriter& out) const {
  out.section(contracts::hardware::stateTag("M5AU"));
  audio_.saveState(out);
  const auto pulse = [&](const Pulse& p) {
    out.u8(p.duty);
    out.boolean(p.lengthHalt);
    out.boolean(p.constantVolume);
    out.u8(p.volumePeriod);
    out.u16(p.period);
    out.i32(p.timer);
    out.u8(p.dutyPos);
    out.u8(p.length);
    out.boolean(p.enabled);
    out.boolean(p.envelopeStart);
    out.u8(p.envelopeDivider);
    out.u8(p.envelopeDecay);
  };
  pulse(pulse1_);
  pulse(pulse2_);
  out.i32(frameCounter_);
  out.boolean(pcmReadMode_);
  out.boolean(pcmIrqEnabled_);
  out.u8(pcmOutput_);
}

void Mmc5Audio::loadState(contracts::hardware::StateReader& in) {
  in.section(contracts::hardware::stateTag("M5AU"));
  audio_.loadState(in);
  const auto pulse = [&](Pulse& p) {
    p.duty = in.u8();
    p.lengthHalt = in.boolean();
    p.constantVolume = in.boolean();
    p.volumePeriod = in.u8();
    p.period = in.u16();
    p.timer = in.i32();
    p.dutyPos = in.u8();
    p.length = in.u8();
    p.enabled = in.boolean();
    p.envelopeStart = in.boolean();
    p.envelopeDivider = in.u8();
    p.envelopeDecay = in.u8();
    if (p.duty > 3 || p.dutyPos > 7 || p.volumePeriod > 15 || p.envelopeDecay > 15) {
      throw contracts::hardware::StateReader::corrupt("MMC5 音源的声道状态超出范围");
    }
  };
  pulse(pulse1_);
  pulse(pulse2_);
  frameCounter_ = in.i32();
  pcmReadMode_ = in.boolean();
  pcmIrqEnabled_ = in.boolean();
  pcmOutput_ = in.u8();
}

}  // namespace ember::logic::hardware::mapper_chips