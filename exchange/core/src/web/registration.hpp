/*
 * ------------------------------------------------------------------------
 * 名称：registration.hpp
 * 说明：测试账号的网页注册：站点首页的注册表单（用户名、口令、信用点三个字段）与处理表单的 POST /register。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-15
 * 备注：账号写进用户表，注册后马上能在上网软件里登录；信用点上限、用户总数上限与每个地址每小时的注册次数都有限制；
 *       页面里显示的文字都经 HTML 转义；口令在网络上是明文，页面上有提示。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <string>

#include "users/user-store.hpp"
#include "web/site-directory.hpp"

namespace ember::exchange {

/** 表单字段：字段名到解码后的值。 */
using FormFields = std::map<std::string, std::string>;

/** 网页注册能给的信用点上限，也是表单里的默认值。 */
inline constexpr std::int64_t REGISTER_CREDITS_LIMIT = 1000;
/** 用户表里的人数达到这个数就不再接受网页注册。 */
inline constexpr std::size_t REGISTER_USER_LIMIT = 2000;
/** 同一个地址在一小时内最多提交几次注册。 */
inline constexpr std::size_t REGISTER_PER_ADDRESS_PER_HOUR = 10;

/**
 * 注册页的 HTML（UTF-8）。
 * @param message 显示在表单上方的一句话，空表示不显示；会做 HTML 转义。
 * @param success 为 true 时提示用成功的样式，否则用出错的样式。
 */
[[nodiscard]] std::string registrationPage(const std::string& message = {}, bool success = false);

/** 处理注册表单。 */
class Registration {
 public:
  /**
   * @param users 用户表，必须比本对象活得久。
   * @param logger 记一行日志（UTF-8）；可以为空。
   */
  explicit Registration(UserStore& users, std::function<void(const std::string&)> logger = {});

  /**
   * 处理一次提交：字段 name、password、credits（空表示默认值）。
   * @param peer 提交者的网络地址，用来限制提交次数。
   * @returns 带结果的注册页：成功 200，字段不合格 400，人数已满 403，提交太频繁 429。
   */
  [[nodiscard]] SiteResponse submit(const FormFields& fields, const std::string& peer);

 private:
  UserStore& users_;
  std::function<void(const std::string&)> logger_;
  std::mutex mutex_;
  /** 每个地址最近一小时内的提交时刻。 */
  std::map<std::string, std::deque<std::chrono::steady_clock::time_point>> attempts_;
};

}  // namespace ember::exchange
