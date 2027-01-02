/*
 * ------------------------------------------------------------------------
 * 名称：application.cpp
 * 说明：组装根的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-19
 * 备注：局部对象按“被依赖的先创建”的顺序声明，退出时按相反顺序销毁：窗口与界面线程最后销毁，核心与请求路由在界面状态服务之前销毁；
 *       主题与界面大小像语言一样启动时直接读首选项文件，主窗口按保存的外观创建并立即显示，不等核心；
 *       核心就绪后主题同步再核对一次并跟随后续改动；.nes 与 .enes 文件关联的登记在窗口显示之后做，不占启动时间。
 * ------------------------------------------------------------------------
 */

#include "bootstrap/application.hpp"

#include <windows.h>
#include <windowsx.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "bootstrap/dialog-confirmation.hpp"
#include "bootstrap/dialog-host.hpp"
#include "bootstrap/third-party-notices.hpp"
#include "bootstrap/update-apply.hpp"
#include "bootstrap/user-data-move.hpp"
#include "entry/cartridges/cartridge-handlers.hpp"
#include "entry/cheats/cheat-handlers.hpp"
#include "entry/filemanager/filemanager-handlers.hpp"
#include "entry/machines/machine-handlers.hpp"
#include "entry/main-requests/main-request-router.hpp"
#include "entry/mappers/mapper-handlers.hpp"
#include "entry/media/media-handlers.hpp"
#include "entry/movie/movie-handlers.hpp"
#include "entry/preferences/preference-handlers.hpp"
#include "entry/states/state-handlers.hpp"
#include "entry/preferences/theme-sync.hpp"
#include "entry/system/system-handlers.hpp"
#include "infra/clipboard/system-file-clipboard.hpp"
#include "infra/core-client/in-process-core-gateway.hpp"
#include "infra/core-client/latest-frame-slot.hpp"
#include "infra/dialogs/remembering-file-dialog.hpp"
#include "infra/input/system-gamepad-reader.hpp"
#include "infra/skins/disk-skin-store.hpp"
#include "infra/skins/wic-image-decoder.hpp"
#include "infra/skins/zip-skin-package.hpp"
#include "infra/directories/explorer-directory.hpp"
#include "infra/directories/explorer-directory-opener.hpp"
#include "infra/display/screen-host-adapter.hpp"
#include "infra/dragdrop/ole-disk-drag-host.hpp"
#include "infra/dropped-files/memory-dropped-files-service.hpp"
#include "infra/help/archive-help-site.hpp"
#include "infra/help/local-help-viewer.hpp"
#include "infra/help/unavailable-help-viewer.hpp"
#include "infra/last-directories/file-last-directories-service.hpp"
#include "infra/links/shell-external-links.hpp"
#include "infra/logging/file-error-logger-adapter.hpp"
#include "infra/machines/http-rom-archive.hpp"
#include "infra/plugins/bundled-plugins.hpp"
#include "infra/recent-cartridges/file-recent-cartridges-service.hpp"
#include "infra/resources/zip-archive.hpp"
#include "infra/shell-state/file-shell-state-service.hpp"
#include "infra/updates/engine-app-updater.hpp"
#include "infra/updates/signed-exe-update-engine.hpp"
#include "infra/updates/winhttp-update-transport.hpp"
#include "platform/network/https-client.hpp"
#include "infra/user-data/user-data-location-adapter.hpp"
#include "logic/cheats/cheats-controller.hpp"
#include "logic/cheats/cheats-module.hpp"
#include "logic/debug/debug-controller.hpp"
#include "logic/devices/device-settings-controller.hpp"
#include "logic/devices/devices-module.hpp"
#include "logic/debug/debug-module.hpp"
#include "logic/filemanager/filemanager-controller.hpp"
#include "logic/filemanager/filemanager-module.hpp"
#include "logic/input/input-controller.hpp"
#include "logic/media/media-controller.hpp"
#include "logic/media/media-module.hpp"
#include "logic/modem/modem-module.hpp"
#include "logic/modem/phone-line-controller.hpp"
#include "logic/input/gamepad-settings-controller.hpp"
#include "logic/skins/skin-controller.hpp"
#include "logic/skins/skin-module.hpp"
#include "logic/input/input-module.hpp"
#include "logic/machines/rom-controller.hpp"
#include "logic/machines/machines-module.hpp"
#include "logic/mappers/mappers-controller.hpp"
#include "logic/mappers/mappers-module.hpp"
#include "logic/preferences/preferences-controller.hpp"
#include "logic/preferences/preferences-module.hpp"
#include "logic/preferences/user-data-controller.hpp"
#include "logic/runtime/runtime-controller.hpp"
#include "logic/runtime/runtime-module.hpp"
#include "logic/shell/language-rules.hpp"
#include "logic/shell/shell-controller.hpp"
#include "logic/shell/shell-module.hpp"
#include "logic/system/about-controller.hpp"
#include "logic/system/auto-update-check.hpp"
#include "logic/system/release-notes-prompt.hpp"
#include "logic/system/system-module.hpp"
#include "logic/system/update-controller.hpp"
#include "platform/clipboard/clipboard-text.hpp"
#include "platform/dialogs/message-box.hpp"
#include "platform/dialogs/system-dialogs.hpp"
#include "platform/dragdrop/file-drag.hpp"
#include "platform/files/directory-access.hpp"
#include "platform/files/json-file-reader.hpp"
#include "platform/files/json-file-store.hpp"
#include "platform/files/known-folders.hpp"
#include "platform/locale/system-language.hpp"
#include "platform/files/user-data-location.hpp"
#include "platform/logging/file-error-logger.hpp"
#include "platform/process/environment.hpp"
#include "platform/process/command-line.hpp"
#include "platform/process/single-instance.hpp"
#include "platform/resources/embedded-archive.hpp"
#include "platform/shell/file-association.hpp"
#include "platform/shell/url-opener.hpp"
#include "platform/text/wide-text.hpp"
#include "platform/theme/system-theme.hpp"
#include "platform/threading/ui-thread.hpp"
#include "platform/window/app-icon.hpp"
#include "platform/window/frameless-frame.hpp"
#include "platform/window/window-modes.hpp"
#include "platform/window/window-placement.hpp"
#include "win32/ui/translation.hpp"
#include "win32/ui/window.hpp"
#include "shared/i18n/i18n.hpp"
#include "shared/preferences/allow-multiple-instances.hpp"
#include "shared/preferences/appearance-choice.hpp"
#include "shared/preferences/language-choice.hpp"
#include "shared/screen/screen-layout.hpp"
#include "shared/shortcut/shortcut.hpp"
#include "shared/update/update-policy.hpp"
#include "shared/update/update-public-key.hpp"
#include "ui/media/media-panel-content.hpp"
#include "ui/media/printer-popup-content.hpp"
#include "ui/filemanager/filemanager-content.hpp"
#include "ui/cheats/cheat-editor-content.hpp"
#include "ui/cheats/cheats-content.hpp"
#include "ui/devices/device-settings-content.hpp"
#include "ui/input/gamepad-settings-content.hpp"
#include "ui/skins/skin-manager-content.hpp"
#include "ui/machines/machines-content.hpp"
#include "ui/machines/rom-version-content.hpp"
#include "ui/modem/phone-line-content.hpp"
#include "ui/mappers/mappers-content.hpp"
#include "ui/preferences/preferences-content.hpp"
#include "ui/runtime/runtime-panel-content.hpp"
#include "ui/runtime/screen-widget.hpp"
#include "ui/shell/app-logo.hpp"
#include "ui/shell/main-window-view.hpp"
#include "ui/shell/shell-view.hpp"
#include "ui/system/about-content.hpp"

namespace ember::win32::bootstrap {

using ::ember::i18n::tr;
using ::ember::i18n::trf;

namespace {

/** 窗口标题（任务栏与系统菜单里的名字）。 */
constexpr const wchar_t* kWindowTitle = L"Ember";
/**
 * 窗口创建时的初始大小（逻辑像素），启动时随即按保存的窗口大小（没有则按 kStartScreenSize）重设；
 * 最小尺寸另按画面的 1 倍算。
 */
constexpr double kWindowWidth = 524;
// 高度 = 标题栏 36 + 系统栏 32 + 画面框高（宽 524 按 8:7 像素比即 128:105 算出 431.48），
// 不取整：显示区高度与画面框正好相等，画面上下不留黑边（取整成 500 会多出约 0.5，上下各留一条黑线）
constexpr double kWindowHeight = 36 + 32 + kWindowWidth * 105 / 128;
/** 没有保存的窗口大小时，启动窗口用的画面倍数。 */
constexpr int kStartScreenSize = 3;
/** 主进程错误的错误码。 */
constexpr const char* kMainErrorCode = "shell.mainError";
/** 升级地址：自有域名 fcdev.cn 下的 updates/ember/windows/（里面有 latest.json 与 Ember-<版本号>.exe）；只写在这里，界面与首选项都不能指定。 */
constexpr const char* kUpdateFeedUrl = "https://fcdev.cn/updates/ember/windows";
/** 环境变量 EMBER_UPDATE_FEED_URL 可以改用别的升级地址（只接受 https 或指向 127.0.0.1 的 http，本地演练升级流程用；签名照常校验，换了地址也无法让程序接受没签名的文件）。 */
constexpr const char* kUpdateFeedOverrideVariable = "EMBER_UPDATE_FEED_URL";
/** ROM 包的下载地址：与升级同域名，对象存储里的 updates/ember/roms.zip（里面是各机型的 .rom 文件）；只写在这里，界面与首选项都不能指定。 */
constexpr const char* kRomPackUrl = "https://fcdev.cn/updates/ember/roms.zip";
/** 自动检查更新与启动的间隔（毫秒）。 */
constexpr unsigned kAutoUpdateDelayMilliseconds = 5000;
/** 是否开启升级：只有发布配置（npm run package:win）才开启，开发与测试的构建不升级。 */
#ifdef EMBER_APP_UPDATES
constexpr bool kUpdatesEnabled = true;
#else
constexpr bool kUpdatesEnabled = false;
#endif

/** 主题来源转成要显示的主题；跟随系统时读系统设置。 */
::win32::ui::ThemeName resolveTheme(entry::ThemeSource source) {
  switch (source) {
    case entry::ThemeSource::Dark:
      return ::win32::ui::ThemeName::Dark;
    case entry::ThemeSource::Light:
      return ::win32::ui::ThemeName::Light;
    case entry::ThemeSource::System:
      break;
  }
  return platform::systemUsesLightTheme() ? ::win32::ui::ThemeName::Light : ::win32::ui::ThemeName::Dark;
}

::win32::ui::TitleBarHit toTitleBarHit(platform::FrameHit hit) {
  switch (hit) {
    case platform::FrameHit::Caption:
      return ::win32::ui::TitleBarHit::Caption;
    case platform::FrameHit::Minimize:
      return ::win32::ui::TitleBarHit::Minimize;
    case platform::FrameHit::Maximize:
      return ::win32::ui::TitleBarHit::Maximize;
    case platform::FrameHit::Close:
      return ::win32::ui::TitleBarHit::Close;
    case platform::FrameHit::Client:
      break;
  }
  return ::win32::ui::TitleBarHit::Client;
}

platform::FrameHit toFrameHit(::win32::ui::TitleBarHit hit) {
  switch (hit) {
    case ::win32::ui::TitleBarHit::Caption:
      return platform::FrameHit::Caption;
    case ::win32::ui::TitleBarHit::Minimize:
      return platform::FrameHit::Minimize;
    case ::win32::ui::TitleBarHit::Maximize:
      return platform::FrameHit::Maximize;
    case ::win32::ui::TitleBarHit::Close:
      return platform::FrameHit::Close;
    case ::win32::ui::TitleBarHit::Client:
      break;
  }
  return platform::FrameHit::Client;
}

/** 把窗口提到前面：最小化时先还原。 */
void activateWindow(HWND window) {
  if (window == nullptr) return;
  if (IsIconic(window) != FALSE) ShowWindow(window, SW_RESTORE);
  SetForegroundWindow(window);
}

/**
 * 皮肤控制器先于画面宿主创建，预览用的“正在运行的画面”等画面宿主创建后再接上，没接上时没有画面。
 */
class ForwardingSkinFrames final : public contracts::SkinFrameSource {
 public:
  std::function<std::shared_ptr<const contracts::SkinPreviewBitmap>()> onLatest;
  [[nodiscard]] std::shared_ptr<const contracts::SkinPreviewBitmap> latestFrame() override { return onLatest ? onLatest() : nullptr; }
};

/** 外壳的三个端口先于主窗口创建，它们的实现（窗口模式、通知）要等窗口与界面创建之后才有，所以用转发器先占位。 */
class ForwardingWindowControl final : public contracts::ShellWindowControl {
 public:
  platform::WindowModes* target{nullptr};
  std::function<void()> onQuit;
  /** 把窗口调成画面为整数倍尺寸的大小；窗口创建后才有值。 */
  std::function<void(int)> onScreenSize;
  /** 设置画面比例并保存：运行控制器创建后才有值。 */
  std::function<void(shared::ScreenAspect)> onScreenAspect;
  /** 设置画面色彩并保存：运行控制器创建后才有值。 */
  std::function<void(shared::ScreenColor)> onScreenColor;
  /** 设置画面效果与电视效果并保存：运行控制器创建后才有值。 */
  std::function<void(shared::ScreenFilter)> onScreenFilter;
  std::function<void(shared::TvEffect)> onTvEffect;
  void toggleFullScreen() override {
    if (target != nullptr) target->toggleFullScreen();
  }
  void toggleAlwaysOnTop() override {
    if (target != nullptr) target->toggleAlwaysOnTop();
  }
  void setScreenSize(int multiple) override {
    if (onScreenSize) onScreenSize(multiple);
  }
  void setScreenAspect(shared::ScreenAspect aspect) override {
    if (onScreenAspect) onScreenAspect(aspect);
  }
  void setScreenColor(shared::ScreenColor color) override {
    if (onScreenColor) onScreenColor(color);
  }
  void setScreenFilter(shared::ScreenFilter filter) override {
    if (onScreenFilter) onScreenFilter(filter);
  }
  void setTvEffect(shared::TvEffect effect) override {
    if (onTvEffect) onTvEffect(effect);
  }
  void quit() override {
    if (onQuit) onQuit();
  }
};

class ForwardingNotifier final : public contracts::ShellNotifier {
 public:
  contracts::ShellNotifier* target{nullptr};
  void notify(const std::string& text, contracts::NotificationLevel level, contracts::NotificationAction action) override {
    if (target != nullptr) target->notify(text, level, std::move(action));
  }
};

/** 外壳的定时器用界面线程的一次性定时器。 */
class UiThreadTimer final : public contracts::ShellTimer {
 public:
  platform::UiThread* target{nullptr};
  unsigned schedule(unsigned milliseconds, std::function<void()> task) override { return target->postDelayed(milliseconds, std::move(task)); }
  void cancel(unsigned id) override { target->cancelDelayed(id); }
};

/** 当前的修饰键（Ctrl、Shift、Alt）。 */
unsigned currentModifiers() {
  unsigned modifiers = 0;
  if ((GetKeyState(VK_SHIFT) & 0x8000) != 0) modifiers |= shared::kShortcutShift;
  if ((GetKeyState(VK_CONTROL) & 0x8000) != 0) modifiers |= shared::kShortcutCtrl;
  if ((GetKeyState(VK_MENU) & 0x8000) != 0) modifiers |= shared::kShortcutAlt;
  return modifiers;
}

}  // namespace

int runApplication(const shared::LaunchArguments& launch) {
  // 移动用户数据的运行方式：只做移动并重新启动，不打开窗口
  if (launch.moveUserData) return runUserDataMove(launch);
  // 应用升级的运行方式：暂存的新程序覆盖旧程序并启动它，不打开窗口
  if (launch.applyUpdateTarget) return runUpdateApply(launch);

  // 控件库自带的文字（通知、关闭等）经程序的语言包翻译
  ::win32::ui::setTextTranslator([](const char* source) { return tr(source); });
  // 读到保存的语言选择之前，先按系统语言显示（下面的启动错误提示用得到）
  const auto startupLanguage = ::ember::i18n::matchLanguage(platform::systemLanguageTags());
  ::ember::i18n::setLanguage(startupLanguage);
  ::win32::ui::setTextLanguage(::ember::i18n::tagOf(startupLanguage));

  // 用户数据目录：启动参数指定的优先；否则软件所在目录旁有 ember-data 目录时用它，没有就用应用数据目录
  const std::filesystem::path profileDirectory = platform::defaultUserDataDirectory();
  const std::filesystem::path executable = platform::executablePath();
  platform::UserDataResolution resolution = platform::resolveUserDataDirectory(executable.parent_path(), profileDirectory);
  if (launch.userDataDirectory) resolution.directory = platform::pathFromUtf8(*launch.userDataDirectory);
  std::filesystem::path userData = resolution.directory;
  if (userData.empty()) {
    platform::showErrorMessage("Ember", tr("无法启动：找不到用户数据目录。"));
    return 1;
  }
  std::error_code ignored;
  if (const auto absolute = std::filesystem::absolute(userData, ignored); !ignored) userData = absolute;
  resolution.directory = userData;

  platform::UiThread ui;
  /** 主窗口句柄：单实例的通知与文件选择窗口的父窗口都用它，窗口创建后才有值。 */
  HWND mainWindow = nullptr;

  // 单实例：首选项里允许同时运行多个实例时不取锁；这时核心还没启动，所以直接读首选项文件
  const auto preferences = platform::readJsonFile(userData / "config" / "preferences.json");
  // 界面语言：按首选项里保存的选择（跟随系统或某种语言），核心与外壳共用同一个进程的语言
  {
    const auto language = logic::resolveLanguageChoice(preferences ? shared::readLanguageChoice(*preferences) : std::string(logic::kLanguageSystem), platform::systemLanguageTags());
    ::ember::i18n::setLanguage(language);
    ::win32::ui::setTextLanguage(::ember::i18n::tagOf(language));
  }
  /** 打开卡带：核心建好后才有值；双击 .nes 或 .enes 文件时已有实例用它打开后启动进程传来的卡带。 */
  std::function<void(const std::string& path)> openCartridge;
  std::optional<platform::SingleInstance> singleInstance;
  if (!(preferences && shared::readAllowMultipleInstances(*preferences))) {
    singleInstance.emplace(userData, [&mainWindow, &openCartridge](const std::wstring& workingDirectory, const std::wstring& commandLine) {
      activateWindow(mainWindow);
      const shared::LaunchArguments second = shared::parseLaunchArguments(platform::splitCommandLine(commandLine));
      if (!second.cartridgePath || !openCartridge) return;
      // 相对路径按后启动进程的当前目录算
      std::filesystem::path path = platform::pathFromUtf8(*second.cartridgePath);
      if (path.is_relative()) path = std::filesystem::path(workingDirectory) / path;
      openCartridge(platform::pathToUtf8(path));
    });
    switch (singleInstance->acquire()) {
      case platform::SingleInstanceResult::Acquired:
        break;
      case platform::SingleInstanceResult::NotifiedExisting:
        return 0;
      case platform::SingleInstanceResult::InUse:
        platform::showErrorMessage("Ember", tr("无法启动：这份用户数据正在被另一个 Ember 使用，但它没有响应。请先结束它再启动。"));
        return 1;
    }
  }

  platform::FileErrorLogger fileLogger(userData / "logs");
  infra::FileErrorLoggerAdapter logger(fileLogger);
  /** 文件存储读写出错时写日志。 */
  const auto reportTo = [&logger](const char* source) {
    return [&logger, source](const std::string& message) { logger.write({std::nullopt, kMainErrorCode, message, nlohmann::json{{"source", source}}}); };
  };

  platform::JsonFileStore shellStateStore(userData / "config" / "shell-state.json", ui, reportTo("shellState"));
  infra::FileShellStateService shellState(shellStateStore);
  platform::JsonFileStore recentStore(userData / "config" / "recent-cartridges.json", ui, reportTo("recentCartridges"));
  infra::FileRecentCartridgesService recentCartridges(recentStore);
  platform::JsonFileStore lastDirectoriesStore(userData / "config" / "last-directories.json", ui, reportTo("lastDirectories"));
  infra::FileLastDirectoriesService lastDirectories(lastDirectoriesStore);
  infra::MemoryDroppedFilesService droppedFiles;

  const platform::SystemDialogs systemDialogs([&mainWindow]() -> void* { return mainWindow; });
  infra::RememberingFileDialog fileDialog(systemDialogs, lastDirectories);
  infra::ExplorerDirectory logDirectory(userData / "logs");
  infra::ExplorerDirectory romDirectory(userData / "roms");
  infra::ExplorerDirectoryOpener directoryOpener;
  // 升级：发布配置里、不是调试会话（带 --debug-port 启动）、且软件所在目录能写（新程序要覆盖当前程序）时才支持，否则状态固定是不支持
  infra::WinHttpUpdateTransport updateTransport;
  infra::SignedExeUpdateEngine::Options updateOptions;
  updateOptions.supported = shared::updatesSupported(kUpdatesEnabled, launch.debugPort.has_value(), platform::canCreateFilesIn(executable.parent_path()));
  updateOptions.feedUrl = kUpdateFeedUrl;
  if (const auto override = platform::environmentVariable(kUpdateFeedOverrideVariable); override && platform::isAllowedHttpUrl(*override)) updateOptions.feedUrl = *override;
  while (!updateOptions.feedUrl.empty() && updateOptions.feedUrl.back() == '/') updateOptions.feedUrl.pop_back();
  updateOptions.currentVersion = EMBER_APP_VERSION;
  updateOptions.stagingDirectory = userData / "updates";
  updateOptions.executable = executable;
  updateOptions.publicModulus.assign(std::begin(shared::kUpdatePublicModulus), std::end(shared::kUpdatePublicModulus));
  updateOptions.publicExponent.assign(std::begin(shared::kUpdatePublicExponent), std::end(shared::kUpdatePublicExponent));
  updateOptions.quit = [&mainWindow] {
    if (mainWindow != nullptr) PostMessageW(mainWindow, WM_CLOSE, 0, 0);
  };
  infra::SignedExeUpdateEngine updateEngine(std::move(updateOptions), ui, updateTransport);
  infra::EngineAppUpdater updater(updateEngine, ui);
  // ROM 包经资源包契约开包，zip 实现只在这里创建注入，machines 模块不引用它
  infra::HttpRomArchive romArchive({kRomPackUrl, userData / "roms-download"}, ui,
                                   [](const unsigned char* data, std::size_t size) -> std::unique_ptr<contracts::ResourceArchive> { return std::make_unique<infra::ZipArchive>(data, size); });
  infra::UserDataLocationAdapter userDataLocation(resolution, launch.userDataDirectory.has_value(), executable, profileDirectory);
  infra::ExplorerDirectory userDataDirectory(userData);
  DialogConfirmation confirmation([&mainWindow]() -> void* { return mainWindow; });

  // 随程序嵌进可执行文件的资源包：预装插件释放到用户数据目录下的 bundled-plugins，帮助文档站点由本机服务直接从包里读
  std::unique_ptr<infra::ZipArchive> resources;
  if (const auto embedded = platform::embeddedResourceArchive()) {
    try {
      resources = std::make_unique<infra::ZipArchive>(embedded->data, embedded->size);
    } catch (const std::runtime_error& error) {
      logger.write({std::nullopt, kMainErrorCode, error.what(), nlohmann::json{{"source", "resources"}}});
    }
  }
  std::optional<std::string> bundledPlugins;
  if (resources) {
    const std::filesystem::path bundledDirectory = userData / "bundled-plugins";
    const std::string error = infra::extractBundledPlugins(*resources, bundledDirectory);
    if (!error.empty()) logger.write({std::nullopt, kMainErrorCode, error, nlohmann::json{{"source", "bundledPlugins"}}});
    std::error_code existsError;
    if (std::filesystem::is_directory(bundledDirectory, existsError)) bundledPlugins = platform::pathToUtf8(bundledDirectory);
  }
  // 帮助文档：有资源包时用本机服务加默认浏览器打开，没有时提示不可用
  infra::ShellExternalLinks externalLinks;
  std::unique_ptr<infra::ArchiveHelpSite> helpSite;
  std::unique_ptr<infra::LocalHelpViewer> localHelp;
  if (resources) {
    helpSite = std::make_unique<infra::ArchiveHelpSite>(*resources);
    localHelp = std::make_unique<infra::LocalHelpViewer>(*helpSite, externalLinks, confirmation, platform::defaultBrowserIsInternetExplorer);
  }
  infra::UnavailableHelpViewer noHelp;
  contracts::HelpViewer& help = localHelp ? static_cast<contracts::HelpViewer&>(*localHelp) : noHelp;
  // 电视皮肤：内置的读自资源包，用户的放在用户数据目录的 skins，选用的皮肤记在 skins/selection.json
  platform::JsonFileStore skinSelectionStore(userData / "skins" / "selection.json", ui, reportTo("skinSelection"));
  infra::DiskSkinStore skinStore(userData / "skins", resources.get(), skinSelectionStore);
  infra::WicImageDecoder skinImageDecoder;
  infra::ZipSkinPackageCodec skinPackages;

  infra::LatestFrameSlot frames(ui);
  infra::InProcessCoreGateway core(infra::InProcessCoreOptions{platform::pathToUtf8(userData), EMBER_APP_VERSION, bundledPlugins, launch.debugPort}, ui, frames, logger);

  entry::MainRequestRouter router(core, logger);
  router.add(entry::createCartridgeHandlers({core, fileDialog, droppedFiles, recentCartridges}));
  router.add(entry::createMachineHandlers({core, fileDialog, romDirectory, romArchive, platform::pathToUtf8(userData / "roms")}));
  router.add(entry::createCheatHandlers({core, fileDialog}));
  router.add(entry::createMapperHandlers({core, fileDialog}));
  router.add(entry::createMediaHandlers({core, fileDialog, droppedFiles, directoryOpener}));
  router.add(entry::createFileManagerHandlers({core, fileDialog, droppedFiles, directoryOpener, shellState, recentCartridges}));
  router.add(entry::createPreferenceHandlers({fileDialog}));
  router.add(entry::createStateHandlers({core, fileDialog}));
  router.add(entry::createMovieHandlers({core, fileDialog}));
  router.add(entry::createSystemHandlers({logDirectory, help, updater}));

  try {
    // 运行与外壳模块：先于主窗口创建，主窗口里的控件销毁时它们还在；画面宿主需要窗口句柄，窗口创建后再创建
    logic::InputController input(core);
    // 皮肤控制器要比订阅它的运行控制器活得久，所以先创建
    logic::SkinController skins(skinStore, skinImageDecoder, skinPackages, fileDialog, confirmation);
    ForwardingSkinFrames skinFrames;
    skins.setFrameSource(skinFrames);
    logic::RuntimeController runtime(router, core, shellState);
    runtime.setClipboardReader([] { return platform::readClipboardText(); });
    // 按键映射的命令经输入端口把物理键交给机器（按下与松开）
    runtime.setKeyInput([&input](const std::string& code, bool down) { input.nativeKey(code, down); });
    runtime.setSkinSource(skins);
    logic::MediaController media(router, core, shellState);
    logic::FileManagerController fileManager(router, core, droppedFiles, confirmation);
    infra::SystemFileClipboard fileClipboard;
    fileManager.setFileClipboard(&fileClipboard);
    infra::OleDiskDragHost diskDragHost;
    logic::PreferencesController preferencesController(router, core);
    logic::RomController romController(router, core, romArchive);
    logic::UserDataController userDataController(userDataLocation, userDataDirectory, confirmation);
    logic::MappersController mappersController(router, core, confirmation);
    logic::CheatsController cheatsController(router, core, confirmation, shellState);
    logic::UpdateController updateController(router, updater);
    logic::AboutController aboutController(router, core, externalLinks, bootstrap::thirdPartyNotices(), std::string(EMBER_APP_BUILD_DATE) + " " + EMBER_APP_BUILD_CLOCK);
    infra::SystemGamepadReader gamepadReader;
    logic::GamepadSettingsController gamepadSettings(router, core, gamepadReader);
    logic::DeviceSettingsController deviceSettings(router, core);
    logic::PhoneLineController phoneLine(router, core, externalLinks);
    logic::DebugController debug(router, core);
    ForwardingWindowControl windowControl;
    windowControl.onScreenAspect = [&runtime](shared::ScreenAspect aspect) { runtime.setScreenAspect(aspect); };
    windowControl.onScreenColor = [&runtime](shared::ScreenColor color) { runtime.setScreenColor(color); };
    windowControl.onScreenFilter = [&runtime](shared::ScreenFilter filter) { runtime.setScreenFilter(filter); };
    windowControl.onTvEffect = [&runtime](shared::TvEffect effect) { runtime.setTvEffect(effect); };
    ForwardingNotifier notifier;
    // 边框与阴影：Windows 11 用系统的（圆角、阴影、边框色由 DWM 画），其余系统自绘；环境变量 EMBER_WIN_FRAME=custom 或 system 可以强制选择（开发期验证用）；主窗口与对话框窗口用同一种
    const auto frameChoice = platform::environmentVariable("EMBER_WIN_FRAME");
    const bool customFrame = frameChoice ? *frameChoice == "custom" : platform::FramelessFrame::prefersCustomFrame();
    confirmation.setCustomFrame(customFrame);
    confirmation.setLogo([] { return std::make_unique<ui::AppLogo>(platform::renderAppIcon); });
    DialogHost dialogs([&mainWindow]() -> void* { return mainWindow; }, [&ui](std::function<void()> task) { ui.post(std::move(task)); }, customFrame);
    auto registry = logic::buildShellRegistry({logic::createShellModule(shellState), logic::createSkinModule(skins), logic::createRuntimeModule(runtime), logic::createMediaModule(media), logic::createFileManagerModule(fileManager), logic::createDebugModule(debug), logic::createPreferencesModule(preferencesController, userDataController), logic::createInputModule(gamepadSettings), logic::createDevicesModule(deviceSettings), logic::createModemModule(phoneLine), logic::createMachinesModule(romController), logic::createCheatsModule(cheatsController), logic::createMappersModule(mappersController), logic::createRuntimeSpeedModule(runtime), logic::createSystemModule(router, updateController, aboutController)});
    dialogs.setDefinitions(registry.dialogs);
    dialogs.setBody(logic::kMachinesDialogId, [&romController] { return std::make_unique<ui::MachinesContent>(romController); }, true);
    dialogs.setBody(logic::kMachineVersionsDialogId, [&romController] { return std::make_unique<ui::RomVersionContent>(romController); }, true);
    dialogs.setBody(logic::kGamepadSettingsDialogId, [&gamepadSettings] { return std::make_unique<ui::GamepadSettingsContent>(gamepadSettings); });
    dialogs.setBody(logic::kSkinManagerDialogId, [&skins] { return std::make_unique<ui::SkinManagerContent>(skins); }, true);
    dialogs.setBody(logic::kDeviceSettingsDialogId, [&deviceSettings] { return std::make_unique<ui::DeviceSettingsContent>(deviceSettings); });
    dialogs.setBody(logic::kFileManagerDialogId, [&fileManager, &diskDragHost] { return std::make_unique<ui::FileManagerContent>(fileManager, diskDragHost); }, true, true);
    // 媒体库的宽度（不含镜像内容展开时多出的部分）在关闭对话框、退出时记到外壳状态里，下次打开沿用
    dialogs.setWidthProvider(logic::kFileManagerDialogId, [&shellState] { return shellState.get().layout.fileManagerWidth; });
    dialogs.setCloseHook(logic::kFileManagerDialogId, [&shellState](platform::DialogWindow& window, ::win32::ui::Widget& body) {
      const double width = window.logicalWidth() - static_cast<ui::FileManagerContent&>(body).imagePaneExtent();
      if (width < shared::kMinWindowExtent || width > shared::kMaxWindowExtent) return;
      shared::ShellLayout layout = shellState.get().layout;
      if (layout.fileManagerWidth == width) return;
      layout.fileManagerWidth = width;
      shellState.updateLayout(layout);
    });
    // 媒体库窗口：打开后焦点放到资源管理器的树上，展开与收起镜像内容时调整窗口宽度，并把窗口登记成拖放目标（从 Windows 拖入文件、窗口内拖动条目到文件夹上）
    dialogs.setOpenHook(logic::kFileManagerDialogId, [](platform::DialogWindow& window, ::win32::ui::Widget& body) -> std::shared_ptr<void> {
      auto* content = static_cast<ui::FileManagerContent*>(&body);
      content->focusInitial();
      content->setOnResizeWindow([&window](double delta) { return window.resizeWidthBy(delta); });
      content->setOnRootChanged([&window](const std::string& root) { window.frame().setTitleDetail(root); });
      platform::DropCallbacks callbacks;
      callbacks.over = [&window, content](platform::DropKind kind, int x, int y) { return content->dragOver(kind == platform::DropKind::Internal, window.clientPointFromScreen(x, y)); };
      callbacks.drop = [&window, content](platform::DropKind kind, int x, int y, const std::vector<std::string>& paths, std::uint64_t) {
        const ::win32::ui::Point point = window.clientPointFromScreen(x, y);
        if (kind == platform::DropKind::Internal) content->dropInternal(point);
        else content->dropFiles(point, paths);
      };
      callbacks.leave = [content] { content->dragLeave(); };
      return std::make_shared<platform::FileDropTarget>(window.handle(), std::move(callbacks));
    });
    dialogs.setBody(logic::kMappersDialogId, [&mappersController] { return std::make_unique<ui::MappersContent>(mappersController); }, true);
    dialogs.setBody(logic::kCheatsDialogId, [&cheatsController] { return std::make_unique<ui::CheatsContent>(cheatsController); }, true);
    dialogs.setBody(logic::kCheatsAddDialogId, [&cheatsController] { return std::make_unique<ui::CheatEditorContent>(cheatsController); });
    dialogs.setBody(logic::kCheatsEditDialogId, [&cheatsController] { return std::make_unique<ui::CheatEditorContent>(cheatsController); });
    dialogs.setBody(
        logic::kAboutDialogId, [&aboutController] { return std::make_unique<ui::AboutContent>(aboutController, std::make_unique<ui::AppLogo>(platform::renderAppIcon)); }, true);
    dialogs.setKeyCapture(logic::kGamepadSettingsDialogId, [&gamepadSettings](const std::string& code) { return gamepadSettings.keyPressed(code); });
    dialogs.setLogo([] { return std::make_unique<ui::AppLogo>(platform::renderAppIcon); });
    UiThreadTimer shellTimer;
    shellTimer.target = &ui;
    logic::ShellController shell(std::move(registry), windowControl, dialogs, notifier, shellState, droppedFiles, shellTimer);
    // 语言切换：文字引擎换字体，各控制器重新取核心给的文字，打开着的对话框换标题并重建内容
    shell.setLanguageSupport([] { return platform::systemLanguageTags(); }, [&](::ember::i18n::Language language) {
      ::win32::ui::setTextLanguage(::ember::i18n::tagOf(language));
      runtime.languageChanged();
      preferencesController.reload();
      romController.reload();
      mappersController.reload();
      cheatsController.reload();
      deviceSettings.reload();
      phoneLine.reload();
      gamepadSettings.reload();
      debug.reload();
      dialogs.languageChanged();
    });
    // 首选项里改了语言（含恢复默认）就立即切换；先于外壳销毁取消订阅
    struct Unsubscribe {
      std::function<void()> stop;
      ~Unsubscribe() {
        if (stop) stop();
      }
    } languageEvents{core.onEvent([&shell](const std::string& name, const nlohmann::json& data) {
      if (name != "preferences.changed" || !data.is_object() || data.value("id", std::string{}) != "appearance.language" || !data.contains("value") || !data["value"].is_string()) return;
      shell.setLanguage(data["value"].get<std::string>());
    })};
    // 媒体库开着与否记到外壳状态里，下次启动沿用（退出时的 closeAll 不触发这个回调，所以不会被当成用户关闭）；对话框开关后菜单里的勾选要重算
    dialogs.setOnOpenChanged([&shellState, &shell, &cheatsController](const std::string& dialogId, bool open) {
      shell.refreshCommands();
      // 用户直接关掉添加或编辑对话框时，编辑区作废
      if (!open && (dialogId == logic::kCheatsAddDialogId || dialogId == logic::kCheatsEditDialogId)) cheatsController.editorClosed();
      if (dialogId != logic::kFileManagerDialogId) return;
      shared::ShellLayout layout = shellState.get().layout;
      if (layout.fileManagerOpen == open) return;
      layout.fileManagerOpen = open;
      shellState.updateLayout(layout);
    });
    // 首选项里的“快捷键”页用外壳的快捷键模型；设置快捷键时对话框窗口把按下的键交给它
    dialogs.setBody(logic::kPreferencesDialogId, [&preferencesController, &userDataController, &shell, &phoneLine] {
      return std::make_unique<ui::PreferencesContent>(preferencesController, userDataController, &shell.keybindings(),
                                                    [&phoneLine] { return std::make_unique<ui::PhoneLineContent>(phoneLine); });
    }, true);
    dialogs.setShortcutCapture(logic::kPreferencesDialogId, [&shell](int virtualKey, unsigned modifiers) { return shell.keybindings().shortcutKeyPressed(virtualKey, modifiers); });
    dialogs.setShortcutMouseCapture(logic::kPreferencesDialogId, [&shell](const std::string& gesture) { return shell.keybindings().shortcutMousePressed(gesture); });
    std::optional<infra::ScreenHostAdapter> screenHost;
    platform::WindowModes* modes = nullptr;
    ui::ShellView* shellView = nullptr;
    ui::ScreenWidget* screenWidget = nullptr;

    // 主窗口：按首选项文件里保存的主题与界面大小创建（启动时核心还没起来，直接读文件），
    // 创建完立即显示；核心就绪后主题同步再核对并跟随后续改动
    const std::string themeChoice = preferences ? shared::readThemeChoice(*preferences) : std::string("system");
    entry::ThemeSource themeSource = themeChoice == "dark" ? entry::ThemeSource::Dark : (themeChoice == "light" ? entry::ThemeSource::Light : entry::ThemeSource::System);
    ::win32::ui::HostWindow::setUserScale(preferences ? shared::readZoomFactor(*preferences) : 1.0);
    ::win32::ui::HostWindow window(::win32::ui::HostWindow::Options{kWindowTitle, ::win32::ui::Size{kWindowWidth, kWindowHeight}, resolveTheme(themeSource)});
    mainWindow = static_cast<HWND>(window.nativeHandle());

    auto content = std::make_unique<ui::MainWindowView>();
    ui::MainWindowView* view = content.get();
    window.root().setContent(std::move(content));
    // 标题栏左边的应用标志与应用名
    view->titleBar().setLogo(std::make_unique<ui::AppLogo>(platform::renderAppIcon));
    view->titleBar().setTitle("EMBER");
    view->setBorderVisible(customFrame || !platform::FramelessFrame::compositionEnabled());

    platform::FramelessFrame* framePointer = nullptr;
    // 画面按整数倍显示时窗口的大小（逻辑像素）：
    // 画面的大小（其中电视画面的每个像素占整数个设备像素）加上标题栏与状态栏的高度；
    // 有电视皮肤时按屏幕内的实际画面定倍数，机壳与边框额外占用空间，显示框保持图片宽高比
    const auto windowSizeForScreen = [&runtime, &window, view](int multiple) {
      const contracts::ScreenSettings screen = runtime.view().screen;
      const int cropLines = shared::cropLinesFor(screen.showAllLines);
      const bool hasSkin = screen.skin && screen.skin->image && screen.skin->image->valid();
      const shared::ScreenSize box = hasSkin ? shared::nominalSkinSize(screen.skin->config, screen.skin->image->width, screen.skin->image->height, cropLines, multiple)
                                             : shared::nominalScreenSize(screen.aspect, cropLines, multiple);
      const double scale = window.root().scale();
      const double barsHeight = view->frame().titleBar()->measure(::win32::ui::Size{}).height + view->frame().statusBar()->measure(::win32::ui::Size{}).height;
      // 窗口边框盖在最外圈，画面框左右各让出一个边框宽度
      const double border = ui::ScreenWidget::edgeInset(view->visibleBorderWidth(), scale);
      return ::win32::ui::Size{box.width / scale + 2 * border, barsHeight + box.height / scale};
    };
    const auto applyBorderColor = [&] {
      if (framePointer == nullptr) return;
      const ::win32::ui::Color border = ::win32::ui::windowBorderColor(resolveTheme(themeSource));
      framePointer->setBorderColor(static_cast<unsigned>(border.r()) | (static_cast<unsigned>(border.g()) << 8) | (static_cast<unsigned>(border.b()) << 16));
    };
    const auto applyTheme = [&] {
      const ::win32::ui::ThemeName theme = resolveTheme(themeSource);
      window.root().setTheme(theme);
      dialogs.setTheme(theme);
      confirmation.setTheme(theme);
      if (framePointer != nullptr) framePointer->setSystemMenuDark(theme == ::win32::ui::ThemeName::Dark);
      applyBorderColor();
    };

    platform::FramelessCallbacks callbacks;
    // 关闭前记下窗口恢复后的大小（逻辑像素）与位置（设备像素），下次启动沿用；全屏时窗口是屏幕大小，不记
    const auto saveWindowSize = [&] {
      if (modes != nullptr && modes->fullScreen()) return;
      shared::ShellLayout layout = shellState.get().layout;
      int width = 0;
      int height = 0;
      if (platform::restoredWindowSize(mainWindow, width, height)) {
        const double sizeScale = window.root().scale();
        layout.windowSize = shared::WindowSize{width / sizeScale, height / sizeScale};
      }
      // 最大化或最小化时位置不是用户摆的，保留上次记下的
      int x = 0;
      int y = 0;
      if (platform::currentWindowPosition(mainWindow, x, y) && std::abs(x) <= shared::kMaxWindowCoordinate && std::abs(y) <= shared::kMaxWindowCoordinate) layout.windowPosition = shared::WindowPosition{x, y};
      if (layout == shellState.get().layout) return;
      shellState.updateLayout(layout);
    };
    callbacks.hitTest = [view](double x, double y) { return toFrameHit(view->hitTestWindow(::win32::ui::Point{x, y})); };
    callbacks.systemButtonState = [view](platform::FrameHit hover, platform::FrameHit pressed) { view->setSystemButtonState(toTitleBarHit(hover), toTitleBarHit(pressed)); };
    callbacks.maximizedChanged = [view](bool maximized) { view->setMaximized(maximized); };
    callbacks.activeChanged = [view, &screenWidget, &window](bool active) {
      view->setWindowActive(active);
      if (screenWidget != nullptr) screenWidget->setWindowActive(active);
      // 失去激活时菜单等弹层跟着关闭
      if (!active) window.root().dismissLayers();
    };
    callbacks.systemThemeChanged = [&] {
      if (themeSource == entry::ThemeSource::System) applyTheme();
    };
    callbacks.compositionChanged = [view, customFrame](bool enabled) { view->setBorderVisible(customFrame || !enabled); };
    // 点标题栏、系统按钮、缩放边框不会作为客户区的鼠标消息到达控件，打开着的菜单要在这里关掉
    callbacks.nonClientPressed = [&window] { window.root().dismissLayers(); };
    platform::FramelessFrame frame(mainWindow, platform::FramelessOptions{kWindowWidth, kWindowHeight, [&window] { return window.root().scale(); }, customFrame, [&windowSizeForScreen] {
                                     const ::win32::ui::Size minimum = windowSizeForScreen(1);
                                     return std::make_pair(minimum.width, minimum.height);
                                   }},
                                   std::move(callbacks));
    framePointer = &frame;
    frame.setSystemMenuDark(window.root().theme() == ::win32::ui::ThemeName::Dark);
    applyBorderColor();
    std::optional<std::pair<int, int>> manualResizeStart;
    window.setMessageHook([&](unsigned message, std::uintptr_t wParam, std::intptr_t lParam, std::intptr_t& result) {
      if (message == WM_CLOSE) {
        saveWindowSize();
        dialogs.notifyClosing();
      }
      // 记录一次拖动开始时的窗口大小，结束时只有尺寸变了才清除预设勾选
      if (message == WM_ENTERSIZEMOVE) {
        RECT bounds{};
        if (GetWindowRect(mainWindow, &bounds) != FALSE) manualResizeStart = std::make_pair(bounds.right - bounds.left, bounds.bottom - bounds.top);
      }
      if (message == WM_EXITSIZEMOVE && manualResizeStart) {
        RECT bounds{};
        if (GetWindowRect(mainWindow, &bounds) != FALSE &&
            (bounds.right - bounds.left != manualResizeStart->first || bounds.bottom - bounds.top != manualResizeStart->second)) {
          shell.windowManuallyResized();
        }
        manualResizeStart.reset();
      }
      // 主窗口的位置、大小、最小化、置顶变化时，停靠着的对话框（媒体库）跟着动
      if (message == WM_WINDOWPOSCHANGED) dialogs.ownerWindowChanged();
      // 主窗口被激活（含点任务栏按钮）时，停靠着的对话框一起提到最前面
      if (message == WM_ACTIVATE && LOWORD(wParam) != WA_INACTIVE && HIWORD(wParam) == 0) dialogs.ownerActivated();
      if (frame.handle(message, wParam, lParam, result)) return true;
      if (modes != nullptr && modes->handle(message, wParam, lParam, result)) return true;
      if (screenHost && screenHost->handleMessage(message, wParam, lParam, result)) return true;
      if (shellView == nullptr) return false;
      switch (message) {
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
          // 快捷键与 Alt+助记字母；已处理的按键不再交给控件
          if (shellView->handleKeyDown(static_cast<int>(wParam), currentModifiers(), (lParam & 0x40000000) != 0)) {
            result = 0;
            return true;
          }
          return false;
        case WM_KEYUP:
        case WM_SYSKEYUP:
          // 触发过快捷键的键松开时通知模型（按键映射据此松开机器上的键）
          if (shellView->handleKeyUp(static_cast<int>(wParam))) {
            result = 0;
            return true;
          }
          return false;
        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN:
        case WM_MBUTTONDOWN: {
          const double pointScale = window.root().scale();
          shellView->handleMouseDown(::win32::ui::Point{GET_X_LPARAM(lParam) / pointScale, GET_Y_LPARAM(lParam) / pointScale});
          return false;
        }
        case WM_LBUTTONUP:
        case WM_RBUTTONUP:
        case WM_MBUTTONUP:
          shellView->handleMouseUp();
          return false;
        default:
          return false;
      }
    });
    frame.attach();

    // 启动大小：用上次退出时记下的窗口大小（不小于最小尺寸），没有记过就是画面 3 倍；
    // 界面大小设置读到后缩放变了，窗口还没显示时要再定一次
    const auto placeStartWindow = [&] {
      const double scale = window.root().scale();
      const ::win32::ui::Size minimumSize = windowSizeForScreen(1);
      ::win32::ui::Size startSize = windowSizeForScreen(kStartScreenSize);
      if (const auto& saved = shellState.get().layout.windowSize) startSize = ::win32::ui::Size{std::max(saved->width, minimumSize.width), std::max(saved->height, minimumSize.height)};
      // “画面尺寸”的对勾按启动大小重新判定：
      // 正好是某个倍数的窗口大小才打勾（差不到 1 个像素算正好），否则不打
      std::optional<int> startMultiple;
      for (int multiple = shared::kMinScreenSize; multiple <= shared::kMaxScreenSize && !startMultiple; ++multiple) {
        const ::win32::ui::Size nominal = windowSizeForScreen(multiple);
        if (std::abs(nominal.width - startSize.width) < 1 && std::abs(nominal.height - startSize.height) < 1) startMultiple = multiple;
      }
      if (shellState.get().layout.screenSize != startMultiple) {
        shared::ShellLayout layout = shellState.get().layout;
        layout.screenSize = startMultiple;
        shellState.updateLayout(layout);
      }
      std::optional<std::pair<int, int>> startPosition;
      if (const auto& saved = shellState.get().layout.windowPosition) startPosition = std::make_pair(saved->x, saved->y);
      platform::placeWindow(mainWindow, static_cast<int>(std::lround(startSize.width * scale)), static_cast<int>(std::lround(startSize.height * scale)), startPosition);
    };
    placeStartWindow();

    // 窗口模式（全屏、置顶、拖放）与运行画面宿主
    windowControl.onQuit = [window = mainWindow] { PostMessageW(window, WM_CLOSE, 0, 0); };
    std::optional<platform::WindowModes> windowModes;
    windowModes.emplace(
        mainWindow, frame,
        [&] {
          shell.setWindowState(windowModes->fullScreen(), windowModes->alwaysOnTop());
          if (shellView != nullptr) shellView->setFullScreen(windowModes->fullScreen());
          if (screenWidget != nullptr) screenWidget->setFullScreen(windowModes->fullScreen());
        },
        [&shell, &screenWidget](std::vector<std::string> paths) {
          shell.dropFiles(paths);
          // 拖放完成后焦点给画面，键盘接着直接操作机器
          if (screenWidget != nullptr) screenWidget->focusScreen();
        });
    modes = &*windowModes;
    windowControl.target = modes;
    windowControl.onScreenSize = [&](int multiple) {
      const ::win32::ui::Size size = windowSizeForScreen(multiple);
      const double sizeScale = window.root().scale();
      modes->resizeTo(static_cast<int>(std::lround(size.width * sizeScale)), static_cast<int>(std::lround(size.height * sizeScale)));
    };
    // 换了皮肤图片（选了别的皮肤或不用皮肤）后，“画面尺寸”
    // 打着勾的按新图片的宽高比再调一次窗口，窗口里才没有黑边；改皮肤的设置不会换图片，不调窗口
    std::shared_ptr<const shared::SkinImage> sizedSkinImage = skins.current() ? skins.current()->image : nullptr;
    Unsubscribe skinSizeEvents{skins.subscribe([&] {
      const auto package = skins.current();
      auto image = package ? package->image : nullptr;
      if (image == sizedSkinImage) return;
      sizedSkinImage = std::move(image);
      if (const auto multiple = shellState.get().layout.screenSize; multiple && IsZoomed(mainWindow) == FALSE && !modes->fullScreen()) windowControl.onScreenSize(*multiple);
    })};
    // 上次退出时是置顶的，这次启动沿用
    if (shellState.get().layout.alwaysOnTop) modes->toggleAlwaysOnTop();
    try {
      screenHost.emplace(mainWindow, frames, input, ui, [&logger](const std::string& message) { logger.write({std::nullopt, kMainErrorCode, message, nlohmann::json{{"source", "screenHost"}}}); });
    } catch (const std::runtime_error& error) {
      logger.write({std::nullopt, kMainErrorCode, error.what(), nlohmann::json{{"source", "screenHost"}}});
      platform::showErrorMessage("Ember", tr("无法初始化画面渲染，当前电脑不支持。\n需要支持 Direct3D 11 的显卡与驱动，或系统自带的软件渲染（Windows 7 SP1 起都带有）。"));
      core.stop();
      return 1;
    }
    // 皮肤对话框的预览里画主窗口正在显示的真实画面
    skinFrames.onLatest = [&screenHost] { return screenHost->previewFrame(); };
    // 键盘独占时已登记的快捷键交给外壳（优先级最高），其余按键都是机器的
    screenHost->setOnShellKey([&shell](int virtualKey, unsigned modifiers) {
      const auto shortcut = shell.shortcutFromKey(virtualKey, modifiers);
      return shortcut && shell.runShortcut(*shortcut);
    });
    // 留给外壳的快捷键松开：按键映射的命令据此松开机器上的键
    screenHost->setOnShellKeyRelease([&shell](const std::string& shortcut) { shell.releaseShortcut(shortcut); });
    // 共享采集时已登记的快捷键也不发给机器（执行走窗口的键盘消息）
    screenHost->setIsShellShortcut([&shell](const std::string& shortcut) { return shell.isShortcutRegistered(shortcut); });
    // 捕获鼠标期间的鼠标手势（按下滚轮键、双击右键）：
    // 是已登记的快捷键就执行对应的命令（默认是“释放鼠标”）
    screenHost->setOnMouseGesture([&shell](const std::string& gesture) { return shell.runShortcut(gesture); });

    // 外壳界面：菜单、系统栏、底部面板与通知，显示区是运行画面，面板内容由这里按标识注入
    std::optional<ui::ShellView> shellViewStorage;
    shellViewStorage.emplace(window.root(), *view, shell, [&ui](std::function<void()> task) { ui.post(std::move(task)); });
    shellView = &*shellViewStorage;
    notifier.target = shellView;
    // 较长的通知只显示摘要，点击后在“通知详情”里看全文
    // 点击发生在通知控件自己的事件里，对话框的嵌套消息循环要推迟到事件处理之后，免得循环期间通知被收起销毁
    shellView->notifications().setOnShowDetail([&confirmation, &ui](const std::string& text) { ui.post([&confirmation, text] { confirmation.inform(tr("通知详情"), text); }); });
    auto screen = std::make_unique<ui::ScreenWidget>(runtime, *screenHost, input);
    screenWidget = screen.get();
    screenWidget->setMouseHintText([&shell] { return shared::mouseCaptureHintText(shell.shortcutOf(logic::kRuntimeReleaseMouseCommand)); });
    screenWidget->setEdgeBorder(view->visibleBorderWidth());
    view->setOnBorderChanged([view, screenWidget] { screenWidget->setEdgeBorder(view->visibleBorderWidth()); });
    shellView->setScreen(std::move(screen));
    shellView->setPanelContent(logic::kRuntimePanelId, [&runtime] { return std::make_unique<ui::RuntimePanelContent>(runtime); });
    shellView->setPanelContent(logic::kMediaPanelId, [&media, &dialogs] { return std::make_unique<ui::MediaPanelContent>(media, [&dialogs] { dialogs.openDialog(logic::kFileManagerDialogId); }); });
    shellView->setStatusPopupContent(logic::kPrinterStatusItemId, [&media] { return std::make_unique<ui::PrinterPopupContent>(media); }, ui::ShellView::kFitWidth);
    shellView->setFocusScreen([screenWidget] { screenWidget->focusScreen(); });
    shell.setWindowState(false, windowModes->alwaysOnTop());
    shell.attachModules();
    shellView->refresh();

    // 主窗口立即显示：主题与界面大小已按首选项文件应用，不等核心
    window.show();
    // 上次媒体库是开着的，这次启动同时打开，停靠在主窗口左边，焦点留在主窗口
    if (shellState.get().layout.fileManagerOpen) dialogs.openDialogInBackground(logic::kFileManagerDialogId);

    entry::ThemeSync themeSync(
        core,
        [&](entry::ThemeSource source) {
          themeSource = source;
          applyTheme();
        },
        [&logger](const std::string& message) { logger.write({std::nullopt, kMainErrorCode, message, nlohmann::json{{"source", "themeSync"}}}); }, nullptr,
        [&](double factor) {
          ::win32::ui::HostWindow::setUserScale(factor);
          // 窗口已按比例变大，“画面尺寸”打着勾的再按这个倍数调一次，电视画面仍是整数倍
          if (const auto multiple = shellState.get().layout.screenSize; multiple && IsZoomed(mainWindow) == FALSE && !modes->fullScreen()) windowControl.onScreenSize(*multiple);
        });

    core.start();
    // 把 .nes 与 .enes 的打开方式登记为本程序（调试会话不动注册表）：窗口显示之后再做，不占启动时间；
    // 登记失败只写日志，不影响使用
    if (!launch.debugPort) {
      ui.post([&logger, executable] {
        if (const std::string error = platform::registerCartridgeAssociation(executable); !error.empty()) {
          logger.write({std::nullopt, kMainErrorCode, error, nlohmann::json{{"source", "fileAssociation"}}});
        }
      });
    }
    // 自动检查更新：核心就绪后读首选项 update.autoCheck，开启时等几秒再检查一次；升级后第一次启动新版本时打开更新记录
    logic::AutoUpdateCheck autoUpdateCheck(
        router, core, updater,
        [&ui](unsigned delay, std::function<void()> task) {
          const unsigned timer = ui.postDelayed(delay, std::move(task));
          return std::function<void()>([&ui, timer] { ui.cancelDelayed(timer); });
        },
        kAutoUpdateDelayMilliseconds);
    autoUpdateCheck.start();
    logic::showReleaseNotesOnce(updater, EMBER_APP_VERSION, shellState, help, logger);
    const auto diagnosticsPath = platform::environmentVariable("EMBER_WIN_DIAGNOSTICS");
    const auto diagnosticsStart = std::chrono::steady_clock::now();
    if (diagnosticsPath) screenHost->enableLatencyRecording();
    // 命令行带卡带路径（--cartridge=路径 或直接写路径，.nes 或 .enes）时，核心就绪后加载这张卡带；就绪之前发的请求排队。已有实例收到后启动进程的通知时也用它打开卡带
    openCartridge = [&core, &recentCartridges, &logger](const std::string& path) {
      entry::loadAndRememberCartridge(core, recentCartridges, path, [&logger](contracts::CoreReply reply) {
        if (!reply.ok) logger.write({std::nullopt, kMainErrorCode, trf("指定的卡带加载失败：{code}", {{"code", reply.error.code}}), nlohmann::json{{"source", "launchCartridge"}}});
      });
    };
    if (launch.cartridgePath) openCartridge(*launch.cartridgePath);

    ::win32::ui::HostWindow::runMessageLoop();
    openCartridge = nullptr;
    // 对话框的内容引用着外壳的快捷键模型，在外壳销毁之前先关掉
    dialogs.closeAll();

    // 开发期诊断：环境变量 EMBER_WIN_DIAGNOSTICS 给出文件路径时，退出时写出帧计数与画面延迟
    if (diagnosticsPath) {
      const auto stats = frames.stats();
      const auto latency = screenHost->latency();
      const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - diagnosticsStart).count();
      const nlohmann::json report{{"seconds", seconds}, {"published", stats.published}, {"consumed", stats.consumed}, {"dropped", stats.dropped}, {"latency", {{"count", latency.count}, {"averageMs", latency.average}, {"p95Ms", latency.p95}, {"maxMs", latency.max}}}};
      std::ofstream(platform::pathFromUtf8(*diagnosticsPath), std::ios::binary | std::ios::trunc) << report.dump(2);
    }
    // 退出：先断开各模块的常驻部分，再保存界面状态、停止核心
    shell.detachModules();
    shellState.flush();
    recentCartridges.flush();
    lastDirectories.flush();
    core.stop();
    mainWindow = nullptr;
  } catch (const std::exception& error) {
    logger.write({std::nullopt, kMainErrorCode, trf("主窗口出错：{what}", {{"what", error.what()}}), nlohmann::json{{"source", "mainWindow"}}});
    platform::showErrorMessage("Ember", trf("无法启动：{what}", {{"what", error.what()}}));
    core.stop();
    return 1;
  }
  return 0;
}

}  // namespace ember::win32::bootstrap
