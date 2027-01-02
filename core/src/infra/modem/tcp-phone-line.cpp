/*
 * ------------------------------------------------------------------------
 * 名称：tcp-phone-line.cpp
 * 说明：经 TCP 连到电话局程序的电话线的实现，见 tcp-phone-line.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * ------------------------------------------------------------------------
 */

#include "infra/modem/tcp-phone-line.hpp"

#include <algorithm>
#include <chrono>

#include "platform/network/tcp-socket.hpp"
#include "shared/i18n/i18n.hpp"
#include "shared/phone-line/line-protocol.hpp"

namespace ember::infra::phoneline {

namespace proto = ::ember::shared::phoneline;

using ::ember::i18n::tr;

namespace {

/** 重连间隔（毫秒）。 */
constexpr int RECONNECT_MS = 5000;
/** 连接超时（毫秒）。 */
constexpr int CONNECT_TIMEOUT_MS = 3000;
/** 等登记结果的时间（毫秒）。 */
constexpr int REGISTER_TIMEOUT_MS = 5000;
/** 读套接字的间隔（毫秒），之后检查停止标志并发出排队的消息。 */
constexpr int READ_SLICE_MS = 20;
/** 抖动缓冲：缓冲空了之后攒够这么多采样再开始送（60 毫秒）。 */
constexpr std::size_t PREFILL_SAMPLES = 480;
/** 下行欠载时重复的最近有效声音长度（一个调制解调器块，20 毫秒）。 */
constexpr std::size_t REPEAT_BLOCK = 160;
/** 缓冲的上限（0.5 秒）。 */
constexpr std::size_t INBOUND_LIMIT = 4000;
/** 排队等发的消息数上限。 */
constexpr std::size_t OUTBOUND_LIMIT = 200;

}  // namespace

TcpPhoneLine::~TcpPhoneLine() { stop(); }

void TcpPhoneLine::start(const Config& config) {
  stop();
  stopping_ = false;
  worker_ = std::thread([this, config] { run(config); });
}

void TcpPhoneLine::stop() {
  stopping_ = true;
  if (worker_.joinable()) worker_.join();
  std::function<void()> notify;
  {
    std::lock_guard lock(mutex_);
    const bool changed = status_.state != State::Stopped;
    status_ = Status{};
    outbound_.clear();
    inbound_.clear();
    lastBlock_.clear();
    playing_ = false;
    ringing_ = false;
    if (changed) notify = handler_;
  }
  if (notify) notify();
}

TcpPhoneLine::Status TcpPhoneLine::status() const {
  std::lock_guard lock(mutex_);
  return status_;
}

void TcpPhoneLine::setStatus(State state, std::string reason) {
  std::function<void()> notify;
  {
    std::lock_guard lock(mutex_);
    const Status next{state, std::move(reason), {}};
    if (next == status_) return;
    status_ = next;
    notify = handler_;
  }
  if (notify) notify();
}

bool TcpPhoneLine::available() const {
  std::lock_guard lock(mutex_);
  return status_.state == State::Registered;
}

void TcpPhoneLine::enqueue(std::vector<std::uint8_t> message) {
  if (outbound_.size() >= OUTBOUND_LIMIT) outbound_.pop_front();
  outbound_.push_back(std::move(message));
}

void TcpPhoneLine::setHook(bool offHook, std::uint64_t position) {
  std::lock_guard lock(mutex_);
  offHook_ = offHook;
  hookPosition_ = position;
  if (status_.state == State::Registered) enqueue(proto::makeHook(offHook, position));
  if (!offHook) {
    inbound_.clear();
    inboundRepeated_.clear();
    lastBlock_.clear();
    playing_ = false;
  }
}

void TcpPhoneLine::write(std::span<const std::int16_t> samples) {
  std::lock_guard lock(mutex_);
  if (status_.state != State::Registered) return;
  for (std::size_t offset = 0; offset < samples.size(); offset += proto::MAX_AUDIO_SAMPLES) {
    enqueue(proto::makeAudio(samples.subspan(offset, std::min(proto::MAX_AUDIO_SAMPLES, samples.size() - offset))));
  }
}

std::size_t TcpPhoneLine::read(std::span<std::int16_t> out) {
  std::lock_guard lock(mutex_);
  if (!playing_) {
    if (inbound_.size() < PREFILL_SAMPLES) return 0;
    playing_ = true;
  }
  if (!inbound_.empty()) {
    // 一次 read 只取同一种块（正常或重复），调制解调器按块丢弃重复块的字节
    const bool repeated = inboundRepeated_.front();
    std::size_t count = 0;
    while (count < out.size() && !inbound_.empty() && inboundRepeated_.front() == repeated) {
      out[count] = inbound_.front();
      inbound_.pop_front();
      inboundRepeated_.pop_front();
      ++count;
    }
    lastReadRepeated_ = repeated;
    if (!repeated) {
      for (std::size_t index = 0; index < count; ++index) {
        if (lastBlock_.size() >= REPEAT_BLOCK) lastBlock_.pop_front();
        lastBlock_.push_back(out[index]);
      }
    }
    return count;
  }
  // 下行欠载：重复最近有效块维持载波，调制解调器丢弃这段解调出的假字节；送静音会让载波消失而挂断
  if (!lastBlock_.empty()) {
    const std::size_t count = std::min(out.size(), lastBlock_.size());
    for (std::size_t index = 0; index < count; ++index) out[index] = lastBlock_[index];
    lastReadRepeated_ = true;
    return count;
  }
  return 0;
}

bool TcpPhoneLine::lastReadRepeated() const {
  std::lock_guard lock(mutex_);
  return lastReadRepeated_;
}

void TcpPhoneLine::run(Config config) {
  while (!stopping_) {
    setStatus(State::Connecting, {});
    session(config);
    {
      std::lock_guard lock(mutex_);
      inbound_.clear();
      inboundRepeated_.clear();
      lastBlock_.clear();
      outbound_.clear();
      playing_ = false;
    }
    ringing_ = false;
    for (int waited = 0; waited < RECONNECT_MS && !stopping_; waited += 100) std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
}

void TcpPhoneLine::session(const Config& config) {
  std::string error;
  auto socket = platform::TcpSocket::connectHost(config.host, config.port, CONNECT_TIMEOUT_MS, error);
  if (!socket) {
    setStatus(State::Disconnected, error);
    return;
  }
  const std::vector<std::uint8_t> registration = proto::makeRegister();
  if (!socket->writeAll(registration.data(), registration.size())) {
    setStatus(State::Disconnected, tr("无法发送登记"));
    return;
  }
  proto::FrameReader reader;
  bool registered = false;
  int waited = 0;
  std::vector<std::uint8_t> buffer(2048);
  while (!stopping_) {
    const auto result = socket->read(buffer.data(), buffer.size(), READ_SLICE_MS);
    if (result.kind == platform::TcpSocket::ReadResult::Kind::Closed || result.kind == platform::TcpSocket::ReadResult::Kind::Error) {
      setStatus(registered ? State::Disconnected : State::Rejected, registered ? tr("电话局断开了连接") : tr("电话局没有回应登记"));
      return;
    }
    if (result.kind == platform::TcpSocket::ReadResult::Kind::Data) reader.feed(std::span<const std::uint8_t>(buffer.data(), result.size));
    while (const auto message = reader.next()) {
      if (message->type == proto::MessageType::RegisterResult && !registered) {
        const auto info = proto::parseRegisterResult(message->payload);
        if (!info || !info->accepted) {
          setStatus(State::Rejected, info && !info->reason.empty() ? info->reason : std::string(tr("电话局拒绝了连接")));
          return;
        }
        registered = true;
        {
          std::lock_guard lock(mutex_);
          status_ = Status{State::Registered, {}, info->number};
          if (offHook_) enqueue(proto::makeHook(true, hookPosition_));
        }
        std::function<void()> notify;
        {
          std::lock_guard lock(mutex_);
          notify = handler_;
        }
        if (notify) notify();
      } else if (!registered) {
        setStatus(State::Rejected, tr("电话局的回应不合格"));
        return;
      } else if (message->type == proto::MessageType::Audio) {
        if (const auto audio = proto::parseAudio(message->payload)) {
          std::lock_guard lock(mutex_);
          inbound_.insert(inbound_.end(), audio->samples.begin(), audio->samples.end());
          inboundRepeated_.insert(inboundRepeated_.end(), audio->samples.size(), audio->repeated);
          while (inbound_.size() > INBOUND_LIMIT) {
            inbound_.pop_front();
            inboundRepeated_.pop_front();
          }
        }
      } else if (message->type == proto::MessageType::Ring) {
        if (const auto ring = proto::parseRing(message->payload)) ringing_ = *ring;
      }
    }
    if (reader.failed()) {
      setStatus(State::Disconnected, tr("电话局送来的消息不合格"));
      return;
    }
    if (!registered) {
      waited += READ_SLICE_MS;
      if (waited >= REGISTER_TIMEOUT_MS) {
        setStatus(State::Rejected, tr("电话局没有回应登记"));
        return;
      }
      continue;
    }
    std::deque<std::vector<std::uint8_t>> pending;
    {
      std::lock_guard lock(mutex_);
      pending.swap(outbound_);
    }
    for (const auto& message : pending) {
      if (!socket->writeAll(message.data(), message.size())) {
        setStatus(State::Disconnected, tr("无法发送数据，连接已断开"));
        return;
      }
    }
  }
}

}  // namespace ember::infra::phoneline
