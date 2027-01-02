# mapper 插件规范

mapper 插件提供 FC 卡带（含学习卡）上的 mapper 芯片，也能用模拟器已有的硬件模块描述一台插卡学习机：声明卡带有哪些存储元件、地址如何译码、要哪种主机，用 `hardware` 声明制式、键盘、语音芯片、软驱等设备与它们的地址映射，寄存器与磁带的接线用清单里的声明表达（宿主原生执行），声明写不出的逻辑用脚本实现；用户把学习卡或学习机 BIOS 的 NES 文件放进模拟器就能开机，增加一台学习机不用写 C++。内置的整机机型（自带 `.rom` 文件，译码与胶合逻辑在主机型号里）不属于本规范，见 [02-硬件模块.md](02-硬件模块.md)。模拟器程序不内置任何 mapper，更新或增加卡带适配只需安装或更新插件。本文写给插件作者，也是核心实现插件宿主的依据。硬件结构见 02。

状态说明同 [01-软件架构设计.md](01-软件架构设计.md)。

随应用分发的帮助文档里有面向插件作者的“插件开发手册”（`help/plugin/`，见 06 第 10 节），内容以本文为依据；修改本文的规则或插件宿主的行为时，同步手册的对应页。

## 1. 决策

| 决策项 | 结论 | 状态 |
| --- | --- | --- |
| 插件的含义 | 插件就是卡带（含学习卡）上的 mapper 芯片，也可以描述一台插卡学习机：清单描述卡带的存储区、窗口与寄存器，`hardware` 声明用到的设备，脚本实现芯片行为 | 已定 |
| 范围 | 卡带（含学习卡）与以 NES 文件开机的学习机；内置整机机型（用 `.rom` 开机）的译码与胶合逻辑在主机型号里，不属于本规范 | 已定 |
| 不内置 | 程序里没有任何内置 mapper，包括 NROM；官方 mapper 以插件形式预装（内置在程序里） | 已定 |
| 主机的选择 | 清单按名字选择主机型号（`host` 字段，目前只有 `fc`）；`hardware` 只能按类型名从设备目录里选主机已有的设备，不能修改芯片内部与设备内部 | 已定 |
| 硬件声明 | `hardware` 声明制式、接在输入口 `$4016-$4017` 上的设备、接在卡带地址范围内的设备，设备由主机创建并持有，地址映射由宿主原生执行；`profiles` 让同一块板子上的多张卡共用一个插件，见第 4.11 节 | 已定 |
| 匹配 | 按 NES 文件头的 mapper 号和变体匹配，规则写在清单里；程序只做通用查询，不认识任何具体卡带；没有匹配的插件时按 `mappers.noMatch` 报错，不自动识别成整机机型，学习机整机的 ROM 只能走“机型与 ROM”开机 | 已定 |
| 脚本语言 | JavaScript（ES2023 模块），推荐用 TypeScript 编写后打包为单个文件 | 拟定 |
| 运行环境 | C++ 核心中的 QuickJS-ng，每个插件一个独立的运行时；不能访问文件、网络与进程，一切外部访问只经宿主对象 `ctx` | 拟定 |
| 调用方式 | 寄存器读写、查表与磁带边沿计时优先写成清单里的声明，由宿主直接执行，不进脚本；脚本只在声明不够用的地方被调用（回调脚本的寄存器、查表表项的首次计算、定时事件、复位、输入）；脚本不逐周期回调，译码结果（bank 窗口）由宿主保存并直接使用 | 拟定 |
| 状态可见 | 脚本的内部寄存器必须声明并放在宿主管理的状态对象里，调试服务可随时读写 | 拟定 |
| 接口版本 | 插件接口版本为整数，当前为 `1`；只在破坏性变更时加一 | 拟定 |
| 包格式 | 扩展名 `.emap` 的 zip 文件 | 拟定 |
| 游戏包 | 扩展名 `.enes` 的 zip 文件，根目录平铺一个 `.nes` 与一个 `.emap`；加载时只用包内插件临时开机，不进插件登记；文件菜单可把当前卡带与开机插件导出成游戏包，见第 5.1 节 | 已定 |

## 2. 概念

- NES 文件是卡带的内容：PRG、CHR、文件头。加载时宿主把它解析成规范化的卡带描述，再按它匹配插件。
- 插件按清单创建卡带：存储芯片和 mapper 芯片；然后把卡带插入主机的卡槽。
- mapper 芯片的职责与真机一致：响应 CPU 与 PPU 的访问，决定卡槽上的每个地址落在哪个存储芯片的哪个位置，必要时处理寄存器、计时和中断。
- 译码表：宿主按“窗口”保存译码结果。寄存器写入时修改窗口（如把 `$8000-$9FFF` 指向 PRG 的第 5 个 8K；可以写成声明，也可以由脚本做），之后的读写由宿主直接按窗口访问存储区，不再调用脚本。这与真机一致：译码输出只在寄存器写入时变化。

## 3. 插件包

插件包是扩展名为 `.emap` 的 zip 文件，根目录包含：

| 文件 | 内容 | 是否必需 |
| --- | --- | --- |
| `manifest.json` | 清单，见第 4 节 | 必需 |
| `main.js` | 脚本，单个 ES 模块，默认导出一个对象；不能再引用其他文件；清单里没有回调脚本的寄存器、没有查表、也不处理键盘、鼠标、磁带边沿的 mapper 可以没有（如 `nrom`，寄存器都写成声明；查表的表项计算仍要脚本） | 有脚本逻辑时必需 |
| `icon.png` | 图标，正方形，不小于 64 像素 | 可选 |

- 包内不允许出现其他文件、目录与符号链接；`main.js` 不超过 1 MB，`manifest.json` 不超过 256 KB，整个包不超过 2 MB。
- 文件名必须严格等于上表的名字（区分大小写）；绝对路径、盘符、反斜杠、含 `..` 的名字按路径穿越拒绝；加密或使用不支持的压缩方式的条目、重复的条目、解压后超过上限的条目都拒绝（按压缩包目录里声明的大小判断，不会先解压再检查）。
- `icon.png` 必须是 PNG，宽高相等且不小于 64 像素。
- 包末尾可以有 zip 注释，读取时忽略；官方插件包由打包脚本附一段 256 字节的可压缩注释，原因见 06 第 7 节。
- 开发时可以直接加载未打包的插件目录（含 `manifest.json` 与 `main.js`，可选 `icon.png`），修改后用 `mappers.reload` 重新加载，不用反复打包，见第 7 节的开发目录。

## 4. 清单

### 4.1 基本字段

| 字段 | 类型 | 说明 |
| --- | --- | --- |
| `id` | 字符串 | 插件标识，小写字母、数字与 `-`，3 到 40 个字符；安装后不能修改 |
| `name` | 字符串 | 显示名称，不超过 40 个字符 |
| `version` | 字符串 | 插件版本，`主.次.修订` |
| `apiVersion` | 整数 | 插件接口版本，当前为 `1` |
| `publisher` | 字符串 | 发布者名称 |
| `description` | 字符串 | 一两句话的说明，可选 |
| `host` | 字符串数组 | 要求的主机型号，目前只有 `fc`（`["fc"]`）；宿主按第一个存在的型号装配 |
| `devices` | 字符串数组 | 可选；卡带用到的外设，目前只有 `mouse`（鼠标），最多 1 项、不重复；不写等于没有外设，见下面的说明 |
| `busConflict` | 布尔 | 可选，默认 `false`；写寄存器时是否发生总线冲突：CPU 写入的数据与该地址当前读到的 ROM 字节相与，再交给寄存器的处理；该地址没有映射 ROM 时不相与；每次复位回到这个值，脚本可以用 `ctx.busConflict.set(true 或 false)` 按变体改 |
| `match` | 数组 | 匹配条件，见第 4.2 节 |
| `hardware` | 对象 | 可选，卡带声明的硬件，见第 4.11 节 |
| `profiles` | 对象 | 可选，命名的硬件配置，`match` 的 `profile` 引用它们，见第 4.11 节 |

- 清单里不认识的字段一律拒绝（`mappers.invalidPackage`），`wires`、`uses`、`irq` 也是不认识的字段：卡带上用到的设备写在 `hardware`（第 4.11 节），脚本经 `ctx.device(标识)` 访问它们；卡带要向 CPU 发中断只能经 `ctx.irq`。
- `devices` 声明卡带的脚本要用鼠标，界面据此决定要不要把鼠标交给这张卡带：整机机型（学习机）自带串口鼠标，不看这个字段；经典 FC 只有声明了 `mouse` 的卡带，或 `hardware` 里声明了鼠标类设备（`mouse-subor24`、`mouse-ps2`、`mouse-yuxing`、`mouse-bung`，见第 4.11 节）的卡带，点击画面才会捕获鼠标，都没有的卡带点不进去。不认识的外设名、重复的外设、不是数组的写法一律拒绝（`mappers.invalidPackage`）；`mappers.list`、`mappers.info` 的插件摘要与 `runtime.status`、`cartridges.info` 的卡带信息里都带 `devices`。声明了 `mouse` 的卡带用 `onMouse` 接收鼠标事件（见第 6.5 节）。

### 4.2 匹配

宿主解析 NES 文件头，得到规范化的卡带描述：

| 字段 | 含义 |
| --- | --- |
| `mapper` | mapper 号 |
| `variant` | 变体：NES 2.0 头取 submapper；旧 iNES 头取头部第 9 字节（从 0 数起）右移 1 位，已用原版 `SB2K_BIOS.NES` 核对：第 9 字节为 `02`，变体为 1 |
| `prgSize`、`chrSize` | PRG、CHR 的字节数 |
| `mirroring`、`battery`、`trainer` | 头里的镜像方式、电池标志、训练器标志 |
| `nes20` | 是否是 NES 2.0 头 |
| `prgRamSize`、`prgNvramSize`、`chrRamSize`、`chrNvramSize` | 头里写明的 PRG RAM、PRG NVRAM（带电池）、CHR RAM、CHR NVRAM 字节数；只有 NES 2.0 头写明（字节 10、11 的每个半字节，0 表示没有，否则是 `64 << n`），旧 iNES 头没有写明，在 `ctx.header` 里为 `null` |
| `crc32Prg`、`crc32All` | PRG 的校验值、PRG 加 CHR 的校验值 |

`match` 的每一项是一组条件，必须写 `mapper`，其余可选：`variant`、`prgSize`、`chrSize`、`chr`（`"present"` 表示文件里有 CHR ROM，`"none"` 表示没有）、`nes20`（布尔值：true 只匹配 NES 2.0 头，false 只匹配旧 iNES 头；按 submapper 分发时写 `nes20: true` 加 `variant`，避免旧头第 9 字节算出的变体误撞）、`crc32Prg`、`crc32All`；写出的条件必须全部满足，任一项满足即匹配；另可写不算条件的 `profile`，选用 `profiles` 里的一份硬件声明（第 4.11 节）。`crc32Prg`、`crc32All` 在清单里写成 8 位十六进制字符串（如 `"A1B2C3D4"`，大小写均可）。

文件头的解析规则（`core/src/logic/cartridges/ines-parser.cpp`）：

- 魔数为 `NES` 加 `1A`；开头是 `UNIF`、`FDS` 加 `1A` 的文件报“不支持的格式”，魔数不对或不足 16 字节报“不是 NES 文件”。
- 第 7 字节的位 2-3 为 2，并且按 NES 2.0 算出的 PRG、CHR 大小加上文件头与训练器不超过文件长度时，按 NES 2.0 解析（mapper 为 12 位、变体取 submapper、大小高位与指数写法都支持）；否则按 iNES 1.0。
- 训练器（512 字节）跳过，只记录标志；文件比头里声明的内容长时，多出的部分忽略；文件比声明的短报“文件被截断”，PRG 大小为 0 报“文件头不合法”。
- 镜像：第 6 字节的位 3 为四屏，否则位 0 为垂直、清零为水平。
- 制式（`description.region`，只用来自动选制式，不是匹配条件）：NES 2.0 头取第 12 字节的低 2 位（0 与 2 是 NTSC，1 按 PAL，3 是 Dendy 时序）；旧 iNES 头取第 9 字节的位 0（1 按 PAL），只在第 11 到 15 字节全是 0 时才信（这几个字节常被写进别的内容）；其余都是 NTSC。
- 错误码：`cartridges.notInes`、`cartridges.truncated`、`cartridges.unsupportedFormat`、`cartridges.invalidHeader`。

- 同一个 mapper 号可以对应多种卡带，用变体或校验值区分；可以写成一个插件的多项匹配，也可以每种卡带一个插件。
- 多个插件同时匹配时，写出条件更多的优先（一个插件有多项匹配时取它满足的各项里条件最多的）；条件数相同时报冲突，`mappers.conflict` 的说明列出同样匹配的插件，用户停用其中不需要的即可。“用户在 mapper 插件对话框选择并记住”**后续阶段**再做（需要首选项存储与对应的请求）。
- 没有任何已启用的插件匹配时不运行，`mappers.noMatch` 的说明写明“缺少 mapper 号 N、变体 V 的插件”（匹配的插件都被停用时改为提示去启用），界面据此给出打开“mapper 插件”页的入口。
- 宿主只比较这些规范化字段，不理解它们对应哪张卡带。
- 没有匹配插件的学习机 BIOS 文件（如 SB2K 的 BIOS 导出成的 NES 文件）同样按 `mappers.noMatch` 报错，程序不会把它识别成整机机型，也不允许改 mapper 号强行运行；整机机型的 ROM 只能走“机型与 ROM”开机，见 02、05；171 号的步步高学习卡由插件 `bbk-928` 开机（第 9 节）。

### 4.3 存储区

`storage` 声明卡带上的存储芯片，每项：

| 字段 | 说明 |
| --- | --- |
| `id` | 存储区标识，同一插件内不重复 |
| `kind` | `rom` 或 `ram` |
| `from` | `rom` 的数据来源：`file.prg` 或 `file.chr`（NES 文件里的数据） |
| `size` | `ram` 的字节数，整数；或 `{ "header": 头里的哪一项, "default": 默认字节数 }`，大小取自文件头，见下面的说明 |
| `battery` | `ram` 是否带电池；带电池时存档文件按卡带保存 |
| `flash` | 仅 `rom` 可写：是闪存（命令序列：解锁、字节编程、扇区/整片擦除、厂商 ID 读），`from` 为 `file.prg` 与 `file.chr` 的各至多一个；命令写入经 `ctx.storage(id).flashCommand` 交给宿主原生执行，改动存成 IPS 差异文件 |
| `flashChip` | 仅闪存可写：芯片型号，`sst39sf040`（默认）或 `s29`（S29 系列：解锁后写命令，旁路编程、扇区擦除、厂商 ID 读，扇区 64K、末页细分）；不同芯片的命令序列与 ID 字节由宿主按型号处理 |
| `fallback` | 仅 `rom` 可写：来源为空时改用的存储区，写成内联的存储区声明，目前只支持 `{ "kind": "ram", "size": 字节数或 { header, default }, "battery": 可选 }`（如文件没有 CHR 时用 8K 的 CHR RAM）；来源为空又没有 `fallback` 时存储区容量为 0，窗口读到开放总线 |

- 只声明卡带上的存储区；芯片内与主板上的存储不能在这里声明或修改，见 02 第 5 节。
- `id` 用小写字母、数字与 `-`，不超过 32 个字符；最多 16 个存储区；`ram` 的整数 `size` 为 1 到 16 MiB。
- 大小取自文件头：`header` 是 `prgRam`、`prgNvram`、`prgAny`、`chrRam`、`chrNvram` 之一，`default` 为 0 到 16 MiB。头里写明了（NES 2.0）就用头里的，写明为 0 的存储区容量为 0；没写明（旧 iNES 头）时：`prgRam` 在文件带电池时为 0、否则取 `default`，`prgNvram` 在文件带电池时取 `default`、否则为 0，`chrRam` 取 `default`，`chrNvram` 为 0。`prgAny` 是卡带默认挂在 `$6000` 的那块 RAM：`prgNvram` 的结果不为 0 时用它（并带电池），否则用 `prgRam` 的结果（不带电池），所以这种存储区是否带电池由文件头决定，不写 `battery`。容量为 0 的窗口读到开放总线、写入被丢弃。
- ROM 拒绝普通写入（经窗口写入被丢弃，经 `ctx.storage(id).write` 写入返回 `false`）；闪存只经 `flashCommand` 按命令序列改，厂商 ID 模式时整个芯片的窗口读返回 ID 字节（按 `flashChip` 型号与地址低位取值，如 SST39SF040 地址低 9 位为 0 读 $BF、为 1 读 $B7，其余 $FF），由宿主原生处理，不回调脚本。上电复位时不带电池的 RAM 清零，带电池的保持，闪存的命令状态、厂商 ID 模式与旁路模式清除；软复位时所有 RAM 与闪存保持。
- 存档文件按卡带保存（已实现）：带电池的 RAM 存储区按清单顺序拼成一份 `.sav`，后接各电路的电池数据（如 MMC5 的扩展 RAM，只有文件头带电池的卡带才接）；闪存相对文件原文的改动存成 IPS 补丁 `.ips`。文件放在用户数据目录的 `saves/` 下，文件名是卡带文件名（不含扩展名）加内容校验值（`<文件名>-<crc32All>.sav` 与 `.ips`）。装入卡带时读入（大小对不上或补丁不合格式时写系统错误日志并忽略）；运行中电池数据改过时至多每 5 秒写一次，换卡带、取出、断电、读档与核心停止时立即写回；写入先写临时文件再改名，写失败写日志并保留脏标志待下次重试。没有来源文件的装配（测试）不读不写。
- 训练器的内容目前不载入存储区（**后续阶段**按需要加入），只在 `ctx.header.trainer` 里给出标志。

### 4.4 窗口与初始译码

`windows` 声明可切换的窗口，每项：

| 字段 | 说明 |
| --- | --- |
| `id` | 窗口标识 |
| `bus` | `cpu` 或 `ppu` |
| `range` | 窗口覆盖的地址范围，如 `$8000-$9FFF` |
| `storage` | 窗口访问的存储区；可以写成存储区标识的数组（最多 4 个），第一个是复位后绑定的，脚本用 `select` 在其中切换（如同一地址范围在 ROM 与 RAM 之间切换） |
| `size` | 一个 bank 的字节数，必须等于窗口大小 |
| `initial` | 复位后指向的 bank，可以是整数，或 `last`、`first`；负整数从末尾数（`-1` 是最后一个，`-2` 是倒数第二个，不用取模，所以 bank 数不是 2 的幂也成立） |
| `access` | `r` 或 `rw`；指向 ROM 时只能是 `r` |
| `remap` | 可选，读地址的声明式改写（见下） |

`remap` 让宿主在读取时改写地址，不进脚本（“读 ROM 的同时地址被 DIP 开关改写”一类的卡带用）：`(状态 state & mask) == value` 时，读地址的低 `bits` 位替换为状态 `from` 的低 `bits` 位。字段：`state`（条件状态名）、`mask`（可选，默认全部位）、`value`（可选，默认 0，必须在 mask 内）、`bits`（1 到 12）、`from`（提供替换值的状态名）；两个状态都必须在 `state` 里声明。只影响读（含调试读与地址落点查询），写入不受影响；官方的 `bmc70in1`、`eh8813-a` 用它。

- 窗口之间的地址范围不能重叠；没有被窗口或寄存器覆盖的卡槽地址按开放总线处理。
- CPU 侧的窗口只能在卡带的地址 `$4020-$FFFF`；PPU 侧的窗口只能在图案表地址 `$0000-$1FFF`（名称表地址的连法见下面的 `nametable`）；`initial` 不写时为 `first`。
- bank 号按存储区的 bank 数取模（bank 数为存储区容量除以 `size` 向下取整，至少为 1，真机的地址线只连低位）；`setOffset` 的字节偏移按存储区容量取模；窗口访问越过存储区末尾时从头回绕（镜像），所以 16K 的 PRG 放进两个 16K 的窗口就是镜像。`unmap()` 之后读按开放总线、写被丢弃，再调用 `setBank`、`setOffset` 重新映射。
- `access` 为 `rw` 的窗口必须指向 `ram`，或指向带 `fallback` 的 `rom`（文件没有这部分数据时它是 RAM，有数据时是 ROM，写入被 ROM 拒绝）；`storage` 是数组时，其中有一项满足即可，窗口当前绑定的是 ROM 时写入被拒绝，`access` 只是上限，脚本可以用 `setAccess('r')` 临时写保护。
- `nametable` 声明名称表的初始连法：`header`（按文件头）、`horizontal`、`vertical`、`single0`、`single1`、`four`、`custom`；脚本可以在运行中改。上电复位回到初始连法。`four` 由卡带自带 4K 的名称表显存响应（`$3000-$3EFF` 是 `$2000-$2EFF` 的镜像），其他连法经显存控制线用主板的 2K 显存，见 02 第 4 节。
- `custom`：逐个名称表映射。名称表地址 `$2000-$2FFF` 分成 4 个 1K 的槽（`$3000-$3EFF` 是它们的镜像），脚本用 `ctx.nametable.map(槽, 来源, bank)` 给每个槽指定来源：`'ciram0'`、`'ciram1'`（主板显存的两页，`bank` 忽略）或清单里的存储区标识（卡带自己响应，`bank` 是 1K 页号，按存储区容量取模；ROM 来源只读，RAM 来源可写）；脚本没有给过的槽按 `ciram0`；`ctx.nametable.set` 会让名称表回到一种固定连法，之后再 `map` 又回到逐槽映射；清单不是 `custom` 时调用 `map` 抛 `RangeError`。上电复位清除全部映射。

### 4.5 寄存器与处理方式

`registers` 声明卡带上的寄存器地址范围，每项：

| 字段 | 说明 |
| --- | --- |
| `bus` | `cpu` 或 `ppu` |
| `range` | 地址范围，如 `$4100-$4107` |
| `read`、`write` | 这个范围怎么处理读、写：`true` 回调脚本；对象由宿主直接执行（声明式，见下）；不写或 `false` 表示不处理（读写落到窗口或开放总线） |

**读的声明**（`read` 是对象时，`value`、`open`、`state` 必须且只能写一个）：

| 字段 | 说明 |
| --- | --- |
| `value` | 驱动固定值（0 到 255） |
| `open` | 写 `true`：不驱动数据线，读到总线上最近的值 |
| `state` | 驱动这个状态的低 8 位 |
| `releaseIrq` | 可选，`true` 时每次读完撤销卡带的 IRQ |

**写的声明**（`write` 是对象时，`state`、`bank`、`update` 至少写一个，或者只写 `circuit`；同一次写入依次做 `state`、`bank`、`update`）：

| 字段 | 说明 |
| --- | --- |
| `state` | 把写入的数据（8 位）存进这个状态，按位宽截断 |
| `bank` | 数组（1 到 8 项），每项 `{ "window", "shift", "mask" }`：把窗口切到 bank `(数据 >> shift) & mask`；`shift` 为 0 到 7（默认 0），`mask` 为 1 到 255（默认 255）；bank 号再按窗口的规则取模 |
| `update` | `{ "table": 表标识, "into": 状态名 }`：按表的索引查表（第 4.8 节），结果存进这个状态 |
| `circuit` | 电路标识（第 4.10 节）：把写入的地址与数据交给这个电路的寄存器，再按电路的接线设置窗口；与 `state`、`bank`、`update` 互斥 |

- 只有落在声明范围内的读写才被寄存器处理，其余访问由窗口直接处理；声明式寄存器由宿主原生执行，不进脚本，所以读写特别频繁的寄存器应当写成声明（脚本回调一次约几微秒到十几微秒，真实游戏会拖慢运行）。
- 寄存器范围可以与窗口的地址范围重叠：只读窗口（`access` 为 `r`）上的写入转给寄存器，读取仍由窗口直接处理。寄存器按读、写分别优先于窗口：声明了 `read` 的地址读由寄存器回答，声明了 `write` 的地址写只给寄存器（即使窗口是 `rw`，窗口也不再处理）。
- 寄存器范围之间不能重叠（同一总线上）；`read`、`write` 至少要有一个有处理；同样受窗口的地址限制（CPU 侧 `$4020-$FFFF`，PPU 侧 `$0000-$1FFF`）。
- 声明里引用的状态、窗口、表必须存在，否则拒绝（`mappers.invalidPackage`）。
- 调试读取（`peek`）不会触发回调：声明的固定值与状态可以直接读到，回调脚本的寄存器与 `open` 读不到值。
- 回调脚本的读寄存器只返回它驱动的整个字节，**没有“只驱动其中几位、其余位保持总线上最近的值”的办法**：寄存器读写的地址范围不要盖住 `$8000-$FFFF` 的程序 ROM 并声明 `read: true`（每次取指都会进脚本，约 2 微秒一次，会把模拟拖慢到不可用），需要“读 ROM 的同时又改变读出的值”的 mapper（读地址被 DIP 开关改写的多合一卡等）暂不支持；读寄存器时芯片没有驱动的位，脚本按 0 返回。

### 4.6 状态声明

`state` 声明卡带的内部寄存器，每项：`name`（字母开头的 camelCase，不超过 32 个字符）、`bits`（位宽，1 到 32）、`description`，可选 `initial`（不超过位宽）。脚本只能读写已声明的状态（`ctx.state` 不能增加属性，写未声明的状态抛出 TypeError），写入时按位宽截断；上电复位时清零。写了 `initial` 的状态在每次复位（上电与软复位）时回到这个值（如真机的寄存器在复位时置位），没写的只在上电时清零、软复位保持。调试服务可以读写它们，见 04（读写请求属于后续阶段，目前经 `MapperCartridge::state` 只读）。声明式寄存器、查表与磁带计时（第 4.5、4.8、4.9 节）都经状态存取，所以不用脚本也能看到卡带的内部寄存器。

### 4.7 设置项

`settings` 声明用户可调的选项（可选），写法同如见的模型插件设置项：`key`、`label`、`kind`（`text`、`choice`、`switch`）、`default`、`description`；`choice` 还要写 `options`（每项 `{ "value", "label" }`，`default` 必须是其中一个取值），`switch` 的 `default` 是布尔值。脚本经 `ctx.settings.get(key)` 读取：`text`、`choice` 返回字符串，`switch` 返回布尔值，不认识的 `key` 抛 `RangeError`。**后续阶段**：目前只有出厂默认值，没有设置页，用户改不了（卡带上的 DIP 开关因此固定在默认位置）；设置页与保存做好后 `ctx.settings.get` 返回用户的选择，脚本不用改。

### 4.8 查表

`tables` 声明查表（可选，最多 16 张）：寄存器写入时按一组输入拼成索引，查出一个值存进状态。表项的内容由脚本算出来，宿主只在第一次遇到某个索引时调用一次脚本并缓存，之后同样的索引直接取缓存，所以逻辑方程可以写成可读的脚本，运行时仍是原生速度。每项：

| 字段 | 说明 |
| --- | --- |
| `id` | 表标识，同一插件内不重复；脚本里的计算函数是 `tables.<id>` |
| `index` | 索引的来源，数组（1 到 8 项），按顺序拼成索引，第一项在高位 |
| `bits` | 表项的位宽（1 到 32），脚本返回的值按它截断 |

索引的来源，每项 `{ "from": ... }`：

| `from` | 其他字段 | 位数 | 取值 |
| --- | --- | --- | --- |
| `state` | `name`：状态名 | 状态的位宽 | 状态现在的值 |
| `address` | `shift`（0 到 15）、`bits`（1 到 16），`shift + bits` 不超过 16 | `bits` | 这次访问的地址的 `[shift, shift + bits)` 位 |
| `data` | `shift`（0 到 7）、`bits`（1 到 8），`shift + bits` 不超过 8 | `bits` | 这次写入的数据的 `[shift, shift + bits)` 位 |
| `tape` | 无 | 1 | 磁带数据线现在的电平（主机没有磁带机时为 0） |

- 索引的总位数不超过 16（表最多 65536 项）。
- 脚本的计算函数：`export default { tables: { 表标识(ctx, ...各来源的值) { return 整数; } } }`，参数按 `index` 的顺序给出各来源取出的值；返回 0 到 4294967295 的整数，不是整数或越界按脚本错误处理（`mappers.scriptError`）。**必须是纯函数**：同样的参数得到同样的结果，不读取 `ctx.state` 之外会变的东西，不改变卡带状态，因为宿主会缓存结果；声明了表而脚本没有导出对应的函数时，安装与创建卡带都拒绝。
- 缓存按卡带保存，复位不清除；第一次遇到某个索引的那次写入会多花一次脚本回调的时间（仍受第 6.3 节的 50 毫秒限制）。

### 4.9 磁带

`tape`（可选）声明卡带与磁带机的接线，由宿主原生执行；主机没有磁带机时（如经典 FC 以外的主机）什么也不做。

| 字段 | 说明 |
| --- | --- |
| `comparator` | 数据线的比较器 `{ "low", "high", "invert", "adaptive" }`：采样不低于 `high` 为 1、不高于 `low` 为 0，之间保持原值；`invert` 为 `true` 时输出取反；`low`、`high` 是 -32768 到 32767 的整数且 `low` 小于 `high`；可选的 `adaptive` 是 `{ "releaseMs" }`，比较之前把采样按最近 `releaseMs`（1 到 1000 的整数毫秒）内的正负峰值居中并归一（中点取两个峰的中点，幅度折成 16000，不到 1000 的按 1000 算），`low`、`high` 按归一后的幅度写；门限跟着录音的幅度与偏置走，缓慢漂移与掉幅不会让半个周期漏掉；只在磁带的录音质量使卡上的读带程序读不稳时才写，换了磁带或读带程序要重新验证；每次复位（上电与软复位）设置一次，等同脚本在 `reset` 里调用 `setComparator`（第 6.6 节） |
| `timer` | 边沿计时 `{ "samples", "ticks", "scale", "irq" }`：数据线每次翻转，把距上一次翻转的时间（单位是 1/8 个采样，翻转时刻按相邻采样之间的插值定）累加进状态 `samples`；下降沿（翻转后为 0）时，把 `samples` 乘 `scale[0]` 除以 `scale[1]` 的 8 倍（整数除法，`scale` 仍按“每个采样折多少计时”写）加进状态 `ticks`，再把 `samples` 清零，`irq` 为 `true` 时拉低卡带的 IRQ |

- `comparator`、`timer` 至少写一个；`samples`、`ticks` 是已声明的两个不同的状态（`ticks` 的位宽决定计时的回绕）；`scale` 是两个 1 到 65535 的整数；`timer` 的 `irq` 为 `true` 时，每次复位也撤销 IRQ。
- 脚本也可以同时导出 `onTapeEdge`（第 6.6 节）：每次翻转先做 `timer`，再通知脚本。

### 4.10 电路

`circuits`（可选，最多 4 个）声明卡带上用到的 mapper 电路：主机里已有的芯片逻辑（实现契约 `MapperCircuit`，见 02 第 3.4 节），由宿主原生执行，所以寄存器译码、A12 计数、图案页锁存这类每帧上百上千次的逻辑不进脚本。每项：

| 字段 | 说明 |
| --- | --- |
| `id` | 电路标识，同一插件内不重复；寄存器声明的 `circuit` 与脚本的 `ctx.circuit(id)` 引用它 |
| `type` | 电路类型，主机里有的才行：`mmc3`（MMC3：8 个页寄存器、镜像位、PRG RAM 保护位、按 A12 上升沿计数的扫描线 IRQ）、`mmc2`（MMC2：8K 程序页、左右两个 4K 图案区各有两个页号、按取到 $FD、$FE 图块的地址切换）、`mmc4`（MMC4：16K 程序页，左半区锁存器认 8 个地址一组）、`jy-irq`（JY 公司 ASIC 的 IRQ 计数器：$C000-$C007 的 8 个寄存器，4 种计数源——CPU 的每个总线周期、A12 上升沿（不滤波）、PPU 对显存的每次读、CPU 的每个写周期，预分频与异或初值；不含存储与页号，不参与接线，寄存器由脚本经 `ctx.circuit(id).write` 转交）、`nametable-pattern`（背景图案表跟随名称表：背景图块按它所在的名称表选图案表 0 或 1，写寄存器位 n 为 1 表示名称表 n 的背景读图案表 1）、`nametable-font`（字库显示：背景图块的图案按名称表里的字节从图案 ROM 取字模，写寄存器选方式：0 关闭、1 单平面、2 字库页（单平面）、3 字库页（单色））、`nametable-band`（分带显示：屏幕分四条，每条用自己的 4K 图案页作图案表 1，写寄存器不为 0 打开分带，图案页号经 `wire.chr` 接线）、`nametable-quarter`（按名称表分四带读图案：位图模式下背景图块的图案取自图案 RAM 里与所在带对应的 4K 单元，写寄存器不为 0 打开）、`bitmap-text`（位图文字：打开后背景图块按“一格 16 字节、左右两列各取一半”的单色字模读取，写寄存器不为 0 打开；打开时精灵取色整体后移 2 项，经 `shiftsSpritePalette` 交给 PPU）、`mmc5`（MMC5：程序页寄存器与 RAM 写保护位、图案页寄存器（背景/精灵两组按取指自动切换，经 `wire.chr` 接线）、扫描线 IRQ、乘法器、1K 扩展 RAM（可当名称表、扩展属性或垂直分屏）、填充模式名称表；程序窗口与名称表映射由脚本按电路状态设置）、音源与 IRQ 电路（`vrc6-audio`、`vrc7-audio`、`mmc5-audio`、`sunsoft-5b`、`namco163-audio`、`drip`、`vrc-irq`，见下）、`rainbow`（Rainbow 开发卡：程序/图案/名称表换页寄存器、扫描线与 CPU 周期 IRQ、窗口分屏、扩展属性/背景/填充/精灵扩展、OAM 更新代码生成、NMI/IRQ 向量重定向、Wi-Fi 寄存器标志与 2 方波加锯齿波音源；FPGA RAM 经 `wire.mapperRam` 读，程序/图案/名称表窗口由脚本按电路状态设置） |
| `revA` | 可选；`true` 时 `mmc3` 的 IRQ 按 A 版行为（计数器从 0 重载到 0 不发 IRQ），其他类型忽略 |
| `mcAcc` | 可选；`true` 时 `mmc3` 的 IRQ 按 McAcc 计数模式：不滤波，A12 每次下降沿小计数器加 1，第 1 次让 IRQ 计数器走一步（装入锁存值或减 1），第 8 次清零小计数器；写 $C001（奇地址）同时清零小计数器；其他类型忽略 |
| `chrLatch` | 可选；`true` 时 `mmc3` 的图案页用左右锁存器选择：图案页 4K，取到地址按 $2FF8 屏蔽后为 $0FD0（位 3 选锁存值）或 $0FE8（锁存值 1）时翻转对应半区的锁存，下一次显存访问生效；左半区用 R0（锁存 0）或 R1（锁存 1），右半区用 R2 或 R4，寄存器的 1K 页号取高 6 位作 4K 页号，页号 0 指向图案 RAM（经存储区选择切窗口，见下）；接线的图案窗口必须列出两个存储区（第一项图案 ROM、第二项图案 RAM）；其他类型忽略 |
| `wire` | 可选，电路给窗口的接线（见下） |

`wire` 的字段（都可选）：`prg`（窗口标识数组，依次对应电路从 `$8000` 起按页大小排列的程序页）、`chr`（同理，从 `$0000` 起的图案页）、`mirroring`（`true` 时电路的镜像位控制名称表，名称表是 `four` 或 `custom` 时不起作用；电路还没有给出镜像时保持文件头的连法）、`ram`（窗口标识：按电路状态 `ramProtect` 的位 7（允许）、位 6（写保护）切换这个窗口的映射与写入）、`mapperRam`（存储区标识：电路在寄存器读写里要取的扩展 RAM，如 `rainbow` 的 FPGA RAM，宿主把它的读函数接给电路，偏移超出容量时回绕）。电路的页号按电路的位数给出，窗口按 bank 数取模（第 4.4 节），所以超出文件大小的页号自动回绕。

- 清单检查：`type` 必须是主机里有的类型（否则 `mappers.invalidPackage`）；`id` 不重复；`wire` 里的窗口必须存在，`prg`、`ram` 在 CPU 总线上、`chr` 在 PPU 总线上，数量不超过电路的页数，窗口大小等于电路给出的页大小；`mapperRam` 必须是已声明的存储区；寄存器声明里引用的 `circuit` 必须存在。
- 电路的 IRQ 线与脚本的 `ctx.irq` 在同一条卡带 IRQ 线上混合（任一来源为低即为低），互不覆盖；上电复位时电路复位。
- 只有声明了电路的卡带（或脚本导出了 `onA12`，见第 6.1 节）才会收到 PPU 的取指地址；电路的页号因显存访问而变化时（MMC2、MMC4 的锁存器），宿主重新按 `wire` 设置窗口。
- 页号需要再加工时（外部 bank 寄存器、掩码、偏移）不写 `wire`，由脚本用 `ctx.circuit(id).write` 把写入交给电路，再用 `ctx.circuit(id).bank`、`get` 取页号和内部状态自己设置窗口（官方的 `mmc3-*` 系列插件都是这样用的）；声明式寄存器 `write: { circuit }` 交给电路之后，脚本的 `onCircuit(ctx, id)` 被调用，可以在那里重算窗口。
- 电路除页号外还可以选窗口绑定的存储区（契约的 `bankStorageChoice`，给出窗口 `storage` 数组的下标）：宿主按接线设置窗口时先按它切换存储区再设 bank；`mmc3` 的图案锁存模式用它：锁存选中的页号为 0 时切到第二项（图案 RAM），其余切到第一项（图案 ROM）；不选存储区的电路不改变窗口当前的绑定。
- 电路的状态名（`ctx.circuit(id).get(名称)`）：`mmc3` 有 `selector`、`r0`-`r7`、`horizontalMirroring`、`irqLatch`、`irqCounter`、`irqEnabled`、`ramProtect`（上电值 $80：允许、可写），McAcc 模式另有 `a12Pulses`（A12 下降沿的小计数器），图案锁存模式另有 `leftLatch`、`rightLatch`；`mmc2`、`mmc4` 有 `prg`、`left0`、`left1`、`right0`、`right1`、`leftLatch`、`rightLatch`、`horizontalMirroring`；`jy-irq` 有 `irqEnabled`、`irqSource`、`irqDirection`、`irqPrescaler`、`irqCounter`、`irqXor`；`mmc5` 有 `prgMode`、`prg0`-`prg4`（$5113-$5117）、`protect1`、`protect2`、`exRamMode`、`ntMapping`、`chrMode`、`inFrame`、`scanlineCounter`、`irqPending`、`irqEnabled`、`splitTileNumber`、`multiplier`。
- 音源与 IRQ 电路（`vrc6-audio`、`vrc7-audio`、`mmc5-audio`、`sunsoft-5b`、`namco163-audio`、`drip`、`vrc-irq`、`jy-irq`）不含存储与页号、不参与接线：寄存器由脚本经 `ctx.circuit(id).write` 转交，需要读的（如 Namco 163 的 RAM、Drip 的声道状态）经 `ctx.circuit(id).read`；音源电路按 CPU 周期推进声道，经 `ExpansionAudio` 采样管线（带限降采样到主机采样率）在主机取声音时混入 APU，音量比按芯片（与真机的比例未核实）；IRQ 电路在主机取声音时追赶到现在并按计数源发 IRQ。`vrc7-audio` 是 6 声道 FM 合成（OPLL/YM2413，VRC7 乐器组，合成核用第三方库 emu2413）：$9010 选寄存器号、$9030 写数据，$E000 转发控制字（位 6 静音）；静音期间寄存器写入被忽略、输出电平冻结。`mmc5-audio` 是 2 个方波（无扫频，计时器每 CPU 周期走一步，周期小于 8 不静音）加 1 路 PCM（$5010 位 0 选读模式：CPU 读 $8000-$BFFF 的非零字节直接作输出；否则写 $5011 的非零值），输出极性与 APU 相反。
- MMC5 的显示与观察钩子在宿主原生执行：电路可拦截 PPU 读名称表的字节（`readsNametable`）与写名称表（`takesNametableWrites`/`writeNametable`，接收后主板显存不再写）、替换图案取指的字节（`readsVideo`）；逐次观察 CPU 读周期读到的值（`watchesCpuRead`，PCM 读模式）与 CPU 对 PPU 寄存器 $2000-$2007 的写入（`watchesPpuRegisters`，不含镜像）；显存读通知里切的页立即生效。
- 显示类电路（`nametable-pattern`、`nametable-font`、`nametable-band`、`nametable-quarter`、`bitmap-text`）不挂地址、不含存储：卡带在 PPU 每次读图案表时先把显存地址交给电路（背景与精灵靠属性字节之后的两次图案表读取区分），再让它改写读取的地址（`remapsVideoRead`）或直接给出读到的字节（`readsVideo`，可读卡带自己的名称表、图案 ROM 与图案 RAM）；它们的寄存器用声明式的 `write: { circuit }` 或脚本的 `ctx.circuit(id).write` 写入，只有声明了这类电路的卡带才会逐次读图案表。

### 4.11 硬件

`hardware`（可选）声明卡带或学习机比普通 FC 多出来的硬件：宿主按声明从设备目录里创建主机已有的模块并接线，由宿主原生执行，不进脚本，所以不受脚本回调速度的限制。设备目录只含程序里已有的设备（实现在 `bootstrap/hardware/hardware-catalog.*`，设备在 `bootstrap/hardware/devices/`，契约在 `contracts/hardware/cartridge-hardware.hpp`），插件只能按类型名选择，不能改设备内部；整机机型用的是同一份模块与装配件。

| 字段 | 说明 |
| --- | --- |
| `timing` | 制式：`region`（`ntsc`、`pal` 或 `dendy`；PAL 是任天堂 PAL 红白机的标准，每帧 312 行、vblank 从第 241 行起、CPU 约 1.6626 MHz、没有奇数帧跳点、声音用 PAL 的周期表；Dendy 是国产 50 Hz 机型（含学习机）的时序，每帧 312 行、vblank 从第 291 行起、CPU 约 1.7734 MHz、没有奇数帧跳点、声音用 NTSC 的周期表），可选 `frameLines`（只用于 `dendy`，312 或 313），可选 `nmiSuppressRace`（布尔，缺省 true）：PPU 在 vblank 置位前一个点读 `$2002` 会压下本帧的 vblank 标志与 NMI（经典 2C02 的竞争），声明 false 关掉它；裕兴 V5.0 一类 BIOS 用 7 周期循环轮询 `$2002` 等 vblank，Dendy 定长帧下轮询每帧都落在那个点上，标志被压下后一直等不到，须关掉；缺省是 NTSC |
| `ports` | 数组，最多 4 项，接在输入口 `$4016-$4017` 上的设备；每项 `id`、`device`、可选 `options` 与 `keymap`；手柄口保留，设备叠加在手柄口之上：接在单独信号线上的设备（键盘等）与手柄按线或合并；插在手柄插座上的设备（`mouse-subor24`、`mouse-ps2`、`mouse-yuxing`、`printer-status-line`）接通时占用插座，这个口的手柄位读作 0，没接通时不驱动任何位（鼠标在界面捕获期间接通，状态线在用户选了打印机时接通）；占用情况由设备自己给出，经 `runtime.status` 的 `padOccupants` 交给界面提示 |
| `bus` | 数组，最多 8 项，卡带地址范围内的设备；每项 `id`、`device`、可选 `options`；`range` 与 `map` 要么都写（设备占卡带地址），要么都不写（设备不占地址，只经脚本的 `ctx.device(id)` 访问） |

- `id` 用小写字母、数字与 `-`，在同一份声明里不重复，不能是 `tape`；`options` 的键是字母开头的 camelCase，最多 16 项。
- `map` 是 1 到 64 项的路由，每项 `address`、可选 `mask`（默认 `$FFFF`）、`read`、`write`（至少写一个）：总线上的绝对地址按掩码相与后等于 `address` 时，读写交给设备里名字为 `read`、`write` 的寄存器；`address` 在掩码之外还有位时拒绝；范围内没有路由的地址不驱动数据线，写入被丢弃。
- 占地址的设备不能与其他设备、CPU 侧的窗口、寄存器的地址范围重叠（写不占地址的设备可以在寄存器范围里的地址上由脚本自己转发，如邦谷 KW2000 的软驱）。
- `keymap` 把宿主上的物理键位名对应到设备键盘上的键位名，只写与设备默认键位不同的项；目标键位必须是这个键盘上有的；只有键盘类设备可以写，`keyboard-xt` 与 `keyboard-bung` 不收。声明了键盘类设备后，键盘事件只交给设备（键位表里没有的键丢弃），不当手柄用，也不交给脚本的 `onKey`；声明了鼠标类设备后，鼠标事件先交给设备，被设备收下的不再交给脚本的 `onMouse`。上电与复位时主机复位全部设备并松开键盘设备上的按键。
- 声明了用到打印机的设备（`printer-status-line`、`printer-parallel`）时，主机带一台虚拟针式打印机（与整机机型的相同，用户点系统栏的打印机图标选 9 针或 24 针，默认 9 针），设备经主机的并口写数据、控制线，读状态线。
- 安装时检查每个设备：类型在目录里且角色（`ports` 或 `bus`）对、选项、键位表、寄存器名都合格，否则拒绝（`mappers.invalidPackage`）；创建卡带时主机没有设备需要的资源（如软驱）报 `hardware.floppyUnavailable`。

设备类型（设备对脚本公开的寄存器、状态与事件也在这里）：

| 类型 | 角色 | 内容 |
| --- | --- | --- |
| `keyboard-matrix` | `ports` | 半边矩阵键盘（小霸王、步步高一类机型共用协议）：13 个扫描位置的矩阵，写 `$4016` 选扫描位置与半边（`$05` 回到起点、`$04` 位置加 1 并翻转半边、`$06` 只翻转半边），读 `$4017` 的位 1-4 得到 4 个键（按下为 0）；选项 `keys`（键位表：`subor` 默认、`bbg` 步步高）、`layout`（接线：`full` 默认、`reduced` 位置 9 之后回绕、`extended` Alt 与 Pause 对调并去掉第二个空格、`bt686` Alt 与 Pause 对调且没有扩展键盘标志；`bbg` 键位表只能用 `full`）、`altAtEnd`（布尔，Alt 接到 End 键的位置）；寄存器 `scan`（写）、`data`（读），没有状态 |
| `keyboard-pyramid` | `ports` | 逐列读出的矩阵键盘，读 `$4017` 的位 1；选项 `protocol`：`pyramid`（默认，金字塔）、`zecheng`（泽诚）、`kingwon`（金旺），各写法的命令字见 02 第 6.4 节；寄存器 `scan`（写）、`data`（读，`peek` 不推进列），没有状态 |
| `keyboard-xt` | `ports` | XT 键盘：按键的事件（按下/松开）按发生顺序每帧报一个，程序经 `$4016` 的命令分高、低半字节从 `$4017` 取走（协议见 02 第 6.4 节）；设备没有帧信号，在读写时按卡带制式的帧率同步；没有选项，不收 `keymap`，没有寄存器与状态 |
| `keyboard-fc` | `ports` | Family BASIC 键盘（行、列选择的矩阵）；寄存器 `scan`（写）、`data`（读），状态 `row` |
| `mouse-subor24` | `ports` | 小霸王式 24 位串行鼠标，插在手柄插座上；写 `$4016` 低三位为 1 时装包，之后 24 次读位 0 高位先出；选项 `invertCounts`（布尔，两个位移的大小取反）、`port`（1 是 `$4016`（默认）、2 是 `$4017`）；状态 `shifting`（包里还有没读走的位） |
| `mouse-ps2` | `ports` | 直接接在输入口线上的 PS/2 鼠标，插在手柄插座上；程序用写 `$4016`、读 `$4017` 位 0 自己按 PS/2 协议收发（协议见 02 第 6.4 节）；选项 `xFirst`（布尔，包里先放横向位移）、`speedPercent`（整数 10 到 1000，默认 100，界面位移换成鼠标计数时的百分比）；没有寄存器与状态 |
| `mouse-yuxing` | `ports` | 裕兴串行鼠标，插在手柄插座上；程序写 `$4016` 位 0 的上升沿一位一位移出 3 个字节的数据包，读出的位取反（协议见 02 第 6.4 节 `mouse-yuxing` 一行）；选项 `port`（1 是 `$4016`（默认）、2 是 `$4017`）；没有寄存器与状态 |
| `printer-status-line` | `ports` | 把主机并口上打印机的一根状态线接到输入口的一位，插在手柄插座上（用户选了打印机时占用）；选项 `port`（1 是 `$4016`（默认）、2 是 `$4017`）、`bit`（0 到 7，默认 0）、`signal`（`busyN` 默认、`ack`、`paperOut`、`select`、`error`）、`invert`（布尔，取反后接线）；线为高时该位读 1；没有寄存器与状态 |
| `printer-parallel` | `bus` | 主机并口的寄存器入口，没有选项；写寄存器 `data`（数据线）、`strobeN`、`selectN`、`lineFeedN`、`reset`（取写入值的位 0 作为那根线的电平），读寄存器 `status`（位 0 `busyN`、位 1 `ack`、位 2 `paperOut`、位 3 `select`、位 4 `error`）；状态 `busyN`、`ack`、`paperOut`、`select`、`error`（引脚电平，0 或 1） |
| `speech-lpc` | `bus` | 语音芯片，选项 `variant`：`subor`、`bbg`、`yuxing`（默认）、`bung`、`lingtong`（码流分记录，记录头以 `$FC` 结尾，TMS5220 式合成，8 kHz），声音混进机器的声音；读寄存器 `status`（芯片状态）、`ready`（位 6 为 1 表示还能收数据），写寄存器 `data`（一个码流字节）、`nibble`（半个字节，低半在先）、`pe`（`$5x` 送一个半字节，凑满两个成一个字节送入，其他值复位芯片）、`scrambled`（裕兴式：`$00` 复位并停止接收、`$FF` 开始接收，之后 `$Cx` 两个一组先低后高拼成字节、异或 `$41` 后送入）、`reset`；状态 `ended`、`pending`、`playing` |
| `fdc-upd765` | `bus` | 软驱控制器，接软驱 A（盘片经界面或调试服务随时插拔，设备创建时接入、销毁时解除）；寄存器 `r0` 到 `r7` 读写（控制器的寄存器号：0 状态 A、2 数字输出、3 磁带驱动、4 主状态、5 数据、7 数据率与盘片更换）；状态 `irq`、`dmaRequest`、`motor`、`inserted`、`cylinder`；事件 `irq`（控制器请求中断，不直接接 CPU，需要中断的卡带由 `onDevice` 经 `ctx.irq` 自己拉低） |
| `disk2` | `bus` | 5.25 英寸软驱控制器（苹果 Disk II 式的 16 个软开关），接软驱 A（与 `fdc-upd765` 共用同一个驱动器，盘片在设备面板里插拔）；选项 `format`：`apple`（默认，认 `.dsk`、`.do`、`.po`、`.2mg`、`.2img`、`.nib`、`.woz`）或 `pyramid`；寄存器 `r0` 到 `r15` 读写都有副作用（奇数号读出 0，`peek` 读出 0）；状态 `motor`、`track`、`inserted`、`writeMode`；没有事件 |
| `keyboard-bung` | `bus` | 邦谷的 AT 键盘接口（半周期 64 个 CPU 周期，每帧检测一次按键，按住的键重复），没有选项，不收 `keymap`；写寄存器 `control`（两根线与软件标志），读寄存器 `status`（读出时清中断请求）、`clear`（读出 0，清中断请求）；状态 `requesting`、`queued`；事件 `irq`（键盘请求中断）、`irqRelease`（请求清除），中断由 `onDevice` 经 `ctx.irq` 接到 CPU |
| `mouse-bung` | `bus` | 邦谷的鼠标：累积位移，由脚本取走编好的 3 字节报告，没有选项；写寄存器 `take`（取走累积的位移与现在的按键），读寄存器 `report0`、`report1`、`report2`（最近一次取走的报告，格式与邦谷整机放在 `$FFAB-$FFAD` 的相同）；没有状态与事件 |

`profiles` 让同一块板子上硬件不同的多张卡（键盘类型、制式、有没有语音芯片）共用一个插件：它是对象，键是配置名（小写字母、数字与 `-`，最多 32 项），值的写法同 `hardware`；`match` 的每一项可以写 `profile` 选用其中一份，没写的项用顶层的 `hardware`。学习卡文件头里的 mapper 号不可靠，所以匹配用 `mapper` 加 `crc32Prg`，条件数比只按 mapper 号匹配的通用条目多，按第 4.2 节优先；没有收录的卡退回通用条目，只有换页，没有外设。

示意（一个学习卡插件清单的顶层 `hardware`：写 `$4200`、`$4201`、`$4205` 分别到软驱控制器的寄存器 7、2、5，读 `$4300` 起的 8 个地址得到寄存器 0 到 7；语音芯片与打印机不占地址，由脚本经 `ctx.device` 访问）：

```json
"hardware": {
  "timing": { "region": "dendy" },
  "ports": [
    { "id": "keyboard", "device": "keyboard-matrix", "options": { "layout": "bt686" } },
    { "id": "printer-ready", "device": "printer-status-line", "options": { "port": 2, "bit": 0, "signal": "busyN" } }
  ],
  "bus": [
    {
      "id": "fdc", "device": "fdc-upd765", "range": "$4200-$43FF",
      "map": [
        { "address": "$4200", "write": "r7" }, { "address": "$4201", "write": "r2" }, { "address": "$4205", "write": "r5" },
        { "address": "$4300", "read": "r0" }, { "address": "$4301", "read": "r1" }, { "address": "$4302", "read": "r2" },
        { "address": "$4303", "read": "r3" }, { "address": "$4304", "read": "r4" }, { "address": "$4305", "read": "r5" },
        { "address": "$4306", "read": "r6" }, { "address": "$4307", "read": "r7" }
      ]
    },
    { "id": "speech", "device": "speech-lpc", "options": { "variant": "yuxing" } },
    { "id": "printer", "device": "printer-parallel" }
  ]
}
```

### 4.12 显存地址观察

`videoWatch`（可选，最多 2 项）声明由宿主逐次判断的显存地址条件：宿主看每一次显存访问的地址，条件成立时才回调脚本的 `onVideo(ctx, id, address)`（不逐次回调）。每项：

| 字段 | 说明 |
| --- | --- |
| `id` | 观察标识，同一插件内不重复，回调时原样带回 |
| `on` | 条件：`nametableEntry`（地址从非名称表区——按 $3000 屏蔽——进入名称表区，且地址位 8-9 与上一次进入时不同）、`nametableA11`（名称表地址的位 11 与上一次不同）、`chrLatch`（取指地址按 $2FF8 屏蔽后为 $0FD8 或 $0FE8，MMC2 式锁存地址，含两个半区） |
| `state` | 可选，门控状态名：只在 `(状态 & mask) != 0` 时观察；不成立时复位跟踪器（回到初始值），不回调 |
| `mask` | 可选，门控掩码，默认全部位；只能和 `state` 一起写 |

- 声明了 `videoWatch` 就必须导出 `onVideo`（安装与创建卡带时检查）；上电复位时跟踪器回到初始值，跟踪器随存档保存。
- 官方的 `oeka-kids`（`nametableEntry`）、`dance2000`（`nametableA11`，门控于模式位 1）、`jy-company`（`chrLatch`，209 号的图案锁存）用它。需要逐次计数而不是回调的（如 IRQ 计数源）做成电路（第 4.10 节的 `jy-irq`）。

## 5. 加载流程

```mermaid
sequenceDiagram
  participant UI as 界面或调试客户端
  participant CART as cartridges
  participant MAPS as mappers
  participant RT as runtime
  UI->>CART: 打开 NES 文件
  CART->>CART: 解析文件头，得到规范化的卡带描述
  CART->>MAPS: 按描述匹配插件
  alt 没有匹配
    MAPS-->>UI: mappers.noMatch（mapper 号与变体）
  else 匹配冲突
    MAPS-->>UI: mappers.conflict（候选列表）
  else 匹配成功
    MAPS->>RT: 插件与清单
    RT->>RT: 按 host 装配主机，含主机上的全部功能模块
    RT->>RT: 创建存储区，从文件载入
    RT->>RT: 创建 mapper 芯片，加载脚本，建立窗口和译码表
    RT->>RT: 卡带插入卡槽
    RT-->>UI: 就绪，等待上电
  end
```

- 经典 FC 的游戏同样要有匹配的插件，所以必须预装 NROM 等常用插件。
- 学习机整机不走本流程：它的 ROM 由主机型号读入，经“机型与 ROM”开机（见 02、04 第 4.7 节），不匹配插件。学习卡的 NES 文件是学习机的 ROM 内容，按机型做成内置的整机机型（金字塔已做，见 02 第 6.11 节），也不走本流程。
- 插件的 `host` 决定装配哪个主机型号，没有第二条路径。
- 实现：解析与匹配合为 `CartridgeLoader::plan`（得到卡带映像、匹配到的插件与要装配的主机型号 `host`：插件 `host` 里第一个程序里已有的型号）；调用方据 `host` 装配主机，再用 `assemble` 把主机卡槽上的 IRQ 引脚（`Machine::cartridgeIrq`）与主机给卡带用的接口（`Machine` 本身，`CartridgeHost`）交给插件创建卡带。创建时按清单建存储区、窗口与译码表并加载脚本；阶段 2b-2 起由运行模块（`runtime`）把这几步串起来：`cartridges.load` 读文件、`plan`、再把映像与匹配结果交给运行服务，运行服务在模拟线程里创建主机（按 `host`）、经 `MapperFactory::create` 创建卡带并插入卡槽，三步里任何一步失败都不改动正在运行的主机。

### 5.1 游戏包（.enes）

游戏包把 NES 游戏和它的 mapper 插件打成一个文件分享：自制游戏、汉化版或自设计的 mapper 电路不用对方先安装插件就能直接运行。

- 格式：扩展名 `.enes` 的 zip，根目录平铺恰好两个文件：一个 `.nes` 与一个 `.emap`（标准插件包，第 3 节），扩展名不分大小写，文件名任意。检查与插件包同样严格：拒绝目录、符号链接、加密与不支持的压缩方式、重复条目、其他文件与路径穿越的名字，按中央目录声明的解压后大小限制（NES 不超过 64 MB，插件包不超过 2 MB，整个包文件也不超过 64 MB）；不合格报 `cartridges.invalidPackage`。实现在 `infra/cartridges/enes-package`（契约 `contracts/cartridges/cartridge-package.hpp`）。
- 加载：`cartridges.load` 按路径扩展名认出 `.enes`，解出两个文件后走同样的解析与装配流程，只是匹配改用 `MapperFactory::matchPackage`：包内插件先经与安装相同的完整检查（含脚本试创建），再只用它自己的匹配规则对照 NES 文件头；不匹配报 `mappers.noMatch`（说明指出是游戏包里的插件），不回退到已安装的插件，也不看启停状态。已知整机 BIOS 的 NES 同样拒绝当卡带载入（`cartridges.machineRom`）。
- 临时生效：匹配结果（`MapperMatch`）内嵌插件内容（`package` 字段），`MapperFactory::create` 见到它就直接用包内插件创建卡带，不查插件登记；包内插件不进 `mappers.list`，不落盘安装。换制式等重新装配也沿用同一份包内插件；取出卡带或打开别的文件后不再生效。
- 导出：文件菜单的“导出游戏包”经 `cartridges.exportPackage` 把当前卡带与它开机用的插件写成 `.enes`：NES 是加载时的原文件字节，插件是开机插件的包（`MapperService::exportPackage`：预装与用户安装的读 `.emap` 文件，开发目录里的用 `writeEmapPackage` 现打包）；从 `.enes` 加载的卡带导出包内原样的两个文件（加载时记在卡带服务里）。文件名：普通加载用原 NES 文件名与 `<插件标识>.emap`，游戏包加载用包内原来的名字。

## 6. 脚本接口

### 6.1 导出

```ts
import { definePlugin } from '@rujianjs/ember-mapper-sdk';

export default definePlugin({
  reset(ctx, kind) { /* kind 为 'power' 或 'soft'：初始化状态与窗口 */ },
  read(ctx, bus, addr) { /* 返回 0-255；返回 undefined 表示不驱动总线 */ },
  write(ctx, bus, addr, value) { /* 处理寄存器写入 */ },
  onTimer(ctx, name) { /* ctx.timer.after 登记的定时事件到期 */ },
  onCircuit(ctx, id) { /* 声明式寄存器把写入交给电路之后：按电路的新状态重算窗口 */ },
  onDevice(ctx, id, event) { /* 清单声明的设备发生了事件：id 是设备标识，event 是设备类型规定的事件名 */ },
  onA12(ctx) { /* PPU 地址线 A12 出现一次上升沿 */ },
  onVideo(ctx, id, address) { /* 清单 videoWatch 声明的显存地址条件成立 */ },
  onKey(ctx, event) { /* 键盘：event.code、event.down */ },
  onMouse(ctx, event) { /* 鼠标：event.kind、x、y、dx、dy、buttons、wheel */ },
  onTapeEdge(ctx, level, samples) { /* 磁带数据线翻转：level 为 0 或 1，samples 是距上一次翻转的采样数（96 kHz） */ },
  tables: { 表标识(ctx, ...各来源的值) { /* 查表的一个表项：纯函数，返回整数，见第 4.8 节 */ } },
});
```

- 每个导出都可选；寄存器声明为 `true`（回调脚本）的读或写，就必须实现对应的 `read`、`write`；声明了查表，就必须在 `tables` 上实现对应表标识的函数（安装与创建卡带时检查，缺少报 `mappers.invalidPackage`）；寄存器与磁带都写成声明、也不处理输入的 mapper 不需要脚本。
- **本阶段没有 SDK**：脚本直接 `export default { reset, read, write }`，不写 `import`（沙箱里没有模块加载器，`import` 会报 `mappers.invalidPackage`）；上面示意代码里的 `definePlugin` 只是给类型检查用的恒等函数，等 SDK 做好后再用。`onTimer(ctx, name)` 在 `ctx.timer.after(name, 周期)` 的周期数过后调用；`onA12(ctx)` 在 A12 先连续低过 4 次显存访问、下一次变高时调用一次（滤掉取图块时的短暂低电平），脚本导出了它卡带才会收到显存地址。
- `reset` 的 `kind` 是 `'power'` 或 `'soft'`；上电复位时宿主先把窗口回到 `initial`、状态清零、名称表回到初始连法、释放 IRQ，再调用脚本的 `reset`；软复位只调用 `reset`（寄存器与窗口的状态按真机保持或清除，由脚本自己决定）。
- 函数是同步的，宿主在模拟线程中直接调用；没有 Promise、没有定时器。
- 返回值与参数由宿主校验：读返回值必须是 0 到 255 的整数（驱动全部 8 位）、`{ value, mask }`（只驱动 mask 里的位，其余位读总线上最近的值，即开放总线）或 `undefined`（不驱动），窗口与状态的写入必须合法，否则按插件错误处理。
- `onDevice(ctx, id, event)` 在清单声明的设备发生事件时调用（目前是软驱控制器请求中断时的 `irq`，见第 4.11 节）；脚本只在事件发生时被调用，回调里可以经 `ctx.irq` 拉低卡带的 IRQ，也可以读写设备；卡带销毁后设备不会回调它。

### 6.2 宿主对象 `ctx`

| 成员 | 说明 |
| --- | --- |
| `ctx.header` | 只读的规范化卡带描述，见第 4.2 节 |
| `ctx.window(id)` | 窗口：`setBank(n)` 切换 bank，`setOffset(bytes)` 按字节偏移，`unmap()` 取消映射（读按开放总线），`bankCount`（只读）当前绑定的存储区里有几个窗口大小的 bank（至少 1，用来写“倒数第 n 个 bank”），`select(存储区标识, bank)` 切到清单里该窗口列出的另一个存储区并选 bank（`bank` 默认 0，不在列表里抛 `RangeError`），`setAccess('r' 或 'rw')` 写保护或允许写入（上电复位回到清单的 `access`） |
| `ctx.busConflict.set(enabled)` | 设置寄存器写入是否发生总线冲突，见第 4.1 节的 `busConflict` |
| `ctx.peek(address)` | 按卡带自己的 CPU 侧窗口读一个字节，不经过寄存器（读寄存器的脚本用它读到寄存器下面的 ROM 或 RAM），没有副作用；窗口没有映射或不驱动数据线时返回 `undefined`；地址不在 0 到 65535 之间抛 `RangeError` |
| `ctx.workRam.read(address)` | 读主机工作 RAM（CPU 侧的内部 RAM）的一个字节，读的是现在的内容，不触发总线副作用；`fc` 是 2K 内部 RAM 及其镜像（$0000-$1FFF）；地址不属于工作 RAM 或主机没有这样的 RAM 时返回 `undefined`；地址不在 0 到 65535 之间抛 `RangeError` |
| `ctx.nametable.set(mode)` | 设置名称表连法：`horizontal`、`vertical`、`single0`、`single1`、`four` |
| `ctx.nametable.map(slot, source, bank)` | 清单的 `nametable` 是 `custom` 时，给 4 个 1K 名称表槽（`slot` 为 0 到 3）指定来源，见第 4.4 节 |
| `ctx.irq` | 卡带的 IRQ 引脚：`assert()` 拉低，`release()` 释放 |
| `ctx.device(name)` | 主机上的功能模块：`'tape'` 是磁带机（见第 6.6 节）：`level()`、`setComparator(low, high, invert)`；其他名字是清单 `hardware` 声明的设备标识（第 4.11 节），设备对象有 `read(register)`（和程序读一样带副作用）、`peek(register)`（无副作用）、`write(register, value)`（`value` 为 0 到 255）、`get(name)`（只读状态）、`reset()`（软复位）；寄存器、状态与事件的名字由设备类型规定；名字或参数不合格、主机没有磁带机时抛出 `RangeError`，按插件错误处理 |
| `ctx.storage(id)` | 存储区：`size`、`read(offset)`、`write(offset, value)`（ROM 拒绝写）、`flashCommand(offset, value)`（闪存的一次命令写入，offset 是芯片内偏移；不是闪存或偏移为负报错，超出容量的偏移由芯片忽略数据写入） |
| `ctx.cycle()` | 自上电起的 CPU 周期数（整数），用来忘略连续写入、算计数器的当前值；主机没有调度器时抛 `RangeError` |
| `ctx.timer` | `after(name, cpuCycles)` 登记事件（同名的计时还在等待时先取消，周期数为 1 到 2 的 40 次方），到期时调用 `onTimer(ctx, name)`；`atVideo(name, scanline, dot)` 在下一次渲染到指定扫描线的指定点时调用 `onTimer`（恰好在这个点时算下一帧；主机没有可定时的 PPU 时抛 `RangeError`；奇数帧跳点不计，误差至多 1 点）；`cancel(name)` 取消；`after` 的时间单位是 CPU 周期，由宿主调度器预测到期时刻，不逐周期运行脚本；复位取消全部计时；同时最多 32 个不同的名字 |
| `ctx.ppu` | 只读的 `scanline`、`dot`：画面现在的位置（按主时钟推算，不推进 PPU、无副作用）；主机没有可查的 PPU 时抛 `RangeError` |
| `ctx.circuit(id)` | 清单 `circuits` 里的电路（第 4.10 节）：`write(addr, value)` 把一次写入交给电路（不自动按 `wire` 设置窗口），`get(name)` 读电路的内部状态，`bank('program' 或 'character', addr)` 读电路给出的页号 |
| `ctx.state` | 已声明状态的读写，如 `ctx.state.prgBank = 5` |
| `ctx.settings.get(key)` | 读取设置项（目前只有清单的默认值，见第 4.7 节） |
| `ctx.random(max)` | 返回 0 到 `max - 1` 的整数（`max` 为 1 到 2147483648）；序列由卡带固定的种子决定，每次上电复位后从头开始，所以同样的操作得到同样的结果；`max` 不合法抛 `RangeError` |
| `ctx.log.warn(message)` | 写入运行消息日志，一条最长 2000 字节 |
| `ctx.keys` | `isDown(code)`：这个物理键（`KeyboardEvent.code`）现在是否按着，用来写组合键；见第 6.5 节 |
| `ctx.pad(port)` | 手柄口 `port`（经典 FC 为 0 与 1）：`set(button, down)` 按下或松开一个键，`button` 是 `a`、`b`、`select`、`start`、`up`、`down`、`left`、`right`；`release()` 松开这个口的全部按键；见第 6.5 节 |

- 脚本不能访问文件、网络、进程、系统时间和 `Math.random`；需要随机数时用 `ctx.random`。
- **实现范围**：已实现 `ctx.header`、`ctx.window`、`ctx.busConflict`、`ctx.peek`、`ctx.workRam`、`ctx.nametable`（`set`、`map`）、`ctx.irq`（`assert`、`release`）、`ctx.storage`、`ctx.state`、`ctx.random`、`ctx.log.warn`、`ctx.keys`、`ctx.pad`、`ctx.device`（磁带机与清单声明的设备）、`ctx.cycle`、`ctx.timer`、`ctx.circuit`、`ctx.settings`（只有默认值）。脚本能访问的主机功能模块是磁带机与清单 `hardware` 声明的设备，卡带与主机之间另有卡槽引脚。
- 沙箱里只加载确定性的内置对象：没有 `Date`、`console`、`performance`、`setTimeout`、`fetch`、`process`、`require` 与 quickjs-libc，`Math.random` 被删除，访问它们报 `ReferenceError` 或 `TypeError`（即 `mappers.scriptError`）。`Promise` 仅作为语言内置保留，宿主不执行异步任务，顶层 `await` 报 `mappers.invalidPackage`。
- `ctx` 与其中的窗口、存储区对象都是冻结的，`ctx.state` 不能增加属性；参数不合法（bank 为负、不是整数、标识不存在、存储区偏移越界、写入值不在 0 到 255、名称表连法不认识）抛出 `RangeError` 或 `TypeError`，按插件错误处理。`ctx.log.warn` 只接受字符串，超过 2000 字节在 UTF-8 字符边界截断，卡带保留最近 200 条（`MapperCartridge::scriptLog`，运行消息日志模块做好后经它写入）。
- 宿主对象是脚本与硬件之间的全部接口，所以插件的行为是确定的，同样的输入得到同样的结果，方便测试与调试。

### 6.3 执行限制

| 项 | 限制 |
| --- | --- |
| 运行时内存 | 32 MB |
| 栈 | 256 KB |
| 一次回调的时长 | 超过 50 毫秒即终止，插件报错，模拟器暂停 |
| 定时事件 | 同时最多 32 个不同的名字 |

- 超出限制或脚本抛出异常时，模拟器暂停并报告：超时、内存或栈超限为 `mappers.limitExceeded`，其他异常与不合法的返回值为 `mappers.scriptError`，说明里带插件标识与脚本位置；写入运行消息日志，调试服务推送 `runtime.error` 事件。
- 实现：卡带在总线访问里不抛异常（异常会穿过 CPU 的指令执行），而是记下错误并停止调用脚本，之后对寄存器的读按开放总线、写被丢弃；`MapperCartridge::failure()` 返回这个错误，运行模块在每一帧与每条命令执行之后检查它，发现错误就暂停模拟器、写入系统错误日志并发事件 `runtime.error`（模块为 `mappers`）与 `runtime.stateChanged`（原因 `error`），同一个错误只报告一次；复位后清除错误。
- 时长限制按真实时间判断（中断处理函数每执行一批字节码检查一次），超时的中止脚本捕获不了；脚本的加载（顶层代码）同样受时长与内存限制。
- 回调只发生在回调脚本的寄存器访问、查表表项的首次计算、复位、定时事件、设备事件、用户输入和磁带数据线翻转（第 6.6 节）上，所以脚本不会拖慢普通的程序执行；寄存器访问特别频繁的 mapper 要写成声明（第 4.5、4.8 节），每个周期都要观察总线的电路见第 6.4 节。

### 6.4 宿主电路构件

由宿主原生执行、不进脚本的构件，在清单里声明，脚本只在需要的地方补充。已有的是声明式寄存器（第 4.5 节）、查表（第 4.8 节）、磁带的比较器和边沿计时（第 4.9 节）与 mapper 电路（第 4.10 节：`mmc3`、`mmc2`、`mmc4`，实现契约 `MapperCircuit`，见 02 第 3.4 节）。需要逐周期或监视 PPU 地址线的逻辑不让脚本逐周期回调：CPU 周期的计数器用 `ctx.timer`（宿主调度器预测到期时刻，脚本只在到点时被调用一次，见第 6.2 节），按 A12 上升沿计数的小计数器用 `onA12`（宿主做低电平滤波，一次上升沿一次回调），需要观察每一次显存地址、或要读取 PPU 扫描线的逻辑做成电路。加入新构件只添加清单字段，不改变已有字段的含义。

- 电路目录（`CircuitCatalog`，契约在 `contracts/hardware/mapper-circuit-catalog.hpp`）只在组装根（`bootstrap/hardware/mapper-circuit-catalog.*`）登记类型；插件只能按类型名选择电路。
- 清单不提供“声明式计数器”（`counters`）：CPU 周期计数器由脚本在写寄存器时算出到期周期、登记 `ctx.timer`，到点回调 `onTimer`，效果相同（宿主不逐周期运行脚本），清单不用再描述计数器的位宽、方向与溢出动作。

### 6.5 输入回调（键盘、鼠标）

手柄的按键不由脚本产生：游戏手柄的事件与（主机的键盘不用作机器输入时的）键盘按键，由 `input` 模块的手柄绑定统一换算成手柄口的按键（见 04 第 4.4 节），所以没有 `onGamepad`，卡带脚本也不需要写通用的键位。界面只上报原始事件，核心先交给手柄绑定，没有被截下的键盘事件（没有绑定的键，或键盘属于机器时）与鼠标事件再交给当前卡带的脚本；脚本用这两个回调实现这张卡带自己的键盘、鼠标功能（如外设、热键）。没有导出对应回调的卡带忽略这类事件。

| 回调 | 事件 | 说明 |
| --- | --- | --- |
| `onKey(ctx, event)` | `{ code, down }` | 键盘：`code` 是物理键位（`KeyboardEvent.code`，如 `KeyW`、`Space`、`Numpad1`），`down` 为按下或松开；按住不放的重复按下不上报；已被手柄绑定截下的按下事件不会到这里，松开事件总是同时交给脚本 |
| `onMouse(ctx, event)` | `{ kind, x, y, dx, dy, buttons, wheel }` | 鼠标：`kind` 是 `move`、`down`、`up`、`wheel`、`leave`；`x`、`y` 是指针在标准帧（256x240）上的坐标，指针在画面之外时可以超出范围；`dx`、`dy` 是相对上一次事件的位移；`buttons` 是事件之后按住的按键位（1 左键、2 右键、4 中键）；`wheel` 向下为正，约一格为 1，只有 `wheel` 事件不为 0 |

- `ctx.keys.isDown(code)` 读到的是这次事件之后的状态，所以组合键这样写：`if (event.code === 'KeyZ' && ctx.keys.isDown('ShiftLeft')) { ... }`。
- `ctx.pad(port).set(button, down)` 由卡带记着每个口当前按下的键，宿主把整个口的按键交给主机的手柄口；`button` 不认识、`port` 不存在、`down` 不是布尔值，都按脚本错误处理（`RangeError`）。
- 事件按到达的顺序在模拟线程里执行，最迟在下一帧开始之前生效；脚本出错的处理同第 6.3 节。
- Windows 上画面区获得焦点期间，学习机、带键盘的学习卡（卡带声明了键盘设备）与接入 Family BASIC 键盘时界面独占键盘，除已登记为外壳快捷键的按键（优先级最高，留给外壳，含用户自设的单键）外的所有物理按键（包括 Esc、Tab、直接按的 F1 到 F12 与其他没登记的 Ctrl、Alt 组合）都上报，见 05 第 7 节；没有键盘独占时（经典 FC 的普通游戏，以及其他平台）界面不上报 F1 到 F24、Tab、Escape、带 Ctrl、Alt、Meta 的组合键与已登记的快捷键（留给应用的快捷键与焦点移动），Ctrl、Alt、Meta、Shift 这些修饰键本身照常上报。
- 示意（只针对这张卡带的热键：按住右 Shift 时 F 键当手柄 2 的开始键）：

```js
export default {
  onKey(ctx, event) {
    if (event.code === 'KeyF' && ctx.keys.isDown('ShiftRight')) ctx.pad(1).set('start', event.down);
  }
};
```

### 6.6 磁带机

声像磁带的卡带把磁带机的数据线接在卡上，脚本经 `ctx.device('tape')` 读数据线，并用 `onTapeEdge` 在数据线翻转的时刻得到通知。磁带机是独立于主机的设备（插件只在 `fc` 上运行，它有磁带接口，见 02 第 6.4 节），主机通电时才能播放，播放时按模拟时间推进，与真实时间无关。

| 接口 | 说明 |
| --- | --- |
| `ctx.device('tape').level()` | 数据线现在的电平，0 或 1；没有播放时是“静音”对应的电平（取反的比较器静音时为 0） |
| `ctx.device('tape').setComparator(low, high, invert)` | 设置比较器：数据线取磁带右声道（单声道磁带的唯一声道，先滤掉直流偏置），采样不低于 `high` 为 1、不高于 `low` 为 0，之间保持原值；`invert` 为 `true` 时输出取反；`low`、`high` 是 -32768 到 32767 的整数且 `low` 小于 `high`，`invert` 必须是布尔值，否则抛出 `RangeError`；默认是 -3072、3072、不取反；通常在 `reset` 里设置 |
| `onTapeEdge(ctx, level, samples)` | 数据线翻转时在翻转的时刻调用：`level` 是翻转后的电平（0 或 1），`samples` 是距上一次翻转的采样数（96 kHz；播放刚开始时是距开始播放的采样数）；只在播放时发生，脚本没有导出它时宿主不登记通知；脚本出错的处理同第 6.3 节 |

- 数据线的比较器是整个磁带机共用的一份：卡带创建时磁带机保持默认，清单的 `tape.comparator`（第 4.9 节）或脚本在 `reset` 里设置；卡带被换掉时磁带机与磁带都保留。脚本的 `setComparator` 只有门限与取反，调用后清单声明的 `adaptive` 也随之取消。
- 磁带的接线用清单的 `tape` 就能写出来（比较器、边沿计时与 IRQ，由宿主原生执行）；`ctx.device('tape')` 与 `onTapeEdge` 用于清单写不出的磁带逻辑。
- 比较器与采样的约定：磁带送来的是 96 kHz、16 位、左右交错的采样（见 02 第 6.4 节），所以 `samples` 的单位是 1/96000 秒；需要换成别的时间单位时由脚本自己算（内置机型奇老师把它按 1764/960 折成计时，见 02 第 6.22 节）。
- 数据线读不到“某一时刻之前的电平”：`level()` 只给当前值；需要精确的边沿时刻用 `onTapeEdge`。

## 7. 安装与管理

- 预装的官方插件内置在程序里（打进资源包嵌在可执行文件中，见 01 第 9 节），首次启动或程序版本变化时由外壳解压到 `<用户数据目录>/bundled-plugins/`，只读；用户安装的插件放在用户数据目录的插件文件夹。实现：预装目录由启动核心时的可选参数 `bundledPluginsPath` 给出（外壳传入解压出来的 `bundled-plugins/`，核心启动即自动加载其中的 `nrom` 等预装插件；插件包由 `npm run plugins:pack` 从 `plugins/` 打成 `build/ember/plugins/<id>.emap`），用户插件目录是 `<用户数据目录>/plugins/`，安装后的文件名是 `<id>.emap`（id 只含小写字母、数字与 `-`，不会写到目录之外）。
- 同一个 `id` 同时存在时，开发目录里的优先（不比版本），其余版本高的生效（按三段数字比较，`10.0.0` 高于 `9.0.0`）；版本相同时用户安装的优先。`mappers.list` 只列生效的那一个。安装的插件与用户目录里已有的同标识插件直接替换，不比较版本。
- 用户可以停用任何插件，卸载自己安装的插件；预装的插件只能停用，不能删除（`mappers.bundledReadonly`）。停用状态保存在用户插件目录的 `state.json`，重启后保持；插件被完全卸载后对应的停用记录一并清除。
- 安装时检查：包结构与大小、清单符合规范、`apiVersion` 受支持、`host` 中至少有一个存在的主机型号（`mappers.hostUnknown`）、`main.js` 能加载并导出声明的函数（有 `main.js` 时用空卡带试创建一次，脚本的顶层代码会真的执行，受第 6.3 节的限制）；不通过则拒绝并说明原因。用户目录与预装目录里不合格的包在重新读取时被跳过，写入系统错误日志。启动与重新读取扫描时用校验缓存（用户数据目录 `config/mapper-validation.json`，记下已通过完整检查的包指纹）：没变过的包只解析清单，不再逐个创建脚本探针；内容变了、新安装的包与开发目录里的插件仍每次完整检查。
- 开发目录：首选项 `mappers.developmentDirectory`（“mapper 插件”分组里的“开发中的插件目录”，默认空，空表示不用）指定一个目录，目录下每个子目录是一个未打包的插件，根下的 `manifest.json`、`main.js`、`icon.png` 三个文件按插件包的大小与图标规则检查（必须是普通文件，不允许符号链接，其他文件不读），其余的检查与安装时相同；不合格的子目录被跳过并写入系统错误日志。这些插件优先于同 `id` 的其他来源，列表里的来源是 `development`（界面显示“开发目录”），只能停用，不能卸载（`mappers.developmentReadonly`，从开发目录里删掉它的目录）。改了插件后用 `mappers.reload` 重新加载（调试服务也有同名请求），改了开发目录这一首选项时核心自动重新读取；重新加载后下次装配或硬复位生效。
- `mappers` 模块的请求：`list`、`info`、`install`、`uninstall`、`setEnabled`、`reload` 已实现（字段见 `schema/mappers.schema.json`，`install` 只能由外壳或调试服务发起；界面经外壳自己处理的 `mappers.openPackage` 安装），插件变化时发事件 `mappers.changed`；按文件头预览匹配结果由 `cartridges.parseHeader` 提供（已实现，没有单独的 `mappers.match`；`.enes` 游戏包只用包内插件预览）。
- 导出游戏包用的 `MapperService::exportPackage(id)` 取一个生效插件的 `.emap` 包字节：用户安装的读安装文件，预装的读预装目录里的 `<id>.emap`，开发目录里的把目录内容现打成包（含图标）；没有这个插件报 `mappers.notFound`。它不是调试请求，只由 `cartridges.exportPackage` 内部使用（见第 5.1 节）。

错误码：`mappers.noMatch`、`mappers.conflict`、`mappers.invalidPackage`、`mappers.hostUnknown`、`mappers.scriptError`、`mappers.limitExceeded`，以及插件管理增加的 `mappers.notFound`（没有这个标识的插件）、`mappers.bundledReadonly`（预装插件不能卸载）。

## 8. SDK 与测试

- **后续阶段**：本节的 SDK、假宿主与命令行工具目前都没有做。现在的插件脚本是自包含的单文件（沙箱里没有 `import`），官方插件的源码在 `plugins/<插件>/`，用 `npm run plugins:pack` 打包（见 06 第 7 节）；自动测试目前直接在核心的 C++ 测试里用真实的脚本运行时跑（沙箱限制、ctx、卡带的窗口与寄存器、插件登记）。
- SDK 放在 `sdk/`，发布为 npm 包（包名 `@rujianjs/ember-mapper-sdk`，作用域沿用 `@rujianjs`），内容：声明文件（`definePlugin`、`ctx` 与清单的类型，每个类型与字段有中文文档注释）、清单检查、假宿主、命令行工具（`build`、`pack`）。
- 假宿主可以不启动模拟器就测试插件：预设卡带文件头和存储区，模拟寄存器读写，检查窗口、名称表、中断与状态；规则与核心一致，修改任一侧时同步另一侧。
- 官方插件在 `plugins/<插件>/`，只经 SDK 的入口引用 SDK，插件之间不互相引用。
- 自动测试只用假宿主，不访问真实设备；整机行为用 `machines/` 的实测程序在核心里验证。

## 9. 官方插件

官方插件放在 `plugins/<id>/`（只含 `manifest.json`、`main.js`（没有脚本逻辑时可以没有）、`icon.png`），预装，覆盖 FC 卡带的 mapper：一块硬件一个插件，同一块硬件用在多个 mapper 号上时用多项 `match`（脚本按 `ctx.header.mapper` 分支）；不含 99（街机 VS 系统）、UNIF 板名的 mapper、FDS、NSF、StudyBox、FNS，也不含各种外设（Datach 条码读取器、麦克风、手写板、自行车等）。每个插件在 `core/test/data/mapper-vectors/<id>.json` 有测试向量，由 `core/test/mappers/mapper-vectors-test.cpp` 用真实打好的包逐步验证；没有商业游戏 ROM 可用，所以这些插件**只有向量验证**，没有用真实游戏验证过。

做法：寄存器写入每帧才几次的用回调脚本；每帧要观察很多次的（MMC3 家族的 A12 计数、MMC2/MMC4 的图案页锁存）经 `circuits` 引用宿主里的电路（第 4.10 节）；CPU 周期计数器用 `ctx.timer` 由调度器预测溢出时刻（第 6.2 节）；需要观察 A12 上升沿的小计数器用 `onA12`。MMC3 的变体（`mmc3-*`）都是“电路加外部寄存器”的写法：脚本把写入交给电路，再按外部寄存器重新算窗口。

台账：284 个 mapper 号都已有插件；官方插件共 258 个，其中学习卡与学习机的插件见第 9.1 节（学习卡用到的 169、171、560 号不在台账的 284 个号里）。已做插件的功能缺口与要补的宿主能力详见 [待办-mapper移植.md](待办-mapper移植.md)。

| 插件 | mapper 号 | 状态与说明 |
| --- | --- | --- |
| `nrom` | 0 | 已完成 |
| `mmc1` | 1、155 | 已完成 |
| `unrom` | 2 | 已完成 |
| `cnrom` | 3 | 已完成 |
| `mmc3` | 4 | 已完成 |
| `mc-acc` | 4（NES 2.0 子编号 3） | 已完成；电路 `mmc3` 的 McAcc 计数模式，纯声明式 |
| `front-fareast` | 6、8、17 | 已完成 |
| `axrom` | 7 | 已完成 |
| `mmc2` | 9 | 已完成 |
| `mmc4` | 10 | 已完成 |
| `color-dreams` | 11、144 | 已完成 |
| `mmc3-12` | 12 | 已完成 |
| `cp-rom` | 13 | 已完成 |
| `mmc3-14` | 14 | 已完成 |
| `mapper-15` | 15 | 已完成 |
| `bandai-fcg` | 16、153、157、159 | 已完成；EEPROM 的数据在带电池的存储区里，随卡带存档文件保存；Datach 的条码读取器不做；读 EEPROM 数据位时其余位按 0 |
| `jaleco-ss88006` | 18 | 已完成 |
| `namco163` | 19、210 | 已完成；变体按 mapper 号与子编号在复位时定（19=163、210 子编号 1=175、2=340、其余=163），不做运行时自动探测；波形音源由电路 `namco163-audio` 实现；图案页号 $E0 以上用 ciram 存储区近似主板显存；IRQ 读返回装入值（不跟踪计数进度） |
| `vrc2-4` | 21、22、23、25、27、183 | 已完成 |
| `vrc6` | 24、26 | 已完成；音源由电路 `vrc6-audio`、IRQ 由 `vrc-irq` 实现；26 号地址线 A0/A1 对调 |
| `action53` | 28 | 已完成 |
| `sealie-computing` | 29 | 已完成 |
| `un-rom512` | 30 | 已完成；带电池时 $8000-$BFFF 的写入是闪存命令（SST39SF040，含厂商 ID 读），改动存成 IPS 差异文件；子 mapper 4 的 LED 寄存器不做 |
| `nsf-cart31` | 31 | 已完成 |
| `irem-g101` | 32 | 已完成 |
| `taito-tc0190` | 33 | 已完成 |
| `nina01` | 34 | 已完成 |
| `bn-rom` | 34 | 已完成 |
| `mapper-35` | 35 | 已完成 |
| `txc22000` | 36 | 已完成；读寄存器时芯片没有驱动的位按 0 |
| `mmc3-37` | 37 | 已完成 |
| `unl-pci556` | 38 | 已完成 |
| `mapper-39` | 39 | 已完成 |
| `mapper-40` | 40 | 已完成 |
| `caltron41` | 41 | 已完成 |
| `mapper-42` | 42 | 已完成 |
| `mapper-43` | 43 | 已完成 |
| `mmc3-44` | 44 | 已完成 |
| `mmc3-45` | 45 | 已完成 |
| `color-dreams46` | 46 | 已完成 |
| `mmc3-47` | 47 | 已完成 |
| `taito-tc0690` | 48 | 已完成 |
| `mmc3-49` | 49 | 已完成 |
| `mapper-50` | 50 | 已完成 |
| `bmc51` | 51 | 已完成 |
| `mmc3-52` | 52 | 已完成 |
| `supervision` | 53 | 已完成；不区分特定 ROM 的校验值（按外层寄存器选页） |
| `novel-diamond` | 54、201 | 已完成 |
| `kaiser202` | 56、142 | 已完成 |
| `mapper-57` | 57 | 已完成 |
| `mapper-58` | 58 | 已完成 |
| `unl-d1038` | 59 | 已完成 |
| `mapper-60` | 60 | 已完成 |
| `mapper-61` | 61 | 已完成 |
| `mapper-62` | 62 | 已完成 |
| `bmc63` | 63 | 已完成 |
| `rambo1` | 64 | 已完成 |
| `irem-h3001` | 65 | 已完成 |
| `gx-rom` | 66 | 已完成 |
| `sunsoft3` | 67 | 已完成 |
| `sunsoft4` | 68 | 已完成 |
| `sunsoft-fme7` | 69 | 已完成；5B 音源（3 方波加噪声与包络）由电路 `sunsoft-5b` 实现，噪声与包络的节拍比例按 AY 通用行为、与真机未核实；IRQ 用 ctx.timer 预测 |
| `bandai74161-7432` | 70、152 | 已完成 |
| `bf909x` | 71 | 已完成 |
| `jaleco-jf17-19` | 72、92 | 已完成 |
| `vrc3` | 73 | 已完成；8 位计数模式按真机的低 8 位溢出实现 |
| `mmc3-chr-ram` | 74、119、191、192、194、195 | 已完成 |
| `vrc1` | 75、151 | 已完成 |
| `namco108-76` | 76 | 已完成 |
| `irem-lrog017` | 77 | 已完成 |
| `jaleco-jf16` | 78 | 已完成 |
| `nina03-06` | 79、113、146 | 已完成 |
| `taito-x1005` | 80、207 | 已完成 |
| `taito-x1017` | 82、552 | 已完成 |
| `mapper-83` | 83 | 已完成；DIP 开关取清单默认值；读 $5000 时其余位按 0 |
| `jaleco-jf13` | 86 | 已完成 |
| `jaleco-jfxx` | 87、101 | 已完成 |
| `namco108-88` | 88 | 已完成 |
| `sunsoft89` | 89 | 已完成 |
| `jy-company` | 90、209、211 | 已完成；IRQ 计数器由电路 `jy-irq` 实现，209 的图案锁存由显存观察实现；特别模式寄存器保存但不影响计数（行为未确认）；名称表映射到图案 ROM 的槽写入被丢弃（真机写进主板显存），超出图案 ROM 的页号回绕（真机读 0） |
| `mapper-91` | 91 | 已完成 |
| `sunsoft93` | 93 | 已完成 |
| `un-rom-94` | 94 | 已完成 |
| `namco108-95` | 95 | 已完成 |
| `oeka-kids` | 96 | 已完成；内层图案页由显存观察（videoWatch）切换；画板输入没有做 |
| `irem-tam-s1` | 97 | 已完成 |
| `mapper-103` | 103 | 已完成 |
| `golden-five` | 104 | 已完成 |
| `mmc1-105` | 105 | 已完成；DIP 开关取清单默认值 |
| `mapper-106` | 106 | 已完成 |
| `mapper-107` | 107 | 已完成 |
| `mapper-108` | 108 | 已完成 |
| `cheapocabra` | 111 | 已完成；$8000 起的写入是闪存命令（SST39SF040，含厂商 ID 读），改动存成 IPS 差异文件；读寄存器用开放总线值更新寄存器的特性不做 |
| `mapper-112` | 112 | 已完成 |
| `mmc3-114` | 114 | 已完成 |
| `mmc3-115` | 115 | 已完成 |
| `mapper-116` | 116 | 已完成 |
| `mapper-117` | 117 | 已完成 |
| `tx-srom` | 118 | 已完成 |
| `mapper-120` | 120 | 已完成 |
| `mmc3-121` | 121 | 已完成 |
| `mmc3-123` | 123 | 已完成 |
| `lh32` | 125 | 已完成 |
| `mmc3-126` | 126 | 已完成 |
| `txc22211-a` | 132 | 已完成；读寄存器时芯片没有驱动的位按 0 |
| `sachen-133` | 133 | 已完成 |
| `mmc3-134` | 134 | 已完成 |
| `sachen-136` | 136 | 已完成；读寄存器时芯片没有驱动的位按 0 |
| `sachen8259` | 137、138、139、141 | 已完成 |
| `jaleco-jf11-14` | 140 | 已完成 |
| `sachen-143` | 143 | 已完成 |
| `sachen-145` | 145 | 已完成 |
| `sachen-147` | 147 | 已完成；读寄存器时芯片没有驱动的位按 0 |
| `sachen-148` | 148 | 已完成 |
| `sachen-149` | 149 | 已完成 |
| `sachen74-ls374-n` | 150、243 | 已完成 |
| `namco108-154` | 154 | 已完成 |
| `daou-infosys` | 156 | 已完成 |
| `rambo1-158` | 158 | 已完成 |
| `waixing162` | 162 | 已完成 |
| `nanjing` | 163 | 已完成；扫描线自动切图案页用 ctx.timer.atVideo；防拷贝读值已实现 |
| `waixing164` | 164 | 已完成 |
| `mmc3-165` | 165 | 已完成；电路 `mmc3` 的图案锁存模式，纯声明式 |
| `subor166` | 166、167 | 已完成 |
| `racermate` | 168 | 已完成 |
| `mapper-170` | 170 | 已完成 |
| `txc22211-b` | 172 | 已完成；读寄存器时芯片没有驱动的位按 0 |
| `txc22211-c` | 173 | 已完成；读寄存器时芯片没有驱动的位按 0 |
| `mapper-174` | 174 | 已完成 |
| `kaiser7022` | 175 | 已完成 |
| `henggedianzi177` | 177 | 已完成 |
| `mapper-178` | 178 | 已完成 |
| `henggedianzi179` | 179 | 已完成 |
| `un-rom-180` | 180 | 已完成 |
| `mmc3-182` | 182 | 已完成 |
| `sunsoft184` | 184 | 已完成 |
| `cnrom-protect` | 185 | 已完成 |
| `mmc3-187` | 187 | 已完成 |
| `bandai-karaoke` | 188 | 已完成 |
| `mmc3-189` | 189 | 已完成 |
| `magic-kid-goo-goo` | 190 | 已完成 |
| `ntdec-tc112` | 193 | 已完成 |
| `mmc3-196` | 196 | 已完成 |
| `mmc3-197` | 197 | 已完成 |
| `mmc3-198` | 198、4（PRG 为 640K 或 1024K 且无 CHR） | 已完成；R6/R7 写入不低于 $40 时按 $4F 掩码；$5000-$5FFF 4K 工作 RAM，$6000-$7FFF 8K RAM 随文件电池位带电池 |
| `mmc3-199` | 199 | 已完成；$5000-$5FFF 另有 4K 工作 RAM，与 $6000 的程序 RAM 各自独立；$A001 位 6 不阻止写 RAM（这块板子与标准 MMC3 相反） |
| `mapper-200` | 200 | 已完成 |
| `mapper-202` | 202 | 已完成 |
| `mapper-203` | 203 | 已完成 |
| `mapper-204` | 204 | 已完成 |
| `mmc3-205` | 205 | 已完成 |
| `namco108` | 206 | 已完成 |
| `mmc3-208` | 208 | 已完成 |
| `mapper-212` | 212 | 已完成 |
| `mapper-213` | 213 | 已完成 |
| `mapper-214` | 214 | 已完成 |
| `mmc3-215` | 215 | 已完成 |
| `mapper-216` | 216 | 已完成 |
| `mmc3-217` | 217 | 已完成 |
| `magic-floor218` | 218 | 已完成 |
| `mmc3-219` | 219 | 已完成 |
| `mapper-221` | 221 | 已完成 |
| `mapper-222` | 222 | 已完成 |
| `mmc3-224` | 224 | 已完成 |
| `mapper-225` | 225 | 已完成 |
| `mapper-226` | 226、233 | 已完成 |
| `mapper-227` | 227 | 已完成 |
| `action-enterprises` | 228 | 已完成 |
| `mapper-229` | 229 | 已完成 |
| `mapper-230` | 230 | 已完成 |
| `mapper-231` | 231 | 已完成 |
| `bf9096` | 232 | 已完成 |
| `mapper-234` | 234 | 已完成 |
| `bmc235` | 235 | 已完成 |
| `bmc70in1` | 236 | 已完成；模式 1 读 ROM 的地址低 4 位被 DIP 替换，由窗口 remap 实现；DIP 取清单默认值 |
| `mmc3-238` | 238 | 已完成 |
| `mapper-240` | 240 | 已完成 |
| `mapper-241` | 241 | 已完成 |
| `mapper-242` | 242 | 已完成 |
| `mapper-244` | 244 | 已完成 |
| `mmc3-245` | 245 | 已完成 |
| `mapper-246` | 246 | 已完成 |
| `mmc3-249` | 249 | 已完成 |
| `mmc3-250` | 250 | 已完成 |
| `waixing252` | 252 | 已完成 |
| `mapper-253` | 253 | 已完成 |
| `mmc3-254` | 254 | 已完成 |
| `bmc255` | 255 | 已完成 |
| `unl158-b` | 258 | 已完成 |
| `mmc3-bmc-f15` | 259 | 已完成 |
| `bmc-hpxx` | 260 | 已完成 |
| `bmc810544-ca1` | 261 | 已完成 |
| `mmc3-street-heroes` | 262 | 已完成 |
| `mmc3-kof97` | 263 | 已完成 |
| `yoko` | 264 | 已完成；DIP 开关取清单默认值；读 $5000-$53FF 时其余位按 0 |
| `t262` | 265 | 已完成 |
| `city-fighter` | 266 | 已完成 |
| `mmc3-coolboy` | 268 | 已完成 |
| `bmc80013-b` | 274 | 已完成 |
| `gs2004` | 283 | 已完成 |
| `unl-drip-game` | 284 | 已完成；声道、扩展属性与镜像 bank 选择由电路 `drip` 实现；IRQ 用 ctx.timer 预测 |
| `a65-as` | 285 | 已完成 |
| `bs5` | 286 | 已完成 |
| `mmc3-bmc411120-c` | 287 | 已完成 |
| `gkcx1` | 288 | 已完成 |
| `bmc60311-c` | 289 | 已完成 |
| `bmc-ntd03` | 290 | 已完成 |
| `dragon-fighter` | 292 | 已完成；读偶地址经 `ctx.workRam.read` 取主机工作 RAM 的单元 |
| `tf1201` | 298 | 已完成 |
| `bmc11160` | 299 | 已完成 |
| `bmc190in1` | 300 | 已完成 |
| `bmc8157` | 301 | 已完成 |
| `kaiser7057` | 302 | 已完成 |
| `kaiser7017` | 303 | 已完成 |
| `smb2j` | 304 | 已完成 |
| `kaiser7031` | 305 | 已完成 |
| `kaiser7016` | 306 | 已完成 |
| `kaiser7037` | 307 | 已完成 |
| `lh51` | 309 | 已完成 |
| `kaiser7013-b` | 312 | 已完成 |
| `reset-txrom` | 313 | 已完成 |
| `bmc64in1-no-repeat` | 314 | 已完成 |
| `hp898f` | 319 | 已完成 |
| `bmc830425-c4391-t` | 320 | 已完成 |
| `farid-slrom` | 323 | 已完成 |
| `farid-unrom` | 324 | 已完成 |
| `mmc3-mali-sb` | 325 | 已完成 |
| `rt01` | 328 | 已完成 |
| `edu2000` | 329 | 已完成 |
| `bmc12in1` | 331 | 已完成 |
| `super40in1-ws` | 332 | 已完成 |
| `bmc8in1` | 333 | 已完成 |
| `bmc-k3046` | 336 | 已完成 |
| `kaiser7012` | 346 | 已完成 |
| `bmc830118-c` | 348 | 已完成 |
| `bmc-g146` | 349 | 已完成 |
| `bmc-gn45` | 366 | 已完成 |
| `mapper-487` | 487 | 已完成 |
| `sachen9602` | 513 | 已完成 |
| `dance2000` | 518 | 已完成；名称表切图案页由显存观察实现，位 6 断开程序窗口用 unmap；跳舞毯输入没有做；小霸王 V13.0 的 `subor-518` 只按 168 号加 `crc32Prg` 匹配，不占 518 号 |
| `eh8813-a` | 519 | 已完成；读地址低 4 位被 DIP 替换由窗口 remap 实现；DIP 取清单默认值 |
| `dream-tech01` | 521 | 已完成 |
| `lh10` | 522 | 已完成 |
| `t230` | 529 | 已完成 |
| `ax5705` | 530 | 已完成 |
| `mmc5` | 5 | 已完成；换页/扫描线 IRQ/乘法器/扩展 RAM/填充/扩展属性/垂直分屏由电路 `mmc5` 实现，2 方波与 PCM 音源由 `mmc5-audio` 实现；PCM 的 IRQ 没有做；帧内状态的 3 周期空闲判定按 CPU 总线周期近似；图案两组切换与扫描线判定规则与真机未核实；没有数据库，NES 2.0 以外的 RAM 按单块 64K 处理 |
| `vrc7` | 85 | 已完成；6 声道 FM 音源由电路 `vrc7-audio` 实现（合成核用第三方库 emu2413），IRQ 由 `vrc-irq` 实现；静音期间输出电平冻结 |
| `fk23-c` | 176 | 已完成；变体 4 的学习卡带语音芯片（见第 9.1 节） |
| `rainbow` | 682 | 已完成；换页/扫描线与 CPU 周期 IRQ/窗口分屏/扩展属性与背景/填充/精灵扩展/OAM 更新代码/向量重定向由电路 `rainbow` 实现，2 方波加锯齿波音源由同一电路实现；PRG 与 CHR 各一块 S29 闪存，FPGA RAM 经接线的 `mapperRam` 读；Wi-Fi 只有寄存器标志，没有数据通路；音量比与真机未核实 |

- 已有的 `nrom` 与测试用的 `test-cnrom` 见下面的说明；mapper 172 由 `txc22211-b` 按 mapper 号匹配处理。
- 几个插件的 DIP 开关取清单里的默认值（设置页做好之前用户改不了，见第 4.7 节）；部分已做插件读寄存器时没有被芯片驱动的数据线位仍按 0 返回（宿主已支持 `{ value, mask }` 只驱动部分位，这些插件尚未改用，见待办-mapper移植.md 第 4.2 节）。
- 每个插件的初始值以真机上电后的常见状态为准；MMC3 的页寄存器上电为 0，不是真机上某些变体的特殊值，游戏一般会先初始化。
- 声像卡的两种（普里奇、奇老师，mapper 172）是内置整机机型，不再按卡带载入（见 02 第 6.22 节）；学习卡与学习机的插件见第 9.1 节。内置整机机型的 ROM（`.rom`，如 SB2000 的 BIOS）不是插件，见 02。

### 9.1 学习卡与学习机插件

`reference/study_roms/其他学习机/` 收录 58 个 NES 文件，步步高 928、968 学习卡在 `reference/study_roms/步步高/步步高早期/`。灵童 SMART-128B-2M 的程序区是整机 BIOS，按卡带载入会被拒绝（`cartridges.machineRom`，提示用“机型”开机）。插件卡带的相对路径、头信息、PRG 校验值与对应插件见两个目录的 `README.md`。数奇王的 5 个 mapper 178 文件是“精简主机＋18 针扩展卡”的 1MB 映像（下半 512KB 是只含卡所需引导码、机器校验字节、键鼠驱动与标签字库的精简主机，上半是未改动的卡），按各自 CRC 选 `sqw-*` 配置：简化键盘＋PS/2 鼠标，多媒体 1/2/4 卡另接 `$5800-$5FFF` 的语音芯片，多媒体 4 卡与 Windows98 练习卡用 313 行 Dendy 帧；字库已在精简主机里，不需要另外的字库 ROM，映像也不加密。这 5 个文件已开机检查通过。按卡配置外设时，用 `mapper` 加 `crc32Prg` 匹配并选用 `profiles` 里的硬件配置。

| 插件 | 内容 | 硬件配置 |
| --- | --- | --- |
| `mapper-241`、`mapper-178`、`henggedianzi177` | 小霸王与其他品牌的 241、178、177 板学习卡；在原有的换页逻辑上加按 `crc32Prg` 匹配的条目 | 都是 Dendy 制式；键盘是 `keyboard-matrix`，按卡选接线（`full`、`reduced`、`extended`，部分卡 `altAtEnd`）；带鼠标的卡加 `mouse-ps2`（部分卡 `xFirst`）或 `mouse-subor24`（部分卡 `invertCounts`、接 `$4017`）或 `mouse-yuxing`（裕兴超级电脑学习卡 V10.0，键盘用 `reduced` 接线）；`mapper-241` 还有带 `$5000-$5FFF` 语音芯片的卡、金旺键盘（`keyboard-pyramid` 的 `kingwon`）加语音芯片的卡，以及加 `keyboard-fc` 的 Family BASIC 卡；`mapper-178` 的寄存器只有 `$4800-$4803`（更高地址不是镜像），数奇王扩展卡用 `sqw-*` 配置（简化键盘＋PS/2 鼠标，多媒体卡加 `$5800-$5FFF` 语音芯片，部分卡 313 行帧） |
| `subor-168`、`subor-518` | 小霸王 V7.0、V7.1 与 V13.0；电路 `nametable-pattern` | Dendy、`keyboard-matrix`（`extended`）、`$5300-$53FF` 的 `speech-lpc`（`subor` 变体），`subor-518` 还有 `mouse-subor24` |
| `subor-560` | C/E BASIC 与小霸王 V1.0（mapper 560）；电路 `nametable-font` | Dendy；按卡选键盘：`keyboard-fc`（C/E BASIC）、泽诚写法的 `keyboard-pyramid`（科达）、`keyboard-matrix`（小霸王 V1.0） |
| `sachen-133-card` | mapper 133 板子上的学习卡 | Dendy、`keyboard-matrix`（`reduced`）、`mouse-ps2` |
| `fk23-c` | mapper 176，变体 4 的学习卡带语音芯片 | Dendy、`keyboard-matrix`、`$4800-$4FFF` 的 `speech-lpc` |
| `bbk-928` | 步步高 928、968（mapper 171 的变体 3） | Dendy、`keyboard-matrix`（`bbg` 键位表） |
| `bit-170`、`zecheng-170` | mapper 170 的无敌学习卡与八通电脑；电路 `bitmap-text` | Dendy、泽诚写法的 `keyboard-pyramid` |

每张卡用哪份配置由清单的 `match`（`crc32Prg` 加 `profile`）决定，卡与校验值的对应见 `reference/study_roms/其他学习机/README.md` 与 `reference/study_roms/步步高/README.md`；没有收录的同号文件退回通用条目，只有换页。

已有的几个插件：

- `nrom`（`plugins/nrom/manifest.json`，没有脚本）：没有寄存器，不设键位（手柄的按键由手柄绑定统一产生，见第 6.5 节）；存储区 `prg`（文件 PRG）、`chr`（文件 CHR，没有时用 8K CHR RAM）、`prg-ram`（8K RAM）；窗口：`$8000-$BFFF` 与 `$C000-$FFFF` 各 16K，分别初始指向第一与最后一个 bank（NROM-128 两个窗口都是唯一的 16K，即镜像；NROM-256 各自一半），PPU `$0000-$1FFF` 映射 CHR，名称表连法按文件头。
- `nrom` 额外带 `$6000-$7FFF` 的 8K PRG RAM（`prg-ram`）：真机的 NROM 卡带没有（Family BASIC 等才有），这是和真机的一处出入；blargg 的 2010 年系列测试 ROM 把结果写在 `$6000`，没有它就无法用测试 ROM 验收经典机。
- 测试用的 `test-cnrom`（mapper 3，用声明式寄存器写 `$8000-$FFFF` 选择 CHR 的 8K 页，没有脚本）在 `core/test/data/test-plugins/cnrom/`，不属于官方插件，不随程序发布；回调脚本的寄存器、脚本改窗口与状态等用测试里的内联脚本覆盖。
- 声像卡的两种卡（普里奇、奇老师，mapper 172）已改为内置整机机型 `plq`、`qls`：卡上电路在 `core/src/bootstrap/machines/avcard/`，规则与验收见 02 第 6.22 节，开机与磁带用例在 `core/test/runtime/plq-test.cpp`、`qls-test.cpp`；普里奇读带的自适应归一与录音中断处的已知问题见 02 第 6.4 节。宿主的查表与磁带声明（第 4.8、4.9 节）由 `core/test/mappers/mapper-chip-test.cpp`、`manifest-test.cpp` 的内联清单用例覆盖。

## 10. 示意

下面是一个带 bank 寄存器的示意 mapper，只展示清单与脚本的写法，地址与取值是占位值：

```json
{
  "id": "demo-bank",
  "name": "示意 mapper",
  "version": "1.0.0",
  "apiVersion": 1,
  "publisher": "示例发布者",
  "host": ["fc"],
  "match": [{ "mapper": 999 }],
  "storage": [
    { "id": "prg", "kind": "rom", "from": "file.prg" },
    { "id": "chr", "kind": "rom", "from": "file.chr", "fallback": { "kind": "ram", "size": 8192 } }
  ],
  "windows": [
    { "id": "prg-low", "bus": "cpu", "range": "$8000-$BFFF", "storage": "prg", "size": 16384, "initial": 0, "access": "r" },
    { "id": "prg-high", "bus": "cpu", "range": "$C000-$FFFF", "storage": "prg", "size": 16384, "initial": "last", "access": "r" }
  ],
  "nametable": "header",
  "registers": [{ "bus": "cpu", "range": "$8000-$FFFF", "write": true }],
  "state": [{ "name": "prgBank", "bits": 8, "description": "低 16K 窗口的 bank 号" }]
}
```

```ts
export default definePlugin({
  reset(ctx) {
    ctx.state.prgBank = 0;
  },
  write(ctx, bus, addr, value) {
    ctx.state.prgBank = value;
    ctx.window('prg-low').setBank(value);
  },
});
```

同样的 mapper 也可以不用脚本，把寄存器写成声明（包里不需要 `main.js`，宿主原生执行，每次写入都不进脚本）：只需把上面清单的 `registers` 改成

```json
"registers": [{ "bus": "cpu", "range": "$8000-$FFFF", "write": { "state": "prgBank", "bank": [{ "window": "prg-low" }] } }]
```

上电复位时状态清零、窗口回到 `initial`，与脚本里的 `reset` 效果一致。需要逻辑计算的寄存器用查表（`update` 与 `tables`，见第 4.8 节），磁带的接线用 `tape`（见第 4.9 节）。

## 11. 实现状态与出入

阶段 2b-1 实现了插件宿主与 `nrom`；下表列出实现范围，以及实现与前文设计的出入（已改文档使之与实现一致）。

| 部分 | 状态 | 说明 |
| --- | --- | --- |
| 插件包（第 3 节） | 已实现 | `core/src/infra/mappers/emap-package.*`；用 miniz 读取，拒绝路径穿越、目录、符号链接、加密、重复与其他文件，限制大小，检查图标 |
| 清单（第 4 节） | 已实现 | `manifest.*`；全部字段解析与检查（含 `circuits`、`nametable: custom`、`settings`、`hardware`、`profiles`） |
| 卡带（第 4.3-4.5 节） | 已实现 | `mapper-chip.*`；存储区、窗口译码表、寄存器（回调脚本或宿主执行的声明）、名称表连法、IRQ 引脚、状态位宽与初值 |
| 查表与磁带声明（第 4.8、4.9 节） | 已实现 | `manifest.*`、`mapper-chip.*`、`script-runtime.*`（`tables.<id>` 的计算）；表项按索引缓存，磁带的比较器与边沿计时在宿主里执行 |
| 沙箱（第 6 节） | 已实现 | `script-runtime.*`；每个卡带一个 QuickJS-ng 运行时；`ctx` 实现 `header`、`window`、`nametable`（`set`、`map`）、`irq`、`storage`、`state`、`log`、`keys`、`pad`、`device`、`cycle`、`timer`（`after`、`atVideo`）、`circuit`、`settings`、`workRam`、`ppu`；回调 `onKey`、`onMouse`、`onTimer`、`onCircuit`、`onDevice`、`onA12`、`onVideo` |
| 电路（第 4.10 节） | 已实现 | `mapper-chip.*`（电路槽、接线、IRQ 混合）、`contracts/hardware/mapper-circuit-catalog.hpp`、`bootstrap/hardware/mapper-circuit-catalog.*`；MMC3（含 McAcc 与图案锁存模式）、MMC2、MMC4、MMC5（`mmc5`、`mmc5-audio`）、JY IRQ 计数器（`jy-irq`）、VRC IRQ（`vrc-irq`）、扩展音源（`vrc6-audio`、`vrc7-audio`、`sunsoft-5b`、`namco163-audio`、`drip`、`rainbow`）以及显示类电路（`nametable-pattern`、`nametable-font`、`nametable-band`、`nametable-quarter`、`bitmap-text`）在 `logic/hardware/mapper-chips/`；显存地址观察（第 4.12 节）与窗口读改写（第 4.4 节）在 `mapper-chip.*` 原生执行；卡带声音经 `ExpansionAudio`（`contracts/hardware/expansion-audio.hpp`）采样管线混入主机 APU；电路可经接线的 `mapperRam` 读扩展 RAM、用 `softReset` 区分软复位、用 `stateValue` 快速取状态、用 `readCpuAddress` 接管 CPU 读（如 `rainbow` 读 `$4011`） |
| 硬件声明（第 4.11 节） | 已实现 | `contracts/hardware/cartridge-hardware.hpp`、`cartridge-device.hpp`、`hardware-catalog.hpp`、`floppy-bay.hpp`（设备、设备目录、软驱接入口的契约）、`bootstrap/hardware/hardware-catalog.*` 与 `bootstrap/hardware/devices/`（目录与 13 种设备的实现）、`bootstrap/hardware/input-port.*`（输入口的叠加与手柄插座占用）、`bootstrap/machines/fc/fc.*`（制式、创建设备与打印机、把键盘与鼠标事件先交给设备、混入设备的声音、上电与复位时复位设备）、`mapper-chip.*`（地址路由、`ctx.device`、`onDevice`） |
| 匹配与加载（第 5 节） | 已实现 | `plugin-registry.*` 与 `logic/cartridges`；条件数优先、冲突与无匹配的错误码 |
| 插件管理（第 7 节） | 已实现 | `list`、`info`、`install`、`uninstall`、`setEnabled`、`reload` 与事件 `mappers.changed` |
| 官方插件（第 9 节） | 已实现 | 台账里的 284 个号都有插件与测试向量；功能缺口见待办-mapper移植.md |
| 设置页 | 后续阶段 | `ctx.settings.get` 目前只返回清单的默认值 |
| 扩展声音 | 部分完成 | 卡带声音经 `ExpansionAudio` 混入主机 APU；`vrc6`、`vrc7`、`mmc5`、`sunsoft-fme7`、`namco163`、`unl-drip-game`、`rainbow` 已做；`mmc5` PCM 的 IRQ 未做 |
| EEPROM 存档与闪存写入 | 已实现 | 闪存在存储区里原生实现（`storage-block.hpp`，`flashChip` 选 SST39SF040 或 S29），命令经 `ctx.storage(id).flashCommand`，厂商 ID 读在窗口读里原生处理；`bandai-fcg` 的 EEPROM 在带电池的存储区里；电池数据与闪存差异随卡带存档文件保存（`disk-battery-files.*`、运行服务的 `loadBatteryFiles`/`flushBatteryFiles`，IPS 补丁在 `shared/patches/ips-patch.*`） |
| SDK、假宿主、命令行工具、冲突时用户选择并记住、训练器载入 | 后续阶段 | 见各节标注 |

与前文设计的出入：

- 清单的 `crc32Prg`、`crc32All` 是 8 位十六进制字符串；`fallback` 是内联的存储区声明，目前只支持 `ram`；`choice` 设置项多一个 `options` 字段；这些是前文没有写清楚的格式，现已写进第 4 节。
- 窗口的 bank 号取模、越过存储区末尾回绕、`access` 为 `rw` 的窗口必须指向 RAM 或带 RAM 后备的 ROM、CPU 侧窗口只能在 `$4020-$FFFF`、PPU 侧只能在 `$0000-$1FFF`，同样是第 4.4 节补充的规则。
- 脚本出错时卡带不抛异常，由运行模块在每一帧与每条命令之后轮询 `MapperCartridge::failure()`，发现错误就暂停并报告（第 6.3 节，阶段 2b-2 已实现）。
- `MapperCartridge` 增加 `storageList()`（每块存储区的标识、种类、实际容量、是否带电池），运行模块在装入卡带时取它写进卡带描述里的存储区清单（`cartridges.info`、`runtime.status`）。
- `nrom` 额外带 8K PRG RAM（第 9 节）；包里没有 `main.js`。
- 查表的表项不在复位时一次填满，而是第一次遇到某个索引时调用脚本算一次并缓存：15 位索引的表有 32768 项，一次填满会超过单次回调 50 毫秒的限制，而真实游戏用到的索引很少（第 4.8 节）。
- `mappers.install` 在 Schema 里标 `mainOnly`：参数带磁盘路径，界面不能直接发起，由外壳根据用户选择的文件（`mappers.openPackage` 弹出文件选择窗口，只显示 `.emap`）或调试服务发起。
- 新增错误码 `mappers.notFound`、`mappers.bundledReadonly`；`cartridges` 模块新增 `cartridges.notInes`、`cartridges.truncated`、`cartridges.unsupportedFormat`、`cartridges.invalidHeader`。
- 计数器不做声明式 `counters`，用 `ctx.timer` 与 `onTimer`（第 6.4 节），与最初的拟定不同。
- `ctx.timer.after` 的参数顺序是 `(name, cpuCycles)`，导出的回调叫 `onTimer`（不是 `timer`）。
- `MMC3` 电路的 A12 滤波是“先低过 4 次显存访问”，不是按 PPU 周期数；没有用测试 ROM 核对过，与真机在极端时序上可能有差异。
- 回调脚本的寄存器读可以返回 `{ value, mask }` 只驱动部分数据位（第 6.1 节），未驱动的位读总线上最近的值；读地址被 DIP 改写的 mapper 用窗口的 `remap` 声明（第 4.4 节）。部分早期插件还没有改用掩码返回，见待办-mapper移植.md 第 4.2 节。
- 训练器载入仍是后续阶段；电池存档文件已实现（见第 4.3 节）。
- 整机状态存档（`runtime.saveState`，见 02 第 9 节）：不用宿主电路构件（第 6.4 节）、没有声明设备、不监听磁带的插件（如 `nrom`）可以存，存的是可写存储区、闪存内容与命令状态（相对原文的 IPS 差异）、窗口映射、状态项、名称表连接、定时器、混音状态与用到的电路的状态（`mmc3`、`mmc2`、`mmc4` 等的寄存器与计数器）；读档后电池数据与闪存视为改过，立即写回存档文件；脚本的内部寄存器本来就必须放在状态项里（第 4.6 节），所以随存档恢复，脚本不用为存档改。带设备或监听磁带的插件暂不支持，存档时返回 `runtime.stateUnsupported`。
