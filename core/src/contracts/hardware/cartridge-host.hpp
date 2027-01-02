/*
 * ------------------------------------------------------------------------
 * 名称：cartridge-host.hpp
 * 说明：硬件契约：主机给卡带用的接口：
 *       手柄口的集合（脚本经 ctx.pad 设置各口的按键）、磁带机的数据线、
 *       调度器与 CPU 时钟域（ctx.cycle、ctx.timer）、工作 RAM 的只读访问（ctx.workRam），
 *       以及卡带清单声明的设备（ctx.device）。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-14
 * 备注：卡带只经这个接口使用主机的资源；没有的资源返回空，由卡带按“主机没有”处理。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <optional>
#include <utility>
#include <string_view>

#include "contracts/hardware/scheduler.hpp"

namespace ember::contracts::hardware {

class TapeLine;
class CartridgeDevice;

/** 主机给卡带用的接口。 */
class CartridgeHost {
 public:
  virtual ~CartridgeHost() = default;

  /** 手柄口的个数。 */
  [[nodiscard]] virtual unsigned padPortCount() const = 0;

  /**
   * 设置某个手柄口上标准手柄的按键。
   *
   * @param port 手柄口编号，从 0 开始；没有这个口时报错。
   * @param buttons 按键掩码，位见 pad_button。
   */
  virtual void setButtons(unsigned port, std::uint8_t buttons) = 0;

  /** 主机上的磁带机数据线；没有磁带机时为空。 */
  [[nodiscard]] virtual TapeLine* tapeLine() { return nullptr; }

  /** 主机的调度器，卡带的计时（ctx.timer）与周期计数（ctx.cycle）用；主机没有时为空。 */
  [[nodiscard]] virtual Scheduler* cartridgeScheduler() { return nullptr; }

  /** CPU 的时钟域：卡带按 CPU 周期计时；没有调度器时不使用。 */
  [[nodiscard]] virtual ClockDomain cartridgeCpuClock() const { return ClockDomain{1}; }

  /** CPU 频率（赫兹）：卡带的声音电路的采样器用；0 表示没有。 */
  [[nodiscard]] virtual double cartridgeCpuFrequencyHz() const { return 0; }

  /**
   * 卡带清单声明的设备（输入口设备与卡带地址范围内的设备），按清单里的标识取；设备归主机所有。
   *
   * @param id 清单里的标识。
   * @return 设备；没有这个设备时为空。
   */
  [[nodiscard]] virtual CartridgeDevice* cartridgeDevice(std::string_view id) {
    static_cast<void>(id);
    return nullptr;
  }

  /**
   * 读主机工作 RAM 的一个字节（CPU 侧的内部 RAM 及其镜像），没有副作用；
   * 地址不属于工作 RAM 或主机没有这样的 RAM 时返回空。卡带的脚本经 ctx.workRam.read 使用。
   */
  [[nodiscard]] virtual std::optional<std::uint8_t> peekWorkRam(std::uint16_t address) {
    static_cast<void>(address);
    return std::nullopt;
  }

  /** 画面现在的位置（扫描线、点）；主机没有可查的 PPU 时返回空。脚本经 ctx.ppu 读。 */
  [[nodiscard]] virtual std::optional<std::pair<int, int>> videoPosition() { return std::nullopt; }

  /**
   * 读主板显存（CIRAM）第 page 页（0 或 1）偏移 offset（0 到 $3FF）的字节，没有副作用；
   * 主机没有主板显存时返回 0。电路把图案区指向主板显存（chrSource=3）时用。
   */
  [[nodiscard]] virtual std::uint8_t ciramRead(unsigned page, std::uint16_t offset) {
    static_cast<void>(page);
    static_cast<void>(offset);
    return 0;
  }

  /**
   * 下一次渲染到这个扫描线的这个点的主时钟时刻（恰好在这个点时算下一帧）；
   * 主机没有可定时的 PPU 时返回空。脚本经 ctx.timer.atVideo 使用。
   */
  [[nodiscard]] virtual std::optional<MasterTime> nextVideoPoint(int scanline, int dot) {
    static_cast<void>(scanline);
    static_cast<void>(dot);
    return std::nullopt;
  }
};

}  /* namespace ember::contracts::hardware */
