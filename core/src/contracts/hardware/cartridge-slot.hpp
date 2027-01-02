/*
 * ------------------------------------------------------------------------
 * 名称：cartridge-slot.hpp
 * 说明：硬件契约：卡槽。主机上的卡带插座；总线上属于卡带的地址都转交给卡槽，由卡槽转给插着的卡带。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-14
 * 备注：没有卡带时，卡槽对读写的响应与空槽一致：不驱动数据线（开放总线），写入被丢弃。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "contracts/hardware/bus-device.hpp"
#include "contracts/hardware/cartridge.hpp"

namespace ember::contracts::hardware {

/** 卡槽。 */
class CartridgeSlot {
 public:
  virtual ~CartridgeSlot() = default;

  /** 插入卡带，已有的卡带被拔下。卡带必须活到被拔下。 */
  virtual void insert(Cartridge& cartridge) = 0;

  /** 拔下卡带；没有卡带时什么也不做。 */
  virtual void eject() = 0;

  /** 是否插着卡带。 */
  [[nodiscard]] virtual bool occupied() const = 0;

  /** CPU 侧的总线设备，由主机型号挂到 CPU 总线属于卡带的地址范围上。 */
  virtual BusDevice& cpuSide() = 0;

  /** PPU 侧的总线设备，由主机型号挂到 PPU 总线的图案表地址范围上。 */
  virtual BusDevice& ppuSide() = 0;

  /** 显存控制线；空槽时选择主板显存，A10 为低。 */
  [[nodiscard]] virtual CiramControl ciramControl(std::uint16_t ppuAddress) const = 0;

  /**
   * 复位：转给插着的卡带，没有卡带时什么也不做。
   * @param power 为 true 表示上电复位。
   */
  virtual void reset(bool power) = 0;

  /** 用户输入：转给插着的卡带，没有卡带时什么也不做。 */
  virtual void input(const InputEvent& event) = 0;

  /**
   * PPU 对名称表由主板显存响应的一次访问：卡带要观察 PPU 地址线时转给它。图案表与由卡带自己响应的名称表走 ppuSide，不经过这里。
   * @param ppuAddress PPU 总线地址。
   */
  virtual void videoAddress(std::uint16_t ppuAddress) { static_cast<void>(ppuAddress); }

  /** PPU 对显存的一次读（在 videoAddress 之后）；卡带要观察时转给它。 */
  virtual void videoRead(std::uint16_t ppuAddress) { static_cast<void>(ppuAddress); }

  /** 插着的卡带是否要逐次观察 CPU 的周期与写周期；空槽时返回 false。 */
  [[nodiscard]] virtual bool watchesCpuActivity() const { return false; }

  /** CPU 的一个总线周期；卡带要观察时转给它。 */
  virtual void cpuCycle() {}

  /** CPU 的一个写周期（在总线写入之后）；卡带要观察时转给它。 */
  virtual void cpuWrite(std::uint16_t address) { static_cast<void>(address); }

  /** CPU 的一个读周期与读到的字节；卡带要观察时转给它。 */
  virtual void cpuRead(std::uint16_t address, std::uint8_t value) {
    static_cast<void>(address);
    static_cast<void>(value);
  }

  /** CPU 对 PPU 寄存器 $2000-$2007 的一次写入（不含镜像）；卡带要观察时转给它。 */
  virtual void ppuRegisterWrite(std::uint16_t address, std::uint8_t value) {
    static_cast<void>(address);
    static_cast<void>(value);
  }

  /** 拦截 CPU 对某个地址的读（替代主板器件）；空槽或不拦截时返回空。 */
  [[nodiscard]] virtual std::optional<std::uint8_t> cpuReadOverride(std::uint16_t address) {
    static_cast<void>(address);
    return std::nullopt;
  }

  /** 插着的卡带是否让精灵取色整体后移 2 项；空槽时返回 false。 */
  [[nodiscard]] virtual bool shiftsSpritePalette() const { return false; }

  /** 把插着卡带的扩展声音混入采样；空槽或没有音源时什么都不做。 */
  virtual void mixAudio(std::vector<float>& samples) { static_cast<void>(samples); }

  /** PPU 读名称表地址时插着卡带的拦截；空槽或不拦截时返回空。 */
  [[nodiscard]] virtual std::optional<std::uint8_t> nametableRead(std::uint16_t address) const {
    static_cast<void>(address);
    return std::nullopt;
  }

  /** PPU 写名称表地址时插着卡带的拦截；卡带接收时返回 true（主板显存不再写），空槽或不拦截时返回 false。 */
  [[nodiscard]] virtual bool nametableWrite(std::uint16_t address, std::uint8_t value) {
    static_cast<void>(address);
    static_cast<void>(value);
    return false;
  }
};

}  // namespace ember::contracts::hardware
