/*
 * ------------------------------------------------------------------------
 * 名称：pclink-cable.cpp
 * 说明：PC 通讯电缆的实现：半字节四线握手的电气层、事务收发引擎，
 *       以及把 BBG 文件调用落到共享目录的各功能处理（按原版 PCSVER.EXE 的行为）。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-17
 * 备注：线协议与通道块布局见 machines/bbg/docs/PC通讯协议.md；
 *       事务用步骤队列驱动，每个步骤发送一组字节或接收若干字节，收齐后执行后续动作。
 * ------------------------------------------------------------------------
 */

#include "logic/hardware/pclink-cable/pclink-cable.hpp"

#include <algorithm>
#include <cstring>

namespace ember::logic::hardware {

namespace hw = contracts::hardware;

namespace {

/** 通道块里名字缓冲的偏移与长度（8 主名 + 3 扩展名）。 */
constexpr std::size_t CHANNEL_NAME = 5;
constexpr std::size_t CHANNEL_NAME_SIZE = 11;
/** 路径上传的最大长度（原版 PCSVER 用 $50）。 */
constexpr std::uint16_t PATH_UPLOAD_MAX = 0x50;
/** 读文件分块大小（原版 PCSVER 用 $4000）。 */
constexpr std::uint16_t READ_CHUNK = 0x4000;
/** 查找结果区长度：属性 1 + 时间 2 + 日期 2 + 大小 4 + 名字 11。 */
constexpr std::uint16_t FIND_RESULT_SIZE = 20;

/** 把 11 字节空格补齐的 FCB 名字转成 DOS 的 NAME.EXT（去掉补齐空格）。 */
std::string fcbToDos(const std::uint8_t* fcb) {
  std::string name;
  for (std::size_t i = 0; i < 8; ++i) {
    if (fcb[i] == ' ') break;
    name.push_back(static_cast<char>(fcb[i]));
  }
  std::string ext;
  for (std::size_t i = 8; i < 11; ++i) {
    if (fcb[i] == ' ') break;
    ext.push_back(static_cast<char>(fcb[i]));
  }
  if (!ext.empty()) name += "." + ext;
  return name;
}

/** 把 DOS 名字转成 11 字节空格补齐的 FCB。 */
void dosToFcb(const std::string& dos, std::uint8_t* fcb) {
  std::memset(fcb, ' ', CHANNEL_NAME_SIZE);
  const std::size_t dot = dos.find('.');
  const std::string base = dos.substr(0, dot);
  const std::string ext = dot == std::string::npos ? std::string() : dos.substr(dot + 1);
  for (std::size_t i = 0; i < base.size() && i < 8; ++i) fcb[i] = static_cast<std::uint8_t>(base[i]);
  for (std::size_t i = 0; i < ext.size() && i < 3; ++i) fcb[8 + i] = static_cast<std::uint8_t>(ext[i]);
}

/** 规范化相对路径：去掉多余的斜线，按当前目录解析；开头的反斜线表示从共享根起。 */
std::string resolvePath(const std::string& cwd, const std::string& input) {
  std::string path = input;
  std::replace(path.begin(), path.end(), '/', '\\');
  std::string base = (!path.empty() && path.front() == '\\') ? std::string() : cwd;
  if (!path.empty() && path.front() == '\\') path.erase(0, 1);
  std::string result = base;
  std::size_t start = 0;
  while (start <= path.size()) {
    const std::size_t end = path.find('\\', start);
    const std::string part = path.substr(start, end == std::string::npos ? std::string::npos : end - start);
    if (part == "..") {
      const std::size_t slash = result.rfind('\\');
      result = slash == std::string::npos ? std::string() : result.substr(0, slash);
    } else if (!part.empty() && part != ".") {
      if (!result.empty()) result += "\\";
      result += part;
    }
    if (end == std::string::npos) break;
    start = end + 1;
  }
  return result;
}

}  /* namespace */

PcLinkCable::PcLinkCable(hw::PcLinkHost* host) : host_(host) {
  reset();
}

void PcLinkCable::setHost(hw::PcLinkHost* host) {
  host_ = host;
  reset();
}

void PcLinkCable::setConnected(bool connected) {
  connected_ = connected;
  if (!connected) reset();
}

void PcLinkCable::reset() {
  d4_ = false;
  outNibble_ = 0;
  sending_ = false;
  recvLow_ = 0;
  steps_.clear();
  stepIndex_ = 0;
  inbox_.clear();
  recvRemaining_ = 0;
  upload_.clear();
  channel_.fill(0);
  haveRequest_ = false;
  cwd_.clear();
  if (findHandle_ >= 0 && host_ != nullptr) host_->findClose(findHandle_);
  findHandle_ = -1;
  /* 重新等待请求字节。 */
  enqueueReceive(1, [this] {
    if (!inbox_.empty() && inbox_[0] == 0x01) {
      haveRequest_ = true;
      enqueueReceive(16, [this] {
        std::memcpy(channel_.data(), inbox_.data(), 16);
        dispatch();
      });
    } else {
      haveRequest_ = false;
      enqueueReceive(1, nullptr);
    }
  });
  runNextStep();
}

/* ---------------------------------------------------------------- 电气层 */

void PcLinkCable::writeData(std::uint8_t value) {
  if (!connected_) return;
  onPhase(value);
}

void PcLinkCable::onPhase(std::uint8_t value) {
  const bool newD4 = (value & 0x10U) != 0;
  d4_ = newD4;
  if (sending_) {
    if (newD4) {
      presentNibble(static_cast<std::uint8_t>(sendByte_ & 0x0FU));
    } else {
      presentNibble(static_cast<std::uint8_t>(sendByte_ >> 4));
      /* 高半字节相位结束，这个字节发完。 */
      sending_ = false;
      completeSendByte();
    }
  } else {
    if (newD4) {
      recvLow_ = static_cast<std::uint8_t>(value & 0x0FU);
    } else {
      const std::uint8_t byte = static_cast<std::uint8_t>(((value & 0x0FU) << 4) | recvLow_);
      byteComplete(byte);
    }
  }
}

void PcLinkCable::presentNibble(std::uint8_t nibble) {
  outNibble_ = static_cast<std::uint8_t>(nibble & 0x0FU);
}

void PcLinkCable::byteComplete(std::uint8_t byte) {
  inbox_.push_back(byte);
  if (recvRemaining_ > 0) --recvRemaining_;
  if (recvRemaining_ <= 0) completeStep();
}

bool PcLinkCable::ack() const {
  return (outNibble_ & 0x08U) == 0;
}

bool PcLinkCable::paperOut() const {
  return (outNibble_ & 0x04U) != 0;
}

bool PcLinkCable::select() const {
  return (outNibble_ & 0x02U) != 0;
}

bool PcLinkCable::error() const {
  return (outNibble_ & 0x01U) == 0;
}

bool PcLinkCable::busyN() const {
  if (!connected_) return false;
  return !d4_;
}

void PcLinkCable::setStrobeN(bool high) { static_cast<void>(high); }
void PcLinkCable::setSelectPrinterN(bool high) { static_cast<void>(high); }
void PcLinkCable::setLineFeedN(bool high) { static_cast<void>(high); }
void PcLinkCable::setReset(bool high) { static_cast<void>(high); }

/* ---------------------------------------------------------------- 事务引擎 */

void PcLinkCable::enqueueSend(std::vector<std::uint8_t> bytes) {
  Step step;
  step.send = true;
  step.data = std::move(bytes);
  steps_.push_back(std::move(step));
}

void PcLinkCable::enqueueReceive(int count, std::function<void()> done) {
  Step step;
  step.send = false;
  step.count = count;
  step.done = std::move(done);
  steps_.push_back(std::move(step));
}

void PcLinkCable::runNextStep() {
  if (stepIndex_ >= steps_.size()) {
    finishTransaction();
    return;
  }
  const Step& step = steps_[stepIndex_];
  if (step.send) {
    sendQueue_ = step.data;
    sendPos_ = 0;
    sending_ = false;
    armSendByte();
  } else {
    inbox_.clear();
    recvRemaining_ = step.count;
    sending_ = false;
  }
}

void PcLinkCable::armSendByte() {
  if (sendPos_ >= sendQueue_.size()) {
    completeStep();
    return;
  }
  sendByte_ = sendQueue_[sendPos_];
  sending_ = true;
}

void PcLinkCable::completeSendByte() {
  ++sendPos_;
  armSendByte();
}

void PcLinkCable::completeStep() {
  const std::function<void()> done = steps_[stepIndex_].done;
  ++stepIndex_;
  if (done) done();
  runNextStep();
}

void PcLinkCable::finishTransaction() {
  steps_.clear();
  stepIndex_ = 0;
  haveRequest_ = false;
  enqueueReceive(1, [this] {
    if (!inbox_.empty() && inbox_[0] == 0x01) {
      haveRequest_ = true;
      enqueueReceive(16, [this] {
        std::memcpy(channel_.data(), inbox_.data(), 16);
        dispatch();
      });
    } else {
      enqueueReceive(1, nullptr);
    }
  });
  runNextStep();
}

/* ---------------------------------------------------------------- 分发与公共助手 */

void PcLinkCable::respond() {
  std::vector<std::uint8_t> bytes;
  bytes.push_back(0x00);
  bytes.insert(bytes.end(), channel_.begin(), channel_.begin() + 14);
  enqueueSend(std::move(bytes));
}

void PcLinkCable::sendPage(std::uint8_t page) {
  enqueueSend({0x08, page});
}

void PcLinkCable::sendBlock(std::uint16_t address, const std::vector<std::uint8_t>& data) {
  const auto count = static_cast<std::uint16_t>(data.size());
  std::vector<std::uint8_t> bytes;
  bytes.push_back(0x0B);
  bytes.push_back(static_cast<std::uint8_t>(count >> 8));
  bytes.push_back(static_cast<std::uint8_t>(count & 0xFF));
  bytes.push_back(static_cast<std::uint8_t>(address >> 8));
  bytes.push_back(static_cast<std::uint8_t>(address & 0xFF));
  bytes.insert(bytes.end(), data.begin(), data.end());
  enqueueSend(std::move(bytes));
}

void PcLinkCable::requestUpload(std::uint16_t address, std::uint16_t count, std::function<void()> done) {
  std::vector<std::uint8_t> bytes;
  bytes.push_back(0x15);
  bytes.push_back(static_cast<std::uint8_t>(count >> 8));
  bytes.push_back(static_cast<std::uint8_t>(count & 0xFF));
  bytes.push_back(static_cast<std::uint8_t>(address >> 8));
  bytes.push_back(static_cast<std::uint8_t>(address & 0xFF));
  enqueueSend(std::move(bytes));
  upload_.clear();
  enqueueReceive(count, [this, done] {
    upload_ = inbox_;
    if (done) done();
  });
}

std::string PcLinkCable::nameFromChannel() const {
  return fcbToDos(channel_.data() + CHANNEL_NAME);
}

std::string PcLinkCable::pathFromBuffer(std::uint16_t pointer) {
  static_cast<void>(pointer);
  /* 上传完成后 upload_ 里是以 0 结尾的路径。 */
  std::string path;
  for (std::uint8_t byte : upload_) {
    if (byte == 0) break;
    path.push_back(static_cast<char>(byte));
  }
  return path;
}

void PcLinkCable::uploadPath(std::uint16_t pointer, std::function<void()> done) {
  const std::uint8_t page = channel_[2];
  if (pointer >= 0xC000) {
    sendPage(0xFF);
    requestUpload(static_cast<std::uint16_t>(pointer - 0xC000 + 0x8000), PATH_UPLOAD_MAX, std::move(done));
  } else {
    sendPage(page);
    requestUpload(pointer, PATH_UPLOAD_MAX, std::move(done));
  }
}

void PcLinkCable::dispatch() {
  channel_[0x0B] = 0;
  if (host_ == nullptr || !host_->ready()) {
    channel_[0x0B] = 0x15;
    respond();
    return;
  }
  const std::uint8_t func = channel_[0];
  switch (func) {
    case 1: doOpen(false); break;
    case 2: doRead(); break;
    case 3: doWrite(); break;
    case 4: doSeek(); break;
    case 5: {
      const int handle = channel_[0x0C] | (channel_[0x0D] << 8);
      host_->close(handle);
      channel_[0x0B] = 0;
      respond();
      break;
    }
    case 6: doFind(false); break;
    case 7: doFindNext(); break;
    case 8: doCreate(false); break;
    case 10: doDelete(false); break;
    case 11: doDriveSize(); break;
    case 12: doAttribute(false); break;
    case 13: doRename(); break;
    case 16:
    case 17:
    case 18: doDirCommand(func); break;
    case 19: doGetDir(); break;
    case 20: doOpen(true); break;
    case 21: doCreate(true); break;
    case 22: doFind(true); break;
    case 23: doDelete(true); break;
    case 24: doAttribute(true); break;
    default:
      channel_[0x0B] = 1;
      respond();
      break;
  }
}

/* ---------------------------------------------------------------- 各文件功能 */

void PcLinkCable::doOpen(bool byPath) {
  const auto finish = [this](const std::string& path) {
    int handle = host_->open(path, true);
    if (handle < 0 && host_->lastError() == 5) handle = host_->open(path, false);
    if (handle < 0) {
      channel_[0x0B] = 2;
    } else {
      channel_[0x0C] = static_cast<std::uint8_t>(handle & 0xFF);
      channel_[0x0D] = static_cast<std::uint8_t>(handle >> 8);
      const int attr = host_->attribute(path);
      channel_[2] = attr >= 0 ? static_cast<std::uint8_t>(attr) : 0;
      channel_[7] = channel_[8] = channel_[9] = channel_[10] = 0;
      channel_[0x0B] = 0;
    }
    respond();
  };
  if (byPath) {
    const std::uint16_t pointer = static_cast<std::uint16_t>(channel_[3] | (channel_[4] << 8));
    uploadPath(pointer, [this, finish, pointer] { finish(resolvePath(cwd_, pathFromBuffer(pointer))); });
  } else {
    finish(resolvePath(cwd_, nameFromChannel()));
  }
}

void PcLinkCable::doCreate(bool byPath) {
  const auto finish = [this, byPath](const std::string& path) {
    const int handle = host_->create(path);
    if (handle < 0) {
      channel_[0x0B] = byPath ? 5 : 2;
    } else {
      channel_[0x0C] = static_cast<std::uint8_t>(handle & 0xFF);
      channel_[0x0D] = static_cast<std::uint8_t>(handle >> 8);
      channel_[7] = channel_[8] = channel_[9] = channel_[10] = 0;
      channel_[0x0B] = 0;
    }
    respond();
  };
  if (byPath) {
    const std::uint16_t pointer = static_cast<std::uint16_t>(channel_[3] | (channel_[4] << 8));
    uploadPath(pointer, [this, finish, pointer] { finish(resolvePath(cwd_, pathFromBuffer(pointer))); });
  } else {
    finish(resolvePath(cwd_, nameFromChannel()));
  }
}

void PcLinkCable::doRead() {
  const int handle = channel_[0x0C] | (channel_[0x0D] << 8);
  const std::uint32_t position = static_cast<std::uint32_t>(channel_[7]) | (static_cast<std::uint32_t>(channel_[8]) << 8) |
                                 (static_cast<std::uint32_t>(channel_[9]) << 16) | (static_cast<std::uint32_t>(channel_[10]) << 24);
  std::uint16_t wanted = static_cast<std::uint16_t>(channel_[5] | (channel_[6] << 8));
  std::uint16_t address = static_cast<std::uint16_t>(channel_[3] | (channel_[4] << 8));
  const std::uint8_t page = channel_[2];
  if (host_->seek(handle, position, 0) < 0) {
    channel_[0x0B] = 0x1E;
    respond();
    return;
  }
  sendPage(page);
  std::uint32_t total = 0;
  while (wanted > 0) {
    const std::uint16_t chunk = std::min(wanted, READ_CHUNK);
    std::vector<std::uint8_t> buffer(chunk);
    const int got = host_->read(handle, buffer.data(), chunk);
    if (got <= 0) break;
    buffer.resize(static_cast<std::size_t>(got));
    sendBlock(address, buffer);
    address = static_cast<std::uint16_t>(address + got);
    total += static_cast<std::uint32_t>(got);
    wanted = static_cast<std::uint16_t>(wanted - got);
    if (got < chunk) break;
  }
  channel_[5] = static_cast<std::uint8_t>(total & 0xFF);
  channel_[6] = static_cast<std::uint8_t>((total >> 8) & 0xFF);
  channel_[3] = static_cast<std::uint8_t>(address & 0xFF);
  channel_[4] = static_cast<std::uint8_t>(address >> 8);
  const std::uint32_t newPos = position + total;
  channel_[7] = static_cast<std::uint8_t>(newPos & 0xFF);
  channel_[8] = static_cast<std::uint8_t>((newPos >> 8) & 0xFF);
  channel_[9] = static_cast<std::uint8_t>((newPos >> 16) & 0xFF);
  channel_[10] = static_cast<std::uint8_t>((newPos >> 24) & 0xFF);
  channel_[0x0B] = 0;
  respond();
}

void PcLinkCable::doWrite() {
  const int handle = channel_[0x0C] | (channel_[0x0D] << 8);
  const std::uint32_t position = static_cast<std::uint32_t>(channel_[7]) | (static_cast<std::uint32_t>(channel_[8]) << 8) |
                                 (static_cast<std::uint32_t>(channel_[9]) << 16) | (static_cast<std::uint32_t>(channel_[10]) << 24);
  const std::uint16_t count = static_cast<std::uint16_t>(channel_[5] | (channel_[6] << 8));
  const std::uint16_t address = static_cast<std::uint16_t>(channel_[3] | (channel_[4] << 8));
  if (host_->seek(handle, position, 0) < 0) {
    channel_[0x0B] = 0x1D;
    respond();
    return;
  }
  if (count == 0) {
    host_->truncate(handle);
    channel_[0x0B] = 0;
    respond();
    return;
  }
  sendPage(channel_[2]);
  requestUpload(address, count, [this, handle, position, address, count] {
    const int written = host_->write(handle, upload_.data(), static_cast<int>(upload_.size()));
    if (written < 0) {
      channel_[0x0B] = 0x1D;
    } else {
      const std::uint16_t newAddr = static_cast<std::uint16_t>(address + written);
      channel_[3] = static_cast<std::uint8_t>(newAddr & 0xFF);
      channel_[4] = static_cast<std::uint8_t>(newAddr >> 8);
      const std::uint32_t newPos = position + static_cast<std::uint32_t>(written);
      channel_[7] = static_cast<std::uint8_t>(newPos & 0xFF);
      channel_[8] = static_cast<std::uint8_t>((newPos >> 8) & 0xFF);
      channel_[9] = static_cast<std::uint8_t>((newPos >> 16) & 0xFF);
      channel_[10] = static_cast<std::uint8_t>((newPos >> 24) & 0xFF);
      channel_[0x0B] = 0;
    }
    respond();
  });
}

void PcLinkCable::doSeek() {
  const int handle = channel_[0x0C] | (channel_[0x0D] << 8);
  const std::uint32_t position = static_cast<std::uint32_t>(channel_[7]) | (static_cast<std::uint32_t>(channel_[8]) << 8) |
                                 (static_cast<std::uint32_t>(channel_[9]) << 16) | (static_cast<std::uint32_t>(channel_[10]) << 24);
  const std::int64_t size = host_->fileSize(handle);
  std::uint32_t target = position;
  if (size >= 0 && static_cast<std::int64_t>(position) > size) target = static_cast<std::uint32_t>(size);
  if (host_->seek(handle, target, 0) < 0) {
    channel_[0x0B] = 0x1E;
  } else {
    channel_[7] = static_cast<std::uint8_t>(target & 0xFF);
    channel_[8] = static_cast<std::uint8_t>((target >> 8) & 0xFF);
    channel_[9] = static_cast<std::uint8_t>((target >> 16) & 0xFF);
    channel_[10] = static_cast<std::uint8_t>((target >> 24) & 0xFF);
    channel_[0x0B] = 0;
  }
  respond();
}

void PcLinkCable::sendFindResult(const hw::PcLinkFileInfo& info, std::uint16_t resultAddress) {
  std::vector<std::uint8_t> dta;
  dta.push_back(info.attribute);
  dta.push_back(static_cast<std::uint8_t>(info.time & 0xFF));
  dta.push_back(static_cast<std::uint8_t>(info.time >> 8));
  dta.push_back(static_cast<std::uint8_t>(info.date & 0xFF));
  dta.push_back(static_cast<std::uint8_t>(info.date >> 8));
  dta.push_back(static_cast<std::uint8_t>(info.size & 0xFF));
  dta.push_back(static_cast<std::uint8_t>((info.size >> 8) & 0xFF));
  dta.push_back(static_cast<std::uint8_t>((info.size >> 16) & 0xFF));
  dta.push_back(static_cast<std::uint8_t>((info.size >> 24) & 0xFF));
  std::array<std::uint8_t, CHANNEL_NAME_SIZE> fcb{};
  dosToFcb(info.name, fcb.data());
  dta.insert(dta.end(), fcb.begin(), fcb.end());
  sendPage(channel_[2]);
  sendBlock(resultAddress, dta);
}

void PcLinkCable::doFind(bool byPath) {
  const auto finish = [this](const std::string& pattern) {
    if (findHandle_ >= 0) {
      host_->findClose(findHandle_);
      findHandle_ = -1;
    }
    hw::PcLinkFileInfo info;
    const std::uint16_t resultAddress = static_cast<std::uint16_t>(channel_[3] | (channel_[4] << 8));
    findHandle_ = host_->findFirst(pattern, 0x1E, info);
    if (findHandle_ < 0) {
      channel_[0x0B] = static_cast<std::uint8_t>(host_->lastError() == 0 ? 0x12 : host_->lastError());
      respond();
      return;
    }
    sendFindResult(info, resultAddress);
    channel_[7] = static_cast<std::uint8_t>(findHandle_ & 0xFF);
    channel_[8] = static_cast<std::uint8_t>(findHandle_ >> 8);
    channel_[0x0B] = 0;
    respond();
  };
  if (byPath) {
    const std::uint16_t pointer = static_cast<std::uint16_t>(channel_[5] | (channel_[6] << 8));
    uploadPath(pointer, [this, finish, pointer] { finish(resolvePath(cwd_, pathFromBuffer(pointer))); });
  } else {
    finish(resolvePath(cwd_, nameFromChannel()));
  }
}

void PcLinkCable::doFindNext() {
  hw::PcLinkFileInfo info;
  const std::uint16_t resultAddress = static_cast<std::uint16_t>(channel_[3] | (channel_[4] << 8));
  if (findHandle_ < 0 || !host_->findNext(findHandle_, info)) {
    channel_[0x0B] = 0x12;
    if (findHandle_ >= 0) {
      host_->findClose(findHandle_);
      findHandle_ = -1;
    }
    respond();
    return;
  }
  sendFindResult(info, resultAddress);
  channel_[0x0B] = 0;
  respond();
}

void PcLinkCable::doDelete(bool byPath) {
  const auto finish = [this](const std::string& path) {
    channel_[0x0B] = host_->remove(path) ? 0 : 2;
    respond();
  };
  if (byPath) {
    const std::uint16_t pointer = static_cast<std::uint16_t>(channel_[3] | (channel_[4] << 8));
    uploadPath(pointer, [this, finish, pointer] { finish(resolvePath(cwd_, pathFromBuffer(pointer))); });
  } else {
    finish(resolvePath(cwd_, nameFromChannel()));
  }
}

void PcLinkCable::doRename() {
  const int handle = channel_[0x0C] | (channel_[0x0D] << 8);
  const std::string oldPath = host_->handlePath(handle);
  host_->close(handle);
  /* 新名字与旧文件同目录：取旧路径的目录部分拼上新名字。 */
  const std::size_t slash = oldPath.rfind('\\');
  const std::string dir = slash == std::string::npos ? std::string() : oldPath.substr(0, slash);
  const std::string target = resolvePath(dir, nameFromChannel());
  channel_[0x0B] = host_->rename(oldPath, target) ? 0 : 2;
  respond();
}

void PcLinkCable::doAttribute(bool byPath) {
  const auto finish = [this](const std::string& path) {
    const int handle = channel_[0x0C] | (channel_[0x0D] << 8);
    host_->close(handle);
    const std::uint16_t time = static_cast<std::uint16_t>(channel_[5] | (channel_[6] << 8));
    const std::uint16_t date = static_cast<std::uint16_t>(channel_[3] | (channel_[4] << 8));
    host_->setAttribute(path, channel_[2]);
    const int reopened = host_->open(path, true);
    if (reopened >= 0) {
      host_->setDateTime(reopened, time, date);
      channel_[0x0C] = static_cast<std::uint8_t>(reopened & 0xFF);
      channel_[0x0D] = static_cast<std::uint8_t>(reopened >> 8);
    }
    channel_[0x0B] = 0;
    respond();
  };
  if (byPath) {
    const std::uint16_t pointer = static_cast<std::uint16_t>(channel_[3] | (channel_[4] << 8));
    uploadPath(pointer, [this, finish, pointer] { finish(resolvePath(cwd_, pathFromBuffer(pointer))); });
  } else {
    finish(resolvePath(cwd_, nameFromChannel()));
  }
}

void PcLinkCable::doDriveSize() {
  std::uint16_t spc = 0;
  std::uint16_t bps = 0;
  std::uint16_t freeClusters = 0;
  std::uint16_t total = 0;
  host_->driveSize(spc, bps, freeClusters, total);
  /* 原版 GET_DISK_SIZE 回填：+3=每簇扇区数、+5=每扇区字节、+7=空闲簇、+9=总簇。 */
  channel_[3] = static_cast<std::uint8_t>(spc & 0xFF);
  channel_[4] = static_cast<std::uint8_t>(spc >> 8);
  channel_[5] = static_cast<std::uint8_t>(bps & 0xFF);
  channel_[6] = static_cast<std::uint8_t>(bps >> 8);
  channel_[7] = static_cast<std::uint8_t>(freeClusters & 0xFF);
  channel_[8] = static_cast<std::uint8_t>(freeClusters >> 8);
  channel_[9] = static_cast<std::uint8_t>(total & 0xFF);
  channel_[10] = static_cast<std::uint8_t>(total >> 8);
  channel_[0x0B] = 0;
  respond();
}

void PcLinkCable::doDirCommand(std::uint8_t func) {
  const std::uint16_t pointer = static_cast<std::uint16_t>(channel_[3] | (channel_[4] << 8));
  uploadPath(pointer, [this, func, pointer] {
    const std::string path = resolvePath(cwd_, pathFromBuffer(pointer));
    bool ok = false;
    if (func == 16) {
      ok = host_->isDir(path);
      if (ok) cwd_ = path;
    } else if (func == 17) {
      ok = host_->makeDir(path);
    } else {
      ok = host_->removeDir(path);
    }
    if (!ok) {
      channel_[0x0B] = host_->lastError() == 2 ? 3 : 5;
    } else {
      channel_[0x0B] = 0;
    }
    respond();
  });
}

void PcLinkCable::doGetDir() {
  /* 当前目录下载到学习机低端 $0140（内 RAM，与分页无关），缓冲地址置 $0140；路径带前导
     反斜线、以 0 结尾。原版 GET_DIR 不发 $08、不改 channel 页字段，接收方按调用方页读。 */
  std::vector<std::uint8_t> path;
  path.push_back('\\');
  for (char c : cwd_) path.push_back(static_cast<std::uint8_t>(c));
  path.push_back(0);
  sendBlock(0x0140, path);
  channel_[3] = 0x40;
  channel_[4] = 0x01;
  channel_[0x0B] = 0;
  respond();
}

}  /* namespace ember::logic::hardware */