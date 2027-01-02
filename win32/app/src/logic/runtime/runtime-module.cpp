/*
 * ------------------------------------------------------------------------
 * 名称：runtime-module.cpp
 * 说明：运行模块登记项的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-29
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "logic/runtime/runtime-module.hpp"

#include <string>
#include <vector>

#include "shared/i18n/i18n.hpp"
#include "shared/shortcut/shortcut.hpp"

namespace ember::win32::logic {

using ::ember::i18n::tr;
using ::ember::i18n::trf;
using ::ember::i18n::trNoop;

namespace {

using contracts::ShellApi;
using contracts::ShellCommandDefinition;
using contracts::ShellMenuItemDefinition;
using contracts::ShellViewState;

/** 子菜单的标识。 */
constexpr const char* kMachineSubmenuId = "runtime.machine";
constexpr const char* kRegionSubmenuId = "speed.region";
constexpr const char* kRecentSubmenuId = "runtime.recent";
constexpr const char* kBasicVersionSubmenuId = "runtime.basicVersion";
/** 即时存档的两个子菜单、快捷键设置里的分组名，以及存档槽的个数。 */
constexpr const char* kStateSaveSubmenuId = "runtime.stateSave";
constexpr const char* kStateLoadSubmenuId = "runtime.stateLoad";
constexpr const char* kStateGroup = trNoop("即时存档");
constexpr int kStateSlotCount = 10;
constexpr const char* kStateSaveFileCommand = "runtime.stateSaveFile";
constexpr const char* kStateLoadFileCommand = "runtime.stateLoadFile";
/** 默认快捷键：存档 Ctrl+1 到 Ctrl+9，读档 Alt+1 到 Alt+9、Alt+0（10 号槽）；Ctrl+0 是“原速”，10 号槽的存档没有默认快捷键。 */
constexpr const char* kStateSaveShortcuts[kStateSlotCount] = {"Ctrl+1", "Ctrl+2", "Ctrl+3", "Ctrl+4", "Ctrl+5", "Ctrl+6", "Ctrl+7", "Ctrl+8", "Ctrl+9", ""};
constexpr const char* kStateLoadShortcuts[kStateSlotCount] = {"Alt+1", "Alt+2", "Alt+3", "Alt+4", "Alt+5", "Alt+6", "Alt+7", "Alt+8", "Alt+9", "Alt+0"};
/** 快捷键设置里中华机按键这一组的名称。 */
constexpr const char* kCecKeyGroup = trNoop("中华机按键");
/** 快捷键设置里翻页键这一组的名称。 */
constexpr const char* kPageKeyGroup = trNoop("翻页键");
/** 快捷键设置里录像与后退这一组的名称。 */
constexpr const char* kPlaybackGroup = trNoop("录像与后退");

ShellCommandDefinition makeCommand(const char* id, std::function<std::string()> title, const char* shortcut, std::function<void(ShellApi&)> run) {
  ShellCommandDefinition command;
  command.id = id;
  command.title = std::move(title);
  command.defaultShortcut = shortcut;
  command.run = std::move(run);
  return command;
}

std::function<std::string()> fixedTitle(const char* text) {
  return [text] { return std::string(tr(text)); };
}

ShellMenuItemDefinition commandItem(const char* menu, const char* command, bool separatorBefore = false) {
  ShellMenuItemDefinition item;
  item.menu = menu;
  item.command = command;
  item.separatorBefore = separatorBefore;
  return item;
}

}  // namespace

contracts::ShellModule createRuntimeModule(RuntimeController& controller) {
  contracts::ShellModule module;
  module.name = "runtime";
  module.hasScreen = true;

  // 运行面板：运行中显示播放图标，暂停时显示暂停图标，其余状态显示常色播放图标。
  // 调试服务连续授权运行时保持播放图标与调试提示，不跟着每步的暂停与运行来回切换。
  contracts::ShellPanelDefinition panel;
  panel.id = kRuntimePanelId;
  panel.title = trNoop("运行");
  panel.icon = contracts::ShellIcon::PlayerPlay;
  panel.autoCollapse = true;
  panel.contextCommands = {"runtime.powerToggle", "runtime.softReset", "runtime.hardReset"};
  panel.look = [&controller] {
    contracts::ShellPanelLook look;
    const auto state = controller.displayState();
    const auto text = controller.debugDriven() ? std::optional<std::string>(tr("调试运行中")) : stateText(controller.status());
    look.hint = text ? trf("运行：{text}", {{"text", *text}}) : std::string(tr("运行"));
    if (state == contracts::MachineState::Running) {
      look.icon = contracts::ShellIcon::PlayerPlay;
      look.tone = controller.debugDriven() ? contracts::ShellTone::Warning : contracts::ShellTone::Success;
    } else if (state == contracts::MachineState::Paused) {
      look.icon = contracts::ShellIcon::PlayerPause;
    }
    return look;
  };
  module.bottomPanels.push_back(std::move(panel));

  auto makeEnabled = [&controller](bool contracts::RuntimeControls::*field) {
    return [&controller, field](const ShellViewState&) { return controller.availability().*field; };
  };

  module.commands.push_back(makeCommand("runtime.openCartridge", fixedTitle(trNoop("打开卡带")), "Ctrl+O", [&controller](ShellApi&) { controller.openCartridge(); }));
  auto eject = makeCommand("runtime.ejectCartridge", fixedTitle(trNoop("关闭卡带")), "", [&controller](ShellApi&) { controller.ejectCartridge(); });
  eject.enabled = makeEnabled(&contracts::RuntimeControls::eject);
  module.commands.push_back(std::move(eject));
  auto exportPackage = makeCommand("runtime.exportPackage", fixedTitle(trNoop("导出游戏包")), "", [&controller](ShellApi&) { controller.exportPackage(); });
  exportPackage.enabled = makeEnabled(&contracts::RuntimeControls::eject);
  module.commands.push_back(std::move(exportPackage));
  auto power = makeCommand("runtime.powerToggle", [&controller] { return powerToggleText(controller.status()); }, "Ctrl+F9", [&controller](ShellApi&) { controller.togglePower(); });
  power.enabled = makeEnabled(&contracts::RuntimeControls::powerToggle);
  power.settingsTitle = [] { return std::string(tr("开机或断电")); };
  module.commands.push_back(std::move(power));
  auto pause = makeCommand("runtime.pauseToggle", [&controller] { return controller.pauseToggleLabel(); }, "Ctrl+F8", [&controller](ShellApi&) { controller.togglePause(); });
  pause.enabled = makeEnabled(&contracts::RuntimeControls::pauseToggle);
  pause.settingsTitle = [] { return std::string(tr("暂停或继续")); };
  module.commands.push_back(std::move(pause));
  auto softReset = makeCommand("runtime.softReset", fixedTitle(trNoop("软复位")), "Ctrl+F7", [&controller](ShellApi&) { controller.softReset(); });
  softReset.enabled = makeEnabled(&contracts::RuntimeControls::softReset);
  module.commands.push_back(std::move(softReset));
  auto hardReset = makeCommand("runtime.hardReset", fixedTitle(trNoop("硬复位")), "Ctrl+Shift+F7", [&controller](ShellApi&) { controller.hardReset(); });
  hardReset.enabled = makeEnabled(&contracts::RuntimeControls::hardReset);
  module.commands.push_back(std::move(hardReset));
  auto mute = makeCommand("runtime.muteToggle", fixedTitle(trNoop("静音")), "", [&controller](ShellApi&) { controller.toggleMute(); });
  mute.checked = [&controller](const ShellViewState&) { return controller.muted(); };
  module.commands.push_back(std::move(mute));
  auto familyKeyboard = makeCommand("runtime.familyKeyboardToggle", fixedTitle(trNoop("接入 Family BASIC 键盘")), "", [&controller](ShellApi&) { controller.toggleFamilyKeyboard(); });
  familyKeyboard.checked = [&controller](const ShellViewState&) { return controller.familyKeyboard(); };
  module.commands.push_back(std::move(familyKeyboard));
  auto colorSwitch = makeCommand("runtime.colorToggle", fixedTitle(trNoop("彩色显示")), "Ctrl+F12", [&controller](ShellApi&) { controller.toggleColorSwitch(); });
  colorSwitch.enabled = [&controller](const ShellViewState&) { return controller.colorSwitchAvailable(); };
  colorSwitch.checked = [&controller](const ShellViewState&) { return controller.colorSwitchOn(); };
  /* 只在带这个开关的机器（中华学习机）开机时出现，其他机型的菜单里没有这一项，快捷键也不响应。 */
  colorSwitch.visible = [&controller](const ShellViewState&) { return controller.colorSwitchAvailable(); };
  module.commands.push_back(std::move(colorSwitch));
  // 把 Windows 剪贴板里的文字当按键敲进机器；正在输入时再按就是停止
  auto typeClipboard = makeCommand("runtime.typeClipboard", fixedTitle(trNoop("输入剪贴板文字")), "Ctrl+Shift+V", [&controller](ShellApi&) { controller.typeClipboardText(); });
  typeClipboard.enabled = [&controller](const ShellViewState&) { return controller.typingAvailable(); };
  module.commands.push_back(std::move(typeClipboard));
  // 即时存档：1 到 10 号槽各有一个存档命令与一个读档命令（快捷键见 kStateSaveShortcuts），
  // 只在“文件”菜单的两个子菜单里出现，名称随槽里的存档时间变化；
  // 机器没有通电或机型与卡带不支持时置灰，读档命令还要槽里有存档
  const auto slotView = [&controller](int slot) {
    for (const StateSlotView& view : controller.stateSlots()) {
      if (view.slot == slot) return view;
    }
    return StateSlotView{slot, false, 0};
  };
  for (int slot = 1; slot <= kStateSlotCount; ++slot) {
    const std::string number = std::to_string(slot);
    auto save = makeCommand(("runtime.stateSave" + number).c_str(), [slotView, slot] { return stateSlotLabel(slotView(slot)); }, kStateSaveShortcuts[slot - 1], [&controller, slot](ShellApi&) { controller.saveStateSlot(slot); });
    save.settingsTitle = [number] { return trf("存档到 {number} 号槽", {{"number", number}}); };
    save.settingsGroup = kStateGroup;
    save.enabled = [&controller](const ShellViewState&) { return controller.stateAvailable(); };
    module.commands.push_back(std::move(save));
    auto load = makeCommand(("runtime.stateLoad" + number).c_str(), [slotView, slot] { return stateSlotLabel(slotView(slot)); }, kStateLoadShortcuts[slot - 1], [&controller, slot](ShellApi&) { controller.loadStateSlot(slot); });
    load.settingsTitle = [number] { return trf("读取 {number} 号槽", {{"number", number}}); };
    load.settingsGroup = kStateGroup;
    load.enabled = [&controller, slotView, slot](const ShellViewState&) { return controller.stateAvailable() && slotView(slot).used; };
    module.commands.push_back(std::move(load));
  }
  auto saveFile = makeCommand(kStateSaveFileCommand, fixedTitle(trNoop("保存到文件")), "Ctrl+S", [&controller](ShellApi&) { controller.saveStateFile(); });
  saveFile.settingsTitle = [] { return std::string(tr("即时存档保存到文件")); };
  saveFile.settingsGroup = kStateGroup;
  saveFile.enabled = [&controller](const ShellViewState&) { return controller.stateAvailable(); };
  module.commands.push_back(std::move(saveFile));
  auto loadFile = makeCommand(kStateLoadFileCommand, fixedTitle(trNoop("从文件读取")), "", [&controller](ShellApi&) { controller.loadStateFile(); });
  loadFile.settingsTitle = [] { return std::string(tr("即时存档从文件读取")); };
  loadFile.settingsGroup = kStateGroup;
  loadFile.enabled = [&controller](const ShellViewState&) { return controller.stateAvailable(); };
  module.commands.push_back(std::move(loadFile));
  // 按键映射：按下快捷键就按下机器上对应的物理键，松开快捷键就松开；
  // 不在菜单里，在快捷键设置里单独成组；没有默认快捷键，由用户自己设
  // （笔记本缺 Page Up、Page Down、Pause 这些键时用它补上）
  const auto keyMapping = [&controller](const char* id, std::function<std::string()> title, const char* group, int order, const char* key,
                                        std::function<bool(const ShellViewState&)> enabled) {
    auto command = makeCommand(id, std::move(title), "", [&controller, key](ShellApi&) { controller.pressMachineKey(key, true); });
    command.release = [&controller, key](ShellApi&) { controller.pressMachineKey(key, false); };
    command.settingsGroup = group;
    command.settingsOrder = order;
    command.enabled = std::move(enabled);
    return command;
  };
  const auto cecEnabled = [&controller](const ShellViewState&) { return controller.cecComboAvailable(); };
  const auto typingEnabled = [&controller](const ShellViewState&) { return controller.typingAvailable(); };
  // 中华学习机键盘上的四个特殊键：QUIT（Pause）、TEST（F8）、中文（F6）、西文（F7）
  module.commands.push_back(keyMapping("runtime.cecQuit", [] { return std::string("QUIT"); }, kCecKeyGroup, 1, "Pause", cecEnabled));
  module.commands.push_back(keyMapping("runtime.cecTest", [] { return std::string("TEST"); }, kCecKeyGroup, 2, "F8", cecEnabled));
  module.commands.push_back(keyMapping("runtime.cecChinese", fixedTitle(trNoop("中文")), kCecKeyGroup, 3, "F6", cecEnabled));
  module.commands.push_back(keyMapping("runtime.cecWestern", fixedTitle(trNoop("西文")), kCecKeyGroup, 4, "F7", cecEnabled));
  // 中华学习机的真机组合键：按住 TEST 或“西文”键再复位，与四个单键同组
  const auto cecCombo = [&controller](const char* id, const char* title, const char* shortcut, const char* key, int order) {
    auto command = makeCommand(id, fixedTitle(title), shortcut, [&controller, title, key](ShellApi&) { controller.softResetHolding(tr(title), {key}); });
    command.settingsGroup = kCecKeyGroup;
    command.settingsOrder = order;
    command.enabled = [&controller](const ShellViewState&) { return controller.cecComboAvailable(); };
    return command;
  };
  module.commands.push_back(cecCombo("runtime.cecSelfTest", trNoop("Ctrl+复位+TEST（自检）"), "Ctrl+F5", "F8", 5));
  module.commands.push_back(cecCombo("runtime.cecStartCold", trNoop("Ctrl+复位+西文（冷启动）"), "Ctrl+F6", "F7", 6));
  // 翻页键：把 Page Up、Page Down 映射到用户自设的快捷键，机器通电时可用
  module.commands.push_back(keyMapping("runtime.pageUp", [] { return std::string("Page Up"); }, kPageKeyGroup, 1, "PageUp", typingEnabled));
  module.commands.push_back(keyMapping("runtime.pageDown", [] { return std::string("Page Down"); }, kPageKeyGroup, 2, "PageDown", typingEnabled));
  // 释放鼠标：只在捕获鼠标期间有用，不在菜单里；默认按下滚轮键，可以改成双击右键或键盘快捷键
  auto releaseMouse = makeCommand(kRuntimeReleaseMouseCommand, fixedTitle(trNoop("释放鼠标")), shared::kShortcutMiddleClick, [&controller](ShellApi&) { controller.releaseMouse(); });
  releaseMouse.acceptsMouse = true;
  module.commands.push_back(std::move(releaseMouse));

  // “内建机型”的子菜单项（名称固定，不随已选机型变）：顶部是说明块（内置机型与 NES 文件机型的区别），
  // 下面只列扫描到可用 ROM 的机型，按品牌分组，
  // 品牌与首个型号同排，只有一个可见型号的品牌也分组；裕兴前三个与后四个型号分成两行；
  // 已选的打对勾，点一项记住并开机
  ShellMenuItemDefinition machineMenu;
  machineMenu.menu = "machine";
  machineMenu.submenu = contracts::ShellSubmenuDefinition{kMachineSubmenuId, trNoop("内建机型"), [&controller] {
    std::vector<contracts::ShellSubmenuEntry> entries;
    contracts::ShellSubmenuEntry note;
    note.id = "note";
    note.label = tr("内置机型在这里选中即开机；其余学习机需另行准备 NES ROM 文件，把文件拖入窗口或用“文件→打开卡带”打开即开机。");
    note.note = true;
    entries.push_back(std::move(note));
    const std::vector<MachineChoice> choices = machineChoices(controller.machines());
    for (std::size_t first = 0; first < choices.size();) {
      std::size_t last = first + 1;
      while (last < choices.size() && choices[last].brand == choices[first].brand) ++last;
      contracts::ShellSubmenuEntry heading;
      heading.id = "brand." + choices[first].id;
      heading.label = choices[first].brand;
      heading.heading = true;
      heading.separatorBefore = choices[first].separatorBefore;
      entries.push_back(std::move(heading));
      for (std::size_t index = first; index < last; ++index) {
        const MachineChoice& choice = choices[index];
        contracts::ShellSubmenuEntry entry;
        entry.id = choice.id;
        entry.label = choice.model;
        entry.checked = choice.id == controller.selectedMachine();
        entry.chip = true;
        entry.chipBreakBefore = index > first && choice.id == "yuxingc";
        entry.run = [&controller, id = choice.id](ShellApi&) { controller.selectAndBootMachine(id); };
        entries.push_back(std::move(entry));
      }
      first = last;
    }
    return entries;
  }};
  module.menuItems.push_back(std::move(machineMenu));
  module.menuItems.push_back(commandItem("file", "runtime.openCartridge"));
  // “最近打开”的子菜单项：最近打开的卡带，选中即重新打开
  ShellMenuItemDefinition recentMenu;
  recentMenu.menu = "file";
  recentMenu.submenu = contracts::ShellSubmenuDefinition{kRecentSubmenuId, trNoop("最近打开"), [&controller] {
    std::vector<contracts::ShellSubmenuEntry> entries;
    for (const auto& item : controller.recent()) {
      contracts::ShellSubmenuEntry entry;
      entry.id = std::to_string(item.id);
      entry.label = item.name;
      entry.run = [&controller, id = item.id](ShellApi&) { controller.openRecent(id); };
      entries.push_back(std::move(entry));
    }
    // 清单里有卡带时，最下面用分隔线隔开一项“清空最近打开的列表”
    if (!entries.empty()) {
      contracts::ShellSubmenuEntry clear;
      clear.id = "clear";
      clear.label = tr("清空最近打开的列表");
      clear.separatorBefore = true;
      clear.run = [&controller](ShellApi&) { controller.clearRecent(); };
      entries.push_back(std::move(clear));
    }
    return entries;
  }};
  module.menuItems.push_back(std::move(recentMenu));
  module.menuItems.push_back(commandItem("file", "runtime.ejectCartridge"));
  module.menuItems.push_back(commandItem("file", "runtime.exportPackage"));
  // “即时存档”与“读取即时存档”子菜单：10 个槽，分隔线之后是“保存到文件”或“从文件读取”
  const auto stateSubmenu = [](const char* id, const char* title, const char* slotPrefix, const char* fileCommand) {
    ShellMenuItemDefinition item;
    item.menu = "file";
    item.submenu = contracts::ShellSubmenuDefinition{id, title, [slotPrefix, fileCommand] {
      std::vector<contracts::ShellSubmenuEntry> entries;
      for (int slot = 1; slot <= kStateSlotCount; ++slot) {
        contracts::ShellSubmenuEntry entry;
        entry.id = "slot" + std::to_string(slot);
        entry.command = std::string(slotPrefix) + std::to_string(slot);
        entries.push_back(std::move(entry));
      }
      contracts::ShellSubmenuEntry file;
      file.id = "file";
      file.command = fileCommand;
      file.separatorBefore = true;
      entries.push_back(std::move(file));
      return entries;
    }};
    return item;
  };
  auto stateSaveMenu = stateSubmenu(kStateSaveSubmenuId, tr("即时存档"), "runtime.stateSave", kStateSaveFileCommand);
  stateSaveMenu.separatorBefore = true;
  module.menuItems.push_back(std::move(stateSaveMenu));
  module.menuItems.push_back(stateSubmenu(kStateLoadSubmenuId, tr("读取即时存档"), "runtime.stateLoad", kStateLoadFileCommand));
  module.menuItems.push_back(commandItem("machine", "runtime.powerToggle", true));
  module.menuItems.push_back(commandItem("machine", "runtime.pauseToggle"));
  module.menuItems.push_back(commandItem("machine", "runtime.softReset", true));
  module.menuItems.push_back(commandItem("machine", "runtime.hardReset"));
  module.menuItems.push_back(commandItem("machine", "runtime.muteToggle", true));
  module.menuItems.push_back(commandItem("machine", "runtime.familyKeyboardToggle"));
  module.menuItems.push_back(commandItem("machine", "runtime.colorToggle"));
  // “BASIC 版本”子菜单：BS2in1 的 BASIC 版本拨动开关（BS.2A / BS PLUS 单选，当前档位带勾），
  // 只在带这个开关的机器开机时出现；选中后通电时断电重开生效
  ShellMenuItemDefinition basicVersionMenu;
  basicVersionMenu.menu = "machine";
  contracts::ShellSubmenuDefinition basicVersion;
  basicVersion.id = kBasicVersionSubmenuId;
  basicVersion.title = trNoop("BASIC 版本");
  basicVersion.visible = [&controller](const ShellViewState&) { return controller.basicVersionSwitchAvailable(); };
  basicVersion.entries = [&controller] {
    std::vector<contracts::ShellSubmenuEntry> entries;
    const char* labels[] = {"BS.2A", "BS PLUS"};
    for (int version = 0; version <= 1; ++version) {
      contracts::ShellSubmenuEntry entry;
      entry.id = std::to_string(version);
      entry.label = labels[version];
      entry.checked = controller.basicVersion() == version;
      entry.run = [&controller, version](ShellApi&) { controller.setBasicVersion(static_cast<unsigned>(version)); };
      entries.push_back(std::move(entry));
    }
    return entries;
  };
  basicVersionMenu.submenu = std::move(basicVersion);
  module.menuItems.push_back(std::move(basicVersionMenu));
  auto typeClipboardItem = commandItem("machine", "runtime.typeClipboard", true);
  typeClipboardItem.order = contracts::kShellMenuOrderLast;
  module.menuItems.push_back(std::move(typeClipboardItem));

  // 录像与倒带命令没有默认快捷键，在快捷键设置里单独成组；运行面板使用同样的操作。
  const auto playbackCommand = [&module, &controller](const char* id, std::function<std::string()> title, const char* settingsTitle, int order,
                                                      bool contracts::RuntimeControls::*field, std::function<void(RuntimeController&)> action) {
    auto command = makeCommand(id, std::move(title), "", [&controller, action = std::move(action)](ShellApi&) { action(controller); });
    command.enabled = [&controller, field](const ShellViewState&) { return controller.view().controls.*field; };
    command.settingsTitle = [settingsTitle] { return std::string(tr(settingsTitle)); };
    command.settingsGroup = kPlaybackGroup;
    command.settingsOrder = order;
    module.commands.push_back(std::move(command));
  };
  playbackCommand("runtime.movieRecord", [&controller] {
    if (controller.view().movie.mode == "recording") return std::string(tr("停止录制"));
    return std::string(tr("录制"));
  }, trNoop("录制或停止录制"), 0, &contracts::RuntimeControls::movieRecord, [](RuntimeController& current) { current.toggleMovieRecording(); });
  playbackCommand("runtime.moviePlay", [&controller] {
    if (controller.view().movie.mode == "playing") return std::string(tr("停止回放"));
    return std::string(tr("回放"));
  }, trNoop("回放或停止回放"), 1,
                  &contracts::RuntimeControls::moviePlay, [](RuntimeController& current) { current.toggleMoviePlayback(); });
  playbackCommand("runtime.movieSaveFile", fixedTitle(trNoop("保存录像…")), trNoop("保存录像"), 2, &contracts::RuntimeControls::movieSave,
                  [](RuntimeController& current) { current.saveMovie(); });
  playbackCommand("runtime.movieLoadFile", fixedTitle(trNoop("打开录像…")), trNoop("打开录像"), 3, &contracts::RuntimeControls::movieOpen,
                  [](RuntimeController& current) { current.loadMovie(); });
  playbackCommand("runtime.rewind", fixedTitle(trNoop("后退 3 秒")), trNoop("后退 3 秒"), 4, &contracts::RuntimeControls::rewind,
                  [](RuntimeController& current) { current.rewind(); });
  playbackCommand("runtime.stepForward", fixedTitle(trNoop("逐帧运行")), trNoop("逐帧运行"), 5, &contracts::RuntimeControls::step,
                  [](RuntimeController& current) { current.stepForward(); });

  // 系统栏左侧的项：主机型号、ROM 版本、卡带名、mapper 插件；没有信息的项不显示；ROM 版本与 mapper 插件是跟在前一项后面的次要项
  const auto statusItem = [](const char* id, const char* title, std::function<std::optional<std::string>()> text, bool secondary = false) {
    contracts::ShellStatusItemDefinition item;
    item.id = id;
    item.view = [text = std::move(text), title, secondary]() -> std::optional<contracts::ShellStatusItemView> {
      const auto shown = text();
      if (!shown) return std::nullopt;
      return contracts::ShellStatusItemView{*shown, tr(title), contracts::ShellTone::Normal, secondary};
    };
    return item;
  };
  module.statusItems.push_back(statusItem("runtime.host", trNoop("主机型号"), [&controller] { return hostText(controller.status(), controller.selectedMachine()); }));
  module.statusItems.push_back(statusItem("runtime.rom", trNoop("ROM 版本"), [&controller] { return romVersionText(controller.status(), controller.selectedMachine(), controller.machines()); }, true));
  module.statusItems.push_back(statusItem("runtime.cartridge", trNoop("卡带"), [&controller] { return cartridgeText(controller.status()); }));
  module.statusItems.push_back(statusItem("runtime.plugin", trNoop("mapper 插件"), [&controller] { return pluginText(controller.status()); }, true));

  module.fileHandlers.push_back({"runtime.cartridge", {"nes", "enes"}, [&controller](const contracts::DroppedFile& file) { controller.openDroppedCartridge(file.id); }});
  module.attach = [&controller](ShellApi& shell) { return controller.attach(shell); };
  return module;
}

contracts::ShellModule createRuntimeSpeedModule(RuntimeController& controller) {
  contracts::ShellModule module;
  module.name = "speed";

  // “加速”“减速”各走一档，到头时置灰；“原速”回到 1 倍；都登记成命令才能有快捷键，菜单里放在“调速”子菜单的最上面
  auto faster = makeCommand(kSpeedUpCommand, fixedTitle(trNoop("加速")), "Ctrl+=", [&controller](ShellApi&) { controller.speedUp(); });
  faster.enabled = [&controller](const ShellViewState&) { return fasterSpeed(controller.speedPercent()).has_value(); };
  module.commands.push_back(std::move(faster));
  auto slower = makeCommand(kSpeedDownCommand, fixedTitle(trNoop("减速")), "Ctrl+-", [&controller](ShellApi&) { controller.speedDown(); });
  slower.enabled = [&controller](const ShellViewState&) { return slowerSpeed(controller.speedPercent()).has_value(); };
  module.commands.push_back(std::move(slower));
  module.commands.push_back(makeCommand(kSpeedResetCommand, fixedTitle(trNoop("原速")), "Ctrl+0", [&controller](ShellApi&) { controller.setSpeed(shared::kDefaultSpeedPercent); }));

  // “调速”子菜单：加速、减速、原速三条命令，分隔线之后是常用速度档位的单选，
  // 核心报告的速度在档位上就打对勾；选的档位保存在外壳设置里
  ShellMenuItemDefinition speedMenu;
  speedMenu.menu = "settings";
  speedMenu.separatorBefore = true;
  speedMenu.submenu = contracts::ShellSubmenuDefinition{kSpeedSubmenuId, trNoop("调速"), [&controller] {
    std::vector<contracts::ShellSubmenuEntry> entries;
    for (const char* command : {kSpeedUpCommand, kSpeedDownCommand, kSpeedResetCommand}) {
      contracts::ShellSubmenuEntry entry;
      entry.id = command;
      entry.command = command;
      entries.push_back(std::move(entry));
    }
    for (const int percent : kSpeedSteps) {
      contracts::ShellSubmenuEntry entry;
      entry.id = "percent" + std::to_string(percent);
      entry.label = std::to_string(percent) + "%";
      entry.checked = controller.speedIs(percent);
      entry.separatorBefore = percent == kSpeedSteps[0];
      entry.run = [&controller, percent](ShellApi&) { controller.setSpeed(percent); };
      entries.push_back(std::move(entry));
    }
    return entries;
  }};
  module.menuItems.push_back(std::move(speedMenu));

  // “制式”子菜单项：自动、NTSC、PAL、Dendy，当前的打对勾；选中“自动”
  // 时右侧写明实际用的制式；学习机、苹果机型的制式是写死的，
  // 打勾在它自己的制式上，整个子菜单都不能选；选的制式保存在外壳设置里
  ShellMenuItemDefinition regionMenu;
  regionMenu.menu = "settings";
  regionMenu.submenu = contracts::ShellSubmenuDefinition{kRegionSubmenuId, trNoop("制式"), [&controller] {
    std::vector<contracts::ShellSubmenuEntry> entries;
    for (const auto& choice : regionChoices(controller.status())) {
      contracts::ShellSubmenuEntry entry;
      entry.id = choice.id;
      entry.label = choice.label;
      entry.hint = choice.hint;
      entry.disabled = choice.disabled;
      entry.checked = choice.checked;
      entry.run = [&controller, id = choice.id](ShellApi&) { controller.setRegion(id); };
      entries.push_back(std::move(entry));
    }
    return entries;
  }};
  module.menuItems.push_back(std::move(regionMenu));

  // “显示帧率”：勾选项，保存在界面状态里
  ShellCommandDefinition showFps = makeCommand(kShowFpsCommand, fixedTitle(trNoop("显示帧率")), "Ctrl+Shift+F", [&controller](ShellApi&) { controller.toggleShowFps(); });
  showFps.checked = [&controller](const ShellViewState&) { return controller.view().showFps; };
  module.commands.push_back(std::move(showFps));
  module.menuItems.push_back(commandItem("settings", kShowFpsCommand));
  return module;
}

}  // namespace ember::win32::logic
