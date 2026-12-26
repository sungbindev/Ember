/*
 * ------------------------------------------------------------------------
 * 名称：yuxing-modem-port.cpp
 * 说明：裕兴学习机的调制解调器接口的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：规则见 yuxing-modem-port.hpp。
 * ------------------------------------------------------------------------
 */

#include "bootstrap/machines/yuxing/yuxing-modem-port.hpp"

#include "bootstrap/hardware/input-port.hpp"

namespace ember::bootstrap {

namespace hw = ::ember::contracts::hardware;

namespace {

/** 最后一个数据位采样点（起始位下降沿后 765 个周期）之后、下一个起始位之前还原字节。 */
constexpr std::int64_t DECODE_DELAY_CYCLES = 800;
/** 一个字节占的位数（起始位、8 位数据、停止位）。 */
constexpr std::int64_t FRAME_BITS = 10;
/** 接收一个字节之后到可以接收下一个字节的间隔：给机器的接收程序取走字节的时间。 */
constexpr std::int64_t RX_GAP_CYCLES = 1500;

}  // namespace

YuxingModemPort::YuxingModemPort(const hw::Clock& clock, hw::IrqLine& irq, logic::hardware::ModemHayes& modem, hw::MasterTime cycleTicks)
    : clock_(clock), irq_(irq), irqSource_(irq.addSource()), modem_(modem), cycleTicks_(cycleTicks) {}

void YuxingModemPort::setIrq(bool active) {
  if (irqOn_ == active) return;
  irqOn_ = active;
  irq_.set(irqSource_, active);
}

void YuxingModemPort::reset() {
  setIrq(false);
  rts_ = false;
  txLevel_ = true;
  txActive_ = false;
  edges_.clear();
  rxActive_ = false;
  nextRxStart_ = 0;
}

void YuxingModemPort::plug(bool connected) {
  if (connected == connected_) return;
  connected_ = connected;
  reset();
  if (!connected) modem_.reset();
}

bool YuxingModemPort::txLevelAt(std::int64_t cycles) const {
  bool level = false;
  for (const Edge& edge : edges_) {
    if (edge.cycle > cycles) break;
    level = edge.level;
  }
  return level;
}

bool YuxingModemPort::rxLevelAt(std::int64_t cycles) const {
  if (!rxActive_) return true;
  const std::int64_t elapsed = cycles - rxStart_;
  if (elapsed >= FRAME_BITS * BIT_CYCLES) return true;
  const std::int64_t index = elapsed / BIT_CYCLES;
  if (index == 0) return false;
  if (index <= 8) return ((rxByte_ >> (index - 1)) & 1U) != 0;
  return true;
}

void YuxingModemPort::decodeTx() {
  std::uint8_t byte = 0;
  for (std::int64_t bit = 0; bit < 8; ++bit) {
    if (txLevelAt(txStart_ + BIT_CYCLES * (bit + 1) + BIT_CYCLES / 2)) byte = static_cast<std::uint8_t>(byte | (1U << bit));
  }
  modem_.receiveFromDte(byte);
}

void YuxingModemPort::advanceTo(std::int64_t cycles) {
  if (txActive_ && cycles >= txStart_ + DECODE_DELAY_CYCLES) {
    decodeTx();
    txActive_ = false;
    edges_.clear();
  }
  if (rxActive_) {
    if (cycles >= rxStart_ + BIT_CYCLES) setIrq(false);
    if (cycles >= rxStart_ + FRAME_BITS * BIT_CYCLES) {
      rxActive_ = false;
      nextRxStart_ = rxStart_ + FRAME_BITS * BIT_CYCLES + RX_GAP_CYCLES;
    }
  }
  if (!rxActive_ && !txActive_ && rts_ && cycles >= nextRxStart_) {
    std::uint8_t byte = 0;
    if (modem_.popToDte(byte)) {
      rxByte_ = byte;
      rxStart_ = cycles;
      rxActive_ = true;
      setIrq(true);
    }
  }
}

void YuxingModemPort::write(std::uint16_t address, std::uint8_t value) {
  if (!connected_ || address != hardware::PORT_4016_ADDRESS) return;
  const std::int64_t cycles = cycleNow();
  advanceTo(cycles);
  rts_ = (value & 0x01U) != 0;
  const bool level = (value & 0x02U) == 0;
  if (level == txLevel_) return;
  txLevel_ = level;
  if (txActive_) {
    edges_.push_back(Edge{cycles, level});
  } else if (!level) {
    txActive_ = true;
    txStart_ = cycles;
    edges_.clear();
  }
}

hw::BusRead YuxingModemPort::read(std::uint16_t address) {
  if (!connected_ || address != hardware::PORT_4017_ADDRESS) return hw::releaseBus();
  const std::int64_t cycles = cycleNow();
  advanceTo(cycles);
  // 忙只表示调制解调器装不下要发的字节；收与发全双工，正在收字节不挡发送——
  // 上网软件收到 ZRQINIT 后立刻回 ZRINIT，把“正在收”也算忙会让这一回应永远发不出去。
  const bool busy = !modem_.canAccept();
  const std::uint8_t value = static_cast<std::uint8_t>((busy ? 0x01U : 0x00U) | (rxLevelAt(cycles) ? 0x02U : 0x00U));
  return hw::driveBus(value, 0x03);
}

}  // namespace ember::bootstrap
