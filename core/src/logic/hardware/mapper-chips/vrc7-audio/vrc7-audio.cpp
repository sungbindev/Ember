/*
 * ------------------------------------------------------------------------
 * 名称：vrc7-audio.cpp
 * 说明：VRC7 扩展音源的实现，行为见 vrc7-audio.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-30
 * ------------------------------------------------------------------------
 */

#include "logic/hardware/mapper-chips/vrc7-audio/vrc7-audio.hpp"

#include <emu2413.h>

namespace ember::logic::hardware::mapper_chips {

namespace {

/** 合成器每秒产出的采样数（OPLL 时钟的 1/72）。 */
constexpr std::uint32_t OPLL_SAMPLE_RATE = 49716;
/** 合成器的内部时钟（赫兹）。 */
constexpr std::uint32_t OPLL_CLOCK_RATE = OPLL_SAMPLE_RATE * 72;
/** 输出电平到主机采样的音量比：6 个声道满幅之和约 12288，对应约 0.5 的采样幅度（与真机的比例未核实）。 */
constexpr double VOLUME = 0.00004;

}  // namespace

void Vrc7Audio::OpllDeleter::operator()(__OPLL* opll) const { OPLL_delete(opll); }

Vrc7Audio::Vrc7Audio(const contracts::hardware::CircuitOptions& options)
    : audio_(options.scheduler, options.cpuClock, options.cpuFrequencyHz, options.sampleRate, VOLUME),
      opll_(OPLL_new(OPLL_CLOCK_RATE, OPLL_SAMPLE_RATE)),
      samplesPerCycle_(options.cpuFrequencyHz / static_cast<double>(OPLL_SAMPLE_RATE)) {
  OPLL_setChipType(opll_.get(), 1);
  OPLL_resetPatch(opll_.get(), 1);
}

Vrc7Audio::~Vrc7Audio() = default;

void Vrc7Audio::reset() {
  OPLL_reset(opll_.get());
  currentReg_ = 0;
  lastOutput_ = 0;
  muted_ = false;
  sampleClock_ = 0;
  audio_.reset();
}

void Vrc7Audio::step() {
  sampleClock_ += samplesPerCycle_;
  while (sampleClock_ >= 1) {
    sampleClock_ -= 1;
    lastOutput_ = OPLL_calc(opll_.get());
  }
  if (!muted_) audio_.setLevel(lastOutput_);
}

void Vrc7Audio::writeRegister(std::uint16_t address, std::uint8_t value) {
  audio_.catchUp([this] { step(); });
  switch (address & 0xF030U) {
    case 0x9010:
      if (!muted_) currentReg_ = value;
      break;
    case 0x9030:
      if (!muted_) OPLL_writeReg(opll_.get(), currentReg_, value);
      break;
    case 0xE000:
      muted_ = (value & 0x40U) != 0;
      break;
    default:
      break;
  }
}

std::size_t Vrc7Audio::bankSize(contracts::hardware::BankSpace space, std::uint16_t) const { return space == contracts::hardware::BankSpace::Program ? 8U * 1024U : 1024U; }

unsigned Vrc7Audio::bank(contracts::hardware::BankSpace, std::uint16_t) const { return 0; }

void Vrc7Audio::catchUp() { audio_.catchUp([this] { step(); }); }

void Vrc7Audio::mixAudio(std::vector<float>& samples) {
  catchUp();
  audio_.mixInto(samples);
}

std::vector<contracts::hardware::CircuitStateField> Vrc7Audio::state() const {
  return {{"currentReg", currentReg_, "选中的音源寄存器号"},
          {"muted", muted_ ? 1U : 0U, "是否静音"},
          {"output", static_cast<std::uint32_t>(static_cast<std::int32_t>(lastOutput_)), "合成器最近的输出电平"}};
}

void Vrc7Audio::saveState(contracts::hardware::StateWriter& out) const {
  out.section(contracts::hardware::stateTag("VRC7"));
  audio_.saveState(out);
  out.u8(currentReg_);
  out.boolean(muted_);
  out.f64(sampleClock_);
  out.i32(lastOutput_);
  const OPLL& opll = *opll_;
  out.u32(opll.adr);
  out.bytes({opll.reg, 0x40});
  out.u8(opll.test_flag);
  out.u32(opll.slot_key_status);
  out.u8(opll.rhythm_mode);
  out.u32(opll.eg_counter);
  out.u32(opll.pm_phase);
  out.i32(opll.am_phase);
  out.u8(opll.lfo_am);
  out.u32(opll.noise);
  out.u8(opll.short_noise);
  for (const std::int32_t number : opll.patch_number) out.i32(number);
  for (const OPLL_SLOT& slot : opll.slot) {
    out.u8(slot.number);
    out.u8(slot.type);
    out.i32(slot.output[0]);
    out.i32(slot.output[1]);
    out.u32(slot.pg_phase);
    out.u32(slot.pg_out);
    out.u8(slot.pg_keep);
    out.u16(slot.blk_fnum);
    out.u16(slot.fnum);
    out.u8(slot.blk);
    out.u8(slot.eg_state);
    out.i32(slot.volume);
    out.u8(slot.key_flag);
    out.u8(slot.sus_flag);
    out.u16(slot.tll);
    out.u8(slot.rks);
    out.u8(slot.eg_rate_h);
    out.u8(slot.eg_rate_l);
    out.u32(slot.eg_shift);
    out.u32(slot.eg_out);
    out.u32(slot.update_requests);
  }
  const auto patch = [&](const OPLL_PATCH& p) {
    out.u32(p.TL);
    out.u32(p.FB);
    out.u32(p.EG);
    out.u32(p.ML);
    out.u32(p.AR);
    out.u32(p.DR);
    out.u32(p.SL);
    out.u32(p.RR);
    out.u32(p.KR);
    out.u32(p.KL);
    out.u32(p.AM);
    out.u32(p.PM);
    out.u32(p.WS);
  };
  patch(opll.patch[0]);
  patch(opll.patch[1]);
  for (const std::int16_t value : opll.ch_out) out.u16(static_cast<std::uint16_t>(value));
  for (const std::int16_t value : opll.mix_out) out.u16(static_cast<std::uint16_t>(value));
}

void Vrc7Audio::loadState(contracts::hardware::StateReader& in) {
  in.section(contracts::hardware::stateTag("VRC7"));
  audio_.loadState(in);
  currentReg_ = in.u8();
  muted_ = in.boolean();
  sampleClock_ = in.f64();
  lastOutput_ = static_cast<std::int16_t>(in.i32());
  OPLL& opll = *opll_;
  opll.adr = in.u32();
  in.bytes({opll.reg, 0x40});
  opll.test_flag = in.u8();
  opll.slot_key_status = in.u32();
  opll.rhythm_mode = in.u8();
  opll.eg_counter = in.u32();
  opll.pm_phase = in.u32();
  opll.am_phase = in.i32();
  opll.lfo_am = in.u8();
  opll.noise = in.u32();
  opll.short_noise = in.u8();
  for (std::int32_t& number : opll.patch_number) {
    number = in.i32();
    if (number < 0 || number > 18) throw contracts::hardware::StateReader::corrupt("VRC7 音源的乐器号超出范围");
  }
  for (OPLL_SLOT& slot : opll.slot) {
    slot.number = in.u8();
    slot.type = in.u8();
    slot.output[0] = in.i32();
    slot.output[1] = in.i32();
    slot.pg_phase = in.u32();
    slot.pg_out = in.u32();
    slot.pg_keep = in.u8();
    slot.blk_fnum = in.u16();
    slot.fnum = in.u16();
    slot.blk = in.u8();
    slot.eg_state = in.u8();
    slot.volume = in.i32();
    slot.key_flag = in.u8();
    slot.sus_flag = in.u8();
    slot.tll = in.u16();
    slot.rks = in.u8();
    slot.eg_rate_h = in.u8();
    slot.eg_rate_l = in.u8();
    slot.eg_shift = in.u32();
    slot.eg_out = in.u32();
    slot.update_requests = in.u32();
    if (slot.eg_state > 5) throw contracts::hardware::StateReader::corrupt("VRC7 音源的包络状态超出范围");
  }
  const auto patch = [&](OPLL_PATCH& p) {
    p.TL = in.u32();
    p.FB = in.u32();
    p.EG = in.u32();
    p.ML = in.u32();
    p.AR = in.u32();
    p.DR = in.u32();
    p.SL = in.u32();
    p.RR = in.u32();
    p.KR = in.u32();
    p.KL = in.u32();
    p.AM = in.u32();
    p.PM = in.u32();
    p.WS = in.u32();
  };
  patch(opll.patch[0]);
  patch(opll.patch[1]);
  for (std::int16_t& value : opll.ch_out) value = static_cast<std::int16_t>(in.u16());
  for (std::int16_t& value : opll.mix_out) value = static_cast<std::int16_t>(in.u16());
  OPLL_forceRefresh(&opll);
}

}  // namespace ember::logic::hardware::mapper_chips