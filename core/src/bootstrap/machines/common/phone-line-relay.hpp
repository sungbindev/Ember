/*
 * ------------------------------------------------------------------------
 * 名称：phone-line-relay.hpp
 * 说明：电话线的转接：主机型号目录在运行模块里创建，真正连到电话局的线路由排在它后面登记的 modem 模块创建；
 *       转接对象先交给主机型号目录，之后再绑定真正的线路。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：还没有绑定线路时当作没有电话线（不可用，不送也不收）；绑定与转发都加锁（绑定在核心启动与设置变化时，转发在模拟线程上）。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <memory>
#include <mutex>
#include <utility>

#include "contracts/hardware/phone-line.hpp"

namespace ember::bootstrap {

/** 电话线的转接。 */
class PhoneLineRelay final : public contracts::hardware::PhoneLine {
 public:
  /** 绑定线路，替换已有的；为空表示没有电话线。 */
  void bind(std::shared_ptr<contracts::hardware::PhoneLine> target) {
    std::lock_guard lock(mutex_);
    target_ = std::move(target);
  }

  [[nodiscard]] bool available() const override {
    const auto target = current();
    return target != nullptr && target->available();
  }

  void setHook(bool offHook, std::uint64_t position) override {
    if (const auto target = current()) target->setHook(offHook, position);
  }

  void write(std::span<const std::int16_t> samples) override {
    if (const auto target = current()) target->write(samples);
  }

  std::size_t read(std::span<std::int16_t> out) override {
    const auto target = current();
    return target != nullptr ? target->read(out) : 0;
  }

  [[nodiscard]] bool ringing() const override {
    const auto target = current();
    return target != nullptr && target->ringing();
  }

 private:
  [[nodiscard]] std::shared_ptr<contracts::hardware::PhoneLine> current() const {
    std::lock_guard lock(mutex_);
    return target_;
  }

  /** 保护 target_：绑定在主线程，转发在模拟线程。 */
  mutable std::mutex mutex_;
  /** 真正的线路，还没有绑定时为空。 */
  std::shared_ptr<contracts::hardware::PhoneLine> target_;
};

}  /* namespace ember::bootstrap */
