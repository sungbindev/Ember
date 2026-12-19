/*
 * ------------------------------------------------------------------------
 * 名称：dialog-confirmation.cpp
 * 说明：主题对话框确认询问的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-26
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "bootstrap/dialog-confirmation.hpp"

#include <windows.h>

#include "platform/text/wide-text.hpp"
#include "platform/window/dialog-window.hpp"
#include "win32/ui/dialog-frame.hpp"
#include "win32/ui/label.hpp"
#include "win32/ui/scroll-area.hpp"
#include "shared/i18n/i18n.hpp"

namespace ember::win32::bootstrap {

using ::ember::i18n::tr;

using ::ember::i18n::trNoop;

namespace {

/** 用户可见的文字。 */
constexpr const char* kYes = trNoop("是");
constexpr const char* kNo = trNoop("否");
constexpr const char* kClose = trNoop("关闭");
constexpr const char* kYesId = "yes";
constexpr const char* kNoId = "no";
constexpr const char* kCloseId = "close";
/** 询问窗口的内容宽度与最小宽度（逻辑像素）。 */
constexpr double kWidth = 380.0;
constexpr double kMinimumWidth = 280.0;
/** 通知详情窗口的内容宽度与文字区的最大高度，再长的文字在窗口里滚动。 */
constexpr double kInformWidth = 480.0;
constexpr double kInformMaxTextHeight = 320.0;

}  // namespace

DialogConfirmation::DialogConfirmation(std::function<void*()> fallbackOwner) : fallbackOwner_(std::move(fallbackOwner)) {}

void DialogConfirmation::runModal(std::unique_ptr<::win32::ui::DialogFrame> frame, const std::string& title, double width, double minimumWidth, bool mainOwner, bool& done, const std::function<void()>& onClose) {
  platform::DialogWindowOptions options;
  HWND owner = mainOwner && fallbackOwner_ ? static_cast<HWND>(fallbackOwner_()) : GetActiveWindow();
  if (owner == nullptr && fallbackOwner_) owner = static_cast<HWND>(fallbackOwner_());
  options.owner = owner;
  options.title = platform::widen(title);
  options.width = width;
  options.minimumWidth = minimumWidth;
  options.theme = theme_;
  options.customFrame = customFrame_;
  options.onCloseRequested = onClose;
  platform::DialogWindow window(std::move(options), std::move(frame));
  window.show();

  // 嵌套的消息循环：回答之前不返回；收到退出消息时把它重新投递给外层循环
  MSG message;
  while (!done) {
    const BOOL received = GetMessageW(&message, nullptr, 0, 0);
    if (received == 0) {
      PostQuitMessage(static_cast<int>(message.wParam));
      break;
    }
    if (received < 0) break;
    TranslateMessage(&message);
    DispatchMessageW(&message);
  }
}

void DialogConfirmation::inform(const std::string& title, const std::string& text) {
  bool done = false;
  auto frame = std::make_unique<::win32::ui::DialogFrame>();
  frame->setTitle(title);
  if (logo_) frame->setLogo(logo_());
  auto area = std::make_unique<::win32::ui::ScrollArea>();
  area->setFitContent(true);
  area->setMaxHeight(kInformMaxTextHeight);
  area->setContent(std::make_unique<::win32::ui::Label>(text));
  frame->setContent(std::move(area));
  frame->setButtons({::win32::ui::DialogButton{.id = kCloseId, .text = tr(kClose), .isDefault = true, .isCancel = true}});
  frame->setOnButton([&done](const std::string&) { done = true; });
  runModal(std::move(frame), title, kInformWidth, kMinimumWidth, true, done, [&done] { done = true; });
}

bool DialogConfirmation::ask(const std::string& title, const std::string& text) {
  bool done = false;
  bool answer = false;
  const auto finish = [&done, &answer](bool yes) {
    answer = yes;
    done = true;
  };

  auto frame = std::make_unique<::win32::ui::DialogFrame>();
  frame->setTitle(title);
  if (logo_) frame->setLogo(logo_());
  frame->setContent(std::make_unique<::win32::ui::Label>(text));
  frame->setButtons({::win32::ui::DialogButton{.id = kYesId, .text = tr(kYes)}, ::win32::ui::DialogButton{.id = kNoId, .text = tr(kNo), .isDefault = true, .isCancel = true}});
  frame->setOnButton([&finish](const std::string& id) { finish(id == kYesId); });
  runModal(std::move(frame), title, kWidth, kMinimumWidth, false, done, [&finish] { finish(false); });
  return answer;
}

}  // namespace ember::win32::bootstrap
