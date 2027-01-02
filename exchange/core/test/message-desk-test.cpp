/*
 * ------------------------------------------------------------------------
 * 名称：message-desk-test.cpp
 * 说明：信箱与论坛的测试：信箱数据的保存，以及用上网软件的发送顺序走完读信、翻页、删除、回复、转发、写信、论坛列表、线索与回帖；每个判定字符都按 machines/yuxing/README.md 第 4.2 到 4.4 节核对。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <chrono>
#include <fstream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "host/message-store.hpp"
#include "support/host-fixture.hpp"
#include "support/software-zmodem.hpp"

namespace {

namespace fs = std::filesystem;
using namespace ember::exchange;
using ember::exchange::test::Capture;
using ember::exchange::test::freshDirectory;
using ember::exchange::test::YuxingHostTest;

/** 倒数第 k 个字符（最后一个是 1），和软件的判定同一个算法。 */
char fromEnd(const std::string& text, std::size_t k) { return text.size() >= k ? text[text.size() - k] : '\0'; }

bool contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

/** 去掉软件发出的 n 个字符的回显，剩下主机的页。 */
std::string afterEcho(const std::string& text, std::size_t n) { return text.substr(n); }

/** 另一个登录的用户。 */
class Peer {
 public:
  Peer(YuxingHostFactory& factory, const std::string& user, const std::string& password) : session_(factory.open("1")) {
    session_->connected(out_);
    for (unsigned block = 0; block < YUXING_BANNER_BLOCKS; ++block) session_->tick(out_);
    line(user);
    line(password);
    for (int block = 0; block < 3000 && !ends("Press RETURN to continue (default):~\b"); ++block) {
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
      session_->tick(out_);
    }
  }
  std::string type(const std::string& text) {
    out_.text.clear();
    for (const char c : text) {
      const std::uint8_t byte = static_cast<std::uint8_t>(c);
      session_->received({&byte, 1}, out_);
    }
    return out_.text;
  }
  std::string line(const std::string& text) { return type(text + "\r"); }
  /** 发原始字节，返回主机送回的字节。 */
  std::string feed(const std::vector<std::uint8_t>& bytes) {
    out_.text.clear();
    session_->received(bytes, out_);
    return out_.text;
  }
  /** 推进一个 20 毫秒的块，返回主机送回的字节。 */
  std::string tick() {
    out_.text.clear();
    session_->tick(out_);
    return out_.text;
  }

 private:
  [[nodiscard]] bool ends(const std::string& tail) const { return out_.text.size() >= tail.size() && out_.text.compare(out_.text.size() - tail.size(), tail.size(), tail) == 0; }

  std::unique_ptr<HostSession> session_;
  Capture out_;
};

/** 软件对信件页头的解析（page0_features 的 mail_parse_header）。 */
struct ParsedHeader {
  std::string row1;
  std::string row2;
  std::string row3;
  std::string row4;
  std::string row5;
  std::size_t bodyStart{0};
};

ParsedHeader parseHeader(const std::string& page) {
  ParsedHeader header;
  std::size_t y = 0;
  while (page[y] < 0x20) ++y;
  const std::size_t start = y;
  y += 6;
  while (page[y++] != ' ') {
  }
  y += 3;
  while (page[y++] != ' ') {
  }
  while (page[y++] != 'm') {
  }
  header.row1 = page.substr(start, y - start);
  while (page[y++] != '\n') {
  }
  const std::size_t line2 = y;
  header.row2 = page.substr(line2, 30);
  y = line2 + 30;
  while (page[y] == ' ') ++y;
  const std::size_t row3 = y;
  while (page[y] != '\r') ++y;
  header.row3 = page.substr(row3, y - row3);
  ++y;
  while (page[y++] != '\n') {
  }
  const std::size_t line3 = y;
  header.row4 = page.substr(line3, 30);
  y = line3 + 30;
  while (page[y++] != '\n') {
  }
  const std::size_t line4 = y;
  header.row5 = page.substr(line4, 30);
  header.bodyStart = line4 + 158;
  return header;
}

class MessageDeskTest : public YuxingHostTest {
 protected:
  /** 在信箱里按软件的顺序写一封信（第 4.3.2 节）：返回最后一步 \r 之后的回复。 */
  std::string writeMail(const std::string& to, const std::string& subject, const std::vector<std::string>& body) {
    line("W");
    line(to);
    line(subject);
    for (const std::string& text : body) line(text);
    line("/S");
    return line("");
  }

  /** 在论坛里写一个帖子。 */
  std::string writePost(const std::string& subject, const std::string& text) {
    line("W");
    line("ALL");
    line(subject);
    line(text);
    line("/S");
    return line("");
  }
};

// ---------------------------------------------------------------- 数据

TEST(MessageStore, MailIsKeptPerRecipientAndSurvivesReload) {
  const fs::path directory = freshDirectory("messages");
  std::string error;
  {
    MessageStore store(directory / "messages.json");
    ASSERT_TRUE(store.load(error)) << error;
    Message message;
    message.from = "alice";
    message.subject = "Hi";
    message.body = "line1\nline2\n";
    message.time = 1000;
    ASSERT_TRUE(store.deliver(message, {"bob", "carol"}, error)) << error;
    ASSERT_EQ(store.mailbox("bob").size(), 1U);
    ASSERT_EQ(store.mailbox("carol").size(), 1U);
    EXPECT_NE(store.mailbox("bob")[0].id, store.mailbox("carol")[0].id);
    EXPECT_TRUE(store.markRead("bob", store.mailbox("bob")[0].id));
    EXPECT_FALSE(store.markRead("bob", store.mailbox("bob")[0].id)) << "已读过";
    ASSERT_TRUE(store.removeMail("carol", store.mailbox("carol")[0].id, error));
    EXPECT_FALSE(store.removeMail("carol", 1, error));
  }
  MessageStore reloaded(directory / "messages.json");
  ASSERT_TRUE(reloaded.load(error)) << error;
  ASSERT_EQ(reloaded.mailbox("bob").size(), 1U);
  EXPECT_TRUE(reloaded.mailbox("bob")[0].read);
  EXPECT_EQ(reloaded.mailbox("bob")[0].body, "line1\nline2\n");
  EXPECT_TRUE(reloaded.mailbox("carol").empty());
  fs::remove_all(directory);
}

TEST(MessageStore, PostsKeepTheirPlaceAfterDeletionAndTheDefaultBoardExists) {
  const fs::path directory = freshDirectory("posts");
  std::string error;
  MessageStore store(directory / "messages.json");
  ASSERT_TRUE(store.load(error)) << error;
  ASSERT_EQ(store.boards().size(), 1U);
  EXPECT_EQ(store.boards()[0].name, "general");
  EXPECT_TRUE(store.findBoard("GENERAL").has_value()) << "大小写不分";
  Message post;
  post.board = "general";
  post.from = "alice";
  post.subject = "First";
  const auto first = store.addPost(post, error);
  ASSERT_TRUE(first.has_value()) << error;
  post.parent = *first;
  post.subject = "Re: First";
  const auto second = store.addPost(post, error);
  ASSERT_TRUE(second.has_value());
  EXPECT_EQ(store.postCount("general"), 2U);
  ASSERT_TRUE(store.removePost(*first, error));
  EXPECT_EQ(store.postCount("general"), 1U);
  ASSERT_TRUE(store.post(*first).has_value());
  EXPECT_TRUE(store.post(*first)->deleted) << "已删除的帖子仍能按编号取到";
  post.board = "nowhere";
  EXPECT_FALSE(store.addPost(post, error).has_value());
  fs::remove_all(directory);
}

TEST(MessageStore, ABrokenFileIsReportedAndNotOverwritten) {
  const fs::path directory = freshDirectory("brokenmessages");
  {
    std::ofstream stream(directory / "messages.json");
    stream << "not json";
  }
  MessageStore store(directory / "messages.json");
  std::string error;
  EXPECT_FALSE(store.load(error));
  EXPECT_FALSE(error.empty());
  fs::remove_all(directory);
}

// ---------------------------------------------------------------- 邮件

TEST_F(MessageDeskTest, AMailPageHasTheLayoutTheSoftwareParses) {
  loginAs8001();
  Peer bob(*factory_, "8002", "pass2");
  line("E");
  line("W");
  EXPECT_TRUE(endsWith(line("8002@yuxing.cn"), "To: 8002 (1)\r~\b"));
  EXPECT_EQ(fromEnd(out_.text, 4), ')') << "收件人回复的倒数第 4 个字符是 )";
  EXPECT_TRUE(endsWith(line("Hello there"), "\r\nOK\r\n~\b"));
  EXPECT_NE(fromEnd(out_.text, 3), ':');
  line("First body line");
  line(" ");
  line("Third line");
  line("/S");
  EXPECT_TRUE(endsWith(line(""), "Sent\r\n~\b"));

  EXPECT_TRUE(contains(bob.line("E"), "You have 1 message(s), 1 unread."));
  const std::string reply = bob.line("RL");
  const std::string text = reply.substr(reply.find("From: "));
  EXPECT_EQ(text.rfind("From: 8001@yuxing.cn ", 0), 0U);
  const ParsedHeader header = parseHeader(text);
  EXPECT_EQ(header.row1.substr(0, 6), "From: ");
  EXPECT_EQ(header.row1.back(), 'm') << "日期到 am 或 pm 的 m 为止";
  EXPECT_EQ(header.row2.substr(0, 14), "Subject: Hello");
  EXPECT_EQ(header.row3, "To: 8002");
  EXPECT_EQ(header.row4.substr(0, 3), "Cc:");
  ASSERT_LT(header.bodyStart, text.size());
  EXPECT_EQ(text.substr(header.bodyStart, 19), "First body line\r\n\r\n") << "正文从第 4 行起 158 字节之后开始，空行保留";
  EXPECT_TRUE(contains(text, "\r\n(R)eply"));
  EXPECT_EQ(fromEnd(text, 49), ' ') << "倒数第 49 个字符不是 C：删除用 E、允许转发";
  EXPECT_TRUE(contains(bob.line("X"), "bye")) << "读信窗口 ESC 回信箱窗口";
  EXPECT_TRUE(contains(bob.line("X"), "bye")) << "信箱窗口 ESC 回主界面";
  EXPECT_TRUE(contains(bob.line("E"), "You have 1 message(s), 0 unread.")) << "读过的信标为已读";
}

TEST_F(MessageDeskTest, AnEmptyMailboxAnswersSorryAndPageEdgesAreRecognisedByTheirFixedCharacters) {
  loginAs8001();
  line("E");
  EXPECT_TRUE(contains(line("RL"), "Sorry, no mail.\r\n~\b"));
  EXPECT_TRUE(endsWith(writeMail("8001", "One", {"a"}), "Sent\r\n~\b"));
  EXPECT_TRUE(endsWith(writeMail("8001", "Two", {"b"}), "Sent\r\n~\b"));
  EXPECT_TRUE(contains(line("RL"), "Subject: Two"));
  EXPECT_TRUE(contains(line("P"), "Subject: One"));
  const std::string first = afterEcho(line("P"), 1);
  EXPECT_EQ(first.rfind("You h", 0), 0U);
  EXPECT_EQ(first[0x15], 's') << "页首 You h 起第 0x15 个字节是 s：到头";
  const std::string again = line("R");
  EXPECT_TRUE(contains(again, "Subject: One")) << "到头之后软件发 R 重读当前的";
  EXPECT_FALSE(contains(again, "Quote?"));
  EXPECT_TRUE(contains(line("N"), "Subject: Two"));
  const std::string last = afterEcho(line("N"), 1);
  EXPECT_EQ(last.rfind("You h", 0), 0U);
  EXPECT_NE(last[0x15], 's') << "到尾";
}

TEST_F(MessageDeskTest, DeletingAsksToContinueAndTheNextReplyTellsIfTheMailboxIsEmpty) {
  loginAs8001();
  line("E");
  EXPECT_TRUE(endsWith(writeMail("8001", "One", {"a"}), "Sent\r\n~\b"));
  EXPECT_TRUE(endsWith(writeMail("8001", "Two", {"b"}), "Sent\r\n~\b"));
  line("RL");
  EXPECT_TRUE(endsWith(line("E"), "ue?~\b")) << "回复以 ue? 结束，软件先发 N";
  const std::string next = type("N");
  EXPECT_TRUE(endsWith(next, "\r\nnext\r\n~\b"));
  EXPECT_NE(fromEnd(next, 5), 'u') << "还有邮件：软件接着发 X";
  EXPECT_TRUE(contains(line("X"), "bye"));
  EXPECT_TRUE(contains(line("RL"), "Subject: One"));
  EXPECT_TRUE(endsWith(line("E"), "ue?~\b"));
  const std::string empty = type("N");
  EXPECT_EQ(fromEnd(empty, 5), 'u') << "倒数第 5 个字符是 u：信箱已空";
  EXPECT_TRUE(contains(line("RL"), "Sorry"));
  EXPECT_TRUE(contains(line("X"), "bye"));
}

TEST_F(MessageDeskTest, ReplyingQuotesTheOriginalAndGoesBackToTheSender) {
  loginAs8001();
  Peer bob(*factory_, "8002", "pass2");
  line("E");
  EXPECT_TRUE(endsWith(writeMail("8002", "Question", {"Are you there?"}), "Sent\r\n~\b"));
  line("X");

  bob.line("E");
  bob.line("RL");
  EXPECT_TRUE(contains(bob.line("R"), "Quote? (Y/N)"));
  EXPECT_TRUE(contains(bob.line("Y"), "quoted"));
  EXPECT_TRUE(contains(bob.line("A"), "body attached"));
  EXPECT_TRUE(bob.line("Yes, I am.").empty()) << "正文各行不回显";
  EXPECT_EQ(bob.line("/S"), "/S\r\nSaved\r\n~\b") << "只回显 /S";
  EXPECT_TRUE(endsWith(bob.line(""), "Sent\r\n~\b"));

  line("E");
  const std::string page = line("RL");
  EXPECT_TRUE(contains(page, "Subject: Re: Question"));
  EXPECT_TRUE(contains(page, "To: 8001"));
  EXPECT_TRUE(contains(page, "> Are you there?\r\n")) << "引用行以 > 开头";
  EXPECT_TRUE(contains(page, "Yes, I am.\r\n"));
}

TEST_F(MessageDeskTest, CancellingAReplyBeforeTheBodySendsTwoXAndLeavesTheMailbox) {
  loginAs8001();
  line("E");
  EXPECT_TRUE(endsWith(writeMail("8001", "Self", {"x"}), "Sent\r\n~\b"));
  line("RL");
  line("R");
  line("N");
  EXPECT_EQ(line("X"), "X\r\nbye\r\n~\b") << "取消回复：第一个 X 回到读信，要回显";
  EXPECT_TRUE(endsWith(line("X"), "bye\r\n~\b")) << "第二个 X 回到信箱窗口";
  EXPECT_TRUE(contains(line("RL"), "Subject: Self")) << "回到信箱窗口，信还在";
}

TEST_F(MessageDeskTest, ForwardingCopiesTheMailToTheRecipientAndAnUnknownUserEndsWithAColon) {
  loginAs8001();
  Peer bob(*factory_, "8002", "pass2");
  line("E");
  EXPECT_TRUE(endsWith(writeMail("8001", "Fwd me", {"Important"}), "Sent\r\n~\b"));
  line("RL");
  EXPECT_TRUE(contains(line("C"), "Forward to"));
  EXPECT_EQ(fromEnd(line("nobody"), 3), ':') << "没有这个用户：倒数第 3 个字符是 :";
  EXPECT_TRUE(endsWith(line("8002"), "Forwarded\r\n~\b"));
  EXPECT_TRUE(contains(line("N"), "next"));

  bob.line("E");
  const std::string page = bob.line("RL");
  EXPECT_TRUE(contains(page, "Subject: Fwd: Fwd me"));
  EXPECT_TRUE(contains(page, "Important"));
}

TEST_F(MessageDeskTest, ComposingChecksTheRecipientAddsCcAndReceiptAndRejectsOtherDomains) {
  loginAs8001();
  Peer bob(*factory_, "8002", "pass2");
  line("E");
  line("W");
  EXPECT_NE(fromEnd(line("nobody@yuxing"), 4), ')') << "没有这个用户：软件发 X 取消";
  EXPECT_TRUE(contains(line("X"), "bye"));
  line("W");
  EXPECT_NE(fromEnd(line("8002@other.com"), 4), ')') << "不是本局的域";
  line("X");

  line("W");
  line("8002");
  line("With cc");
  line("body");
  line("/S");
  EXPECT_TRUE(contains(line("R"), "Receipt on"));
  EXPECT_TRUE(contains(line("C"), "CC"));
  EXPECT_EQ(fromEnd(line("8001"), 12), 'd') << "抄送成功：倒数第 12 个字符是 d";
  EXPECT_TRUE(endsWith(line(""), "Sent\r\n~\b"));
  line("X");

  bob.line("E");
  EXPECT_TRUE(contains(bob.line("RL"), "Cc: 8001"));

  line("E");
  const std::string newest = line("RL");
  EXPECT_TRUE(contains(newest, "Subject: Read: With cc")) << "对方读过之后回执到发信人信箱";
  EXPECT_TRUE(contains(line("P"), "Subject: With cc")) << "抄送的人也收到一份";
}

// ---------------------------------------------------------------- 论坛

std::vector<std::uint8_t> patterned(std::size_t size) {
  std::vector<std::uint8_t> data(size);
  for (std::size_t index = 0; index < size; ++index) data[index] = static_cast<std::uint8_t>(index * 7 + 3);
  return data;
}

std::vector<std::uint8_t> bytesOfText(const std::string& text) { return std::vector<std::uint8_t>(text.begin(), text.end()); }

TEST_F(MessageDeskTest, AnAttachmentIsUploadedByZmodemAndTheRecipientDownloadsItAfterTheYesNoQuestion) {
  loginAs8001();
  Peer bob(*factory_, "8002", "pass2");
  line("E");
  line("W");
  line("8002");
  line("With file");
  line("see attached");
  line("/S");
  EXPECT_TRUE(endsWith(line("A"), "Upload now\r\n~\b"));
  EXPECT_EQ(type("Z"), "Z") << "Z 要回显";
  EXPECT_EQ(type("\r"), "**\x18" "B0100000000aa51\r\n\x11") << "回 ZRINIT，回车不回显";

  const std::vector<std::uint8_t> data = patterned(3908);
  std::string last;
  (void)test::software::runUpload(
      test::software::uploadSteps("note.bin", data),
      [&](const std::vector<std::uint8_t>& bytes) {
        last = type(std::string(bytes.begin(), bytes.end()));
        return bytesOfText(last);
      },
      [&] {
        out_.text.clear();
        session_->tick(out_);
        return bytesOfText(out_.text);
      });
  EXPECT_EQ(last, "\r\nFile ok\r\n~\b") << "收到 OO 之后主机送以 ~ 加退格结束的回复";
  EXPECT_TRUE(endsWith(line(""), "OK\r\n~\b")) << "上载之后第一个回车只读回复";
  EXPECT_TRUE(endsWith(line(""), "Sent\r\n~\b")) << "第二个回车才是发送完毕";

  bob.line("E");
  const std::string page = bob.line("RL");
  EXPECT_TRUE(endsWith(page, "(Y/N)?~\b")) << "带附件的信页尾是附加文件询问";
  EXPECT_EQ(fromEnd(page, 8), '(');
  EXPECT_EQ(fromEnd(page, 49), ' ') << "不能被当成 C 标志";
  EXPECT_EQ(fromEnd(page, 44), ' ');
  const std::size_t ask = page.rfind("\r\nThe");
  ASSERT_NE(ask, std::string::npos);
  EXPECT_EQ(page[ask + 11], '"');
  EXPECT_EQ(page.substr(ask + 12, page.find('"', ask + 12) - ask - 12), "note.bin") << "从 \\r\\nThe 起偏移 12 到引号之前是文件名";
  EXPECT_TRUE(contains(page, "see attached"));

  EXPECT_TRUE(endsWith(bob.line("N"), "OK\r\n~\b")) << "不下载";
  bob.line("RL");
  EXPECT_TRUE(endsWith(bob.line("Y"), "Sending note.bin\r\n~\b"));
  test::ZmodemReceiver receiver;
  std::vector<std::uint8_t> toHost = test::ZmodemReceiver::initialRequest();
  std::string text;
  std::string all;
  for (int round = 0; round < 20000; ++round) {
    text = toHost.empty() ? std::string() : bob.feed(toHost);
    toHost.clear();
    text += bob.tick();
    all += text;
    toHost = receiver.feed(bytesOfText(text));
    if (endsWith(text, "~\b")) break;
  }
  EXPECT_TRUE(endsWith(all, "Transfer complete\r\n" + std::string(8, ' ') + "~\b"));
  EXPECT_EQ(receiver.name, "note.bin");
  EXPECT_FALSE(receiver.crcError);
  EXPECT_EQ(receiver.file, data);
}

TEST_F(MessageDeskTest, AFailedUploadSendsNothingAttachedAndTheMailStillGoes) {
  loginAs8001();
  line("E");
  line("W");
  line("8001");
  line("No file");
  line("body");
  line("/S");
  line("A");
  line("Z");
  const std::vector<std::uint8_t> bad = test::software::binaryHeader(4, 1);
  std::string broken(bad.begin(), bad.end());
  broken[5] ^= 0x01;
  EXPECT_TRUE(endsWith(type(broken), "Upload failed\r\n~\b")) << "头的 CRC 不对：放弃并回文字";
  EXPECT_TRUE(endsWith(line(""), "OK\r\n~\b"));
  EXPECT_TRUE(endsWith(line(""), "Sent\r\n~\b"));
  EXPECT_TRUE(contains(line("RL"), "Subject: No file"));
}

// ---------------------------------------------------------------- 论坛

TEST_F(MessageDeskTest, TheForumEntryNamesTheBoardAndTheBoardListHasTheFixedColumns) {
  loginAs8001();
  const std::string entered = line("F");
  const std::size_t colon = entered.find(':');
  ASSERT_NE(colon, std::string::npos);
  EXPECT_EQ(entered.substr(colon + 2, 7), "general") << "冒号之后丢 1 个字节，到换行是论坛名";

  const std::string list = line("S?");
  const std::size_t table = list.find("Board list");
  ASSERT_NE(table, std::string::npos);
  const std::string page = list.substr(table);
  EXPECT_EQ(page.substr(64, 2), "\r\n") << "第一行补到 64 列";
  EXPECT_EQ(page.substr(66, 60), std::string(60, '-'));
  EXPECT_EQ(page.substr(126, 2), "\r\n") << "页头共 128 字节，表从偏移 0x80 起";
  const std::string row = page.substr(128);
  EXPECT_EQ(row.substr(0, 1), " ") << "名字字段第 1 列是前导空格";
  EXPECT_EQ(row.substr(1, 7), "general");
  EXPECT_EQ(row.substr(16, 4), "0000") << "偏移 16 起 4 个字符是信息数";
  EXPECT_EQ(row.substr(41, 16), "General discussi") << "偏移 41 起最多 16 个字符";
  EXPECT_TRUE(endsWith(line("general"), "R read, W write, T threads, S? boards.\r\n~\b")) << "选论坛";
  // 软件选中后从名字字段第 2 列起发 15 个字节（带着补齐的空格），前导空格不发
  EXPECT_TRUE(endsWith(line(row.substr(1, 15)), "R read, W write, T threads, S? boards.\r\n~\b")) << "按软件实际发送的论坛名";
}

TEST_F(MessageDeskTest, ForumPostsListAsThreadsAndTheOwnerCanDeleteThem) {
  loginAs8001();
  Peer bob(*factory_, "8002", "pass2");
  line("F");
  line("W");
  EXPECT_EQ(fromEnd(line("ALL "), 4), ')');
  EXPECT_NE(fromEnd(line("My thread"), 3), ':');
  EXPECT_TRUE(line("Posted body").empty());
  EXPECT_EQ(line("/S"), "/S\r\nSaved\r\n~\b");
  EXPECT_TRUE(endsWith(line(""), "Sent\r\n~\b"));

  const std::string threads = line("FLFBF");
  const std::size_t hash = threads.find('#');
  ASSERT_NE(hash, std::string::npos);
  EXPECT_TRUE(contains(threads, "  My thread/8001\r\nEnd\r\n~\b"));
  const std::string id = threads.substr(hash + 1, 7);
  EXPECT_EQ(threads[hash + 8], ' ');

  const std::string mine = afterEcho(line("R" + id), 8);
  EXPECT_NE(mine[4], 'M');
  EXPECT_TRUE(contains(mine, "Subject: My thread"));
  EXPECT_EQ(fromEnd(mine, 44), 'A') << "本人的帖子：倒数第 44 个字符是 A，允许删除";

  bob.line("F");
  const std::string others = bob.line("R" + id);
  EXPECT_EQ(fromEnd(others, 44), ' ') << "别人的帖子不能删";

  EXPECT_TRUE(endsWith(line("AE"), "ue?~\b"));
  const std::string empty = type("N");
  EXPECT_EQ(fromEnd(empty, 5), 'u') << "论坛空了";
  const std::string deleted = afterEcho(line("R" + id), 8);
  EXPECT_EQ(deleted[4], 'M') << "已删除的帖子页的第 5 个字节是 M";
  EXPECT_TRUE(contains(line("X"), "bye"));
  EXPECT_TRUE(contains(line("RF"), "Sorry"));
}

TEST_F(MessageDeskTest, ReadingForwardAndBackwardAndReplyingBuildsAThread) {
  loginAs8001();
  Peer bob(*factory_, "8002", "pass2");
  line("F");
  writePost("Alpha", "text");
  writePost("Beta", "text");
  bob.line("F");
  EXPECT_TRUE(contains(bob.line("RL"), "Subject: Beta"));
  EXPECT_TRUE(contains(bob.line("P"), "Subject: Alpha"));
  const std::string edge = afterEcho(bob.line("P"), 1);
  EXPECT_EQ(edge.rfind("You h", 0), 0U);
  EXPECT_EQ(edge[0x15], 's');
  EXPECT_TRUE(contains(bob.line("R"), "Subject: Alpha")) << "到头之后的 R 重读";

  EXPECT_TRUE(contains(bob.line("R"), "Quote?"));
  bob.line("N");
  EXPECT_TRUE(bob.line("Reply text").empty());
  bob.line("/S");
  EXPECT_TRUE(endsWith(bob.line(""), "Sent\r\n~\b"));

  const std::string threads = line("FLFBF");
  EXPECT_TRUE(contains(threads, "Beta/8001"));
  EXPECT_TRUE(contains(threads, "Alpha/8001"));
  EXPECT_FALSE(contains(threads, "Re: Alpha")) << "回帖挂在原帖下，不单独成线索";
  EXPECT_TRUE(contains(line("RL"), "Subject: Re: Alpha"));
}

TEST_F(MessageDeskTest, LongThreadListsContinueWithCAfterMore) {
  loginAs8001();
  line("F");
  for (int index = 0; index < 65; ++index) writePost("T" + std::to_string(index), "x");
  const std::string first = line("FLFBF");
  EXPECT_TRUE(endsWith(first, "(more)\r\n~\b"));
  EXPECT_NE(fromEnd(first, 3), '?');
  EXPECT_FALSE(contains(first, "\r\nEnd")) << "第一页没有 End";
  const std::string second = type("C");
  EXPECT_TRUE(endsWith(second, "End\r\n~\b"));
  EXPECT_TRUE(contains(second, "/8001")) << "后面还有 5 项";
  EXPECT_TRUE(contains(line("X"), "bye"));
}

}  // namespace
