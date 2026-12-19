/*
 * ------------------------------------------------------------------------
 * 名称：user-store.cpp
 * 说明：电话局用户表的实现，见 user-store.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * ------------------------------------------------------------------------
 */

#include "users/user-store.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <stdexcept>

#include <nlohmann/json.hpp>

namespace ember::exchange {

using nlohmann::json;

namespace {

constexpr int FILE_VERSION = 2;

/** 比较两个口令，耗时与内容无关。 */
bool samePassword(const std::string& a, const std::string& b) {
  if (a.size() != b.size()) return false;
  unsigned difference = 0;
  for (std::size_t index = 0; index < a.size(); ++index) difference |= static_cast<unsigned>(static_cast<unsigned char>(a[index]) ^ static_cast<unsigned char>(b[index]));
  return difference == 0;
}

}  // namespace

UserStore::UserStore(std::filesystem::path file) : file_(std::move(file)) {}

bool UserStore::validName(const std::string& name) {
  if (name.empty() || name.size() > 15) return false;
  return std::all_of(name.begin(), name.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == '.' || c == '-'; });
}

bool UserStore::validPassword(const std::string& password) {
  if (password.empty() || password.size() > 32) return false;
  return std::all_of(password.begin(), password.end(), [](char c) { return c >= 0x21 && c <= 0x7E; });
}

bool UserStore::load(std::string& error) {
  std::lock_guard lock(mutex_);
  return loadLocked(error);
}

bool UserStore::loadLocked(std::string& error) const {
  records_.clear();
  std::error_code code;
  loadedTime_ = {};
  loadedSize_ = 0;
  if (!std::filesystem::exists(file_, code)) return true;
  loadedTime_ = std::filesystem::last_write_time(file_, code);
  loadedSize_ = std::filesystem::file_size(file_, code);
  std::ifstream stream(file_, std::ios::binary);
  if (!stream) {
    error = "无法读取用户文件 " + file_.string();
    return false;
  }
  const std::string text((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
  const json document = json::parse(text, nullptr, false);
  if (!document.is_object() || document.value("version", 0) != FILE_VERSION || !document.contains("users") || !document["users"].is_array()) {
    error = "用户文件的格式不对 " + file_.string();
    return false;
  }
  try {
    for (const json& item : document["users"]) {
      Record record;
      record.name = item.at("name").get<std::string>();
      record.password = item.at("password").get<std::string>();
      record.credits = item.value("credits", static_cast<std::int64_t>(0));
      if (!validName(record.name) || !validPassword(record.password)) throw std::runtime_error("bad record");
      records_.push_back(std::move(record));
    }
  } catch (const std::exception&) {
    records_.clear();
    error = "用户文件里有不合格的用户 " + file_.string();
    return false;
  }
  return true;
}

bool UserStore::saveLocked(std::string& error) const {
  json users = json::array();
  for (const Record& record : records_) {
    users.push_back({{"name", record.name}, {"password", record.password}, {"credits", record.credits}});
  }
  const json document = {{"version", FILE_VERSION}, {"users", users}};
  std::filesystem::path temporary = file_;
  temporary += ".tmp";
  std::error_code code;
  if (file_.has_parent_path()) std::filesystem::create_directories(file_.parent_path(), code);
  {
    std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
    const std::string text = document.dump(2) + "\n";
    stream.write(text.data(), static_cast<std::streamsize>(text.size()));
    stream.flush();
    if (!stream) {
      error = "无法写入 " + temporary.string();
      return false;
    }
  }
  // 口令是明文：只给所有者读写（Windows 上这只影响只读属性）
  std::filesystem::permissions(temporary, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write, std::filesystem::perm_options::replace, code);
  std::filesystem::rename(temporary, file_, code);
  if (code) {
    std::filesystem::remove(temporary, code);
    error = "无法替换用户文件 " + file_.string();
    return false;
  }
  loadedTime_ = std::filesystem::last_write_time(file_, code);
  loadedSize_ = std::filesystem::file_size(file_, code);
  return true;
}

/** 用户文件被别的程序（如 add-user）改过就重读；读不出来时保留内存里的用户。 */
void UserStore::refreshLocked() const {
  std::error_code code;
  if (!std::filesystem::exists(file_, code)) return;
  const auto modified = std::filesystem::last_write_time(file_, code);
  const auto size = std::filesystem::file_size(file_, code);
  if (code || (modified == loadedTime_ && size == loadedSize_)) return;
  const std::vector<Record> previous = records_;
  std::string ignored;
  if (!loadLocked(ignored)) {
    records_ = previous;
    loadedTime_ = modified;
    loadedSize_ = size;
  }
}

UserStore::Record UserStore::makeRecord(const std::string& name, const std::string& password, std::int64_t credits) const {
  Record record;
  record.name = name;
  record.password = password;
  record.credits = credits;
  return record;
}

UserStore::Record* UserStore::findLocked(const std::string& name) {
  const auto found = std::find_if(records_.begin(), records_.end(), [&name](const Record& record) { return record.name == name; });
  return found == records_.end() ? nullptr : &*found;
}

const UserStore::Record* UserStore::findLocked(const std::string& name) const {
  const auto found = std::find_if(records_.begin(), records_.end(), [&name](const Record& record) { return record.name == name; });
  return found == records_.end() ? nullptr : &*found;
}

bool UserStore::add(const std::string& name, const std::string& password, std::int64_t credits, std::string& error) {
  if (!validName(name)) {
    error = "用户名要写 1 到 15 个字符（字母、数字、_ . -）";
    return false;
  }
  if (!validPassword(password)) {
    error = "口令要写 1 到 32 个可见的 ASCII 字符";
    return false;
  }
  if (credits < 0) {
    error = "信用点不能是负数";
    return false;
  }
  std::lock_guard lock(mutex_);
  refreshLocked();
  if (findLocked(name) != nullptr) {
    error = "用户 " + name + " 已经存在";
    return false;
  }
  records_.push_back(makeRecord(name, password, credits));
  if (!saveLocked(error)) {
    records_.pop_back();
    return false;
  }
  return true;
}

bool UserStore::authenticate(const std::string& name, const std::string& password) const {
  std::lock_guard lock(mutex_);
  refreshLocked();
  const Record* record = findLocked(name);
  if (record == nullptr) return false;
  return samePassword(password, record->password);
}

std::optional<UserInfo> UserStore::find(const std::string& name) const {
  std::lock_guard lock(mutex_);
  refreshLocked();
  const Record* record = findLocked(name);
  if (record == nullptr) return std::nullopt;
  return UserInfo{record->name, record->credits};
}

bool UserStore::setPassword(const std::string& name, const std::string& password, std::string& error) {
  if (!validPassword(password)) {
    error = "口令要写 1 到 32 个可见的 ASCII 字符";
    return false;
  }
  std::lock_guard lock(mutex_);
  refreshLocked();
  Record* record = findLocked(name);
  if (record == nullptr) {
    error = "没有这个用户";
    return false;
  }
  const Record previous = *record;
  *record = makeRecord(name, password, record->credits);
  if (!saveLocked(error)) {
    *record = previous;
    return false;
  }
  return true;
}

bool UserStore::setCredits(const std::string& name, std::int64_t credits, std::string& error) {
  if (credits < 0) {
    error = "信用点不能是负数";
    return false;
  }
  std::lock_guard lock(mutex_);
  refreshLocked();
  Record* record = findLocked(name);
  if (record == nullptr) {
    error = "没有这个用户";
    return false;
  }
  const std::int64_t previous = record->credits;
  record->credits = credits;
  if (!saveLocked(error)) {
    record->credits = previous;
    return false;
  }
  return true;
}

bool UserStore::remove(const std::string& name, std::string& error) {
  std::lock_guard lock(mutex_);
  refreshLocked();
  const auto found = std::find_if(records_.begin(), records_.end(), [&name](const Record& record) { return record.name == name; });
  if (found == records_.end()) {
    error = "没有这个用户";
    return false;
  }
  const Record removed = *found;
  const auto index = found - records_.begin();
  records_.erase(found);
  if (!saveLocked(error)) {
    records_.insert(records_.begin() + index, removed);
    return false;
  }
  return true;
}

bool UserStore::transfer(const std::string& from, const std::string& to, std::int64_t amount, std::string& error) {
  std::lock_guard lock(mutex_);
  refreshLocked();
  Record* source = findLocked(from);
  Record* target = findLocked(to);
  if (source == nullptr || target == nullptr || source == target) {
    error = "没有这个用户";
    return false;
  }
  if (amount <= 0 || amount > source->credits) {
    error = "金额不合格";
    return false;
  }
  source->credits -= amount;
  target->credits += amount;
  if (!saveLocked(error)) {
    source->credits += amount;
    target->credits -= amount;
    return false;
  }
  return true;
}

std::size_t UserStore::count() const {
  std::lock_guard lock(mutex_);
  refreshLocked();
  return records_.size();
}

std::vector<UserInfo> UserStore::list() const {
  std::lock_guard lock(mutex_);
  refreshLocked();
  std::vector<UserInfo> result;
  for (const Record& record : records_) result.push_back({record.name, record.credits});
  return result;
}

}  // namespace ember::exchange
