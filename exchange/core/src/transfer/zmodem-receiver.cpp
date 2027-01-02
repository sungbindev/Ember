/*
 * ------------------------------------------------------------------------
 * 名称：zmodem-receiver.cpp
 * 说明：ZMODEM 接收方的实现，见 zmodem-receiver.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * ------------------------------------------------------------------------
 */

#include "transfer/zmodem-receiver.hpp"

#include <algorithm>
#include <cstdlib>

#include "transfer/zmodem-sender.hpp"

namespace ember::exchange {

namespace {

constexpr std::uint8_t ZDLE = 0x18;
constexpr int ZRINIT = 1;
constexpr int ZFILE = 4;
constexpr int ZFIN = 8;
constexpr int ZRPOS = 9;
constexpr int ZACK = 3;
constexpr int ZDATA = 10;
constexpr int ZEOF = 11;
constexpr int ZFERR = 12;
/** 静默多久（20 毫秒的块数）才回应答：约 0.4 秒。 */
constexpr unsigned QUIET_BLOCKS = 20;
/** 没有字节多久放弃：30 秒。 */
constexpr unsigned TIMEOUT_BLOCKS = 1500;
constexpr std::size_t MAX_NAME_BYTES = 40;

void appendHex(std::vector<std::uint8_t>& out, std::uint8_t byte) {
  static const char digits[] = "0123456789abcdef";
  out.push_back(static_cast<std::uint8_t>(digits[byte >> 4]));
  out.push_back(static_cast<std::uint8_t>(digits[byte & 15]));
}

std::vector<std::uint8_t> hexHeader(int type, std::uint32_t argument, bool xon) {
  const std::uint8_t body[5] = {static_cast<std::uint8_t>(type), static_cast<std::uint8_t>(argument), static_cast<std::uint8_t>(argument >> 8), static_cast<std::uint8_t>(argument >> 16), static_cast<std::uint8_t>(argument >> 24)};
  std::vector<std::uint8_t> out = {'*', '*', ZDLE, 'B'};
  for (const std::uint8_t byte : body) appendHex(out, byte);
  const std::uint16_t crc = zmodemCrc16(body);
  appendHex(out, static_cast<std::uint8_t>(crc >> 8));
  appendHex(out, static_cast<std::uint8_t>(crc));
  out.push_back('\r');
  out.push_back('\n');
  if (xon) out.push_back(0x11);
  return out;
}

int hexDigit(std::uint8_t c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

enum class Read { Need, Byte, End };

/** 读一个逻辑字节：ZDLE 加字符是转义（h i j k 是子包结束符）。 */
Read readOne(const std::vector<std::uint8_t>& buffer, std::size_t& position, std::uint8_t& value) {
  if (position >= buffer.size()) return Read::Need;
  if (buffer[position] != ZDLE) {
    value = buffer[position++];
    return Read::Byte;
  }
  if (position + 1 >= buffer.size()) return Read::Need;
  const std::uint8_t c = buffer[position + 1];
  position += 2;
  if (c == 'h' || c == 'i' || c == 'j' || c == 'k') {
    value = c;
    return Read::End;
  }
  if (c == 'l') value = 0x7F;
  else if (c == 'm') value = 0xFF;
  else value = static_cast<std::uint8_t>(c ^ 0x40);
  return Read::Byte;
}

}  // namespace

ZmodemReceiver::ZmodemReceiver(std::size_t maxBytes) : maxBytes_(maxBytes) {}

std::vector<std::uint8_t> ZmodemReceiver::start() {
  started_ = true;
  silentTicks_ = 0;
  return hexHeader(ZRINIT, 0, true);
}

void ZmodemReceiver::fail(std::vector<std::uint8_t>& out) {
  state_ = State::Failed;
  const std::vector<std::uint8_t> header = hexHeader(ZFERR, 0, false);
  out.insert(out.end(), header.begin(), header.end());
  out.insert(out.end(), 8, ZDLE);
}

void ZmodemReceiver::onHeader(int type, std::uint32_t argument, std::vector<std::uint8_t>& out) {
  switch (type) {
    case ZFILE:
      state_ = State::FileInfo;
      data_.clear();
      name_.clear();
      break;
    case ZDATA:
      if (argument != data_.size()) {
        fail(out);
        break;
      }
      state_ = State::Data;
      break;
    case ZEOF:
      if (argument != data_.size()) {
        fail(out);
        break;
      }
      // 软件在 ZEOF 后的应答点等头：静默一阵再连发两个 ZRINIT；
      // 最后一个子包（ZCRCE）的 ZACK 已不需要（软件已走到 ZEOF 的应答点）
      ackPending_ = false;
      eofPending_ = true;
      break;
    case ZFIN:
      // 软件发完 ZFIN 头还要再发 \r\n\x11 三个字节（发送期间接收关闭）；
      // 等收尾 XON 到齐再回 ZFIN，避免回复与软件最后几字节的发送重叠（假主机成功时序）
      state_ = State::WaitZfinXon;
      break;
    default: break;
  }
}

bool ZmodemReceiver::stepHeader(std::vector<std::uint8_t>& out) {
  std::size_t start = 0;
  while (start < buffer_.size() && buffer_[start] != '*') ++start;
  buffer_.erase(buffer_.begin(), buffer_.begin() + static_cast<std::ptrdiff_t>(start));
  if (buffer_.size() < 4) return false;
  if (buffer_[1] == ZDLE && buffer_[2] == 'A') {
    std::size_t position = 3;
    std::uint8_t header[7] = {};
    for (std::uint8_t& slot : header) {
      std::uint8_t value = 0;
      const Read result = readOne(buffer_, position, value);
      if (result == Read::Need) return false;
      if (result == Read::End) {
        fail(out);
        return true;
      }
      slot = value;
    }
    buffer_.erase(buffer_.begin(), buffer_.begin() + static_cast<std::ptrdiff_t>(position));
    if (zmodemCrc16(std::span<const std::uint8_t>(header, 5)) != static_cast<std::uint16_t>((header[5] << 8) | header[6])) {
      fail(out);
      return true;
    }
    const std::uint32_t argument = static_cast<std::uint32_t>(header[1]) | (static_cast<std::uint32_t>(header[2]) << 8) | (static_cast<std::uint32_t>(header[3]) << 16) | (static_cast<std::uint32_t>(header[4]) << 24);
    onHeader(header[0], argument, out);
    return true;
  }
  if (buffer_[1] == '*' && buffer_[2] == ZDLE && buffer_[3] == 'B') {
    if (buffer_.size() < 18) return false;
    std::uint8_t header[7] = {};
    for (int index = 0; index < 7; ++index) {
      const int high = hexDigit(buffer_[4 + static_cast<std::size_t>(index) * 2]);
      const int low = hexDigit(buffer_[5 + static_cast<std::size_t>(index) * 2]);
      if (high < 0 || low < 0) {
        fail(out);
        return true;
      }
      header[index] = static_cast<std::uint8_t>(high * 16 + low);
    }
    buffer_.erase(buffer_.begin(), buffer_.begin() + 18);
    if (zmodemCrc16(std::span<const std::uint8_t>(header, 5)) != static_cast<std::uint16_t>((header[5] << 8) | header[6])) {
      fail(out);
      return true;
    }
    const std::uint32_t argument = static_cast<std::uint32_t>(header[1]) | (static_cast<std::uint32_t>(header[2]) << 8) | (static_cast<std::uint32_t>(header[3]) << 16) | (static_cast<std::uint32_t>(header[4]) << 24);
    onHeader(header[0], argument, out);
    return true;
  }
  buffer_.erase(buffer_.begin());
  return true;
}

bool ZmodemReceiver::stepSubpacket(std::vector<std::uint8_t>& out) {
  std::size_t position = 0;
  std::vector<std::uint8_t> chunk;
  std::uint8_t terminator = 0;
  for (;;) {
    std::uint8_t value = 0;
    const std::size_t before = position;
    const Read result = readOne(buffer_, position, value);
    if (result == Read::Need) {
      // 一个子包最多 1024 字节数据（转义后更长）：超过很多还没结束就放弃
      if (buffer_.size() > 8192) fail(out);
      return buffer_.size() > 8192;
    }
    if (result == Read::End) {
      terminator = value;
      break;
    }
    // 没有转义的 XON 与 XOFF 是流控，不是数据
    if ((value == 0x11 || value == 0x13) && buffer_[before] != ZDLE) continue;
    chunk.push_back(value);
  }
  std::uint8_t crcBytes[2] = {};
  for (std::uint8_t& slot : crcBytes) {
    std::uint8_t value = 0;
    const Read result = readOne(buffer_, position, value);
    if (result == Read::Need) return false;
    if (result == Read::End) {
      fail(out);
      return true;
    }
    slot = value;
  }
  buffer_.erase(buffer_.begin(), buffer_.begin() + static_cast<std::ptrdiff_t>(position));
  std::vector<std::uint8_t> checked = chunk;
  checked.push_back(terminator);
  if (zmodemCrc16(checked) != static_cast<std::uint16_t>((crcBytes[0] << 8) | crcBytes[1])) {
    fail(out);
    return true;
  }

  if (state_ == State::FileInfo) {
    std::size_t zero = 0;
    while (zero < chunk.size() && chunk[zero] != 0) ++zero;
    std::string name(chunk.begin(), chunk.begin() + static_cast<std::ptrdiff_t>(zero));
    const std::size_t slash = name.find_last_of("/\\:");
    if (slash != std::string::npos) name.erase(0, slash + 1);
    if (name.size() > MAX_NAME_BYTES) name.resize(MAX_NAME_BYTES);
    name_ = name;
    const std::string rest(chunk.begin() + static_cast<std::ptrdiff_t>(std::min(zero + 1, chunk.size())), chunk.end());
    const unsigned long long size = std::strtoull(rest.c_str(), nullptr, 10);
    if (name_.empty() || size > maxBytes_) {
      fail(out);
      return true;
    }
    const std::vector<std::uint8_t> reply = hexHeader(ZRPOS, 0, true);
    out.insert(out.end(), reply.begin(), reply.end());
    state_ = State::Header;
    return true;
  }

  if (data_.size() + chunk.size() > maxBytes_) {
    fail(out);
    return true;
  }
  data_.insert(data_.end(), chunk.begin(), chunk.end());
  // 每个子包（ZCRCQ 与最后的 ZCRCE）之后软件都有一个应答点：静默约 0.4 秒就回 ZACK
  if (terminator == 'j' || terminator == 'h') {
    ackPending_ = true;
    if (terminator == 'h') state_ = State::Header;
  } else if (terminator == 'k') {
    const std::vector<std::uint8_t> reply = hexHeader(ZACK, static_cast<std::uint32_t>(data_.size()), true);
    out.insert(out.end(), reply.begin(), reply.end());
    state_ = State::Header;
  }
  return true;
}

bool ZmodemReceiver::step(std::vector<std::uint8_t>& out) {
  if (buffer_.empty()) return false;
  switch (state_) {
    case State::WaitZfinXon: {
      const auto xon = std::find(buffer_.begin(), buffer_.end(), 0x11);
      if (xon == buffer_.end()) return false;
      buffer_.erase(buffer_.begin(), xon + 1);
      const std::vector<std::uint8_t> reply = hexHeader(ZFIN, 0, false);
      out.insert(out.end(), reply.begin(), reply.end());
      state_ = State::WaitOO;
      oCount_ = 0;
      return false;
    }
    case State::WaitOO:
      for (const std::uint8_t byte : buffer_) oCount_ = byte == 'O' ? oCount_ + 1 : 0;
      buffer_.clear();
      if (oCount_ >= 2) state_ = State::Done;
      return false;
    case State::FileInfo:
    case State::Data: return stepSubpacket(out);
    case State::Header: return stepHeader(out);
    case State::Done:
    case State::Failed: return false;
  }
  return false;
}

std::vector<std::uint8_t> ZmodemReceiver::feed(std::span<const std::uint8_t> bytes) {
  std::vector<std::uint8_t> out;
  if (finished()) return out;
  buffer_.insert(buffer_.end(), bytes.begin(), bytes.end());
  quietTicks_ = 0;
  silentTicks_ = 0;
  // 不清 ackPending：软件在应答点前会先把下一块第一个字节发出来，
  // 是否真的在等只由“静默约 0.4 秒”判断（tick 里 quietTicks 达标才回）
  while (!finished() && step(out)) {
  }
  return out;
}

std::vector<std::uint8_t> ZmodemReceiver::tick() {
  std::vector<std::uint8_t> out;
  if (finished()) return out;
  ++quietTicks_;
  ++silentTicks_;
  if (silentTicks_ > TIMEOUT_BLOCKS) {
    fail(out);
    return out;
  }
  if (ackPending_ && quietTicks_ >= QUIET_BLOCKS) {
    ackPending_ = false;
    out = hexHeader(ZACK, static_cast<std::uint32_t>(data_.size()), true);
  } else if (eofPending_ && quietTicks_ >= QUIET_BLOCKS) {
    eofPending_ = false;
    out = hexHeader(ZRINIT, 0, true);
    const std::vector<std::uint8_t> second = hexHeader(ZRINIT, 0, true);
    out.insert(out.end(), second.begin(), second.end());
  }
  return out;
}

}  // namespace ember::exchange
