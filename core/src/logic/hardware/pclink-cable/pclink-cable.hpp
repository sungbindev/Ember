/*
 * ------------------------------------------------------------------------
 * 名称：pclink-cable.hpp
 * 说明：PC 通讯电缆：接在学习机并口上的 PC 服务端，把原版 PCLINK 驱动发来的文件调用
 *       落到电脑上的一个共享目录，使学习机多出一个映射到该目录的逻辑盘。
 *       电气层与线协议按原版 PCSVER.EXE 仿真，见 machines/bbg/docs/PC通讯协议.md。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-17
 * 备注：电气层是半字节四线握手：busyN 恒等于学习机数据线 D4 的反相；
 *       D4=1 相位传低半字节、D4=0 相位传高半字节。学习机发送时半字节在 $FF40 的 D0-D3，
 *       本设备发送时半字节经状态线呈现（bit0→error 反相、bit1→select、bit2→paperOut、bit3→ack 反相）。
 *       事务：学习机发 $01+16 字节通道块；本设备处理中可发 $08+页号、$0B+参数+数据（下载）、
 *       $15+参数+收数据（上传）；处理完发 $00+14 字节通道块响应；出错码在通道块 +$0B，
 *       DOS 句柄在 +$0C..+$0D 往返。文件能力经 PcLinkHost 注入，未注入或未设置目录时不应答。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "contracts/hardware/parallel-port.hpp"
#include "contracts/hardware/pclink-host.hpp"

namespace ember::logic::hardware {

/** PC 通讯电缆（并口上的 PC 服务端）。 */
class PcLinkCable final : public contracts::hardware::ParallelPort {
 public:
  /** @param host 共享目录的宿主文件能力，可为空（空时不应答）；必须活到本对象销毁。 */
  explicit PcLinkCable(contracts::hardware::PcLinkHost* host);

  /** 换共享目录的宿主能力（设置目录时）；为空时不应答。 */
  void setHost(contracts::hardware::PcLinkHost* host);
  /** 是否接在端口上：不接时状态线与没有设备相同，收到的数据不理会。 */
  void setConnected(bool connected);

  /* ParallelPort */
  void writeData(std::uint8_t value) override;
  void setStrobeN(bool high) override;
  void setSelectPrinterN(bool high) override;
  void setLineFeedN(bool high) override;
  void setReset(bool high) override;
  [[nodiscard]] bool ack() const override;
  [[nodiscard]] bool paperOut() const override;
  [[nodiscard]] bool select() const override;
  [[nodiscard]] bool error() const override;
  [[nodiscard]] bool busyN() const override;
  void reset() override;
  [[nodiscard]] bool attached() const override { return connected_; }

 private:
  /** 事务里的一个传输步骤：发送一组字节，或接收 count 字节后执行 done。 */
  struct Step {
    bool send{false};
    std::vector<std::uint8_t> data;
    int count{0};
    std::function<void()> done;
  };

  /* 电气层：学习机每次写 $FF40 推进一次。 */
  void onPhase(std::uint8_t value);
  void presentNibble(std::uint8_t nibble);
  void byteComplete(std::uint8_t byte);

  /* 事务引擎：按步骤队列收发。 */
  void enqueueSend(std::vector<std::uint8_t> bytes);
  void enqueueReceive(int count, std::function<void()> done);
  void runNextStep();
  void armSendByte();
  void completeSendByte();
  void completeStep();
  void finishTransaction();

  /* 收到请求与通道块后分发；各文件功能。 */
  void dispatch();
  void respond();
  void sendPage(std::uint8_t page);
  void sendBlock(std::uint16_t address, const std::vector<std::uint8_t>& data);
  void requestUpload(std::uint16_t address, std::uint16_t count, std::function<void()> done);
  [[nodiscard]] std::string nameFromChannel() const;
  [[nodiscard]] std::string pathFromBuffer(std::uint16_t pointer);
  void uploadPath(std::uint16_t pointer, std::function<void()> done);
  void doOpen(bool byPath);
  void doCreate(bool byPath);
  void doRead();
  void doWrite();
  void doSeek();
  void doFind(bool byPath);
  void doFindNext();
  void doDirCommand(std::uint8_t func);
  void doDelete(bool byPath);
  void doRename();
  void doAttribute(bool byPath);
  void doDriveSize();
  void doGetDir();
  void sendFindResult(const contracts::hardware::PcLinkFileInfo& info, std::uint16_t resultAddress);

  contracts::hardware::PcLinkHost* host_;
  bool connected_{false};

  /* 电气状态。 */
  bool d4_{false};
  std::uint8_t outNibble_{0};
  bool sending_{false};
  std::uint8_t sendByte_{0};
  std::uint8_t recvLow_{0};

  /* 事务状态。 */
  std::vector<Step> steps_;
  std::size_t stepIndex_{0};
  std::vector<std::uint8_t> sendQueue_;
  std::size_t sendPos_{0};
  std::vector<std::uint8_t> inbox_;
  int recvRemaining_{0};
  std::array<std::uint8_t, 16> channel_{};
  bool haveRequest_{false};
  std::string cwd_;
  std::vector<std::uint8_t> upload_;
  int findHandle_{-1};
};

}  /* namespace ember::logic::hardware */