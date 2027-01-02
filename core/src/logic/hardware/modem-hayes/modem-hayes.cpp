/*
 * ------------------------------------------------------------------------
 * 名称：modem-hayes.cpp
 * 说明：Hayes 命令集调制解调器的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：规则见 modem-hayes.hpp。
 * ------------------------------------------------------------------------
 */

#include "logic/hardware/modem-hayes/modem-hayes.hpp"

#include <algorithm>
#include <cctype>

namespace ember::logic::hardware {

namespace {

/** 回给机器的字节队列的上限。 */
constexpr std::size_t TO_DTE_LIMIT = 4096;
/** 命令行的最大长度。 */
constexpr std::size_t COMMAND_LIMIT = 80;
/** 一次 run 处理的采样数上限（20 毫秒）。 */
constexpr std::size_t BLOCK = 160;
/** 应答音的长度（采样，2.1 秒）与之后的停顿（75 毫秒）。 */
constexpr std::uint64_t ANSWER_TONE_SAMPLES = 16800;
constexpr std::uint64_t ANSWER_GAP_SAMPLES = 600;
/** 握手的时限（30 秒）与握手成功后的等待（0.8 秒）。 */
constexpr unsigned TRAINING_SECONDS = 30;
constexpr std::uint64_t SETTLE_SAMPLES = 6400;
/** 没有电话线时摘机到回 NO CARRIER 的时间（1 秒）。 */
constexpr unsigned NO_LINE_SECONDS = 1;
/** 脉冲拨号：断开 60 毫秒、接通 40 毫秒、两个数字之间 700 毫秒。 */
constexpr std::uint64_t PULSE_BREAK_SAMPLES = 480;
constexpr std::uint64_t PULSE_MAKE_SAMPLES = 320;
constexpr std::uint64_t PULSE_GAP_SAMPLES = 5600;
/** 扬声器缓冲的上限（采样）。 */
constexpr std::size_t SPEAKER_LIMIT = 16000;
/** 寄存器编号。 */
constexpr unsigned S_AUTO_ANSWER = 0;
constexpr unsigned S_ESCAPE = 2;
constexpr unsigned S_CR = 3;
constexpr unsigned S_LF = 4;
constexpr unsigned S_BACKSPACE = 5;
constexpr unsigned S_DIAL_TONE_WAIT = 6;
constexpr unsigned S_CARRIER_WAIT = 7;
constexpr unsigned S_PAUSE = 8;
constexpr unsigned S_CARRIER_LOSS = 10;
constexpr unsigned S_GUARD = 12;

/** 读一个十进制数，没有数字时是 0。 */
unsigned readNumber(const std::string& text, std::size_t& index) {
  unsigned value = 0;
  while (index < text.size() && std::isdigit(static_cast<unsigned char>(text[index])) != 0) value = value * 10 + static_cast<unsigned>(text[index++] - '0');
  return value;
}

}  // namespace

ModemHayes::ModemHayes(contracts::hardware::PhoneLine& line) : line_(line) { factoryDefaults(); }

void ModemHayes::factoryDefaults() {
  registers_.fill(0);
  registers_[S_ESCAPE] = '+';
  registers_[S_CR] = 13;
  registers_[S_LF] = 10;
  registers_[S_BACKSPACE] = 8;
  registers_[S_DIAL_TONE_WAIT] = 2;
  registers_[S_CARRIER_WAIT] = 50;
  registers_[S_PAUSE] = 2;
  registers_[9] = 6;
  registers_[S_CARRIER_LOSS] = 14;
  registers_[11] = 95;
  registers_[S_GUARD] = 50;
  echo_ = false;
  verbose_ = true;
  quiet_ = false;
  x_ = 4;
  w_ = 0;
  speakerMode_ = 1;
}

void ModemHayes::reset() {
  hangUp();
  factoryDefaults();
  toDte_.clear();
  command_.clear();
  speaker_.clear();
  ringing_ = false;
  rings_ = 0;
}

void ModemHayes::saveState(contracts::hardware::StateWriter& out) const {
  out.section(contracts::hardware::stateTag("MDMH"));
  out.bytes(registers_);
  out.boolean(echo_);
  out.boolean(verbose_);
  out.boolean(quiet_);
  out.u32(x_);
  out.u32(w_);
  out.u32(speakerMode_);
  out.text(dialed_);
}

void ModemHayes::loadState(contracts::hardware::StateReader& in) {
  in.section(contracts::hardware::stateTag("MDMH"));
  reset();
  in.bytes(registers_);
  echo_ = in.boolean();
  verbose_ = in.boolean();
  quiet_ = in.boolean();
  x_ = in.u32();
  w_ = in.u32();
  speakerMode_ = in.u32();
  dialed_ = in.text();
}

bool ModemHayes::canAccept() const {
  if (phase_ == Phase::Online) return modem_.txSpace() > 4;
  return toDte_.size() < TO_DTE_LIMIT;
}

bool ModemHayes::popToDte(std::uint8_t& byte) {
  if (toDte_.empty()) return false;
  byte = toDte_.front();
  toDte_.pop_front();
  return true;
}

void ModemHayes::put(std::string_view text) {
  for (const char c : text) {
    if (toDte_.size() < TO_DTE_LIMIT) toDte_.push_back(static_cast<std::uint8_t>(c));
  }
}

void ModemHayes::putLine(std::string_view text) {
  const char cr = static_cast<char>(registers_[S_CR]);
  const char lf = static_cast<char>(registers_[S_LF]);
  put(std::string{cr, lf});
  put(text);
  put(std::string{cr, lf});
}

void ModemHayes::emit(Result result) {
  if (quiet_) return;
  static constexpr const char* TEXTS[] = {"OK", "CONNECT", "RING", "NO CARRIER", "ERROR", "CONNECT 1200", "NO DIALTONE", "BUSY", "NO ANSWER", "", "CONNECT 2400"};
  const auto code = static_cast<unsigned>(result);
  if (verbose_) {
    putLine(TEXTS[code]);
  } else {
    put(std::to_string(code));
    put(std::string(1, static_cast<char>(registers_[S_CR])));
  }
}

void ModemHayes::emitConnect() {
  const unsigned rate = modem_.dataRate();
  if (quiet_) return;
  if (!verbose_) {
    const unsigned code = x_ == 0 ? 1U : (rate == 2400 ? 10U : (rate == 1200 ? 5U : 1U));
    put(std::to_string(code));
    put(std::string(1, static_cast<char>(registers_[S_CR])));
    return;
  }
  if (w_ >= 1) putLine("CARRIER " + std::to_string(rate));
  putLine(x_ == 0 ? std::string("CONNECT") : "CONNECT " + std::to_string(rate));
}

void ModemHayes::offHookNow() {
  offHook_ = true;
  offHookSamples_ = 0;
  line_.setHook(true, 0);
  modem_.stopData();
  modem_.resetDetectors();
  phaseStart_ = clock_;
}

void ModemHayes::hangUp() {
  modem_.setAnswerTone(false);
  modem_.stopData();
  if (offHook_) {
    line_.setHook(false, offHookSamples_);
    offHook_ = false;
  }
  phase_ = Phase::Idle;
  plusCount_ = 0;
  carrierLostSince_ = 0;
  segments_.clear();
  pulseDigits_.clear();
}

void ModemHayes::fail(Result result) {
  hangUp();
  emit(result);
}

bool ModemHayes::dial(const std::string& text) {
  std::vector<Segment> segments;
  std::string digits;
  std::string all;
  bool pulse = false;
  bool returnToCommand = false;
  const auto flush = [&] {
    if (digits.empty()) return;
    segments.push_back(Segment{false, digits});
    digits.clear();
  };
  for (const char c : text) {
    if (c == 'T') {
      pulse = false;
    } else if (c == 'P') {
      pulse = true;
    } else if ((c >= '0' && c <= '9') || c == '*' || c == '#') {
      digits.push_back(c);
      all.push_back(c);
    } else if (c == ',') {
      flush();
      segments.push_back(Segment{true, {}});
    } else if (c == ';') {
      returnToCommand = true;
      break;
    } else if (c == ' ' || c == '-' || c == '(' || c == ')' || c == 'W' || c == '@' || c == '!' || c == '.') {
      continue;
    } else {
      return false;
    }
  }
  flush();
  if (all.empty() || phase_ != Phase::Idle) return false;
  segments_ = std::move(segments);
  segment_ = 0;
  pulse_ = pulse;
  returnToCommand_ = returnToCommand;
  dialed_ = all;
  offHookNow();
  phase_ = Phase::DialTone;
  deadline_ = clock_ + seconds(std::max<unsigned>(registers_[S_DIAL_TONE_WAIT], 2));
  return true;
}

void ModemHayes::startAnswer() {
  if (phase_ != Phase::Idle) {
    emit(Result::Error);
    return;
  }
  rings_ = 0;
  if (!line_.available()) {
    emit(Result::NoCarrier);
    return;
  }
  offHookNow();
  phase_ = Phase::AnswerTone;
  modem_.setAnswerTone(true);
  deadline_ = clock_ + ANSWER_TONE_SAMPLES;
}

void ModemHayes::executeLine(const std::string& text) {
  if (text.size() < 2 || text[0] != 'A' || text[1] != 'T') return;
  std::size_t index = 2;
  bool error = false;
  while (index < text.size() && !error) {
    const char c = text[index++];
    switch (c) {
      case 'E':
        echo_ = readNumber(text, index) != 0;
        break;
      case 'V':
        verbose_ = readNumber(text, index) != 0;
        break;
      case 'Q':
        quiet_ = readNumber(text, index) != 0;
        break;
      case 'X':
        x_ = std::min(readNumber(text, index), 7U);
        break;
      case 'W':
        w_ = readNumber(text, index);
        break;
      case 'M':
        speakerMode_ = readNumber(text, index);
        break;
      case 'L':
        static_cast<void>(readNumber(text, index));
        break;
      case 'Z':
        static_cast<void>(readNumber(text, index));
        hangUp();
        factoryDefaults();
        break;
      case 'H':
        static_cast<void>(readNumber(text, index));
        hangUp();
        break;
      case 'O':
        if (phase_ != Phase::OnlineCommand) {
          error = true;
          break;
        }
        phase_ = Phase::Online;
        plusCount_ = 0;
        emitConnect();
        return;
      case 'A':
        startAnswer();
        return;
      case 'D':
        if (!dial(text.substr(index))) emit(Result::Error);
        return;
      case 'S': {
        const unsigned number = readNumber(text, index);
        if (number >= registers_.size()) {
          error = true;
        } else if (index < text.size() && text[index] == '=') {
          ++index;
          registers_[number] = static_cast<std::uint8_t>(readNumber(text, index));
        } else if (index < text.size() && text[index] == '?') {
          ++index;
          const std::uint8_t value = registers_[number];
          std::string digits = std::to_string(value);
          putLine(std::string(3 - std::min<std::size_t>(3, digits.size()), '0') + digits);
        }
        break;
      }
      case '&': {
        if (index >= text.size()) {
          error = true;
          break;
        }
        const char kind = text[index++];
        static_cast<void>(readNumber(text, index));
        if (kind == 'F') {
          hangUp();
          factoryDefaults();
        }
        break;
      }
      case '+':
      case '%':
      case '\\':
        index = text.size();
        break;
      default:
        error = true;
        break;
    }
  }
  emit(error ? Result::Error : Result::Ok);
}

void ModemHayes::commandByte(std::uint8_t byte) {
  if (echo_) put(std::string(1, static_cast<char>(byte)));
  if (byte == registers_[S_CR]) {
    const std::string line = command_;
    command_.clear();
    executeLine(line);
    return;
  }
  if (byte == registers_[S_BACKSPACE]) {
    if (!command_.empty()) command_.pop_back();
    return;
  }
  if (byte <= ' ' || byte >= 0x7F) return;
  if (command_.size() < COMMAND_LIMIT) command_.push_back(static_cast<char>(std::toupper(byte)));
}

void ModemHayes::receiveFromDte(std::uint8_t byte) {
  lastDteByte_ = clock_;
  switch (phase_) {
    case Phase::Idle:
    case Phase::OnlineCommand:
      commandByte(byte);
      break;
    case Phase::Online:
      if (byte == registers_[S_ESCAPE] && plusCount_ < 3) {
        ++plusCount_;
        break;
      }
      while (plusCount_ > 0) {
        modem_.writeByte(registers_[S_ESCAPE]);
        --plusCount_;
      }
      modem_.writeByte(byte);
      break;
    default:
      break;
  }
}

void ModemHayes::beginDigits() {
  segment_ = 0;
  nextSegment();
}

void ModemHayes::nextSegment() {
  if (segment_ >= segments_.size()) {
    finishDigits();
    return;
  }
  const Segment segment = segments_[segment_++];
  if (segment.pause) {
    phase_ = Phase::Pause;
    deadline_ = clock_ + seconds(registers_[S_PAUSE]);
    return;
  }
  if (pulse_) {
    pulseDigits_ = segment.digits;
    startPulseDigit();
    return;
  }
  modem_.sendDtmf(segment.digits);
  phase_ = Phase::Digits;
}

void ModemHayes::startPulseDigit() {
  while (!pulseDigits_.empty()) {
    const char digit = pulseDigits_.front();
    pulseDigits_.erase(pulseDigits_.begin());
    if (digit < '0' || digit > '9') continue;
    pulsesLeft_ = digit == '0' ? 10U : static_cast<unsigned>(digit - '0');
    line_.setHook(false, offHookSamples_);
    phase_ = Phase::PulseBreak;
    deadline_ = clock_ + PULSE_BREAK_SAMPLES;
    return;
  }
  nextSegment();
}

void ModemHayes::finishDigits() {
  if (returnToCommand_) {
    phase_ = Phase::Idle;
    emit(Result::Ok);
    return;
  }
  modem_.resetDetectors();
  phase_ = Phase::Carrier;
  deadline_ = clock_ + seconds(registers_[S_CARRIER_WAIT]);
}

void ModemHayes::beginTraining(bool originate) {
  modem_.startData(originate);
  phase_ = Phase::Training;
  deadline_ = clock_ + seconds(TRAINING_SECONDS);
}

void ModemHayes::step() {
  switch (phase_) {
    case Phase::Idle: {
      if (offHook_) break;
      const bool ring = line_.ringing();
      if (ring && !ringing_) {
        ++rings_;
        lastRingClock_ = clock_;
        emit(Result::Ring);
        if (registers_[S_AUTO_ANSWER] != 0 && rings_ >= registers_[S_AUTO_ANSWER]) startAnswer();
      }
      ringing_ = ring;
      if (!ring && rings_ != 0 && clock_ - lastRingClock_ > seconds(8)) rings_ = 0;
      break;
    }
    case Phase::DialTone:
      if (!line_.available()) {
        if (clock_ - phaseStart_ >= seconds(NO_LINE_SECONDS)) fail(Result::NoCarrier);
        break;
      }
      if (x_ >= 2 && x_ != 3) {
        if (modem_.progressTone() == LineModem::Tone::Dial) {
          beginDigits();
        } else if (clock_ >= deadline_) {
          if (x_ >= 4) fail(Result::NoDialtone);
          else beginDigits();
        }
      } else if (clock_ >= deadline_) {
        beginDigits();
      }
      break;
    case Phase::Digits:
      if (!modem_.sendingDtmf()) nextSegment();
      break;
    case Phase::PulseBreak:
      if (clock_ >= deadline_) {
        line_.setHook(true, offHookSamples_);
        --pulsesLeft_;
        phase_ = Phase::PulseMake;
        deadline_ = clock_ + PULSE_MAKE_SAMPLES;
      }
      break;
    case Phase::PulseMake:
      if (clock_ >= deadline_) {
        if (pulsesLeft_ > 0) {
          line_.setHook(false, offHookSamples_);
          phase_ = Phase::PulseBreak;
          deadline_ = clock_ + PULSE_BREAK_SAMPLES;
        } else {
          phase_ = Phase::PulseGap;
          deadline_ = clock_ + PULSE_GAP_SAMPLES;
        }
      }
      break;
    case Phase::PulseGap:
      if (clock_ >= deadline_) startPulseDigit();
      break;
    case Phase::Pause:
      if (clock_ >= deadline_) nextSegment();
      break;
    case Phase::Carrier:
      if (x_ >= 2 && modem_.progressTone() == LineModem::Tone::Busy) {
        fail(Result::Busy);
      } else if (modem_.takeAnswerToneEnded()) {
        beginTraining(true);
      } else if (clock_ >= deadline_) {
        fail(Result::NoCarrier);
      }
      break;
    case Phase::AnswerTone:
      if (clock_ >= deadline_) {
        modem_.setAnswerTone(false);
        phase_ = Phase::AnswerGap;
        deadline_ = clock_ + ANSWER_GAP_SAMPLES;
      }
      break;
    case Phase::AnswerGap:
      if (clock_ >= deadline_) beginTraining(false);
      break;
    case Phase::Training:
      if (modem_.trainingFailed() || clock_ >= deadline_) {
        fail(Result::NoCarrier);
      } else if (modem_.dataState() == LineModem::DataState::Connected) {
        phase_ = Phase::Settle;
        deadline_ = clock_ + SETTLE_SAMPLES;
      }
      break;
    case Phase::Settle:
      if (modem_.carrierLost()) {
        fail(Result::NoCarrier);
      } else if (clock_ >= deadline_) {
        phase_ = Phase::Online;
        carrierLostSince_ = 0;
        plusCount_ = 0;
        emitConnect();
      }
      break;
    case Phase::Online:
    case Phase::OnlineCommand: {
      if (modem_.carrierLost()) {
        if (carrierLostSince_ == 0) carrierLostSince_ = clock_;
        else if (clock_ - carrierLostSince_ >= static_cast<std::uint64_t>(registers_[S_CARRIER_LOSS]) * (LineModem::SAMPLE_RATE / 10)) fail(Result::NoCarrier);
        break;
      }
      if (phase_ != Phase::Online || plusCount_ == 0) break;
      const std::uint64_t guard = static_cast<std::uint64_t>(registers_[S_GUARD]) * (LineModem::SAMPLE_RATE / 50);
      if (clock_ - lastDteByte_ < guard) break;
      if (plusCount_ == 3) {
        phase_ = Phase::OnlineCommand;
        plusCount_ = 0;
        emit(Result::Ok);
      } else {
        while (plusCount_ > 0) {
          modem_.writeByte(registers_[S_ESCAPE]);
          --plusCount_;
        }
      }
      break;
    }
  }
}

void ModemHayes::pump() {
  if (phase_ != Phase::Online || modem_.carrierLost()) return;
  std::uint8_t byte = 0;
  while (toDte_.size() < TO_DTE_LIMIT && modem_.readByte(byte)) toDte_.push_back(byte);
}

void ModemHayes::run(std::size_t samples) {
  std::array<std::int16_t, BLOCK> in{};
  std::array<std::int16_t, BLOCK> out{};
  while (samples > 0) {
    const std::size_t count = std::min(samples, BLOCK);
    in.fill(0);
    out.fill(0);
    line_.read(std::span<std::int16_t>(in.data(), count));
    const bool repeated = line_.lastReadRepeated();
    if (offHook_) {
      modem_.process(std::span<const std::int16_t>(in.data(), count), std::span<std::int16_t>(out.data(), count));
      line_.write(std::span<const std::int16_t>(out.data(), count));
      offHookSamples_ += count;
      const bool setup = phase_ != Phase::Idle && phase_ != Phase::Online && phase_ != Phase::OnlineCommand;
      if (speakerMode_ == 2 || (speakerMode_ == 1 && setup)) {
        for (std::size_t index = 0; index < count && speaker_.size() < SPEAKER_LIMIT; ++index) speaker_.push_back(static_cast<std::int16_t>((in[index] + out[index]) / 2));
      }
    }
    clock_ += count;
    step();
    if (repeated) {
      // 欠载重复块只维持载波：这段解调出的字节是重复音频的假数据，丢弃
      std::uint8_t dropped = 0;
      while (modem_.readByte(dropped)) {
      }
    } else {
      pump();
    }
    samples -= count;
  }
}

ModemHayes::Status ModemHayes::status() const {
  if (!offHook_) {
    if (!line_.available()) return Status::NoLine;
    return ringing_ ? Status::Ringing : Status::OnHook;
  }
  switch (phase_) {
    case Phase::Online:
    case Phase::OnlineCommand:
      return Status::Connected;
    case Phase::AnswerTone:
    case Phase::AnswerGap:
    case Phase::Training:
    case Phase::Settle:
      return Status::Handshaking;
    default:
      return Status::Dialing;
  }
}

unsigned ModemHayes::rate() const {
  if (phase_ == Phase::Online || phase_ == Phase::OnlineCommand) return modem_.dataRate();
  return 0;
}

void ModemHayes::takeSpeaker(std::vector<std::int16_t>& out) {
  out.insert(out.end(), speaker_.begin(), speaker_.end());
  speaker_.clear();
}

}  // namespace ember::logic::hardware
