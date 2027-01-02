/*
 * ------------------------------------------------------------------------
 * 名称：user-store.hpp
 * 说明：电话局的用户表：用户名、口令（明文）与信用点，保存在 JSON 文件里；登录验证、改口令、转信用点。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：口令在文件里是明文，文件写出时只给所有者读写；每次修改立即写回文件（先写临时文件再改名），写不进去时修改不生效；用户名 1 到 15 个字符（字母、数字、_ . -），口令 1 到 32 个可见 ASCII 字符；
 *       所有方法都加锁，界面线程与主机线程可以同时用。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace ember::exchange {

/** 用户的公开信息。 */
struct UserInfo {
  std::string name;
  std::int64_t credits{0};
};

/** 用户表。 */
class UserStore {
 public:
  explicit UserStore(std::filesystem::path file);

  /** 读文件；文件不存在时是空表，格式不对时返回 false 并说明原因。 */
  [[nodiscard]] bool load(std::string& error);

  [[nodiscard]] bool add(const std::string& name, const std::string& password, std::int64_t credits, std::string& error);
  [[nodiscard]] bool authenticate(const std::string& name, const std::string& password) const;
  [[nodiscard]] std::optional<UserInfo> find(const std::string& name) const;
  [[nodiscard]] bool setPassword(const std::string& name, const std::string& password, std::string& error);
  /** 把用户的信用点直接设成 credits（管理员用，不能是负数）。 */
  [[nodiscard]] bool setCredits(const std::string& name, std::int64_t credits, std::string& error);
  [[nodiscard]] bool remove(const std::string& name, std::string& error);
  /** 从 from 转 amount 个信用点给 to：金额要大于 0 且不超过余额，不能转给自己。 */
  [[nodiscard]] bool transfer(const std::string& from, const std::string& to, std::int64_t amount, std::string& error);
  [[nodiscard]] std::size_t count() const;
  [[nodiscard]] std::vector<UserInfo> list() const;

  [[nodiscard]] static bool validName(const std::string& name);
  [[nodiscard]] static bool validPassword(const std::string& password);

 private:
  struct Record {
    std::string name;
    std::string password;
    std::int64_t credits{0};
  };

  [[nodiscard]] Record* findLocked(const std::string& name);
  [[nodiscard]] const Record* findLocked(const std::string& name) const;
  [[nodiscard]] Record makeRecord(const std::string& name, const std::string& password, std::int64_t credits) const;
  [[nodiscard]] bool saveLocked(std::string& error) const;
  [[nodiscard]] bool loadLocked(std::string& error) const;
  void refreshLocked() const;

  std::filesystem::path file_;
  mutable std::mutex mutex_;
  mutable std::vector<Record> records_;
  mutable std::filesystem::file_time_type loadedTime_{};
  mutable std::uintmax_t loadedSize_{0};
};

}  // namespace ember::exchange
