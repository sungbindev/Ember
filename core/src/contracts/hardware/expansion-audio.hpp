/*
 * ------------------------------------------------------------------------
 * 名称：expansion-audio.hpp
 * 说明：硬件契约：卡带扩展音源的采样管线。音源电路按 CPU 周期推进声道，
 *       电平变化经带限降采样器变成固定采样率的单声道采样，混音时叠加进主机的采样。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-30
 * 备注：电路在写寄存器与混音时先 catchUp 到主时钟的现在（逐周期调用电路给的步进函数），
 *       所以寄存器写入落在正确的周期上；没有调度器或 CPU 频率时管线关闭（不产生采样，
 *       声道状态仍按写入变化）。音量比是芯片输出电平到主机采样（-1 到 1）的系数。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>
#include <vector>

#include "contracts/hardware/scheduler.hpp"
#include "contracts/hardware/state-stream.hpp"
#include "shared/audio/band-limited-sampler.hpp"

namespace ember::contracts::hardware {

/** 扩展音源的采样管线（不含声道逻辑）。 */
class ExpansionAudio {
 public:
  ExpansionAudio(Scheduler* clock, ClockDomain domain, double cpuFrequencyHz, unsigned sampleRate, double volume)
      : clock_(clock), domain_(domain), volume_(volume) {
    if (clock_ != nullptr && cpuFrequencyHz > static_cast<double>(sampleRate)) sampler_.emplace(cpuFrequencyHz, sampleRate);
  }

  /** 上电：时间起点回到现在，电平归零。 */
  void reset() {
    cycles_ = now();
    level_ = 0;
    pending_.clear();
    if (sampler_) sampler_->reset(cycles_);
  }

  /** 现在的 CPU 周期数（自上电起）；没有调度器时为 0。 */
  [[nodiscard]] std::int64_t now() const { return clock_ != nullptr ? static_cast<std::int64_t>(domain_.toCycles(clock_->now())) : 0; }

  /** 已推进到的 CPU 周期。 */
  [[nodiscard]] std::int64_t cycles() const { return cycles_; }

  /** 追赶到现在：每个周期调用一次 step（电路在其中推进声道并按需 setLevel），再把定型的采样取出。 */
  template <typename Step>
  void catchUp(Step&& step) {
    const std::int64_t target = now();
    while (cycles_ < target) {
      ++cycles_;
      step();
    }
    if (sampler_) sampler_->advance(cycles_, pending_);
  }

  /** 当前混音电平变化（原始电平，乘音量比后进采样器）。 */
  void setLevel(double level) {
    if (level == level_) return;
    if (sampler_) sampler_->addDelta(cycles_, (level - level_) * volume_);
    level_ = level;
  }

  /** 把自上次混音以来的采样叠加进主机的采样（按较短的一方对齐），然后清空。 */
  void mixInto(std::vector<float>& samples) {
    const std::size_t count = std::min(samples.size(), pending_.size());
    for (std::size_t index = 0; index < count; ++index) samples[index] += pending_[index];
    pending_.clear();
  }

  /** 存档：周期计数、电平与采样器状态；还没混走的采样不存。 */
  void saveState(StateWriter& out) const {
    out.i64(cycles_);
    out.f64(level_);
    out.boolean(sampler_.has_value());
    if (sampler_) {
      const shared::BandLimitedSampler::State state = sampler_->state();
      for (const double value : state.ring) out.f64(value);
      out.i64(state.emitted);
      out.f64(state.integral);
      out.f64(state.previousInput);
      out.f64(state.previousOutput);
    }
  }

  void loadState(StateReader& in) {
    cycles_ = in.i64();
    level_ = in.f64();
    const bool hasSampler = in.boolean();
    if (hasSampler != sampler_.has_value()) throw StateReader::corrupt("音源的采样器与存档不同");
    if (sampler_) {
      shared::BandLimitedSampler::State state{};
      for (double& value : state.ring) value = in.f64();
      state.emitted = in.i64();
      state.integral = in.f64();
      state.previousInput = in.f64();
      state.previousOutput = in.f64();
      sampler_->setState(state);
    }
    pending_.clear();
  }

 private:
  Scheduler* clock_{nullptr};
  ClockDomain domain_{1};
  double volume_{0};
  std::optional<shared::BandLimitedSampler> sampler_;
  std::int64_t cycles_{0};
  double level_{0};
  std::vector<float> pending_;
};

}  // namespace ember::contracts::hardware