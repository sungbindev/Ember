/*
 * ------------------------------------------------------------------------
 * 名称：message-store.cpp
 * 说明：电话局信箱与论坛数据的实现，见 message-store.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * ------------------------------------------------------------------------
 */

#include "host/message-store.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <stdexcept>

#include <nlohmann/json.hpp>

namespace ember::exchange {

using nlohmann::json;

namespace {

constexpr int FILE_VERSION = 1;

std::string lower(std::string text) {
  for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return text;
}

json toJson(const Message& message) {
  return {{"id", message.id},           {"owner", message.owner}, {"board", message.board}, {"from", message.from},   {"to", message.to},       {"cc", message.cc},
          {"subject", message.subject}, {"body", message.body},   {"time", message.time},   {"parent", message.parent}, {"read", message.read}, {"receipt", message.receipt},
          {"deleted", message.deleted}, {"attachmentName", message.attachmentName}, {"attachmentKey", message.attachmentKey}};
}

Message messageFrom(const json& item) {
  Message message;
  message.id = item.at("id").get<std::uint64_t>();
  message.owner = item.value("owner", std::string());
  message.board = item.value("board", std::string());
  message.from = item.value("from", std::string());
  message.to = item.value("to", std::string());
  message.cc = item.value("cc", std::string());
  message.subject = item.value("subject", std::string());
  message.body = item.value("body", std::string());
  message.time = item.value("time", static_cast<std::int64_t>(0));
  message.parent = item.value("parent", static_cast<std::uint64_t>(0));
  message.read = item.value("read", false);
  message.receipt = item.value("receipt", false);
  message.deleted = item.value("deleted", false);
  message.attachmentName = item.value("attachmentName", std::string());
  message.attachmentKey = item.value("attachmentKey", std::string());
  return message;
}

bool validBoardName(const std::string& name) {
  return !name.empty() && name.size() <= 15 && std::all_of(name.begin(), name.end(), [](char c) { return static_cast<unsigned char>(c) > 0x20 && c != '~' && c != 0x7F; });
}

}  // namespace

MessageStore::MessageStore(std::filesystem::path file) : file_(std::move(file)) { boards_.push_back({"general", "General discussion", ""}); }

bool MessageStore::load(std::string& error) {
  std::lock_guard lock(mutex_);
  messages_.clear();
  boards_.assign(1, Board{"general", "General discussion", ""});
  nextId_ = 100;
  std::error_code code;
  if (!std::filesystem::exists(file_, code)) return true;
  std::ifstream stream(file_, std::ios::binary);
  if (!stream) {
    error = "无法读取信箱文件 " + file_.string();
    return false;
  }
  const std::string text((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
  const json document = json::parse(text, nullptr, false);
  if (!document.is_object() || document.value("version", 0) != FILE_VERSION || !document.contains("messages") || !document["messages"].is_array()) {
    error = "信箱文件的格式不对 " + file_.string();
    return false;
  }
  try {
    std::vector<Board> boards;
    if (document.contains("boards")) {
      for (const json& item : document["boards"]) {
        Board board{item.at("name").get<std::string>(), item.value("description", std::string()), item.value("moderator", std::string())};
        if (!validBoardName(board.name)) throw std::runtime_error("bad board");
        boards.push_back(std::move(board));
      }
    }
    std::vector<Message> messages;
    for (const json& item : document["messages"]) messages.push_back(messageFrom(item));
    if (!boards.empty()) boards_ = std::move(boards);
    messages_ = std::move(messages);
    nextId_ = std::max<std::uint64_t>(document.value("nextId", static_cast<std::uint64_t>(100)), 100);
    for (const Message& message : messages_) nextId_ = std::max(nextId_, message.id + 1);
  } catch (const std::exception&) {
    error = "信箱文件里有不合格的内容 " + file_.string();
    return false;
  }
  return true;
}

bool MessageStore::saveLocked(std::string& error) const {
  json boards = json::array();
  for (const Board& board : boards_) boards.push_back({{"name", board.name}, {"description", board.description}, {"moderator", board.moderator}});
  json messages = json::array();
  for (const Message& message : messages_) messages.push_back(toJson(message));
  const json document = {{"version", FILE_VERSION}, {"nextId", nextId_}, {"boards", boards}, {"messages", messages}};
  std::filesystem::path temporary = file_;
  temporary += ".tmp";
  std::error_code code;
  if (file_.has_parent_path()) std::filesystem::create_directories(file_.parent_path(), code);
  {
    std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
    const std::string text = document.dump(1) + "\n";
    stream.write(text.data(), static_cast<std::streamsize>(text.size()));
    stream.flush();
    if (!stream) {
      error = "无法写入 " + temporary.string();
      return false;
    }
  }
  std::filesystem::rename(temporary, file_, code);
  if (code) {
    std::filesystem::remove(temporary, code);
    error = "无法替换信箱文件 " + file_.string();
    return false;
  }
  return true;
}

std::vector<Message> MessageStore::mailbox(const std::string& user) const {
  std::lock_guard lock(mutex_);
  std::vector<Message> result;
  for (const Message& message : messages_) {
    if (message.board.empty() && message.owner == user) result.push_back(message);
  }
  return result;
}

std::optional<Message> MessageStore::mail(const std::string& user, std::uint64_t id) const {
  std::lock_guard lock(mutex_);
  for (const Message& message : messages_) {
    if (message.board.empty() && message.owner == user && message.id == id) return message;
  }
  return std::nullopt;
}

bool MessageStore::deliver(const Message& message, const std::vector<std::string>& recipients, std::string& error) {
  std::lock_guard lock(mutex_);
  const std::size_t before = messages_.size();
  const std::uint64_t savedNext = nextId_;
  for (const std::string& recipient : recipients) {
    Message copy = message;
    copy.id = nextId_++;
    copy.owner = recipient;
    copy.board.clear();
    copy.read = false;
    copy.deleted = false;
    messages_.push_back(std::move(copy));
  }
  if (saveLocked(error)) return true;
  messages_.resize(before);
  nextId_ = savedNext;
  return false;
}

bool MessageStore::markRead(const std::string& user, std::uint64_t id) {
  std::lock_guard lock(mutex_);
  for (Message& message : messages_) {
    if (message.board.empty() && message.owner == user && message.id == id) {
      if (message.read) return false;
      message.read = true;
      std::string ignored;
      (void)saveLocked(ignored);
      return true;
    }
  }
  return false;
}

bool MessageStore::removeMail(const std::string& user, std::uint64_t id, std::string& error) {
  std::lock_guard lock(mutex_);
  const auto found = std::find_if(messages_.begin(), messages_.end(), [&](const Message& message) { return message.board.empty() && message.owner == user && message.id == id; });
  if (found == messages_.end()) {
    error = "没有这封信";
    return false;
  }
  const Message removed = *found;
  messages_.erase(found);
  if (saveLocked(error)) {
    dropAttachmentIfUnusedLocked(removed.attachmentKey);
    return true;
  }
  messages_.push_back(removed);
  std::sort(messages_.begin(), messages_.end(), [](const Message& a, const Message& b) { return a.id < b.id; });
  return false;
}

std::vector<Board> MessageStore::boards() const {
  std::lock_guard lock(mutex_);
  return boards_;
}

std::optional<Board> MessageStore::findBoard(const std::string& name) const {
  std::lock_guard lock(mutex_);
  for (const Board& board : boards_) {
    if (lower(board.name) == lower(name)) return board;
  }
  return std::nullopt;
}

std::size_t MessageStore::postCount(const std::string& board) const {
  std::lock_guard lock(mutex_);
  return static_cast<std::size_t>(std::count_if(messages_.begin(), messages_.end(), [&](const Message& message) { return message.board == board && !message.deleted; }));
}

std::vector<Message> MessageStore::posts(const std::string& board) const {
  std::lock_guard lock(mutex_);
  std::vector<Message> result;
  for (const Message& message : messages_) {
    if (message.board == board && !message.deleted) result.push_back(message);
  }
  return result;
}

std::optional<Message> MessageStore::post(std::uint64_t id) const {
  std::lock_guard lock(mutex_);
  for (const Message& message : messages_) {
    if (!message.board.empty() && message.id == id) return message;
  }
  return std::nullopt;
}

std::optional<std::uint64_t> MessageStore::addPost(const Message& message, std::string& error) {
  std::lock_guard lock(mutex_);
  if (std::none_of(boards_.begin(), boards_.end(), [&](const Board& board) { return board.name == message.board; })) {
    error = "没有这个论坛";
    return std::nullopt;
  }
  Message copy = message;
  copy.id = nextId_++;
  copy.owner.clear();
  copy.deleted = false;
  const std::uint64_t id = copy.id;
  messages_.push_back(std::move(copy));
  if (saveLocked(error)) return id;
  messages_.pop_back();
  --nextId_;
  return std::nullopt;
}

bool MessageStore::removePost(std::uint64_t id, std::string& error) {
  std::lock_guard lock(mutex_);
  for (Message& message : messages_) {
    if (!message.board.empty() && message.id == id) {
      message.deleted = true;
      if (saveLocked(error)) {
        dropAttachmentIfUnusedLocked(message.attachmentKey);
        return true;
      }
      message.deleted = false;
      return false;
    }
  }
  error = "没有这个帖子";
  return false;
}

std::filesystem::path MessageStore::attachmentPath(const std::string& key) const {
  // 键只能是 a 加数字，不能带路径
  const bool valid = key.size() >= 2 && key.size() <= 20 && key[0] == 'a' && std::all_of(key.begin() + 1, key.end(), [](char c) { return c >= '0' && c <= '9'; });
  if (!valid) return {};
  return file_.parent_path() / "attachments" / key;
}

void MessageStore::dropAttachmentIfUnusedLocked(const std::string& key) {
  if (key.empty()) return;
  const bool used = std::any_of(messages_.begin(), messages_.end(), [&](const Message& message) { return !message.deleted && message.attachmentKey == key; });
  if (used) return;
  const std::filesystem::path path = attachmentPath(key);
  std::error_code code;
  if (!path.empty()) std::filesystem::remove(path, code);
}

std::optional<std::string> MessageStore::storeAttachment(const std::vector<std::uint8_t>& data, std::string& error) {
  std::lock_guard lock(mutex_);
  const std::string key = "a" + std::to_string(nextId_++);
  const std::filesystem::path path = attachmentPath(key);
  std::error_code code;
  std::filesystem::create_directories(path.parent_path(), code);
  std::ofstream stream(path, std::ios::binary | std::ios::trunc);
  stream.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
  stream.flush();
  if (!stream) {
    error = "无法写入 " + path.string();
    std::filesystem::remove(path, code);
    return std::nullopt;
  }
  return key;
}

std::optional<std::vector<std::uint8_t>> MessageStore::readAttachment(const std::string& key) const {
  const std::filesystem::path path = attachmentPath(key);
  if (path.empty()) return std::nullopt;
  std::ifstream stream(path, std::ios::binary);
  if (!stream) return std::nullopt;
  return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
}

void MessageStore::discardAttachment(const std::string& key) {
  std::lock_guard lock(mutex_);
  dropAttachmentIfUnusedLocked(key);
}

}  // namespace ember::exchange
