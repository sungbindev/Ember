# Ember 仿真电话局

学习机仿真模拟器 Ember 的“电话局”服务端：Ember 里的调制解调器经 TCP 连到这里，拨号、握手、登录后使用裕兴中文上网软件的信箱、论坛、文件库、股市传真、因特网，并提供一个 HTTP 站点。设计见 [../docs/14-调制解调器与联网.md](../docs/14-调制解调器与联网.md)。

两个可执行程序，功能相同：

| 程序 | 平台 | 说明 |
| --- | --- | --- |
| `ember-exchange` | Windows、Linux | 命令行，用 `start`、`stop`、`restart`、`status` 管理后台运行的电话局 |
| `ember-exchange-win.exe` | Windows | 窗口程序，打开就自动运行，设置在窗口里改 |

## 构建

在 `ember/` 目录下：

```
npm run exchange:build     # Release，Windows 版在 build/ember/exchange；Windows 上同时经 WSL 构建 Linux 版到 build/ember/exchange-linux
npm run exchange:test      # 构建并运行测试
```

Linux 服务器不用 npm，直接用 CMake（要有 cmake 3.25 以上与 g++）：

```
cmake -S exchange -B build-exchange -DCMAKE_BUILD_TYPE=Release
cmake --build build-exchange -j
```

成品是 `build-exchange/ember-exchange`。装了 libcurl 开发包（如 Debian、Ubuntu 的 `libcurl4-openssl-dev`）再构建，学习机才能浏览外部网页；没有 libcurl 时只能浏览站点目录里的网页。

经 `npm run exchange:build` 在 WSL 里构建的 Linux 版，构建后会用 patchelf 清除 libcurl 符号的版本引用（如 Ubuntu 的 `CURL_OPENSSL_4`），拿到没有版本符号的 libcurl 的服务器（如 CentOS）上也能运行；WSL 里要装 patchelf（`sudo apt install patchelf`）。

## 第一次运行

```
./ember-exchange start
```

第一次启动会在程序所在目录自动生成 `ember-exchange-data/` 目录：

- `config.json`：默认配置。
- 服务数据：用户表 `users.json`、示例的文件库、站点、股市与裕兴世界文字，都在同一个目录里。
- 默认用户 **8001**，口令 **8010**，1000 个信用点，请尽快改。

然后直接在后台开始监听，终端马上回到提示符，可以在同一个终端继续输入其他命令。监听失败（端口被占用等）时 `start` 会把原因显示在终端里。

## 命令行

```
ember-exchange <命令> [-c 配置文件]
```

| 命令 | 作用 |
| --- | --- |
| `start` | 在后台启动；监听成功才返回，失败时显示原因；已经在运行时提示并退出 |
| `stop` | 停止后台运行的电话局（最多等 10 秒） |
| `restart` | 重新启动；没有在运行时就直接启动。改了配置文件之后用它 |
| `status` | 显示版本与构建时间、是否在运行、进程号、配置与日志位置 |
| `run` | 在前台运行，日志写到终端，`Ctrl+C` 退出（调试、systemd 用） |
| `add-user 用户名 [信用点]` | 添加用户，信用点默认 0；口令从标准输入读一行，不放在命令行里 |
| `install-service [--user 用户]` | 登记 systemd 服务（Linux，需要 root），用法见“登记成系统服务” |
| `uninstall-service` | 停用并删除 systemd 服务（Linux，需要 root） |
| `help` | 显示帮助 |

```
./ember-exchange start
./ember-exchange status
./ember-exchange add-user alice 500
口令：
./ember-exchange restart
./ember-exchange stop
```

- `-c`、`--config`：用指定的配置文件，不给时用程序所在目录的 `ember-exchange-data/config.json`；配置文件所在的目录就是服务数据目录，服务数据、进程号文件、日志都在里面，所以同一台机器上可以用不同目录里的配置文件各运行一份。
- 用户名 1 到 15 个字符（字母、数字、`_`、`.`、`-`），口令 1 到 32 个可见 ASCII 字符。电话局运行中加用户不用重启，它发现用户表被改过会自动重读。
- 改口令、改信用点、删除用户：用 Windows 窗口程序的“用户管理…”，或直接编辑 `users.json`（运行中改也会自动重读）。
- 后台进程的终端输出（启动失败的原因）在 `ember-exchange-data/console.log`，运行日志在 `ember-exchange-data/logs/`，每天一个文件。

退出码：0 成功，1 失败（监听失败、没有在运行等），2 用法、配置或用户文件不对，`status` 没有在运行时是 3。

版本号与构建时间：`help` 的第一行、`start` 成功后、`status` 的第一行都显示“Ember 仿真电话局 <版本>（构建于 <日期 时刻>）”，启动日志里也有；版本号在 `core/src/config/version.hpp` 里改，构建时间取本次构建的时刻（每次 `exchange:build` 都刷新）。服务器上的程序是不是最新，看这一行就知道。

## 配置文件

`ember-exchange-data/config.json`，缺的项用默认值，不认识的项忽略，值不合格时整份配置作废并说明原因：

```json
{
  "version": 1,
  "listen": { "address": "0.0.0.0", "port": 6860 },
  "lines": { "firstNumber": 8001, "max": 200, "maxPerAddress": 4, "maxIdlePerAddress": 50 },
  "site": { "port": 8080, "browsePrivateAddresses": false },
  "services": [ { "number": "68571133", "modems": 4 } ]
}
```

| 项 | 默认 | 说明 |
| --- | --- | --- |
| `listen.address` | `0.0.0.0` | 监听的 IPv4 地址，线路与站点共用。默认所有网卡都监听，其他电脑也能连；只让本机能连改成 `127.0.0.1` |
| `listen.port` | `6860` | 线路端口，Ember 的“设置电话线”填这个 |
| `lines.firstNumber` | `8001` | 用户线号码，按连上来的顺序从它往后分配 |
| `lines.max` | `200` | 同时连上的线路上限 |
| `lines.maxPerAddress` | `4` | 同一个 IP 地址同时活跃（摘机、拨号、振铃、通话、听忙音）的线路上限，空闲挂机不占 |
| `lines.maxIdlePerAddress` | `50` | 同一个 IP 地址同时登记的线路总数上限（含空闲），不能小于 `maxPerAddress` |
| `site.port` | `8080` | HTTP 站点端口；`0` 不开站点；不能和 `listen.port` 相同 |
| `site.browsePrivateAddresses` | `false` | 学习机上的网页浏览能否取本机与内网地址 |
| `services[].number` | `68571133` | 服务号码（1 到 16 位数字），与上网软件的默认号码一致 |
| `services[].modems` | `4` | 这个号码同时能接几路 |

配置里的服务号码、端口等改了要 `restart`。

## 放在云服务器上

- 云服务器的公网 IP 通常不在网卡上（网卡上只有内网 IP），监听地址不能写公网 IP，用默认的 `0.0.0.0`。
- 云厂商的安全组与服务器的防火墙都要放行 `listen.port`（默认 6860）；开了站点还要放行 `site.port`。
- Ember 里“设置电话线”填服务器的公网 IP 与 `listen.port`。
- 用户口令在 `users.json` 里是明文，文件只给所有者读写；服务器上不要让其他用户读到它。

## 登记成系统服务

Linux 上像 nginx 那样交给 systemd 管理：

```
sudo ./ember-exchange install-service --user ember
sudo systemctl enable --now ember-exchange
```

- `install-service` 写出 `/etc/systemd/system/ember-exchange.service`，其中的程序、配置文件取当前用的路径（`-c` 指定的配置文件，默认程序旁的 `ember-exchange-data/config.json`），用前台的 `run` 运行，异常退出 5 秒后自动重启。
- `--user` 指定运行服务的系统用户，不给时是 root；这个用户要能读写配置文件所在的目录（服务数据也在那里）。
- `systemctl enable` 开机自启，`systemctl start`、`stop`、`restart`、`status` 管理运行；日志用 `journalctl -u ember-exchange` 看。
- 服务运行时，`ember-exchange status`、`stop`、`add-user` 同样有效；已经用 `start` 在后台运行时，先 `stop` 再启动服务。
- `sudo ./ember-exchange uninstall-service` 停用并删除服务。

## 服务数据

都在配置文件所在的目录（默认 `ember-exchange-data/`）里，缺的启动时自动生成示例，直接改文件即可：

| 路径 | 内容 |
| --- | --- |
| `config.json` | 配置（见“配置文件”） |
| `users.json` | 用户名、口令（明文）、信用点 |
| `messages.json`、`attachments/` | 信箱与论坛（论坛在 `boards` 里增减，默认只有 `general`）、附件 |
| `files/<库名>/` | 文件库：每个子文件夹是一个库；库里 `library.txt` 第一行是库说明，`index.txt` 每行“文件名 Tab 说明”；单个文件不超过 470000 字节 |
| `site/` | 站点：名为主机名的子文件夹（如 `site/www.bta.net.cn`）是这个主机名的网站，学习机上输入这个主机名时直接读它；其他文件由 HTTP 站点提供。第一次建出来的 `site/index.html` 是“注册测试账号”页（用户名、口令、信用点三个字段），表单提交到站点自带的 `POST /register`，账号写进 `users.json`，注册后马上能在上网软件里登录；每个字段、每个地址每小时 10 次、总人数 2000、信用点最多 1000 都有限制。已有 `site/` 目录时不会覆盖首页，要换成注册页就删掉整个 `site/` 目录再重启（会重建示例） |
| `stock/`、`yuxing2/` | 股市传真与裕兴世界的文字文件（UTF-8） |
| `logs/` | 每天一个日志文件 |

## 学习机怎么用

见 [../help/manual/network.md](../help/manual/network.md)。
