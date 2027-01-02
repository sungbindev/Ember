/*
 * ------------------------------------------------------------------------
 * 名称：bbg-input-lines.hpp
 * 说明：主机型号 bbg（步步高学习机）的 $4016-$4017 接线与鼠标的信号线，供共用输入口
 *       （bootstrap/hardware/input-port.hpp）组装。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-04
 * 备注：读 $4016：位 0 是手柄 1 的数据线，其余位为 0，同时让鼠标记一次读 $4016；
 *       读 $4017：位 5-7 为 1，位 1-4 是键盘当前半边的 4 个键，
 *       位 0 是手柄口 2 的数据线：插手柄时由手柄驱动（FC 兼容模式的游戏按标准接法读手柄 2），
 *       插鼠标时由鼠标驱动（鼠标与手柄共用这个 15 针插座的这根线）；
 *       写 $4016：位 0 是手柄的锁存线，整个字节同时给键盘与鼠标；写 $4017：APU 的帧计数器；
 *       鼠标插在 15 针的手柄口 2 插座上（真机事实，用户告知），机内经键盘控制芯片接到这组线上；
 *       手柄口 2 上没有接鼠标时读 $4016 不让鼠标记读，鼠标不会接通；
 *       读 $4016、$4017 会推进手柄与鼠标，不是无副作用的。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "bootstrap/hardware/input-port.hpp"
#include "contracts/hardware/bus-device.hpp"
#include "contracts/hardware/input-port-device.hpp"
#include "logic/hardware/joypad/joypad.hpp"
#include "logic/hardware/mouse-bbg/mouse-bbg.hpp"

namespace ember::bootstrap {

/**
 * 步步高输入口的接线：$4016 只接手柄 1 的数据线（位 0），其余位为 0；
 * $4017 的位 0 由手柄 2 或鼠标的信号源驱动（见 BbgPad2Line、BbgMouseLines），位 5-7 为 1。
 */
inline constexpr std::array<hardware::InputPortWiring, 2> BBG_INPUT_WIRING{{{0x01, 0xFE, 0x00}, {0x00, 0xFF, 0xE0}}};

/**
 * 步步高鼠标的信号线：读 $4016 让鼠标记一次读，读 $4017 的位 0 是鼠标的串行线，写 $4016 交给鼠标。
 * 鼠标插在 15 针的手柄口 2 插座上（BbgMouseLines 经 padSocket 占用它），
 * 手柄口 2 上没有接鼠标时输入口不读这一层，鼠标记不了读、不会接通。
 */
class BbgMouseLines final : public contracts::hardware::InputPortDevice {
 public:
  /** @param mouse 鼠标，生存期要长于本对象。 */
  explicit BbgMouseLines(logic::hardware::MouseBbg& mouse) : mouse_(mouse) {}

  void write(std::uint16_t address, std::uint8_t value) override {
    if (address == hardware::PORT_4016_ADDRESS) mouse_.write(value);
  }

  contracts::hardware::BusRead read(std::uint16_t address) override {
    if (address == hardware::PORT_4016_ADDRESS) {
      mouse_.noteStatusRead();
      return contracts::hardware::releaseBus();
    }
    return contracts::hardware::driveBus(mouse_.readLine(), MOUSE_LINE_BIT);
  }

  /** 鼠标插在手柄口 2 上，接着时占用它。 */
  [[nodiscard]] std::optional<contracts::hardware::PadSocket> padSocket() const override {
    return contracts::hardware::PadSocket{1U, contracts::hardware::PadOccupant::Mouse, plugged_};
  }

  /** 手柄口 2 上接没接鼠标。 */
  void plug(bool plugged) { plugged_ = plugged; }
  [[nodiscard]] bool connected() const { return plugged_; }

 private:
  /** 鼠标的串行线：读 $4017 的位 0。 */
  static constexpr std::uint8_t MOUSE_LINE_BIT = 0x01;

  /** 鼠标。 */
  logic::hardware::MouseBbg& mouse_;
  /** 手柄口 2 上是否接着鼠标（默认插手柄，不接鼠标）。 */
  bool plugged_{false};
};

/**
 * 步步高手柄 2 的数据线：读 $4017 的位 0，每读一次移出一位；写 $4016 的位 0 是锁存线。
 * 与鼠标共用手柄口 2 的这根线：插座上插着鼠标时这里不驱动也不推进手柄
 * （否则手柄移空后补的 1 会把鼠标送出的 0 盖掉）；插手柄时照常工作。
 */
class BbgPad2Line final : public contracts::hardware::InputPortDevice {
 public:
  /** @param joypad 手柄 2，@param mouseLines 鼠标的信号线；两者的生存期都要长于本对象。 */
  BbgPad2Line(logic::hardware::Joypad& joypad, const BbgMouseLines& mouseLines) : joypad_(joypad), mouseLines_(mouseLines) {}

  void write(std::uint16_t address, std::uint8_t value) override {
    if (address == hardware::PORT_4016_ADDRESS) joypad_.setLatch((value & 0x01U) != 0);
  }

  contracts::hardware::BusRead read(std::uint16_t address) override {
    if (address != hardware::PORT_4017_ADDRESS || mouseLines_.connected()) return contracts::hardware::releaseBus();
    return contracts::hardware::driveBus(joypad_.clockData(), PAD2_LINE_BIT);
  }

 private:
  /** 手柄 2 的数据线：读 $4017 的位 0。 */
  static constexpr std::uint8_t PAD2_LINE_BIT = 0x01;

  logic::hardware::Joypad& joypad_;
  const BbgMouseLines& mouseLines_;
};

}  /* namespace ember::bootstrap */