/*
 * ------------------------------------------------------------------------
 * 名称：modem-manager-test.cpp
 * 说明：调制解调器服务的测试：启动时按保存的设置连接、设置的校验与保存、保存失败仍然生效、关闭后不再发事件。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：设置存取与电话线连接用测试里的假对象，不碰文件与网络。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <memory>

#include "../support/runtime-test-support.hpp"
#include "contracts/modem/modem-service.hpp"
#include "logic/modem/modem-manager.hpp"
#include "shared/errors/core-error.hpp"

namespace {

namespace api = ember::contracts::modem;

class FakeStore final : public api::LineStore {
 public:
  std::optional<api::LineSetting> load() override { return stored; }
  bool exists() const override { return fileExists; }
  bool save(const std::optional<api::LineSetting>& line, std::string& failure) override {
    ++saves;
    if (failSave) {
      failure = "磁盘已满";
      return false;
    }
    stored = line;
    return true;
  }
  std::optional<api::LineSetting> stored;
  /** 设置文件是否存在：默认存在，不走默认设置。 */
  bool fileExists = true;
  bool failSave = false;
  int saves = 0;
};

class FakeConnection final : public api::LineConnection {
 public:
  void start(const api::LineSetting& line) override {
    started = line;
    ++starts;
  }
  void stop() override { ++stops; }
  api::LineStatus status() const override { return {}; }
  void setStatusHandler(std::function<void()> next) override { handler = std::move(next); }
  std::optional<api::LineSetting> started;
  int starts = 0;
  int stops = 0;
  std::function<void()> handler;
};

api::LineSetting lineOf(const std::string& host) {
  api::LineSetting line;
  line.host = host;
  line.port = 6860;
  return line;
}

struct Fixture {
  std::shared_ptr<FakeStore> store = std::make_shared<FakeStore>();
  std::shared_ptr<FakeConnection> connection = std::make_shared<FakeConnection>();
  std::shared_ptr<ember::test::SyncEventSink> events = std::make_shared<ember::test::SyncEventSink>();
  ember::logic::modem::ModemManager manager{store, connection, nullptr, events};
};

TEST(ModemManager, StartConnectsWithTheSavedLine) {
  Fixture fixture;
  fixture.store->stored = lineOf("saved.example");
  fixture.manager.start();
  ASSERT_TRUE(fixture.connection->started.has_value());
  EXPECT_EQ(fixture.connection->started->host, "saved.example");
  EXPECT_EQ(fixture.manager.getLine().line->host, "saved.example");
}

TEST(ModemManager, StartWithoutASavedLineDoesNotConnect) {
  Fixture fixture;
  fixture.manager.start();
  EXPECT_EQ(fixture.connection->starts, 0);
  EXPECT_FALSE(fixture.manager.getLine().line.has_value());
}

TEST(ModemManager, StartWhenNothingWasEverSavedConnectsToTheDefaultLineWithoutWritingTheFile) {
  Fixture fixture;
  fixture.store->fileExists = false;
  fixture.manager.start();
  ASSERT_TRUE(fixture.connection->started.has_value());
  EXPECT_EQ(fixture.connection->started->host, "112.126.58.130");
  EXPECT_EQ(fixture.connection->started->port, 6860);
  EXPECT_EQ(fixture.manager.getLine().line->host, "112.126.58.130");
  EXPECT_EQ(fixture.store->saves, 0);
}

TEST(ModemManager, GetLineAlwaysTellsTheDefaultLine) {
  Fixture fixture;
  fixture.store->stored = lineOf("saved.example");
  fixture.manager.start();
  const auto result = fixture.manager.getLine();
  EXPECT_EQ(result.line->host, "saved.example");
  EXPECT_EQ(result.defaultLine.host, "112.126.58.130");
  EXPECT_EQ(result.defaultLine.port, 6860);
}

TEST(ModemManager, SetLineSavesConnectsAndPublishesTheChange) {
  Fixture fixture;
  fixture.manager.start();
  api::ModemSetLineParams params;
  params.line = lineOf("new.example");
  const auto result = fixture.manager.setLine(params);
  EXPECT_EQ(result.line->host, "new.example");
  EXPECT_EQ(fixture.store->stored->host, "new.example");
  EXPECT_EQ(fixture.connection->started->host, "new.example");
  EXPECT_EQ(fixture.events->count(std::string(api::MODEM_LINE_CHANGED_EVENT)), 1);
}

TEST(ModemManager, SettingTheSameLineAgainDoesNothing) {
  Fixture fixture;
  fixture.manager.start();
  api::ModemSetLineParams params;
  params.line = lineOf("same.example");
  fixture.manager.setLine(params);
  fixture.manager.setLine(params);
  EXPECT_EQ(fixture.store->saves, 1);
  EXPECT_EQ(fixture.connection->starts, 1);
}

TEST(ModemManager, AnEmptyLineStopsTheConnection) {
  Fixture fixture;
  fixture.store->stored = lineOf("saved.example");
  fixture.manager.start();
  const int stopsBefore = fixture.connection->stops;
  fixture.manager.setLine({});
  EXPECT_EQ(fixture.connection->stops, stopsBefore + 1);
  EXPECT_FALSE(fixture.store->stored.has_value());
}

TEST(ModemManager, InvalidSettingsAreRejectedAndNothingChanges) {
  Fixture fixture;
  fixture.manager.start();
  for (const auto& bad : {lineOf(""), lineOf("a b"), lineOf("a\tb")}) {
    api::ModemSetLineParams params;
    params.line = bad;
    try {
      fixture.manager.setLine(params);
      FAIL() << "应当抛出 modem.invalidLine";
    } catch (const ember::shared::CoreError& error) {
      EXPECT_EQ(error.code(), api::ERROR_INVALID_LINE);
    }
  }
  EXPECT_EQ(fixture.store->saves, 0);
  EXPECT_EQ(fixture.connection->starts, 0);
}

TEST(ModemManager, ASaveFailureStillTakesEffectForThisRun) {
  Fixture fixture;
  fixture.manager.start();
  fixture.store->failSave = true;
  api::ModemSetLineParams params;
  params.line = lineOf("fail.example");
  try {
    fixture.manager.setLine(params);
    FAIL() << "应当抛出 modem.saveFailed";
  } catch (const ember::shared::CoreError& error) {
    EXPECT_EQ(error.code(), api::ERROR_SAVE_FAILED);
  }
  EXPECT_EQ(fixture.connection->started->host, "fail.example");
  EXPECT_EQ(fixture.manager.getLine().line->host, "fail.example");
}

TEST(ModemManager, ConnectionStatusChangesArePublishedUntilShutdown) {
  Fixture fixture;
  fixture.manager.start();
  fixture.connection->handler();
  EXPECT_EQ(fixture.events->count(std::string(api::MODEM_LINE_CHANGED_EVENT)), 1);
  fixture.manager.shutdown();
  EXPECT_EQ(fixture.connection->stops, 1);
  EXPECT_FALSE(static_cast<bool>(fixture.connection->handler));
}

}  // namespace
