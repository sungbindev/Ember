/*
 * ------------------------------------------------------------------------
 * 名称：site-directory.cpp
 * 说明：站点目录的实现，见 site-directory.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * ------------------------------------------------------------------------
 */

#include "web/site-directory.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <map>

#include "host/text-codec.hpp"
#include "web/registration.hpp"

namespace ember::exchange {

namespace fs = std::filesystem;

namespace {

constexpr std::uintmax_t MAX_FILE_BYTES = 8U * 1024U * 1024U;

std::string lower(std::string text) {
  for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return text;
}

bool plainHost(const std::string& host) {
  if (host.empty() || host.size() > 100 || host[0] == '.' || host.find("..") != std::string::npos) return false;
  return std::all_of(host.begin(), host.end(), [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '.' || c == '_'; });
}

int hexValue(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

/** 百分号解码；格式不对返回 false。 */
bool decode(const std::string& text, std::string& result) {
  result.clear();
  for (std::size_t index = 0; index < text.size(); ++index) {
    if (text[index] != '%') {
      result.push_back(text[index]);
      continue;
    }
    if (index + 2 >= text.size()) return false;
    const int high = hexValue(text[index + 1]);
    const int low = hexValue(text[index + 2]);
    if (high < 0 || low < 0) return false;
    result.push_back(static_cast<char>(high * 16 + low));
    index += 2;
  }
  return true;
}

std::string mimeOf(const fs::path& file) {
  static const std::map<std::string, std::string> types = {
      {".html", "text/html; charset=utf-8"}, {".htm", "text/html; charset=utf-8"}, {".txt", "text/plain; charset=utf-8"}, {".css", "text/css; charset=utf-8"}, {".js", "text/javascript; charset=utf-8"},
      {".json", "application/json; charset=utf-8"}, {".png", "image/png"}, {".jpg", "image/jpeg"}, {".jpeg", "image/jpeg"}, {".gif", "image/gif"}, {".ico", "image/x-icon"}, {".svg", "image/svg+xml"},
      {".zip", "application/zip"}, {".pdf", "application/pdf"}};
  const auto found = types.find(lower(utf8FromPath(file.extension())));
  return found == types.end() ? "application/octet-stream" : found->second;
}

SiteResponse fail(int status) {
  SiteResponse response;
  response.status = status;
  response.contentType = "text/plain; charset=utf-8";
  return response;
}

void write(const fs::path& file, const std::string& text) {
  std::ofstream stream(file, std::ios::binary | std::ios::trunc);
  stream.write(text.data(), static_cast<std::streamsize>(text.size()));
}

}  // namespace

bool SiteDirectory::hasHost(const std::string& host) const {
  const std::string name = lower(host);
  std::error_code code;
  return plainHost(name) && fs::is_directory(root_ / name, code);
}

SiteResponse SiteDirectory::get(const std::string& host, const std::string& target) const {
  std::string path = target.substr(0, target.find_first_of("?#"));
  std::string decoded;
  if (!decode(path, decoded)) return fail(400);
  if (decoded.empty() || decoded[0] != '/') return fail(400);
  if (decoded.find_first_of(std::string("\\:\0", 3)) != std::string::npos) return fail(403);

  const fs::path base = hasHost(host) ? root_ / lower(host) : root_;
  fs::path candidate = base;
  std::size_t position = 1;
  while (position <= decoded.size()) {
    const std::size_t slash = decoded.find('/', position);
    const std::string segment = decoded.substr(position, slash == std::string::npos ? std::string::npos : slash - position);
    if (segment == "..") return fail(403);
    if (!segment.empty() && segment != ".") candidate /= pathFromUtf8(segment);
    if (slash == std::string::npos) break;
    position = slash + 1;
  }

  std::error_code code;
  if (!fs::is_directory(base, code)) return fail(404);
  if (fs::is_directory(candidate, code)) candidate /= "index.html";
  const fs::path canonicalBase = fs::weakly_canonical(base, code);
  const fs::path canonicalFile = fs::weakly_canonical(candidate, code);
  if (code) return fail(404);
  const fs::path relative = canonicalFile.lexically_relative(canonicalBase);
  if (relative.empty() || *relative.begin() == "..") return fail(403);
  if (!fs::is_regular_file(canonicalFile, code)) return fail(404);
  const std::uintmax_t size = fs::file_size(canonicalFile, code);
  if (code || size > MAX_FILE_BYTES) return fail(404);

  std::ifstream stream(canonicalFile, std::ios::binary);
  if (!stream) return fail(404);
  SiteResponse response;
  response.status = 200;
  response.contentType = mimeOf(canonicalFile);
  response.body.assign(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
  return response;
}

void SiteDirectory::createSamples(const fs::path& dataDirectory) {
  const fs::path root = dataDirectory / "site";
  std::error_code code;
  if (fs::exists(root, code)) return;
  fs::create_directories(root / "www.bta.net.cn", code);
  write(root / "index.html", registrationPage());
  // 演示网页只用文字、<br> 换行与 <a> 链接：学习机的文本浏览器只排版文字，
  // 不用 h1/p/ul/table/style 等标签，每行不超过 30 显示列（汉字 2 列）。
  write(root / "www.bta.net.cn" / "index.html",
        "<html><head><meta charset=\"utf-8\"><title>北京电信</title></head><body>\n"
        "北京电信演示站点<br>\n"
        "<br>\n"
        "欢迎使用学习机上网软件。<br>\n"
        "这是电话局里的示例网页，<br>\n"
        "只有文字，适合学习机显示。<br>\n"
        "<br>\n"
        "<a href=\"news.html\">新闻</a><br>\n"
        "<a href=\"about.html\">关于</a><br>\n"
        "<a href=\"study.html\">学习园地</a><br>\n"
        "</body></html>\n");
  write(root / "www.bta.net.cn" / "news.html",
        "<html><head><meta charset=\"utf-8\"><title>新闻</title></head><body>\n"
        "新闻<br>\n"
        "<br>\n"
        "今天没有新闻。<br>\n"
        "电话局演示站点开通。<br>\n"
        "学习机可以拨号上网，<br>\n"
        "浏览文字网页、收发邮件。<br>\n"
        "<br>\n"
        "<a href=\"index.html\">回首页</a><br>\n"
        "</body></html>\n");
  write(root / "www.bta.net.cn" / "study.html",
        "<html><head><meta charset=\"utf-8\"><title>学习园地</title></head><body>\n"
        "学习园地<br>\n"
        "<br>\n"
        "第一课：认识键盘。<br>\n"
        "第二课：开机与关机。<br>\n"
        "第三课：汉字输入。<br>\n"
        "<br>\n"
        "<a href=\"index.html\">回首页</a><br>\n"
        "</body></html>\n");
  write(root / "www.bta.net.cn" / "about.html",
        "<html><head><meta charset=\"utf-8\"><title>关于</title></head><body>\n"
        "关于<br>\n"
        "<br>\n"
        "学习机仿真电话局的示例站点，仅供演示。<br>\n"
        "<br>\n"
        "<a href=\"index.html\">回首页</a><br>\n"
        "</body></html>\n");
}

}  // namespace ember::exchange
