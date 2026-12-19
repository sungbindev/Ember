/*
 * ------------------------------------------------------------------------
 * 名称：main.cpp
 * 说明：电话局的命令行程序（Linux 与 Windows 都能用）：像网站服务器那样用 start、stop、restart、status 管理后台运行的电话局，run 在前台运行，add-user 加用户，install-service 与 uninstall-service 登记和删除 Linux 的 systemd 服务，help 显示帮助。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：start 在后台启动自己（run --background），等后台进程监听成功才返回，失败时显示原因；后台进程把进程号写到 ember-exchange-data/ember-exchange.pid，监听成功之后才写，退出时删除；
 *       install-service 写 /etc/systemd/system/ember-exchange.service（ExecStart 用前台的 run），之后用 systemctl enable 开机自启，systemd 运行时 status 与 stop 同样有效；
 *       配置文件不存在时先写出默认配置，再按默认配置启动；配置文件所在的目录就是服务数据目录（用户表、信箱、文件库、站点、yuxing2、stock，缺的启动时自动生成），默认是程序所在目录的 ember-exchange-data；
 *       退出码：0 成功，1 失败（监听失败、没有在运行等），2 用法、配置或用户文件不合格，status 没有在运行时是 3；
 *       add-user 的口令从标准输入读一行（不放在命令行里，避免被别的程序看到）；运行中的电话局发现用户表被改了会自动重读。
 * ------------------------------------------------------------------------
 */

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "config/config.hpp"
#include "config/version.hpp"
#include "host/yuxing-host.hpp"
#include "log/file-log.hpp"
#include "phone/line-server.hpp"
#include "process-control.hpp"
#include "users/user-store.hpp"
#include "web/registration.hpp"
#include "web/site-server.hpp"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {

namespace fs = std::filesystem;
namespace cli = ember::exchange::cli;

std::atomic<bool> g_stop{false};

void onSignal(int /*signal*/) { g_stop = true; }

std::string timestamp() {
  const std::time_t now = std::time(nullptr);
  std::tm local{};
#ifdef _WIN32
  localtime_s(&local, &now);
#else
  localtime_r(&now, &local);
#endif
  char text[32] = {};
  std::strftime(text, sizeof(text), "%Y-%m-%d %H:%M:%S", &local);
  return text;
}

/** 一份配置对应的文件位置。 */
struct Paths {
  fs::path config;
  fs::path data;
  fs::path pid;
  fs::path console;
  fs::path stop;
};

Paths pathsFor(const fs::path& config) {
  Paths paths;
  paths.config = fs::absolute(config);
  // 配置文件所在的目录就是服务数据目录
  paths.data = paths.config.parent_path();
  paths.pid = paths.data / "ember-exchange.pid";
  paths.console = paths.data / "console.log";
  paths.stop = paths.data / "ember-exchange.stop";
  return paths;
}

struct Options {
  std::string command;
  fs::path config;
  std::string user;
  bool background{false};
  std::vector<std::string> positionals;
};

void printHelp(std::ostream& out) {
  out << ember::exchange::exchangeVersionLine() << "\n"
         "用法：ember-exchange <命令> [选项]\n"
         "\n"
         "命令：\n"
         "  start                       在后台启动电话局；监听成功才返回，失败时显示原因\n"
         "  stop                        停止后台运行的电话局\n"
         "  restart                     重新启动（没有在运行时就直接启动）\n"
         "  status                      显示是否在运行\n"
         "  run                         在前台运行，日志写到终端，Ctrl+C 退出（调试与 systemd 用）\n"
         "  add-user <用户名> [信用点]  添加用户，口令从标准输入读一行；电话局运行中也能加\n"
         "  install-service             登记 systemd 服务（Linux，需要 root）；之后 systemctl enable 开机自启\n"
         "  uninstall-service           停用并删除 systemd 服务（Linux，需要 root）\n"
         "  help                        显示这段帮助\n"
         "\n"
         "选项：\n"
         "  -c, --config <文件>         配置文件；默认是程序所在目录的 ember-exchange-data/config.json\n"
         "  --user <用户名>             install-service：服务用哪个系统用户运行；默认是 root\n"
         "\n"
         "第一次启动会自动生成配置文件与服务数据（都在配置文件所在的目录里），默认用户 8001，口令 8010。\n"
         "日志在数据目录的 logs 里，每天一个文件；后台进程的终端输出（含启动失败的原因）在数据目录的 console.log。\n"
         "\n"
         "例子：\n"
         "  ./ember-exchange start\n"
         "  ./ember-exchange add-user alice 500\n"
         "  ./ember-exchange status\n"
         "  ./ember-exchange restart -c /etc/ember-exchange/config.json\n"
         "  sudo ./ember-exchange install-service --user ember\n"
         "  sudo systemctl enable --now ember-exchange\n"
         "\n"
         "退出码：0 成功，1 失败，2 用法或配置不对，status 没有在运行时是 3。\n";
}

/** 显示文件的最后几行（启动失败时看原因）。 */
void printTail(const fs::path& file, std::size_t lines) {
  std::ifstream stream(file);
  std::vector<std::string> all;
  std::string line;
  while (std::getline(stream, line)) all.push_back(line);
  for (std::size_t index = all.size() > lines ? all.size() - lines : 0; index < all.size(); ++index) std::cerr << all[index] << "\n";
}

/** 进程号文件里的进程还在运行就返回它；文件里的进程已经不在了就把文件删掉。 */
std::optional<long> runningPid(const Paths& paths) {
  const std::optional<long> pid = cli::readPid(paths.pid);
  if (!pid) return std::nullopt;
  if (cli::isExchangeProcess(*pid)) return pid;
  std::error_code code;
  fs::remove(paths.pid, code);
  return std::nullopt;
}

int runForeground(const Paths& paths, bool background) {
  if (const std::optional<long> other = runningPid(paths); other && *other != cli::currentPid()) {
    std::cerr << "电话局已经在运行（进程号 " << *other << "）" << std::endl;
    return 1;
  }
  bool exists = false;
  std::string error;
  const auto config = ember::exchange::loadConfig(paths.config, exists, error);
  if (!config) {
    std::cerr << "配置文件 " << paths.config.string() << " 不合格：" << error << std::endl;
    return 2;
  }
  if (!exists) {
    if (!ember::exchange::saveConfig(paths.config, *config, error)) {
      std::cerr << error << std::endl;
      return 2;
    }
    if (!background) std::cout << "没有找到配置文件，已写出默认配置 " << paths.config.string() << "，按默认配置启动。" << std::endl;
  }

  ember::exchange::UserStore users(paths.data / "users.json");
  std::string note;
  if (!ember::exchange::prepareYuxingData(users, paths.data, note, error)) {
    std::cerr << error << std::endl;
    return 2;
  }
  ember::exchange::FileLog fileLog(paths.data / "logs");
  const auto record = [&fileLog, background](const std::string& text) {
    if (!background) std::cout << timestamp() << " " << text << std::endl;
    fileLog.write(text);
  };
  record(std::string("电话局程序启动，") + ember::exchange::exchangeVersionLine() + "，日志文件 " + fileLog.todayFileText());
  if (!note.empty()) record(note);
  ember::exchange::YuxingHostFactory hosts(users, paths.data);
  hosts.setLogger(record);
  hosts.setBrowsePrivateAddresses(config->browsePrivateAddresses);
  ember::exchange::LineServer server(*config, hosts);
  server.setLogger(record);
  if (!server.start(error)) {
    std::cerr << error << std::endl;
    return 1;
  }
  std::unique_ptr<ember::exchange::SiteServer> site;
  ember::exchange::Registration registration(users, record);
  if (config->sitePort != 0) {
    site = std::make_unique<ember::exchange::SiteServer>(hosts.site(), config->listenAddress, config->sitePort);
    site->setPostHandler("/register", [&registration](const ember::exchange::FormFields& fields, const std::string& peer) { return registration.submit(fields, peer); });
    if (site->start(error)) {
      record("站点开始监听 " + config->listenAddress + ":" + std::to_string(config->sitePort));
    } else {
      record("站点无法监听：" + error);
      site.reset();
    }
  }

  std::error_code code;
  fs::remove(paths.stop, code);
  if (!cli::writePid(paths.pid, cli::currentPid())) record("无法写进程号文件 " + paths.pid.string());
  std::signal(SIGINT, onSignal);
  std::signal(SIGTERM, onSignal);
  while (!g_stop) {
    if (fs::exists(paths.stop, code)) g_stop = true;
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
  }
  record("电话局停止");
  site.reset();
  server.stop();
  fs::remove(paths.pid, code);
  fs::remove(paths.stop, code);
  return 0;
}

int commandStart(const Paths& paths, const fs::path& executable) {
  if (const std::optional<long> pid = runningPid(paths)) {
    std::cerr << "电话局已经在运行（进程号 " << *pid << "），要重新启动请用 restart" << std::endl;
    return 1;
  }
  std::error_code code;
  const bool hadConfig = fs::exists(paths.config, code);
  const bool hadUsers = fs::exists(paths.data / "users.json", code);
  fs::create_directories(paths.data, code);
  fs::remove(paths.stop, code);

  std::string error;
  std::optional<cli::Child> child = cli::spawnBackground(executable, {"run", "--background", "--config", paths.config.string()}, paths.console, error);
  if (!child) {
    std::cerr << error << std::endl;
    return 1;
  }
  for (int attempt = 0; attempt < 100; ++attempt) {
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    int exitCode = 0;
    if (child->exited(exitCode)) {
      std::cerr << "启动失败（退出码 " << exitCode << "）：" << std::endl;
      printTail(paths.console, 10);
      return exitCode == 0 ? 1 : exitCode;
    }
    if (const std::optional<long> pid = cli::readPid(paths.pid); pid && *pid == child->pid() && cli::isExchangeProcess(*pid)) {
      std::cout << "电话局已在后台启动（进程号 " << *pid << "）" << std::endl;
      std::cout << ember::exchange::exchangeVersionLine() << std::endl;
      if (!hadConfig) std::cout << "没有找到配置文件，已生成默认配置 " << paths.config.string() << std::endl;
      if (!hadUsers) std::cout << "已建默认用户 8001，口令 8010，请尽快改口令（ember-exchange add-user 可以加用户）" << std::endl;
      std::cout << "日志：" << (paths.data / "logs").string() << std::endl;
      return 0;
    }
  }
  std::cerr << "等了 10 秒还没有监听成功，后台进程的输出在 " << paths.console.string() << std::endl;
  return 1;
}

int commandStop(const Paths& paths, bool quietWhenNotRunning) {
  const std::optional<long> pid = runningPid(paths);
  if (!pid) {
    if (!quietWhenNotRunning) std::cerr << "电话局没有在运行" << std::endl;
    return quietWhenNotRunning ? 0 : 1;
  }
  std::string error;
  if (!cli::requestStop(*pid, paths.stop, error)) {
    std::cerr << error << std::endl;
    return 1;
  }
  for (int attempt = 0; attempt < 100; ++attempt) {
    if (!cli::isExchangeProcess(*pid)) {
      std::error_code code;
      fs::remove(paths.pid, code);
      fs::remove(paths.stop, code);
      std::cout << "电话局已停止" << std::endl;
      return 0;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
  std::cerr << "等了 10 秒进程（" << *pid << "）还没有退出" << std::endl;
  return 1;
}

int commandStatus(const Paths& paths) {
  std::cout << ember::exchange::exchangeVersionLine() << std::endl;
  const std::optional<long> pid = runningPid(paths);
  if (!pid) {
    std::cout << "电话局没有在运行" << std::endl;
    return 3;
  }
  std::cout << "电话局在运行（进程号 " << *pid << "）\n配置：" << paths.config.string() << "\n日志：" << (paths.data / "logs").string() << std::endl;
  return 0;
}

int commandAddUser(const Paths& paths, const std::vector<std::string>& positionals) {
  if (positionals.empty()) {
    std::cerr << "用法：ember-exchange add-user <用户名> [信用点]" << std::endl;
    return 2;
  }
  std::int64_t credits = 0;
  try {
    if (positionals.size() > 1) credits = std::stoll(positionals[1]);
  } catch (const std::exception&) {
    std::cerr << "信用点要写数字" << std::endl;
    return 2;
  }
  ember::exchange::UserStore users(paths.data / "users.json");
  std::string problem;
  std::string password;
  std::cout << "口令：" << std::flush;
  std::getline(std::cin, password);
  while (!password.empty() && (password.back() == '\r' || password.back() == '\n')) password.pop_back();
  if (!users.load(problem) || !users.add(positionals[0], password, credits, problem)) {
    std::cerr << problem << std::endl;
    return 2;
  }
  std::cout << "已添加用户 " << positionals[0] << std::endl;
  return 0;
}

#ifndef _WIN32
const fs::path kServiceFile = "/etc/systemd/system/ember-exchange.service";

/** systemd 单元文件里的一个参数：加引号，% 写成 %%。 */
std::string unitQuote(const std::string& text) {
  std::string out = "\"";
  for (const char letter : text) {
    if (letter == '%') {
      out += "%%";
    } else {
      if (letter == '"' || letter == '\\') out += '\\';
      out += letter;
    }
  }
  return out + "\"";
}

bool plainText(const std::string& text) {
  return text.find_first_of("\r\n") == std::string::npos;
}

bool validUserName(const std::string& name) {
  if (name.empty() || name[0] == '-') return false;
  for (const char letter : name) {
    const bool ok = (letter >= '0' && letter <= '9') || (letter >= 'a' && letter <= 'z') || (letter >= 'A' && letter <= 'Z') || letter == '_' || letter == '.' || letter == '-';
    if (!ok) return false;
  }
  return true;
}
#endif

int commandInstallService(const Paths& paths, const fs::path& executable, const std::string& user) {
#ifdef _WIN32
  (void)paths;
  (void)executable;
  (void)user;
  std::cerr << "install-service 只在 Linux 上可用" << std::endl;
  return 2;
#else
  if (!user.empty() && !validUserName(user)) {
    std::cerr << "用户名只能写字母、数字、_、.、-" << std::endl;
    return 2;
  }
  if (!plainText(paths.config.string()) || !plainText(executable.string())) {
    std::cerr << "路径里不能有换行" << std::endl;
    return 2;
  }
  std::ostringstream unit;
  unit << "[Unit]\nDescription=Ember exchange\nAfter=network.target\n\n[Service]\nType=simple\n";
  if (!user.empty()) unit << "User=" << user << "\n";
  unit << "WorkingDirectory=" << paths.config.parent_path().string() << "\n"
       << "ExecStart=" << unitQuote(executable.string()) << " run --config " << unitQuote(paths.config.string()) << "\n"
       << "Restart=on-failure\nRestartSec=5\n\n[Install]\nWantedBy=multi-user.target\n";
  {
    std::ofstream out(kServiceFile, std::ios::binary | std::ios::trunc);
    out << unit.str();
    out.flush();
    if (!out) {
      std::cerr << "无法写 " << kServiceFile.string() << "，请用 root 运行（sudo ember-exchange install-service）" << std::endl;
      return 1;
    }
  }
  if (std::system("systemctl daemon-reload") != 0) std::cerr << "systemctl daemon-reload 失败，请手动运行" << std::endl;
  std::cout << "已写入 " << kServiceFile.string() << "\n"
            << "配置：" << paths.config.string() << "，运行用户：" << (user.empty() ? std::string("root") : user) << "\n"
            << "开机自启并立即启动：sudo systemctl enable --now ember-exchange\n"
            << "只启动一次：sudo systemctl start ember-exchange；用 start 在后台运行着时先 stop" << std::endl;
  return 0;
#endif
}

int commandUninstallService() {
#ifdef _WIN32
  std::cerr << "uninstall-service 只在 Linux 上可用" << std::endl;
  return 2;
#else
  std::error_code code;
  if (!fs::exists(kServiceFile, code)) {
    std::cerr << "没有登记过服务（" << kServiceFile.string() << " 不存在）" << std::endl;
    return 1;
  }
  if (std::system("systemctl disable --now ember-exchange.service") != 0) std::cerr << "systemctl disable 失败，继续删除服务文件" << std::endl;
  if (!fs::remove(kServiceFile, code)) {
    std::cerr << "无法删除 " << kServiceFile.string() << "，请用 root 运行" << std::endl;
    return 1;
  }
  if (std::system("systemctl daemon-reload") != 0) std::cerr << "systemctl daemon-reload 失败，请手动运行" << std::endl;
  std::cout << "已删除服务 ember-exchange.service" << std::endl;
  return 0;
#endif
}

}  // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
  SetConsoleOutputCP(CP_UTF8);
#endif
  const fs::path executable = cli::currentExecutable(argv[0]);

  Options options;
  for (int index = 1; index < argc; ++index) {
    const std::string argument = argv[index];
    if ((argument == "-c" || argument == "--config") && index + 1 < argc) {
      options.config = argv[++index];
    } else if ((argument == "--user") && index + 1 < argc) {
      options.user = argv[++index];
    } else if (argument == "--background") {
      options.background = true;
    } else if (options.command.empty()) {
      options.command = argument;
    } else {
      options.positionals.push_back(argument);
    }
  }
  if (options.command.empty() || options.command == "help" || options.command == "--help" || options.command == "-h") {
    printHelp(options.command.empty() ? std::cerr : std::cout);
    return options.command.empty() ? 2 : 0;
  }

  const Paths paths = pathsFor(options.config.empty() ? executable.parent_path() / "ember-exchange-data" / "config.json" : options.config);
  if (options.command == "start") return commandStart(paths, executable);
  if (options.command == "stop") return commandStop(paths, false);
  if (options.command == "restart") {
    const int stopped = commandStop(paths, true);
    return stopped != 0 ? stopped : commandStart(paths, executable);
  }
  if (options.command == "status") return commandStatus(paths);
  if (options.command == "run") return runForeground(paths, options.background);
  if (options.command == "add-user") return commandAddUser(paths, options.positionals);
  if (options.command == "install-service") return commandInstallService(paths, executable, options.user);
  if (options.command == "uninstall-service") return commandUninstallService();
  std::cerr << "不认识的命令 " << options.command << "，用 ember-exchange help 看用法" << std::endl;
  return 2;
}
