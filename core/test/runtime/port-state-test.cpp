/*
 * ------------------------------------------------------------------------
 * 名称：port-state-test.cpp
 * 说明：存档里的端口记录的用例：写在主机状态前面、读出来、没有记录的旧存档与不完整的记录。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：无
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

#include "logic/runtime/port-state.hpp"

namespace {

namespace hw = ember::contracts::hardware;
using ember::logic::runtime::decodePortState;
using ember::logic::runtime::encodePortState;

std::vector<std::uint8_t> machineBytes() { return {'Y', 'U', 'X', 'M', 1, 2, 3, 4, 5}; }

TEST(PortState, PortsAreWrittenInFrontOfTheMachineStateAndReadBack) {
  const hw::PortConfig ports{{"pad1", "joypad"}, {"pad2", "mouse"}, {"parallel", "printer"}};
  const std::vector<std::uint8_t> bytes = encodePortState(ports, machineBytes());
  const auto decoded = decodePortState(bytes);
  ASSERT_EQ(decoded.ports.size(), 3U);
  EXPECT_EQ(decoded.ports[1].port, "pad2");
  EXPECT_EQ(decoded.ports[1].device, "mouse");
  EXPECT_EQ(decoded.ports[2].device, "printer");
  EXPECT_EQ(std::vector<std::uint8_t>(decoded.machine.begin(), decoded.machine.end()), machineBytes());
}

TEST(PortState, NoPortsLeaveTheMachineStateUntouched) {
  EXPECT_EQ(encodePortState({}, machineBytes()), machineBytes());
  const std::vector<std::uint8_t> bytes = machineBytes();
  const auto decoded = decodePortState(bytes);
  EXPECT_TRUE(decoded.ports.empty()) << "没有记录的存档整个当作主机状态";
  EXPECT_EQ(std::vector<std::uint8_t>(decoded.machine.begin(), decoded.machine.end()), bytes);
}

TEST(PortState, ATruncatedRecordIsTreatedAsNoRecord) {
  std::vector<std::uint8_t> bytes = encodePortState({{"pad1", "joypad"}, {"pad2", "mouse"}}, machineBytes());
  bytes.resize(10);
  const auto decoded = decodePortState(bytes);
  EXPECT_TRUE(decoded.ports.empty());
  EXPECT_EQ(decoded.machine.size(), bytes.size()) << "不完整的记录不丢任何字节，整个交给主机去判断";
  EXPECT_TRUE(decodePortState({}).ports.empty());
}

TEST(PortState, AnEmptyMachineStateStillRoundTrips) {
  const auto decoded = decodePortState(encodePortState({{"serial", "none"}}, {}));
  ASSERT_EQ(decoded.ports.size(), 1U);
  EXPECT_EQ(decoded.ports[0].device, "none");
  EXPECT_TRUE(decoded.machine.empty());
}

}  /* namespace */
