/*
 * ------------------------------------------------------------------------
 * 名称：mapper-circuit-catalog.hpp
 * 说明：硬件契约：mapper 电路目录。按类型名创建主机里已有的 mapper 电路（如 MMC3、MMC2），供插件清单的 circuits 引用。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-18
 * 备注：电路的实现在 logic/hardware/mapper-chips，只在组装根（bootstrap/machines/common）登记到目录里；插件只能按类型名选择电路，不能改电路内部。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string_view>

#include "contracts/hardware/irq-line.hpp"
#include "contracts/hardware/mapper-circuit.hpp"

namespace ember::contracts::hardware {

/** 目录没有这种类型的电路。 */
inline constexpr std::string_view ERROR_CIRCUIT_UNKNOWN = "hardware.circuitUnknown";

/** 清单里给电路的可选项；电路不认识的项被忽略。 */
struct CircuitOptions {
  /** MMC3 的 IRQ 按 A 版行为：计数器从 0 重载到 0 时不发 IRQ。 */
  bool revA{false};
  /** MMC3 的 McAcc 计数模式：A12 每次下降沿计数，每 8 次才在第 1 次让 IRQ 计数器走一步；写 $C001 清零小计数器。 */
  bool mcAcc{false};
  /** MMC3 的图案锁存模式：图案页 4K，左右各一个 MMC2 式锁存器选 R0/R1（左）或 R2/R4（右）；页号 0 指向图案 RAM。 */
  bool chrLatch{false};
  /** 主机的调度器（主时钟）；带声音的电路用它追赶到现在；没有时为空。 */
  Scheduler* scheduler{nullptr};
  /** CPU 的时钟域：声音电路把主时钟换算成 CPU 周期。 */
  ClockDomain cpuClock{1};
  /** CPU 频率（赫兹）：声音电路的采样器用；0 表示没有。 */
  double cpuFrequencyHz{0};
  /** 主机声音的采样率（赫兹）。 */
  unsigned sampleRate{48000};
  /**
   * 读接线里 mapperRam 指定的扩展 RAM（如 Rainbow 的 FPGA RAM）的一个字节，偏移超出容量时回绕；
   * 没有接时为空。电路在寄存器读写里要取扩展 RAM 时用（取数口 VideoSource 只在显存读时给）。
   */
  std::function<std::uint8_t(std::size_t)> mapperRamRead;
};

/** 电路目录。 */
class CircuitCatalog {
 public:
  virtual ~CircuitCatalog() = default;

  /** 是否有这种类型的电路。 */
  [[nodiscard]] virtual bool knows(std::string_view type) const = 0;

  /**
   * 创建一个电路。
   * @param type 电路类型，必须是 knows 为真的类型。
   * @param irq 电路登记 IRQ 来源的中断线，必须活到电路销毁。
   * @param options 清单给的可选项。
   */
  [[nodiscard]] virtual std::unique_ptr<MapperCircuit> create(std::string_view type, IrqLine& irq, const CircuitOptions& options) const = 0;
};

}  // namespace ember::contracts::hardware
