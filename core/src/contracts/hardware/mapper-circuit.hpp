/*
 * ------------------------------------------------------------------------
 * 名称：mapper-circuit.hpp
 * 说明：硬件契约：mapper 电路（MMC3 等）。寄存器的读写、对 PPU 地址线的观察、
 *       按地址给出的页号与页大小、名称表镜像、IRQ 的复位与关闭、
 *       PPU 读图案表的改写（改地址或直接给出字节），以及内部状态的调试读取。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-16
 * 备注：mapper 电路可以装在卡带上，也可以在学习机的主板上；电路只给寄存器逻辑与页号，
 *       页号落到哪块存储、接了几根页号线由使用它的板子（主机型号或卡带）决定；
 *       页号的单位是 bankSize 给出的页大小，同一电路在不同地址、
 *       不同模式下页大小可以不同（如 MMC1 的 16K 与 32K 模式）；
 *       IRQ 线由创建电路的一方传入，电路在线上登记自己的来源；
 *       没有 IRQ 的电路不覆盖 resetIrq 与 disableIrq；
 *       后续要给电路加能力（按 CPU 周期计时、扩展声音）
 *       时新增可选的方法或另外的接口，不改变已有方法的含义。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "contracts/hardware/state-stream.hpp"
#include "contracts/hardware/scheduler.hpp"

namespace ember::contracts::hardware {

/** 页号所属的存储空间：CPU 侧的程序页或 PPU 侧的图案页。 */
enum class BankSpace { Program, Character };

/** 电路自己控制的名称表镜像方式。 */
enum class CircuitMirroring { Vertical, Horizontal, Single0, Single1 };

/** 电路对外公开的一项内部状态（给调试用）。 */
struct CircuitStateField {
  /** 状态名。 */
  std::string name;
  /** 现在的值。 */
  std::uint32_t value{0};
  /** 给调试看的说明。 */
  std::string description;
};

/** 电路读显存时用的取数口：卡带自己的名称表、图案 ROM 与这个电路接线里指定的图案 RAM。 */
class VideoSource {
 public:
  virtual ~VideoSource() = default;

  /** 卡带自己的名称表里这个 PPU 地址（$2000-$2FFF）的字节；卡带没有自己的名称表时为 0。 */
  [[nodiscard]] virtual std::uint8_t nametable(std::uint16_t address) const = 0;

  /** 图案 ROM 里的字节，偏移超出容量时回绕；卡带没有图案 ROM 时为 0。 */
  [[nodiscard]] virtual std::uint8_t characterRom(std::size_t offset) const = 0;

  /** 图案 ROM 的容量（字节）；卡带没有图案 ROM（用图案 RAM）时为 0。 */
  [[nodiscard]] virtual std::size_t characterRomSize() const { return 0; }

  /** 电路接线里 patternRam 指定的存储区里的字节，偏移超出容量时回绕；没有接图案 RAM 时为 0。 */
  [[nodiscard]] virtual std::uint8_t characterRam(std::size_t offset) const = 0;

  /** 主板显存（CIRAM）第 page 页（0 或 1）偏移 offset 的字节；主机没有时返回 0。 */
  [[nodiscard]] virtual std::uint8_t ciram(unsigned page, std::uint16_t offset) const {
    static_cast<void>(page);
    static_cast<void>(offset);
    return 0;
  }

  /** 电路接线里 mapperRam 指定的扩展 RAM（如 FPGA RAM）的字节，偏移超出容量时回绕；没有接时返回 0。 */
  [[nodiscard]] virtual std::uint8_t mapperRam(std::size_t offset) const {
    static_cast<void>(offset);
    return 0;
  }
};

/** mapper 电路。 */
class MapperCircuit {
 public:
  virtual ~MapperCircuit() = default;

  /** 上电复位：全部寄存器与计数器回到初始值，撤销 IRQ。 */
  virtual void reset() = 0;

  /** 软复位：按芯片的行为回到复位序列（有的芯片软复位也执行复位序列）；默认什么都不做。 */
  virtual void softReset() {}

  /** 清掉 IRQ 相关的计数器、锁存值与允许位，并撤销 IRQ 请求；没有 IRQ 的电路什么都不做。 */
  virtual void resetIrq() {}

  /** 关闭 IRQ 并撤销请求，其他寄存器不变；没有 IRQ 的电路什么都不做。 */
  virtual void disableIrq() {}

  /** CPU 对寄存器范围内某个地址的一次写入。 */
  virtual void writeRegister(std::uint16_t address, std::uint8_t value) = 0;

  /**
   * CPU 对寄存器范围内某个地址的一次读取：
   * 电路驱动数据线时给出值，不驱动时为空（读到总线上最近的值）。
   */
  [[nodiscard]] virtual std::optional<std::uint8_t> readRegister(std::uint16_t) { return std::nullopt; }

  /** PPU 对显存总线的一次访问：监视地址线（如 A12）的电路据此计数；不关心的电路忽略。 */
  virtual void onVideoAddress(std::uint16_t) {}

  /** 电路是否逐次观察 PPU 对显存的读（IRQ 计数源）；不观察的返回 false。 */
  [[nodiscard]] virtual bool watchesVideoRead() const { return false; }

  /** PPU 对显存的一次读，在 onVideoAddress 之后；只有 watchesVideoRead 为真时才被调用。 */
  virtual void onVideoRead(std::uint16_t) {}

  /** 电路是否逐次观察 CPU 的每个总线周期（IRQ 计数源）；不观察的返回 false。 */
  [[nodiscard]] virtual bool watchesCpuCycle() const { return false; }

  /** CPU 的一个总线周期；只有 watchesCpuCycle 为真时才被调用。 */
  virtual void onCpuCycle() {}

  /** 电路是否逐次观察 CPU 的写周期（IRQ 计数源）；不观察的返回 false。 */
  [[nodiscard]] virtual bool watchesCpuWrite() const { return false; }

  /** CPU 的一个写周期（在总线写入之后）；只有 watchesCpuWrite 为真时才被调用。 */
  virtual void onCpuWrite(std::uint16_t) {}

  /** 电路是否逐次观察 CPU 读周期读到的值（MMC5 的 PCM 读模式）；不观察的返回 false。 */
  [[nodiscard]] virtual bool watchesCpuRead() const { return false; }

  /** CPU 的一个读周期与读到的字节（在总线读取之后）；只有 watchesCpuRead 为真时才被调用。 */
  virtual void onCpuRead(std::uint16_t, std::uint8_t) {}

  /** 电路是否拦截 CPU 对某个地址的读（ Rainbow 读 $4011 取音频输出）；不拦截的返回 false。 */
  [[nodiscard]] virtual bool interceptsCpuReads() const { return false; }

  /**
   * 拦截 CPU 读：电路驱动数据线时给出字节（替代主板器件的读），不驱动时为空；
   * 只有 interceptsCpuReads 为真时才被调用。
   */
  [[nodiscard]] virtual std::optional<std::uint8_t> readCpuAddress(std::uint16_t address) {
    static_cast<void>(address);
    return std::nullopt;
  }

  /** 电路是否观察 CPU 对 PPU 寄存器 $2000-$2007 的写入（不含镜像；MMC5 要知道精灵尺寸）；不观察的返回 false。 */
  [[nodiscard]] virtual bool watchesPpuRegisters() const { return false; }

  /** CPU 对 PPU 寄存器 $2000-$2007 的一次写入（在写入之后）；只有 watchesPpuRegisters 为真时才被调用。 */
  virtual void onPpuRegisterWrite(std::uint16_t, std::uint8_t) {}

  /**
   * 上一次取走之后，电路因显存访问（如 MMC2 的锁存器）改变过页号时返回 true 并清除标志，
   * 板子据此重新设置窗口；页号只随寄存器写入变化的电路始终返回 false。
   */
  virtual bool takeBankChange() { return false; }

  /**
   * 电路是否改写 PPU 读图案表（$0000-$1FFF）的地址（背景图块的图案表选择、
   * 位图显示等）；改写的电路在 PPU 每次读图案表时被问一次，不改写的电路不用重写。
   */
  [[nodiscard]] virtual bool remapsVideoRead() const { return false; }

  /**
   * 改写 PPU 读图案表的地址，不改变电路状态；
   * onVideoAddress 先于它被调用，电路据此认出这次读取属于背景还是精灵；
   * 调试读不调用 onVideoAddress，只按电路当前的状态改写。
   *
   * @param address 图案表地址（$0000-$1FFF）。
   * @return 实际要读的地址，必须在 $0000-$1FFF 内（调用方仍按 $1FFF 取低 13 位）。
   */
  [[nodiscard]] virtual std::uint16_t remapVideoRead(std::uint16_t address) const { return address; }

  /**
   * 电路是否直接决定 PPU 读图案表（$0000-$1FFF）
   * 得到的字节（按名称表里的字节从图案 ROM 取字模等）；是的电路在 PPU 每次读图案表时被问一次。
   */
  [[nodiscard]] virtual bool readsVideo() const { return false; }

  /**
   * PPU 读图案表的一个地址，不改变电路状态；
   * onVideoAddress 先于它被调用，调试读只按电路当前的状态回答。
   *
   * @param address 图案表地址（$0000-$1FFF）。
   * @param source 卡带的名称表与图案存储。
   * @return 电路驱动数据线时给出字节，不驱动时为空（按窗口译码读取）。
   */
  [[nodiscard]] virtual std::optional<std::uint8_t> readVideo(std::uint16_t address, const VideoSource& source) const {
    static_cast<void>(address);
    static_cast<void>(source);
    return std::nullopt;
  }

  /**
   * 电路是否让精灵取色整体后移 2 项（位图文字一类的单色显示模式）；
   * 主机把它接到 PPU 的精灵取色偏移上。不改精灵取色的电路返回 false（默认）。
   */
  [[nodiscard]] virtual bool shiftsSpritePalette() const { return false; }
  /** 电路是否拦截 PPU 读名称表地址（$2000-$3EFF）得到的字节（扩展属性一类的显示模式）；不拦截的返回 false。 */
  [[nodiscard]] virtual bool readsNametable() const { return false; }

  /**
   * PPU 读名称表的一个地址：电路驱动数据线时给出字节，不驱动时为空（按名称表存储读）；
   * onVideoAddress 先于它被调用，电路据此跟踪取指；调试读只按电路当前状态回答。
   * source 可读电路接线里的图案 RAM（当扩展 RAM 用）与主板显存。
   */
  [[nodiscard]] virtual std::optional<std::uint8_t> readNametable(std::uint16_t address, const VideoSource& source) const {
    static_cast<void>(address);
    static_cast<void>(source);
    return std::nullopt;
  }
  /** 电路是否拦截 PPU 写名称表地址（扩展 RAM 当名称表、只读的填充名称表）；不拦截的返回 false。 */
  [[nodiscard]] virtual bool takesNametableWrites() const { return false; }

  /**
   * PPU 写名称表的一个地址：电路接收这次写入时返回 true（主板显存不再写），
   * 不接收时返回 false；只有 takesNametableWrites 为真时才被调用。
   */
  [[nodiscard]] virtual bool writeNametable(std::uint16_t address, std::uint8_t value) {
    static_cast<void>(address);
    static_cast<void>(value);
    return false;
  }
  /** 把电路内部按 CPU 周期推进的状态（IRQ 计数器等）追赶到主时钟的现在；主机取声音时对每个电路调一次。 */
  virtual void catchUp() {}

  /**
   * 电路里随卡带存档文件保存的电池数据（如 MMC5 的扩展 RAM），按稳定顺序；
   * 没有电池数据的电路返回空。只有带电池的卡带才被取用，接在存储区的电池数据之后。
   */
  [[nodiscard]] virtual std::vector<std::uint8_t> batteryData() const { return {}; }

  /** 读回 batteryData 写出的字节；长度对不上时忽略（由卡带先按总长核对）。 */
  virtual void loadBatteryData(std::span<const std::uint8_t> data) { static_cast<void>(data); }

  /** 电池数据自上次清除以来被写过。 */
  [[nodiscard]] virtual bool batteryDirty() const { return false; }

  /** 清除电池数据的脏标志。 */
  virtual void clearBatteryDirty() {}

  /** 电路是否带声音输出（扩展音源）；不带的返回 false，主机就不问它要采样。 */
  [[nodiscard]] virtual bool hasAudio() const { return false; }

  /**
   * 把自上次以来生成的声音混入采样（单声道 float，与主机 APU 同采样率）：
   * 内部先追赶到主时钟的现在，再按芯片的音量比叠加；只有 hasAudio 为真时才被调用。
   */
  virtual void mixAudio(std::vector<float>& samples) { static_cast<void>(samples); }
  /** 这个地址所在的页的大小（字节）。 */
  [[nodiscard]] virtual std::size_t bankSize(BankSpace space, std::uint16_t address) const = 0;

  /** 这个地址所在的页的页号，单位是 bankSize；位数由电路的页号线决定，板子按自己接的线取低几位。 */
  [[nodiscard]] virtual unsigned bank(BankSpace space, std::uint16_t address) const = 0;

  /**
   * 电路给接线窗口选定的存储区下标（清单里窗口 storage 数组的第几项，
   * 如 MMC3 锁存模式在图案 ROM 与图案 RAM 之间切换）；
   * 为空时不改变窗口当前绑定的存储区。只对写了接线（wire）的窗口有意义，
   * 下标必须小于窗口的存储区数（创建卡带时检查）。
   */
  [[nodiscard]] virtual std::optional<std::size_t> bankStorageChoice(BankSpace space, std::uint16_t address) const {
    static_cast<void>(space);
    static_cast<void>(address);
    return std::nullopt;
  }

  /** 名称表镜像方式；电路不控制镜像时为空。 */
  [[nodiscard]] virtual std::optional<CircuitMirroring> mirroring() const { return std::nullopt; }

  /** 内部状态（寄存器、计数器等），按稳定的顺序，给调试用。 */
  [[nodiscard]] virtual std::vector<CircuitStateField> state() const = 0;

  /**
   * 按名字取一项内部状态（脚本 ctx.circuit(id).get 用）；没有这项时为空。
   * 默认遍历 state()；状态多的电路可重写为直接查找，避免每次构造整个清单。
   */
  [[nodiscard]] virtual std::optional<std::uint32_t> stateValue(std::string_view name) const {
    for (const CircuitStateField& field : state()) {
      if (field.name == name) return field.value;
    }
    return std::nullopt;
  }

  /** 存档：写出会随运行改变的全部状态；装配决定的型号与接线不存，IRQ 线的电平由 IRQ 线自己存。 */
  virtual void saveState(StateWriter& out) const = 0;

  /** 读档：读回 saveState 写出的状态；内容超出范围时抛 hardware.stateCorrupt。 */
  virtual void loadState(StateReader& in) = 0;
};

}  /* namespace ember::contracts::hardware */
