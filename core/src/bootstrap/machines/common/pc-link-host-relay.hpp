/*
 * ------------------------------------------------------------------------
 * 名称：pc-link-host-relay.hpp
 * 说明：PC 通讯电缆宿主文件能力的转接：主机型号目录在运行模块里创建，
 *       而共享目录的宿主实现由排在它后面登记的 media 模块创建；
 *       转接对象先交给主机型号目录，之后再绑定真正的宿主实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-16
 * 备注：还没有绑定宿主实现时 ready() 为假，电缆按未连接处理，不会发起文件操作。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <memory>
#include <mutex>
#include <utility>

#include "contracts/hardware/pclink-host.hpp"

namespace ember::bootstrap {

/** PC 通讯电缆宿主文件能力的转接。 */
class PcLinkHostRelay final : public contracts::hardware::PcLinkHost {
 public:
  /** 绑定宿主实现，替换已有的。 */
  void bind(std::shared_ptr<contracts::hardware::PcLinkHost> target) {
    std::lock_guard lock(mutex_);
    target_ = std::move(target);
  }

  [[nodiscard]] bool ready() const override { const auto t = host(); return t != nullptr && t->ready(); }
  [[nodiscard]] int lastError() const override { const auto t = host(); return t ? t->lastError() : 0; }
  [[nodiscard]] int open(const std::string& path, bool write) override { const auto t = host(); return t ? t->open(path, write) : -1; }
  [[nodiscard]] int create(const std::string& path) override { const auto t = host(); return t ? t->create(path) : -1; }
  void close(int handle) override { const auto t = host(); if (t) t->close(handle); }
  [[nodiscard]] std::string handlePath(int handle) const override { const auto t = host(); return t ? t->handlePath(handle) : std::string(); }
  [[nodiscard]] int read(int handle, std::uint8_t* buffer, int count) override { const auto t = host(); return t ? t->read(handle, buffer, count) : -1; }
  [[nodiscard]] int write(int handle, const std::uint8_t* buffer, int count) override { const auto t = host(); return t ? t->write(handle, buffer, count) : -1; }
  [[nodiscard]] std::int64_t seek(int handle, std::int64_t offset, int method) override { const auto t = host(); return t ? t->seek(handle, offset, method) : -1; }
  [[nodiscard]] std::int64_t tell(int handle) override { const auto t = host(); return t ? t->tell(handle) : -1; }
  [[nodiscard]] std::int64_t fileSize(int handle) override { const auto t = host(); return t ? t->fileSize(handle) : -1; }
  bool truncate(int handle) override { const auto t = host(); return t != nullptr && t->truncate(handle); }
  bool setDateTime(int handle, std::uint16_t time, std::uint16_t date) override { const auto t = host(); return t != nullptr && t->setDateTime(handle, time, date); }
  bool remove(const std::string& path) override { const auto t = host(); return t != nullptr && t->remove(path); }
  bool rename(const std::string& from, const std::string& to) override { const auto t = host(); return t != nullptr && t->rename(from, to); }
  bool makeDir(const std::string& path) override { const auto t = host(); return t != nullptr && t->makeDir(path); }
  bool removeDir(const std::string& path) override { const auto t = host(); return t != nullptr && t->removeDir(path); }
  [[nodiscard]] bool isDir(const std::string& path) override { const auto t = host(); return t != nullptr && t->isDir(path); }
  [[nodiscard]] int attribute(const std::string& path) override { const auto t = host(); return t ? t->attribute(path) : -1; }
  bool setAttribute(const std::string& path, std::uint8_t attribute) override { const auto t = host(); return t != nullptr && t->setAttribute(path, attribute); }
  [[nodiscard]] int findFirst(const std::string& pattern, std::uint8_t attrMask, contracts::hardware::PcLinkFileInfo& info) override { const auto t = host(); return t ? t->findFirst(pattern, attrMask, info) : -1; }
  bool findNext(int find, contracts::hardware::PcLinkFileInfo& info) override { const auto t = host(); return t != nullptr && t->findNext(find, info); }
  void findClose(int find) override { const auto t = host(); if (t) t->findClose(find); }
  void driveSize(std::uint16_t& sectorsPerCluster, std::uint16_t& bytesPerSector, std::uint16_t& freeClusters, std::uint16_t& totalClusters) override {
    const auto t = host();
    if (t) {
      t->driveSize(sectorsPerCluster, bytesPerSector, freeClusters, totalClusters);
    } else {
      sectorsPerCluster = bytesPerSector = freeClusters = totalClusters = 0;
    }
  }

 private:
  /** 取当前绑定的宿主实现（加锁快照）。 */
  [[nodiscard]] std::shared_ptr<contracts::hardware::PcLinkHost> host() const {
    std::lock_guard lock(mutex_);
    return target_;
  }

  /** 保护 target_：绑定在主线程，文件操作在模拟线程。 */
  mutable std::mutex mutex_;
  /** 宿主文件能力的实现，还没有绑定时为空。 */
  std::shared_ptr<contracts::hardware::PcLinkHost> target_;
};

}  // namespace ember::bootstrap