/*
 * ------------------------------------------------------------------------
 * 名称：storage-block.hpp
 * 说明：卡带上的存储区实现：一块 ROM 或 RAM，数据在创建时从 NES 文件复制或清零；
 *       ROM 可以声明为闪存（SST39SF040 或 S29 系列的命令序列：解锁、字节编程、扇区/整片擦除、厂商 ID），
 *       带电池的 RAM 与闪存的改动经脏标志交给存档文件。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-14
 * 备注：窗口访问走不检查的 byteAt/writeAt（调用方保证偏移在容量内）；经契约的 read/write 访问时检查偏移，越界报错；
 *       ROM 拒绝普通写入，闪存只经 flashCommand 按命令序列改；带电池的 RAM 复位时保持内容；
 *       闪存保留一份原文，存档存 IPS 差异；上电复位清闪存的命令状态，软复位不动闪存芯片。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "contracts/hardware/hardware-error.hpp"
#include "contracts/hardware/storage-region.hpp"
#include "shared/errors/core-error.hpp"
#include "shared/i18n/i18n.hpp"
#include "shared/patches/ips-patch.hpp"

namespace ember::infra::mappers {

using ::ember::i18n::tr;

/** 闪存芯片型号：命令序列与扇区布局不同。 */
enum class FlashChip : std::uint8_t {
  /** SST39SF040：4K 扇区，解锁地址 $5555/$2AAA。 */
  Sst39sf040,
  /** S29 系列（S29AL/JL/GL）：64K 扇区（末扇区细分），解锁地址 $AAA/$555，另有解锁旁路。 */
  S29
};

/** 存储区。 */
class StorageBlock final : public contracts::hardware::StorageRegion {
 public:
  /**
   * @param kind 种类。
   * @param bytes 内容；容量可以为 0（文件里没有这一部分又没有后备存储时）。
   * @param battery 是否带电池，只对 RAM 有意义。
   * @param flash ROM 是闪存，只对 ROM 有意义。
   * @param chip 闪存芯片型号，只对闪存有意义。
   */
  StorageBlock(contracts::hardware::StorageKind kind, std::vector<std::uint8_t> bytes, bool battery, bool flash = false, FlashChip chip = FlashChip::Sst39sf040)
      : kind_(kind), battery_(battery), flash_(flash && kind == contracts::hardware::StorageKind::Rom), chip_(chip), bytes_(std::move(bytes)) {
    if (flash_) original_ = bytes_;
  }

  [[nodiscard]] contracts::hardware::StorageKind kind() const override { return kind_; }

  [[nodiscard]] std::size_t size() const override { return bytes_.size(); }

  [[nodiscard]] std::uint8_t read(std::size_t offset) const override {
    check(offset);
    return bytes_[offset];
  }

  bool write(std::size_t offset, std::uint8_t value) override {
    check(offset);
    return writeAt(offset, value);
  }

  void readBlock(std::size_t offset, std::span<std::uint8_t> out) const override {
    if (offset > bytes_.size() || out.size() > bytes_.size() - offset) throw shared::CoreError(contracts::hardware::ERROR_STORAGE_OUT_OF_RANGE, tr("读取范围超出存储区的容量"));
    std::copy_n(bytes_.begin() + static_cast<std::ptrdiff_t>(offset), out.size(), out.begin());
  }

  /** 读一个字节，不检查偏移。 */
  [[nodiscard]] std::uint8_t byteAt(std::size_t offset) const noexcept { return bytes_[offset]; }

  /** 写一个字节，不检查偏移；ROM 拒绝写入并返回 false。带电池的 RAM 被写后置脏标志。 */
  bool writeAt(std::size_t offset, std::uint8_t value) noexcept {
    if (kind_ == contracts::hardware::StorageKind::Rom) return false;
    bytes_[offset] = value;
    if (battery_) dirty_ = true;
    return true;
  }

  /** 是否带电池。 */
  [[nodiscard]] bool battery() const noexcept { return battery_; }

  /** 是否是闪存 ROM。 */
  [[nodiscard]] bool flash() const noexcept { return flash_; }

  /** 带电池的 RAM 自上次清除以来被写过。 */
  [[nodiscard]] bool batteryDirty() const noexcept { return dirty_; }
  /** 闪存自上次清除以来被命令序列改过。 */
  [[nodiscard]] bool flashDirty() const noexcept { return flashDirty_; }
  void clearDirty() noexcept {
    dirty_ = false;
    flashDirty_ = false;
  }
  /** 读档等直接改内容后置脏标志（带电池的 RAM）。 */
  void markDirty() noexcept {
    if (battery_) dirty_ = true;
  }

  /**
   * 闪存的一次命令写入（SST39SF040）：地址是闪存芯片内的偏移。
   * 解锁序列 $5555=$AA、$2AAA=$55、$5555=命令（$A0 字节编程、$80 擦除、$90 进厂商 ID、$F0 复位）；
   * 编程把数据与现有内容相与；擦除序列再来 $5555=$AA、$2AAA=$55，然后 $5555=$10 整片擦除
   * 或任意地址=$30 擦除该地址所在的 4K 扇区。不是闪存时忽略。
   */
  void flashCommand(std::size_t address, std::uint8_t value) noexcept {
    if (!flash_) return;
    if (chip_ == FlashChip::S29) {
      s29Command(address, value);
      return;
    }
    const std::size_t command = address & 0x7FFFU;
    if (flashMode_ == FlashMode::Wait) {
      if (flashCycle_ == 0) {
        if (command == 0x5555 && value == 0xAA) {
          ++flashCycle_;
        } else if (value == 0xF0) {
          flashSoftwareId_ = false;
        }
      } else if (flashCycle_ == 1 && command == 0x2AAA && value == 0x55) {
        ++flashCycle_;
      } else if (flashCycle_ == 2 && command == 0x5555) {
        switch (value) {
          case 0x80:
            flashMode_ = FlashMode::Erase;
            ++flashCycle_;
            break;
          case 0x90:
            flashCycle_ = 0;
            flashSoftwareId_ = true;
            break;
          case 0xA0:
            flashMode_ = FlashMode::Write;
            flashCycle_ = 0;
            break;
          case 0xF0:
            flashCycle_ = 0;
            flashSoftwareId_ = false;
            break;
          default:
            flashCycle_ = 0;
            break;
        }
      } else {
        flashCycle_ = 0;
      }
      return;
    }
    if (flashMode_ == FlashMode::Write) {
      if (address < bytes_.size()) {
        bytes_[address] &= value;
        flashDirty_ = true;
      }
      flashMode_ = FlashMode::Wait;
      flashCycle_ = 0;
      return;
    }
    /* 擦除：第 4、5 次解锁，第 6 次选整片或扇区。 */
    if (flashCycle_ == 3) {
      if (command == 0x5555 && value == 0xAA) ++flashCycle_;
      else resetFlashCommand();
    } else if (flashCycle_ == 4) {
      if (command == 0x2AAA && value == 0x55) ++flashCycle_;
      else resetFlashCommand();
    } else if (flashCycle_ == 5) {
      if (command == 0x5555 && value == 0x10) {
        std::fill(bytes_.begin(), bytes_.end(), std::uint8_t{0xFF});
        flashDirty_ = true;
      } else if (value == 0x30) {
        const std::size_t offset = address & 0x7F000U;
        if (offset + 0x1000 <= bytes_.size()) {
          std::fill(bytes_.begin() + static_cast<std::ptrdiff_t>(offset), bytes_.begin() + static_cast<std::ptrdiff_t>(offset + 0x1000), std::uint8_t{0xFF});
          flashDirty_ = true;
        }
      }
      resetFlashCommand();
    } else {
      resetFlashCommand();
    }
  }

  /** 厂商 ID 模式时窗口读到的字节；不在该模式时为空。SST 与 S29 的 ID 布局不同。 */
  [[nodiscard]] std::optional<std::uint8_t> flashIdByte(std::uint16_t address) const noexcept {
    if (!flashSoftwareId_) return std::nullopt;
    if (chip_ == FlashChip::S29) return s29IdByte(address);
    switch (address & 0x1FFU) {
      case 0:
        return 0xBF;
      case 1:
        return 0xB7;
      default:
        return 0xFF;
    }
  }

  /** 闪存现在内容与原文的 IPS 差异；没有改动时为空。 */
  [[nodiscard]] std::vector<std::uint8_t> flashPatch() const { return flash_ ? shared::createIpsPatch(original_, bytes_) : std::vector<std::uint8_t>{}; }

  /** 闪存内容恢复为原文（读档时存档里没有差异）。 */
  void resetFlashContent() noexcept {
    if (!flash_) return;
    bytes_ = original_;
    flashDirty_ = false;
  }

  /** 把 IPS 差异应用到闪存内容上；不是闪存或补丁不合格式时返回 false。 */
  bool applyFlashPatch(std::span<const std::uint8_t> patch) {
    if (!flash_) return false;
    const auto patched = shared::applyIpsPatch(original_, patch);
    if (!patched || patched->size() != bytes_.size()) return false;
    bytes_ = *patched;
    flashDirty_ = !std::equal(bytes_.begin(), bytes_.end(), original_.begin());
    return true;
  }

  /** 调试改写：不论 ROM 还是 RAM 都直接改一个字节，不检查偏移。 */
  void patchAt(std::size_t offset, std::uint8_t value) noexcept { bytes_[offset] = value; }

  /** 上电复位：不带电池的 RAM 清零，ROM 与带电池的 RAM 保持；闪存的命令状态与厂商 ID 模式清除。 */
  void powerCycle() noexcept {
    if (kind_ == contracts::hardware::StorageKind::Ram && !battery_) std::fill(bytes_.begin(), bytes_.end(), std::uint8_t{0});
    resetFlashCommand();
    flashSoftwareId_ = false;
    unlockBypass_ = false;
  }

  /** 闪存命令状态（存档用）：模式、解锁进度、厂商 ID 模式、解锁旁路。 */
  [[nodiscard]] std::uint8_t flashMode() const noexcept { return static_cast<std::uint8_t>(flashMode_); }
  [[nodiscard]] std::uint8_t flashCycle() const noexcept { return flashCycle_; }
  [[nodiscard]] bool flashSoftwareId() const noexcept { return flashSoftwareId_; }
  [[nodiscard]] bool flashUnlockBypass() const noexcept { return unlockBypass_; }
  void setFlashState(std::uint8_t mode, std::uint8_t cycle, bool softwareId, bool unlockBypass = false) noexcept {
    flashMode_ = mode <= 2 ? static_cast<FlashMode>(mode) : FlashMode::Wait;
    flashCycle_ = cycle <= 5 ? cycle : 0;
    flashSoftwareId_ = softwareId;
    unlockBypass_ = unlockBypass;
  }

 private:
  /** 闪存命令状态机的阶段。 */
  enum class FlashMode : std::uint8_t { Wait, Write, Erase };

  void resetFlashCommand() noexcept {
    flashMode_ = FlashMode::Wait;
    flashCycle_ = 0;
  }

  /** S29 的型号按容量定（决定 ID 与末扇区的细分）。 */
  [[nodiscard]] unsigned s29Model() const noexcept {
    switch (bytes_.size()) {
      case 0x200000:
        return 1;  // S29AL016
      case 0x400000:
        return 2;  // S29JL032
      case 0x800000:
        return 3;  // S29GL064S
      default:
        return 0;  // S29AL008
    }
  }

  /** S29 厂商 ID 模式的读字节。 */
  [[nodiscard]] std::uint8_t s29IdByte(std::uint16_t address) const noexcept {
    const unsigned model = s29Model();
    switch (address & 0x1FFU) {
      case 0x00:
        return 0x01;
      case 0x02:
        return model == 0 ? 0x5B : (model == 1 ? 0x49 : 0x7E);
      case 0x1C:
        return model == 2 ? 0x0A : (model == 3 ? 0x10 : 0xFF);
      case 0x1E:
        return model >= 2 ? 0x00 : 0xFF;
      default:
        return 0xFF;
    }
  }

  /** S29 的一次命令写入：解锁地址 $AAA/$555，另有解锁旁路模式。 */
  void s29Command(std::size_t address, std::uint8_t value) noexcept {
    const std::size_t command = address & 0xFFFU;
    if (flashMode_ == FlashMode::Wait) {
      if (unlockBypass_) {
        if (flashCycle_ == 0) {
          if (value == 0xA0) {
            flashMode_ = FlashMode::Write;
          } else if (value == 0x90) {
            ++flashCycle_;
          } else {
            resetFlashCommand();
          }
        } else {
          if (value == 0x00) unlockBypass_ = false;
          resetFlashCommand();
        }
        return;
      }
      if (flashCycle_ == 0) {
        if (command == 0xAAA && value == 0xAA) {
          ++flashCycle_;
        } else if (value == 0xF0) {
          flashSoftwareId_ = false;
        }
      } else if (flashCycle_ == 1 && command == 0x555 && value == 0x55) {
        ++flashCycle_;
      } else if (flashCycle_ == 2 && command == 0xAAA) {
        switch (value) {
          case 0x20:
            resetFlashCommand();
            unlockBypass_ = true;
            break;
          case 0x80:
            flashMode_ = FlashMode::Erase;
            ++flashCycle_;
            break;
          case 0x90:
            resetFlashCommand();
            flashSoftwareId_ = true;
            break;
          case 0xA0:
            flashMode_ = FlashMode::Write;
            flashCycle_ = 0;
            break;
          case 0xF0:
            resetFlashCommand();
            flashSoftwareId_ = false;
            break;
          default:
            flashCycle_ = 0;
            break;
        }
      } else {
        flashCycle_ = 0;
      }
      return;
    }
    if (flashMode_ == FlashMode::Write) {
      if (address < bytes_.size()) {
        bytes_[address] &= value;
        flashDirty_ = true;
      }
      resetFlashCommand();
      return;
    }
    /* 擦除：第 4、5 次解锁，第 6 次选整片或扇区（64K 一页，末页细分）。 */
    if (flashCycle_ == 3) {
      if (command == 0xAAA && value == 0xAA) ++flashCycle_;
      else resetFlashCommand();
    } else if (flashCycle_ == 4) {
      if (command == 0x555 && value == 0x55) ++flashCycle_;
      else resetFlashCommand();
    } else if (flashCycle_ == 5) {
      if (command == 0xAAA && value == 0x10) {
        std::fill(bytes_.begin(), bytes_.end(), std::uint8_t{0xFF});
        flashDirty_ = true;
      } else if (value == 0x30) {
        s29EraseSector(address);
      }
      resetFlashCommand();
    } else {
      resetFlashCommand();
    }
  }

  /** S29 擦除一个 64K 扇区；最后一个扇区按型号细分成更小的段。 */
  void s29EraseSector(std::size_t address) noexcept {
    const std::size_t page = address / 0x10000U;
    const std::size_t pageCount = bytes_.size() / 0x10000U;
    if (pageCount == 0 || page >= pageCount) return;
    if (page != pageCount - 1) {
      const std::size_t offset = page * 0x10000U;
      std::fill(bytes_.begin() + static_cast<std::ptrdiff_t>(offset), bytes_.begin() + static_cast<std::ptrdiff_t>(offset + 0x10000U), std::uint8_t{0xFF});
      flashDirty_ = true;
      return;
    }
    /* 末扇区：AL 型是 32/8/8/16K，JL/GL 型是 8 个 8K。 */
    const std::array<unsigned, 8> sizes = s29Model() >= 2 ? std::array<unsigned, 8>{8, 8, 8, 8, 8, 8, 8, 8} : std::array<unsigned, 8>{32, 8, 8, 16, 0, 0, 0, 0};
    const std::size_t offsetKb = (address & 0xFFFFU) / 1024U;
    std::size_t segOffset = 0;
    std::size_t segSize = 0;
    for (const unsigned size : sizes) {
      if (size == 0 || segOffset + size > offsetKb) break;
      segOffset += size;
      segSize = size;
    }
    if (segSize == 0) return;
    const std::size_t offset = page * 0x10000U + segOffset * 1024U;
    if (offset + segSize * 1024U > bytes_.size()) return;
    std::fill(bytes_.begin() + static_cast<std::ptrdiff_t>(offset), bytes_.begin() + static_cast<std::ptrdiff_t>(offset + segSize * 1024U), std::uint8_t{0xFF});
    flashDirty_ = true;
  }

  void check(std::size_t offset) const {
    if (offset >= bytes_.size()) throw shared::CoreError(contracts::hardware::ERROR_STORAGE_OUT_OF_RANGE, tr("访问超出存储区的容量"));
  }

  contracts::hardware::StorageKind kind_;
  bool battery_;
  bool flash_;
  FlashChip chip_{FlashChip::Sst39sf040};
  std::vector<std::uint8_t> bytes_;
  /** 闪存的原文（存档的差异基准），只有闪存才有。 */
  std::vector<std::uint8_t> original_;
  FlashMode flashMode_{FlashMode::Wait};
  std::uint8_t flashCycle_{0};
  bool flashSoftwareId_{false};
  bool unlockBypass_{false};
  bool dirty_{false};
  bool flashDirty_{false};
};

}  // namespace ember::infra::mappers
