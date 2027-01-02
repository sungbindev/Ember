/*
 * ------------------------------------------------------------------------
 * 名称：cheats-model.hpp
 * 说明：金手指模块给界面层的模型：对话框里要显示的总开关、
 *       金手指各行、编辑区的内容、内存搜索的状态，
 *       以及用户的操作（启用与停用、添加与编辑、删除、导入导出、搜索）。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-10
 * 备注：文字与可用状态由逻辑层算好，界面只显示；操作的结果与错误用外壳通知给出，模型不显示结果；
 *       只有输入框里内容的格式问题（地址不是十六进制、值超出范围）
 *       由保存与搜索的返回值告诉界面，界面把对应输入框标成错误。
 *       规则见 docs/05-界面.md 第 4.9 节。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace ember::win32::contracts {

/** 数据的读取状态。 */
enum class CheatsLoad {
  /** 正在读取（核心还没有就绪或核心正在重启）。 */
  Loading,
  Ready,
  /** 读取失败，说明在 message 里。 */
  Failed
};

/** 表格里的一行金手指。 */
struct CheatRow {
  int id{0};
  bool enabled{true};
  /** 补丁：只有名称可以改；冻结的值与字节数也可以改。 */
  bool patch{false};
  std::string name;
  /** 种类的文字：冻结、补丁。 */
  std::string kind;
  /** 地址，写成 $XXXX。 */
  std::string address;
  /** 值，十进制加十六进制，如 99 ($63)。 */
  std::string value;
  /** 补丁的比较值，如 $42；没有时为空。 */
  std::string compare;
  /** 金手指码；没有时为空。 */
  std::string code;
  bool operator==(const CheatRow&) const = default;
};

/** 编辑区里填的内容（都是用户输入的文字，由逻辑层检查）。 */
struct CheatDraft {
  /** 添加时的输入方式：true 填金手指码，false 填地址与值。 */
  bool useCode{true};
  std::string code;
  std::string name;
  /** 种类：true 补丁，false 冻结。 */
  bool patch{false};
  /** 地址：十六进制，可带 $ 或 0x。 */
  std::string address;
  /** 值与比较值：十进制，带 $ 或 0x 的是十六进制。 */
  std::string value;
  std::string compare;
  /** 字节数：1、2、4。 */
  int width{1};
  bool operator==(const CheatDraft&) const = default;
};

/** 保存时检查输入的结果：不合格的输入框标成错误。 */
struct CheatDraftCheck {
  bool ok{true};
  bool code{false};
  bool address{false};
  bool value{false};
  bool compare{false};
};

/** 编辑区的状态。 */
struct CheatEditor {
  bool open{false};
  /** 正在编辑的金手指编号；0 表示添加新的。 */
  int editId{0};
  /** 编辑的是补丁：只能改名称。 */
  bool editingPatch{false};
  CheatDraft draft;
  /**
   * 每次由逻辑层换了编辑区的内容（开始添加、开始编辑、从搜索结果添加）加一，界面据此重新填输入框。
   */
  std::uint64_t revision{0};
  bool operator==(const CheatEditor&) const = default;
};

/** 搜索结果里的一个地址。 */
struct CheatMatchRow {
  /** 地址的数值，添加金手指时用。 */
  int address{0};
  /** 地址，写成 $XXXX。 */
  std::string addressText;
  /** 现在的值与上一次的值（十进制）。 */
  std::string value;
  std::string previous;
  bool operator==(const CheatMatchRow&) const = default;
};

/** 搜索的状态。 */
struct CheatSearchView {
  bool started{false};
  /** 这次搜索的字节数与是否有符号。 */
  int width{1};
  bool isSigned{false};
  /** 还剩几个候选地址。 */
  std::int64_t count{0};
  /** 列出的候选地址（最多前 100 个）。 */
  std::vector<CheatMatchRow> matches;
  bool operator==(const CheatSearchView&) const = default;
};

/** 金手指对话框此刻要显示的内容。 */
struct CheatsView {
  CheatsLoad load{CheatsLoad::Loading};
  /** 读取失败的说明。 */
  std::string message;
  /** 有没有主机（装入卡带或整机开机）。 */
  bool available{false};
  /** 主机有没有通电；没有通电时不能添加与搜索。 */
  bool powered{false};
  /** 总开关。 */
  bool enabled{true};
  /** 一个游戏最多几项。 */
  int limit{64};
  std::vector<CheatRow> rows;
  CheatEditor editor;
  CheatSearchView search;
  bool operator==(const CheatsView&) const = default;
};

/** 搜索时填的内容。 */
struct CheatSearchInput {
  int width{1};
  bool isSigned{false};
  /**
   * 比较方式：equal、notEqual、greater、less、changed、
   * unchanged、increased、decreased，开始搜索时还可以是 any。
   */
  std::string compare{"any"};
  /** 要比较的值：十进制，带 $ 或 0x 的是十六进制。 */
  std::string value;
};

/** 搜索时检查输入的结果。 */
struct CheatSearchCheck {
  bool ok{true};
  bool value{false};
};

/** 金手指对话框的模型。 */
class CheatsModel {
 public:
  virtual ~CheatsModel() = default;

  [[nodiscard]] virtual CheatsView view() const = 0;

  /** 总开关（保存在界面状态的 cheatsEnabled，经 cheats.setEnabled 交给核心）。 */
  virtual void setMasterEnabled(bool enabled) = 0;
  /** 启用或停用一项；成功没有通知，失败有。 */
  virtual void setEnabled(int id, bool enabled) = 0;
  /** 删除一项。 */
  virtual void remove(int id) = 0;
  /** 询问确认后删除这个游戏的全部金手指。 */
  virtual void clearAll() = 0;

  /** 打开编辑区，添加一项新的。 */
  virtual void beginAdd() = 0;
  /** 打开编辑区，改选中的一项。 */
  virtual void beginEdit(int id) = 0;
  /** 打开编辑区添加一项，地址与值取自搜索结果的一个地址。 */
  virtual void beginAddFromMatch(int address, int width) = 0;
  virtual void cancelEditor() = 0;
  /**
   * 保存编辑区：先检查输入，不合格时不发请求，返回哪些输入框不合格；
   * 合格时发请求，成功后关闭编辑区，失败用通知给出原因，编辑区保持原样。
   */
  virtual CheatDraftCheck save(const CheatDraft& draft) = 0;

  /** 弹出系统文件窗口导入或导出；结果与错误用通知给出，用户取消时什么都不发生。 */
  virtual void importFile() = 0;
  virtual void exportFile() = 0;

  /** 开始一次内存搜索；输入不合格时不发请求。 */
  virtual CheatSearchCheck searchStart(const CheatSearchInput& input) = 0;
  /** 在现有的候选里再筛一次。 */
  virtual CheatSearchCheck searchFilter(const CheatSearchInput& input) = 0;
  /** 结束搜索，清掉候选。 */
  virtual void searchClose() = 0;

  /** 订阅内容变化；返回取消订阅的函数。 */
  [[nodiscard]] virtual std::function<void()> subscribe(std::function<void()> handler) = 0;
};

}  // namespace ember::win32::contracts
