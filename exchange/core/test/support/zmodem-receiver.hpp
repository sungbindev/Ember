/*
 * ------------------------------------------------------------------------
 * 名称：zmodem-receiver.hpp
 * 说明：测试用的 ZMODEM 接收方：按标准收一个文件（二进制头与十六进制头、转义、CRC-16 校验）；像上网软件的接收器那样先发 Z 等回显、再发 \r 等 rz\r，收到 ZRQINIT 才送 ZRINIT；用来核对发送方发出的字节。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * ------------------------------------------------------------------------
 */

#pragma once

#include <algorithm>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "transfer/zmodem-sender.hpp"

namespace ember::exchange::test {

class ZmodemReceiver {
 public:
  /** 接收器进入时先送出的 Z（等主机回显）。 */
  static std::vector<std::uint8_t> initialRequest() { return {'Z'}; }

  /** 前导完成后接收器送出的 ZRINIT（十六进制头）。 */
  static std::vector<std::uint8_t> zrinit() {
    std::vector<std::uint8_t> out;
    putHexHeader(out, 1, 0, true);
    return out;
  }

  /** 收到发送方的字节，返回要送回去的字节。 */
  std::vector<std::uint8_t> feed(std::span<const std::uint8_t> bytes) {
    std::vector<std::uint8_t> reply;
    // 两个 O 可以跨批次到达（发送方间隔送，避开机器切换丢字节窗口），按连续计数认
    for (const std::uint8_t byte : bytes) {
      if (!waitingForOO_) break;
      oRun_ = byte == 'O' ? oRun_ + 1 : 0;
      if (oRun_ >= 2) {
        sawOO = true;
        finished = true;
      }
    }
    buffer_.insert(buffer_.end(), bytes.begin(), bytes.end());
    while (step(reply)) {
    }
    return reply;
  }

  std::vector<std::uint8_t> file;
  std::string name;
  std::size_t declaredSize{0};
  bool crcError{false};
  bool finished{false};
  bool sawOO{false};
  /** 非 0 时，第一次收到文件结束就丢掉这个位置之后的内容并要求从这里重发。 */
  std::size_t rewindTo{0};
  bool rewound{false};

 private:
  static constexpr std::uint8_t ZDLE = 0x18;

  enum class Mode { Header, FileInfo, Data };
  enum class Read { Need, Byte, End };

  static void putHex(std::vector<std::uint8_t>& out, std::uint8_t byte) {
    static const char digits[] = "0123456789abcdef";
    out.push_back(static_cast<std::uint8_t>(digits[byte >> 4]));
    out.push_back(static_cast<std::uint8_t>(digits[byte & 15]));
  }

  static void putHexHeader(std::vector<std::uint8_t>& out, int type, std::uint32_t argument, bool xon) {
    const std::uint8_t body[5] = {static_cast<std::uint8_t>(type), static_cast<std::uint8_t>(argument), static_cast<std::uint8_t>(argument >> 8), static_cast<std::uint8_t>(argument >> 16), static_cast<std::uint8_t>(argument >> 24)};
    out.insert(out.end(), {'*', '*', ZDLE, 'B'});
    for (const std::uint8_t byte : body) putHex(out, byte);
    const std::uint16_t crc = zmodemCrc16(body);
    putHex(out, static_cast<std::uint8_t>(crc >> 8));
    putHex(out, static_cast<std::uint8_t>(crc));
    out.push_back('\r');
    out.push_back('\n');
    if (xon) out.push_back(0x11);
  }

  /** 读一个逻辑字节：ZDLE 加字符是转义（h i j k 是子包结束符）。 */
  Read readOne(std::size_t& position, std::uint8_t& value) const {
    if (position >= buffer_.size()) return Read::Need;
    if (buffer_[position] != ZDLE) {
      value = buffer_[position++];
      return Read::Byte;
    }
    if (position + 1 >= buffer_.size()) return Read::Need;
    const std::uint8_t c = buffer_[position + 1];
    position += 2;
    if (c == 'h' || c == 'i' || c == 'j' || c == 'k') {
      value = c;
      return Read::End;
    }
    value = static_cast<std::uint8_t>(c ^ 0x40);
    return Read::Byte;
  }

  bool step(std::vector<std::uint8_t>& reply) {
    if (preamble_ < 2) return stepPreamble(reply);
    if (mode_ == Mode::Header) return stepHeader(reply);
    return stepSubpacket(reply);
  }

  /** 前导：等 Z 的回显后发 \r，等 rz\r 后进入正常收头。 */
  bool stepPreamble(std::vector<std::uint8_t>& reply) {
    if (preamble_ == 0) {
      const auto at = std::find(buffer_.begin(), buffer_.end(), static_cast<std::uint8_t>('Z'));
      if (at == buffer_.end()) {
        buffer_.clear();
        return false;
      }
      buffer_.erase(buffer_.begin(), at + 1);
      reply.push_back('\r');
      preamble_ = 1;
      return true;
    }
    if (buffer_.size() < 3) return false;
    if (buffer_[0] == 'r' && buffer_[1] == 'z' && buffer_[2] == '\r') {
      buffer_.erase(buffer_.begin(), buffer_.begin() + 3);
      preamble_ = 2;
      return true;
    }
    buffer_.erase(buffer_.begin());
    return true;
  }

  bool stepHeader(std::vector<std::uint8_t>& reply) {
    std::size_t start = 0;
    while (start < buffer_.size() && buffer_[start] != '*') ++start;
    if (start >= buffer_.size()) {
      buffer_.clear();
      return false;
    }
    buffer_.erase(buffer_.begin(), buffer_.begin() + static_cast<std::ptrdiff_t>(start));
    if (buffer_.size() < 4) return false;
    if (buffer_[1] == ZDLE && buffer_[2] == 'A') {
      std::size_t position = 3;
      std::uint8_t header[7] = {};
      for (std::uint8_t& slot : header) {
        std::uint8_t value = 0;
        const Read result = readOne(position, value);
        if (result == Read::Need) return false;
        slot = value;
      }
      buffer_.erase(buffer_.begin(), buffer_.begin() + static_cast<std::ptrdiff_t>(position));
      if (zmodemCrc16(std::span<const std::uint8_t>(header, 5)) != static_cast<std::uint16_t>((header[5] << 8) | header[6])) crcError = true;
      const std::uint32_t argument = static_cast<std::uint32_t>(header[1]) | (static_cast<std::uint32_t>(header[2]) << 8) | (static_cast<std::uint32_t>(header[3]) << 16) | (static_cast<std::uint32_t>(header[4]) << 24);
      if (header[0] == 4) {
        mode_ = Mode::FileInfo;
        block_.clear();
      } else if (header[0] == 10) {
        mode_ = Mode::Data;
        block_.clear();
        if (argument != file.size()) crcError = true;
      } else if (header[0] == 11) {
        if (argument != file.size()) crcError = true;
        if (rewindTo != 0 && !rewound) {
          rewound = true;
          file.resize(rewindTo);
          putHexHeader(reply, 9, static_cast<std::uint32_t>(rewindTo), true);
        } else {
          putHexHeader(reply, 1, 0, true);
        }
      }
      return true;
    }
    if (buffer_[1] == '*' && buffer_[2] == ZDLE && buffer_[3] == 'B') {
      if (buffer_.size() < 4 + 14) return false;
      int digits[14];
      for (int index = 0; index < 14; ++index) {
        const std::uint8_t c = buffer_[4 + static_cast<std::size_t>(index)];
        digits[index] = c >= 'a' ? c - 'a' + 10 : (c >= 'A' ? c - 'A' + 10 : c - '0');
      }
      std::uint8_t header[7] = {};
      for (int index = 0; index < 7; ++index) header[index] = static_cast<std::uint8_t>(digits[index * 2] * 16 + digits[index * 2 + 1]);
      buffer_.erase(buffer_.begin(), buffer_.begin() + 4 + 14);
      if (zmodemCrc16(std::span<const std::uint8_t>(header, 5)) != static_cast<std::uint16_t>((header[5] << 8) | header[6])) crcError = true;
      if (header[0] == 0) putHexHeader(reply, 1, 0, true);
      if (header[0] == 8) {
        putHexHeader(reply, 8, 0, false);
        waitingForOO_ = true;
      }
      return true;
    }
    buffer_.erase(buffer_.begin());
    return true;
  }

  bool stepSubpacket(std::vector<std::uint8_t>& reply) {
    std::size_t position = 0;
    std::vector<std::uint8_t> data;
    std::uint8_t terminator = 0;
    for (;;) {
      std::uint8_t value = 0;
      const Read result = readOne(position, value);
      if (result == Read::Need) return false;
      if (result == Read::End) {
        terminator = value;
        break;
      }
      data.push_back(value);
    }
    std::uint8_t crcBytes[2] = {};
    for (std::uint8_t& slot : crcBytes) {
      std::uint8_t value = 0;
      if (readOne(position, value) != Read::Byte) return false;
      slot = value;
    }
    buffer_.erase(buffer_.begin(), buffer_.begin() + static_cast<std::ptrdiff_t>(position));
    std::vector<std::uint8_t> checked = data;
    checked.push_back(terminator);
    if (zmodemCrc16(checked) != static_cast<std::uint16_t>((crcBytes[0] << 8) | crcBytes[1])) crcError = true;
    if (mode_ == Mode::FileInfo) {
      std::size_t zero = 0;
      while (zero < data.size() && data[zero] != 0) ++zero;
      name.assign(data.begin(), data.begin() + static_cast<std::ptrdiff_t>(zero));
      declaredSize = std::stoul(std::string(data.begin() + static_cast<std::ptrdiff_t>(zero) + 1, data.end()));
      putHexHeader(reply, 9, 0, true);
      mode_ = Mode::Header;
    } else {
      file.insert(file.end(), data.begin(), data.end());
      if (terminator == 'h' || terminator == 'k') mode_ = Mode::Header;
    }
    return true;
  }

 private:
  std::vector<std::uint8_t> buffer_;
  std::vector<std::uint8_t> block_;
  Mode mode_{Mode::Header};
  bool waitingForOO_{false};
  unsigned oRun_{0};
  int preamble_{0};
};

}  // namespace ember::exchange::test
