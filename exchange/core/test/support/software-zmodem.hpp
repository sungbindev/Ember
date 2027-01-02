/*
 * ------------------------------------------------------------------------
 * 名称：software-zmodem.hpp
 * 说明：测试用的“上网软件的上载发送器”：按 machines/yuxing/README.md 第 4.6 节生成软件上载文件时的字节流（二进制头、转义、ZCRCQ 子包与应答点、ZEOF、ZFIN、OO），用来核对主机的接收器。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * ------------------------------------------------------------------------
 */

#pragma once

#include <algorithm>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "transfer/zmodem-sender.hpp"

namespace ember::exchange::test {

namespace software {

constexpr std::uint8_t ZDLE = 0x18;

inline void putEscaped(std::vector<std::uint8_t>& out, std::uint8_t byte) {
  switch (byte) {
    case 0x0D:
    case 0x10:
    case 0x11:
    case 0x13:
    case 0x18:
    case 0x90:
    case 0x91:
    case 0x93:
      out.push_back(ZDLE);
      out.push_back(static_cast<std::uint8_t>(byte ^ 0x40));
      break;
    default: out.push_back(byte);
  }
}

/** 二进制头：* ZDLE A，类型、4 个位置字节、CRC-16，都转义。 */
inline std::vector<std::uint8_t> binaryHeader(int type, std::uint32_t argument) {
  const std::uint8_t body[5] = {static_cast<std::uint8_t>(type), static_cast<std::uint8_t>(argument), static_cast<std::uint8_t>(argument >> 8), static_cast<std::uint8_t>(argument >> 16), static_cast<std::uint8_t>(argument >> 24)};
  std::vector<std::uint8_t> out = {'*', ZDLE, 'A'};
  for (const std::uint8_t byte : body) putEscaped(out, byte);
  const std::uint16_t crc = zmodemCrc16(body);
  putEscaped(out, static_cast<std::uint8_t>(crc >> 8));
  putEscaped(out, static_cast<std::uint8_t>(crc));
  return out;
}

/** 数据子包：转义的数据、ZDLE 加结束符、转义的 CRC（含结束符）。 */
inline std::vector<std::uint8_t> subpacket(const std::vector<std::uint8_t>& data, char terminator) {
  std::vector<std::uint8_t> out;
  for (const std::uint8_t byte : data) putEscaped(out, byte);
  out.push_back(ZDLE);
  out.push_back(static_cast<std::uint8_t>(terminator));
  std::vector<std::uint8_t> checked = data;
  checked.push_back(static_cast<std::uint8_t>(terminator));
  const std::uint16_t crc = zmodemCrc16(checked);
  putEscaped(out, static_cast<std::uint8_t>(crc >> 8));
  putEscaped(out, static_cast<std::uint8_t>(crc));
  return out;
}

inline std::vector<std::uint8_t> zfin() {
  const std::string text = "**\x18" "B0800000000022d\r\n\x11";
  return std::vector<std::uint8_t>(text.begin(), text.end());
}

/** 一次上载里软件依次送出的字节组；waitsForReply 为真表示送完之后软件停下等主机的头（应答点）。 */
struct Step {
  std::vector<std::uint8_t> bytes;
  bool waitsForReply{false};
  /** 这一步之后主机要回的头数（ZRPOS、ZACK 一个，ZEOF 之后两个 ZRINIT，ZFIN 一个）。 */
  int expectedHeaders{0};
};

/** 软件上载 name 的字节流。应答点按反汇编（zmodem.s 的发送_flush 循环）：每个子包与 ZEOF 之后都有一个检查点，
    但第一个子包的检查点被跳过；发送方在检查点处会先把下一块的第一个字节发出去再停下等头。
    所以第 2..N 个子包之后各停一次（等 ZACK），ZEOF 之后再停一次（等两个 ZRINIT）。 */
inline std::vector<Step> uploadSteps(const std::string& name, const std::vector<std::uint8_t>& data) {
  std::vector<Step> steps;
  std::vector<std::uint8_t> info(name.begin(), name.end());
  info.push_back(0);
  const std::string rest = std::to_string(data.size()) + " 6452466004 0 0 1 " + std::to_string(data.size());
  info.insert(info.end(), rest.begin(), rest.end());
  info.push_back(0);
  Step file;
  file.bytes = binaryHeader(4, 1);
  const std::vector<std::uint8_t> infoPacket = subpacket(info, 'k');
  file.bytes.insert(file.bytes.end(), infoPacket.begin(), infoPacket.end());
  file.bytes.push_back(0x11);
  file.waitsForReply = true;
  file.expectedHeaders = 1;
  steps.push_back(std::move(file));

  // 各数据子包（最后一个 ZCRCE，其余 ZCRCQ）与 ZEOF
  std::vector<std::vector<std::uint8_t>> packets;
  for (std::size_t offset = 0; offset < data.size() || packets.empty();) {
    const std::size_t length = std::min<std::size_t>(1024, data.size() - offset);
    const bool last = offset + length >= data.size();
    const std::vector<std::uint8_t> chunk(data.begin() + static_cast<std::ptrdiff_t>(offset), data.begin() + static_cast<std::ptrdiff_t>(offset + length));
    packets.push_back(subpacket(chunk, last ? 'h' : 'j'));
    offset += length;
    if (last) break;
  }
  const std::size_t n = packets.size();
  const std::vector<std::uint8_t> eof = binaryHeader(11, static_cast<std::uint32_t>(data.size()));

  Step current;
  current.bytes = binaryHeader(10, 0);
  for (std::size_t j = 0; j <= n; ++j) {
    const std::vector<std::uint8_t>& piece = j < n ? packets[j] : eof;
    // 上一块（j-1）有检查点时，它的第一个字节已在上一应答点发出
    const std::size_t start = j >= 2 ? 1 : 0;
    current.bytes.insert(current.bytes.end(), piece.begin() + static_cast<std::ptrdiff_t>(start), piece.end());
    if (j >= 1) {
      // 检查点：先发下一块第一个字节再停
      std::uint8_t nextFirst = 0x00;
      if (j < n) nextFirst = (j + 1 < n ? packets[j + 1][0] : eof[0]);
      current.bytes.push_back(nextFirst);
      current.waitsForReply = true;
      current.expectedHeaders = j == n ? 2 : 1;
      steps.push_back(std::move(current));
      current = Step{};
    }
  }
  Step finish;
  finish.bytes = zfin();
  finish.waitsForReply = true;
  finish.expectedHeaders = 1;
  steps.push_back(std::move(finish));
  Step done;
  done.bytes = {'O', 'O'};
  steps.push_back(std::move(done));
  return steps;
}

/** 在回复字节里数十六进制头（以 **ZDLE B 开头）。 */
inline int countHexHeaders(const std::vector<std::uint8_t>& bytes) {
  int count = 0;
  for (std::size_t index = 0; index + 3 < bytes.size(); ++index) {
    if (bytes[index] == '*' && bytes[index + 1] == '*' && bytes[index + 2] == ZDLE && bytes[index + 3] == 'B') ++count;
  }
  return count;
}

/**
 * 跑完整个上载：send 把字节交给主机并返回主机立刻送回的字节，idle 推进一个 20 毫秒的块并返回主机送回的字节。
 * 返回所有主机回复的字节；停在应答点时一直推进到收齐 expectedHeaders 个头（最多 100 块）。
 */
inline std::vector<std::uint8_t> runUpload(const std::vector<Step>& steps, const std::function<std::vector<std::uint8_t>(const std::vector<std::uint8_t>&)>& send, const std::function<std::vector<std::uint8_t>()>& idle) {
  std::vector<std::uint8_t> all;
  for (const Step& step : steps) {
    std::vector<std::uint8_t> reply = send(step.bytes);
    for (int block = 0; step.waitsForReply && countHexHeaders(reply) < step.expectedHeaders && block < 100; ++block) {
      const std::vector<std::uint8_t> more = idle();
      reply.insert(reply.end(), more.begin(), more.end());
    }
    all.insert(all.end(), reply.begin(), reply.end());
  }
  return all;
}

}  // namespace software

}  // namespace ember::exchange::test
