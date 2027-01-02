/*
 * ------------------------------------------------------------------------
 * 名称：keyboard-bit79.hpp
 * 说明：普泽 Bit 79 学习机的矩阵键盘：10 行 8 列，接在 $4016 上，
 *       写 $4016 选行并复位列计数，读 $4016 的位 1 逐列取键状态（按下为 1）。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-30
 * 备注：扫描协议按固件的扫描例程（$C687 与 $C228）：
 *       写位 1 为 0 回到第 0 行；位 2 的上升沿行号加 1（第 9 行之后回到 0）；
 *       位 0 的下降沿把列计数复位到 0；每读一次 $4016 列计数加 1（8 列之后回到 0）。
 *       键位按固件的四张键码表（$C031/$C081/$C0D1/$C121）对应 PC 键盘的物理位置，
 *       键码表的列序与读出顺序相反（表的列 0 是第 8 次读出）：
 *       左 Shift 在第 2 行第 3 列，右 Shift 在第 1 行第 0 列，Ctrl 在第 4 行第 3 列，
 *       BASIC 命令键在第 5 行第 3 列（PC 的 Alt 键）；
 *       Shift 上档符号与美式键帽一致，Ctrl 加字母产生控制码，由固件自己换算。
 *       本模块只管矩阵与键位，不挂总线，由主机装配接到 $4016。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

#include "contracts/hardware/state-stream.hpp"

namespace ember::logic::hardware {

/** 普泽 Bit 79 的矩阵键盘。 */
class KeyboardBit79 final {
 public:
  /** 矩阵的行数与列数。 */
  static constexpr unsigned ROWS = 10;
  static constexpr unsigned COLUMNS = 8;
  /** 读 $4016 时本键盘驱动的位（位 1）。 */
  static constexpr std::uint8_t DATA_MASK = 0x02;

  KeyboardBit79();

  /** 写 $4016：按位 0、位 1、位 2 的电平与边沿推进扫描位置。 */
  void write(std::uint8_t value);

  /** 读键状态（位 1，按下为 1，其余位为 0），并把列计数加 1。 */
  [[nodiscard]] std::uint8_t read();

  /**
   * 按下或松开一个键。
   *
   * @param code 物理键位，取 KeyboardEvent.code，如 KeyA、Enter、AltLeft。
   * @param down 是否按下。
   * @return 键位表里有这个键返回 true；没有时什么也不做，返回 false。
   */
  bool setKey(std::string_view code, bool down);

  /** 松开全部按键。 */
  void releaseAll();

  /** 复位扫描位置（上电与复位时）；按键保持。 */
  void reset();

  /** 存档：每个键位是否按下与扫描状态；键位表由装配决定，不存。 */
  void saveState(contracts::hardware::StateWriter& out) const {
    out.section(contracts::hardware::stateTag("KB79"));
    out.u32(static_cast<std::uint32_t>(pressed_.size()));
    for (const bool down : pressed_) out.boolean(down);
    out.u32(row_);
    out.u32(column_);
    out.u32(lastWrite_);
  }

  void loadState(contracts::hardware::StateReader& in) {
    in.section(contracts::hardware::stateTag("KB79"));
    if (in.u32() != pressed_.size()) throw contracts::hardware::StateReader::corrupt("键盘的键位表与存档不同");
    for (std::size_t index = 0; index < pressed_.size(); ++index) pressed_[index] = in.boolean();
    row_ = in.u32();
    column_ = in.u32();
    lastWrite_ = static_cast<std::uint8_t>(in.u32());
    if (row_ >= ROWS || column_ >= COLUMNS || lastWrite_ > 7) throw contracts::hardware::StateReader::corrupt("键盘的扫描状态超出范围");
    rebuildMatrix();
  }

 private:
  /** 重新由按下的键位算出矩阵。 */
  void rebuildMatrix();

  /** 每个键位是否按下，下标同键位表。 */
  std::vector<bool> pressed_;
  /** 矩阵：下标 [行][列]，1 表示按下。 */
  std::array<std::array<std::uint8_t, COLUMNS>, ROWS> matrix_{};
  /** 当前扫描行，0 到 9。 */
  unsigned row_{0};
  /** 当前扫描列，0 到 7。 */
  unsigned column_{0};
  /** 上一次写 $4016 的低三位（位 0 选通、位 1 使能、位 2 换行）。 */
  std::uint8_t lastWrite_{0};
};

}  /* namespace ember::logic::hardware */
