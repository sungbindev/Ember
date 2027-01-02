/*
 * ------------------------------------------------------------------------
 * 名称：pclink-directory.cpp
 * 说明：PC 通讯电缆共享目录的宿主实现：句柄表与查找表、8.3 名字与通配匹配、
 *       DOS 打包日期时间与属性、按共享根部解析路径并防止越界。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-17
 * 备注：出错码沿用 DOS 值；长文件名按 8.3 截断大写处理（共享目录里多是 8.3 名字）。
 * ------------------------------------------------------------------------
 */

#include "infra/media/pclink-directory.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <ctime>
#include <system_error>

namespace ember::infra::media {

namespace fs = std::filesystem;
namespace hw = contracts::hardware;

namespace {

/** DOS 出错码。 */
constexpr int ERR_OK = 0;
constexpr int ERR_FILE_NOT_FOUND = 2;
constexpr int ERR_PATH_NOT_FOUND = 3;
constexpr int ERR_ACCESS_DENIED = 5;
constexpr int ERR_NO_MORE = 18;

/** UTF-8 文本转宿主路径。 */
fs::path toPath(const std::string& text) { return fs::path(std::u8string(text.begin(), text.end())); }

/** 宿主路径转 UTF-8 文本。 */
std::string toUtf8(const fs::path& path) {
  const auto text = path.u8string();
  return std::string(text.begin(), text.end());
}

std::string upper(std::string value) {
  for (char& c : value) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  return value;
}

/** 把宿主文件名转成 8.3 大写（主名截到 8、扩展名截到 3）。 */
void splitName(const std::string& filename, std::string& base, std::string& ext) {
  const std::string name = upper(filename);
  const std::size_t dot = name.rfind('.');
  base = dot == std::string::npos ? name : name.substr(0, dot);
  ext = dot == std::string::npos ? std::string() : name.substr(dot + 1);
  if (base.size() > 8) base = base.substr(0, 8);
  if (ext.size() > 3) ext = ext.substr(0, 3);
}

/** 把 DOS 名字（BASE.EXT）转成 11 字节空格补齐的 FCB，保留 '?' 通配。 */
void patternToFcb(const std::string& pattern, std::string& base, std::string& ext) {
  std::string name = upper(pattern);
  const std::size_t dot = name.find('.');
  base = dot == std::string::npos ? name : name.substr(0, dot);
  ext = dot == std::string::npos ? std::string() : name.substr(dot + 1);
  if (base == "*") base = "????????";
  if (ext == "*") ext = "???";
  base.resize(8, ' ');
  ext.resize(3, ' ');
}

/** FCB 通配匹配：'?' 匹配任意一个字符（含补齐空格），空格只匹配空格，其余不区分大小写。 */
bool fcbMatch(const std::string& patternBase, const std::string& patternExt, const std::string& base, const std::string& ext) {
  std::string nameBase = base;
  std::string nameExt = ext;
  nameBase.resize(8, ' ');
  nameExt.resize(3, ' ');
  for (std::size_t i = 0; i < 8; ++i) {
    if (patternBase[i] == '?') continue;
    if (patternBase[i] != nameBase[i]) return false;
  }
  for (std::size_t i = 0; i < 3; ++i) {
    if (patternExt[i] == '?') continue;
    if (patternExt[i] != nameExt[i]) return false;
  }
  return true;
}

/** 宿主文件时间转 DOS 打包日期时间。 */
void dosDateTime(const fs::path& path, std::uint16_t& time, std::uint16_t& date) {
  time = 0;
  date = 0;
  std::error_code ec;
  const auto ftime = fs::last_write_time(path, ec);
  if (ec) return;
  const auto sctp = std::chrono::time_point_cast<std::chrono::system_clock::duration>(ftime - fs::file_time_type::clock::now() + std::chrono::system_clock::now());
  const std::time_t tt = std::chrono::system_clock::to_time_t(sctp);
  std::tm tm{};
#if defined(_WIN32)
  localtime_s(&tm, &tt);
#else
  localtime_r(&tt, &tm);
#endif
  int year = tm.tm_year + 1900;
  if (year < 1980) year = 1980;
  date = static_cast<std::uint16_t>(((year - 1980) << 9) | ((tm.tm_mon + 1) << 5) | tm.tm_mday);
  time = static_cast<std::uint16_t>((tm.tm_hour << 11) | (tm.tm_min << 5) | (tm.tm_sec / 2));
}

/** DOS 打包日期时间转宿主文件时间。 */
fs::file_time_type fromDosDateTime(std::uint16_t time, std::uint16_t date) {
  std::tm tm{};
  tm.tm_year = ((date >> 9) & 0x7F) + 80;
  tm.tm_mon = ((date >> 5) & 0x0F) - 1;
  tm.tm_mday = date & 0x1F;
  tm.tm_hour = (time >> 11) & 0x1F;
  tm.tm_min = (time >> 5) & 0x3F;
  tm.tm_sec = (time & 0x1F) * 2;
  const std::time_t tt = std::mktime(&tm);
  const auto sys = std::chrono::system_clock::from_time_t(tt);
  return fs::file_time_type::clock::now() + (sys - std::chrono::system_clock::now());
}

}  /* namespace */

void PcLinkDirectory::setRoot(const std::string& root) {
  root_ = toPath(root);
  std::error_code ec;
  ready_ = !root.empty() && fs::is_directory(root_, ec);
  handles_.clear();
  finds_.clear();
  lastError_ = ERR_OK;
}

std::filesystem::path PcLinkDirectory::resolve(const std::string& path) const {
  std::string normalized = path;
  std::replace(normalized.begin(), normalized.end(), '\\', '/');
  fs::path full = root_ / toPath(normalized);
  full = full.lexically_normal();
  /* 限制在共享根部内，防止路径越界。 */
  const auto rootNorm = root_.lexically_normal();
  const auto rel = full.lexically_relative(rootNorm);
  if (rel.empty() || *rel.begin() == "..") return rootNorm;
  return full;
}

bool PcLinkDirectory::setError(int code) {
  lastError_ = code;
  return code == ERR_OK;
}

int PcLinkDirectory::open(const std::string& path, bool write) {
  const fs::path full = resolve(path);
  std::error_code ec;
  if (!fs::exists(full, ec) || fs::is_directory(full, ec)) return setError(ERR_FILE_NOT_FOUND), -1;
  auto mode = std::ios::in | std::ios::binary;
  if (write) mode |= std::ios::out;
  auto stream = std::make_shared<std::fstream>(full, mode);
  if (!stream->is_open()) {
    if (write) {
      stream = std::make_shared<std::fstream>(full, std::ios::in | std::ios::binary);
      if (!stream->is_open()) return setError(ERR_ACCESS_DENIED), -1;
      write = false;
    } else {
      return setError(ERR_ACCESS_DENIED), -1;
    }
  }
  const int handle = nextHandle_++;
  handles_[handle] = Handle{stream, path, write, 0};
  setError(ERR_OK);
  return handle;
}

int PcLinkDirectory::create(const std::string& path) {
  const fs::path full = resolve(path);
  auto stream = std::make_shared<std::fstream>(full, std::ios::in | std::ios::out | std::ios::binary | std::ios::trunc);
  if (!stream->is_open()) {
    stream = std::make_shared<std::fstream>(full, std::ios::out | std::ios::binary | std::ios::trunc);
    if (!stream->is_open()) return setError(ERR_ACCESS_DENIED), -1;
  }
  const int handle = nextHandle_++;
  handles_[handle] = Handle{stream, path, true, 0};
  setError(ERR_OK);
  return handle;
}

void PcLinkDirectory::close(int handle) {
  const auto it = handles_.find(handle);
  if (it == handles_.end()) return;
  it->second.stream->close();
  handles_.erase(it);
}

std::string PcLinkDirectory::handlePath(int handle) const {
  const auto it = handles_.find(handle);
  return it == handles_.end() ? std::string() : it->second.path;
}

int PcLinkDirectory::read(int handle, std::uint8_t* buffer, int count) {
  const auto it = handles_.find(handle);
  if (it == handles_.end()) return setError(ERR_ACCESS_DENIED), -1;
  Handle& h = it->second;
  h.stream->seekg(h.position);
  h.stream->read(reinterpret_cast<char*>(buffer), count);
  const std::streamsize got = h.stream->gcount();
  h.stream->clear();
  h.position += got;
  setError(ERR_OK);
  return static_cast<int>(got);
}

int PcLinkDirectory::write(int handle, const std::uint8_t* buffer, int count) {
  const auto it = handles_.find(handle);
  if (it == handles_.end() || !it->second.writable) return setError(ERR_ACCESS_DENIED), -1;
  Handle& h = it->second;
  h.stream->seekp(h.position);
  h.stream->write(reinterpret_cast<const char*>(buffer), count);
  if (!h.stream->good()) return setError(ERR_ACCESS_DENIED), -1;
  h.stream->flush();
  h.position += count;
  setError(ERR_OK);
  return count;
}

std::int64_t PcLinkDirectory::seek(int handle, std::int64_t offset, int method) {
  const auto it = handles_.find(handle);
  if (it == handles_.end()) return setError(ERR_ACCESS_DENIED), -1;
  Handle& h = it->second;
  std::int64_t base = 0;
  if (method == 1) base = h.position;
  else if (method == 2) base = fileSize(handle);
  const std::int64_t pos = base + offset;
  if (pos < 0) return setError(ERR_ACCESS_DENIED), -1;
  h.position = pos;
  setError(ERR_OK);
  return pos;
}

std::int64_t PcLinkDirectory::tell(int handle) {
  const auto it = handles_.find(handle);
  if (it == handles_.end()) return setError(ERR_ACCESS_DENIED), -1;
  return it->second.position;
}

std::int64_t PcLinkDirectory::fileSize(int handle) {
  const auto it = handles_.find(handle);
  if (it == handles_.end()) return setError(ERR_ACCESS_DENIED), -1;
  std::error_code ec;
  const auto size = fs::file_size(resolve(it->second.path), ec);
  if (ec) return setError(ERR_FILE_NOT_FOUND), -1;
  return static_cast<std::int64_t>(size);
}

bool PcLinkDirectory::truncate(int handle) {
  const auto it = handles_.find(handle);
  if (it == handles_.end()) return setError(ERR_ACCESS_DENIED), false;
  std::error_code ec;
  fs::resize_file(resolve(it->second.path), static_cast<std::uintmax_t>(it->second.position), ec);
  return setError(ec ? ERR_ACCESS_DENIED : ERR_OK);
}

bool PcLinkDirectory::setDateTime(int handle, std::uint16_t time, std::uint16_t date) {
  const auto it = handles_.find(handle);
  if (it == handles_.end()) return setError(ERR_ACCESS_DENIED), false;
  std::error_code ec;
  it->second.stream->close();
  fs::last_write_time(resolve(it->second.path), fromDosDateTime(time, date), ec);
  auto mode = std::ios::in | std::ios::binary;
  if (it->second.writable) mode |= std::ios::out;
  it->second.stream->open(resolve(it->second.path), mode);
  return setError(ec ? ERR_ACCESS_DENIED : ERR_OK);
}

bool PcLinkDirectory::remove(const std::string& path) {
  std::error_code ec;
  const fs::path full = resolve(path);
  if (!fs::exists(full, ec) || fs::is_directory(full, ec)) return setError(ERR_FILE_NOT_FOUND), false;
  const bool ok = fs::remove(full, ec);
  return setError(ok ? ERR_OK : ERR_ACCESS_DENIED);
}

bool PcLinkDirectory::rename(const std::string& from, const std::string& to) {
  std::error_code ec;
  fs::rename(resolve(from), resolve(to), ec);
  return setError(ec ? ERR_FILE_NOT_FOUND : ERR_OK);
}

bool PcLinkDirectory::makeDir(const std::string& path) {
  std::error_code ec;
  const fs::path full = resolve(path);
  if (fs::exists(full, ec)) return setError(ERR_ACCESS_DENIED), false;
  const bool ok = fs::create_directory(full, ec);
  return setError(ok ? ERR_OK : ERR_PATH_NOT_FOUND);
}

bool PcLinkDirectory::removeDir(const std::string& path) {
  std::error_code ec;
  const fs::path full = resolve(path);
  if (!fs::is_directory(full, ec)) return setError(ERR_PATH_NOT_FOUND), false;
  const bool ok = fs::remove(full, ec);
  return setError(ok ? ERR_OK : ERR_ACCESS_DENIED);
}

bool PcLinkDirectory::isDir(const std::string& path) {
  std::error_code ec;
  const bool ok = fs::is_directory(resolve(path), ec);
  setError(ok ? ERR_OK : ERR_PATH_NOT_FOUND);
  return ok;
}

int PcLinkDirectory::attribute(const std::string& path) {
  std::error_code ec;
  const fs::path full = resolve(path);
  if (!fs::exists(full, ec)) return setError(ERR_FILE_NOT_FOUND), -1;
  int attr = 0x20;
  if (fs::is_directory(full, ec)) attr = 0x10;
  const auto perms = fs::status(full, ec).permissions();
  if ((perms & fs::perms::owner_write) == fs::perms::none) attr |= 0x01;
  setError(ERR_OK);
  return attr;
}

bool PcLinkDirectory::setAttribute(const std::string& path, std::uint8_t attribute) {
  std::error_code ec;
  const fs::path full = resolve(path);
  auto perms = fs::status(full, ec).permissions();
  if ((attribute & 0x01) != 0) perms &= ~fs::perms::owner_write;
  else perms |= fs::perms::owner_write;
  fs::permissions(full, perms, ec);
  return setError(ec ? ERR_ACCESS_DENIED : ERR_OK);
}

hw::PcLinkFileInfo PcLinkDirectory::entryInfo(const fs::directory_entry& entry) const {
  hw::PcLinkFileInfo info;
  std::string base;
  std::string ext;
  splitName(toUtf8(entry.path().filename()), base, ext);
  info.name = base;
  if (!ext.empty()) info.name += "." + ext;
  std::error_code ec;
  info.attribute = entry.is_directory(ec) ? 0x10 : 0x20;
  info.size = entry.is_directory(ec) ? 0 : static_cast<std::uint32_t>(entry.file_size(ec));
  dosDateTime(entry.path(), info.time, info.date);
  return info;
}

bool PcLinkDirectory::advanceFind(Find& find, hw::PcLinkFileInfo& info) {
  while (find.it != find.end) {
    const auto entry = *find.it;
    ++find.it;
    std::error_code ec;
    const bool isDir = entry.is_directory(ec);
    if (isDir && (find.attrMask & 0x10) == 0) continue;
    std::string base;
    std::string ext;
    splitName(toUtf8(entry.path().filename()), base, ext);
    if (!fcbMatch(find.basePattern, find.extPattern, base, ext)) continue;
    info = entryInfo(entry);
    return true;
  }
  return false;
}

int PcLinkDirectory::findFirst(const std::string& pattern, std::uint8_t attrMask, hw::PcLinkFileInfo& info) {
  std::string normalized = pattern;
  std::replace(normalized.begin(), normalized.end(), '\\', '/');
  const std::size_t slash = normalized.rfind('/');
  const std::string dirPart = slash == std::string::npos ? std::string() : normalized.substr(0, slash);
  const std::string filePart = slash == std::string::npos ? normalized : normalized.substr(slash + 1);
  Find find;
  find.dir = resolve(dirPart);
  find.attrMask = attrMask;
  patternToFcb(filePart, find.basePattern, find.extPattern);
  std::error_code ec;
  if (!fs::is_directory(find.dir, ec)) return setError(ERR_PATH_NOT_FOUND), -1;
  find.it = fs::directory_iterator(find.dir, ec);
  find.end = fs::directory_iterator();
  if (ec) return setError(ERR_PATH_NOT_FOUND), -1;
  if (!advanceFind(find, info)) return setError(ERR_NO_MORE), -1;
  const int handle = nextFind_++;
  finds_[handle] = std::move(find);
  setError(ERR_OK);
  return handle;
}

bool PcLinkDirectory::findNext(int find, hw::PcLinkFileInfo& info) {
  const auto it = finds_.find(find);
  if (it == finds_.end()) return setError(ERR_NO_MORE), false;
  if (!advanceFind(it->second, info)) return setError(ERR_NO_MORE), false;
  setError(ERR_OK);
  return true;
}

void PcLinkDirectory::findClose(int find) {
  finds_.erase(find);
}

void PcLinkDirectory::driveSize(std::uint16_t& sectorsPerCluster, std::uint16_t& bytesPerSector, std::uint16_t& freeClusters, std::uint16_t& totalClusters) {
  sectorsPerCluster = 8;
  bytesPerSector = 512;
  std::error_code ec;
  const auto space = fs::space(root_, ec);
  const std::uint64_t clusterBytes = static_cast<std::uint64_t>(sectorsPerCluster) * bytesPerSector;
  if (ec || clusterBytes == 0) {
    freeClusters = 0;
    totalClusters = 0;
    return;
  }
  totalClusters = static_cast<std::uint16_t>(std::min<std::uint64_t>(space.capacity / clusterBytes, 0xFFFF));
  freeClusters = static_cast<std::uint16_t>(std::min<std::uint64_t>(space.available / clusterBytes, 0xFFFF));
}

}  /* namespace ember::infra::media */