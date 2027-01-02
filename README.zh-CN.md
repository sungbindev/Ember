# Ember — 学习机仿真模拟器

[English](README.md) | 简体中文

学习机仿真模拟器：按整机仿真小霸王、步步高、裕兴等一代中国 6502 学习机——原版 BIOS 与 DOS、键盘、软驱、磁带和打印机，学习机自己的软件照常运行；同时是功能完整的红白机（NES/FC）模拟器。Win32 原生外壳，C++ 核心，单文件免安装。

[![License: GPL-3.0](https://img.shields.io/badge/license-GPL--3.0-blue.svg)](LICENSE)
[![Platform: Windows 7–11 x64](https://img.shields.io/badge/platform-Windows%207--11%20x64-lightgrey.svg)](https://fcdev.cn)
[![Website: fcdev.cn](https://img.shields.io/badge/website-fcdev.cn-brightgreen.svg)](https://fcdev.cn)

<p align="center"><img src="docs/readme-img/ember-sb2000.png" width="520" alt="小霸王 2000 开机进入 SB-DOS"><br>
<em>小霸王 2000 开机进入原版 SB-DOS：底部是中文输入法状态条与设备状态栏。</em></p>

## 概述

多数 NES 模拟器止步于卡带，Ember 模拟的是卡带周围的整台机器：把 6502 带进中国家庭与课堂的小霸王、步步高、裕兴、金字塔、邦谷、中华学习机与苹果 II。每台机器运行自己的原版 BIOS 与 DOS，配原机键位、中文输入法、软驱和磁带存储。

整个程序是一个 Win32 原生可执行文件加 C++ 模拟核心，无需安装运行库，老电脑上也流畅，一个 `Ember.exe` 放进 U 盘即可携带。

## 特性

- **整机模拟**：原版 BIOS/DOS、各机型专属键盘与鼠标、中文输入法、逐机接线的硬件结构；学习机自己的软件照常运行——WPS 文字处理、BASIC、学习卡都能用。
- **真实外设**：双软驱、带时间轴的磁带机（可播放可录音）、针式打印机（输出自动存为 PNG）；媒体库直接编辑盘内文件，学习机实时看到变化。
- **插件化 mapper**：卡带 mapper 以插件包（`.emap`）安装，学习卡与冷门板卡装上插件即可运行，无需等模拟器发新版。
- **玩家功能**：即时存档、金手指（Game Genie 码与内存搜索）、连发键、NTSC/PAL/Dendy 制式、电视效果（显像管与扫描线）、Family BASIC 键盘。
- **开发级工具**：本机 WebSocket 调试服务，提供内存查看、追踪与反汇编，并以 MCP 工具供 AI 智能体使用；与 VS Code 扩展 [FC Dev](https://fcdev.cn) 配套做 cc65 开发。
- **便携与自更新**：Windows 7 SP1 至 Windows 11（x64），免安装，内置自动更新，界面支持八种语言，内置图文使用手册。

## 支持的机型

| 系列 | 型号 |
| --- | --- |
| 红白机 NES / Famicom | 卡带游戏（mapper 经插件扩展）、NTSC / PAL / Dendy、Family BASIC 键盘 |
| 小霸王 | 97、2000 |
| 步步高 | 语音二号、软驱一号、98 |
| 裕兴 | C、D、98、F |
| 金字塔 | PEC-9588、PEC-586（686） |
| 邦谷 | Dr.PC Jr. |
| 中华学习机 | CEC-I、CEC-E、CEC-2000 |
| 苹果 | II、II+、IIe、IIe 增强版 |

<p align="center">
<img src="docs/readme-img/dlg-roms.webp" width="300" alt="机型与 ROM 管理">
&nbsp;&nbsp;
<img src="docs/readme-img/ember-nes.png" width="300" alt="Ember 运行超级马力欧兄弟">
</p>

<p align="center"><img src="docs/readme-img/panel-devices.webp" width="560" alt="设备面板：软驱、磁带机与扩展槽"></p>

## 下载

最新版在 **[fcdev.cn](https://fcdev.cn)** 下载。解压后运行 `Ember.exe`：NES 卡带拖入窗口即玩；学习机 ROM 由内置的一键下载获取。系统要求 Windows 7 SP1 及以上（x64），更新由程序自动完成。

## 从源码构建

环境要求：Node.js，以及带 C++ 工作负载的 Visual Studio 2022（构建使用 Visual Studio 自带的 CMake，目标系统为 Windows 7）。

```powershell
npm install
npm run win32:build    # 配置并构建 Release 版
npm run package:win    # 生成发布包
```

设计文档在 [`docs/`](docs/01-软件架构设计.md)：[软件架构](docs/01-软件架构设计.md)、[硬件模块](docs/02-硬件模块.md)、[mapper 插件规范](docs/03-mapper插件规范.md)、[调试服务](docs/04-调试服务.md)、[构建与模块登记](docs/06-构建与模块登记.md)。

## 许可证

[GPL-3.0-only](LICENSE)。随程序分发的第三方组件保留各自许可证，清单见程序的“关于”对话框。