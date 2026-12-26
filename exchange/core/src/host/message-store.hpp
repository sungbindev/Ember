/*
 * ------------------------------------------------------------------------
 * 名称：message-store.hpp
 * 说明：电话局的信箱与论坛数据：每个用户的信件、各论坛的帖子，保存在一个 JSON 文件里。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：文字都是 UTF-8；信件按收件人各存一份（删除互不影响），论坛帖子删除后只打删除标记（回帖仍能挂在原帖下）；
 *       每次修改立即写回文件（先写临时文件再改名），写不进去时修改不生效；所有方法都加锁；
 *       文件不存在时有一个默认论坛 general，管理员可以在文件的 boards 里增减论坛（论坛名 1 到 15 个字符、不含空格）。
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

/** 一封信或一个帖子。 */
struct Message {
  std::uint64_t id{0};
  /** 信件所在的信箱（用户名）；帖子为空。 */
  std::string owner;
  /** 帖子所在的论坛；信件为空。 */
  std::string board;
  std::string from;
  /** 收件人与抄送（显示用，多个用逗号隔开）。 */
  std::string to;
  std::string cc;
  std::string subject;
  std::string body;
  std::int64_t time{0};
  /** 回帖时是被回复的帖子，否则为 0。 */
  std::uint64_t parent{0};
  bool read{false};
  /** 发信人要求回执。 */
  bool receipt{false};
  bool deleted{false};
  /** 附件的文件名（GBK 字节，软件上载时给的名字）与存放的键；没有附件时为空，同一封信的各份拷贝共用一个键。 */
  std::string attachmentName;
  std::string attachmentKey;
};

/** 一个论坛。 */
struct Board {
  std::string name;
  std::string description;
  std::string moderator;
};

/** 信箱与论坛。 */
class MessageStore {
 public:
  explicit MessageStore(std::filesystem::path file);

  /** 读文件；文件不存在时只有默认论坛，格式不对时返回 false 并说明原因。 */
  [[nodiscard]] bool load(std::string& error);

  /** 一个信箱里的全部信件，按编号从旧到新。 */
  [[nodiscard]] std::vector<Message> mailbox(const std::string& user) const;
  [[nodiscard]] std::optional<Message> mail(const std::string& user, std::uint64_t id) const;
  /** 给 recipients 里的每个信箱各存一份。 */
  [[nodiscard]] bool deliver(const Message& message, const std::vector<std::string>& recipients, std::string& error);
  /** 标为已读；返回 true 表示这封信原来没读过。 */
  [[nodiscard]] bool markRead(const std::string& user, std::uint64_t id);
  [[nodiscard]] bool removeMail(const std::string& user, std::uint64_t id, std::string& error);

  [[nodiscard]] std::vector<Board> boards() const;
  /** 按名字找论坛（大小写不分）。 */
  [[nodiscard]] std::optional<Board> findBoard(const std::string& name) const;
  /** 论坛里没有删除的帖子数。 */
  [[nodiscard]] std::size_t postCount(const std::string& board) const;
  /** 论坛里没有删除的帖子，按编号从旧到新。 */
  [[nodiscard]] std::vector<Message> posts(const std::string& board) const;
  /** 按编号取帖子（含已删除的）。 */
  [[nodiscard]] std::optional<Message> post(std::uint64_t id) const;
  [[nodiscard]] std::optional<std::uint64_t> addPost(const Message& message, std::string& error);
  [[nodiscard]] bool removePost(std::uint64_t id, std::string& error);

  /** 存一个附件，返回它的键；存不进去返回空。 */
  [[nodiscard]] std::optional<std::string> storeAttachment(const std::vector<std::uint8_t>& data, std::string& error);
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> readAttachment(const std::string& key) const;
  /** 没有任何信件或帖子用这个键时删掉附件文件（投递失败后清理用）。 */
  void discardAttachment(const std::string& key);

 private:
  [[nodiscard]] bool saveLocked(std::string& error) const;
  [[nodiscard]] std::filesystem::path attachmentPath(const std::string& key) const;
  void dropAttachmentIfUnusedLocked(const std::string& key);

  std::filesystem::path file_;
  mutable std::mutex mutex_;
  std::uint64_t nextId_{100};
  std::vector<Board> boards_;
  std::vector<Message> messages_;
};

}  // namespace ember::exchange
