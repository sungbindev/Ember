/*
 * ------------------------------------------------------------------------
 * 名称：shugart-floppy-test.cpp
 * 说明：标准接口软驱位流控制器：脉冲步进与方向、0 道钳位、磁头选择、马达、
 *       无盘写保护、读锁存器逐位凑字节、写模式把写寄存器逐位移到盘上。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-25
 * 备注：用一张手工拼的 WOZ2 双面盘（磁道 0 存 D5 AA 两个字节，位单元 14×125ns）。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <vector>

#include "logic/hardware/floppy-drive/standard-floppy-drive.hpp"
#include "logic/hardware/scheduler/master-scheduler.hpp"
#include "logic/hardware/shugart-floppy/shugart-floppy.hpp"

namespace {

namespace hw = ember::contracts::hardware;
using ember::logic::hardware::ShugartFloppy;
using ember::logic::hardware::StandardFloppyDrive;

/** 主时钟 8MHz 时一个位单元（1750ns）占 14 个主时钟周期。 */
constexpr double MASTER_HZ = 8'000'000.0;
constexpr hw::MasterTime TICKS_PER_BIT = 14;

void put32(std::vector<std::uint8_t>& out, std::uint32_t value) {
  for (unsigned i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
}

/** 拼一张 WOZ2 盘：磁道槽 0 在第 3 块，存 bits 给出的位序列（高位在前）。 */
std::vector<std::uint8_t> makeWoz(const std::vector<std::uint8_t>& data, std::size_t bitCount) {
  std::vector<std::uint8_t> out;
  for (const char c : std::string("WOZ2")) out.push_back(static_cast<std::uint8_t>(c));
  out.insert(out.end(), {0xFF, 0x0A, 0x0D, 0x0A, 0, 0, 0, 0});
  /* INFO */
  for (const char c : std::string("INFO")) out.push_back(static_cast<std::uint8_t>(c));
  put32(out, 60);
  std::vector<std::uint8_t> info(60, 0);
  info[0] = 2;
  info[1] = 2;
  info[37] = 2;
  info[39] = 14;
  out.insert(out.end(), info.begin(), info.end());
  /* TMAP：槽 0 指向磁道 0，其余没有。 */
  for (const char c : std::string("TMAP")) out.push_back(static_cast<std::uint8_t>(c));
  put32(out, 160);
  for (unsigned i = 0; i < 160; ++i) out.push_back(i == 0 ? 0 : 0xFF);
  /* TRKS：160 项表，磁道 0 在第 3 块。 */
  for (const char c : std::string("TRKS")) out.push_back(static_cast<std::uint8_t>(c));
  put32(out, static_cast<std::uint32_t>(160 * 8 + data.size()));
  for (unsigned i = 0; i < 160; ++i) {
    if (i == 0) {
      out.push_back(3);
      out.push_back(0);
      out.push_back(1);
      out.push_back(0);
      put32(out, static_cast<std::uint32_t>(bitCount));
    } else {
      out.insert(out.end(), 8, 0);
    }
  }
  out.insert(out.end(), data.begin(), data.end());
  return out;
}

struct Rig {
  ember::logic::hardware::MasterScheduler scheduler;
  StandardFloppyDrive drive;
  ShugartFloppy controller{scheduler, MASTER_HZ};
  Rig() { controller.attachDrive(&drive); }
};

TEST(ShugartFloppy, TheHeadStepsOneCylinderPerPulseAndClampsAtZero) {
  Rig rig;
  rig.controller.reset(true);
  rig.controller.read(0x05); /* 向外 */
  rig.controller.read(0x03);
  rig.controller.read(0x02);
  rig.controller.read(0x03);
  EXPECT_EQ(rig.controller.cylinder(), 0U) << "0 道向外钳位（端挡块）";
  rig.controller.read(0x04); /* 向里 */
  rig.controller.read(0x02);
  rig.controller.read(0x03);
  EXPECT_EQ(rig.controller.cylinder(), 1U);
  rig.controller.read(0x02);
  rig.controller.read(0x03);
  EXPECT_EQ(rig.controller.cylinder(), 2U);
  rig.controller.read(0x00);
  EXPECT_EQ(rig.controller.head(), 1U);
  rig.controller.read(0x01);
  EXPECT_EQ(rig.controller.head(), 0U);
}

TEST(ShugartFloppy, WithoutADiskTheProtectSenseReadsHigh) {
  Rig rig;
  rig.controller.reset(true);
  rig.controller.read(0x09); /* 马达开 */
  EXPECT_TRUE(rig.controller.motorOn());
  rig.controller.read(0x0D); /* Q6 高 */
  EXPECT_EQ(rig.controller.read(0x0E), 0x80) << "没有盘片时写保护位为 1（Q6 高 Q7 低读 $560E）";
}

TEST(ShugartFloppy, TheLatchAssemblesAByteFromTheBitStream) {
  Rig rig;
  rig.drive.insertImage(makeWoz({0xD5, 0xAA}, 16), false, "test.woz");
  rig.controller.reset(true);
  rig.controller.read(0x09); /* 马达开 */
  rig.scheduler.advance(TICKS_PER_BIT * 8 + 1);
  EXPECT_EQ(rig.controller.read(0x0C), 0xD5);
  rig.scheduler.advance(TICKS_PER_BIT * 8 + 1);
  EXPECT_EQ(rig.controller.read(0x0C), 0xAA);
}

TEST(ShugartFloppy, WriteModeShiftsTheWriteRegisterOntoTheDisk) {
  Rig rig;
  rig.drive.insertImage(makeWoz({0xD5, 0xAA}, 16), false, "test.woz");
  rig.controller.reset(true);
  rig.controller.read(0x09); /* 马达开 */
  rig.controller.read(0x0F); /* Q7 高：写 */
  rig.controller.read(0x0D); /* Q6 高 */
  rig.controller.write(0x0D, 0xFF); /* Q6、Q7 都高时装入写寄存器 */
  rig.scheduler.advance(TICKS_PER_BIT * 8 + 1);
  rig.controller.read(0x0C); /* 一次访问让盘片转到此刻，把写寄存器的位写下去 */
  EXPECT_EQ(rig.drive.readByte(3 * 512), 0xFF) << "写寄存器的 8 个 1 移到盘上";
  EXPECT_TRUE(rig.drive.modified());
}

}  /* namespace */