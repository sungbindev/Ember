/*
 * ------------------------------------------------------------------------
 * 名称：peripheral-timing.hpp
 * 说明：软驱控制器与打印机的时间常数：各机型与卡带设备共用，只依赖主时钟频率。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-04
 * 备注：软驱控制器的步长以主时钟 26,601,712 赫兹时的 64 个周期（约 2.4 微秒）为准，
 *       其他主时钟按比例换算。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>

#include "contracts/hardware/scheduler.hpp"

namespace ember::bootstrap::hardware {

/** 软驱控制器轮询一拍的步数（约 220 微秒，一拍查全部驱动器）。 */
inline constexpr unsigned FDC_POLL_STEPS = 91;

/** 软驱盘片转速 300 转/分，一圈 0.2 秒。 */
inline constexpr double FDC_ROTATION_SECONDS = 0.2;

/** 读数据搜不到扇区时搜索的圈数，超过后报异常结束。 */
inline constexpr unsigned FDC_READ_SEARCH_ROTATIONS = 2;

/** 软驱控制器请求中断时报给中断接收方的来源位。 */
inline constexpr std::uint8_t FDC_INTERRUPT_SOURCE = 0x08;

/** 打印机没有数据多久之后纸停到撕纸位置、输出当前页（不结束这一页），单位秒。 */
inline constexpr double PRINTER_TIMEOUT_SECONDS = 3.0;

/** 定软驱步长时所用的主时钟频率（赫兹）。 */
inline constexpr double FDC_STEP_REFERENCE_CLOCK_HZ = 26'601'712.0;

/** 在 FDC_STEP_REFERENCE_CLOCK_HZ 下软驱一步的主时钟周期数。 */
inline constexpr double FDC_STEP_REFERENCE_TICKS = 64.0;

/**
 * 软驱控制器状态机每一步的主时钟周期数（约 2.4 微秒，是软驱自己的节拍，与 CPU 分频无关）。
 *
 * @param masterClockHz 机器的主时钟频率（赫兹）。
 * @return 每一步的主时钟周期数，至少为 1。
 */
constexpr contracts::hardware::MasterTime fdcStepTicks(double masterClockHz) {
  const auto ticks = static_cast<contracts::hardware::MasterTime>(
      FDC_STEP_REFERENCE_TICKS * masterClockHz / FDC_STEP_REFERENCE_CLOCK_HZ + 0.5);
  return ticks < 1 ? 1 : ticks;
}

/**
 * 读数据搜不到扇区时延迟报异常结束的步数（搜索 FDC_READ_SEARCH_ROTATIONS 圈磁道）。
 *
 * @param masterClockHz 机器的主时钟频率（赫兹）。
 * @return 延迟的步数。
 */
constexpr unsigned fdcReadSearchSteps(double masterClockHz) {
  const auto step = fdcStepTicks(masterClockHz);
  return static_cast<unsigned>(FDC_READ_SEARCH_ROTATIONS * FDC_ROTATION_SECONDS * masterClockHz / static_cast<double>(step) + 0.5);
}

/**
 * 非 DMA 方式下传一个字节（500 千位每秒）占的步数，供控制器按当前数据率折算溢出超时。
 *
 * @param masterClockHz 机器的主时钟频率（赫兹）。
 * @return 一个字节时间的步数，至少为 1。
 */
constexpr unsigned fdcNonDmaOverrunSteps(double masterClockHz) {
  const auto step = fdcStepTicks(masterClockHz);
  const auto steps = static_cast<unsigned>(8.0 / 500000.0 * masterClockHz / static_cast<double>(step) + 0.5);
  return steps < 1 ? 1 : steps;
}

/**
 * 打印机没有数据多久之后纸停到撕纸位置，换算成主时钟周期数。
 *
 * @param masterClockHz 机器的主时钟频率（赫兹）。
 * @return 超时的主时钟周期数。
 */
constexpr contracts::hardware::MasterTime printerTimeoutTicks(double masterClockHz) {
  return static_cast<contracts::hardware::MasterTime>(PRINTER_TIMEOUT_SECONDS * masterClockHz + 0.5);
}

}  /* namespace ember::bootstrap::hardware */
