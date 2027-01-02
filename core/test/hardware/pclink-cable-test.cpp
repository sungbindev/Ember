/*
 * ------------------------------------------------------------------------
 * 名称：pclink-cable-test.cpp
 * 说明：PC 通讯电缆的直接测试：用只实现契约的宿主目录替身，按学习机端的半字节握手
 *       驱动电缆，核对请求/响应事务、读文件的数据块下载与出错码。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-17
 * 备注：宿主替身用内存文件；学习机端的发送/接收按 PCLINK 的相位约定模拟。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "contracts/hardware/pclink-host.hpp"
#include "logic/hardware/pclink-cable/pclink-cable.hpp"

namespace {

namespace hw = ember::contracts::hardware;
using ember::logic::hardware::PcLinkCable;

/** 内存文件系统的宿主替身：一个文件、一个句柄，记下打开的路径。 */
class FakeHost final : public hw::PcLinkHost {
 public:
  std::string openedPath;
  std::vector<std::uint8_t> fileData;
  std::uint16_t sectorsPerCluster = 4;
  std::uint16_t bytesPerSector = 512;
  std::uint16_t freeClusters = 100;
  std::uint16_t totalClusters = 200;
  int error = 0;

  bool ready() const override { return true; }
  int lastError() const override { return error; }
  int open(const std::string& path, bool) override {
    openedPath = path;
    position = 0;
    return 0;
  }
  int create(const std::string& path) override {
    openedPath = path;
    position = 0;
    return 0;
  }
  void close(int) override {}
  std::string handlePath(int) const override { return openedPath; }
  int read(int, std::uint8_t* buffer, int count) override {
    const int got = std::min<int>(count, static_cast<int>(fileData.size()) - position);
    if (got <= 0) return 0;
    std::memcpy(buffer, fileData.data() + position, static_cast<std::size_t>(got));
    position += got;
    return got;
  }
  int write(int, const std::uint8_t*, int count) override { return count; }
  std::int64_t seek(int, std::int64_t offset, int method) override {
    position = method == 0 ? static_cast<int>(offset) : position;
    return position;
  }
  std::int64_t tell(int) override { return position; }
  std::int64_t fileSize(int) override { return static_cast<std::int64_t>(fileData.size()); }
  bool truncate(int) override { return true; }
  bool setDateTime(int, std::uint16_t, std::uint16_t) override { return true; }
  bool remove(const std::string&) override { return true; }
  bool rename(const std::string&, const std::string&) override { return true; }
  bool makeDir(const std::string&) override { return true; }
  bool removeDir(const std::string&) override { return true; }
  bool isDir(const std::string&) override { return true; }
  int attribute(const std::string&) override { return 0x20; }
  bool setAttribute(const std::string&, std::uint8_t) override { return true; }
  int findFirst(const std::string&, std::uint8_t, hw::PcLinkFileInfo&) override { return -1; }
  bool findNext(int, hw::PcLinkFileInfo&) override { return false; }
  void findClose(int) override {}
  void driveSize(std::uint16_t& spc, std::uint16_t& bps, std::uint16_t& freeC, std::uint16_t& total) override {
    spc = sectorsPerCluster;
    bps = bytesPerSector;
    freeC = freeClusters;
    total = totalClusters;
  }

 private:
  int position = 0;
};

/** 学习机端的并口助手：按 PCLINK 的相位约定发送/接收字节。 */
class BbgSide {
 public:
  explicit BbgSide(PcLinkCable& cable) : cable_(cable) {}

  void sendByte(std::uint8_t byte) {
    cable_.writeData(static_cast<std::uint8_t>(byte | 0x10));
    cable_.writeData(static_cast<std::uint8_t>(byte >> 4));
  }

  std::uint8_t recvByte() {
    cable_.writeData(0x10);
    const std::uint8_t low = nibble();
    cable_.writeData(0x0F);
    const std::uint8_t high = nibble();
    return static_cast<std::uint8_t>((high << 4) | low);
  }

 private:
  std::uint8_t nibble() const {
    std::uint8_t value = 0;
    if (!cable_.error()) value |= 0x01;
    if (cable_.select()) value |= 0x02;
    if (cable_.paperOut()) value |= 0x04;
    if (!cable_.ack()) value |= 0x08;
    return value;
  }

  PcLinkCable& cable_;
};

/** 发起一次事务：发请求字节与 16 字节通道块，返回响应（结束字节 + 14 字节通道块）。 */
std::vector<std::uint8_t> transact(BbgSide& side, const std::array<std::uint8_t, 16>& channel) {
  side.sendByte(0x01);
  for (std::uint8_t byte : channel) side.sendByte(byte);
  std::vector<std::uint8_t> response;
  response.push_back(side.recvByte());
  for (int i = 0; i < 14; ++i) response.push_back(side.recvByte());
  return response;
}

}  // namespace

TEST(PcLinkCable, NotConnectedIgnoresData) {
  FakeHost host;
  PcLinkCable cable(&host);
  cable.setConnected(false);
  cable.writeData(0x11);
  EXPECT_FALSE(cable.attached());
  EXPECT_FALSE(cable.busyN());
}

TEST(PcLinkCable, DriveSizeTransactionReturnsGeometry) {
  FakeHost host;
  PcLinkCable cable(&host);
  cable.setConnected(true);
  BbgSide side(cable);
  std::array<std::uint8_t, 16> channel{};
  channel[0] = 11;  // FILE_DRIVE_SIZE
  const auto response = transact(side, channel);
  ASSERT_EQ(response.size(), 15u);
  EXPECT_EQ(response[0], 0x00);          // 结束字节
  EXPECT_EQ(response[1 + 0x0B], 0x00);   // 出错码 0
  // 原版 GET_DISK_SIZE 回填序：+3=每簇扇区、+5=每扇区字节、+7=空闲簇、+9=总簇。
  EXPECT_EQ(response[1 + 3] | (response[1 + 4] << 8), 4);
  EXPECT_EQ(response[1 + 5] | (response[1 + 6] << 8), 512);
  EXPECT_EQ(response[1 + 7] | (response[1 + 8] << 8), 100);
  EXPECT_EQ(response[1 + 9] | (response[1 + 10] << 8), 200);
}

TEST(PcLinkCable, OpenResolvesNameAndReturnsHandle) {
  FakeHost host;
  PcLinkCable cable(&host);
  cable.setConnected(true);
  BbgSide side(cable);
  std::array<std::uint8_t, 16> channel{};
  channel[0] = 1;  // FILE_OPEN
  std::memcpy(channel.data() + 5, "HELLO   TXT", 11);
  const auto response = transact(side, channel);
  EXPECT_EQ(response[0], 0x00);
  EXPECT_EQ(response[1 + 0x0B], 0x00);
  EXPECT_EQ(host.openedPath, "HELLO.TXT");
  EXPECT_EQ(response[1 + 0x0C], 0x00);  // 句柄 0
}

TEST(PcLinkCable, UnknownFunctionReturnsErrorOne) {
  FakeHost host;
  PcLinkCable cable(&host);
  cable.setConnected(true);
  BbgSide side(cable);
  std::array<std::uint8_t, 16> channel{};
  channel[0] = 200;
  const auto response = transact(side, channel);
  EXPECT_EQ(response[0], 0x00);
  EXPECT_EQ(response[1 + 0x0B], 0x01);
}

TEST(PcLinkCable, ReadDownloadsBlockThenResponds) {
  FakeHost host;
  host.fileData = {0xAA, 0xBB, 0xCC, 0xDD};
  PcLinkCable cable(&host);
  cable.setConnected(true);
  BbgSide side(cable);
  std::array<std::uint8_t, 16> channel{};
  channel[0] = 2;      // FILE_READ
  channel[2] = 5;      // 页号
  channel[3] = 0x00;   // 缓冲地址 $1000
  channel[4] = 0x10;
  channel[5] = 4;      // 读 4 字节
  side.sendByte(0x01);
  for (std::uint8_t byte : channel) side.sendByte(byte);
  EXPECT_EQ(side.recvByte(), 0x08);
  EXPECT_EQ(side.recvByte(), 5);
  EXPECT_EQ(side.recvByte(), 0x0B);
  const int count = (side.recvByte() << 8) | side.recvByte();
  const int address = (side.recvByte() << 8) | side.recvByte();
  EXPECT_EQ(count, 4);
  EXPECT_EQ(address, 0x1000);
  std::vector<std::uint8_t> data;
  for (int i = 0; i < count; ++i) data.push_back(side.recvByte());
  EXPECT_EQ(data, (std::vector<std::uint8_t>{0xAA, 0xBB, 0xCC, 0xDD}));
  EXPECT_EQ(side.recvByte(), 0x00);
  std::vector<std::uint8_t> response;
  for (int i = 0; i < 14; ++i) response.push_back(side.recvByte());
  EXPECT_EQ(response[0x0B], 0x00);
  EXPECT_EQ(response[5] | (response[6] << 8), 4);  // 实际读到 4 字节
}

TEST(PcLinkCable, GetDirDownloadsPathWithoutChangingPage) {
  FakeHost host;
  PcLinkCable cable(&host);
  cable.setConnected(true);
  BbgSide side(cable);
  std::array<std::uint8_t, 16> channel{};
  channel[0] = 19;     // FILE_GET_DIR
  channel[2] = 7;      // 调用方页，应原样保留
  side.sendByte(0x01);
  for (std::uint8_t byte : channel) side.sendByte(byte);
  // 原版 GET_DIR 不发 $08：第一个服务端字节就是 $0B 块头。
  EXPECT_EQ(side.recvByte(), 0x0B);
  const int count = (side.recvByte() << 8) | side.recvByte();
  const int address = (side.recvByte() << 8) | side.recvByte();
  EXPECT_EQ(address, 0x0140);
  EXPECT_EQ(count, 2);  // 根目录 "\" + 结束 0
  std::vector<std::uint8_t> data;
  for (int i = 0; i < count; ++i) data.push_back(side.recvByte());
  EXPECT_EQ(data, (std::vector<std::uint8_t>{'\\', 0}));
  EXPECT_EQ(side.recvByte(), 0x00);
  std::vector<std::uint8_t> response;
  for (int i = 0; i < 14; ++i) response.push_back(side.recvByte());
  EXPECT_EQ(response[0x0B], 0x00);
  EXPECT_EQ(response[2], 7);  // 页字段不被改写
  EXPECT_EQ(response[3] | (response[4] << 8), 0x0140);
}