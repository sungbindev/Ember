/*
 * ------------------------------------------------------------------------
 * 名称：pclink-directory.hpp
 * 说明：PC 通讯电缆共享目录的宿主实现：用宿主文件系统把一个电脑目录提供给电缆设备，
 *       实现 contracts/hardware/pclink-host.hpp 的文件能力（句柄表、查找表、DOS 风格出错码）。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-17
 * 备注：路径是相对共享根部的 DOS 风格路径；名字按 8.3 大写处理。
 *       在模拟线程上被调用，操作同步完成；共享根部由 setRoot 设置（界面选目录时）。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <string>

#include "contracts/hardware/pclink-host.hpp"

namespace ember::infra::media {

/** 共享目录的宿主文件能力。 */
class PcLinkDirectory final : public contracts::hardware::PcLinkHost {
 public:
  /** 设置共享根部；目录不存在时 ready 为假。 */
  void setRoot(const std::string& root);
  /** 当前共享根部（UTF-8，未设置时为空）。 */
  [[nodiscard]] std::string root() const {
    const auto text = root_.u8string();
    return std::string(text.begin(), text.end());
  }

  [[nodiscard]] bool ready() const override { return ready_; }
  [[nodiscard]] int lastError() const override { return lastError_; }

  [[nodiscard]] int open(const std::string& path, bool write) override;
  [[nodiscard]] int create(const std::string& path) override;
  void close(int handle) override;
  [[nodiscard]] std::string handlePath(int handle) const override;
  [[nodiscard]] int read(int handle, std::uint8_t* buffer, int count) override;
  [[nodiscard]] int write(int handle, const std::uint8_t* buffer, int count) override;
  [[nodiscard]] std::int64_t seek(int handle, std::int64_t offset, int method) override;
  [[nodiscard]] std::int64_t tell(int handle) override;
  [[nodiscard]] std::int64_t fileSize(int handle) override;
  bool truncate(int handle) override;
  bool setDateTime(int handle, std::uint16_t time, std::uint16_t date) override;

  bool remove(const std::string& path) override;
  bool rename(const std::string& from, const std::string& to) override;
  bool makeDir(const std::string& path) override;
  bool removeDir(const std::string& path) override;
  [[nodiscard]] bool isDir(const std::string& path) override;
  [[nodiscard]] int attribute(const std::string& path) override;
  bool setAttribute(const std::string& path, std::uint8_t attribute) override;

  [[nodiscard]] int findFirst(const std::string& pattern, std::uint8_t attrMask, contracts::hardware::PcLinkFileInfo& info) override;
  bool findNext(int find, contracts::hardware::PcLinkFileInfo& info) override;
  void findClose(int find) override;

  void driveSize(std::uint16_t& sectorsPerCluster, std::uint16_t& bytesPerSector, std::uint16_t& freeClusters, std::uint16_t& totalClusters) override;

 private:
  struct Handle {
    std::shared_ptr<std::fstream> stream;
    std::string path;
    bool writable{false};
    std::int64_t position{0};
  };
  struct Find {
    std::filesystem::path dir;
    std::string basePattern;
    std::string extPattern;
    std::uint8_t attrMask{0};
    std::filesystem::directory_iterator it;
    std::filesystem::directory_iterator end;
  };

  [[nodiscard]] std::filesystem::path resolve(const std::string& path) const;
  bool setError(int code);
  [[nodiscard]] contracts::hardware::PcLinkFileInfo entryInfo(const std::filesystem::directory_entry& entry) const;
  bool advanceFind(Find& find, contracts::hardware::PcLinkFileInfo& info);

  std::filesystem::path root_;
  bool ready_{false};
  int lastError_{0};
  int nextHandle_{0};
  int nextFind_{0};
  std::map<int, Handle> handles_;
  std::map<int, Find> finds_;
};

}  /* namespace ember::infra::media */