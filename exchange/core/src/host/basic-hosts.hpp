/*
 * ------------------------------------------------------------------------
 * 名称：basic-hosts.hpp
 * 说明：两个最简单的登录主机：回显主机（把收到的字节原样送回，测试用）与告示主机（连通后送一段说明文字就挂断，服务还没有安装时用）。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：真正的裕兴服务（登录、信箱、论坛、文件库、网页）按 docs/14-调制解调器与联网.md 第 5.4 节做成另一个 HostFactory。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <memory>
#include <string>

#include "phone/answer-modem.hpp"

namespace ember::exchange {

/** 回显主机。 */
class EchoHostFactory final : public HostFactory {
 public:
  [[nodiscard]] std::unique_ptr<HostSession> open(const std::string& /*service*/) override {
    class Session final : public HostSession {
     public:
      void connected(HostOutput& /*output*/) override {}
      void received(std::span<const std::uint8_t> bytes, HostOutput& output) override { output.send(bytes); }
      void disconnected() override {}
    };
    return std::make_unique<Session>();
  }
};

/** 告示主机：连通后送一段说明文字就挂断。 */
class BannerHostFactory final : public HostFactory {
 public:
  explicit BannerHostFactory(std::string text) : text_(std::move(text)) {}

  [[nodiscard]] std::unique_ptr<HostSession> open(const std::string& /*service*/) override {
    class Session final : public HostSession {
     public:
      explicit Session(std::string text) : text_(std::move(text)) {}
      void connected(HostOutput& output) override {
        output.send(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(text_.data()), text_.size()));
        output.hangUp();
      }
      void received(std::span<const std::uint8_t> /*bytes*/, HostOutput& /*output*/) override {}
      void disconnected() override {}

     private:
      std::string text_;
    };
    return std::make_unique<Session>(text_);
  }

 private:
  std::string text_;
};

}  // namespace ember::exchange
