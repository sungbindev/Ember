/*
 * ------------------------------------------------------------------------
 * 名称：switch.cpp
 * 说明：交换机的实现，见 switch.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * ------------------------------------------------------------------------
 */

#include "phone/switch.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

#define __inline__ inline
#include <spandsp/telephony.h>
#include <spandsp/logging.h>
#include <spandsp/complex.h>
#include <spandsp/async.h>
#include <spandsp/power_meter.h>
#include <spandsp/super_tone_rx.h>
#include <spandsp/v29rx.h>
#include <spandsp/dtmf.h>

namespace ember::exchange {

namespace {

/** 信号音的频率与幅度。 */
constexpr double TONE_HZ = 450.0;
constexpr double TONE_AMPLITUDE = 4000.0;
constexpr double PI = 3.14159265358979323846;
/** 一个脉冲的断开时间范围（采样）：20 毫秒到 300 毫秒。 */
constexpr std::uint64_t PULSE_MIN = 160;
constexpr std::uint64_t PULSE_MAX = 2400;
/** 最后一个脉冲后多久算一位结束（块）：0.36 秒。 */
constexpr unsigned DIGIT_END_BLOCKS = 18;
/** 挂机超过多久算挂断（块）：0.6 秒。 */
constexpr unsigned HANGUP_BLOCKS = 30;
/** 拨号音等多久没有数字算超时（块）：15 秒；有数字之后等多久没有新数字就呼叫（块）：3 秒。 */
constexpr unsigned DIAL_TONE_TIMEOUT_BLOCKS = 750;
constexpr unsigned DIGIT_TIMEOUT_BLOCKS = 150;
/** 振铃与回铃的周期与响的长度（块）：5 秒与 1 秒；忙音的周期与响的长度（块）：0.7 秒与 0.35 秒。 */
constexpr unsigned RING_CYCLE_BLOCKS = 250;
constexpr unsigned RING_ON_BLOCKS = 50;
constexpr unsigned BUSY_CYCLE_BLOCKS = 35;
constexpr unsigned BUSY_ON_BLOCKS = 17;
/** 线路输入的抗抖动缓冲：放不起一块就先放空块、放够 8 块（160 毫秒）才重新开始取；缓冲超过 50 块（1 秒，对方发得比 20 毫秒一块快）时丢最旧的。模拟器自由运行的音频节拍与电话局的块节拍有漂移与调度间隙，缓冲要大些才不至于抽空欠载。 */
constexpr std::size_t PREFILL_SAMPLES = 8 * BLOCK_SAMPLES;
constexpr std::size_t MAX_INBOX_SAMPLES = 50 * BLOCK_SAMPLES;

using Block = std::array<std::int16_t, BLOCK_SAMPLES>;

/** 按键拨号音识别：把识别出的数字攒起来。 */
class Dtmf {
 public:
  Dtmf() { state_ = dtmf_rx_init(nullptr, onDigits, this); }
  ~Dtmf() { dtmf_rx_free(state_); }
  Dtmf(const Dtmf&) = delete;
  Dtmf& operator=(const Dtmf&) = delete;

  void feed(const Block& block) { dtmf_rx(state_, block.data(), static_cast<int>(block.size())); }
  /** 取走识别到的数字。 */
  std::string take() { return std::exchange(digits_, {}); }
  void reset() {
    dtmf_rx_free(state_);
    state_ = dtmf_rx_init(nullptr, onDigits, this);
    digits_.clear();
  }

 private:
  static void onDigits(void* user, const char* digits, int length) { static_cast<Dtmf*>(user)->digits_.append(digits, static_cast<std::size_t>(length)); }

  dtmf_rx_state_t* state_{nullptr};
  std::string digits_;
};

}  // namespace

struct Switch::Line {
  LineId id{NO_LINE};
  Terminal* terminal{nullptr};
  std::string number;
  std::string service;
  bool offHook{false};
  State state{State::Idle};
  std::string digits;
  LineId peer{NO_LINE};
  std::deque<std::int16_t> inbox;
  /** 正在放满缓冲，还不取声音。 */
  bool buffering{true};
  /** 最近一个有效音频块：欠载时重复它维持载波，填零会让对方解调器判载波消失而挂断。 */
  Block lastBlock{};
  bool hasLastBlock{false};
  /** 通话期间上行声音没按时到达（欠载）与缓冲满后被丢弃的次数。 */
  unsigned underruns{0};
  unsigned drops{0};
  /** 当前状态里经过的块数：信号音与振铃的节拍、数字之间的间隔。 */
  unsigned ticks{0};
  bool ringOn{false};
  bool breakOpen{false};
  std::uint64_t breakPos{0};
  unsigned breakTicks{0};
  unsigned pulses{0};
  unsigned sincePulse{0};
  double phase{0.0};
  Dtmf dtmf;
};

Switch::Switch() = default;
Switch::~Switch() = default;

Switch::LineId Switch::attach(Terminal& terminal, std::string number, std::string service) {
  auto line = std::make_unique<Line>();
  line->id = nextId_++;
  line->terminal = &terminal;
  line->number = std::move(number);
  line->service = std::move(service);
  const LineId id = line->id;
  lines_[id] = std::move(line);
  return id;
}

void Switch::detach(LineId id) {
  Line* line = find(id);
  if (line == nullptr) return;
  release(*line);
  lines_.erase(id);
}

Switch::Line* Switch::find(LineId id) {
  const auto found = lines_.find(id);
  return found == lines_.end() ? nullptr : found->second.get();
}

Switch::Line* Switch::findUser(const std::string& number) {
  for (auto& [id, line] : lines_) {
    if (!line->number.empty() && line->number == number) return line.get();
  }
  return nullptr;
}

Switch::Line* Switch::findService(const std::string& number) {
  for (auto& [id, line] : lines_) {
    if (line->number.empty() && line->service == number && idle(*line)) return line.get();
  }
  return nullptr;
}

bool Switch::idle(const Line& line) { return line.state == State::Idle && !line.offHook && !line.breakOpen; }

std::string Switch::label(const Line& line) { return line.number.empty() ? "服务 " + line.service : line.number; }

void Switch::log(const std::string& text) const {
  if (logger_) logger_(text);
}

int Switch::resolve(const std::string& digits) const {
  bool exact = false;
  bool longer = false;
  for (const auto& [id, line] : lines_) {
    const std::string& number = line->number.empty() ? line->service : line->number;
    if (number.empty() || number.compare(0, digits.size(), digits) != 0) continue;
    if (number.size() == digits.size()) exact = true;
    else longer = true;
  }
  if (!exact && !longer) return 0;
  return exact && !longer ? 1 : 2;
}

void Switch::setRing(Line& line, bool on) {
  if (line.ringOn == on) return;
  line.ringOn = on;
  line.terminal->ring(on);
}

void Switch::addDigit(Line& line, char digit) {
  line.digits.push_back(digit);
  line.ticks = 0;
  line.state = State::Collecting;
  const int match = resolve(line.digits);
  if (match == 0) {
    log(label(line) + " 拨了空号 " + line.digits);
    line.state = State::Busy;
    line.ticks = 0;
  } else if (match == 1) {
    place(line);
  }
}

void Switch::place(Line& caller) {
  const std::string number = caller.digits;
  Line* target = findUser(number);
  if (target == nullptr) target = findService(number);
  if (target == nullptr || target == &caller || !idle(*target)) {
    log(label(caller) + " 呼叫 " + number + "：占线");
    caller.state = State::Busy;
    caller.ticks = 0;
    return;
  }
  log(label(caller) + " 呼叫 " + number);
  caller.state = State::Ringback;
  caller.peer = target->id;
  caller.ticks = 0;
  target->state = State::Ringing;
  target->peer = caller.id;
}

void Switch::release(Line& line) {
  const State previous = line.state;
  if (previous == State::Talking && (line.underruns > 0 || line.drops > 0)) log(label(line) + " 通话期间上行声音欠载 " + std::to_string(line.underruns) + " 次、丢弃 " + std::to_string(line.drops) + " 次");
  line.underruns = 0;
  line.drops = 0;
  const LineId peerId = line.peer;
  line.state = State::Idle;
  line.peer = NO_LINE;
  line.digits.clear();
  line.breakOpen = false;
  line.pulses = 0;
  line.ticks = 0;
  line.inbox.clear();
  line.buffering = true;
  setRing(line, false);
  Line* other = find(peerId);
  if (other == nullptr) return;
  other->peer = NO_LINE;
  if (previous == State::Ringback) {
    other->state = State::Idle;
    setRing(*other, false);
    log(label(line) + " 取消了呼叫");
  } else if (previous == State::Talking || previous == State::Ringing) {
    other->state = State::Busy;
    other->ticks = 0;
    log(label(line) + " 挂断，" + label(*other) + " 听忙音");
  }
}

void Switch::hook(LineId id, bool offHook, std::uint64_t position) {
  Line* line = find(id);
  if (line == nullptr || line->offHook == offHook) return;
  const auto startDialing = [line] {
    line->state = State::DialTone;
    line->digits.clear();
    line->ticks = 0;
    line->pulses = 0;
    line->breakOpen = false;
    line->inbox.clear();
    line->buffering = true;
    line->dtmf.reset();
  };
  if (offHook) {
    line->offHook = true;
    if (line->state == State::Ringing) {
      Line* caller = find(line->peer);
      line->state = State::Talking;
      if (caller != nullptr) caller->state = State::Talking;
      setRing(*line, false);
      log(label(*line) + " 接听" + (caller != nullptr ? "，与 " + label(*caller) + " 通话" : std::string()));
    } else if (line->state == State::Idle) {
      startDialing();
    } else if (line->breakOpen) {
      const std::uint64_t length = position >= line->breakPos ? position - line->breakPos : 0;
      line->breakOpen = false;
      if (length >= PULSE_MIN && length <= PULSE_MAX) {
        ++line->pulses;
        line->sincePulse = 0;
        line->ticks = 0;
      } else {
        release(*line);
        line->offHook = true;
        startDialing();
      }
    }
    return;
  }
  line->offHook = false;
  if (line->state == State::DialTone || line->state == State::Collecting) {
    line->breakOpen = true;
    line->breakPos = position;
    line->breakTicks = 0;
    line->state = State::Collecting;
    return;
  }
  release(*line);
}

void Switch::audio(LineId id, std::span<const std::int16_t> samples) {
  Line* line = find(id);
  if (line == nullptr || !line->offHook) return;
  line->inbox.insert(line->inbox.end(), samples.begin(), samples.end());
  if (line->inbox.size() > MAX_INBOX_SAMPLES && line->state == State::Talking) {
    ++line->drops;
    if (line->drops <= 5) log(label(*line) + " 上行声音缓冲满，丢弃最旧的");
  }
  while (line->inbox.size() > MAX_INBOX_SAMPLES) line->inbox.pop_front();
}

void Switch::process(Line& line, std::span<const std::int16_t> in, std::int16_t* out) {
  const auto tone = [&line, out](bool on) {
    if (!on) return;
    for (std::size_t index = 0; index < BLOCK_SAMPLES; ++index) {
      out[index] = static_cast<std::int16_t>(TONE_AMPLITUDE * std::sin(line.phase));
      line.phase += 2.0 * PI * TONE_HZ / 8000.0;
    }
    if (line.phase > 2.0 * PI) line.phase -= 2.0 * PI * std::floor(line.phase / (2.0 * PI));
  };
  switch (line.state) {
    case State::Idle:
    case State::Ringing:
      return;
    case State::DialTone:
    case State::Collecting: {
      if (line.breakOpen) {
        if (++line.breakTicks > HANGUP_BLOCKS) release(line);
        return;
      }
      tone(line.state == State::DialTone);
      Block block{};
      std::copy(in.begin(), in.end(), block.begin());
      line.dtmf.feed(block);
      for (const char digit : line.dtmf.take()) {
        if (line.state != State::DialTone && line.state != State::Collecting) break;
        addDigit(line, digit);
      }
      if (line.state != State::DialTone && line.state != State::Collecting) return;
      if (line.pulses > 0 && ++line.sincePulse >= DIGIT_END_BLOCKS) {
        const unsigned count = line.pulses;
        line.pulses = 0;
        if (count <= 10) addDigit(line, count == 10 ? '0' : static_cast<char>('0' + count));
        return;
      }
      if (line.state == State::DialTone) {
        if (++line.ticks >= DIAL_TONE_TIMEOUT_BLOCKS) {
          line.state = State::Busy;
          line.ticks = 0;
        }
      } else if (line.pulses == 0 && !line.digits.empty() && ++line.ticks >= DIGIT_TIMEOUT_BLOCKS) {
        place(line);
      }
      return;
    }
    case State::Ringback: {
      Line* callee = find(line.peer);
      const bool on = line.ticks % RING_CYCLE_BLOCKS < RING_ON_BLOCKS;
      tone(on);
      if (callee != nullptr) setRing(*callee, on);
      ++line.ticks;
      return;
    }
    case State::Talking:
      return;
    case State::Busy:
      tone(line.ticks % BUSY_CYCLE_BLOCKS < BUSY_ON_BLOCKS);
      ++line.ticks;
      return;
  }
}

void Switch::tick() {
  std::map<LineId, Block> inputs;
  std::map<LineId, bool> repeated;
  for (auto& [id, line] : lines_) {
    Block block{};
    bool repeat = false;
    /* 首次放音攒满预填抗抖动；欠载之后攒够一块就恢复，否则主机的短回复（不足预填）会被永远扣住。 */
    const std::size_t prefill = line->hasLastBlock ? BLOCK_SAMPLES : PREFILL_SAMPLES;
    if (line->buffering && line->inbox.size() >= prefill) line->buffering = false;
    if (!line->buffering && line->inbox.size() < BLOCK_SAMPLES) {
      line->buffering = true;
      if (line->state == State::Talking) {
        ++line->underruns;
        if (line->underruns <= 5) log(label(*line) + " 上行声音欠载（缓冲只剩 " + std::to_string(line->inbox.size()) + " 采样），重复上一块维持载波");
      }
    }
    if (line->buffering && line->state == State::Talking && line->hasLastBlock) {
      /* 欠载期间重复最后有效块保持载波能量；对方只在真正挂机（钩键释放、线路回 Idle）时才听到零。 */
      block = line->lastBlock;
      repeat = true;
    } else {
      for (std::size_t index = 0; index < BLOCK_SAMPLES && !line->buffering; ++index) {
        block[index] = line->inbox.front();
        line->inbox.pop_front();
      }
      if (!line->buffering) {
        line->lastBlock = block;
        line->hasLastBlock = true;
      }
    }
    inputs[id] = block;
    repeated[id] = repeat;
  }
  for (auto& [id, line] : lines_) {
    Block out{};
    process(*line, inputs[id], out.data());
    bool repeat = false;
    if (line->state == State::Talking) {
      const auto peer = inputs.find(line->peer);
      if (peer != inputs.end()) {
        out = peer->second;
        repeat = repeated[line->peer];
      }
    }
    if (line->offHook) line->terminal->deliver(out, repeat);
  }
}

std::vector<Switch::LineInfo> Switch::lines() const {
  std::vector<LineInfo> result;
  for (const auto& [id, line] : lines_) {
    LineInfo info;
    info.id = id;
    info.number = line->number;
    info.service = line->service;
    info.offHook = line->offHook;
    info.state = line->state;
    const auto peer = lines_.find(line->peer);
    if (peer != lines_.end()) info.peer = label(*peer->second);
    result.push_back(std::move(info));
  }
  return result;
}

}  // namespace ember::exchange
