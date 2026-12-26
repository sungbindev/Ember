/*
 * ------------------------------------------------------------------------
 * 名称：line-modem.cpp
 * 说明：调制解调器线路一侧的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：spandsp 的头文件只在这个文件里使用；V.22bis 的 get_bit 与 put_bit 经异步成帧（8N1）接字节队列。
 * ------------------------------------------------------------------------
 */

#include "logic/hardware/modem-hayes/line-modem.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#define __inline__ inline
#include <spandsp/telephony.h>
#include <spandsp/logging.h>
#include <spandsp/complex.h>
#include <spandsp/async.h>
#include <spandsp/power_meter.h>
#include <spandsp/super_tone_rx.h>
#include <spandsp/v29rx.h>
#include <spandsp/dtmf.h>
#include <spandsp/modem_connect_tones.h>
#include <spandsp/v22bis.h>

namespace ember::logic::hardware {

namespace {

/** 呼叫进度音的频率（国内电话网）。 */
constexpr double PROGRESS_TONE_HZ = 450.0;
/** 一个判定块的采样数（20 毫秒）。 */
constexpr unsigned BLOCK_SAMPLES = 160;
/** 判定块里有信号的最低均方值（约 -40 dBm0）。 */
constexpr double MIN_MEAN_SQUARE = 100000.0;
/** 450 Hz 占块内能量的最低比例。 */
constexpr double MIN_TONE_FRACTION = 0.5;
/** 连续出现这么多块（1.2 秒）算拨号音。 */
constexpr unsigned DIAL_BLOCKS = 60;
/** 忙音的一次响或停的长度范围（块）。 */
constexpr unsigned BUSY_MIN = 15;
constexpr unsigned BUSY_MAX = 25;
/** 回铃音一次响的长度范围（块）。 */
constexpr unsigned RINGBACK_MIN = 45;
constexpr unsigned RINGBACK_MAX = 55;
/** 静默这么多块（6 秒）后忘记呼叫进度音。 */
constexpr unsigned FORGET_BLOCKS = 300;
/** 数据信号的发送电平（dBm0）。 */
constexpr float DATA_POWER_DBM0 = -13.0F;

}  // namespace

/** spandsp 的状态与回调。 */
struct LineModem::Impl {
  LineModem& owner;
  v22bis_state_t* v22bis{nullptr};
  async_tx_state_t* asyncTx{nullptr};
  async_rx_state_t* asyncRx{nullptr};
  dtmf_tx_state_t* dtmfTx{nullptr};
  dtmf_rx_state_t* dtmfRx{nullptr};
  modem_connect_tones_tx_state_t* ansTx{nullptr};
  modem_connect_tones_rx_state_t* ansRx{nullptr};

  explicit Impl(LineModem& modem) : owner(modem) {
    dtmfTx = dtmf_tx_init(nullptr, nullptr, nullptr);
    dtmfRx = dtmf_rx_init(nullptr, onDigits, this);
    ansTx = modem_connect_tones_tx_init(nullptr, MODEM_CONNECT_TONES_ANS);
    ansRx = modem_connect_tones_rx_init(nullptr, MODEM_CONNECT_TONES_ANS, onTone, this);
  }

  ~Impl() {
    freeData();
    dtmf_tx_free(dtmfTx);
    dtmf_rx_free(dtmfRx);
    modem_connect_tones_tx_free(ansTx);
    modem_connect_tones_rx_free(ansRx);
  }

  void freeData() {
    if (v22bis != nullptr) v22bis_free(v22bis);
    if (asyncTx != nullptr) async_tx_free(asyncTx);
    if (asyncRx != nullptr) async_rx_free(asyncRx);
    v22bis = nullptr;
    asyncTx = nullptr;
    asyncRx = nullptr;
  }

  static void onDigits(void* user, const char* digits, int length) {
    auto* self = static_cast<Impl*>(user);
    for (int index = 0; index < length; ++index) self->owner.digits_.push_back(digits[index]);
  }

  static void onTone(void* user, int code, int /*level*/, int /*delay*/) {
    auto* self = static_cast<Impl*>(user);
    const bool present = code == MODEM_CONNECT_TONES_ANS;
    if (self->owner.answerToneHeard_ && !present) self->owner.answerToneEnded_ = true;
    self->owner.answerToneHeard_ = present;
  }

  /** 异步成帧向 V.22bis 要下一个字节：队列空时返回空闲。 */
  static int getByte(void* user) {
    auto* self = static_cast<Impl*>(user);
    if (self->owner.txQueue_.empty()) return SIG_STATUS_LINK_IDLE;
    const int byte = self->owner.txQueue_.front();
    self->owner.txQueue_.pop_front();
    return byte;
  }

  /** 异步成帧收到一个字节（负数是状态，忽略）。 */
  static void putByte(void* user, int byte) {
    auto* self = static_cast<Impl*>(user);
    if (byte < 0) return;
    if (self->owner.rxQueue_.size() < 4096) self->owner.rxQueue_.push_back(static_cast<std::uint8_t>(byte));
  }

  static int getBit(void* user) { return async_tx_get_bit(static_cast<Impl*>(user)->asyncTx); }

  static void putBit(void* user, int bit) { async_rx_put_bit(static_cast<Impl*>(user)->asyncRx, bit); }

  static void onStatus(void* user, int status) {
    auto* self = static_cast<Impl*>(user);
    LineModem& modem = self->owner;
    switch (status) {
      case SIG_STATUS_TRAINING_IN_PROGRESS:
        if (modem.dataState_ == DataState::Off) modem.dataState_ = DataState::Training;
        break;
      case SIG_STATUS_TRAINING_SUCCEEDED:
        modem.dataState_ = DataState::Connected;
        modem.dataRate_ = static_cast<unsigned>(v22bis_get_current_bit_rate(self->v22bis));
        break;
      case SIG_STATUS_TRAINING_FAILED:
        modem.trainingFailed_ = true;
        break;
      case SIG_STATUS_CARRIER_DOWN:
        if (modem.dataState_ == DataState::Connected) modem.carrierLost_ = true;
        break;
      default:
        break;
    }
  }
};

LineModem::LineModem() : impl_(std::make_unique<Impl>(*this)) {}

LineModem::~LineModem() = default;

void LineModem::resetDetectors() {
  tone_ = Tone::None;
  progress_ = Progress{};
  answerToneHeard_ = false;
  answerToneEnded_ = false;
  digits_.clear();
  modem_connect_tones_rx_free(impl_->ansRx);
  impl_->ansRx = modem_connect_tones_rx_init(nullptr, MODEM_CONNECT_TONES_ANS, Impl::onTone, impl_.get());
}

void LineModem::sendDtmf(std::string_view digits) {
  if (digits.empty()) return;
  dtmf_tx_put(impl_->dtmfTx, digits.data(), static_cast<int>(digits.size()));
  dtmfPending_ = true;
}

void LineModem::setAnswerTone(bool on) {
  if (on == answerToneOn_) return;
  answerToneOn_ = on;
  if (on) {
    modem_connect_tones_tx_free(impl_->ansTx);
    impl_->ansTx = modem_connect_tones_tx_init(nullptr, MODEM_CONNECT_TONES_ANS);
  }
}

bool LineModem::takeAnswerToneEnded() {
  const bool ended = answerToneEnded_;
  answerToneEnded_ = false;
  return ended;
}

bool LineModem::takeDigit(char& digit) {
  if (digits_.empty()) return false;
  digit = digits_.front();
  digits_.pop_front();
  return true;
}

void LineModem::startData(bool originate) {
  stopData();
  carrierLost_ = false;
  trainingFailed_ = false;
  dataRate_ = 0;
  dataState_ = DataState::Off;
  impl_->asyncTx = async_tx_init(nullptr, 8, ASYNC_PARITY_NONE, 1, false, Impl::getByte, impl_.get());
  impl_->asyncRx = async_rx_init(nullptr, 8, ASYNC_PARITY_NONE, 1, false, Impl::putByte, impl_.get());
  impl_->v22bis = v22bis_init(nullptr, 2400, V22BIS_GUARD_TONE_NONE, originate, Impl::getBit, impl_.get(), Impl::putBit, impl_.get());
  v22bis_set_modem_status_handler(impl_->v22bis, Impl::onStatus, impl_.get());
  v22bis_tx_power(impl_->v22bis, DATA_POWER_DBM0);
}

void LineModem::stopData() {
  impl_->freeData();
  dataState_ = DataState::Off;
  dataRate_ = 0;
}

std::size_t LineModem::txSpace() const { return TX_CAPACITY - std::min(TX_CAPACITY, txQueue_.size()); }

bool LineModem::writeByte(std::uint8_t byte) {
  if (txQueue_.size() >= TX_CAPACITY) return false;
  txQueue_.push_back(byte);
  return true;
}

bool LineModem::readByte(std::uint8_t& byte) {
  if (rxQueue_.empty()) return false;
  byte = rxQueue_.front();
  rxQueue_.pop_front();
  return true;
}

void LineModem::analyzeBlock(const std::int16_t* samples) {
  const double coefficient = 2.0 * std::cos(2.0 * 3.14159265358979323846 * PROGRESS_TONE_HZ / static_cast<double>(SAMPLE_RATE));
  double previous = 0.0;
  double beforePrevious = 0.0;
  double energy = 0.0;
  for (unsigned index = 0; index < BLOCK_SAMPLES; ++index) {
    const double current = samples[index] + coefficient * previous - beforePrevious;
    beforePrevious = previous;
    previous = current;
    energy += static_cast<double>(samples[index]) * samples[index];
  }
  const double power = previous * previous + beforePrevious * beforePrevious - coefficient * previous * beforePrevious;
  const bool on = energy > MIN_MEAN_SQUARE * BLOCK_SAMPLES && 2.0 * power / (BLOCK_SAMPLES * energy) > MIN_TONE_FRACTION;

  Progress& p = progress_;
  if (on) {
    if (p.onRun == 0) {
      /* 一次新的响开始：与上一次的响、停都在忙音的范围内就是忙音的节拍。 */
      const bool cadence = p.lastOn >= BUSY_MIN && p.lastOn <= BUSY_MAX && p.offRun >= BUSY_MIN && p.offRun <= BUSY_MAX;
      p.busyBursts = cadence ? p.busyBursts + 1 : 0;
      if (p.busyBursts >= 1) tone_ = Tone::Busy;
      p.offRun = 0;
    }
    ++p.onRun;
    if (p.onRun >= DIAL_BLOCKS) tone_ = Tone::Dial;
    return;
  }
  if (p.onRun > 0) {
    p.lastOn = p.onRun;
    p.onRun = 0;
    p.offRun = 0;
    if (p.lastOn >= RINGBACK_MIN && p.lastOn <= RINGBACK_MAX) tone_ = Tone::Ringback;
    else if (p.lastOn >= DIAL_BLOCKS) tone_ = Tone::None;
  }
  ++p.offRun;
  if (p.offRun >= FORGET_BLOCKS) {
    tone_ = Tone::None;
    p.busyBursts = 0;
    p.lastOn = 0;
  }
}

void LineModem::process(std::span<const std::int16_t> in, std::span<std::int16_t> out) {
  const std::size_t count = std::min(in.size(), out.size());
  if (count == 0) return;
  std::fill(out.begin(), out.begin() + static_cast<std::ptrdiff_t>(count), std::int16_t{0});
  if (impl_->v22bis != nullptr) {
    v22bis_rx(impl_->v22bis, in.data(), static_cast<int>(count));
    /* 握手结束前发送器可能给出少于要求的采样，其余保持静音。 */
    v22bis_tx(impl_->v22bis, out.data(), static_cast<int>(count));
    return;
  }

  std::size_t done = 0;
  while (done < count) {
    const std::size_t room = BLOCK_SAMPLES - progress_.filled;
    const std::size_t take = std::min(room, count - done);
    std::memcpy(progress_.block + progress_.filled, in.data() + done, take * sizeof(std::int16_t));
    progress_.filled += static_cast<unsigned>(take);
    done += take;
    if (progress_.filled == BLOCK_SAMPLES) {
      analyzeBlock(progress_.block);
      progress_.filled = 0;
    }
  }
  dtmf_rx(impl_->dtmfRx, in.data(), static_cast<int>(count));
  modem_connect_tones_rx(impl_->ansRx, in.data(), static_cast<int>(count));

  if (dtmfPending_) {
    const int produced = dtmf_tx(impl_->dtmfTx, out.data(), static_cast<int>(count));
    if (produced < static_cast<int>(count)) dtmfPending_ = false;
  } else if (answerToneOn_) {
    modem_connect_tones_tx(impl_->ansTx, out.data(), static_cast<int>(count));
  }
}

}  // namespace ember::logic::hardware
