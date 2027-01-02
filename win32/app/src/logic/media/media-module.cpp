/*
 * ------------------------------------------------------------------------
 * 名称：media-module.cpp
 * 说明：介质模块登记项的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-19
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "logic/media/media-module.hpp"

#include <algorithm>
#include <string>

#include "shared/i18n/i18n.hpp"





namespace ember::win32::logic {

using ::ember::i18n::trNoop;

using ::ember::i18n::tr;
using ::ember::i18n::trf;

namespace {

/** 软驱图标的方块就是读写灯，给面板灯的 inIcon。 */
constexpr bool kLampIsIconAccent = true;

/** 软盘名状态项的个数：核心的软驱编号最大到 3。 */
constexpr int kMaxFloppyDrives = 4;

/** 拖入窗口的软盘镜像载入软驱 A。 */
constexpr int kDropFloppyDrive = 0;

/** 可以拖进窗口的文件扩展名：软盘镜像；磁带的声音文件（ffmpeg 能解码的常见格式）。 */
const std::vector<std::string> kFloppyExtensions{"img", "ima", "vfd", "dsk", "flp", "do", "po", "d13", "2mg", "2img", "nib", "woz"};
const std::vector<std::string> kSoundExtensions{"m4a", "mp3", "wav", "aac", "flac", "ogg", "opus", "mp4", "mka"};

/** 第 drive 个软驱的软盘名状态项。 */
contracts::ShellStatusItemDefinition floppyStatusItem(MediaController& controller, int drive) {
  contracts::ShellStatusItemDefinition item;
  item.id = "media.floppy." + std::to_string(drive);
  item.view = [&controller, drive]() -> std::optional<contracts::ShellStatusItemView> {
    const auto& floppies = controller.floppies();
    const auto found = std::find_if(floppies.begin(), floppies.end(), [drive](const FloppyState& floppy) { return floppy.drive == drive; });
    if (found == floppies.end() || !found->inserted) return std::nullopt;
    const std::string name = diskText(*found);
    contracts::ShellStatusItemView view{name, trf("软驱 {drive} 的盘片", {{"drive", driveLabel(drive)}}), contracts::ShellTone::Normal};
    if (floppies.size() > 1) view.label = driveLabel(drive) + ":";
    return view;
  };
  return item;
}

/** 磁带名状态项：磁带机里有磁带时显示磁带图标与文件名；接入物理设备时不显示。 */
contracts::ShellStatusItemDefinition tapeStatusItem(MediaController& controller) {
  contracts::ShellStatusItemDefinition item;
  item.id = "media.tape";
  item.view = [&controller]() -> std::optional<contracts::ShellStatusItemView> {
    const auto& tape = controller.tape();
    if (!tape || !tape->loaded || tape->physical.attached) return std::nullopt;
    contracts::ShellStatusItemView view{tapeNameText(tape), tr("磁带机的磁带"), contracts::ShellTone::Normal};
    view.icons = {contracts::ShellIcon::DeviceAudioTape};
    return view;
  };
  return item;
}

/**
 * 打印机状态项：系统栏右侧、通知按钮左边的纯图标项；
 * 打印中是走纸动画的三帧；点击弹出打印机面板（内容由界面层提供）。
 */
contracts::ShellStatusItemDefinition printerStatusItem(MediaController& controller) {
  contracts::ShellStatusItemDefinition item;
  item.id = kPrinterStatusItemId;
  item.alignEnd = true;
  item.view = [&controller]() -> std::optional<contracts::ShellStatusItemView> {
    const auto& printer = controller.printer();
    if (!printer) return std::nullopt;
    contracts::ShellStatusItemView view;
    view.title = printerTitleText(controller.printerModel(), printer->mode);
    if (printer->mode == PrinterMode::Printing) {
      view.icons = {contracts::ShellIcon::PrinterFeed1, contracts::ShellIcon::PrinterFeed2, contracts::ShellIcon::PrinterFeed3};
    } else {
      view.icons = {contracts::ShellIcon::Printer};
    }
    return view;
  };
  item.popup = true;
  return item;
}

}  // namespace

contracts::ShellModule createMediaModule(MediaController& controller) {
  contracts::ShellModule module;
  module.name = "media";

  contracts::ShellPanelDefinition panel;
  panel.id = kMediaPanelId;
  panel.title = trNoop("设备");
  panel.icon = contracts::ShellIcon::DeviceFloppy;
  panel.autoCollapse = true;
  panel.lamp = [&controller]() -> std::optional<contracts::ShellPanelLamp> {
    const auto& floppies = controller.floppies();
    if (floppies.empty()) return std::nullopt;
    const bool lit = std::any_of(floppies.begin(), floppies.end(), [](const FloppyState& floppy) { return floppy.motor; });
    return contracts::ShellPanelLamp{lit, tr("软驱读写灯"), kLampIsIconAccent};
  };
  module.bottomPanels.push_back(std::move(panel));

  for (int drive = 0; drive < kMaxFloppyDrives; ++drive) module.statusItems.push_back(floppyStatusItem(controller, drive));
  module.statusItems.push_back(tapeStatusItem(controller));
  module.statusItems.push_back(printerStatusItem(controller));

  module.fileHandlers.push_back({"media.floppyImage", kFloppyExtensions, [&controller](const contracts::DroppedFile& file) { controller.insertDroppedFloppy(kDropFloppyDrive, file.id); }});
  module.fileHandlers.push_back({"media.tapeSound", kSoundExtensions, [&controller](const contracts::DroppedFile& file) { controller.loadDroppedTape(file.id); }});
  module.attach = [&controller](contracts::ShellApi& shell) { return controller.attach(shell); };
  return module;
}

}  // namespace ember::win32::logic
