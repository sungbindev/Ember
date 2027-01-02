/*
 * ------------------------------------------------------------------------
 * 名称：line-server.cpp
 * 说明：电话局线路服务的实现，见 line-server.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * ------------------------------------------------------------------------
 */

#include "phone/line-server.hpp"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <set>

#include "platform/network/tcp-socket.hpp"
#include "shared/phone-line/line-protocol.hpp"

namespace ember::exchange {

namespace proto = ::ember::shared::phoneline;
using platform::TcpListener;
using platform::TcpSocket;

namespace {

using Clock = std::chrono::steady_clock;

constexpr std::chrono::milliseconds BLOCK_TIME{20};
constexpr std::chrono::seconds REGISTER_TIMEOUT{5};
/** 发送队列的上限（消息数）：声音每 20 毫秒一条，100 条是 2 秒。 */
constexpr std::size_t OUTBOUND_LIMIT = 100;
/** TCP 保活：空闲 30 秒后每 5 秒探一次，3 次无应答判死（最迟 45 秒清掉半开连接，归还名额）。 */
constexpr int KEEPALIVE_IDLE_SECONDS = 30;
constexpr int KEEPALIVE_INTERVAL_SECONDS = 5;
constexpr int KEEPALIVE_PROBES = 3;

}  // namespace

/** 一个客户端连接：同时是它那根线在交换机里的另一端。 */
struct LineServer::Session final : public Terminal {
  explicit Session(TcpSocket connection) : socket(std::move(connection)), address(socket.peerAddress()), accepted(Clock::now()) {
    writer = std::thread([this] { writeLoop(); });
  }

  ~Session() override { finish(true); }

  void ring(bool on) override { push(proto::makeRing(on)); }
  void deliver(std::span<const std::int16_t> block, bool repeated) override { push(proto::makeAudio(block, repeated)); }

  void push(std::vector<std::uint8_t> message) {
    std::lock_guard lock(queueMutex);
    if (dead) return;
    if (out.size() >= OUTBOUND_LIMIT) {
      dead = true;
    } else {
      out.push_back(std::move(message));
    }
    wake.notify_one();
  }

  /** 发完队列里的消息后关闭；force 为真时立即停止。 */
  void finish(bool force) {
    {
      std::lock_guard lock(queueMutex);
      closing = true;
      if (force) dead = true;
    }
    wake.notify_all();
    if (!force) return;
    socket.shutdown();
    if (writer.joinable()) writer.join();
  }

  [[nodiscard]] bool isDead() {
    std::lock_guard lock(queueMutex);
    return dead;
  }

  void writeLoop() {
    for (;;) {
      std::vector<std::uint8_t> message;
      {
        std::unique_lock lock(queueMutex);
        wake.wait(lock, [this] { return dead || closing || !out.empty(); });
        if (dead) return;
        if (out.empty()) {
          dead = true;
          return;
        }
        message = std::move(out.front());
        out.pop_front();
      }
      if (!socket.writeAll(message.data(), message.size())) {
        std::lock_guard lock(queueMutex);
        dead = true;
        return;
      }
    }
  }

  TcpSocket socket;
  std::string address;
  Clock::time_point accepted;
  proto::FrameReader reader;
  Switch::LineId id{Switch::NO_LINE};
  unsigned number{0};
  bool registered{false};
  std::mutex queueMutex;
  std::condition_variable wake;
  std::deque<std::vector<std::uint8_t>> out;
  bool dead{false};
  bool closing{false};
  std::thread writer;
};

LineServer::LineServer(Config config, HostFactory& hosts) : config_(std::move(config)), hosts_(hosts) {}

LineServer::~LineServer() { stop(); }

bool LineServer::start(std::string& error) {
  std::string problem;
  if (!validateConfig(config_, problem)) {
    error = problem;
    return false;
  }
  listener_ = TcpListener::listenOn(config_.listenAddress, config_.port, error);
  if (!listener_) return false;
  switch_.setLogger([this](const std::string& text) { log(text); });
  for (const ServiceConfig& service : config_.services) {
    for (unsigned index = 0; index < service.modems; ++index) {
      auto modem = std::make_unique<AnswerModem>(switch_, service.number, hosts_);
      modem->setLogger("\u670d\u52a1 " + service.number + " \u7b2c " + std::to_string(index + 1) + " \u53f0", [this](const std::string& text) { log(text); });
      modems_.push_back(std::move(modem));
    }
  }
  stopping_ = false;
  worker_ = std::thread([this] { run(); });
  log("电话局开始监听 " + config_.listenAddress + ":" + std::to_string(listener_->port()));
  return true;
}

void LineServer::stop() {
  stopping_ = true;
  if (worker_.joinable()) worker_.join();
  std::lock_guard lock(mutex_);
  while (!sessions_.empty()) remove(*sessions_.back());
  modems_.clear();
  if (listener_) {
    listener_->close();
    listener_.reset();
  }
}

std::uint16_t LineServer::port() const { return listener_ ? listener_->port() : 0; }

LineServer::Snapshot LineServer::snapshot() {
  std::lock_guard lock(mutex_);
  Snapshot result;
  result.lines = switch_.lines();
  for (const auto& session : sessions_) result.registered += session->registered ? 1U : 0U;
  return result;
}

void LineServer::log(const std::string& text) {
  if (logger_) logger_(text);
}

void LineServer::run() {
  auto next = Clock::now();
  while (!stopping_) {
    {
      std::lock_guard lock(mutex_);
      accept();
      for (std::size_t index = 0; index < sessions_.size();) {
        Session& session = *sessions_[index];
        if (!session.isDead() && !session.registered && Clock::now() - session.accepted > REGISTER_TIMEOUT) session.finish(true);
        if (!session.isDead()) pump(session);
        if (session.isDead()) {
          remove(session);
        } else {
          ++index;
        }
      }
      const auto now = Clock::now();
      int guard = 5;
      while (now >= next && guard-- > 0) {
        for (auto& modem : modems_) modem->tick();
        switch_.tick();
        next += BLOCK_TIME;
      }
      if (now > next + 10 * BLOCK_TIME) next = now;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
}

void LineServer::accept() {
  for (int count = 0; count < 8; ++count) {
    auto connection = listener_->accept(0);
    if (!connection) return;
    // 客户端消失但未挥手（断网、休眠、NAT 超时）时靠保活探测发现，否则空闲线的半开连接永远占着名额
    if (!connection->enableKeepAlive(KEEPALIVE_IDLE_SECONDS, KEEPALIVE_INTERVAL_SECONDS, KEEPALIVE_PROBES)) {
      log("警告：无法开启连接的保活探测，来自 " + connection->peerAddress());
    }
    sessions_.push_back(std::make_unique<Session>(std::move(*connection)));
  }
}

void LineServer::pump(Session& session) {
  std::uint8_t buffer[4096];
  for (int count = 0; count < 16; ++count) {
    const auto result = session.socket.read(buffer, sizeof(buffer), 0);
    if (result.kind == TcpSocket::ReadResult::Kind::Timeout) return;
    if (result.kind != TcpSocket::ReadResult::Kind::Data) {
      session.finish(true);
      return;
    }
    handle(session, buffer, result.size);
    if (session.isDead()) return;
  }
}

void LineServer::handle(Session& session, const std::uint8_t* data, std::size_t size) {
  session.reader.feed(std::span<const std::uint8_t>(data, size));
  while (const auto message = session.reader.next()) {
    if (!session.registered) {
      const auto info = message->type == proto::MessageType::Register ? proto::parseRegister(message->payload) : std::nullopt;
      if (!info) {
        session.finish(true);
        return;
      }
      if (info->version != proto::PROTOCOL_VERSION) {
        reject(session, "协议版本不对");
        return;
      }
      unsigned registered = 0;
      unsigned sameAddress = 0;
      unsigned sameAddressActive = 0;
      // 活跃＝交换机里非 Idle（摘机拨号、振铃、通话、听忙音）；空闲挂机不占活跃额度
      const auto states = switch_.lines();
      for (const auto& other : sessions_) {
        if (!other->registered) continue;
        ++registered;
        if (other->address != session.address) continue;
        ++sameAddress;
        for (const auto& line : states) {
          if (line.id == other->id && line.state != Switch::State::Idle) {
            ++sameAddressActive;
            break;
          }
        }
      }
      if (registered >= config_.maxLines) {
        reject(session, "电话局的线路已满");
        return;
      }
      if (sameAddressActive >= config_.maxLinesPerAddress) {
        reject(session, "这个地址正在使用的线路数已达上限");
        return;
      }
      if (sameAddress >= config_.maxIdlePerAddress) {
        reject(session, "这个地址登记的线路数已达上限");
        return;
      }
      std::set<unsigned> used;
      for (const auto& other : sessions_) {
        if (other->registered) used.insert(other->number);
      }
      unsigned number = config_.firstUserNumber;
      while (used.count(number) != 0) ++number;
      session.number = number;
      session.registered = true;
      session.id = switch_.attach(session, std::to_string(number));
      session.push(proto::makeRegisterResult(true, std::to_string(number), ""));
      log("线路登记 " + std::to_string(number) + " 来自 " + session.address);
      continue;
    }
    if (message->type == proto::MessageType::Audio) {
      if (const auto audio = proto::parseAudio(message->payload)) switch_.audio(session.id, audio->samples);
    } else if (message->type == proto::MessageType::Hook) {
      if (const auto hook = proto::parseHook(message->payload)) switch_.hook(session.id, hook->offHook, hook->position);
    } else {
      session.finish(true);
      return;
    }
  }
  if (session.reader.failed()) session.finish(true);
}

void LineServer::reject(Session& session, const std::string& reason) {
  log("拒绝来自 " + session.address + " 的线路：" + reason);
  session.push(proto::makeRegisterResult(false, "", reason));
  session.finish(false);
}

void LineServer::remove(Session& session) {
  if (session.registered) {
    switch_.detach(session.id);
    log("线路断开 " + std::to_string(session.number));
  }
  session.finish(true);
  sessions_.erase(std::remove_if(sessions_.begin(), sessions_.end(), [&session](const std::unique_ptr<Session>& item) { return item.get() == &session; }), sessions_.end());
}

}  // namespace ember::exchange
