/*
 * ------------------------------------------------------------------------
 * 名称：zmodem-sender.hpp
 * 说明：ZMODEM 发送方（CRC-16）：把一个文件发给上网软件里的接收器；也能在没有文件可发时让接收器干净地中止。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：流程按 machines/yuxing/README.md 第 4.6 节：接收器进入后先发 Z（我们回显 Z），再发 \r（我们回 rz\r 并送 ZRQINIT），接收器回 ZRINIT，
 *       我们回 ZFILE（名字、大小），接收器回 ZRPOS，我们送 ZDATA 加若干 1024 字节的子包（最后一个用 ZCRCE）
 *       和 ZEOF，接收器再回 ZRINIT，我们送 ZFIN，接收器回 ZFIN，我们送 OO；十六进制头在 CRC 之后接 \r\n，除 ZFIN 外再接 XON（0x11）；
 *       数据里的 0x18、0x10、0x11、0x13、0x90、0x91、0x93、0x0D 用 ZDLE（0x18）加（字节 ^ 0x40）转义；
 *       状态机只处理字节，不碰线路与时钟：feed 收接收器发来的字节，produce 每 20 毫秒调用一次并给出还要送的字节，
 *       对方一直没有应答（30 秒）或要求放弃时以失败结束，失败时送 8 个 CAN 加 8 个退格让接收器退出。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace ember::exchange {

/** CRC-16/XMODEM（多项式 0x1021，初值 0）。 */
[[nodiscard]] std::uint16_t zmodemCrc16(std::span<const std::uint8_t> bytes);

/** ZMODEM 发送方。 */
class ZmodemSender {
 public:
  /** 发送一个文件。 */
  ZmodemSender(std::string fileName, std::vector<std::uint8_t> data);
  /** 没有文件可发：接收器一开口就让它中止（失败结束）。 */
  static ZmodemSender aborting();

  /** 收到接收器发来的字节，返回要立刻送回的字节。 */
  [[nodiscard]] std::vector<std::uint8_t> feed(std::span<const std::uint8_t> bytes);
  /**
   * 每 20 毫秒调用一次，返回要送的字节：发送数据时每次最多给一个子包，
   * backlog 是线路上还没送完的字节数，超过 512 就不再给，避免对方取消后还有一大堆数据排着队。
   */
  [[nodiscard]] std::vector<std::uint8_t> produce(std::size_t backlog);

  [[nodiscard]] bool finished() const { return state_ == State::Done || state_ == State::Failed; }
  [[nodiscard]] bool succeeded() const { return state_ == State::Done; }

 private:
  enum class State { WaitZ, WaitCr, WaitInit, WaitPos, Sending, WaitEndInit, WaitFin, OoGap1, OoGap2, Done, Failed };

  ZmodemSender() = default;
  void fail(std::vector<std::uint8_t>& out);
  void beginFile(std::vector<std::uint8_t>& out);
  void handleHeader(int type, std::uint32_t position, std::vector<std::uint8_t>& out);

  State state_{State::WaitZ};
  std::string name_;
  std::vector<std::uint8_t> data_;
  bool abortOnly_{false};
  std::size_t position_{0};
  bool headerSent_{false};
  std::vector<std::uint8_t> received_;
  unsigned silentBlocks_{0};
  unsigned ooBlocks_{0};
};

}  // namespace ember::exchange
