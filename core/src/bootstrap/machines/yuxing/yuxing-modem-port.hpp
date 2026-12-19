/*
 * ------------------------------------------------------------------------
 * 名称：yuxing-modem-port.hpp
 * 说明：裕兴学习机手柄口 2 上的调制解调器接口：机器用 $4016、$4017 逐位收发字节，这里把线上的位还原成字节交给 Hayes 调制解调器，
 *       并把调制解调器的字节按位送回线上、在起始位下降沿拉低 /IRQ。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：线（见 machines/yuxing/README.md 第 2 节）：写 $4016 位 1 是发送线 TxD（1 为线低；起始位写 1，数据位写数据取反，停止位写 0），
 *       位 0 是接收允许 RTS（1 表示机器已开中断等字节）；读 $4017 位 1 是接收线 RxD（1 为高，空闲与停止位为高），位 0 是忙（1 表示不要发送）；
 *       位时间 90 个 CPU 周期，一个字节 1 位起始、8 位数据（低位在先）、1 位停止；
 *       发送：写 $4016 的变化带着时间记下来，起始位下降沿之后 800 个周期（最后一个数据位采样点之后、下一个起始位之前）还原成字节，
 *       数据位 k 取起始位下降沿之后 90×(k+1)+45 个周期处的线电平；
 *       接收：RTS 为 1、上一个字节的 1500 个周期间隔已过、没有在发送时，从调制解调器取一个字节，
 *       起始位开始的同时拉低 IRQ，90 个周期后撤销；RxD 的电平按时间算：起始位 0、数据位、停止位 1；
 *       忙：调制解调器暂时不能接收（数据状态下发送队列满、命令状态下回应队列满）；收与发全双工，正在收字节不置忙；
 *       时间由 advance 推进：机器在每条指令之后（或每个短片段之后）调用，advance 完成到当前时刻为止的还原与接收；
 *       没有接在手柄口 2 上（connected 为假）时什么也不驱动。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "contracts/hardware/bus-device.hpp"
#include "contracts/hardware/clock.hpp"
#include "contracts/hardware/input-port-device.hpp"
#include "contracts/hardware/irq-line.hpp"
#include "logic/hardware/modem-hayes/modem-hayes.hpp"

namespace ember::bootstrap {

/** 裕兴的调制解调器接口。 */
class YuxingModemPort final : public contracts::hardware::InputPortDevice {
 public:
  /** 每位的 CPU 周期数。 */
  static constexpr std::int64_t BIT_CYCLES = 90;

  /**
   * @param clock 主时钟。
   * @param irq 中断线，这里登记一个来源。
   * @param modem 调制解调器。
   * @param cycleTicks 每个 CPU 周期的主时钟周期数。
   */
  YuxingModemPort(const contracts::hardware::Clock& clock, contracts::hardware::IrqLine& irq, logic::hardware::ModemHayes& modem, contracts::hardware::MasterTime cycleTicks);

  void write(std::uint16_t address, std::uint8_t value) override;
  [[nodiscard]] contracts::hardware::BusRead read(std::uint16_t address) override;
  [[nodiscard]] std::optional<contracts::hardware::PadSocket> padSocket() const override {
    return contracts::hardware::PadSocket{1U, contracts::hardware::PadOccupant::Modem, connected_};
  }

  /** 接上或拔下：状态清空，拔下时调制解调器复位（挂机）。 */
  void plug(bool connected);
  [[nodiscard]] bool connected() const { return connected_; }

  /** 上电或复位：清掉进行中的收发。 */
  void reset();

  /** 推进到当前时刻。 */
  void advance() {
    if (connected_) advanceTo(cycleNow());
  }

 private:
  [[nodiscard]] std::int64_t cycleNow() const { return clock_.now() / cycleTicks_; }
  void advanceTo(std::int64_t cycles);
  void decodeTx();
  [[nodiscard]] bool txLevelAt(std::int64_t cycles) const;
  [[nodiscard]] bool rxLevelAt(std::int64_t cycles) const;
  void setIrq(bool active);

  /** 发送线的一次电平变化。 */
  struct Edge {
    std::int64_t cycle;
    bool level;
  };

  const contracts::hardware::Clock& clock_;
  contracts::hardware::IrqLine& irq_;
  contracts::hardware::SignalSource irqSource_;
  logic::hardware::ModemHayes& modem_;
  contracts::hardware::MasterTime cycleTicks_;
  bool connected_{false};
  bool rts_{false};
  bool irqOn_{false};
  /** 发送线现在的电平（1 为高）。 */
  bool txLevel_{true};
  bool txActive_{false};
  std::int64_t txStart_{0};
  std::vector<Edge> edges_;
  bool rxActive_{false};
  std::int64_t rxStart_{0};
  std::int64_t nextRxStart_{0};
  std::uint8_t rxByte_{0};
};

}  /* namespace ember::bootstrap */
