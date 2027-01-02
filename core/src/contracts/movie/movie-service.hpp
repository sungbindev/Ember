/*
 * ------------------------------------------------------------------------
 * 名称：movie-service.hpp
 * 说明：movie 契约：输入录像的录制、回放、状态查询与文件读写。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-23
 * 备注：可在任意线程调用，机器状态由运行服务在模拟线程处理。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <string>

#include "contracts/movie/generated/movie.hpp"

namespace ember::contracts::movie {

/** 输入录像服务。 */
class MovieService {
 public:
  virtual ~MovieService() = default;

  /** 开始录制；restart 为 true 时先硬复位。 */
  virtual MovieInfo record(bool restart) = 0;
  /** 结束录制或回放。 */
  virtual MovieInfo stop() = 0;
  /** 回放内存里的录像，有录制起点时先恢复它。 */
  virtual MovieInfo play(bool restart) = 0;
  /** 录像现在的状况。 */
  virtual MovieInfo status() = 0;
  /** 保存到调试输出目录。 */
  virtual MovieInfo save(const std::string& fileName) = 0;
  /** 从调试输出目录读取。 */
  virtual MovieInfo load(const std::string& fileName) = 0;
  /** 读用户选定的录像文件。 */
  virtual MovieInfo importFile(const std::string& path) = 0;
  /** 保存到用户选定的录像文件。 */
  virtual MovieInfo exportFile(const std::string& path) = 0;
};

}  // namespace ember::contracts::movie
