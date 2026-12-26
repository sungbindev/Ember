/*
 * ------------------------------------------------------------------------
 * 名称：yuxing-host-test.cpp
 * 说明：电话局的用户表、文字编码与裕兴登录主机的测试：协议的每个判定字符串都按 machines/yuxing/README.md 第 3、4 节核对。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "host/text-codec.hpp"
#include "users/user-store.hpp"
#include "host/yuxing-host.hpp"
#include "support/host-fixture.hpp"

namespace {

namespace fs = std::filesystem;
using namespace ember::exchange;

using ember::exchange::test::freshDirectory;

// ---------------------------------------------------------------- 文字编码

TEST(TextCodec, ChineseTextBecomesGbkBytesAndBack) {
  EXPECT_EQ(utf8ToGbk("公告"), "\xB9\xAB\xB8\xE6");
  EXPECT_EQ(gbkToUtf8("\xB9\xAB\xB8\xE6"), "公告");
}

TEST(TextCodec, ColumnsCountAHanziAsTwoAndFitNeverSplitsOne) {
  const std::string text = utf8ToGbk("ab公告");
  EXPECT_EQ(gbkColumns(text), 6U);
  EXPECT_EQ(gbkFit(text, 8), text + "  ");
  EXPECT_EQ(gbkFit(text, 5), utf8ToGbk("ab公") + " ") << "第 5 列放不下半个汉字，补一个空格";
  EXPECT_EQ(gbkFit("", 3), "   ");
}

// ---------------------------------------------------------------- 用户表

TEST(UserStore, AddAuthenticateAndPersist) {
  const fs::path directory = freshDirectory("users");
  std::string error;
  {
    UserStore store(directory / "users.json");
    ASSERT_TRUE(store.load(error)) << error;
    EXPECT_EQ(store.count(), 0U);
    ASSERT_TRUE(store.add("alice", "secret", 500, error)) << error;
    EXPECT_FALSE(store.add("alice", "other", 0, error)) << "重名";
    EXPECT_FALSE(store.add("bad name", "secret", 0, error)) << "用户名里有空格";
    EXPECT_FALSE(store.add("bob", "", 0, error)) << "口令不能空";
    EXPECT_TRUE(store.authenticate("alice", "secret"));
    EXPECT_FALSE(store.authenticate("alice", "Secret"));
    EXPECT_FALSE(store.authenticate("nobody", "secret"));
  }
  UserStore reloaded(directory / "users.json");
  ASSERT_TRUE(reloaded.load(error)) << error;
  EXPECT_TRUE(reloaded.authenticate("alice", "secret"));
  ASSERT_TRUE(reloaded.find("alice").has_value());
  EXPECT_EQ(reloaded.find("alice")->credits, 500);
  std::string text;
  {
    std::ifstream stream(directory / "users.json");
    text.assign(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
  }
  EXPECT_NE(text.find("secret"), std::string::npos) << "口令在文件里是明文";
  EXPECT_EQ(text.find("salt"), std::string::npos);
  fs::remove_all(directory);
}

TEST(UserStore, TransferAndPasswordChangeFollowTheRules) {
  const fs::path directory = freshDirectory("transfer");
  std::string error;
  UserStore store(directory / "users.json");
  ASSERT_TRUE(store.add("alice", "secret", 100, error));
  ASSERT_TRUE(store.add("bob", "pass", 0, error));
  EXPECT_FALSE(store.transfer("alice", "bob", 101, error)) << "超过余额";
  EXPECT_FALSE(store.transfer("alice", "bob", 0, error));
  EXPECT_FALSE(store.transfer("alice", "alice", 10, error)) << "不能转给自己";
  EXPECT_FALSE(store.transfer("alice", "carol", 10, error));
  ASSERT_TRUE(store.transfer("alice", "bob", 40, error)) << error;
  EXPECT_EQ(store.find("alice")->credits, 60);
  EXPECT_EQ(store.find("bob")->credits, 40);
  ASSERT_TRUE(store.setPassword("bob", "newpw", error)) << error;
  EXPECT_FALSE(store.authenticate("bob", "pass"));
  EXPECT_TRUE(store.authenticate("bob", "newpw"));
  fs::remove_all(directory);
}

TEST(UserStore, AdminCanSetCreditsAndRemoveAUser) {
  const fs::path directory = freshDirectory("admin");
  std::string error;
  UserStore store(directory / "users.json");
  ASSERT_TRUE(store.add("alice", "secret", 5, error));
  ASSERT_TRUE(store.add("bob", "pass", 0, error));
  ASSERT_TRUE(store.setCredits("alice", 900, error)) << error;
  EXPECT_FALSE(store.setCredits("alice", -1, error));
  EXPECT_FALSE(store.setCredits("carol", 1, error));
  ASSERT_TRUE(store.remove("alice", error)) << error;
  EXPECT_FALSE(store.remove("alice", error)) << "已经删了";
  UserStore reloaded(directory / "users.json");
  ASSERT_TRUE(reloaded.load(error)) << error;
  EXPECT_FALSE(reloaded.find("alice").has_value());
  EXPECT_TRUE(reloaded.find("bob").has_value());
  fs::remove_all(directory);
}

TEST(UserStore, ARunningStoreSeesUsersAddedByAnotherProcessAndDoesNotOverwriteThem) {
  const fs::path directory = freshDirectory("sharedusers");
  std::string error;
  UserStore running(directory / "users.json");
  ASSERT_TRUE(running.load(error)) << error;
  ASSERT_TRUE(running.add("alice", "secret", 10, error)) << error;
  {
    UserStore commandLine(directory / "users.json");
    ASSERT_TRUE(commandLine.load(error)) << error;
    ASSERT_TRUE(commandLine.add("bob", "pass", 20, error)) << error;
  }
  EXPECT_TRUE(running.authenticate("bob", "pass")) << "文件被别的程序改过就重读";
  ASSERT_TRUE(running.setCredits("alice", 99, error)) << error;
  UserStore reloaded(directory / "users.json");
  ASSERT_TRUE(reloaded.load(error)) << error;
  EXPECT_TRUE(reloaded.find("bob").has_value()) << "运行中的改动没有把别的程序加的用户覆盖掉";
  EXPECT_EQ(reloaded.find("alice")->credits, 99);
  fs::remove_all(directory);
}

TEST(UserStore, ABadFileIsRefusedWithAReason) {
  const fs::path directory = freshDirectory("badusers");
  {
    std::ofstream stream(directory / "users.json");
    stream << "{\"version\":2,\"users\":[{\"name\":\"x y\",\"password\":\"abc\"}]}";
  }
  UserStore store(directory / "users.json");
  std::string error;
  EXPECT_FALSE(store.load(error));
  EXPECT_FALSE(error.empty());
  fs::remove_all(directory);
}

TEST(UserStore, AFileWithHashedPasswordsFromAnOlderVersionIsRefused) {
  const fs::path directory = freshDirectory("oldusers");
  {
    std::ofstream stream(directory / "users.json");
    stream << "{\"version\":1,\"users\":[{\"name\":\"8001\",\"salt\":\"00\",\"iterations\":1,\"hash\":\"00\"}]}";
  }
  UserStore store(directory / "users.json");
  std::string error;
  EXPECT_FALSE(store.load(error));
  EXPECT_FALSE(error.empty());
  fs::remove_all(directory);
}

// ---------------------------------------------------------------- 登录主机

using ember::exchange::test::Capture;
using ember::exchange::test::YuxingHostTest;

TEST_F(YuxingHostTest, TheBannerFollowsAfterTwoSecondsAndIsSkippedWhenTheCallerSpeaksFirst) {
  EXPECT_EQ(out_.text, "\r\nWelcome to YXNET\r\nlogin:~\b");
  session_ = factory_->open("68571133");
  out_.text.clear();
  session_->connected(out_);
  for (unsigned block = 0; block < YUXING_BANNER_BLOCKS - 1; ++block) session_->tick(out_);
  EXPECT_TRUE(out_.text.empty()) << "还没到 2 秒";
  session_->tick(out_);
  EXPECT_EQ(out_.text, "\r\nWelcome to YXNET\r\nlogin:~\b");
  out_.text.clear();
  for (unsigned block = 0; block < YUXING_BANNER_REPEAT_BLOCKS; ++block) session_->tick(out_);
  EXPECT_EQ(out_.text, "\r\nWelcome to YXNET\r\nlogin:~\b") << "对方一直没说话就补送";

  session_ = factory_->open("68571133");
  out_.text.clear();
  session_->connected(out_);
  EXPECT_EQ(line("8001"), "8001\r\nPassword:~\b") << "对方先发来字节就直接回复";
  for (unsigned block = 0; block < YUXING_BANNER_BLOCKS; ++block) session_->tick(out_);
  EXPECT_TRUE(out_.text.find("Welcome") == std::string::npos) << "不再补送开机文字";
}

TEST_F(YuxingHostTest, TheBannerAndLoginFollowTheSoftwareProtocol) {
  EXPECT_EQ(out_.text, "\r\nWelcome to YXNET\r\nlogin:~\b");
  EXPECT_EQ(line("8001"), "8001\r\nPassword:~\b") << "每个字符回显，回复以 ~ 加退格结束";
  const std::string reply = lineAsync("8010");
  EXPECT_EQ(reply.substr(0, 4), "****") << "口令回显 *";
  EXPECT_TRUE(endsWith(reply, "Press RETURN to continue (default):~\b"));
  EXPECT_EQ(line("/p off"), "/p off\r\nPaging off\r\n~\b");
}

TEST_F(YuxingHostTest, TheOnlineUsersPageListsLoggedInSessionsAndDropsThemOnDisconnect) {
  loginAs8001();
  EXPECT_EQ(factory_->onlineUsers(), (std::vector<std::string>{"8001"}));
  const std::string page = line("/#");
  const std::string echo = "/#";
  ASSERT_EQ(page.substr(0, echo.size()), echo);
  const std::string body = page.substr(echo.size(), page.size() - echo.size() - 2);
  EXPECT_EQ(body, "\r\nOnline users\r\n0001    8001              \r\n\r\n") << "标题行后每行 4 位通道号、4 空格、18 字节用户名（软件从偏移 8 取名字），空行结束";

  // 第二个会话登录后也在名单里；断开后移除
  auto second = factory_->open("68571133");
  Capture secondOut;
  second->connected(secondOut);
  const std::uint8_t user[] = {'8', '0', '0', '2', '\r'};
  second->received(user, secondOut);
  const std::uint8_t pass[] = {'p', 'a', 's', 's', '2', '\r'};
  second->received(pass, secondOut);
  for (int block = 0; block < 3000 && factory_->onlineUsers().size() < 2; ++block) second->tick(secondOut);
  EXPECT_EQ(factory_->onlineUsers(), (std::vector<std::string>{"8001", "8002"}));
  second->disconnected();
  EXPECT_EQ(factory_->onlineUsers(), (std::vector<std::string>{"8001"}));
  session_->disconnected();
  EXPECT_TRUE(factory_->onlineUsers().empty());
}

namespace {

/** 连通第二个会话并登录为 8002（等异步的口令验证完成），期间它送出的字节进 secondOut。 */
std::unique_ptr<HostSession> loginSecond(YuxingHostFactory& factory, Capture& secondOut) {
  auto second = factory.open("68571133");
  second->connected(secondOut);
  const std::uint8_t user[] = {'8', '0', '0', '2', '\r'};
  second->received(user, secondOut);
  const std::uint8_t pass[] = {'p', 'a', 's', 's', '2', '\r'};
  second->received(pass, secondOut);
  for (int block = 0; block < 3000 && factory.onlineUsers().size() < 2; ++block) second->tick(secondOut);
  return second;
}

/** 给另一个会话逐字节发一行加回车，返回这期间主机送出的字节。 */
std::string lineTo(HostSession& session, Capture& out, const std::string& text) {
  out.text.clear();
  for (const char c : text + "\r") {
    const auto byte = static_cast<std::uint8_t>(c);
    session.received({&byte, 1}, out);
  }
  return out.text;
}

/** 收一个来电页：触发对 `\b 重发多次，页体在最后；去掉开头多余的触发对后返回整页。 */
std::string callPage(HostSession& session, Capture& out) {
  out.text.clear();
  for (int block = 0; block < 60; ++block) {
    session.tick(out);
    if (out.text.size() >= 2 && out.text.compare(out.text.size() - 2, 2, "~\b") == 0) break;
  }
  std::string text = out.text;
  while (text.compare(0, 4, "`\b`\b") == 0) text.erase(0, 2);
  return text;
}

}  // namespace

TEST_F(YuxingHostTest, TheCallPageIsPushedToTheCalleeAndTheAnswerComesBack) {
  loginAs8001();
  line("/p on");
  Capture secondOut;
  auto second = loginSecond(*factory_, secondOut);
  ASSERT_EQ(factory_->onlineUsers().size(), 2U);
  lineTo(*second, secondOut, "/p on");
  // A 呼叫 B：只回显不回复（软件发完呼叫不读回复，多送回复会错位下一条命令的回复）
  EXPECT_EQ(line("/P 8002 Hello there"), "/P 8002 Hello there");
  EXPECT_EQ(callPage(*second, secondOut), "`\b8001 `\bHello there\r\n\r~\b") << "来电页：`\\b 触发先送，隔 8 块再送发信人名到空格、`\\b 分隔、消息到 \\r\\n\\r、~\\b 结束";
  // B 回复 A，同样的格式推回 A 的线
  EXPECT_EQ(lineTo(*second, secondOut, "/P 8001 Hi back"), "/P 8001 Hi back");
  EXPECT_EQ(callPage(*session_, out_), "`\b8002 `\bHi back\r\n\r~\b");
  // 中文消息按 GBK 字节原样转发
  const std::string gbk = utf8ToGbk("你好");
  EXPECT_EQ(line("/P 8002 " + gbk), "/P 8002 " + gbk);
  EXPECT_EQ(callPage(*second, secondOut), "`\b8001 `\b" + gbk + "\r\n\r~\b");
}

TEST_F(YuxingHostTest, ACallIsDroppedSilentlyWhenTheCalleeIsOfflineOrPagingOff) {
  loginAs8001();
  // 8002 不在线：只回显，不回复
  EXPECT_EQ(line("/P 8002 Hello"), "/P 8002 Hello");
  Capture secondOut;
  auto second = loginSecond(*factory_, secondOut);
  lineTo(*second, secondOut, "/p off");
  EXPECT_EQ(line("/P 8002 Hello"), "/P 8002 Hello");
  secondOut.text.clear();
  second->tick(secondOut);
  EXPECT_TRUE(secondOut.text.empty()) << "关着来电就不推";
  lineTo(*second, secondOut, "/p on");
  line("/P 8002 Again");
  EXPECT_EQ(callPage(*second, secondOut), "`\b8001 `\bAgain\r\n\r~\b") << "重新打开来电就收得到";
}

TEST_F(YuxingHostTest, AnUnknownUserOrAWrongPasswordIsRefused) {
  EXPECT_TRUE(endsWith(line("nobody"), "No such user!~\b"));
  EXPECT_FALSE(out_.hungUp);
  line("8001");
  EXPECT_TRUE(endsWith(lineAsync("wrong"), "Login incorrect~\b"));
  EXPECT_TRUE(out_.hungUp);
}

TEST_F(YuxingHostTest, LoginSuccessAndFailureAreReportedToTheLogger) {
  std::vector<std::string> logged;
  factory_->setLogger([&logged](const std::string& text) { logged.push_back(text); });
  session_ = factory_->open("68571133");
  connectSession();
  line("ghost");
  line("8001");
  lineAsync("bad");
  session_ = factory_->open("68571133");
  connectSession();
  line("8002");
  lineAsync("pass2");
  std::vector<std::string> events;
  for (const std::string& entry : logged) {
    if (entry.rfind("收到一行", 0) != 0 && entry.rfind("收到 ", 0) != 0 && entry.rfind("送出回复", 0) != 0) events.push_back(entry);
  }
  const std::vector<std::string> expected = {"连通，约 2 秒后送开机文字", "已送开机文字", "登录失败：没有用户「ghost」", "收到用户名「8001」", "登录失败：用户 8001 的口令不对",
                                             "连通，约 2 秒后送开机文字", "已送开机文字", "收到用户名「8002」", "用户 8002 登录"};
  EXPECT_EQ(events, expected);
  EXPECT_NE(std::find(logged.begin(), logged.end(), "收到一行（等用户名，5 字节）：ghost  [67 68 6F 73 74 ]"), logged.end()) << "每行都记文字与十六进制";
  EXPECT_NE(std::find(logged.begin(), logged.end(), "收到一行（等口令）：口令 3 个字符"), logged.end()) << "口令只记长度";
}

TEST_F(YuxingHostTest, TheAccountPageShowsTheUserAndCredits) {
  loginAs8001();
  line("/p off");
  EXPECT_EQ(line("A"), "A\r\nUser:  8001\r\nCredit:  1000\r\n~\b");
  EXPECT_EQ(line("X"), "X\r\nbye~\b");
}

TEST_F(YuxingHostTest, ACreditTransferAsksForAmountRecipientAndConfirmation) {
  loginAs8001();
  EXPECT_EQ(line("T"), "T\r\nTransfer credits\r\n~\b");
  EXPECT_TRUE(endsWith(line("5000"), "Invalid amount~\b")) << "超过余额";
  EXPECT_TRUE(endsWith(line("250"), "Recipient:~\b"));
  EXPECT_TRUE(endsWith(line("9999"), "No such user~\b"));
  EXPECT_TRUE(endsWith(line("8002"), "\r\nTO 8002   :~\b")) << "TO 加名字补到 7 个字符，冒号在第 11 个字节";
  EXPECT_TRUE(endsWith(line("Y"), "\r\nCOMPLETED:250 credits\r\n~\b"));
  EXPECT_EQ(users_->find("8001")->credits, 750);
  EXPECT_EQ(users_->find("8002")->credits, 250);
}

TEST_F(YuxingHostTest, ACancelledTransferMovesNothing) {
  loginAs8001();
  line("T");
  line("100");
  line("8002");
  EXPECT_TRUE(endsWith(line("N"), "CANCELLED\r\n~\b"));
  EXPECT_EQ(users_->find("8001")->credits, 1000);
  line("T");
  EXPECT_TRUE(endsWith(line("X"), "bye~\b")) << "金额处输入 X 取消";
}

TEST_F(YuxingHostTest, ThePasswordFormTakesElevenBlankLinesThenTheNewPasswordThenS) {
  loginAs8001();
  line("A");
  line("Y");
  for (int index = 0; index < 11; ++index) EXPECT_FALSE(line("").empty()) << "每个空行至少回 1 个字节，软件等回显";
  EXPECT_EQ(line("newpw"), "*****\r\n") << "新口令回显 *";
  EXPECT_TRUE(endsWith(lineAsync("S"), "Password changed~\b"));
  EXPECT_TRUE(users_->authenticate("8001", "newpw"));
}

TEST_F(YuxingHostTest, APasswordOutsideThreeToNineCharactersIsNotSaved) {
  loginAs8001();
  line("A");
  line("Y");
  line("ab");
  EXPECT_TRUE(endsWith(lineAsync("S"), "Password not changed~\b"));
  EXPECT_TRUE(users_->authenticate("8001", "8010"));
}

TEST_F(YuxingHostTest, TheStockDirectoryListsFilesAndDownloadsWholeScreens) {
  loginAs8001();
  EXPECT_TRUE(endsWith(line("LS STOCK"), "\r\nStock files\r\n~\b"));
  const std::string list = line("LLCL");
  const std::string head = "LLCL\r\nStock files\r\n" + std::string(40, '=') + "\r\n";
  ASSERT_EQ(list.substr(0, head.size()), head);
  EXPECT_TRUE(endsWith(list, "\r\n\r\n~\b")) << "最后是空行";
  std::size_t position = head.size();
  int entries = 0;
  while (list.compare(position, 2, "\r\n") != 0) {
    const std::size_t end = list.find("\r\n", position);
    ASSERT_NE(end, std::string::npos);
    EXPECT_GE(end + 2 - position, 32U) << "每行至少 32 字节";
    EXPECT_EQ(list.substr(position + 18, 9), std::string(9, ' ')) << "文件名栏 18 个字符后是 9 个空格";
    ++entries;
    position = end + 2;
  }
  EXPECT_EQ(entries, 4);
  EXPECT_NE(list.find("600000 "), std::string::npos);

  const std::string page = line("LD 600000 A");
  ASSERT_TRUE(endsWith(page, "~\b"));
  const std::string echo = "LD 600000 A\r\n";
  ASSERT_EQ(page.substr(0, echo.size()), echo);
  const std::string body = page.substr(echo.size(), page.size() - echo.size() - 2);
  EXPECT_EQ(body.size(), 320U) << "股市每屏 10 行，每行 32 字节";
  EXPECT_EQ(body[0], '*') << "缓冲的第一个字节是 *";
  EXPECT_EQ(body.substr(30, 2), "\r\n");
  EXPECT_EQ(body.substr(14, 6), "600000") << "第一行偏移 14 起是股票代码";
  EXPECT_EQ(body.find('~'), std::string::npos);
}

TEST_F(YuxingHostTest, TheYuxingWorldDownloadsAGbkFileByItsGbkName) {
  loginAs8001();
  line("LS YUXING2");
  const std::string page = line(utf8ToGbk("LD 公告栏.TXT A"));
  ASSERT_TRUE(endsWith(page, "~\b"));
  const std::string echo = utf8ToGbk("LD 公告栏.TXT A") + "\r\n";
  ASSERT_EQ(page.substr(0, echo.size()), echo) << "每个字节原样回显";
  const std::string body = page.substr(echo.size(), page.size() - echo.size() - 2);
  EXPECT_EQ(body.size() % 384, 0U) << "裕兴世界每屏 12 行";
  EXPECT_EQ(body[0], '*');
  EXPECT_NE(body.find(utf8ToGbk("欢迎使用")), std::string::npos) << "内容转成了 GBK";
}

TEST_F(YuxingHostTest, AFileNameThatEscapesTheDirectoryOrDoesNotExistGetsSorry) {
  loginAs8001();
  line("LS STOCK");
  EXPECT_NE(line("LD ../users.json A").find("Sorry"), std::string::npos);
  EXPECT_NE(line("LD nothing A").find("Sorry"), std::string::npos);
  EXPECT_NE(line("LS ..").find("Sorry"), std::string::npos);
}

TEST_F(YuxingHostTest, ServicesThatAreNotInstalledAnswerSorry) {
  loginAs8001();
  EXPECT_NE(line("Q").find("Sorry"), std::string::npos);
  EXPECT_TRUE(endsWith(out_.text, "~\b")) << "回复仍以 ~ 加退格结束，软件不会卡住";
}

TEST_F(YuxingHostTest, IdleCarrierGarbageFfDoesNotCorruptCommandLines) {
  loginAs8001();
  // 空闲载波相位跳变让解调器偶发吐出 FF；混在命令前后都不能影响命令识别
  const std::uint8_t noise[] = {0xFF, 0xFF};
  session_->received(noise, out_);
  EXPECT_TRUE(endsWith(line("\xFFL"), "Welcome to the Tools file library service\r\n~\b")) << "FF 前缀不挡 L 命令";
  session_->received(noise, out_);
  EXPECT_TRUE(endsWith(line("X"), "bye~\b"));
}

TEST_F(YuxingHostTest, LineHeadHighByteGarbageIsDroppedButChineseBodyKeepsItsFirstByte) {
  loginAs8001();
  // FD 也是实测出现过的行首垃圾（`D hello.txt` 被拼成 `FD D hello.txt`）；命令行首字节必为 ASCII
  const std::uint8_t fd[] = {0xFD};
  session_->received(fd, out_);
  EXPECT_TRUE(endsWith(line("L"), "Welcome to the Tools file library service\r\n~\b"));
  EXPECT_TRUE(endsWith(line("X"), "bye~\b"));
  // 正文行可以是中文，首字节是高字节，不能当垃圾丢
  line("E");
  line("W");
  line("8001");
  line("subj");
  line(utf8ToGbk("中文正文"));
  line("/S");
  line("");
  const std::string page = line("RL");
  EXPECT_NE(page.find(utf8ToGbk("中文正文")), std::string::npos) << "正文首字节保留";
}

/** 读文件的全部字节。 */
std::vector<std::uint8_t> bytesOfFile(const fs::path& file) {
  std::ifstream stream(file, std::ios::binary);
  return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
}

TEST_F(YuxingHostTest, AStockFileDownloadsByZmodemAfterTheReplyAndEndsWithATextReply) {
  loginAs8001();
  line("LS STOCK");
  EXPECT_TRUE(endsWith(line("LD 000001 "), "\r\nSending 000001.TXT\r\n~\b"));
  ZmodemReceiver receiver;
  runTransfer(receiver);
  // 成功回复恰好 29 字节正文加 ~\b：接收端存盘后在页 7 吞掉前 29 字节，剩下的 ~\b 给读回复；两段间隔送
  EXPECT_TRUE(endsWith(transferReply_, "\r\nTransfer complete\r\n" + std::string(8, ' ') + "~\b"));
  EXPECT_FALSE(receiver.crcError);
  EXPECT_TRUE(receiver.sawOO);
  EXPECT_EQ(receiver.name, "000001.TXT");
  const std::vector<std::uint8_t> original = bytesOfFile(directory_ / "stock" / "000001.TXT");
  const std::string expected = utf8ToGbk(std::string(original.begin(), original.end()));
  EXPECT_EQ(receiver.file, std::vector<std::uint8_t>(expected.begin(), expected.end())) << "内容转成 GBK 后发送";
  EXPECT_NE(line("A").find("User:  8001"), std::string::npos) << "传输结束后回到菜单";
}

TEST_F(YuxingHostTest, AMissingFileMakesTheReceiverQuitCleanlyAndTheTextReplyStillComes) {
  loginAs8001();
  line("LS STOCK");
  EXPECT_TRUE(endsWith(line("LD nothing "), "Sorry, no such file.\r\n~\b"));
  ZmodemReceiver receiver;
  runTransfer(receiver);
  ASSERT_GE(out_.text.size(), 16U);
  EXPECT_EQ(out_.text.substr(0, 8), std::string(8, '\x18')) << "让接收器退出的 CAN";
  EXPECT_TRUE(endsWith(out_.text, "\r\nTransfer failed\r\n~\b"));
  EXPECT_NE(line("A").find("User:  8001"), std::string::npos);
}

TEST_F(YuxingHostTest, TheFileLibraryListsLibrariesAndFilesAndDownloadsByZmodem) {
  loginAs8001();
  const std::string entered = line("L");
  EXPECT_TRUE(endsWith(entered, "\r\nWelcome to the Tools file library service\r\n~\b")) << "“he ”之后的词是库名";
  const std::string libraries = line("S?");
  EXPECT_NE(libraries.find(std::string(60, '-')), std::string::npos);
  EXPECT_NE(libraries.find(" Tools"), std::string::npos);
  EXPECT_NE(libraries.find(" Yuxing"), std::string::npos);
  EXPECT_TRUE(endsWith(line("yuxing"), "\r\nSwitched to the Yuxing library, files below\r\n~\b"));
  const std::string files = line("LCL");
  EXPECT_NE(files.find("File list of Yuxing"), std::string::npos);
  const std::size_t equals = files.find(std::string(60, '='));
  ASSERT_NE(equals, std::string::npos);
  const std::size_t entry = files.find("\r\n", equals) + 2;
  const std::size_t entryEnd = files.find("\r\n", entry);
  ASSERT_NE(entryEnd, std::string::npos);
  EXPECT_GE(entryEnd + 2 - entry, 32U) << "每行（含 \\r\\n）至少 32 字节";
  EXPECT_EQ(files.substr(entry, 10), "demo.txt  ");
  const std::vector<std::uint8_t> first = bytesOfFile(directory_ / "files" / "Yuxing" / "demo.txt");
  EXPECT_EQ(std::stoul(files.substr(entry + 18, 8)), first.size()) << "大小在第 19 到 26 个字符";

  EXPECT_TRUE(endsWith(line("D readme.txt"), "\r\nSending readme.txt\r\n~\b"));
  ZmodemReceiver receiver;
  runTransfer(receiver);
  EXPECT_TRUE(endsWith(transferReply_, "\r\nTransfer complete\r\n" + std::string(8, ' ') + "~\b"));
  EXPECT_FALSE(receiver.crcError);
  EXPECT_EQ(receiver.file, bytesOfFile(directory_ / "files" / "Yuxing" / "readme.txt"));

  EXPECT_TRUE(endsWith(line("X"), "bye~\b"));
  EXPECT_NE(line("LCL").find("Sorry"), std::string::npos) << "退出文件库后 LCL 不再有效";
}

}  // namespace
