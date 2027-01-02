/*
 * ------------------------------------------------------------------------
 * 名称：shugart-floppy.hpp
 * 说明：标准接口软驱的位流控制器：驱动器收“步进脉冲＋方向＋磁头选择＋马达”信号（Shugart 式），
 *       主机侧只有 Disk II 式的位锁存器（Q6/Q7），GCR 由软件解码；盘片是 WOZ 位流镜像，
 *       按 INFO 的位单元时长逐位推进，读锁存器位 7 为 1 表示一个字节凑满。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-25
 * 备注：16 个软开关（访问即触发，读写都有副作用）：
 *       0/1 选磁头 1/0；2/3 步进脉冲关/开（开沿走一道，方向见 4/5）；4/5 方向向里/向外；
 *       6/7 模式开关（只记录）；8/9 马达关/开；12/13 Q6 低/高；14/15 Q7 低（读）/高（写）。
 *       读：Q6 高 Q7 低时读写保护（位 7）；否则马达停或无盘读锁存器低 7 位；
 *       锁存器满时读出它并标记已读，未满时读出正在移入的半字节。
 *       写：Q6 与 Q7 都高时的写装入写寄存器；写模式下每个位单元把写寄存器最高位移到盘上，
 *       寄存器左移、移出后补 0（CPU 重装慢于位速率时自然产生同步字节）。
 *       没有 0 道传感器：向外步进在 0 道钳位（端挡块），向里在最大柱面钳位。
 *       磁道表下标：5.25 英寸盘按柱面 × 4，3.5 英寸双面盘按柱面 × 2 ＋ 磁头。
 *       换道时按新旧磁道位数比例保持读头角度；写改的字节经驱动器写回（标脏）。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <optional>

#include "contracts/hardware/floppy-drive.hpp"
#include "contracts/hardware/scheduler.hpp"
#include "contracts/hardware/state-stream.hpp"
#include "shared/disk/woz-image.hpp"

namespace ember::logic::hardware {

/** 标准接口软驱的位流控制器。 */
class ShugartFloppy final {
 public:
  /** 软开关个数。 */
  static constexpr unsigned REGISTER_COUNT = 16;
  /** 磁道表槽位数。 */
  static constexpr unsigned TRACK_SLOTS = 160;
  /** 读头能走到的最大柱面。 */
  static constexpr unsigned MAX_CYLINDER = 81;

  /**
   * @param scheduler 调度器，时间来自它（主时钟周期）。
   * @param masterHz 主时钟频率（赫兹），与 WOZ 的位单元时长换算成每位的主时钟周期数。
   */
  ShugartFloppy(contracts::hardware::Scheduler& scheduler, double masterHz);

  ShugartFloppy(const ShugartFloppy&) = delete;
  ShugartFloppy& operator=(const ShugartFloppy&) = delete;

  /** 接上驱动器；空指针表示没有。驱动器必须活到本对象销毁。 */
  void attachDrive(contracts::hardware::FloppyDrive* drive) { drive_ = drive; }

  /** 复位：读写状态与马达回初始值；上电时读头也回 0 柱面 0 磁头。 */
  void reset(bool power);

  /**
   * 访问一个软开关（读写都有副作用）。
   * @return 读到的值；写返回 0。
   */
  std::uint8_t access(unsigned registerNumber, bool isWrite, std::uint8_t value);

  /** 读开关（有副作用）。 */
  std::uint8_t read(unsigned registerNumber) { return access(registerNumber, false, 0); }
  /** 写开关。 */
  void write(unsigned registerNumber, std::uint8_t value) { access(registerNumber, true, value); }

  /* 调试与测试用。 */
  [[nodiscard]] unsigned cylinder() const { return cylinder_; }
  [[nodiscard]] unsigned head() const { return head_; }
  [[nodiscard]] bool motorOn() const { return motor_; }
  [[nodiscard]] bool writeMode() const { return q7_; }
  [[nodiscard]] bool loadMode() const { return q6_; }
  [[nodiscard]] bool hasDisk() const;
  [[nodiscard]] bool writeProtected() const;

  /** 存档：机械、控制器与读头位置；盘片内容不存（在驱动器里），WOZ 解析读档后重做。 */
  void saveState(contracts::hardware::StateWriter& out) const;
  /** 读档：调度器时钟已恢复之后调用。 */
  void loadState(contracts::hardware::StateReader& in);

 private:
  /** 当前读头对应的磁道表下标；没有数据返回 -1。 */
  [[nodiscard]] int trackIndex() const;
  /** 让盘片转到 now，再按状态推进位锁存器。 */
  void advance(contracts::hardware::MasterTime now);
  /** 一个位单元经过读头。 */
  void clockBit(const shared::disk::WozTrack* track, std::size_t count);
  /** 触发一个软开关。 */
  void switchRegister(unsigned registerNumber);
  /** 换道时保持角度。 */
  void changeTrack(int before);
  /** 驱动器里的镜像换了时重新解析 WOZ。 */
  void refreshMedia();
  [[nodiscard]] std::uint8_t bitAt(const shared::disk::WozTrack& track, std::size_t pos) const;
  void setBit(const shared::disk::WozTrack& track, std::size_t pos, bool bit);

  contracts::hardware::Scheduler& scheduler_;
  double masterHz_;
  contracts::hardware::FloppyDrive* drive_{nullptr};
  /** 一个位单元占的主时钟周期数。 */
  double ticksPerBit_{1.0};
  std::optional<shared::disk::WozImage> woz_;
  /* 镜像身份，用来发现换盘。 */
  const std::uint8_t* imageData_{nullptr};
  std::size_t imageSize_{0};
  bool imageInserted_{false};
  std::uint64_t hostChanges_{0};

  /* 机械。 */
  unsigned cylinder_{0};
  unsigned head_{0};
  bool dirOut_{false};
  bool stepLine_{false};
  bool motor_{false};
  bool altMode_{false};

  /* 控制器。 */
  bool q6_{false};
  bool q7_{false};
  std::uint8_t latch_{0};
  bool latchFull_{false};
  bool latchRead_{false};
  std::uint8_t shift_{0};
  std::uint8_t writeReg_{0};

  /* 读头在磁道上的位置。 */
  contracts::hardware::MasterTime lastTick_{0};
  double bitPhase_{0};
  std::size_t bitPos_{0};
};

}  /* namespace ember::logic::hardware */