/*
 * ------------------------------------------------------------------------
 * 名称：phone-line-model.hpp
 * 说明：电话线模块给界面层的模型：首选项“调制解调器”分组里要显示的内容（电话局地址、端口、默认地址与端口、连接状态说明）与用户的操作（保存并连接）。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：文字与状态说明由逻辑层算好，界面只显示；保存先交给核心（modem.setLine），无论成功失败都通知界面刷新，
 *       失败时输入框回到核心保存的内容并用通知给出原因；规则见 docs/05-界面.md 第 4.5 节的“调制解调器”分组。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <functional>
#include <string>

namespace ember::win32::contracts {

/** 电话线设置此刻要显示的内容。 */
struct PhoneLineView {
  /** 保存着的电话局地址；没有设置电话线时为空。 */
  std::string host;
  /** 保存着的电话局端口；没有设置电话线时为空。 */
  std::string port;
  /** 连接状态的说明；还没有读到时为空。 */
  std::string status;
  /** 默认的电话局地址：“恢复默认”填回它；还没有读到时为空。 */
  std::string defaultHost;
  /** 默认的电话局端口。 */
  std::string defaultPort;
  bool operator==(const PhoneLineView&) const = default;
};

/** 电话线模块的模型。 */
class PhoneLineModel {
 public:
  virtual ~PhoneLineModel() = default;

  [[nodiscard]] virtual PhoneLineView view() const = 0;

  /**
   * 按输入框里的文字连接电话局（保存并立即连接）：地址与端口都为空表示不接电话线，端口为空用默认端口。
   * 文字不合格时用通知说明，不向核心请求。
   */
  virtual void connect(const std::string& host, const std::string& port) = 0;

  /** 用系统默认浏览器打开官方测试电话局的注册账号页面。 */
  virtual void openRegistration() = 0;

  /** 订阅内容变化；返回取消订阅的函数。 */
  [[nodiscard]] virtual std::function<void()> subscribe(std::function<void()> handler) = 0;
};

}  // namespace ember::win32::contracts
