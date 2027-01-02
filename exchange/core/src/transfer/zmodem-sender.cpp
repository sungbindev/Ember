/*
 * ------------------------------------------------------------------------
 * 名称：zmodem-sender.cpp
 * 说明：ZMODEM 发送方的实现，见 zmodem-sender.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * ------------------------------------------------------------------------
 */

#include "transfer/zmodem-sender.hpp"

#include <algorithm>

namespace ember::exchange {

namespace {

constexpr std::uint8_t ZDLE = 0x18;
constexpr std::uint8_t XON = 0x11;
constexpr int ZRQINIT = 0;
constexpr int ZRINIT = 1;
constexpr int ZABORT = 7;
constexpr int ZFIN = 8;
constexpr int ZRPOS = 9;
constexpr int ZDATA = 10;
constexpr int ZEOF = 11;
constexpr int ZFERR = 12;
constexpr int ZFILE = 4;
constexpr int ZSKIP = 5;
constexpr int ZNAK = 6;
constexpr std::uint8_t ZCRCE = 'h';
constexpr std::uint8_t ZCRCG = 'i';
constexpr std::size_t BLOCK_SIZE = 1024;
constexpr std::size_t MAX_BACKLOG = 512;
/** 接收器 30 秒没有任何字节就放弃（每块 20 毫秒）。 */
constexpr unsigned SILENT_LIMIT_BLOCKS = 1500;
/** 一直等不到 ZRINIT 时每 3 秒发一次 ZRQINIT。 */
constexpr unsigned REQUEST_INTERVAL_BLOCKS = 150;
/** 收尾两个 O 之间、以及收到 ZFIN 到第一个 O 的间隔（每块 20 毫秒）：
    避开机器发完 ZFIN 回应后发送到接收的切换丢字节窗口。 */
constexpr unsigned OO_GAP_BLOCKS = 3;

std::uint16_t crcStep(std::uint16_t crc, std::uint8_t byte) {
  crc = static_cast<std::uint16_t>(crc ^ (byte << 8));
  for (int bit = 0; bit < 8; ++bit) crc = static_cast<std::uint16_t>((crc & 0x8000) != 0 ? (crc << 1) ^ 0x1021 : crc << 1);
  return crc;
}

void putEscaped(std::vector<std::uint8_t>& out, std::uint8_t byte) {
  switch (byte) {
    case 0x18:
    case 0x10:
    case 0x11:
    case 0x13:
    case 0x90:
    case 0x91:
    case 0x93:
    case 0x0D:
      out.push_back(ZDLE);
      out.push_back(static_cast<std::uint8_t>(byte ^ 0x40));
      break;
    default:
      out.push_back(byte);
  }
}

void putHex(std::vector<std::uint8_t>& out, std::uint8_t byte) {
  static const char digits[] = "0123456789abcdef";
  out.push_back(static_cast<std::uint8_t>(digits[byte >> 4]));
  out.push_back(static_cast<std::uint8_t>(digits[byte & 15]));
}

/** 十六进制头：`**` ZDLE `B`，类型与 4 个字节、CRC，再接 \r\n，除 ZFIN 外接 XON。 */
void putHexHeader(std::vector<std::uint8_t>& out, int type, std::uint32_t argument) {
  const std::uint8_t body[5] = {static_cast<std::uint8_t>(type), static_cast<std::uint8_t>(argument), static_cast<std::uint8_t>(argument >> 8), static_cast<std::uint8_t>(argument >> 16), static_cast<std::uint8_t>(argument >> 24)};
  out.insert(out.end(), {'*', '*', ZDLE, 'B'});
  for (const std::uint8_t byte : body) putHex(out, byte);
  const std::uint16_t crc = zmodemCrc16(body);
  putHex(out, static_cast<std::uint8_t>(crc >> 8));
  putHex(out, static_cast<std::uint8_t>(crc));
  out.push_back('\r');
  out.push_back('\n');
  if (type != ZFIN) out.push_back(XON);
}

/** 二进制头（CRC-16）：`*` ZDLE `A`，类型与 4 个字节、CRC，都经转义。 */
void putBinaryHeader(std::vector<std::uint8_t>& out, int type, const std::uint8_t (&argument)[4]) {
  const std::uint8_t body[5] = {static_cast<std::uint8_t>(type), argument[0], argument[1], argument[2], argument[3]};
  out.insert(out.end(), {'*', ZDLE, 'A'});
  for (const std::uint8_t byte : body) putEscaped(out, byte);
  const std::uint16_t crc = zmodemCrc16(body);
  putEscaped(out, static_cast<std::uint8_t>(crc >> 8));
  putEscaped(out, static_cast<std::uint8_t>(crc));
}

/** 数据子包：转义的数据，ZDLE 与结束符，再接转义的 CRC（数据加结束符）。 */
void putSubpacket(std::vector<std::uint8_t>& out, std::span<const std::uint8_t> data, std::uint8_t terminator) {
  std::uint16_t crc = 0;
  for (const std::uint8_t byte : data) {
    putEscaped(out, byte);
    crc = crcStep(crc, byte);
  }
  out.push_back(ZDLE);
  out.push_back(terminator);
  crc = crcStep(crc, terminator);
  putEscaped(out, static_cast<std::uint8_t>(crc >> 8));
  putEscaped(out, static_cast<std::uint8_t>(crc));
}

int hexValue(std::uint8_t c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

}  // namespace

std::uint16_t zmodemCrc16(std::span<const std::uint8_t> bytes) {
  std::uint16_t crc = 0;
  for (const std::uint8_t byte : bytes) crc = crcStep(crc, byte);
  return crc;
}

ZmodemSender::ZmodemSender(std::string fileName, std::vector<std::uint8_t> data) : name_(std::move(fileName)), data_(std::move(data)) {}

ZmodemSender ZmodemSender::aborting() {
  ZmodemSender sender;
  sender.abortOnly_ = true;
  return sender;
}

void ZmodemSender::fail(std::vector<std::uint8_t>& out) {
  out.insert(out.end(), 8, ZDLE);
  out.insert(out.end(), 8, 0x08);
  state_ = State::Failed;
}

void ZmodemSender::beginFile(std::vector<std::uint8_t>& out) {
  const std::uint8_t flags[4] = {0, 0, 0, 1};
  putBinaryHeader(out, ZFILE, flags);
  const std::string size = std::to_string(data_.size());
  std::vector<std::uint8_t> info(name_.begin(), name_.end());
  info.push_back(0);
  const std::string rest = size + " 6452466004 0 0 1 " + size;
  info.insert(info.end(), rest.begin(), rest.end());
  info.push_back(0);
  putSubpacket(out, info, 'k');
  out.push_back(XON);
  state_ = State::WaitPos;
}

void ZmodemSender::handleHeader(int type, std::uint32_t position, std::vector<std::uint8_t>& out) {
  if (abortOnly_) {
    if (type == ZRINIT || type == ZRQINIT) fail(out);
    return;
  }
  if (type == ZABORT || type == ZFERR || type == ZSKIP) {
    fail(out);
    return;
  }
  switch (state_) {
    case State::WaitInit:
      if (type == ZRINIT) beginFile(out);
      break;
    case State::WaitPos:
      if (type == ZRPOS) {
        position_ = std::min<std::size_t>(position, data_.size());
        headerSent_ = false;
        state_ = State::Sending;
      } else if (type == ZRINIT) {
        beginFile(out);
      }
      break;
    case State::Sending:
    case State::WaitEndInit:
      if (type == ZRPOS) {
        position_ = std::min<std::size_t>(position, data_.size());
        headerSent_ = false;
        state_ = State::Sending;
      } else if (type == ZNAK) {
        headerSent_ = false;
        state_ = State::Sending;
      } else if (type == ZRINIT && state_ == State::WaitEndInit) {
        putHexHeader(out, ZFIN, 0);
        state_ = State::WaitFin;
      }
      break;
    case State::WaitFin:
      if (type == ZFIN) {
        // 两个 O 间隔送：机器刚发完 ZFIN 回应，发送到接收的切换窗口会丢字节，
        // 连发 OO 丢第一个时接收器把第二个当第一个、再死等第二个（无超时）
        ooBlocks_ = 0;
        state_ = State::OoGap1;
      }
      break;
    case State::Done:
    case State::Failed:
      break;
  }
}

std::vector<std::uint8_t> ZmodemSender::feed(std::span<const std::uint8_t> bytes) {
  std::vector<std::uint8_t> out;
  if (finished()) return out;
  silentBlocks_ = 0;
  received_.insert(received_.end(), bytes.begin(), bytes.end());
  // 连续 5 个 CAN 是接收器要求放弃（前导阶段也要认）
  std::size_t canRun = 0;
  for (const std::uint8_t byte : received_) {
    canRun = byte == ZDLE ? canRun + 1 : 0;
    if (canRun >= 5) {
      state_ = State::Failed;
      received_.clear();
      return out;
    }
  }
  // 前导（软件接收器 $CCD7 起）：先发 Z 等回显，再发 \r 等 rz\r，之后才读 ZRQINIT 头。
  if (state_ == State::WaitZ) {
    const auto at = std::find(received_.begin(), received_.end(), static_cast<std::uint8_t>('Z'));
    if (at == received_.end()) {
      if (received_.size() > 4) received_.erase(received_.begin(), received_.end() - 4);
      return out;
    }
    received_.erase(received_.begin(), at + 1);
    out.push_back('Z');
    state_ = State::WaitCr;
  }
  if (state_ == State::WaitCr) {
    const auto at = std::find(received_.begin(), received_.end(), static_cast<std::uint8_t>('\r'));
    if (at == received_.end()) {
      if (received_.size() > 4) received_.erase(received_.begin(), received_.end() - 4);
      return out;
    }
    received_.erase(received_.begin(), at + 1);
    out.insert(out.end(), {'r', 'z', '\r'});
    putHexHeader(out, ZRQINIT, 0);
    state_ = State::WaitInit;
  }
  for (;;) {
    // 连续 5 个 CAN 是接收器要求放弃（十六进制头里只有 1 个 ZDLE）
    std::size_t canRun = 0;
    for (const std::uint8_t byte : received_) {
      canRun = byte == ZDLE ? canRun + 1 : 0;
      if (canRun >= 5) {
        state_ = State::Failed;
        received_.clear();
        return out;
      }
    }
    // 找十六进制头：* * ZDLE B 加 14 个十六进制数字
    std::size_t start = 0;
    bool found = false;
    for (; start + 4 <= received_.size(); ++start) {
      if (received_[start] == '*' && received_[start + 1] == '*' && received_[start + 2] == ZDLE && received_[start + 3] == 'B') {
        found = true;
        break;
      }
    }
    if (!found) {
      // 只留可能是头开头的最后 3 个字节
      if (received_.size() > 3) received_.erase(received_.begin(), received_.end() - 3);
      return out;
    }
    if (received_.size() < start + 4 + 14) {
      received_.erase(received_.begin(), received_.begin() + static_cast<std::ptrdiff_t>(start));
      return out;
    }
    std::uint8_t digits[7] = {};
    bool valid = true;
    for (int index = 0; index < 7 && valid; ++index) {
      const int high = hexValue(received_[start + 4 + static_cast<std::size_t>(index) * 2]);
      const int low = hexValue(received_[start + 5 + static_cast<std::size_t>(index) * 2]);
      if (high < 0 || low < 0) valid = false;
      else digits[index] = static_cast<std::uint8_t>(high * 16 + low);
    }
    received_.erase(received_.begin(), received_.begin() + static_cast<std::ptrdiff_t>(start + 4 + 14));
    if (!valid) continue;
    const std::uint16_t crc = zmodemCrc16(std::span<const std::uint8_t>(digits, 5));
    if (crc != static_cast<std::uint16_t>((digits[5] << 8) | digits[6])) continue;
    const std::uint32_t position = static_cast<std::uint32_t>(digits[1]) | (static_cast<std::uint32_t>(digits[2]) << 8) | (static_cast<std::uint32_t>(digits[3]) << 16) | (static_cast<std::uint32_t>(digits[4]) << 24);
    handleHeader(digits[0], position, out);
    if (finished()) return out;
  }
}

std::vector<std::uint8_t> ZmodemSender::produce(std::size_t backlog) {
  std::vector<std::uint8_t> out;
  if (finished()) return out;
  if (++silentBlocks_ >= SILENT_LIMIT_BLOCKS) {
    fail(out);
    return out;
  }
  if (state_ == State::OoGap1 || state_ == State::OoGap2) {
    if (++ooBlocks_ >= OO_GAP_BLOCKS) {
      out.push_back('O');
      ooBlocks_ = 0;
      state_ = state_ == State::OoGap1 ? State::OoGap2 : State::Done;
    }
    return out;
  }
  if (state_ == State::WaitInit && !abortOnly_ && silentBlocks_ % REQUEST_INTERVAL_BLOCKS == 0) putHexHeader(out, ZRQINIT, 0);
  if (state_ != State::Sending || backlog > MAX_BACKLOG) return out;
  if (!headerSent_) {
    const std::uint8_t where[4] = {static_cast<std::uint8_t>(position_), static_cast<std::uint8_t>(position_ >> 8), static_cast<std::uint8_t>(position_ >> 16), static_cast<std::uint8_t>(position_ >> 24)};
    putBinaryHeader(out, ZDATA, where);
    headerSent_ = true;
  }
  const std::size_t count = std::min(BLOCK_SIZE, data_.size() - position_);
  const bool last = position_ + count >= data_.size();
  putSubpacket(out, std::span<const std::uint8_t>(data_.data() + position_, count), last ? ZCRCE : ZCRCG);
  position_ += count;
  if (last) {
    const std::uint8_t end[4] = {static_cast<std::uint8_t>(data_.size()), static_cast<std::uint8_t>(data_.size() >> 8), static_cast<std::uint8_t>(data_.size() >> 16), static_cast<std::uint8_t>(data_.size() >> 24)};
    // 软件的接收器只读 10 个字节的 ZEOF 二进制头就送 ZRINIT、接着读 ZFIN 到 LF，后面不能接 \r\n\x11。
    putBinaryHeader(out, ZEOF, end);
    state_ = State::WaitEndInit;
    silentBlocks_ = 0;
  }
  return out;
}

}  // namespace ember::exchange
