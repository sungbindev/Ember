/*
 * ------------------------------------------------------------------------
 * 名称：local-movie-service.hpp
 * 说明：输入录像服务的实现：保存录制起点与内存录像，协调运行服务的录制、状态恢复与回放。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-23
 * 备注：内存录像与待完成的录制由互斥锁保护，机器状态只在运行服务里访问。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <memory>
#include <mutex>
#include <optional>
#include <string>

#include "contracts/movie/movie-codec.hpp"
#include "contracts/movie/movie-file-store.hpp"
#include "contracts/movie/movie-service.hpp"
#include "contracts/output/debug-file-writer.hpp"
#include "contracts/runtime/runtime-service.hpp"
#include "platform/events/event-sink.hpp"

namespace ember::logic::movie {

/** 输入录像服务。 */
class LocalMovieService final : public contracts::movie::MovieService {
 public:
  /** 注入运行服务、录像编解码、用户文件读写与调试输出文件读写。 */
  LocalMovieService(std::shared_ptr<contracts::runtime::RuntimeService> runtime, std::shared_ptr<contracts::movie::MovieCodec> codec,
                    std::shared_ptr<contracts::movie::MovieFileStore> files, std::shared_ptr<contracts::output::DebugFileWriter> output,
                    std::shared_ptr<platform::EventSink> events);

  contracts::movie::MovieInfo record(bool restart) override;
  contracts::movie::MovieInfo stop() override;
  contracts::movie::MovieInfo play(bool restart) override;
  contracts::movie::MovieInfo status() override;
  contracts::movie::MovieInfo save(const std::string& fileName) override;
  contracts::movie::MovieInfo load(const std::string& fileName) override;
  contracts::movie::MovieInfo importFile(const std::string& path) override;
  contracts::movie::MovieInfo exportFile(const std::string& path) override;

 private:
  /** 组合运行服务的录制或回放状态与内存里的录像。 */
  contracts::movie::MovieInfo report();
  /** 当前机型与卡带的标识。 */
  [[nodiscard]] std::string currentIdentity();
  /** 通知界面与调试订阅者重新读取录像状态。 */
  void notifyChanged();

  std::shared_ptr<contracts::runtime::RuntimeService> runtime_;
  std::shared_ptr<contracts::movie::MovieCodec> codec_;
  std::shared_ptr<contracts::movie::MovieFileStore> files_;
  std::shared_ptr<contracts::output::DebugFileWriter> output_;
  std::shared_ptr<platform::EventSink> events_;
  std::mutex mutex_;
  std::optional<contracts::runtime::MovieData> movie_;
  /** 正在录制这一段的起始状态与标识，停止录制时并入录像。 */
  std::optional<contracts::runtime::StateData> pendingState_;
  std::string pendingIdentity_;
};

}  // namespace ember::logic::movie
