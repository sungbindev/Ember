/*
 * ------------------------------------------------------------------------
 * 名称：web-test.cpp
 * 说明：站点与网页浏览的测试：网址解析、网页转文字、站点目录的路径防护、HTTP 站点、网址取回，以及用上网软件的按键顺序走完因特网的登录、浏览、翻页、选链接、后退、转到地址与回主页。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <chrono>
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <string>
#include <thread>

#include "config/config.hpp"
#include "host/text-codec.hpp"
#include "platform/network/tcp-socket.hpp"
#include "support/host-fixture.hpp"
#include "web/html-text.hpp"
#include "web/http-fetch.hpp"
#include "web/site-directory.hpp"
#include "web/site-server.hpp"
#include "web/url.hpp"
#include "web/web-desk.hpp"

namespace {

namespace fs = std::filesystem;
using namespace ember::exchange;
using ember::exchange::test::freshDirectory;
using ember::exchange::test::YuxingHostTest;

bool contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

bool networkTestsEnabled() {
#ifdef _WIN32
  char* value = nullptr;
  std::size_t size = 0;
  const bool set = _dupenv_s(&value, &size, "EMBER_EXCHANGE_NETWORK_TESTS") == 0 && value != nullptr;
  std::free(value);
  return set;
#else
  return std::getenv("EMBER_EXCHANGE_NETWORK_TESTS") != nullptr;
#endif
}

void writeFile(const fs::path& file, const std::string& text) {
  std::error_code code;
  fs::create_directories(file.parent_path(), code);
  std::ofstream stream(file, std::ios::binary | std::ios::trunc);
  stream.write(text.data(), static_cast<std::streamsize>(text.size()));
}

std::string plainText(const TextDocument& doc) {
  std::string text;
  for (const TextLine& line : doc.lines) {
    for (const TextSpan& span : line.spans) text += span.text;
    text += "\n";
  }
  return text;
}

// ---------------------------------------------------------------- 网址

TEST(WebConfig, TheSitePortAndTheBrowseSwitchAreParsedValidatedAndSaved) {
  const Config defaults;
  EXPECT_EQ(defaults.sitePort, 8080);
  EXPECT_FALSE(defaults.browsePrivateAddresses) << "默认不让学习机取内网地址";
  std::string error;
  const auto parsed = parseConfig(R"({"site":{"port":0,"browsePrivateAddresses":true}})", error);
  ASSERT_TRUE(parsed.has_value()) << error;
  EXPECT_EQ(parsed->sitePort, 0) << "0 表示不开站点";
  EXPECT_TRUE(parsed->browsePrivateAddresses);
  const auto again = parseConfig(configToJson(*parsed), error);
  ASSERT_TRUE(again.has_value()) << error;
  EXPECT_EQ(*again, *parsed);
  EXPECT_FALSE(parseConfig(R"({"site":{"port":70000}})", error).has_value());
  EXPECT_FALSE(parseConfig(R"({"listen":{"port":7000},"site":{"port":7000}})", error).has_value()) << "站点端口不能和线路端口相同";
}

TEST(Url, ParsesHttpAndHttpsAndRejectsOtherSchemesAndUserInfo) {
  const auto plain = parseUrl("HTTP://Example.COM/a/b?x=1#frag");
  ASSERT_TRUE(plain.has_value());
  EXPECT_FALSE(plain->secure);
  EXPECT_EQ(plain->host, "example.com");
  EXPECT_EQ(plain->port, 80);
  EXPECT_EQ(plain->target, "/a/b?x=1");
  EXPECT_EQ(plain->text(), "http://example.com/a/b?x=1");
  const auto secure = parseUrl("https://example.com:8443");
  ASSERT_TRUE(secure.has_value());
  EXPECT_TRUE(secure->secure);
  EXPECT_EQ(secure->port, 8443);
  EXPECT_EQ(secure->target, "/");
  EXPECT_FALSE(parseUrl("ftp://example.com/").has_value());
  EXPECT_FALSE(parseUrl("javascript:alert(1)").has_value());
  EXPECT_FALSE(parseUrl("http://user:pass@example.com/").has_value());
  EXPECT_FALSE(parseUrl("http://example.com:0/").has_value());
  EXPECT_FALSE(parseUrl("http://exa mple.com/").has_value());
}

TEST(Url, TypedAddressesWithoutAProtocolAreHttp) {
  const auto typed = parseTypedUrl("  www.bta.net.cn ");
  ASSERT_TRUE(typed.has_value());
  EXPECT_EQ(typed->text(), "http://www.bta.net.cn/");
  EXPECT_FALSE(parseTypedUrl("").has_value());
}

TEST(Url, RelativeReferencesAreResolvedAgainstTheBase) {
  const Url base = *parseUrl("http://example.com/dir/page.html?q=1");
  EXPECT_EQ(resolveUrl(base, "other.html")->text(), "http://example.com/dir/other.html");
  EXPECT_EQ(resolveUrl(base, "/root.html")->text(), "http://example.com/root.html");
  EXPECT_EQ(resolveUrl(base, "../up.html")->text(), "http://example.com/up.html");
  EXPECT_EQ(resolveUrl(base, "sub/")->text(), "http://example.com/dir/sub/");
  EXPECT_EQ(resolveUrl(base, "?z=2")->text(), "http://example.com/dir/page.html?z=2");
  EXPECT_EQ(resolveUrl(base, "//cdn.example.com/x")->text(), "http://cdn.example.com/x");
  EXPECT_EQ(resolveUrl(base, "https://other.org/")->text(), "https://other.org/");
  EXPECT_EQ(resolveUrl(base, "#top")->text(), "http://example.com/dir/page.html?q=1");
  EXPECT_FALSE(resolveUrl(base, "mailto:a@b.c").has_value());
  EXPECT_EQ(resolveUrl(base, "../../../x")->text(), "http://example.com/x") << "多余的 .. 停在根上";
}

// ---------------------------------------------------------------- 网页转文字

TEST(HtmlText, LinksAreNumberedAndScriptsAndCommentsAreDropped) {
  const Url base = *parseUrl("http://example.com/");
  const TextDocument doc = renderHtml(
      "<html><head><title>My &amp; page</title><script>var x='<b>';</script></head><body><!-- hidden -->"
      "<h1>Head</h1><p>Hello <a href=\"/one\">first link</a> and <a href=\"two.html\">second</a>.</p>"
      "<ul><li>item a</li><li>item b</li></ul><img alt=\"pic\" src=\"x.png\"></body></html>",
      base, 90);
  EXPECT_EQ(doc.title, "My & page");
  ASSERT_EQ(doc.links.size(), 2U);
  EXPECT_EQ(doc.links[0].href, "http://example.com/one");
  EXPECT_EQ(doc.links[1].href, "http://example.com/two.html");
  const std::string text = plainText(doc);
  EXPECT_EQ(text.rfind("My & page\nHead\nHello [1]first link and [2]second.\n* item a\n* item b\n", 0), 0U) << text;
  EXPECT_TRUE(contains(text, "[pic]"));
  EXPECT_FALSE(contains(text, "hidden"));
  EXPECT_FALSE(contains(text, "var x"));
  bool secondLinkSpan = false;
  for (const TextLine& line : doc.lines) {
    for (const TextSpan& span : line.spans) secondLinkSpan = secondLinkSpan || (span.link == 1 && span.text == "[2]second");
  }
  EXPECT_TRUE(secondLinkSpan) << "链接文字（含编号）是同一段，反显时连在一起";
}

TEST(HtmlText, TagBoundariesAndRepeatedBrNeverMakeBlankLines) {
  const Url base = *parseUrl("http://example.com/");
  const TextDocument doc = renderHtml(
      "<html><head><title>北京电信</title></head><body>\n<h1>欢迎</h1>\n<p>这是电话局里的示例网页。</p>\n<ul>\n<li><a href=\"news.html\">新闻</a></li>\n"
      "<li><a href=\"about.html\">关于</a></li>\n</ul>\n</body></html>",
      base, 90);
  EXPECT_EQ(plainText(doc), "北京电信\n欢迎\n这是电话局里的示例网页。\n* [1]新闻\n* [2]关于\n") << "title 排作第一行";
  const TextDocument spaced = renderHtml("<p>第一行</p><br><br><br><p>第二行</p><br>", base, 90);
  EXPECT_EQ(plainText(spaced), "第一行\n第二行\n") << "连续 <br> 与块级边界不产生空行";
  for (const TextLine& line : doc.lines) EXPECT_FALSE(line.spans.empty()) << "没有空行";
}

TEST(HtmlText, PlainTextKeepsItsOwnBlankLines) {
  const TextDocument doc = renderPlain("第一行\n\n第二行\n\n\n第三行", 90);
  EXPECT_EQ(plainText(doc), "第一行\n\n第二行\n\n\n第三行\n") << "纯文本的空行是原文，原样保留";
}

TEST(HtmlText, LongTextWrapsByDisplayColumnsAndAHanziIsTwoColumns) {
  const Url base = *parseUrl("http://example.com/");
  std::string words;
  for (int index = 0; index < 40; ++index) words += "word" + std::to_string(index) + " ";
  const TextDocument doc = renderHtml("<p>" + words + "</p><p>汉字汉字汉字汉字汉字汉字汉字汉字汉字汉字汉字汉字汉字汉字汉字汉字汉字汉字汉字汉字汉字汉字汉字汉字汉字汉字汉字汉字汉字汉字汉字汉字汉字汉字汉字汉字汉字汉字汉字汉字汉字汉字汉字汉字汉字</p>", base, 30);
  ASSERT_GT(doc.lines.size(), 4U);
  for (const TextLine& line : doc.lines) {
    std::string text;
    for (const TextSpan& span : line.spans) text += span.text;
    EXPECT_LE(columnsOf(text), 30U) << text;
  }
  EXPECT_EQ(columnsOf("汉字ab"), 6U);
}

TEST(HtmlText, TooLongWordsAreSplitByColumns) {
  const TextDocument doc = renderHtml("<p>" + std::string(100, 'a') + "</p>", *parseUrl("http://example.com/"), 30);
  ASSERT_EQ(doc.lines.size(), 4U);
  EXPECT_EQ(columnsOf(doc.lines[0].spans[0].text), 30U);
  EXPECT_EQ(columnsOf(doc.lines[3].spans[0].text), 10U);
}

TEST(HtmlText, GbkAndLatin1PagesAreConvertedByTheirCharsetDeclaration) {
  const std::string gbk = utf8ToGbk("<html><meta charset=\"gb2312\"><body>中文</body></html>");
  EXPECT_TRUE(contains(pageToUtf8(gbk, "text/html"), "中文")) << "meta 声明";
  EXPECT_TRUE(contains(pageToUtf8(utf8ToGbk("中文"), "text/html; charset=GBK"), "中文")) << "头声明";
  EXPECT_TRUE(contains(pageToUtf8(utf8ToGbk("中文"), "text/html"), "中文")) << "没有声明又不是合法 UTF-8 时当 GBK";
  EXPECT_EQ(pageToUtf8("中文", "text/html"), "中文") << "合法的 UTF-8 原样用";
  EXPECT_EQ(pageToUtf8("caf\xE9", "text/html; charset=iso-8859-1"), "café");
}

TEST(HtmlText, PlainTextKeepsItsLines) {
  const TextDocument doc = renderPlain("line one\n  line two\r\n\nline four\n", 90);
  EXPECT_EQ(plainText(doc), "line one\n  line two\n\nline four\n") << "缩进的空格保留";
}

// ---------------------------------------------------------------- 站点目录与 HTTP 站点

class SiteTest : public ::testing::Test {
 protected:
  void SetUp() override {
    directory_ = freshDirectory("site");
    writeFile(directory_ / "site" / "index.html", "<html>root</html>");
    writeFile(directory_ / "site" / "a.txt", "text file");
    writeFile(directory_ / "site" / "sub" / "index.html", "sub index");
    writeFile(directory_ / "site" / "www.test.cn" / "index.html", "host index");
    writeFile(directory_ / "site" / "www.test.cn" / "page.html", "host page");
    writeFile(directory_ / "secret.txt", "outside the site");
    site_ = std::make_unique<SiteDirectory>(directory_ / "site");
  }
  void TearDown() override {
    site_.reset();
    std::error_code code;
    fs::remove_all(directory_, code);
  }
  static std::string bodyOf(const SiteResponse& response) { return std::string(response.body.begin(), response.body.end()); }

  fs::path directory_;
  std::unique_ptr<SiteDirectory> site_;
};

TEST_F(SiteTest, ServesFilesIndexesAndHostSubdirectories) {
  EXPECT_EQ(bodyOf(site_->get("", "/")), "<html>root</html>");
  EXPECT_EQ(site_->get("", "/").contentType, "text/html; charset=utf-8");
  EXPECT_EQ(bodyOf(site_->get("", "/a.txt")), "text file");
  EXPECT_EQ(site_->get("", "/a.txt").contentType, "text/plain; charset=utf-8");
  EXPECT_EQ(bodyOf(site_->get("", "/sub/")), "sub index");
  EXPECT_EQ(bodyOf(site_->get("", "/sub")), "sub index");
  EXPECT_EQ(bodyOf(site_->get("", "/a.txt?x=1#y")), "text file") << "查询与片段不参与取文件";
  EXPECT_TRUE(site_->hasHost("WWW.test.cn"));
  EXPECT_FALSE(site_->hasHost("nothing.cn"));
  EXPECT_EQ(bodyOf(site_->get("www.test.cn", "/")), "host index");
  EXPECT_EQ(bodyOf(site_->get("www.test.cn", "/page.html")), "host page");
  EXPECT_EQ(site_->get("127.0.0.1", "/page.html").status, 404) << "没有这个主机的子目录时取站点根";
  EXPECT_EQ(site_->get("", "/missing.html").status, 404);
}

TEST_F(SiteTest, RefusesPathsThatLeaveTheSiteDirectory) {
  for (const char* target : {"/../secret.txt", "/%2e%2e/secret.txt", "/%2E%2E/secret.txt", "/sub/../../secret.txt", "/..%5csecret.txt", "/a.txt%00.html", "/C:/Windows/win.ini", "/sub/..\\..\\secret.txt"}) {
    const SiteResponse response = site_->get("", target);
    EXPECT_TRUE(response.status == 403 || response.status == 400 || response.status == 404) << target << " -> " << response.status;
    EXPECT_NE(std::string(response.body.begin(), response.body.end()), "outside the site") << target;
  }
  EXPECT_EQ(site_->get("", "/%zz").status, 400);
  EXPECT_EQ(site_->get("", "no-slash").status, 400);
  EXPECT_FALSE(site_->hasHost("../site")) << "主机名里不能带路径";
}

TEST_F(SiteTest, TheHttpServerAnswersGetAndHeadAndRefusesOtherMethods) {
  SiteServer server(*site_, "127.0.0.1", 0);
  std::string error;
  ASSERT_TRUE(server.start(error)) << error;
  const auto request = [&](const std::string& text) {
    auto socket = ember::platform::TcpSocket::connectLoopback(server.port(), error);
    EXPECT_TRUE(socket.has_value()) << error;
    std::string response;
    if (!socket) return response;
    EXPECT_TRUE(socket->writeAll(reinterpret_cast<const std::uint8_t*>(text.data()), text.size()));
    std::uint8_t buffer[4096];
    for (int round = 0; round < 50; ++round) {
      const auto result = socket->read(buffer, sizeof buffer, 100);
      if (result.kind == ember::platform::TcpSocket::ReadResult::Kind::Data) response.append(reinterpret_cast<const char*>(buffer), result.size);
      else if (result.kind != ember::platform::TcpSocket::ReadResult::Kind::Timeout) break;
    }
    return response;
  };
  const std::string get = request("GET /a.txt HTTP/1.1\r\nHost: localhost\r\n\r\n");
  EXPECT_EQ(get.rfind("HTTP/1.1 200 OK\r\n", 0), 0U);
  EXPECT_TRUE(contains(get, "Content-Length: 9\r\n"));
  EXPECT_TRUE(get.size() >= 9 && get.substr(get.size() - 9) == "text file");
  const std::string head = request("HEAD /a.txt HTTP/1.1\r\nHost: localhost\r\n\r\n");
  EXPECT_TRUE(contains(head, "Content-Length: 9\r\n"));
  EXPECT_FALSE(contains(head, "text file")) << "HEAD 没有正文";
  EXPECT_TRUE(contains(request("POST /a.txt HTTP/1.1\r\nHost: x\r\n\r\n"), "405 Method Not Allowed"));
  EXPECT_TRUE(contains(request("GET /../secret.txt HTTP/1.1\r\nHost: x\r\n\r\n"), " 403 ")) << "路径逃逸被拒绝";
  EXPECT_FALSE(contains(request("GET /../secret.txt HTTP/1.1\r\nHost: x\r\n\r\n"), "outside the site"));
  EXPECT_TRUE(contains(request("GET /page.html HTTP/1.1\r\nHost: www.test.cn:8080\r\n\r\n"), "host page")) << "Host 头选子站";
  EXPECT_TRUE(contains(request("garbage\r\n\r\n"), "400 Bad Request"));
  server.stop();
}

// ---------------------------------------------------------------- 网址取回

TEST_F(SiteTest, FetchTakesAPageFromTheSiteAndRefusesPrivateAddressesByDefault) {
  SiteServer server(*site_, "127.0.0.1", 0);
  std::string error;
  ASSERT_TRUE(server.start(error)) << error;
  const Url url = *parseUrl("http://127.0.0.1:" + std::to_string(server.port()) + "/a.txt");

  const FetchResult refused = fetchUrl(url, FetchOptions{});
  EXPECT_FALSE(refused.ok);
  EXPECT_TRUE(contains(refused.error, "不允许")) << refused.error;
  EXPECT_TRUE(refused.body.empty());

  FetchOptions allowed;
  allowed.allowPrivateAddresses = true;
  const FetchResult fetched = fetchUrl(url, allowed);
  ASSERT_TRUE(fetched.ok) << fetched.error;
  EXPECT_EQ(fetched.status, 200);
  EXPECT_EQ(fetched.body, "text file");
  EXPECT_TRUE(contains(fetched.contentType, "text/plain"));

  allowed.maxBytes = 4;
  const FetchResult small = fetchUrl(url, allowed);
  EXPECT_EQ(small.body, "text");
  EXPECT_TRUE(small.truncated);

  const FetchResult missing = fetchUrl(*parseUrl("http://127.0.0.1:" + std::to_string(server.port()) + "/nothing"), allowed);
  EXPECT_FALSE(missing.ok);
  EXPECT_EQ(missing.status, 404);
  server.stop();
}

TEST(HttpFetch, PrivateAndReservedAddressesAreRecognised) {
  for (const char* host : {"127.0.0.1", "localhost", "10.1.2.3", "192.168.0.1", "172.16.5.5", "169.254.1.1", "[::1]", "0.0.0.0", "100.64.0.1"}) {
    EXPECT_TRUE(resolvesToPrivateAddress(host)) << host;
  }
  EXPECT_FALSE(resolvesToPrivateAddress("8.8.8.8"));
  EXPECT_TRUE(resolvesToPrivateAddress("no-such-host.invalid")) << "解析不了也拒绝";
}

TEST(HttpFetch, ARealHttpsPageCanBeFetchedWhenTheNetworkTestsAreEnabled) {
  if (!networkTestsEnabled()) GTEST_SKIP() << "设置环境变量 EMBER_EXCHANGE_NETWORK_TESTS=1 才访问外网";
  const FetchResult result = fetchUrl(*parseUrl("https://example.com/"), FetchOptions{});
  ASSERT_TRUE(result.ok) << result.error;
  EXPECT_TRUE(contains(result.body, "Example Domain"));
}

// ---------------------------------------------------------------- 因特网会话

TEST(WebDesk, AnExternalPageIsFetchedInTheBackgroundAndSentFromTick) {
  FetchResult page;
  page.ok = true;
  page.status = 200;
  page.contentType = "text/html; charset=utf-8";
  page.body = "<html><title>RemoteTitle</title><body>Remote <a href=\"/next\">go</a></body></html>";
  Url requested;
  WebDesk desk(nullptr, FetchOptions{}, {}, [&](const Url& url, const FetchOptions&) {
    requested = url;
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    page.url = url;
    return page;
  });
  EXPECT_TRUE(desk.onLine("N").has_value());
  EXPECT_TRUE(desk.onLine("T host").has_value());
  EXPECT_TRUE(desk.onLine("user").has_value());
  EXPECT_TRUE(desk.onLine("pass").has_value());
  const auto started = desk.onLine("lynx http://remote.test/start");
  ASSERT_TRUE(started.has_value());
  EXPECT_TRUE(started->text.empty()) << "取网页期间不送任何字节";
  EXPECT_FALSE(started->framed);
  EXPECT_TRUE(desk.rawMode());
  EXPECT_FALSE(desk.tick().has_value()) << "还没取回";
  EXPECT_TRUE(desk.onRawByte('2')->text.empty()) << "取网页期间的按键被吃掉";
  std::optional<WebReply> reply;
  for (int round = 0; round < 500 && !(reply = desk.tick()); ++round) std::this_thread::sleep_for(std::chrono::milliseconds(5));
  ASSERT_TRUE(reply.has_value());
  EXPECT_EQ(requested.text(), "http://remote.test/start");
  EXPECT_EQ(reply->text.rfind("\x1b[H\x1b[2J", 0), 0U);
  EXPECT_TRUE(contains(reply->text, "Remote"));
  EXPECT_TRUE(contains(reply->text, "RemoteTitle")) << "title 排作页面第一行";
  EXPECT_TRUE(contains(reply->text, "\x1b[7m[1]go\x1b[0m"));
  EXPECT_EQ(reply->text.substr(reply->text.size() - 4), "~~01");
}

TEST(WebDesk, AFailedFetchShowsAnAlertPageAndTheUserCanTypeAnotherAddress) {
  WebDesk desk(nullptr, FetchOptions{}, {}, [](const Url& url, const FetchOptions&) {
    FetchResult result;
    result.url = url;
    result.error = "无法连接";
    return result;
  });
  (void)desk.onLine("n");
  (void)desk.onLine("t h");
  (void)desk.onLine("u");
  (void)desk.onLine("p");
  (void)desk.onLine("lynx http://down.test/");
  std::optional<WebReply> reply;
  for (int round = 0; round < 500 && !(reply = desk.tick()); ++round) std::this_thread::sleep_for(std::chrono::milliseconds(5));
  ASSERT_TRUE(reply.has_value());
  EXPECT_TRUE(contains(reply->text, "Alert!"));
  EXPECT_EQ(reply->text.substr(reply->text.size() - 4), "~~01");
  const auto abort = desk.onRawByte(0x03);
  ASSERT_TRUE(abort.has_value());
  EXPECT_TRUE(contains(abort->text, "URL to open"));
  EXPECT_EQ(abort->text.substr(abort->text.size() - 4), "~~00");
  EXPECT_FALSE(desk.rawMode()) << "输入地址时按行处理";
  const auto bye = desk.onLine("EXIT");
  ASSERT_TRUE(bye.has_value());
  EXPECT_TRUE(bye->framed);
  EXPECT_FALSE(desk.active());
}

class WebSessionTest : public YuxingHostTest {
 protected:
  /** 到 lynx 之前的几步（第 4.8 节）：N、T 主机、用户、口令。 */
  void openGateway() {
    loginAs8001();
    EXPECT_TRUE(endsWith(line("N"), "\r\n~\b")) << "N 的回复以 ~ 加退格结束";
    const std::string login = line("T yuxing.ihw.com.cn");
    EXPECT_EQ(login, "T yuxing.ihw.com.cn\r\nlogin:") << "读到冒号：回复不能带 ~ 加退格";
    EXPECT_EQ(line("lhb"), "lhb\r\nPassword:");
    const std::string password = line("1234abcd");
    EXPECT_FALSE(contains(password, "1234abcd")) << "口令不回显";
    EXPECT_FALSE(contains(password, "*"));
    EXPECT_TRUE(endsWith(password, "yuxing:"));
    EXPECT_EQ(std::count(password.begin(), password.end(), ':'), 1) << "软件读到第一个冒号就停，之前不能有别的冒号";
  }

  static std::size_t escapes(const std::string& text) { return static_cast<std::size_t>(std::count(text.begin(), text.end(), '\x1b')); }
  /** 去掉软件发出的 lynx 命令的回显，取页。 */
  static std::string pageAfter(const std::string& output, const std::string& echo) { return output.substr(echo.size()); }
};

TEST_F(WebSessionTest, TheHomePageOfASiteSubdirectoryIsShownAndKeysMoveThroughLinks) {
  openGateway();
  const std::string out = line("lynx www.bta.net.cn");
  const std::string page = pageAfter(out, "lynx www.bta.net.cn");
  EXPECT_EQ(page.rfind("\x1b[H\x1b[2J", 0), 0U) << "页必须以 ESC[H 开头";
  EXPECT_EQ(page.rfind("\x1b[H\x1b[2J\x1b[0m", 0), 0U) << "清屏后复位文字属性，标题正文不沿用反显";
  EXPECT_EQ(page.substr(page.size() - 4), "~~01") << "一屏放得下：方向键与回车";
  EXPECT_EQ(page.find("~~"), page.size() - 4) << "只有页尾有 ~~";
  EXPECT_LE(page.size(), 4095U);
  EXPECT_TRUE(contains(page, utf8ToGbk("北京电信")));
  EXPECT_TRUE(contains(page, "\x1b[7m[1]" + utf8ToGbk("新闻") + "\x1b[0m")) << "第一个链接反显";
  EXPECT_FALSE(contains(page, "\x1b[7m[2]"));

  const std::string down = type("2");
  EXPECT_GE(escapes(down), 2U) << "软件读到第二个 ESC 才往下走";
  EXPECT_EQ(down.find("~~"), std::string::npos) << "局部重画不带页尾";
  EXPECT_TRUE(contains(down, "\x1b[7m[2]" + utf8ToGbk("关于") + "\x1b[0m"));
  EXPECT_TRUE(contains(down, "\x1b[0m[1]" + utf8ToGbk("新闻"))) << "旧链接取消反显";
  const std::string upAtTop = type("8");
  EXPECT_TRUE(contains(upAtTop, "\x1b[7m[1]"));
  const std::string stay = type("8");
  EXPECT_GE(escapes(stay), 2U) << "已经在第一个链接，仍回一次重画";

  (void)type("2");
  const std::string follow = type("6");
  EXPECT_TRUE(contains(follow, utf8ToGbk("学习机仿真电话局的示例站点"))) << "进入第二个链接：关于";
  EXPECT_EQ(follow.substr(follow.size() - 4), "~~01");
  const std::string back = type("4");
  EXPECT_TRUE(contains(back, utf8ToGbk("北京电信"))) << "左键后退";
  EXPECT_EQ(back.rfind("\x1b[H\x1b[2J", 0), 0U);
  EXPECT_EQ(type("4").rfind("\x1b[H\x1b[2J", 0), 0U) << "没有可退的页时重送当前页";
}

TEST_F(WebSessionTest, ThePageOfALineCommandIsSentOnlyAfterTheDelayAndOtherRepliesAreNot) {
  factory_->setWebReplyBlocks(YUXING_WEB_REPLY_BLOCKS);
  session_ = factory_->open("68571133");
  connectSession();
  openGateway();
  const std::string echo = line("lynx www.bta.net.cn");
  EXPECT_EQ(echo, "lynx www.bta.net.cn") << "只有回显，页还没送";
  for (unsigned block = 1; block < YUXING_WEB_REPLY_BLOCKS; ++block) {
    out_.text.clear();
    session_->tick(out_);
    EXPECT_TRUE(out_.text.empty()) << block;
  }
  out_.text.clear();
  session_->tick(out_);
  EXPECT_EQ(out_.text.rfind("\x1b[H\x1b[2J", 0), 0U) << "到时间才送，页头完整";
  EXPECT_EQ(out_.text.substr(out_.text.size() - 4), "~~01");

  // 按键触发的整页（M 的确认页、y 之后的主页）同样延时送：软件发完按键先画状态行再收页，立即送会丢页头
  const auto flushAfterDelay = [&] {
    std::string sent;
    for (unsigned block = 0; block < YUXING_WEB_REPLY_BLOCKS; ++block) {
      out_.text.clear();
      session_->tick(out_);
      sent += out_.text;
    }
    return sent;
  };
  EXPECT_TRUE(type("m").empty()) << "确认页还没送";
  const std::string confirm = flushAfterDelay();
  EXPECT_TRUE(contains(confirm, "(y/n)"));
  EXPECT_EQ(confirm.rfind("\x1b[H\x1b[2J", 0), 0U);
  EXPECT_TRUE(type("y").empty()) << "主页还没送";
  const std::string home = flushAfterDelay();
  EXPECT_TRUE(contains(home, utf8ToGbk("北京电信")));
  EXPECT_EQ(home.rfind("\x1b[H\x1b[2J", 0), 0U);
  // 上下键的局部重画（不带页尾）立即送，不延时
  const std::string redraw = type("2");
  EXPECT_GE(escapes(redraw), 2U);
  EXPECT_EQ(redraw.find("~~"), std::string::npos);
}

TEST_F(WebSessionTest, GoToAddressHomeConfirmationAndExit) {
  openGateway();
  line("lynx www.bta.net.cn");
  const std::string prompt = type("g");
  EXPECT_EQ(prompt.rfind("\x1b[H\x1b[2J", 0), 0U);
  EXPECT_EQ(prompt.substr(prompt.size() - 4), "~~00") << "输入地址时软件不处理按键";
  const std::string page = line("www.bta.net.cn/news.html");
  EXPECT_EQ(page.rfind("www.bta.net.cn/news.html\x1b[H", 0), 0U) << "地址一行逐字符回显，再送页";
  EXPECT_TRUE(contains(page, utf8ToGbk("今天没有新闻")));

  const std::string confirm = type("m");
  EXPECT_TRUE(contains(confirm, "(y/n)"));
  EXPECT_EQ(confirm.substr(confirm.size() - 4), "~~00") << "不能是 ~~06，否则软件自己发 Y";
  EXPECT_TRUE(type("n").empty()) << "回答 n 之后软件不读页，主机不能送字节";
  EXPECT_TRUE(contains(type("m"), "(y/n)"));
  EXPECT_TRUE(contains(type("y"), utf8ToGbk("北京电信"))) << "回主页";

  const std::string abort = type(std::string(1, '\x03'));
  EXPECT_TRUE(contains(abort, "URL to open"));
  const std::string bye = line("EXIT");
  EXPECT_TRUE(endsWith(bye, "bye\r\n~\b"));
  EXPECT_TRUE(endsWith(line("x"), "bye~\b")) << "之后软件发 X 回主界面";
  EXPECT_NE(line("lynx x").find("Sorry"), std::string::npos) << "已经离开因特网";
}

TEST_F(WebSessionTest, LongPagesScrollWithSpaceAndBAndAskForTheSpaceKey) {
  std::string html = "<html><title>Long</title><body>";
  for (int index = 0; index < 60; ++index) html += "<p>paragraph " + std::to_string(index) + " <a href=\"/p" + std::to_string(index) + "\">link" + std::to_string(index) + "</a></p>";
  writeFile(directory_ / "site" / "www.long.cn" / "index.html", html + "</body></html>");
  openGateway();
  const std::string first = pageAfter(line("lynx www.long.cn"), "lynx www.long.cn");
  EXPECT_EQ(first.substr(first.size() - 4), "~~02") << "还有下一屏：软件处理空格";
  EXPECT_TRUE(contains(first, "paragraph 0"));
  EXPECT_TRUE(contains(first, "paragraph 59")) << "每段一行，61 行放进 63 行的一页（7 屏 PgUp/PgDn 翻）";
  const std::string next = type(" ");
  EXPECT_EQ(next.substr(next.size() - 4), "~~02");
  EXPECT_FALSE(contains(next, "paragraph 0 ")) << "空格翻页跳过前 9 行";
  EXPECT_FALSE(contains(next, "Long")) << "title 行已翻出页首";
  EXPECT_TRUE(contains(next, "paragraph 8"));
  const std::string before = type("b");
  EXPECT_TRUE(contains(before, "paragraph 0"));
  std::string last;
  for (int step = 0; step < 10; ++step) last = type(" ");
  EXPECT_TRUE(contains(last, "paragraph 5")) << "翻到末尾后停住，仍送当前屏";
  EXPECT_TRUE(contains(type("b"), "paragraph"));
}

TEST_F(WebSessionTest, AddressesOutsideTheSiteAreFetchedOnlyAfterThePrivateCheck) {
  openGateway();
  line("lynx http://127.0.0.1:9/");
  for (int round = 0; round < 3000 && !contains(out_.text, "~~"); ++round) {
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
    session_->tick(out_);
  }
  EXPECT_TRUE(contains(out_.text, "Alert!")) << out_.text;
  EXPECT_TRUE(contains(out_.text, utf8ToGbk("不允许访问本机或内网地址")));
}

}  // namespace
