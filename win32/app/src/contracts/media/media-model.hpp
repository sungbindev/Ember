/*
 * ------------------------------------------------------------------------
 * 名称：media-model.hpp
 * 说明：介质模块给界面层的模型：设备面板每一行要显示的文字与各按钮是否可用（软驱、
 *       磁带机）、系统栏打印机面板的内容，
 *       以及用户的操作（载入镜像、取出、写保护、磁带的取出、
 *       播放、录音、停止，打印机的型号、纸、退纸）。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-25
 * 备注：文字与可用状态由逻辑层算好，界面只显示；规则见 docs/05-界面.md 第 4.3 节。
 *       软驱的读写状态与磁道、磁带的位置、打印机的状态随机器运行变化，核心不推送，所以设备面板展开期间由界面定时调用 refresh 读取，收起后不再调用。
 *       磁带的时间轴（声音大小与空白段）不放进 MediaView（它会被频繁比较），由 timelineView 单独给出，只在时间轴弹层打开时读取。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace ember::win32::contracts {

/** 设备面板里软驱的一行。 */
struct MediaFloppyRow {
  /** 驱动器编号，从 0 开始。 */
  int drive{0};
  /** 行首的名称，如“软驱 A”。 */
  std::string label;
  /** 盘片：镜像文件名，有未保存的修改时带注明；没有盘片时是“空”。 */
  std::string disk;
  /** 状态文字：无盘片、空闲、读写中（带磁道）。 */
  std::string state;
  /** 盘片是否写保护（写保护按钮的按下态）。 */
  bool writeProtected{false};
  bool canWriteProtect{false};
  bool canInsert{false};
  bool canEject{false};
  bool operator==(const MediaFloppyRow&) const = default;
};

/** 设备面板里磁带机的一行。 */
struct MediaTapeRow {
  /** 磁带：声音文件名；没有磁带时是“空”。 */
  std::string disk;
  /** 位置：“当前 / 总时长”，总时长不知道时只写当前位置，没有磁带时是破折号。 */
  std::string position;
  /** 状态文字：无磁带、已停止、播放中、录音中。 */
  std::string state;
  bool canEject{false};
  bool canPlay{false};
  bool canRecord{false};
  bool canStop{false};
  /** 位置列是否可点击打开时间轴：里面有磁带且不在录音（录音时不能定位）；接入物理设备时不可点。 */
  bool canOpenTimeline{false};
  /** 磁带机接入了物理设备时的说明，四个按钮置灰时显示在它们的悬停提示里；没有接入物理设备时为空。 */
  std::string physicalTip;
  bool operator==(const MediaTapeRow&) const = default;
};

/** 时间轴上的一段空白（秒）。 */
struct MediaTimelineBlank {
  double start{0};
  double end{0};
  bool operator==(const MediaTimelineBlank&) const = default;
};

/** 磁带时间轴弹层此刻要显示的内容。 */
struct MediaTimelineView {
  /** 有磁带且可以定位：为 false 时弹层应关闭。 */
  bool available{false};
  /** 总时长与当前位置（秒）。 */
  double duration{0};
  double position{0};
  /** 轨道中间的说明：分析中带进度、分析失败；分析完成时为空。 */
  std::string notice;
  /** 分析完成时为 true；包络与空白段只在这时有效。 */
  bool ready{false};
  /** 分析的磁带序号：变了说明换了磁带，弹层要重新设置包络。 */
  std::int64_t serial{0};
  /** 包络：每 step 秒一项，0 到 100。 */
  std::vector<std::uint8_t> peaks;
  double step{0};
  std::vector<MediaTimelineBlank> blanks;
};

/** 一张可以插进扩展槽的卡。 */
struct MediaSlotCard {
  /** 种类：builtin 是内置卡，rom 是卡目录里的 ROM 卡。 */
  std::string kind;
  /** 内置卡的标识；ROM 卡为 rom。 */
  std::string card;
  /** 界面上显示的卡名：内置卡是卡的名称，ROM 卡是文件名。 */
  std::string name;
  bool operator==(const MediaSlotCard&) const = default;
};

/** 设备面板里的一个扩展槽。 */
struct MediaSlotRow {
  /** 槽号，从 1 起。 */
  int slot{0};
  /** 核心给的槽显示名（如“扩展芯片”）；为空时显示“槽 n”。 */
  std::string name;
  /** 槽里插着的卡；空槽没有值。 */
  std::optional<MediaSlotCard> card;
  /** 能插进这个槽的卡：内置卡在前，ROM 卡按文件名排序。 */
  std::vector<MediaSlotCard> choices;
  /** 这个槽是否接受 ROM 卡：菜单里的“导入卡 ROM”是否可用。 */
  bool acceptsRomCards{false};
  /** 槽的名称：核心的显示名，没有时是“槽 1”一类。 */
  std::string label;
  /** 显示的卡名：插着的卡的名称，空槽是“空”。 */
  std::string cardText;
  bool operator==(const MediaSlotRow&) const = default;
};

/** 设备面板的扩展槽行：当前主机的全部扩展槽；没有槽时这一行不显示。 */
struct MediaExpansionRow {
  /** 扩展槽，按槽号排序；没有主机或没有槽时为空。 */
  std::vector<MediaSlotRow> slots;
  /** 当前机型是否接有软驱 A；还不知道机型时为 false（软驱 A 行不显示）。 */
  bool firstFloppy{false};
  /** 当前机型是否接有软驱 B；还不知道机型时为 false（软驱 B 行不显示）。 */
  bool secondFloppy{false};
  bool operator==(const MediaExpansionRow&) const = default;
};

/** 系统栏打印机面板此刻要显示的内容。 */
struct MediaPrinterView {
  /** 用户选的打印机：pins9 9 针、pins24 24 针。 */
  std::string model;
  /** 用户选的输出格式：png PNG 图片、pdf PDF 文件。 */
  std::string format;
  /** 用户选的是宽行纸。 */
  bool wide{false};
  /** 宽行纸的开关是否可用：只有 24 针打印机认宽行纸。 */
  bool canChooseWide{false};
  /** 状态文字：未接、空闲、打印中、停在撕纸位置、打印完成。 */
  std::string state;
  /** 已输出的页数，如“已输出 3 页”；还没有输出过时是“还没有输出”。 */
  std::string pages;
  /** 最近一页的文件名，如“最近一页：printer-20261204-153012.png”；还没有时是“最近一页：—”。 */
  std::string lastFile;
  /** 退纸按钮是否可用：纸上有内容。 */
  bool canEject{false};
  bool operator==(const MediaPrinterView&) const = default;
};

/** 一个端口上能接的设备。 */
struct MediaPortChoice {
  /** 设备名：joypad、mouse、printer、modem、none。 */
  std::string device;
  /** 界面上显示的设备名。 */
  std::string name;
  bool operator==(const MediaPortChoice&) const = default;
};

/** 设备面板里的一个端口（手柄口 1、2、并口、串口）。 */
struct MediaPortRow {
  /** 端口名：pad1、pad2、parallel、serial。 */
  std::string port;
  /** 现在接着的设备。 */
  std::string device;
  /** 能接的设备，第一项是默认接法；只有一项时不能换。 */
  std::vector<MediaPortChoice> choices;
  /** 被哪个端口上的设备占用；没有被占用时为空。 */
  std::string occupiedBy;
  /** 端口的名称，如“手柄口 1”。 */
  std::string label;
  /** 显示的设备名：接着的设备，被占用时是“被打印机占用”。 */
  std::string deviceText;
  /** 点开菜单换设备是否可用：有这个端口、不被占用、能接的设备不止一种。 */
  bool canChange{false};
  bool operator==(const MediaPortRow&) const = default;
};

/** 设备面板的端口行：只列当前机型有的端口；还不知道机型时为空，这一行不显示。 */
struct MediaPortsRow {
  std::vector<MediaPortRow> ports;
  bool operator==(const MediaPortsRow&) const = default;
};

/** 设备面板此刻要显示的内容：只列当前机型支持的设备行（软驱按机型的软驱配置，端口与扩展槽按机型有的端口与槽）；磁带机对所有机型一直有一行。 */
struct MediaView {
  std::vector<MediaFloppyRow> floppies;
  MediaTapeRow tape;
  /** 打印机（系统栏的打印机项与它的弹出面板用）。 */
  MediaPrinterView printer;
  MediaPortsRow ports;
  MediaExpansionRow expansion;
  /** PC 通讯电缆共享的电脑目录，没设置过为空串；并口菜单里显示。 */
  std::string pcLinkDirectory;
  bool operator==(const MediaView&) const = default;
};

/** 介质模块的模型。 */
class MediaModel {
 public:
  virtual ~MediaModel() = default;

  [[nodiscard]] virtual MediaView view() const = 0;

  /** 弹出系统文件选择窗口，把选定的镜像载入软驱；用户取消时什么都不发生。 */
  virtual void insertFloppy(int drive) = 0;
  /** 取出软驱里的盘片；有尚未写回的修改时核心先写回镜像文件，写回失败则不取出。 */
  virtual void ejectFloppy(int drive) = 0;
  /** 设置或取消盘片的写保护。 */
  virtual void setWriteProtected(int drive, bool writeProtected) = 0;
  /** 取出磁带；播放或录音时先停止。 */
  virtual void ejectTape() = 0;
  /** 播放：里面有磁带就直接播放；没有磁带时先弹出系统文件选择窗口选磁带，载入后立即开始播放。 */
  virtual void playTape() = 0;
  /** 弹出系统的保存文件窗口，选定文件后开始录音；用户取消时什么都不发生。 */
  virtual void recordTape() = 0;
  /** 停止播放或录音。 */
  virtual void stopTape() = 0;
  /** 把磁带定位到某个位置（秒）；停止与播放时都可以，录音时不能。 */
  virtual void seekTape(double seconds) = 0;
  /** 把一张卡插进当前主机的一个槽（内置卡，或卡目录里的 ROM 卡），槽里原来的卡被取下；正在运行这个机型时接着重新开机生效。 */
  virtual void insertCard(int slot, const MediaSlotCard& card) = 0;
  /** 弹出系统文件选择窗口（只显示 .rom），把选定的文件复制进当前主机的卡目录并插进这个槽；用户取消时什么都不发生。 */
  virtual void chooseCardRom(int slot) = 0;
  /** 卸载当前主机一个槽里的卡（卡文件保留在卡目录里）；正在运行这个机型时接着重新开机生效。 */
  virtual void removeCard(int slot) = 0;
  /** 把当前主机的一个端口换成另一种设备（设备名见 MediaPortChoice），立即生效，不重新开机。 */
  virtual void setPortDevice(const std::string& port, const std::string& device) = 0;
  /** 选 PC 通讯电缆共享的电脑目录：弹目录选择窗口，选定后记住目录、把并口换成 PC 通讯电缆；取消时什么都不发生。 */
  virtual void choosePcLinkDirectory() = 0;
  /** 磁带时间轴弹层此刻要显示的内容。 */
  [[nodiscard]] virtual MediaTimelineView timelineView() const = 0;
  /** 选打印机（pins9、pins24）：保存到界面状态并告诉核心，立即生效。 */
  virtual void setPrinterModel(const std::string& model) = 0;
  /** 选宽行或窄行纸：保存到界面状态并告诉核心，从下一张纸起生效。 */
  virtual void setPrinterWide(bool wide) = 0;
  /** 选输出格式（png、pdf）：保存到界面状态并告诉核心，从新的一页起生效。 */
  virtual void setPrinterFormat(const std::string& format) = 0;
  /** 退纸：输出纸上的全部内容，之后的打印从新的一张纸开始。 */
  virtual void ejectPaper() = 0;
  /** 用文件管理器打开打印输出文件的保存目录。 */
  virtual void openPrinterDirectory() = 0;

  /** 重新读取软驱、磁带机与打印机的状态（设备面板展开期间定时调用）。 */
  virtual void refresh() = 0;
  /** 订阅内容变化；返回取消订阅的函数。 */
  [[nodiscard]] virtual std::function<void()> subscribe(std::function<void()> handler) = 0;
};

}  // namespace ember::win32::contracts
