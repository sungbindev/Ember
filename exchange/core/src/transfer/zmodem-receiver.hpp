/*
 * ------------------------------------------------------------------------
 * 名称：zmodem-receiver.hpp
 * 说明：ZMODEM 接收方（CRC-16）：收上网软件上载的文件（邮件与论坛的附件）。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：流程按 machines/yuxing/README.md 第 4.6 节：软件发 Z 与回车，主机回十六进制 ZRINIT；软件发 ZFILE（二进制头加“文件名 0 大小 ...”子包，ZCRCW 结尾），主机回 ZRPOS 0；
 *       软件发 ZDATA 与若干 1024 字节子包（ZCRCQ 结尾，最后一个 ZCRCE）。按反汇编，每个子包与 ZEOF 之后都有应答点（第一个子包的被跳过），
 *       软件在应答点会先把下一块第一个字节发出来再停；主机只看“静默约 0.4 秒”就回一个 ZACK（ZCRCQ 与 ZCRCE 都回），发送方还在发就不回；
 *       ZEOF 之后主机静默等待，连发两个 ZRINIT（只发一个软件会卡在收尾例程）；软件发 ZFIN，主机回同一个 ZFIN 头（不带 XON）；软件发 OO，传输结束；
 *       二进制头与数据里的 0x18 转义（ZDLE 加字节 ^ 0x40）、每个头与子包的 CRC 都检查，不对时回 ZFERR 并放弃；文件超过上限、30 秒没有字节也放弃；
 *       状态机只处理字节，不碰线路与时钟：feed 收软件发来的字节，tick 每 20 毫秒调用一次。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace ember::exchange {

/** ZMODEM 接收方。 */
class ZmodemReceiver {
 public:
  /** @param maxBytes 文件大小上限，超过时放弃。 */
  explicit ZmodemReceiver(std::size_t maxBytes);

  /** 软件发来 Z 加回车之后调用：返回要送的 ZRINIT；之后的字节都交给 feed。 */
  [[nodiscard]] std::vector<std::uint8_t> start();
  [[nodiscard]] bool started() const { return started_; }

  /** 收到软件发来的字节，返回要立刻送回的字节。 */
  [[nodiscard]] std::vector<std::uint8_t> feed(std::span<const std::uint8_t> bytes);
  /** 每 20 毫秒调用一次，返回要送的字节（ZACK、ZRINIT）。 */
  [[nodiscard]] std::vector<std::uint8_t> tick();

  /** 已经收到 OO（成功）或放弃（失败）。 */
  [[nodiscard]] bool finished() const { return state_ == State::Done || state_ == State::Failed; }
  [[nodiscard]] bool succeeded() const { return state_ == State::Done; }

  [[nodiscard]] const std::string& name() const { return name_; }
  [[nodiscard]] const std::vector<std::uint8_t>& data() const { return data_; }

 private:
  enum class State { Header, FileInfo, Data, WaitZfinXon, WaitOO, Done, Failed };

  void fail(std::vector<std::uint8_t>& out);
  /** 处理缓冲里能处理的内容；返回 false 表示还要更多字节。 */
  bool step(std::vector<std::uint8_t>& out);
  bool stepHeader(std::vector<std::uint8_t>& out);
  bool stepSubpacket(std::vector<std::uint8_t>& out);
  void onHeader(int type, std::uint32_t argument, std::vector<std::uint8_t>& out);

  std::size_t maxBytes_;
  bool started_{false};
  State state_{State::Header};
  std::vector<std::uint8_t> buffer_;
  std::string name_;
  std::vector<std::uint8_t> data_;
  bool ackPending_{false};
  bool eofPending_{false};
  unsigned quietTicks_{0};
  unsigned silentTicks_{0};
  unsigned oCount_{0};
};

}  // namespace ember::exchange
