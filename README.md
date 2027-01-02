# Ember — Learning-Computer & NES Emulator

English | [简体中文](README.zh-CN.md)

A Chinese learning-computer emulator: Subor, BBK, Yuxing and a whole generation of 6502 machines, emulated as complete computers with their original BIOS/DOS, keyboards, floppies, tapes and printers — plus a full-featured NES/Famicom emulator. Native Win32 shell, C++ core, one portable executable.

[![License: GPL-3.0](https://img.shields.io/badge/license-GPL--3.0-blue.svg)](LICENSE)
[![Platform: Windows 7–11 x64](https://img.shields.io/badge/platform-Windows%207--11%20x64-lightgrey.svg)](https://fcdev.cn)
[![Website: fcdev.cn](https://img.shields.io/badge/website-fcdev.cn-brightgreen.svg)](https://fcdev.cn)

<p align="center"><img src="docs/readme-img/ember-sb2000.png" width="520" alt="Subor SB2000 booted into SB-DOS"><br>
<em>Subor SB2000 booted into its original SB-DOS, with the Chinese input-method bar and live device status.</em></p>

## Overview

Most NES emulators stop at the cartridge. Ember emulates the machines around it: the Subor, BBK, Yuxing, Pyramid, Bung, CEC and Apple II computers that brought the 6502 into Chinese homes and classrooms. Each machine boots its original BIOS and DOS with its own keyboard layout, Chinese input methods, disk drives and tape storage.

The whole application is a native Win32 executable with a C++ emulation core: no runtime to install, smooth on old hardware, and a single `Ember.exe` you can carry on a USB stick.

## Highlights

- **Whole-machine emulation** — original BIOS/DOS, machine-specific keyboards and mice, Chinese input methods, per-machine hardware wiring; the machines' own software runs as-is, from WPS word processing to BASIC and study cartridges.
- **Real peripherals** — dual floppy drives, a cassette deck with timeline (playback and recording), a dot-matrix printer whose output is saved as PNG, and a media library that edits files inside disk images while the machine sees the changes live.
- **Pluggable mappers** — cartridge mappers ship as installable plugin packs (`.emap`), so study cards and obscure boards run without waiting for an emulator release.
- **Player features** — save states, cheats (Game Genie codes and RAM search), turbo buttons, NTSC/PAL/Dendy timing, TV effects (CRT and scanline shaders), Family BASIC keyboard.
- **Developer-grade tooling** — a local WebSocket debug service with memory inspection, tracing and disassembly, exposed as MCP tools for AI agents; pairs with the [FC Dev](https://fcdev.cn) VS Code extension for cc65 development.
- **Portable and self-updating** — Windows 7 SP1 through Windows 11 (x64), no installation, built-in auto-update, UI in eight languages, illustrated built-in manual.

## Supported machines

| Family | Models |
| --- | --- |
| NES / Famicom | cartridge games (mappers via plugins), NTSC / PAL / Dendy, Family BASIC keyboard |
| Subor 小霸王 | SB-97, SB2000 |
| BBK 步步高 | Voice No.2 (语音二号), Floppy No.1 (软驱一号), 98 |
| Yuxing 裕兴 | C, D, 98, F |
| Pyramid 金字塔 | PEC-9588, PEC-9388, PEC-586 (686) |
| Batong 八通 | BT-686 |
| Bung 邦谷 | Dr.PC Jr. |
| CEC 中华学习机 | CEC-I, CEC-E, CEC-2000 |
| Apple | II, II+, IIe, IIe Enhanced |

<p align="center">
<img src="docs/readme-img/dlg-roms.webp" width="300" alt="Machine & ROM manager">
&nbsp;&nbsp;
<img src="docs/readme-img/ember-nes.png" width="300" alt="Ember running Super Mario Bros.">
</p>

<p align="center"><img src="docs/readme-img/panel-devices.webp" width="560" alt="Devices panel: floppy drives, tape deck, expansion slots"></p>

## Download

Get the latest release from **[fcdev.cn](https://fcdev.cn)**. Extract the zip and run `Ember.exe` — NES cartridges open by drag & drop; learning-computer ROMs are fetched by the built-in one-click downloader. Requires Windows 7 SP1 or later, x64. Updates are installed by the app itself.

## Building from source

Requirements: Node.js and Visual Studio 2022 with the C++ workload (the build uses the CMake bundled with Visual Studio and targets Windows 7).

```powershell
npm install
npm run win32:build    # configure & build the Release app
npm run package:win    # produce release packages
```

Design documents live in [`docs/`](docs/01-软件架构设计.md): [architecture](docs/01-软件架构设计.md), [hardware modules](docs/02-硬件模块.md), [mapper plugin spec](docs/03-mapper插件规范.md), [debug service](docs/04-调试服务.md), [build & module registry](docs/06-构建与模块登记.md).

## License

[GPL-3.0-only](LICENSE). Bundled third-party components keep their own licenses; notices are listed in the app's About dialog.