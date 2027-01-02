# 清单：硬件声明

用 NES 文件发行的学习机，比普通 FC 多了键盘、鼠标、语音芯片、软驱、打印机等硬件，制式也可能不同。`hardware` 让插件按类型名选用 Ember 里已有的这些设备，设备由主机创建并接线，原生执行，不经脚本，所以不受脚本回调速度的限制。插件只能按类型名选择，不能自己造设备。

## 字段

| 字段 | 类型 | 说明 |
| --- | --- | --- |
| `timing` | 对象 | 制式：`region` 为 `ntsc`、`pal` 或 `dendy`；`pal` 是任天堂 PAL 红白机的标准，每帧 312 行、vblank 从第 241 行起、CPU 约 1.6626 MHz、没有奇数帧跳点；`dendy` 是国产 50 Hz 机型（含学习机）的时序，每帧 312 行、vblank 从第 291 行起、CPU 约 1.7734 MHz、没有奇数帧跳点，可选 `frameLines` 写 312 或 313；不写就是 NTSC |
| `ports` | 数组 | 最多 4 项，接在输入口 `$4016-$4017` 上的设备；每项 `id`、`device`，可选 `options`、`keymap`；手柄口保留，设备叠加在手柄口之上：接在单独信号线上的设备（键盘等）与手柄的位合在一起，插在手柄插座上的设备（`mouse-subor24`、`mouse-ps2`、`mouse-yuxing`、`printer-status-line`）接通时占用这个口，手柄的位读作 0，画面右下角会提示 |
| `bus` | 数组 | 最多 8 项，卡带地址范围内的设备；每项 `id`、`device`，可选 `options`；`range` 与 `map` 要么都写（设备占卡带地址），要么都不写（设备不占地址，只经脚本访问） |

- `id` 用小写字母、数字与 `-`，同一份声明里不重复，不能是 `tape`；`options` 的键是字母开头的 camelCase，最多 16 项。
- `map` 有 1 到 64 项，每项 `address`、可选 `mask`（默认 `$FFFF`）、`read`、`write`（至少写一个）：总线地址与掩码相与后等于 `address` 时，读写交给设备里名字为 `read`、`write` 的寄存器；范围内没有路由的地址不驱动数据线，写入被丢弃。
- 占地址的设备不能与其他设备、窗口、寄存器的地址范围重叠。
- `keymap` 把宿主的物理键位名对应到设备键盘上的键位名，只写与默认键位不同的项；`keyboard-xt` 与 `keyboard-bung` 不能写。
- 设备先收下键盘与鼠标事件：声明了键盘类设备后，键盘事件只交给设备（键位表里没有的键丢弃），不当手柄用，也不交给脚本的 `onKey`；声明了鼠标类设备后，主机会捕获鼠标，被设备收下的鼠标事件不再交给脚本的 `onMouse`。
- 声明了打印机类设备（`printer-parallel`、`printer-status-line`）时，主机带一台虚拟针式打印机：用户点系统栏的打印机图标选“不接”“9 针”或“24 针”，选“不接”时并口上没有打印机（状态线是缺纸、忙）。
- 上电与复位时，主机复位全部设备并松开键盘上按着的键。
- 类型、角色、选项、键位表、寄存器名有一项不合格，安装时就会被拒绝。

## 设备类型

| 类型 | 放在 | 内容 |
| --- | --- | --- |
| `keyboard-matrix` | `ports` | 半边矩阵键盘（小霸王、步步高一类机型共用协议）：13 个扫描位置的矩阵，写 `$4016` 选扫描位置与半边，读 `$4017` 的位 1-4 得到 4 个键（按下为 0）；选项 `keys`（`subor` 默认、`bbg` 步步高键位）、`layout`（`full` 默认、`reduced`、`extended`、`bt686`）、`altAtEnd`（Alt 接到 End 键的位置）；寄存器 `scan`（写）、`data`（读） |
| `keyboard-pyramid` | `ports` | 逐列读出的矩阵键盘，读 `$4017` 的位 1；选项 `protocol`：`pyramid`（默认，金字塔）、`zecheng`（泽诚）、`kingwon`（金旺）；寄存器 `scan`（写）、`data`（读） |
| `keyboard-xt` | `ports` | XT 键盘：每帧报一个按着的键，程序写 `$4016` 要高、低半字节，从 `$4017` 读出；没有选项与寄存器 |
| `keyboard-fc` | `ports` | Family BASIC 键盘（行、列选择的矩阵）；寄存器 `scan`（写）、`data`（读），状态 `row` |
| `mouse-subor24` | `ports` | 小霸王式 24 位串行鼠标，插在手柄插座上；选项 `invertCounts`（位移大小取反）、`port`（1 是 `$4016`，默认；2 是 `$4017`）；状态 `shifting` |
| `mouse-ps2` | `ports` | 由程序自己按 PS/2 协议收发的鼠标，插在手柄插座上；选项 `xFirst`（包里先放横向位移）、`speedPercent`（整数 10 到 1000，默认 100，把鼠标的移动按百分比放大再交给卡带） |
| `mouse-yuxing` | `ports` | 裕兴串行鼠标，插在手柄插座上；程序写 `$4016` 位 0 的上升沿，一位一位读出 3 个字节的数据包；选项 `port`（1 是 `$4016`，默认；2 是 `$4017`） |
| `printer-status-line` | `ports` | 把打印机的一根状态线接到输入口的一位，插在手柄插座上（用户选了打印机时占用）；选项 `port`（1 或 2）、`bit`（0 到 7）、`signal`（`busyN` 默认、`ack`、`paperOut`、`select`、`error`）、`invert` |
| `printer-parallel` | `bus` | 打印机的并口寄存器：写 `data`（数据线）、`strobeN`、`selectN`、`lineFeedN`、`reset`（取写入值的位 0），读 `status`（位 0 到 4 是 `busyN`、`ack`、`paperOut`、`select`、`error`）；状态同名 |
| `speech-lpc` | `bus` | 语音芯片，选项 `variant` 为 `subor`、`bbg`、`yuxing`（默认）、`bung` 或 `lingtong`（码流分记录，记录头以 `$FC` 结尾），声音混进机器的声音；寄存器 `status`、`ready`（读），`data`、`nibble`、`pe`（`$5x` 送半字节，其他值复位）、`scrambled`（`$FF` 开始、`$Cx` 两个拼成一个字节、`$00` 复位）、`reset`（写）；状态 `ended`、`pending`、`playing` |
| `fdc-upd765` | `bus` | 软驱控制器，接软驱 A，盘片在设备面板里随时插拔；寄存器 `r0` 到 `r7` 读写，对应控制器的 0 状态 A、2 数字输出、3 磁带驱动、4 主状态、5 数据、7 数据率与盘片更换；状态 `irq`、`dmaRequest`、`motor`、`inserted`、`cylinder`；控制器请求中断时产生事件 `irq` |
| `disk2` | `bus` | 5.25 英寸软驱控制器（苹果 Disk II 式），接软驱 A；选项 `format` 为 `apple`（默认）或 `pyramid`；寄存器 `r0` 到 `r15` 是 16 个软开关，读写都有副作用；状态 `motor`、`track`、`inserted`、`writeMode` |
| `keyboard-bung` | `bus` | 邦谷的 AT 键盘接口，每帧检测一次按键，不能写 `keymap`；寄存器 `control`（写）、`status`（读，读出时清中断请求）、`clear`（读出 0，清中断请求）；状态 `requesting`、`queued`；键盘请求中断时产生事件 `irq`，请求清除时产生 `irqRelease`，要中断的卡带在 `onDevice` 里用 `ctx.irq` 拉低与释放 |
| `mouse-bung` | `bus` | 邦谷的鼠标：累积位移，写寄存器 `take` 取走累积的位移与现在的按键，编成 3 字节的报告，从 `report0`、`report1`、`report2` 读出；声明后主机会捕获鼠标 |

## 多张卡共用一个插件

同一块板子上硬件不同的多张卡（键盘类型、制式、有没有语音芯片）可以共用一个插件。`profiles` 是对象，键是配置名（小写字母、数字与 `-`，最多 32 项），值的写法与 `hardware` 相同；`match` 的每一项可以写 `profile` 选用其中一份，没写的项用顶层的 `hardware`。

学习卡文件头里的 mapper 号不一定可靠，所以匹配常用 `mapper` 加 `crc32Prg`。条件多的项优先于只写 mapper 号的项；没有收录的卡退回只写 mapper 号的项，只有换页，没有外设。

示例（软驱控制器接在 `$4200-$43FF`：写 `$4200`、`$4201`、`$4205` 分别到控制器的寄存器 7、2、5，读 `$4300`、`$4304`、`$4305` 得到寄存器 0、4、5，范围里其他地址不驱动数据线）：

```json
"profiles": {
  "with-floppy": {
    "timing": { "region": "dendy" },
    "ports": [{ "id": "keyboard", "device": "keyboard-matrix" }],
    "bus": [{
      "id": "fdc", "device": "fdc-upd765", "range": "$4200-$43FF",
      "map": [
        { "address": "$4200", "write": "r7" },
        { "address": "$4201", "write": "r2" },
        { "address": "$4205", "write": "r5" },
        { "address": "$4300", "read": "r0" },
        { "address": "$4304", "read": "r4" },
        { "address": "$4305", "read": "r5" }
      ]
    }]
  }
},
"match": [
  { "mapper": 241, "crc32Prg": "A1B2C3D4", "profile": "with-floppy" },
  { "mapper": 241 }
]
```

## 在脚本里使用设备

`ctx.device(标识)` 取得清单声明的设备，对象有 `read(寄存器)`、`peek(寄存器)`（无副作用）、`write(寄存器, 值)`、`get(状态名)`、`reset()`，见[脚本接口](script.md)。设备发生事件时调用脚本的 `onDevice(ctx, id, event)`；设备不直接连 CPU 的中断线，需要中断的卡带在回调里用 `ctx.irq` 拉低。
