/*
 * ------------------------------------------------------------------------
 * 名称：registration.cpp
 * 说明：测试账号网页注册的实现，见 registration.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-15
 * ------------------------------------------------------------------------
 */

#include "web/registration.hpp"

#include <algorithm>
#include <cctype>

namespace ember::exchange {

namespace {

/** 同一个地址的提交次数统计窗口。 */
constexpr auto ATTEMPT_WINDOW = std::chrono::hours(1);

/** 页面样式：居中的白色卡片，窄屏上自动收窄。 */
constexpr const char* PAGE_STYLE =
    "body{margin:0;background:#f3f5f8;color:#1f2933;font:16px/1.6 -apple-system,'Segoe UI','Microsoft YaHei',sans-serif}"
    "main{max-width:420px;margin:48px auto;padding:28px 32px;background:#fff;border-radius:10px;box-shadow:0 2px 12px rgba(0,0,0,.08)}"
    "h1{margin:0;font-size:24px}.sub{margin:4px 0 20px;color:#6b7785}"
    "label{display:block;margin-bottom:16px;font-weight:600}"
    "input{display:block;box-sizing:border-box;width:100%;margin-top:6px;padding:8px 10px;border:1px solid #c3ccd6;border-radius:6px;font:inherit}"
    "small{display:block;margin-top:4px;color:#6b7785;font-weight:400;font-size:13px}"
    "button{width:100%;padding:10px;border:0;border-radius:6px;background:#2f6fed;color:#fff;font:inherit;font-weight:600;cursor:pointer}"
    ".msg{margin:0 0 16px;padding:10px 12px;border-radius:6px}.ok{background:#e6f6ec;color:#17613a}.bad{background:#fdecec;color:#a12622}"
    ".note{margin:20px 0 0;color:#6b7785;font-size:13px}";

/** HTML 转义：& < > " '。 */
std::string escapeHtml(const std::string& text) {
  std::string out;
  for (const char c : text) {
    switch (c) {
      case '&': out += "&amp;"; break;
      case '<': out += "&lt;"; break;
      case '>': out += "&gt;"; break;
      case '"': out += "&quot;"; break;
      case '\'': out += "&#39;"; break;
      default: out += c;
    }
  }
  return out;
}

/** 去掉两端的空格与制表符。 */
std::string trim(const std::string& text) {
  const std::size_t first = text.find_first_not_of(" \t");
  if (first == std::string::npos) return {};
  return text.substr(first, text.find_last_not_of(" \t") - first + 1);
}

/** 取字段值；没有这个字段时为空。 */
std::string fieldOf(const FormFields& fields, const char* name) {
  const auto found = fields.find(name);
  return found == fields.end() ? std::string() : found->second;
}

/** 把页面包成响应。 */
SiteResponse responseOf(int status, const std::string& message, bool success) {
  const std::string page = registrationPage(message, success);
  return SiteResponse{status, "text/html; charset=utf-8", std::vector<std::uint8_t>(page.begin(), page.end())};
}

}  // namespace

std::string registrationPage(const std::string& message, bool success) {
  std::string page =
      "<!DOCTYPE html>\n<html lang=\"zh-CN\"><head><meta charset=\"utf-8\">"
      "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
      "<title>学习机仿真电话局 - 注册测试账号</title><style>";
  page += PAGE_STYLE;
  page +=
      "</style></head><body><main>\n"
      "<h1>学习机仿真电话局</h1>\n<p class=\"sub\">官方测试站点 · 注册测试账号</p>\n";
  if (!message.empty()) page += std::string("<p class=\"msg ") + (success ? "ok" : "bad") + "\">" + escapeHtml(message) + "</p>\n";
  page +=
      "<form method=\"post\" action=\"/register\">\n"
      "<label>用户名<input name=\"name\" maxlength=\"15\" pattern=\"[A-Za-z0-9_.\\-]{1,15}\" required autocomplete=\"off\">"
      "<small>1 到 15 个字符：字母、数字、_ . -</small></label>\n"
      "<label>口令<input name=\"password\" maxlength=\"32\" required autocomplete=\"off\">"
      "<small>1 到 32 个可见的英文字符与符号</small></label>\n"
      "<label>信用点<input name=\"credits\" type=\"number\" min=\"0\" max=\"" +
      std::to_string(REGISTER_CREDITS_LIMIT) + "\" value=\"" + std::to_string(REGISTER_CREDITS_LIMIT) +
      "\"><small>0 到 " + std::to_string(REGISTER_CREDITS_LIMIT) +
      "，用来试用信箱、论坛、文件库的收费功能</small></label>\n"
      "<button type=\"submit\">注册</button>\n</form>\n"
      "<p class=\"note\">这是测试账号：口令在网络上明文传输，在服务器上明文保存，不要使用你常用的口令。"
      "注册后，在学习机的上网软件里用这个用户名和口令登录。</p>\n"
      "</main></body></html>\n";
  return page;
}

Registration::Registration(UserStore& users, std::function<void(const std::string&)> logger) : users_(users), logger_(std::move(logger)) {}

SiteResponse Registration::submit(const FormFields& fields, const std::string& peer) {
  {
    // 先记下这次提交，再判断是否太频繁：不合格的提交也算次数
    std::lock_guard lock(mutex_);
    const auto now = std::chrono::steady_clock::now();
    std::deque<std::chrono::steady_clock::time_point>& times = attempts_[peer];
    while (!times.empty() && now - times.front() > ATTEMPT_WINDOW) times.pop_front();
    if (times.size() >= REGISTER_PER_ADDRESS_PER_HOUR) return responseOf(429, "这个地址提交得太频繁了，请一小时后再试。", false);
    times.push_back(now);
  }

  const std::string name = trim(fieldOf(fields, "name"));
  const std::string password = fieldOf(fields, "password");
  const std::string creditsText = trim(fieldOf(fields, "credits"));
  std::int64_t credits = REGISTER_CREDITS_LIMIT;
  if (!creditsText.empty()) {
    // 最多 4 位纯数字，避免转换溢出
    const bool digits = creditsText.size() <= 4 && std::all_of(creditsText.begin(), creditsText.end(), [](char c) { return c >= '0' && c <= '9'; });
    if (!digits) return responseOf(400, "信用点要写 0 到 " + std::to_string(REGISTER_CREDITS_LIMIT) + " 之间的整数。", false);
    credits = std::stoll(creditsText);
    if (credits > REGISTER_CREDITS_LIMIT) return responseOf(400, "信用点最多 " + std::to_string(REGISTER_CREDITS_LIMIT) + "。", false);
  }
  if (users_.count() >= REGISTER_USER_LIMIT) return responseOf(403, "注册的人数已满，暂时不能再注册。", false);

  std::string problem;
  if (!users_.add(name, password, credits, problem)) return responseOf(400, problem, false);
  if (logger_) logger_("网页注册用户 " + name + "，信用点 " + std::to_string(credits) + "，来自 " + peer);
  return responseOf(200, "注册成功：用户名 " + name + "，信用点 " + std::to_string(credits) + "。现在可以在学习机的上网软件里登录了。", true);
}

}  // namespace ember::exchange
