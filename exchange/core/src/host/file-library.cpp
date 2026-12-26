/*
 * ------------------------------------------------------------------------
 * 名称：file-library.cpp
 * 说明：文件库的实现，见 file-library.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * ------------------------------------------------------------------------
 */

#include "host/file-library.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>

#include "host/text-codec.hpp"

namespace ember::exchange {

namespace fs = std::filesystem;

namespace {

constexpr std::uintmax_t MAX_FILE_BYTES = 470000;
constexpr const char* INDEX_FILE = "index.txt";
constexpr const char* LIBRARY_FILE = "library.txt";

std::string lower(std::string text) {
  for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return text;
}

bool plainName(const std::string& name) {
  if (name.empty() || name == "." || name == "..") return false;
  return name.find_first_of("/\\:") == std::string::npos;
}

std::string readText(const fs::path& file) {
  std::ifstream stream(file, std::ios::binary);
  std::string text((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
  if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF && static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF) text.erase(0, 3);
  return text;
}

/** 去掉会破坏页格式的字符（~ 与控制字符）。 */
std::string clean(const std::string& gbk) {
  std::string result;
  for (const char c : gbk) {
    if (c != '~' && (static_cast<unsigned char>(c) >= 0x20)) result.push_back(c);
  }
  return result;
}

struct Entry {
  std::string name;
  std::uintmax_t size{0};
  std::string description;
};

/** index.txt：每行“文件名 Tab 说明”。 */
std::map<std::string, std::string> readIndex(const fs::path& directory) {
  std::map<std::string, std::string> index;
  std::istringstream lines(readText(directory / INDEX_FILE));
  std::string line;
  while (std::getline(lines, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    const std::size_t tab = line.find('\t');
    if (tab == std::string::npos) continue;
    index[lower(line.substr(0, tab))] = line.substr(tab + 1);
  }
  return index;
}

std::vector<Entry> entriesOf(const fs::path& directory) {
  std::vector<Entry> entries;
  const auto index = readIndex(directory);
  std::error_code code;
  for (const auto& item : fs::directory_iterator(directory, code)) {
    if (!item.is_regular_file(code)) continue;
    const std::string name = utf8FromPath(item.path().filename());
    if (name == INDEX_FILE || name == LIBRARY_FILE || name.find(' ') != std::string::npos || utf8ToGbk(name).size() > 18) continue;
    const std::uintmax_t size = item.file_size(code);
    if (code || size > MAX_FILE_BYTES) continue;
    const auto described = index.find(lower(name));
    entries.push_back({name, size, described == index.end() ? std::string() : described->second});
  }
  std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) { return a.name < b.name; });
  return entries;
}

std::string rightAligned(std::uintmax_t value, std::size_t width) {
  std::string text = std::to_string(value);
  if (text.size() < width) text.insert(0, width - text.size(), ' ');
  return text;
}

}  // namespace

std::vector<std::string> FileLibrary::libraries() const {
  std::vector<std::string> names;
  std::error_code code;
  if (!fs::is_directory(root_, code)) return names;
  for (const auto& item : fs::directory_iterator(root_, code)) {
    if (!item.is_directory(code)) continue;
    const std::string name = utf8FromPath(item.path().filename());
    if (name.find(' ') != std::string::npos || utf8ToGbk(name).size() > 8) continue;
    names.push_back(name);
  }
  std::sort(names.begin(), names.end());
  return names;
}

std::optional<std::string> FileLibrary::findLibrary(const std::string& name) const {
  if (!plainName(name)) return std::nullopt;
  for (const std::string& library : libraries()) {
    if (lower(library) == lower(name)) return library;
  }
  return std::nullopt;
}

std::string FileLibrary::filePage(const std::string& library) const {
  std::string page = "\r\nFile list of " + utf8ToGbk(library) + "\r\n" + std::string(60, '=') + "\r\n";
  for (const Entry& entry : entriesOf(root_ / pathFromUtf8(library))) {
    page += gbkFit(clean(utf8ToGbk(entry.name)), 18) + rightAligned(entry.size, 8) + " " + gbkFit(clean(utf8ToGbk(entry.description)), 11) + "\r\n";
  }
  page += "\r\n";
  return page;
}

std::string FileLibrary::libraryPage() const {
  std::string page = "\r\nLibrary list\r\n" + std::string(60, '-') + "\r\n";
  for (const std::string& library : libraries()) {
    const fs::path directory = root_ / pathFromUtf8(library);
    std::string description = readText(directory / LIBRARY_FILE);
    const std::size_t end = description.find_first_of("\r\n");
    if (end != std::string::npos) description.erase(end);
    page += " " + gbkFit(clean(utf8ToGbk(library)), 8) + " " + rightAligned(entriesOf(directory).size(), 4) + " " + gbkFit(clean(utf8ToGbk(description)), 15) + "\r\n";
  }
  page += "\r\n";
  return page;
}

std::optional<std::vector<std::uint8_t>> FileLibrary::readFile(const std::string& library, const std::string& gbkName, std::string& realName) const {
  const std::string name = gbkToUtf8(gbkName);
  if (!plainName(name) || !plainName(library)) return std::nullopt;
  const fs::path directory = root_ / pathFromUtf8(library);
  for (const Entry& entry : entriesOf(directory)) {
    if (lower(entry.name) != lower(name)) continue;
    std::ifstream stream(directory / pathFromUtf8(entry.name), std::ios::binary);
    if (!stream) return std::nullopt;
    realName = utf8ToGbk(entry.name);
    return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
  }
  return std::nullopt;
}

void FileLibrary::createSamples(const fs::path& dataDirectory) {
  const fs::path root = dataDirectory / "files";
  std::error_code code;
  if (fs::exists(root, code)) return;
  const auto write = [](const fs::path& file, const std::string& text) {
    std::ofstream stream(file, std::ios::binary | std::ios::trunc);
    stream.write(text.data(), static_cast<std::streamsize>(text.size()));
  };
  // 内容文件用 GB2312 保存：下载回学习机后打开就是正常汉字；
  // index.txt 与 library.txt 是清单，用 UTF-8（显示时再转 GB2312）。
  const auto writeGbk = [&](const fs::path& file, const std::string& utf8) { write(file, utf8ToGbk(utf8)); };
  fs::create_directories(root / "Yuxing", code);
  write(root / "Yuxing" / "library.txt", "裕兴软件\n");
  writeGbk(root / "Yuxing" / "readme.txt", "裕兴软件库使用说明\r\n\r\n把文件放进数据目录的 files\r\n文件夹里，每个子文件夹是一个库。\r\nindex.txt 每行写：文件名 加 Tab 加 说明。\r\n");
  writeGbk(root / "Yuxing" / "demo.txt", "演示文本\r\n\r\n这是电话局文件库的演示文件。\r\n用文件下载把它存回学习机，\r\n打开就是正常汉字。\r\n");
  write(root / "Yuxing" / "index.txt", "readme.txt\t使用说明\ndemo.txt\t演示文本\n");
  fs::create_directories(root / "Tools", code);
  write(root / "Tools" / "library.txt", "工具\n");
  write(root / "Tools" / "hello.txt", "Hello from the Yuxing file library.\r\n");
  writeGbk(root / "Tools" / "welcome.txt", "欢迎\r\n\r\n欢迎使用学习机仿真电话局。\r\n这是一个中文演示文件。\r\n");
  write(root / "Tools" / "index.txt", "hello.txt\tHello\nwelcome.txt\t欢迎\n");
}

}  // namespace ember::exchange
