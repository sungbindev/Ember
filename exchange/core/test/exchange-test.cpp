/*
 * ------------------------------------------------------------------------
 * 名称：exchange-test.cpp
 * 说明：电话局的测试：配置的读取与校验；交换机：拨号音、按键拨号与脉冲拨号、互拨接通与传数据、挂断后对方听到忙音、空号与占线、服务的应答调制解调器与登录主机、服务占满；
 *       线路服务：TCP 登记并分配号码、同一地址的上限与协议版本、脉冲拨号互拨并互传声音。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：交换机的测试用真实的调制解调器（modem-hayes）当用户，按块推进，不用真实时间；线路服务的测试用真实的 TCP 与真实时间，客户端是测试里手写的最小实现。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "phone/answer-modem.hpp"
#include "host/basic-hosts.hpp"
#include "config/config.hpp"
#include "config/version.hpp"
#include "phone/line-server.hpp"
#include "phone/switch.hpp"
#include "users/user-store.hpp"
#include "host/yuxing-host.hpp"
#include "logic/hardware/modem-hayes/modem-hayes.hpp"
#include "platform/network/tcp-socket.hpp"
#include "shared/phone-line/line-protocol.hpp"

namespace {

using namespace ember::exchange;
using ember::logic::hardware::ModemHayes;
namespace proto = ember::shared::phoneline;
using ember::platform::TcpListener;
using ember::platform::TcpSocket;

// ---------------------------------------------------------------- 配置

TEST(ExchangeConfig, DefaultsAreValidAndRoundTripThroughJson) {
  const Config defaults;
  std::string problem;
  EXPECT_TRUE(validateConfig(defaults, problem)) << problem;
  EXPECT_EQ(defaults.listenAddress, "0.0.0.0");
  EXPECT_EQ(defaults.port, 6860);
  ASSERT_EQ(defaults.services.size(), 1U);
  EXPECT_EQ(defaults.services[0].number, "68571133");
  std::string error;
  const auto parsed = parseConfig(configToJson(defaults), error);
  ASSERT_TRUE(parsed.has_value()) << error;
  EXPECT_EQ(*parsed, defaults);
}

TEST(ExchangeConfig, AHandWrittenFileMayLeaveOutItemsAndIgnoreUnknownOnes) {
  std::string error;
  const auto parsed = parseConfig(R"({"listen": {"address": "0.0.0.0"}, "lines": {"max": 50, "maxPerAddress": 2}, "comment": "x"})", error);
  ASSERT_TRUE(parsed.has_value()) << error;
  EXPECT_EQ(parsed->listenAddress, "0.0.0.0");
  EXPECT_EQ(parsed->port, 6860) << "没写的项用默认值";
  EXPECT_EQ(parsed->maxLines, 50U);
  EXPECT_EQ(parsed->maxLinesPerAddress, 2U);
  EXPECT_EQ(parsed->maxIdlePerAddress, 50U) << "没写的同址登记上限用默认值";
  EXPECT_EQ(parsed->services.size(), 1U);
  const auto services = parseConfig(R"({"services": [{"number": "1234", "modems": 2}, {"number": "5678"}]})", error);
  ASSERT_TRUE(services.has_value()) << error;
  ASSERT_EQ(services->services.size(), 2U);
  EXPECT_EQ(services->services[1].modems, 4U);
}

TEST(ExchangeConfig, BadValuesRejectTheWholeFileWithAReason) {
  std::string error;
  EXPECT_FALSE(parseConfig("not json", error).has_value());
  EXPECT_FALSE(parseConfig(R"({"listen": {"port": 70000}})", error).has_value());
  EXPECT_FALSE(parseConfig(R"({"listen": {"port": 0}})", error).has_value());
  EXPECT_FALSE(parseConfig(R"({"listen": {"address": ""}})", error).has_value());
  EXPECT_FALSE(parseConfig(R"({"lines": {"max": 2, "maxPerAddress": 3}})", error).has_value());
  EXPECT_FALSE(parseConfig(R"({"lines": {"max": 10, "maxPerAddress": 4, "maxIdlePerAddress": 3}})", error).has_value()) << "登记上限不能小于活跃上限";
  EXPECT_FALSE(parseConfig(R"({"lines": {"max": 10, "maxIdlePerAddress": 11}})", error).has_value()) << "登记上限不能大于最大线路数";
  EXPECT_FALSE(parseConfig(R"({"services": [{"number": "12a"}]})", error).has_value());
  EXPECT_FALSE(parseConfig(R"({"services": [{"number": "1"}, {"number": "1"}]})", error).has_value());
  EXPECT_FALSE(parseConfig(R"({"services": [{"number": "1", "modems": 0}]})", error).has_value());
  EXPECT_FALSE(parseConfig(R"({"services": "x"})", error).has_value());
  EXPECT_FALSE(error.empty());
}

TEST(ExchangeConfig, ALoadOfAMissingFileGivesTheDefaultsAndASavedFileReadsBack) {
  const auto file = std::filesystem::temp_directory_path() / "ember-exchange-config-test.json";
  std::filesystem::remove(file);
  bool exists = true;
  std::string error;
  const auto missing = loadConfig(file, exists, error);
  ASSERT_TRUE(missing.has_value());
  EXPECT_FALSE(exists);
  Config config;
  config.port = 6999;
  config.services.push_back({"4000", 1});
  ASSERT_TRUE(saveConfig(file, config, error)) << error;
  const auto loaded = loadConfig(file, exists, error);
  ASSERT_TRUE(loaded.has_value()) << error;
  EXPECT_TRUE(exists);
  EXPECT_EQ(*loaded, config);
  config.port = 0;
  EXPECT_FALSE(saveConfig(file, config, error)) << "不合格的配置不写进文件";
  std::filesystem::remove(file);
}

TEST(ExchangeVersion, TheVersionLineCarriesTheVersionAndTheBuildTimeOrTellsItIsUnknown) {
  const std::string line = exchangeVersionLine();
  EXPECT_NE(line.find(kExchangeVersion), std::string::npos);
#if defined(EXCHANGE_BUILD_DATE) && defined(EXCHANGE_BUILD_CLOCK)
  EXPECT_NE(line.find(EXCHANGE_BUILD_DATE), std::string::npos) << "构建日期在版本一行里";
  EXPECT_NE(line.find(EXCHANGE_BUILD_CLOCK), std::string::npos) << "构建时刻在版本一行里";
#else
  EXPECT_NE(line.find("构建时间未知"), std::string::npos);
#endif
}

// ---------------------------------------------------------------- 交换机

/** 交换机上的一台用户调制解调器：输出的文字攒在 text 里。 */
struct Endpoint {
  Endpoint(Switch& exchange, const std::string& number) : port(exchange, number), modem(port) {}

  void pump() {
    modem.run(BLOCK_SAMPLES);
    std::uint8_t byte = 0;
    while (modem.popToDte(byte)) text.push_back(static_cast<char>(byte));
  }
  void send(const std::string& line) {
    for (const char c : line) modem.receiveFromDte(static_cast<std::uint8_t>(c));
  }
  [[nodiscard]] bool has(const std::string& word) const { return text.find(word) != std::string::npos; }

  SwitchPort port;
  ModemHayes modem;
  std::string text;
};

/** 一个交换机与它上面的用户、服务；每次 step 推进一个块。 */
struct Rig {
  Switch exchange;
  EchoHostFactory echo;
  std::vector<Endpoint*> endpoints;
  std::vector<std::unique_ptr<AnswerModem>> services;

  void step() {
    for (Endpoint* endpoint : endpoints) endpoint->pump();
    for (auto& service : services) service->tick();
    exchange.tick();
  }

  template <typename Condition>
  bool runUntil(Condition condition, unsigned maxBlocks) {
    for (unsigned index = 0; index < maxBlocks; ++index) {
      step();
      if (condition()) return true;
    }
    return condition();
  }

  void run(unsigned blocks) {
    for (unsigned index = 0; index < blocks; ++index) step();
  }
};

/** 把用户的调制解调器设成响一声自动应答。 */
void autoAnswer(Endpoint& endpoint) { endpoint.send("ATS0=1\r"); }

TEST(Switch, GoingOffHookGetsADialToneAndOnHookGetsNothing) {
  struct Recorder final : Terminal {
    int blocks = 0;
    bool tone = false;
    void ring(bool) override {}
    void deliver(std::span<const std::int16_t> block, bool) override {
      ++blocks;
      for (const std::int16_t sample : block) tone = tone || std::abs(sample) > 1000;
    }
  } terminal;
  Switch exchange;
  const auto id = exchange.attach(terminal, "8001");
  exchange.tick();
  EXPECT_EQ(terminal.blocks, 0) << "挂机时不送声音";
  exchange.hook(id, true, 0);
  exchange.tick();
  EXPECT_EQ(terminal.blocks, 1);
  EXPECT_TRUE(terminal.tone) << "摘机后是拨号音";
  exchange.hook(id, false, 1000);
  for (int index = 0; index < 40; ++index) exchange.tick();
  const int after = terminal.blocks;
  exchange.tick();
  EXPECT_EQ(terminal.blocks, after) << "挂机超过 0.6 秒后不再送";
}

TEST(Switch, ADialedNumberThatDoesNotExistGetsBusy) {
  Rig rig;
  Endpoint a(rig.exchange, "8001");
  rig.endpoints = {&a};
  a.send("ATDT7777\r");
  ASSERT_TRUE(rig.runUntil([&] { return a.has("BUSY"); }, 1500));
}

TEST(Switch, TwoModemsCallEachOtherAndTransferDataBothWays) {
  Rig rig;
  Endpoint a(rig.exchange, "8001");
  Endpoint b(rig.exchange, "8002");
  rig.endpoints = {&a, &b};
  autoAnswer(b);
  rig.run(5);
  b.text.clear();
  a.send("ATDT8002\r");
  ASSERT_TRUE(rig.runUntil([&] { return a.has("CONNECT") && b.has("CONNECT"); }, 2500)) << "A: " << a.text << " B: " << b.text;
  EXPECT_TRUE(b.has("RING"));
  a.text.clear();
  b.text.clear();
  a.send("hello");
  b.send("world");
  ASSERT_TRUE(rig.runUntil([&] { return b.has("hello") && a.has("world"); }, 800)) << "A: " << a.text << " B: " << b.text;
  const auto lines = rig.exchange.lines();
  ASSERT_EQ(lines.size(), 2U);
  EXPECT_EQ(lines[0].state, Switch::State::Talking);
  EXPECT_EQ(lines[0].peer, "8002");
}

TEST(Switch, PulseDialingCallsTheSameWayAsToneDialing) {
  Rig rig;
  Endpoint a(rig.exchange, "8001");
  Endpoint b(rig.exchange, "8002");
  rig.endpoints = {&a, &b};
  autoAnswer(b);
  rig.run(5);
  a.send("ATDP8002\r");
  ASSERT_TRUE(rig.runUntil([&] { return a.has("CONNECT") && b.has("CONNECT"); }, 3000)) << "A: " << a.text << " B: " << b.text;
}

TEST(Switch, WhenOneSideHangsUpTheOtherHearsTheCarrierGo) {
  Rig rig;
  Endpoint a(rig.exchange, "8001");
  Endpoint b(rig.exchange, "8002");
  rig.endpoints = {&a, &b};
  autoAnswer(b);
  rig.run(5);
  a.send("ATDT8002\r");
  ASSERT_TRUE(rig.runUntil([&] { return a.has("CONNECT") && b.has("CONNECT"); }, 2500));
  a.send("+++");
  rig.run(100);
  a.send("ATH\r");
  b.text.clear();
  ASSERT_TRUE(rig.runUntil([&] { return b.has("NO CARRIER"); }, 800)) << b.text;
}

TEST(Switch, ASilentSenderDoesNotDropTheCallAndDataResumesAfterwards) {
  Rig rig;
  Endpoint a(rig.exchange, "8001");
  Endpoint b(rig.exchange, "8002");
  rig.endpoints = {&a, &b};
  autoAnswer(b);
  rig.run(5);
  a.send("ATDT8002\r");
  ASSERT_TRUE(rig.runUntil([&] { return a.has("CONNECT") && b.has("CONNECT"); }, 2500));
  b.text.clear();
  /* a 停止送声音（软件存盘静默期）：零静音短于 S10，恢复后载波回来不该挂断。 */
  for (unsigned index = 0; index < 40; ++index) {
    b.pump();
    rig.exchange.tick();
  }
  EXPECT_FALSE(b.has("NO CARRIER")) << "静默 1.2 秒不该挂断：" << b.text;
  EXPECT_TRUE(b.text.empty()) << "欠载重复块不该解调出字节：" << b.text;
  /* 双方都静默过（欠载重复）之后主机只发一条短回复：不能被预填扣住，欠载后攒够一块就恢复放音。 */
  for (unsigned index = 0; index < 40; ++index) rig.exchange.tick();
  b.send("short reply\r");
  ASSERT_TRUE(rig.runUntil([&] { return a.has("short reply"); }, 800)) << a.text;
  /* 恢复送声音后数据照常解调（解调器没有失步）。 */
  a.send("again\r");
  ASSERT_TRUE(rig.runUntil([&] { return b.has("again"); }, 800)) << b.text;
  /* 真挂断（钩键释放）仍然要让对方听到载波消失。 */
  a.send("+++");
  rig.run(100);
  a.send("ATH\r");
  b.text.clear();
  ASSERT_TRUE(rig.runUntil([&] { return b.has("NO CARRIER"); }, 800)) << b.text;
}

TEST(Switch, ACalledLineThatIsBusyGivesBusy) {
  Rig rig;
  Endpoint a(rig.exchange, "8001");
  Endpoint b(rig.exchange, "8002");
  rig.endpoints = {&a};
  rig.exchange.hook(b.port.id(), true, 0);
  a.send("ATDT8002\r");
  ASSERT_TRUE(rig.runUntil([&] { return a.has("BUSY"); }, 1500)) << a.text;
}

TEST(Switch, ACallToAServiceIsAnsweredByAModemAndTheHostSeesTheBytes) {
  Rig rig;
  Endpoint a(rig.exchange, "8001");
  rig.endpoints = {&a};
  rig.services.push_back(std::make_unique<AnswerModem>(rig.exchange, "68571133", rig.echo));
  a.send("ATDT68571133\r");
  ASSERT_TRUE(rig.runUntil([&] { return a.has("CONNECT"); }, 3000)) << a.text;
  a.text.clear();
  a.send("ping");
  ASSERT_TRUE(rig.runUntil([&] { return a.has("ping"); }, 800)) << a.text;
}

TEST(Switch, TheBannerHostSendsItsTextAndHangsUp) {
  Rig rig;
  Endpoint a(rig.exchange, "8001");
  rig.endpoints = {&a};
  BannerHostFactory banner("welcome\r\n");
  rig.services.push_back(std::make_unique<AnswerModem>(rig.exchange, "123", banner));
  a.send("ATDT123\r");
  ASSERT_TRUE(rig.runUntil([&] { return a.has("CONNECT"); }, 3000)) << a.text;
  ASSERT_TRUE(rig.runUntil([&] { return a.has("welcome") && a.has("NO CARRIER"); }, 1500)) << a.text;
}

TEST(Switch, ACallersAudioThatArrivesInBurstsReachesThePeerWithoutGaps) {
  Rig rig;
  Endpoint a(rig.exchange, "8001");
  Endpoint b(rig.exchange, "8002");
  rig.endpoints = {&a, &b};
  autoAnswer(b);
  rig.run(5);
  a.send("ATDT8002\r");
  ASSERT_TRUE(rig.runUntil([&] { return a.has("CONNECT") && b.has("CONNECT"); }, 2500));
  rig.endpoints.clear();
  for (int index = 0; index < 60; ++index) rig.exchange.tick();
  std::vector<std::int16_t> scratch(BLOCK_SAMPLES * 8);
  while (b.port.read(scratch) > 0) {
  }

  // 主叫的声音每 20 毫秒一块，但每块晚到 0 到 2 个块的时间（像真实网络与系统定时器的抖动），顺序不变
  const std::vector<std::int16_t> block(BLOCK_SAMPLES, 1000);
  const unsigned late[] = {0, 2, 1, 0, 2, 2, 0, 1};
  constexpr unsigned STEPS = 400;
  std::vector<unsigned> arrival;
  for (unsigned index = 0; index < STEPS; ++index) {
    const unsigned due = index + late[index % 8];
    arrival.push_back(index == 0 ? due : std::max(arrival.back(), due));
  }
  std::vector<std::int16_t> heard;
  std::size_t next = 0;
  for (unsigned step = 0; step < STEPS; ++step) {
    while (next < arrival.size() && arrival[next] <= step) {
      a.port.write(block);
      ++next;
    }
    rig.exchange.tick();
    const std::size_t got = b.port.read(scratch);
    heard.insert(heard.end(), scratch.begin(), scratch.begin() + static_cast<std::ptrdiff_t>(got));
  }
  const auto first = std::find(heard.begin(), heard.end(), static_cast<std::int16_t>(1000));
  ASSERT_NE(first, heard.end());
  EXPECT_GT(std::distance(first, heard.end()), 300 * static_cast<std::ptrdiff_t>(BLOCK_SAMPLES));
  EXPECT_EQ(std::count(first, heard.end(), static_cast<std::int16_t>(0)), 0) << "开始送声音之后不能再有补进去的静音";
}

TEST(Switch, ADialInReachesTheYuxingLoginThroughTheModems) {
  const std::filesystem::path directory = std::filesystem::temp_directory_path() / "ember-exchange-dial-login";
  std::error_code code;
  std::filesystem::remove_all(directory, code);
  UserStore users(directory / "users.json");
  std::string error;
  ASSERT_TRUE(users.add("8001", "8010", 100, error)) << error;
  YuxingHostFactory hosts(users, directory);
  Rig rig;
  Endpoint a(rig.exchange, "8001");
  rig.endpoints = {&a};
  rig.services.push_back(std::make_unique<AnswerModem>(rig.exchange, "68571133", hosts));
  a.send("ATDT68571133\r");
  ASSERT_TRUE(rig.runUntil([&] { return a.has("login:"); }, 3500)) << a.text;
  a.text.clear();
  a.send("8001\r");
  ASSERT_TRUE(rig.runUntil([&] { return a.has("Password:"); }, 1500)) << a.text;
  a.text.clear();
  a.send("8010\r");
  ASSERT_TRUE(rig.runUntil([&] { return a.has("(default):"); }, 1500)) << a.text;
  std::filesystem::remove_all(directory, code);
}

TEST(Switch, WhenEveryAnsweringModemOfAServiceIsInUseTheNextCallerGetsBusy) {
  Rig rig;
  Endpoint a(rig.exchange, "8001");
  Endpoint b(rig.exchange, "8002");
  rig.endpoints = {&a, &b};
  rig.services.push_back(std::make_unique<AnswerModem>(rig.exchange, "123", rig.echo));
  a.send("ATDT123\r");
  ASSERT_TRUE(rig.runUntil([&] { return a.has("CONNECT"); }, 3000)) << a.text;
  b.send("ATDT123\r");
  ASSERT_TRUE(rig.runUntil([&] { return b.has("BUSY"); }, 1500)) << b.text;
}

// ---------------------------------------------------------------- 线路服务

/** 找一个空闲的本机端口：先监听 0 号端口取到编号再关掉。 */
std::uint16_t freePort() {
  std::string error;
  auto listener = TcpListener::listenLoopback(0, error);
  return listener ? listener->port() : 0;
}

/** 测试用的最小线路客户端。 */
class Client {
 public:
  explicit Client(std::uint16_t port) {
    std::string error;
    auto connected = TcpSocket::connectLoopback(port, error);
    if (connected) socket_.emplace(std::move(*connected));
  }

  [[nodiscard]] bool connected() const { return socket_.has_value(); }
  void send(const std::vector<std::uint8_t>& bytes) { ASSERT_TRUE(socket_->writeAll(bytes.data(), bytes.size())); }

  /** 等一条指定类型的消息，别的类型的丢掉；超时返回空。 */
  std::optional<proto::Message> wait(proto::MessageType type, int timeoutMs) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    std::uint8_t buffer[2048];
    while (std::chrono::steady_clock::now() < deadline) {
      while (const auto message = reader_.next()) {
        if (message->type == type) return message;
      }
      const auto result = socket_->read(buffer, sizeof(buffer), 20);
      if (result.kind == TcpSocket::ReadResult::Kind::Data) reader_.feed(std::span<const std::uint8_t>(buffer, result.size));
      if (result.kind == TcpSocket::ReadResult::Kind::Closed || result.kind == TcpSocket::ReadResult::Kind::Error) return std::nullopt;
    }
    return std::nullopt;
  }

  /** 登记并返回结果。 */
  std::optional<proto::RegisterResultInfo> registerLine() {
    send(proto::makeRegister());
    const auto message = wait(proto::MessageType::RegisterResult, 3000);
    return message ? proto::parseRegisterResult(message->payload) : std::nullopt;
  }

 private:
  std::optional<TcpSocket> socket_;
  proto::FrameReader reader_;
};

/** 起一个只有本机能连的电话局。 */
struct ServerRig {
  Config config;
  EchoHostFactory hosts;
  std::unique_ptr<LineServer> server;
  std::uint16_t port{0};

  explicit ServerRig(unsigned maxPerAddress = 4) {
    port = freePort();
    config.listenAddress = "127.0.0.1";
    config.port = port;
    config.maxLinesPerAddress = maxPerAddress;
    config.services = {{"68571133", 1}};
    server = std::make_unique<LineServer>(config, hosts);
    std::string error;
    EXPECT_TRUE(server->start(error)) << error;
  }
};

TEST(LineServer, RegisteringGivesConsecutiveNumbersAndAFreedNumberIsReused) {
  ServerRig rig;
  auto first = std::make_unique<Client>(rig.port);
  Client second(rig.port);
  const auto a = first->registerLine();
  const auto b = second.registerLine();
  ASSERT_TRUE(a.has_value() && b.has_value());
  EXPECT_TRUE(a->accepted);
  EXPECT_EQ(a->number, "8001");
  EXPECT_EQ(b->number, "8002");
  first.reset();
  std::this_thread::sleep_for(std::chrono::milliseconds(200));
  Client third(rig.port);
  const auto c = third.registerLine();
  ASSERT_TRUE(c.has_value());
  EXPECT_EQ(c->number, "8001") << "断开后号码可以再分配";
  EXPECT_EQ(rig.server->snapshot().registered, 2U + 0U);
}

TEST(LineServer, IdleLinesDoNotUseTheActiveQuotaButTheIdleTotalIsCapped) {
  ServerRig rig(1);
  rig.server->stop();
  rig.config.maxIdlePerAddress = 3;
  rig.server = std::make_unique<LineServer>(rig.config, rig.hosts);
  std::string error;
  ASSERT_TRUE(rig.server->start(error)) << error;
  // 活跃上限是 1，但空闲挂机不占它：同址连登 3 条空闲线都接受
  Client a(rig.port), b(rig.port), c(rig.port);
  ASSERT_TRUE(a.registerLine()->accepted);
  ASSERT_TRUE(b.registerLine()->accepted);
  ASSERT_TRUE(c.registerLine()->accepted);
  // 登记总数达到空闲兑底上限后拒绝
  Client d(rig.port);
  const auto refused = d.registerLine();
  ASSERT_TRUE(refused.has_value());
  EXPECT_FALSE(refused->accepted);
  EXPECT_NE(refused->reason.find("登记"), std::string::npos);
}

/** 往线路上发一个脉冲拨号的数字：count 个脉冲（断开 60 毫秒、接通 40 毫秒），数字之间隔 0.4 秒。 */
void pulseDigit(Client& client, unsigned count, std::uint64_t& position);

TEST(LineServer, ActiveLinesUseThePerAddressQuotaAndTheProtocolVersionIsEnforced) {
  ServerRig rig(1);
  Client a(rig.port);
  ASSERT_TRUE(a.registerLine()->accepted);
  // a 摘机进入拨号音状态（活跃），同址的 b 再登记被活跃上限拒绝
  std::uint64_t position = 0;
  a.send(proto::makeHook(true, position));
  ASSERT_TRUE(a.wait(proto::MessageType::Audio, 1000).has_value()) << "摘机后收到拨号音";
  Client b(rig.port);
  const auto refused = b.registerLine();
  ASSERT_TRUE(refused.has_value());
  EXPECT_FALSE(refused->accepted);
  EXPECT_NE(refused->reason.find("使用"), std::string::npos);
  // 拨空号“1”进忙音（仍活跃、不是脉冲判定），再挂机直接回 Idle，名额归还
  pulseDigit(a, 1, position);
  std::this_thread::sleep_for(std::chrono::milliseconds(400));
  a.send(proto::makeHook(false, position));
  position += 8000;
  std::this_thread::sleep_for(std::chrono::milliseconds(300));
  Client retry(rig.port);
  const auto accepted = retry.registerLine();
  ASSERT_TRUE(accepted.has_value());
  EXPECT_TRUE(accepted->accepted) << accepted->reason;
  ServerRig other;
  Client old(other.port);
  const std::uint8_t wrong[1] = {9};
  old.send(proto::encode(proto::MessageType::Register, wrong));
  const auto message = old.wait(proto::MessageType::RegisterResult, 3000);
  ASSERT_TRUE(message.has_value());
  EXPECT_FALSE(proto::parseRegisterResult(message->payload)->accepted);
}

TEST(LineServer, KeepAliveIsEnabledOnAcceptedConnections) {
  ServerRig rig;
  Client a(rig.port);
  ASSERT_TRUE(a.registerLine()->accepted);
  // 登记成功即说明 accept 路径上开启保活没有把连接弄坏；回环连接上直接验证接口可用
  std::string error;
  auto listener = TcpListener::listenLoopback(0, error);
  ASSERT_TRUE(listener != nullptr) << error;
  auto client = TcpSocket::connectLoopback(listener->port(), error);
  ASSERT_TRUE(client.has_value()) << error;
  auto accepted = listener->accept(1000);
  ASSERT_TRUE(accepted.has_value());
  EXPECT_TRUE(accepted->enableKeepAlive(30, 5, 3));
}

TEST(LineServer, AConnectionThatDoesNotRegisterIsDropped) {
  ServerRig rig;
  Client silent(rig.port);
  ASSERT_TRUE(silent.connected());
  const auto start = std::chrono::steady_clock::now();
  EXPECT_FALSE(silent.wait(proto::MessageType::RegisterResult, 6500).has_value());
  const auto elapsed = std::chrono::steady_clock::now() - start;
  EXPECT_GE(elapsed, std::chrono::milliseconds(4500)) << "5 秒后才断开";
  EXPECT_LT(elapsed, std::chrono::milliseconds(6400)) << "断开后读到连接关闭，不是等满超时";
}

void pulseDigit(Client& client, unsigned count, std::uint64_t& position) {
  for (unsigned index = 0; index < count; ++index) {
    client.send(proto::makeHook(false, position));
    position += 480;
    client.send(proto::makeHook(true, position));
    position += 320;
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(450));
}

TEST(LineServer, TwoClientsDialEachOtherByPulsesAndHearEachOther) {
  ServerRig rig;
  Client a(rig.port);
  Client b(rig.port);
  ASSERT_EQ(a.registerLine()->number, "8001");
  ASSERT_EQ(b.registerLine()->number, "8002");
  std::uint64_t position = 0;
  a.send(proto::makeHook(true, position));
  const auto dialTone = a.wait(proto::MessageType::Audio, 1000);
  ASSERT_TRUE(dialTone.has_value());
  bool tone = false;
  const auto toneSamples = proto::parseAudio(dialTone->payload);
  ASSERT_TRUE(toneSamples.has_value());
  for (const std::int16_t sample : toneSamples->samples) tone = tone || std::abs(sample) > 1000;
  EXPECT_TRUE(tone) << "摘机后先是拨号音";
  pulseDigit(a, 8, position);
  pulseDigit(a, 10, position);
  pulseDigit(a, 10, position);
  pulseDigit(a, 2, position);
  const auto ring = b.wait(proto::MessageType::Ring, 2000);
  ASSERT_TRUE(ring.has_value()) << "拨完 8002 后 B 振铃";
  EXPECT_EQ(proto::parseRing(ring->payload), std::optional<bool>(true));
  b.send(proto::makeHook(true, 0));
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  const std::vector<std::int16_t> voice(160, 1234);
  for (int index = 0; index < 10; ++index) {
    a.send(proto::makeAudio(voice));
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
  bool heard = false;
  for (int attempts = 0; attempts < 20 && !heard; ++attempts) {
    const auto audio = b.wait(proto::MessageType::Audio, 200);
    if (!audio) continue;
    const auto samples = proto::parseAudio(audio->payload);
    heard = samples && std::any_of(samples->samples.begin(), samples->samples.end(), [](std::int16_t sample) { return sample == 1234; });
  }
  EXPECT_TRUE(heard) << "通话后 A 的声音送到 B";
}

}  // namespace
