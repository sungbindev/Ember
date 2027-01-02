/*
 * ------------------------------------------------------------------------
 * 名称：vrc6-audio.cpp
 * 说明：VRC6 扩展音源的实现，行为见 vrc6-audio.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-30
 * ------------------------------------------------------------------------
 */

#include "logic/hardware/mapper-chips/vrc6-audio/vrc6-audio.hpp"

namespace ember::logic::hardware::mapper_chips {

namespace {

/** 输出电平到主机采样的音量比：三个声道满幅之和约 61，对应约 0.5 的采样幅度（与真机的比例未核实）。 */
constexpr double VOLUME = 0.008;

}  // namespace

void Vrc6Audio::Pulse::clock(unsigned shift) {
  if (!enabled) return;
  if (--timer == 0) {
    step = (step + 1) & 0x0FU;
    timer = (frequency >> shift) + 1;
  }
}

unsigned Vrc6Audio::Pulse::output() const {
  if (!enabled) return 0;
  if (ignoreDuty) return volume;
  return step <= duty ? volume : 0;
}

Vrc6Audio::Vrc6Audio(const contracts::hardware::CircuitOptions& options)
    : audio_(options.scheduler, options.cpuClock, options.cpuFrequencyHz, options.sampleRate, VOLUME) {}

void Vrc6Audio::reset() {
  pulse1_ = Pulse{};
  pulse2_ = Pulse{};
  saw_ = decltype(saw_){};
  shift_ = 0;
  halt_ = false;
  audio_.reset();
}

void Vrc6Audio::step() {
  if (!halt_) {
    pulse1_.clock(shift_);
    pulse2_.clock(shift_);
    if (saw_.enabled) {
      if (--saw_.timer == 0) {
        saw_.step = (saw_.step + 1) % 14;
        saw_.timer = (saw_.frequency >> shift_) + 1;
        if (saw_.step == 0) {
          saw_.accumulator = 0;
        } else if ((saw_.step & 1U) == 0) {
          saw_.accumulator += saw_.rate;
        }
      }
    }
  }
  const unsigned sawOutput = saw_.enabled ? (saw_.accumulator >> 3) : 0;
  audio_.setLevel(pulse1_.output() + pulse2_.output() + sawOutput);
}

void Vrc6Audio::writeRegister(std::uint16_t address, std::uint8_t value) {
  audio_.catchUp([this] { step(); });
  const auto pulseWrite = [](Pulse& pulse, std::uint16_t addr, std::uint8_t data) {
    switch (addr & 3U) {
      case 0:
        pulse.volume = data & 0x0FU;
        pulse.duty = (data >> 4) & 7U;
        pulse.ignoreDuty = (data & 0x80U) != 0;
        break;
      case 1:
        pulse.frequency = (pulse.frequency & 0x0F00U) | data;
        break;
      default:
        pulse.frequency = (pulse.frequency & 0xFFU) | ((data & 0x0FU) << 8);
        pulse.enabled = (data & 0x80U) != 0;
        if (!pulse.enabled) pulse.step = 0;
        break;
    }
  };
  switch (address & 0xF003U) {
    case 0x9000:
    case 0x9001:
    case 0x9002:
      pulseWrite(pulse1_, address, value);
      break;
    case 0x9003:
      halt_ = (value & 1U) != 0;
      shift_ = (value & 4U) != 0 ? 8 : ((value & 2U) != 0 ? 4 : 0);
      break;
    case 0xA000:
    case 0xA001:
    case 0xA002:
      pulseWrite(pulse2_, address, value);
      break;
    case 0xB000:
      saw_.rate = value & 0x3FU;
      break;
    case 0xB001:
      saw_.frequency = (saw_.frequency & 0x0F00U) | value;
      break;
    case 0xB002:
      saw_.frequency = (saw_.frequency & 0xFFU) | ((value & 0x0FU) << 8);
      saw_.enabled = (value & 0x80U) != 0;
      if (!saw_.enabled) {
        saw_.accumulator = 0;
        saw_.step = 0;
      }
      break;
    default:
      break;
  }
}

std::size_t Vrc6Audio::bankSize(contracts::hardware::BankSpace space, std::uint16_t) const { return space == contracts::hardware::BankSpace::Program ? 8U * 1024U : 1024U; }

unsigned Vrc6Audio::bank(contracts::hardware::BankSpace, std::uint16_t) const { return 0; }

void Vrc6Audio::catchUp() { audio_.catchUp([this] { step(); }); }

void Vrc6Audio::mixAudio(std::vector<float>& samples) {
  catchUp();
  audio_.mixInto(samples);
}

std::vector<contracts::hardware::CircuitStateField> Vrc6Audio::state() const {
  return {{"halt", halt_ ? 1U : 0U, "声道是否暂停"},
          {"pulse1Volume", pulse1_.output(), "方波 1 现在的输出电平"},
          {"pulse2Volume", pulse2_.output(), "方波 2 现在的输出电平"},
          {"sawVolume", saw_.enabled ? (saw_.accumulator >> 3) : 0U, "锯齿波现在的输出电平"}};
}

void Vrc6Audio::saveState(contracts::hardware::StateWriter& out) const {
  out.section(contracts::hardware::stateTag("VRC6"));
  audio_.saveState(out);
  const auto pulse = [&](const Pulse& p) {
    out.u8(p.volume);
    out.u8(p.duty);
    out.boolean(p.ignoreDuty);
    out.u16(p.frequency);
    out.boolean(p.enabled);
    out.i32(p.timer);
    out.u8(p.step);
  };
  pulse(pulse1_);
  pulse(pulse2_);
  out.u8(saw_.rate);
  out.u8(saw_.accumulator);
  out.u16(saw_.frequency);
  out.boolean(saw_.enabled);
  out.i32(saw_.timer);
  out.u8(saw_.step);
  out.u8(static_cast<std::uint8_t>(shift_));
  out.boolean(halt_);
}

void Vrc6Audio::loadState(contracts::hardware::StateReader& in) {
  in.section(contracts::hardware::stateTag("VRC6"));
  audio_.loadState(in);
  const auto pulse = [&](Pulse& p) {
    p.volume = in.u8();
    p.duty = in.u8();
    p.ignoreDuty = in.boolean();
    p.frequency = in.u16();
    p.enabled = in.boolean();
    p.timer = in.i32();
    p.step = in.u8();
  };
  pulse(pulse1_);
  pulse(pulse2_);
  saw_.rate = in.u8();
  saw_.accumulator = in.u8();
  saw_.frequency = in.u16();
  saw_.enabled = in.boolean();
  saw_.timer = in.i32();
  saw_.step = in.u8();
  shift_ = in.u8();
  halt_ = in.boolean();
  if (shift_ > 8 || saw_.step >= 14) throw contracts::hardware::StateReader::corrupt("VRC6 音源的状态超出范围");
}

}  // namespace ember::logic::hardware::mapper_chips