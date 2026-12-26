/*
 * ------------------------------------------------------------------------
 * 名称：exchange-window.cpp
 * 说明：电话局的 Windows 版：一个用 Windows 系统默认控件做的窗口，设置监听地址与端口、用户线号码与上限、服务号码表，运行就自动启动电话局，用表格显示各根线的状态与呼叫日志。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：不用 Ember 的界面库，只用系统控件（静态文字、编辑框、按钮、列表视图）；设置保存在程序所在目录的 ember-exchange-data/config.json，与 Linux 版是同一个格式；
 *       窗口显示后自动用保存的设置启动电话局，关闭窗口时停止；改了某个设置框（离开这个框时设置与运行中的不同）就检查并保存设置、重启电话局（已登记的线路会断开重连），
 *       设置不合格时在日志里说明并恢复成运行中的设置，启动失败时弹出说明、状态写“未运行”，再改设置会重试；线路表与日志表都是虚拟列表（数据存在程序里），每 500 毫秒从服务取一次线路状态，只重画变了的行以免闪烁，
 *       日志由后台线程放进队列，在界面线程里取出追加（最多保留 500 行）；
 *       服务号码表每行写“号码 数量”（数量省略时是 4）；设置文件所在的目录就是服务数据目录（users.json、yuxing2、stock），用户表用命令行程序的 add-user 维护。
 * ------------------------------------------------------------------------
 */

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <commctrl.h>

// Windows 头把这两个名字定义成了宏，与核心错误码常量同名
#undef ERROR_INVALID_STATE
#undef ERROR_CANCELLED

#include <array>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

#include "config/config.hpp"
#include "config/version.hpp"
#include "phone/line-server.hpp"
#include "users/user-store.hpp"
#include "host/yuxing-host.hpp"
#include "log/file-log.hpp"
#include "web/registration.hpp"
#include "web/site-server.hpp"

#pragma comment(lib, "comctl32.lib")
#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

namespace {

using ember::exchange::Config;
using ember::exchange::LineServer;
using ember::exchange::ServiceConfig;
using ember::exchange::Switch;

enum ControlId : int {
  kAddress = 101,
  kPort,
  kFirstNumber,
  kMaxLines,
  kMaxPerAddress,
  kMaxIdlePerAddress,
  kSitePort,
  kServices,
  kStatus,
  kList,
  kLog,
  kUsers,
  kBrowsePrivate
};
// 弹窗里的控件号
constexpr int kUserList = 310;
constexpr int kUserAdd = 311;
constexpr int kUserPassword = 312;
constexpr int kUserCredits = 313;
constexpr int kUserRemove = 314;
constexpr int kUserClose = 315;
constexpr int kFormFirstEdit = 320;
constexpr UINT_PTR kTimer = 1;
// 窗口客户区大小（96 DPI）与程序图标的资源号
constexpr int kClientWidth = 560;
constexpr int kClientHeight = 376;
constexpr int kIconResource = 1;
constexpr std::size_t kMaxLogRows = 500;

std::wstring widen(const std::string& text) {
  if (text.empty()) return {};
  const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
  std::wstring result(static_cast<std::size_t>(size), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), size);
  return result;
}

std::string narrow(const std::wstring& text) {
  if (text.empty()) return {};
  const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
  std::string result(static_cast<std::size_t>(size), '\0');
  WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), size, nullptr, nullptr);
  return result;
}

const wchar_t* stateText(Switch::State state) {
  switch (state) {
    case Switch::State::Idle: return L"空闲";
    case Switch::State::DialTone: return L"拨号音";
    case Switch::State::Collecting: return L"拨号中";
    case Switch::State::Ringback: return L"回铃";
    case Switch::State::Ringing: return L"振铃";
    case Switch::State::Talking: return L"通话";
    case Switch::State::Busy: return L"忙音";
  }
  return L"";
}

// ---------------------------------------------------------------- 弹窗工具

/** 弹窗的字体与 DPI。 */
struct Look {
  HFONT font{nullptr};
  int dpi{96};
  [[nodiscard]] int px(int value) const { return MulDiv(value, dpi, 96); }
};

/** 弹窗的状态：按钮被点击时调用 onCommand。 */
struct DialogState {
  Look look;
  std::function<void(int)> onCommand;
};

constexpr const wchar_t* kDialogClass = L"EmberExchangeDialog";

LRESULT CALLBACK dialogProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
  if (message == WM_NCCREATE) SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(lparam)->lpCreateParams));
  auto* state = reinterpret_cast<DialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  switch (message) {
    case WM_COMMAND:
      if (state != nullptr && state->onCommand && HIWORD(wparam) == BN_CLICKED) state->onCommand(LOWORD(wparam));
      return 0;
    case WM_CLOSE:
      DestroyWindow(hwnd);
      return 0;
    default:
      return DefWindowProcW(hwnd, message, wparam, lparam);
  }
}

bool registerDialogClass(HINSTANCE instance) {
  WNDCLASSEXW windowClass{};
  windowClass.cbSize = sizeof(windowClass);
  windowClass.lpfnWndProc = dialogProc;
  windowClass.hInstance = instance;
  windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  windowClass.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
  windowClass.lpszClassName = kDialogClass;
  return RegisterClassExW(&windowClass) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
}

HWND addControl(HWND parent, const Look& look, const wchar_t* className, const wchar_t* text, DWORD style, int x, int y, int width, int height, int id, DWORD exStyle = 0) {
  HWND control = CreateWindowExW(exStyle, className, text, WS_CHILD | WS_VISIBLE | style, look.px(x), look.px(y), look.px(width), look.px(height), parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
  SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(look.font), TRUE);
  return control;
}

/** 在所有者窗口中间建一个模态弹窗（还没显示）。 */
HWND createDialog(HWND owner, DialogState& state, const wchar_t* title, int clientWidth, int clientHeight) {
  constexpr DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
  RECT frame{0, 0, state.look.px(clientWidth), state.look.px(clientHeight)};
  AdjustWindowRectEx(&frame, style, FALSE, WS_EX_DLGMODALFRAME);
  RECT ownerRect{};
  GetWindowRect(owner, &ownerRect);
  const int width = frame.right - frame.left;
  const int height = frame.bottom - frame.top;
  const int x = ownerRect.left + ((ownerRect.right - ownerRect.left) - width) / 2;
  const int y = ownerRect.top + ((ownerRect.bottom - ownerRect.top) - height) / 2;
  return CreateWindowExW(WS_EX_DLGMODALFRAME, kDialogClass, title, style, x, y, width, height, owner, nullptr, GetModuleHandleW(nullptr), &state);
}

/** 显示弹窗并运行消息循环，直到弹窗关闭；这期间所有者不可操作。 */
void runModal(HWND owner, HWND dialog) {
  EnableWindow(owner, FALSE);
  ShowWindow(dialog, SW_SHOW);
  MSG message;
  while (IsWindow(dialog)) {
    const BOOL result = GetMessageW(&message, nullptr, 0, 0);
    if (result == 0) {
      PostQuitMessage(static_cast<int>(message.wParam));
      break;
    }
    if (result < 0) break;
    if (!IsDialogMessageW(dialog, &message)) {
      TranslateMessage(&message);
      DispatchMessageW(&message);
    }
  }
  EnableWindow(owner, TRUE);
  if (IsWindow(dialog)) DestroyWindow(dialog);
  SetForegroundWindow(owner);
}

/** 表单里的一项：标签、初值、是否口令（显示 *）、是否只能输入数字。 */
struct FormField {
  std::wstring label;
  std::wstring value;
  bool password{false};
  bool number{false};
};

/** 弹出一个输入表单，点“确定”返回 true 并把输入写回 fields。 */
bool runForm(HWND owner, const Look& look, const wchar_t* title, std::vector<FormField>& fields) {
  bool accepted = false;
  HWND dialog = nullptr;
  DialogState state{look, {}};
  state.onCommand = [&](int id) {
    if (id == IDOK) {
      for (std::size_t index = 0; index < fields.size(); ++index) {
        HWND edit = GetDlgItem(dialog, kFormFirstEdit + static_cast<int>(index));
        std::wstring text(static_cast<std::size_t>(GetWindowTextLengthW(edit)) + 1, L'\0');
        GetWindowTextW(edit, text.data(), static_cast<int>(text.size()));
        text.resize(text.size() - 1);
        fields[index].value = std::move(text);
      }
      accepted = true;
      DestroyWindow(dialog);
    } else if (id == IDCANCEL) {
      DestroyWindow(dialog);
    }
  };
  const int height = 14 + static_cast<int>(fields.size()) * 32 + 40;
  dialog = createDialog(owner, state, title, 280, height);
  for (std::size_t index = 0; index < fields.size(); ++index) {
    const int y = 14 + static_cast<int>(index) * 32;
    addControl(dialog, look, L"STATIC", fields[index].label.c_str(), 0, 12, y + 3, 64, 18, 0);
    HWND edit = addControl(dialog, look, L"EDIT", fields[index].value.c_str(), WS_TABSTOP | ES_AUTOHSCROLL | (fields[index].password ? ES_PASSWORD : 0) | (fields[index].number ? ES_NUMBER : 0), 80, y, 188, 22, kFormFirstEdit + static_cast<int>(index), WS_EX_CLIENTEDGE);
    if (index == 0) {
      SetFocus(edit);
      SendMessageW(edit, EM_SETSEL, 0, -1);
    }
  }
  addControl(dialog, look, L"BUTTON", L"确定", WS_TABSTOP | BS_DEFPUSHBUTTON, 112, height - 34, 74, 26, IDOK);
  addControl(dialog, look, L"BUTTON", L"取消", WS_TABSTOP, 194, height - 34, 74, 26, IDCANCEL);
  runModal(owner, dialog);
  return accepted;
}

/** 用户管理弹窗：列出用户与信用点，添加、改口令、改信用点、删除。 */
void runUsersDialog(HWND owner, const Look& look, ember::exchange::UserStore& users) {
  HWND dialog = nullptr;
  HWND list = nullptr;
  DialogState state{look, {}};

  const auto reload = [&] {
    ListView_DeleteAllItems(list);
    int row = 0;
    for (const ember::exchange::UserInfo& user : users.list()) {
      const std::wstring name = widen(user.name);
      LVITEMW item{};
      item.mask = LVIF_TEXT;
      item.iItem = row;
      item.pszText = const_cast<wchar_t*>(name.c_str());
      ListView_InsertItem(list, &item);
      const std::wstring credits = std::to_wstring(user.credits);
      ListView_SetItemText(list, row, 1, const_cast<wchar_t*>(credits.c_str()));
      ++row;
    }
  };
  const auto selected = [&]() -> std::string {
    const int row = ListView_GetNextItem(list, -1, LVNI_SELECTED);
    if (row < 0) return {};
    wchar_t name[64] = {};
    ListView_GetItemText(list, row, 0, name, 64);
    return narrow(name);
  };
  const auto warn = [&](const std::string& message) { MessageBoxW(dialog, widen(message).c_str(), L"用户管理", MB_OK | MB_ICONWARNING); };
  const auto creditsOf = [](const std::wstring& text, std::int64_t& credits) {
    try {
      credits = text.empty() ? 0 : std::stoll(text);
      return true;
    } catch (const std::exception&) {
      return false;
    }
  };

  state.onCommand = [&](int id) {
    std::string problem;
    switch (id) {
      case kUserAdd: {
        std::vector<FormField> fields{{L"用户名", L"", false, false}, {L"口令", L"", true, false}, {L"信用点", L"0", false, true}};
        std::int64_t credits = 0;
        if (!runForm(dialog, look, L"添加用户", fields)) return;
        if (!creditsOf(fields[2].value, credits)) warn("信用点要写数字");
        else if (!users.add(narrow(fields[0].value), narrow(fields[1].value), credits, problem)) warn(problem);
        reload();
        return;
      }
      case kUserPassword: {
        const std::string name = selected();
        if (name.empty()) return warn("先在列表里选一个用户");
        std::vector<FormField> fields{{L"新口令", L"", true, false}};
        if (runForm(dialog, look, L"改口令", fields) && !users.setPassword(name, narrow(fields[0].value), problem)) warn(problem);
        return;
      }
      case kUserCredits: {
        const std::string name = selected();
        if (name.empty()) return warn("先在列表里选一个用户");
        const auto info = users.find(name);
        std::vector<FormField> fields{{L"信用点", std::to_wstring(info ? info->credits : 0), false, true}};
        std::int64_t credits = 0;
        if (!runForm(dialog, look, L"改信用点", fields)) return;
        if (!creditsOf(fields[0].value, credits)) warn("信用点要写数字");
        else if (!users.setCredits(name, credits, problem)) warn(problem);
        reload();
        return;
      }
      case kUserRemove: {
        const std::string name = selected();
        if (name.empty()) return warn("先在列表里选一个用户");
        if (MessageBoxW(dialog, (L"删除用户 " + widen(name) + L" ？").c_str(), L"用户管理", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) return;
        if (!users.remove(name, problem)) warn(problem);
        reload();
        return;
      }
      case kUserClose:
      case IDCANCEL:
        DestroyWindow(dialog);
        return;
      default:
        return;
    }
  };

  dialog = createDialog(owner, state, L"用户管理", 360, 232);
  list = addControl(dialog, look, WC_LISTVIEWW, L"", WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS, 10, 10, 340, 168, kUserList, WS_EX_CLIENTEDGE);
  ListView_SetExtendedListViewStyle(list, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);
  const wchar_t* const titles[] = {L"用户名", L"信用点"};
  const int widths[] = {190, 130};
  for (int index = 0; index < 2; ++index) {
    LVCOLUMNW column{};
    column.mask = LVCF_TEXT | LVCF_WIDTH;
    column.pszText = const_cast<wchar_t*>(titles[index]);
    column.cx = look.px(widths[index]);
    ListView_InsertColumn(list, index, &column);
  }
  addControl(dialog, look, L"BUTTON", L"添加", WS_TABSTOP, 10, 190, 64, 26, kUserAdd);
  addControl(dialog, look, L"BUTTON", L"改口令", WS_TABSTOP, 80, 190, 64, 26, kUserPassword);
  addControl(dialog, look, L"BUTTON", L"改信用点", WS_TABSTOP, 150, 190, 76, 26, kUserCredits);
  addControl(dialog, look, L"BUTTON", L"删除", WS_TABSTOP, 232, 190, 56, 26, kUserRemove);
  addControl(dialog, look, L"BUTTON", L"关闭", WS_TABSTOP | BS_DEFPUSHBUTTON, 294, 190, 56, 26, kUserClose);
  reload();
  runModal(owner, dialog);
}

/** 主窗口：持有全部控件与电话局服务。 */
class ExchangeWindow {
 public:
  explicit ExchangeWindow(const std::filesystem::path& file) : file_(file) {}

  bool create(HINSTANCE instance);
  [[nodiscard]] HWND handle() const { return window_; }

  LRESULT handle(UINT message, WPARAM wparam, LPARAM lparam);

 private:
  HWND makeControl(const wchar_t* className, const wchar_t* text, DWORD style, int x, int y, int width, int height, int id, DWORD exStyle = 0);
  void layoutControls();
  void load();
  void fill(const Config& config);
  std::wstring text(int id) const;
  bool readConfig(Config& config, std::string& problem);
  /** 保存设置并启动服务；失败时返回 false，原因在 problem。 */
  bool start(const Config& config, std::string& problem);
  void stop(const std::wstring& status);
  /** 设置框改过之后：与运行中的设置不同就检查并重启。 */
  void apply();
  void autoStart();
  void note(const std::string& text);
  void manageUsers();
  [[nodiscard]] std::filesystem::path dataDirectory() const { return std::filesystem::absolute(file_).parent_path(); }
  /** 建用户表并读文件（已经建过就直接用）；读不了时返回 false。 */
  bool ensureUsers(std::string& problem);
  void refresh();
  void appendLog(const std::string& line);
  LRESULT onNotify(NMHDR* header);
  void error(const std::string& message);
  int scaled(int value) const { return MulDiv(value, dpi_, 96); }

  std::filesystem::path file_;
  HWND window_{nullptr};
  HFONT font_{nullptr};
  int dpi_{96};
  std::unique_ptr<ember::exchange::UserStore> users_;
  std::unique_ptr<ember::exchange::FileLog> fileLog_;
  std::unique_ptr<ember::exchange::YuxingHostFactory> hosts_;
  std::unique_ptr<ember::exchange::Registration> registration_;
  std::unique_ptr<ember::exchange::SiteServer> site_;
  std::unique_ptr<LineServer> server_;
  Config runningConfig_;
  std::mutex logMutex_;
  std::deque<std::string> pendingLog_;
  // 两个表格的数据（虚拟列表，由 LVN_GETDISPINFO 取文字）
  std::vector<std::array<std::wstring, 4>> lineRows_;
  std::vector<std::array<std::wstring, 2>> logRows_;
  std::wstring statusText_;
};

HWND ExchangeWindow::makeControl(const wchar_t* className, const wchar_t* text, DWORD style, int x, int y, int width, int height, int id, DWORD exStyle) {
  HWND control = CreateWindowExW(exStyle, className, text, WS_CHILD | WS_VISIBLE | style, scaled(x), scaled(y), scaled(width), scaled(height), window_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
  SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
  return control;
}

bool ExchangeWindow::create(HINSTANCE instance) {
  dpi_ = static_cast<int>(GetDpiForSystem());
  NONCLIENTMETRICSW metrics{};
  metrics.cbSize = sizeof(metrics);
  SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0);
  font_ = CreateFontIndirectW(&metrics.lfMessageFont);

  WNDCLASSEXW windowClass{};
  windowClass.cbSize = sizeof(windowClass);
  windowClass.lpfnWndProc = [](HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) -> LRESULT {
    ExchangeWindow* self = reinterpret_cast<ExchangeWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
      self = static_cast<ExchangeWindow*>(reinterpret_cast<CREATESTRUCTW*>(lparam)->lpCreateParams);
      self->window_ = hwnd;
      SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    return self != nullptr ? self->handle(message, wparam, lparam) : DefWindowProcW(hwnd, message, wparam, lparam);
  };
  windowClass.hInstance = instance;
  windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  windowClass.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
  windowClass.lpszClassName = L"EmberExchangeWindow";
  windowClass.hIcon = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(kIconResource), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0));
  windowClass.hIconSm = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(kIconResource), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0));
  if (RegisterClassExW(&windowClass) == 0 || !registerDialogClass(instance)) return false;

  RECT frame{0, 0, scaled(kClientWidth), scaled(kClientHeight)};
  AdjustWindowRectEx(&frame, WS_OVERLAPPEDWINDOW & ~WS_MAXIMIZEBOX & ~WS_THICKFRAME, FALSE, 0);
  CreateWindowExW(0, windowClass.lpszClassName, L"Ember 仿真电话局服务端", WS_OVERLAPPEDWINDOW & ~WS_MAXIMIZEBOX & ~WS_THICKFRAME, CW_USEDEFAULT, CW_USEDEFAULT, frame.right - frame.left, frame.bottom - frame.top, nullptr, nullptr, instance, this);
  return window_ != nullptr;
}

void ExchangeWindow::layoutControls() {
  // 左列：三行设置；右列：服务号码表与启动按钮
  makeControl(L"STATIC", L"监听地址", 0, 10, 13, 56, 18, 0);
  makeControl(L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, 68, 10, 110, 22, kAddress, WS_EX_CLIENTEDGE);
  makeControl(L"STATIC", L"端口", 0, 188, 13, 56, 18, 0);
  makeControl(L"EDIT", L"", WS_TABSTOP | ES_NUMBER, 246, 10, 48, 22, kPort, WS_EX_CLIENTEDGE);

  makeControl(L"STATIC", L"起始号码", 0, 10, 41, 56, 18, 0);
  makeControl(L"EDIT", L"", WS_TABSTOP | ES_NUMBER, 68, 38, 56, 22, kFirstNumber, WS_EX_CLIENTEDGE);
  makeControl(L"STATIC", L"最大线路", 0, 188, 41, 56, 18, 0);
  makeControl(L"EDIT", L"", WS_TABSTOP | ES_NUMBER, 246, 38, 48, 22, kMaxLines, WS_EX_CLIENTEDGE);

  makeControl(L"STATIC", L"同址使用", 0, 10, 69, 56, 18, 0);
  makeControl(L"EDIT", L"", WS_TABSTOP | ES_NUMBER, 68, 66, 40, 22, kMaxPerAddress, WS_EX_CLIENTEDGE);
  makeControl(L"STATIC", L"同址登记", 0, 116, 69, 56, 18, 0);
  makeControl(L"EDIT", L"", WS_TABSTOP | ES_NUMBER, 174, 66, 40, 22, kMaxIdlePerAddress, WS_EX_CLIENTEDGE);
  makeControl(L"BUTTON", L"用户管理…", WS_TABSTOP, 222, 65, 74, 24, kUsers);

  makeControl(L"STATIC", L"站点端口", 0, 10, 97, 56, 18, 0);
  makeControl(L"EDIT", L"", WS_TABSTOP | ES_NUMBER, 68, 94, 56, 22, kSitePort, WS_EX_CLIENTEDGE);
  makeControl(L"BUTTON", L"浏览内网地址", WS_TABSTOP | BS_AUTOCHECKBOX, 188, 95, 106, 20, kBrowsePrivate);

  makeControl(L"STATIC", L"服务号码（每行：号码 应答数量）", 0, 306, 13, 244, 18, 0);
  makeControl(L"EDIT", L"", WS_TABSTOP | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN, 306, 32, 244, 48, kServices, WS_EX_CLIENTEDGE);

  makeControl(L"STATIC", L"", SS_CENTERIMAGE, 306, 88, 244, 26, kStatus);

  const auto makeTable = [this](int id, int y, int height, const wchar_t* const* titles, const int* widths, int count) {
    HWND table = makeControl(WC_LISTVIEWW, L"", WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_OWNERDATA, 10, y, 540, height, id, WS_EX_CLIENTEDGE);
    ListView_SetExtendedListViewStyle(table, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);
    for (int index = 0; index < count; ++index) {
      LVCOLUMNW column{};
      column.mask = LVCF_TEXT | LVCF_WIDTH;
      column.pszText = const_cast<wchar_t*>(titles[index]);
      column.cx = scaled(widths[index]);
      ListView_InsertColumn(table, index, &column);
    }
  };
  const wchar_t* const lineTitles[] = {L"号码", L"状态", L"摘机", L"对方"};
  const int lineWidths[] = {110, 64, 44, 300};
  makeTable(kList, 122, 116, lineTitles, lineWidths, 4);
  const wchar_t* const logTitles[] = {L"时间", L"消息"};
  const int logWidths[] = {64, 455};
  makeTable(kLog, 246, 120, logTitles, logWidths, 2);
}

void ExchangeWindow::fill(const Config& config) {
  SetDlgItemTextW(window_, kAddress, widen(config.listenAddress).c_str());
  SetDlgItemInt(window_, kPort, config.port, FALSE);
  SetDlgItemInt(window_, kFirstNumber, config.firstUserNumber, FALSE);
  SetDlgItemInt(window_, kMaxLines, config.maxLines, FALSE);
  SetDlgItemInt(window_, kMaxPerAddress, config.maxLinesPerAddress, FALSE);
  SetDlgItemInt(window_, kMaxIdlePerAddress, config.maxIdlePerAddress, FALSE);
  SetDlgItemInt(window_, kSitePort, config.sitePort, FALSE);
  CheckDlgButton(window_, kBrowsePrivate, config.browsePrivateAddresses ? BST_CHECKED : BST_UNCHECKED);
  std::string services;
  for (const ServiceConfig& service : config.services) services += service.number + " " + std::to_string(service.modems) + "\r\n";
  SetDlgItemTextW(window_, kServices, widen(services).c_str());
}

std::wstring ExchangeWindow::text(int id) const {
  const int length = GetWindowTextLengthW(GetDlgItem(window_, id));
  std::wstring result(static_cast<std::size_t>(length) + 1, L'\0');
  GetDlgItemTextW(window_, id, result.data(), length + 1);
  result.resize(static_cast<std::size_t>(length));
  return result;
}

bool ExchangeWindow::readConfig(Config& config, std::string& problem) {
  const auto number = [this](int id) -> unsigned {
    try {
      return static_cast<unsigned>(std::stoul(text(id)));
    } catch (const std::exception&) {
      return 0;
    }
  };
  config.listenAddress = narrow(text(kAddress));
  const unsigned port = number(kPort);
  config.port = port > 65535 ? 0 : static_cast<std::uint16_t>(port);
  config.firstUserNumber = number(kFirstNumber);
  config.maxLines = number(kMaxLines);
  config.maxLinesPerAddress = number(kMaxPerAddress);
  config.maxIdlePerAddress = number(kMaxIdlePerAddress);
  const unsigned sitePort = number(kSitePort);
  config.sitePort = sitePort > 65535 ? 0 : static_cast<std::uint16_t>(sitePort);
  config.browsePrivateAddresses = IsDlgButtonChecked(window_, kBrowsePrivate) == BST_CHECKED;
  config.services.clear();
  std::istringstream lines(narrow(text(kServices)));
  std::string line;
  while (std::getline(lines, line)) {
    std::istringstream words(line);
    ServiceConfig service;
    if (!(words >> service.number)) continue;
    if (!(words >> service.modems)) service.modems = 4;
    config.services.push_back(std::move(service));
  }
  return ember::exchange::validateConfig(config, problem);
}

void ExchangeWindow::load() {
  bool exists = false;
  std::string problem;
  auto config = ember::exchange::loadConfig(file_, exists, problem);
  if (!config) {
    error("配置文件 " + file_.string() + " 不合格：" + problem + "\n改用默认设置。");
    config = Config{};
  }
  fill(*config);
}

void ExchangeWindow::error(const std::string& message) { MessageBoxW(window_, widen(message).c_str(), L"Ember 仿真电话局服务端", MB_OK | MB_ICONWARNING); }

void ExchangeWindow::note(const std::string& text) {
  if (fileLog_) fileLog_->write(text);
  std::lock_guard lock(logMutex_);
  pendingLog_.push_back(text);
}

void ExchangeWindow::stop(const std::wstring& status) {
  if (server_) {
    note("电话局停止");
    site_.reset();
    server_->stop();
    server_.reset();
    hosts_.reset();
  }
  registration_.reset();
  ListView_SetItemCountEx(GetDlgItem(window_, kList), 0, 0);
  lineRows_.clear();
  statusText_ = status;
  SetDlgItemTextW(window_, kStatus, status.c_str());
}

bool ExchangeWindow::start(const Config& config, std::string& problem) {
  if (!ember::exchange::saveConfig(file_, config, problem)) {
    problem = "无法保存设置：" + problem;
    return false;
  }
  const std::filesystem::path directory = dataDirectory();
  std::string message;
  if (!ensureUsers(problem) || !ember::exchange::prepareYuxingData(*users_, directory, message, problem)) {
    problem = "无法准备服务数据：" + problem;
    return false;
  }
  hosts_ = std::make_unique<ember::exchange::YuxingHostFactory>(*users_, directory);
  hosts_->setLogger([this](const std::string& line) { note(line); });
  hosts_->setBrowsePrivateAddresses(config.browsePrivateAddresses);
  server_ = std::make_unique<LineServer>(config, *hosts_);
  if (!message.empty()) note(message);
  server_->setLogger([this](const std::string& line) { note(line); });
  if (!server_->start(problem)) {
    server_.reset();
    hosts_.reset();
    problem = "无法启动：" + problem;
    return false;
  }
  if (config.sitePort != 0) {
    std::string siteProblem;
    registration_ = std::make_unique<ember::exchange::Registration>(*users_, [this](const std::string& line) { note(line); });
    site_ = std::make_unique<ember::exchange::SiteServer>(hosts_->site(), config.listenAddress, config.sitePort);
    site_->setPostHandler("/register", [this](const ember::exchange::FormFields& fields, const std::string& peer) { return registration_->submit(fields, peer); });
    if (site_->start(siteProblem)) {
      note("站点开始监听 " + config.listenAddress + ":" + std::to_string(config.sitePort));
    } else {
      note("站点无法监听：" + siteProblem);
      site_.reset();
    }
  }
  runningConfig_ = config;
  refresh();
  return true;
}

void ExchangeWindow::apply() {
  Config config;
  std::string problem;
  if (!readConfig(config, problem)) {
    note("设置不合格：" + problem + (server_ ? "，仍用原来的设置" : ""));
    if (server_) fill(runningConfig_);
    return;
  }
  if (server_ && config == runningConfig_) return;
  stop(L"未运行");
  if (!start(config, problem)) {
    note(problem);
    stop(L"未运行：改设置会重试");
  }
}

void ExchangeWindow::autoStart() {
  Config config;
  std::string problem;
  if (!readConfig(config, problem) || !start(config, problem)) {
    note(problem);
    stop(L"未运行：改设置会重试");
    error(problem);
  }
}

bool ExchangeWindow::ensureUsers(std::string& problem) {
  if (users_) return true;
  auto users = std::make_unique<ember::exchange::UserStore>(dataDirectory() / "users.json");
  if (!users->load(problem)) return false;
  users_ = std::move(users);
  return true;
}

void ExchangeWindow::manageUsers() {
  std::string problem;
  if (!ensureUsers(problem)) {
    error("无法读取用户表：" + problem);
    return;
  }
  runUsersDialog(window_, Look{font_, dpi_}, *users_);
}

void ExchangeWindow::appendLog(const std::string& line) {
  HWND log = GetDlgItem(window_, kLog);
  SYSTEMTIME now;
  GetLocalTime(&now);
  wchar_t stamp[16];
  swprintf(stamp, 16, L"%02d:%02d:%02d", now.wHour, now.wMinute, now.wSecond);
  logRows_.push_back({stamp, widen(line)});
  if (logRows_.size() > kMaxLogRows) {
    logRows_.erase(logRows_.begin(), logRows_.begin() + static_cast<std::ptrdiff_t>(logRows_.size() - kMaxLogRows));
    ListView_SetItemCountEx(log, static_cast<int>(logRows_.size()), LVSICF_NOSCROLL);
  } else {
    ListView_SetItemCountEx(log, static_cast<int>(logRows_.size()), LVSICF_NOINVALIDATEALL | LVSICF_NOSCROLL);
  }
  ListView_EnsureVisible(log, static_cast<int>(logRows_.size()) - 1, FALSE);
}

void ExchangeWindow::refresh() {
  std::deque<std::string> lines;
  {
    std::lock_guard lock(logMutex_);
    lines.swap(pendingLog_);
  }
  SendMessageW(GetDlgItem(window_, kLog), WM_SETREDRAW, FALSE, 0);
  for (const std::string& line : lines) appendLog(line);
  SendMessageW(GetDlgItem(window_, kLog), WM_SETREDRAW, TRUE, 0);
  if (!lines.empty()) InvalidateRect(GetDlgItem(window_, kLog), nullptr, FALSE);
  if (!server_) return;
  const LineServer::Snapshot snapshot = server_->snapshot();
  std::vector<std::array<std::wstring, 4>> rows;
  for (const Switch::LineInfo& info : snapshot.lines) {
    rows.push_back({info.number.empty() ? L"服务 " + widen(info.service) : widen(info.number), stateText(info.state), info.offHook ? L"是" : L"否", widen(info.peer)});
  }
  // 只重画内容变了的行，行数变了才整表刷新
  HWND list = GetDlgItem(window_, kList);
  if (rows.size() != lineRows_.size()) {
    lineRows_ = std::move(rows);
    ListView_SetItemCountEx(list, static_cast<int>(lineRows_.size()), LVSICF_NOSCROLL);
  } else {
    for (std::size_t index = 0; index < rows.size(); ++index) {
      if (rows[index] == lineRows_[index]) continue;
      lineRows_[index] = std::move(rows[index]);
      ListView_RedrawItems(list, static_cast<int>(index), static_cast<int>(index));
    }
  }
  const std::wstring status = L"运行中：已登记 " + std::to_wstring(snapshot.registered) + L" 根用户线";
  if (status != statusText_) {
    statusText_ = status;
    SetDlgItemTextW(window_, kStatus, status.c_str());
  }
}

LRESULT ExchangeWindow::onNotify(NMHDR* header) {
  if (header->code != LVN_GETDISPINFOW || (header->idFrom != kList && header->idFrom != kLog)) return 0;
  NMLVDISPINFOW* info = reinterpret_cast<NMLVDISPINFOW*>(header);
  if ((info->item.mask & LVIF_TEXT) == 0 || info->item.iItem < 0) return 0;
  const std::size_t row = static_cast<std::size_t>(info->item.iItem);
  const std::size_t column = static_cast<std::size_t>(info->item.iSubItem);
  if (header->idFrom == kList) {
    if (row < lineRows_.size() && column < 4) info->item.pszText = const_cast<wchar_t*>(lineRows_[row][column].c_str());
  } else if (row < logRows_.size() && column < 2) {
    info->item.pszText = const_cast<wchar_t*>(logRows_[row][column].c_str());
  }
  return 0;
}

LRESULT ExchangeWindow::handle(UINT message, WPARAM wparam, LPARAM lparam) {
  switch (message) {
    case WM_CREATE:
      layoutControls();
      load();
      fileLog_ = std::make_unique<ember::exchange::FileLog>(dataDirectory() / "logs");
      note("电话局程序启动，" + ember::exchange::exchangeVersionLine() + "，日志文件 " + fileLog_->todayFileText());
      SetTimer(window_, kTimer, 500, nullptr);
      PostMessageW(window_, WM_APP, 0, 0);
      return 0;
    case WM_APP:
      autoStart();
      return 0;
    case WM_COMMAND:
      if (HIWORD(wparam) == EN_KILLFOCUS && LOWORD(wparam) >= kAddress && LOWORD(wparam) <= kServices) apply();
      if (LOWORD(wparam) == kUsers && HIWORD(wparam) == BN_CLICKED) manageUsers();
      if (LOWORD(wparam) == kBrowsePrivate && HIWORD(wparam) == BN_CLICKED) apply();
      return 0;
    case WM_NOTIFY:
      return onNotify(reinterpret_cast<NMHDR*>(lparam));
    case WM_TIMER:
      if (wparam == kTimer) refresh();
      return 0;
    case WM_CLOSE:
      DestroyWindow(window_);
      return 0;
    case WM_DESTROY:
      KillTimer(window_, kTimer);
      site_.reset();
      if (server_) {
        server_->stop();
        server_.reset();
      }
      PostQuitMessage(0);
      return 0;
    default:
      return DefWindowProcW(window_, message, wparam, lparam);
  }
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
  SetProcessDPIAware();
  INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_LISTVIEW_CLASSES};
  InitCommonControlsEx(&controls);
  wchar_t path[MAX_PATH] = {};
  GetModuleFileNameW(nullptr, path, MAX_PATH);
  ExchangeWindow window(std::filesystem::path(path).parent_path() / "ember-exchange-data" / "config.json");
  if (!window.create(instance)) return 1;
  ShowWindow(window.handle(), show);
  MSG message;
  while (GetMessageW(&message, nullptr, 0, 0) > 0) {
    if (!IsDialogMessageW(window.handle(), &message)) {
      TranslateMessage(&message);
      DispatchMessageW(&message);
    }
  }
  return static_cast<int>(message.wParam);
}
