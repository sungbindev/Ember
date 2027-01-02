/*
 * ------------------------------------------------------------------------
 * 名称：shell-state.hpp
 * 说明：界面状态的类型、默认值与校验：窗口是否始终置顶、
 *       窗口大小、运行速度、画面比例、画面色彩、画面效果、电视效果、画面尺寸、是否显示帧率、
 *       金手指的总开关、媒体库是否开着、上次选择的机型、手动关掉“自动收缩”的底部面板、
 *       用户修改过的快捷键、选的打印机、纸与输出格式、选的制式、上次显示更新记录时的应用版本、媒体库的目录。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-19
 * 备注：规则与文件格式（config/shell-state.json）见 docs/05-界面.md 第 9 节；
 *       读到的内容逐项校验，不合格的项用默认值，不影响其他项；
 *       窗口位置与是否最大化不保存，底部面板是否展开与当前页签也不保存。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "shared/screen/screen-layout.hpp"

namespace ember::win32::shared {

/** 画面尺寸倍数的取值范围。 */
inline constexpr int kMinScreenSize = 1;
inline constexpr int kMaxScreenSize = 5;

/** 运行速度的常用档位（百分比），从慢到快。 */
inline constexpr int kSpeedPercents[] = {10, 25, 50, 75, 100, 200, 300, 400, 500, 600};
inline constexpr int kMinSpeedPercent = 10;
inline constexpr int kDefaultSpeedPercent = 100;
inline constexpr int kMaxSpeedPercent = 600;

/** 是否是界面提供、可以保存的运行速度。 */
[[nodiscard]] inline bool isSpeedPercent(int percent) {
  for (const int candidate : kSpeedPercents) {
    if (candidate == percent) return true;
  }
  return false;
}

/** 窗口宽、高（逻辑像素）的取值范围，超出范围的当作没保存。 */
inline constexpr double kMinWindowExtent = 100;
inline constexpr double kMaxWindowExtent = 16384;

/** 窗口恢复后（非最大化、非全屏）的大小，单位是逻辑像素（设备像素除以界面缩放）。 */
struct WindowSize {
  double width{0};
  double height{0};

  friend bool operator==(const WindowSize&, const WindowSize&) = default;
};

/** 窗口位置（设备像素）的绝对值上限，超出范围的当作没保存；多显示器时坐标可以是负数。 */
inline constexpr int kMaxWindowCoordinate = 100000;

/** 窗口左上角在虚拟屏幕上的位置，单位是设备像素。 */
struct WindowPosition {
  int x{0};
  int y{0};

  friend bool operator==(const WindowPosition&, const WindowPosition&) = default;
};

/** 打印机的两种型号（与核心 media.printerSetModel 的 model 一致）。 */
inline constexpr const char* kNinePinPrinter = "pins9";
inline constexpr const char* kTwentyFourPinPrinter = "pins24";

/** 打印纸的两种选择（与核心 media.printerSetPaper 的 paper 一致）。 */
inline constexpr const char* kNarrowPaper = "narrow";
inline constexpr const char* kWidePaper = "wide";

/** 打印机输出格式的两种选择（与核心 media.printerSetFormat 的 format 一致）。 */
inline constexpr const char* kPngFormat = "png";
inline constexpr const char* kPdfFormat = "pdf";

/** 经典 FC 制式的四种选择（与核心 runtime.setRegion 的 region 一致）。 */
inline constexpr const char* kRegionAuto = "auto";
inline constexpr const char* kRegionNtsc = "ntsc";
inline constexpr const char* kRegionPal = "pal";
inline constexpr const char* kRegionDendy = "dendy";

/** 是不是认得的制式选择。 */
[[nodiscard]] inline bool isRegionSetting(const std::string& value) { return value == kRegionAuto || value == kRegionNtsc || value == kRegionPal || value == kRegionDendy; }

/** 外壳需要保存的选择。 */
struct ShellLayout {
  /** “机器→内建机型”里上次选的机型标识；为空表示没选过。 */
  std::optional<std::string> selectedMachine;
  /** 用户手动关掉“自动收缩”的底部面板标识，没有重复。 */
  std::vector<std::string> autoCollapseOffPanels;
  /** 窗口是否始终置顶，下次启动沿用；没保存过为 false。 */
  bool alwaysOnTop{false};
  /** 画面比例（设置→画面比例），下次启动沿用；没保存过为 8:7。 */
  ScreenAspect screenAspect{kDefaultScreenAspect};
  /** 画面色彩（设置→画面色彩），下次启动沿用；没保存过为彩色。 */
  ScreenColor screenColor{kDefaultScreenColor};
  /** 画面效果（设置→画面效果：像素或平滑），下次启动沿用；没保存过为像素。 */
  ScreenFilter screenFilter{kDefaultScreenFilter};
  /** 电视效果（设置→电视效果），下次启动沿用；没保存过为关。 */
  TvEffect tvEffect{kDefaultTvEffect};
  /**
   * 画面尺寸（设置→画面尺寸）当前选的倍数，1 到 5，只用来给菜单打对勾；
   * 启动时按恢复的窗口大小重新判定（与某个倍数的窗口大小一致才有，否则为空）。
   */
  std::optional<int> screenSize;
  /** 窗口恢复后的大小，退出时记下，下次启动沿用；为空表示没保存过，启动窗口按画面 3 倍。 */
  std::optional<WindowSize> windowSize;
  /** 窗口左上角的位置，退出时记下（最大化、最小化、全屏时不更新），下次启动沿用；为空表示没保存过，启动窗口居中在主显示器的工作区。 */
  std::optional<WindowPosition> windowPosition;
  /** 运行速度（设置→调速）选的档位百分比，下次启动送给核心；没保存过为 100。 */
  int speedPercent{kDefaultSpeedPercent};
  /** 是否在画面右上角显示帧率（设置→显示帧率），下次启动沿用；没保存过为 false。 */
  bool showFps{false};
  /**
   * 金手指的总开关（机器→启用金手指），核心不保存它，
   * 核心就绪时经 cheats.setEnabled 送给核心；没保存过为 true。
   */
  bool cheatsEnabled{true};
  /** “媒体库”对话框是否开着，下次启动沿用（开着就同时打开）；没保存过为 false。 */
  bool fileManagerOpen{false};
  /** “媒体库”对话框的宽度（逻辑像素，不含镜像内容展开时多出的宽度），关闭对话框与退出时记下，下次打开沿用；为空表示没保存过，用登记的默认宽度。 */
  std::optional<double> fileManagerWidth;
  /** 用户修改过的快捷键：命令标识到快捷键文字，空串表示清除；没有修改的命令不在里面。 */
  std::map<std::string, std::string> keybindings;
  /**
   * 系统栏打印机面板里选的打印机：none 不接、pins9 9 针、pins24 24 针，所有机型共用，
   * 启动时送给核心；没保存过为不接。
   */
  std::string printerModel{kNinePinPrinter};
  /**
   * 打印机面板里选的纸：narrow 窄行、
   * wide 宽行（只有 24 针打印机认），启动时送给核心；没保存过为窄行。
   */
  std::string printerPaper{kNarrowPaper};
  /**
   * 打印机面板里选的输出格式：png PNG 图片、pdf PDF 文件，
   * 启动时送给核心；没保存过为 PNG。
   */
  std::string printerFormat{kPngFormat};
  /**
   * PC 通讯电缆共享的电脑目录，启动时送给核心；没保存过为空串（不共享）。
   */
  std::string pcLinkDirectory;
  /**
   * 经典 FC 的制式（设置→制式）选的值：auto、ntsc、pal、dendy，
   * 核心就绪时送给核心；没保存过为 auto。
   */
  std::string regionSetting{kRegionAuto};

  friend bool operator==(const ShellLayout&, const ShellLayout&) = default;
};

/** 需要保存的全部界面状态。 */
struct ShellState {
  ShellLayout layout;
  /** 上次显示更新记录时的应用版本；为空表示没有记录。 */
  std::optional<std::string> releaseNotesVersion;
  /** “媒体库”的目录（用户在系统窗口里选的文件夹的完整路径）；为空表示没有设置。 */
  std::optional<std::string> fileManagerRoot;
};

/**
 * 解析保存的界面状态；内容缺失或损坏时得到默认值，单项不合格时只替换那一项。
 * @param raw 读到的内容。
 */
[[nodiscard]] ShellState parseShellState(const nlohmann::json& raw);

/** 转成要保存的内容。 */
[[nodiscard]] nlohmann::json toJson(const ShellState& state);

}  // namespace ember::win32::shared
