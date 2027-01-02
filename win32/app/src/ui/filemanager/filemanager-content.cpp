/*
 * ------------------------------------------------------------------------
 * 名称：filemanager-content.cpp
 * 说明：“媒体库”对话框内容的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-25
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "ui/filemanager/filemanager-content.hpp"

#include <algorithm>

#include "win32/ui/button.hpp"
#include "win32/ui/context-menu.hpp"
#include "win32/ui/facts.hpp"
#include "win32/ui/file-table.hpp"
#include "win32/ui/hint-bubble.hpp"
#include "win32/ui/label.hpp"
#include "win32/ui/layout.hpp"
#include "win32/ui/scroll-area.hpp"
#include "win32/ui/split-view.hpp"
#include "win32/ui/state.hpp"
#include "win32/ui/tree.hpp"
#include "shared/i18n/i18n.hpp"

namespace ember::win32::ui {

using ::ember::i18n::tr;

using ::ember::i18n::trNoop;

namespace {

using namespace ::win32::ui;

/** 用户可见的文字。 */
constexpr const char* kRootNone = trNoop("未选择目录");
constexpr const char* kChooseRoot = trNoop("选择目录");
constexpr const char* kChangeRoot = trNoop("更改目录");
constexpr const char* kExplorerTitle = trNoop("资源管理器");
constexpr const char* kCollapseTip = trNoop("折叠一级");
constexpr const char* kShowImageTip = trNoop("显示文件内容");
constexpr const char* kHideImageTip = trNoop("隐藏文件内容");
constexpr const char* kNoRootNotice = trNoop("还没有选择目录。点上方的“选择目录”，选一个放文件的文件夹，里面的磁盘镜像、卡带、声音和图片会列在这里。");
constexpr const char* kUnavailableNotice = trNoop("目录不存在或无法读取，请点上方的“更改目录”重新选择。");
constexpr const char* kEmptyTreeNotice = trNoop("目录里是空的。右键点这里可以新建文件夹或空白镜像。");
constexpr const char* kLoadingNotice = trNoop("正在读取…");
constexpr const char* kNoImageNotice = trNoop("从左边选一个文件，这里会显示它的内容。");
constexpr const char* kEmptyFolder = trNoop("这个文件夹是空的");
constexpr const char* kColumnName = trNoop("名称");
constexpr const char* kColumnType = trNoop("类型");
constexpr const char* kColumnSize = trNoop("大小");
constexpr const char* kColumnModified = trNoop("修改时间");
constexpr const char* kParentName = "..";
/** 这个文件系统没有的字段（如 DOS 3.3 没有修改时间、文件夹没有大小）显示的占位文字。 */
constexpr const char* kNoValue = "-";

constexpr const char* kMenuNewImage = trNoop("新建空白镜像");
/** 载入镜像的软驱编号：0 是软驱 A，1 是软驱 B。 */
constexpr int kDriveA = 0;
constexpr int kDriveB = 1;
constexpr const char* kMenuLoad = trNoop("载入软驱 A");
constexpr const char* kMenuLoadB = trNoop("载入软驱 B");
constexpr const char* kMenuRunCartridge = trNoop("运行卡带");
constexpr const char* kMenuLoadTape = trNoop("载入磁带");
constexpr const char* kMenuPreview = trNoop("预览");
constexpr const char* kMenuReveal = trNoop("在文件资源管理器中显示");
constexpr const char* kMenuOpen = trNoop("打开");
constexpr const char* kMenuRename = trNoop("重命名");
constexpr const char* kMenuCut = trNoop("剪切");
constexpr const char* kMenuCopy = trNoop("复制");
constexpr const char* kMenuCopyPath = trNoop("复制路径");
constexpr const char* kMenuPaste = trNoop("粘贴");
constexpr const char* kMenuDelete = trNoop("删除");
constexpr const char* kMenuNewFolder = trNoop("新建文件夹");
constexpr const char* kMenuUndo = trNoop("撤销");

constexpr const char* kHintReadOnly = trNoop("这个镜像现在不能修改");
constexpr const char* kHintNothingToUndo = trNoop("没有可以撤销的操作");
constexpr const char* kHintNoFolders = trNoop(" 磁盘没有文件夹，不能新建文件夹");

/** “上一级”那一行的标识：条目名里不会有 /，不会重名。 */
constexpr const char* kParentRowId = "/..";

/** 命令标识（右键菜单项的标识）。 */
constexpr const char* kCommandLoad = "load";
constexpr const char* kCommandLoadB = "loadB";
constexpr const char* kCommandRunCartridge = "runCartridge";
constexpr const char* kCommandLoadTape = "loadTape";
constexpr const char* kCommandPreview = "preview";
constexpr const char* kCommandReveal = "reveal";
constexpr const char* kCommandNewPrefix = "new:";
constexpr const char* kCommandOpen = "open";
constexpr const char* kCommandRename = "rename";
constexpr const char* kCommandCut = "cut";
constexpr const char* kCommandCopy = "copy";
constexpr const char* kCommandCopyPath = "copyPath";
constexpr const char* kCommandPaste = "paste";
constexpr const char* kCommandDelete = "delete";
constexpr const char* kCommandNewFolder = "newfolder";
constexpr const char* kCommandUndo = "undo";

/** 虚拟键码。 */
constexpr int kKeyBack = 0x08;
constexpr int kKeyDelete = 0x2E;
constexpr int kKeyF2 = 0x71;
constexpr int kKeyC = 0x43;
constexpr int kKeyV = 0x56;
constexpr int kKeyX = 0x58;
constexpr int kKeyZ = 0x5A;

/** 资源管理器上方标题行的高度、内边距与标题文字。 */
constexpr double kHeaderRowHeight = 28.0;
constexpr double kHeaderPadding = 10.0;
constexpr double kButtonsPadding = 6.0;
constexpr double kButtonGap = 2.0;
constexpr double kTitleFontSize = 12.0;
constexpr int kTitleFontWeight = 600;
/** 标题首字笔画左边的字面空隙，对齐展开箭头时要扣掉。 */
constexpr double kTitleBearing = 1.0;
/** 资源管理器的初始宽度、最小宽度与最大宽度，以及镜像内容的最小宽度（展开时窗口增加的宽度也是它）。 */
constexpr double kSideWidth = 260.0;
constexpr double kSideMinWidth = 260.0;
constexpr double kSideMaxWidth = 640.0;
constexpr double kImagePaneMinWidth = 300.0;
/** 文件列表里名称列的初始宽度（最后一列占满剩余）。 */
constexpr double kNameColumnWidth = 200.0;
/** 说明块离窗格边缘的距离。 */
constexpr double kNoticeMargin = 8.0;

/** 不拦截鼠标的说明块（盖在树或列表的空白处，右键仍然交给下面的控件）。 */
class Notice final : public State {
 public:
  [[nodiscard]] Widget* hitTest(Point /*point*/) override { return nullptr; }
};

/** 右边的窗格：放在滚动区域里的文件列表（表头固定显示，没选镜像时表头下面是提示）或卡带属性清单，失败时在上方盖一块说明。 */
class MainPane final : public Widget {
 public:
  MainPane() {
    auto scroll = std::make_unique<ScrollArea>();
    scroll->setHorizontalScroll(true);
    auto table = std::make_unique<FileTable>();
    table_ = table.get();
    scroll->setContent(std::move(table));
    scroll_ = static_cast<ScrollArea*>(addChild(std::move(scroll)));
    factsScroll_ = static_cast<ScrollArea*>(addChild(std::make_unique<ScrollArea>()));
    factsScroll_->setVisible(false);
    notice_ = static_cast<Notice*>(addChild(std::make_unique<Notice>()));
    notice_->setVisible(false);
  }

  [[nodiscard]] ScrollArea* scroll() const { return scroll_; }
  [[nodiscard]] ScrollArea* factsScroll() const { return factsScroll_; }
  [[nodiscard]] FileTable* table() const { return table_; }
  [[nodiscard]] State* notice() const { return notice_; }

  [[nodiscard]] Size measure(Size available) override { return available; }

  void arrange(const Rect& bounds) override {
    setBounds(bounds);
    const Rect listArea = bounds;
    scroll_->arrange(listArea);
    factsScroll_->arrange(listArea);
    if (notice_->visible()) {
      const double width = std::max(0.0, listArea.width - 2 * kNoticeMargin);
      notice_->arrange(Rect{listArea.x + kNoticeMargin, listArea.y + kNoticeMargin, width, notice_->measure(Size{width, 0}).height});
    }
  }

 private:
  ScrollArea* scroll_{nullptr};
  ScrollArea* factsScroll_{nullptr};
  FileTable* table_{nullptr};
  Notice* notice_{nullptr};
};

/** 左边的资源管理器：最上面是标题行（标题与“选择/更改目录”“折叠一级”“显示/隐藏镜像内容”三个图标按钮），下面是放在滚动区域里的树；树没有内容时在它上方盖一块说明。 */
class ExplorerPane final : public Widget {
 public:
  ExplorerPane() {
    auto title = std::make_unique<Label>();
    title->setText(tr(kExplorerTitle));
    title->setWrap(false);
    title->setFontSize(kTitleFontSize);
    title->setFontWeight(kTitleFontWeight);
    title_ = static_cast<Label*>(addChild(std::move(title)));
    change_ = addIconButton(IconId::FolderOpen, tr(kChooseRoot));
    collapse_ = addIconButton(IconId::SquareMinus, tr(kCollapseTip));
    pane_ = addIconButton(IconId::LayoutSidebarRightExpand, tr(kShowImageTip));
    auto scroll = std::make_unique<ScrollArea>();
    scroll->setHorizontalScroll(true);
    auto tree = std::make_unique<Tree>();
    tree_ = tree.get();
    scroll->setContent(std::move(tree));
    scroll_ = static_cast<ScrollArea*>(addChild(std::move(scroll)));
    notice_ = static_cast<Notice*>(addChild(std::make_unique<Notice>()));
    notice_->setVisible(false);
  }

  [[nodiscard]] Button* collapse() const { return collapse_; }
  [[nodiscard]] Button* pane() const { return pane_; }
  [[nodiscard]] Button* change() const { return change_; }
  [[nodiscard]] Tree* tree() const { return tree_; }
  [[nodiscard]] State* notice() const { return notice_; }
  [[nodiscard]] ScrollArea* scroll() const { return scroll_; }

  [[nodiscard]] Size measure(Size available) override { return available; }

  void arrange(const Rect& bounds) override {
    setBounds(bounds);
    // 标题行：按钮靠右（显示镜像内容的按钮在最右，往左依次是折叠按钮、选择目录按钮），标题靠左
    double right = bounds.right() - kButtonsPadding;
    for (Button* button : {pane_, collapse_, change_}) {
      const Size size = button->measure(Size{});
      right -= size.width;
      button->arrange(Rect{right, bounds.y + (kHeaderRowHeight - size.height) / 2.0, size.width, size.height});
      right -= kButtonGap;
    }
    // 标题与树第一层的展开箭头左对齐
    const double titleLeft = bounds.x + Tree::arrowLeftInset() - kTitleBearing;
    const double titleWidth = std::max(0.0, right - titleLeft);
    const double titleHeight = title_->measure(Size{titleWidth, 0}).height;
    title_->arrange(Rect{titleLeft, bounds.y + (kHeaderRowHeight - titleHeight) / 2.0, titleWidth, titleHeight});
    const Rect treeArea{bounds.x, bounds.y + kHeaderRowHeight, bounds.width, std::max(0.0, bounds.height - kHeaderRowHeight)};
    scroll_->arrange(treeArea);
    if (notice_->visible()) {
      const double width = std::max(0.0, treeArea.width - 2 * kNoticeMargin);
      notice_->arrange(Rect{treeArea.x + kNoticeMargin, treeArea.y + kNoticeMargin, width, notice_->measure(Size{width, 0}).height});
    }
  }

 private:
  /** 标题行上只有图标的按钮：名称在悬停提示里。 */
  Button* addIconButton(IconId icon, const char* tip) {
    auto button = std::make_unique<Button>(tip);
    button->setVariant(ButtonVariant::Ghost);
    button->setIconOnly(true);
    button->setCompact(true);
    button->setIcon(icon);
    button->setTooltip(tip);
    return static_cast<Button*>(addChild(std::move(button)));
  }

  Label* title_{nullptr};
  Button* collapse_{nullptr};
  Button* pane_{nullptr};
  Button* change_{nullptr};
  ScrollArea* scroll_{nullptr};
  Tree* tree_{nullptr};
  Notice* notice_{nullptr};
};

/** 路径里的 / 个数，即这个节点在树里的层级。 */
int depthOf(const std::string& path) { return static_cast<int>(std::count(path.begin(), path.end(), '/')); }

std::string lowered(std::string text) {
  for (char& c : text) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  return text;
}

/** 树里一个节点的图标。 */
IconId nodeIcon(const contracts::DiskTreeNode& node) {
  if (node.directory) return IconId::Folder;
  if (node.kind == contracts::kKindUnsupported) return IconId::FileUnknown;
  if (node.kind == contracts::kKindCartridge) return IconId::PlayOne;
  if (node.kind == contracts::kKindAudio) return IconId::DeviceAudioTape;
  if (node.kind == contracts::kKindPicture) return IconId::Photo;
  return IconId::DeviceFloppy;
}

/** 文件列表里一行的图标：文件夹，或按类型文字（扩展名、类型名）分的几类。 */
IconId entryIcon(const contracts::DiskEntryRow& entry) {
  if (entry.directory) return IconId::Folder;
  const std::string type = lowered(entry.type);
  const auto in = [&type](std::initializer_list<const char*> names) { return std::any_of(names.begin(), names.end(), [&type](const char* name) { return type == name; }); };
  if (in({"txt", "text", "t", "doc", "md", "log", "ini", "cfg"})) return IconId::FileText;
  if (in({"bas", "a", "i", "int", "asm", "s", "c", "h", "inc", "src", "bat", "cmd"})) return IconId::FileCode;
  if (in({"exe", "com", "sys", "bin", "b", "obj", "dll", "rel", "r", "ovl", "drv"})) return IconId::Binary;
  if (in({"bmp", "gif", "jpg", "png", "pcx", "pic", "pac", "shr"})) return IconId::Photo;
  if (in({"nes", "enes"})) return IconId::PlayOne;
  if (in({"m4a", "mp3", "wav", "aac", "flac", "ogg", "opus", "mp4", "mka"})) return IconId::DeviceAudioTape;
  if (in({"zip", "arc", "lzh", "sit"})) return IconId::FileZip;
  return IconId::File;
}

MenuItem menuItem(const char* id, const char* label, bool disabled = false, const char* shortcut = "", std::optional<IconId> icon = std::nullopt, bool separatorBefore = false) {
  MenuItem item;
  item.id = id;
  item.label = label;
  item.disabled = disabled;
  item.shortcut = shortcut;
  item.icon = icon;
  item.separatorBefore = separatorBefore;
  return item;
}

/** 目录里相对路径（用 / 分隔）对应的 Windows 完整路径。 */
std::string windowsPath(std::string root, const std::string& relative) {
  while (!root.empty() && (root.back() == '/' || root.back() == '\\')) root.pop_back();
  std::string full = root + "/" + relative;
  std::replace(full.begin(), full.end(), '/', '\\');
  return full;
}

/** 一个文件按种类能做的事：软盘载入软驱 A 或 B、卡带运行、音频载入磁带、图片预览。 */
std::vector<MenuItem> fileActionItems(const std::string& kind) {
  std::vector<MenuItem> items;
  if (kind == contracts::kKindFloppy) {
    items.push_back(menuItem(kCommandLoad, tr(kMenuLoad), false, "", IconId::DeviceFloppy));
    items.push_back(menuItem(kCommandLoadB, tr(kMenuLoadB), false, "", IconId::DeviceFloppy));
  }
  else if (kind == contracts::kKindCartridge) items.push_back(menuItem(kCommandRunCartridge, tr(kMenuRunCartridge), false, "", IconId::PlayerPlay));
  else if (kind == contracts::kKindAudio) items.push_back(menuItem(kCommandLoadTape, tr(kMenuLoadTape), false, "", IconId::DeviceAudioTape));
  else if (kind == contracts::kKindPicture) items.push_back(menuItem(kCommandPreview, tr(kMenuPreview), false, "", IconId::Eye));
  return items;
}

/** 执行文件种类相关的菜单命令（path 是文件的相对路径）；不是这类命令时返回 false。 */
bool runFileAction(contracts::FileManagerModel& model, const std::string& command, const std::string& path) {
  if (command == kCommandLoad) model.loadIntoDrive(path, kDriveA);
  else if (command == kCommandLoadB) model.loadIntoDrive(path, kDriveB);
  else if (command == kCommandRunCartridge) model.runCartridge(path);
  else if (command == kCommandLoadTape) model.loadTape(path);
  else if (command == kCommandPreview) model.openFile(path);
  else if (command == kCommandReveal) model.reveal(path);
  else return false;
  return true;
}

}  // namespace

FileManagerContent::FileManagerContent(contracts::FileManagerModel& model, contracts::FileManagerDragHost& dragHost) : model_(model), dragHost_(dragHost) {
  auto split = std::make_unique<SplitView>();
  auto explorer = std::make_unique<ExplorerPane>();
  rootButton_ = explorer->change();
  rootButton_->setOnClick([this] { model_.chooseRoot(); });
  collapseButton_ = explorer->collapse();
  collapseButton_->setOnClick([this] { tree_->collapseDeepestLevel(); });
  paneButton_ = explorer->pane();
  paneButton_->setOnClick([this] { toggleImagePane(); });
  treeNotice_ = explorer->notice();
  treeScroll_ = explorer->scroll();
  tree_ = explorer->tree();
  tree_->setDefaultExpanded(false);
  tree_->setToggleOnClick(true);
  tree_->setSelectOnMove(true);
  tree_->setOnSelect([this](const std::string& id) {
    const contracts::DiskTreeNode* node = findNode(id);
    if (node == nullptr) return;
    treeSelected_ = id;
    // 只有选中镜像时右边才显示它的内容；选中文件夹时右边收起内容（模型里仍记着上一个镜像）
    if (!node->directory) model_.selectImage(id);
    refresh();
  });
  tree_->setOnClearSelection([this] {
    treeSelected_.clear();
    refresh();
  });
  tree_->setOnRename([this](const std::string& id, const std::string& name) { model_.renameItem(id, name); });
  tree_->setOnExpand([this](const std::string& id) { model_.expandFolder(id); });
  tree_->setOnKey([this](const KeyEvent& event) { return handleTreeKey(event); });
  tree_->setOnDragStart([this](const std::string& id) { startPathDrag(id); });
  tree_->setOnContextMenu([this](const std::string& id, Point position) { showTreeMenu(id, position); });
  split->setSide(std::move(explorer));
  split->setSideFit(true);
  split->setSideWidth(kSideWidth);
  split->setSideWidthRange(kSideMinWidth, kSideMaxWidth);
  auto pane = std::make_unique<MainPane>();
  listScroll_ = pane->scroll();
  factsScroll_ = pane->factsScroll();
  table_ = pane->table();
  listNotice_ = pane->notice();
  split->setMain(std::move(pane));
  // 默认只显示资源管理器，镜像内容由标题行上的按钮展开
  split->setMainVisible(false);
  split->setDividerReserved(true);
  split_ = static_cast<SplitView*>(addChild(std::move(split)));
  menu_ = static_cast<ContextMenu*>(addChild(std::make_unique<ContextMenu>()));


  table_->setOnActivate([this](const std::string& id) {
    if (id == kParentRowId) {
      model_.goUp();
      return;
    }
    const auto found = std::find_if(imageView_.entries.begin(), imageView_.entries.end(), [&id](const contracts::DiskEntryRow& row) { return row.name == id; });
    if (found != imageView_.entries.end() && found->directory) model_.openFolder(id);
  });
  table_->setOnContextMenu([this](const std::vector<std::string>& ids, Point position) { showListMenu(ids, position, false); });
  table_->setOnKey([this](const KeyEvent& event) { return handleListKey(event); });
  table_->setOnRename([this](const std::string& id, const std::string& name) { model_.rename(id, name); });
  table_->setOnDragStart([this](const std::vector<std::string>& ids) { startDrag(ids); });
  table_->setEmptyText(tr(kEmptyFolder));

  refresh();
  unsubscribe_ = model_.subscribe([this] { refresh(); });
}

FileManagerContent::~FileManagerContent() {
  *alive_ = false;
  if (unsubscribe_) unsubscribe_();
}

void FileManagerContent::arrange(const Rect& bounds) {
  setBounds(bounds);
  // 镜像内容展开时，资源管理器的宽度不能挤得镜像内容低于最小宽度
  double sideMaximum = kSideMaxWidth;
  if (imagePaneShown_) {
    const double gap = split_->sideExtent() - split_->sideWidth();
    sideMaximum = std::clamp(bounds.width - kImagePaneMinWidth - gap, kSideMinWidth, kSideMaxWidth);
  }
  split_->setSideWidthRange(kSideMinWidth, sideMaximum);
  split_->arrange(bounds);
}

Size FileManagerContent::minimumSize() {
  // 只显示资源管理器时窗口最窄是它的最小宽度；展开镜像内容后要再放得下它
  const double width = imagePaneShown_ ? split_->sideExtent() + kImagePaneMinWidth : kSideMinWidth;
  return Size{width, 0};
}

void FileManagerContent::toggleImagePane() {
  if (imagePaneShown_) {
    // 窗口缩回去：去掉镜像内容占的宽度
    const double extent = split_->bounds().width - split_->sideWidth();
    imagePaneShown_ = false;
    split_->setMainVisible(false);
    if (onResizeWindow_) onResizeWindow_(-extent);
  } else {
    // 窗口变宽：资源管理器保持现在的宽度，右边多出来的是镜像内容，宽度就是它的最小宽度（再加上分隔的空隙）
    const double current = split_->bounds().width;
    const bool resized = onResizeWindow_ && onResizeWindow_(kImagePaneMinWidth + split_->sideExtent() - split_->sideWidth());
    imagePaneShown_ = true;
    split_->setSideWidth(resized ? current : kSideWidth);
    split_->setMainVisible(true);
  }
  paneButton_->setIcon(imagePaneShown_ ? IconId::LayoutSidebarRightCollapse : IconId::LayoutSidebarRightExpand);
  paneButton_->setTooltip(imagePaneShown_ ? tr(kHideImageTip) : tr(kShowImageTip));
  requestLayout();
}

double FileManagerContent::imagePaneExtent() const { return imagePaneShown_ ? split_->bounds().width - split_->sideWidth() : 0.0; }

void FileManagerContent::setOnRootChanged(std::function<void(const std::string& root)> handler) {
  onRootChanged_ = std::move(handler);
  if (onRootChanged_) onRootChanged_(rootText_);
}

void FileManagerContent::focusInitial() {
  if (host() != nullptr) host()->setFocus(tree_, false);
}

const contracts::DiskTreeNode* FileManagerContent::findNode(const std::string& path) const {
  const auto found = std::find_if(treeView_.nodes.begin(), treeView_.nodes.end(), [&path](const contracts::DiskTreeNode& node) { return node.path == path; });
  return found == treeView_.nodes.end() ? nullptr : &*found;
}

// ---------------------------------------------------------------- 刷新

void FileManagerContent::refresh() {
  const contracts::DiskTreeView tree = model_.tree();
  const contracts::DiskImageView previous = imageView_;
  const bool treeChanged = !(tree == treeView_);
  treeView_ = tree;
  imageView_ = model_.image();
  // 模型换了选中的镜像（新建、重命名后）：树里跟着选中，并展开到它
  if (imageView_.selected && imageView_.image != previous.image) {
    treeSelected_ = imageView_.image;
    revealPending_ = true;
  } else if (!imageView_.selected && previous.selected && treeSelected_ == previous.image) {
    treeSelected_.clear();
  }
  if (treeChanged) updateTree();
  else tree_->setSelectedId(treeSelected_);
  const bool shown = imageShown();
  if (!(imageView_ == previous) || treeChanged || shown != shownImage_) updateImage(previous);
  shownImage_ = shown;
  // 被剪切的条目弱化显示，直到剪贴板被清空或换成别的条目（重建树与列表后要再设一次）
  tree_->setDimmedIds(model_.cutItemPaths());
  table_->setDimmedIds(model_.cutNames());
  if (revealPending_ && findNode(treeSelected_) != nullptr) {
    tree_->reveal(treeSelected_);
    revealPending_ = false;
  }
  requestLayout();
}

void FileManagerContent::updateTree() {
  const bool hasRoot = !treeView_.root.empty();
  rootText_ = hasRoot ? treeView_.root : tr(kRootNone);
  if (onRootChanged_) onRootChanged_(rootText_);
  rootButton_->setLabel(hasRoot ? tr(kChangeRoot) : tr(kChooseRoot));
  rootButton_->setTooltip(hasRoot ? tr(kChangeRoot) : tr(kChooseRoot));

  std::vector<TreeItem> items;
  for (const contracts::DiskTreeNode& node : treeView_.nodes) {
    TreeItem item;
    item.id = node.path;
    item.label = node.name;
    item.depth = depthOf(node.path);
    item.icon = nodeIcon(node);
    item.folder = node.directory;
    // 文件夹里面要展开时才读，没读过也要显示展开箭头
    item.expandable = node.directory;
    items.push_back(std::move(item));
  }
  tree_->setItems(std::move(items));
  tree_->setSelectedId(treeSelected_);

  std::string notice;
  bool error = false;
  switch (treeView_.state) {
    case contracts::FileManagerState::Loading:
      notice = tr(kLoadingNotice);
      break;
    case contracts::FileManagerState::NoRoot:
      notice = tr(kNoRootNotice);
      break;
    case contracts::FileManagerState::Unavailable:
      notice = tr(kUnavailableNotice);
      error = true;
      break;
    case contracts::FileManagerState::Failed:
      notice = treeView_.message;
      error = true;
      break;
    case contracts::FileManagerState::Ready:
      if (treeView_.nodes.empty()) notice = tr(kEmptyTreeNotice);
      break;
  }
  treeNotice_->setText(notice);
  treeNotice_->setError(error);
  treeNotice_->setVisible(!notice.empty());

  // 刚新建的文件夹或磁盘镜像出现在树里之后，选中它并接着重命名
  if (!pendingTreeRename_.empty() && findNode(pendingTreeRename_) != nullptr) {
    const std::string path = pendingTreeRename_;
    pendingTreeRename_.clear();
    treeSelected_ = path;
    tree_->setSelectedId(path);
    tree_->beginRename(path);
  }
}

void FileManagerContent::updateImage(const contracts::DiskImageView& previous) {
  const contracts::DiskImageView& view = imageView_;
  const bool shown = imageShown();
  // 换了镜像或文件夹：选中与滚动位置重新来
  const bool moved = view.image != previous.image || view.directory != previous.directory;
  if (moved) {
    table_->cancelRename();
    table_->setSelection({});
    listScroll_->setScrollTop(0);
    factsScroll_->setScrollTop(0);
  }
  // 读取中先保持右边原样，读完再换，避免先闪一个空表头
  if (shown && view.loading) return;

  // 左边没有可选的镜像时（没设目录、目录读不了或为空），左边已有说明，右边只留表头
  const bool treeUsable = treeView_.state == contracts::FileManagerState::Ready && !treeView_.nodes.empty();

  std::string notice;
  bool error = false;
  if (shown && view.failed) {
    notice = view.message;
    error = true;
  }
  listNotice_->setText(notice);
  listNotice_->setError(error);
  listNotice_->setVisible(!notice.empty());
  // 卡带：右边是属性清单（顶部标题加一行一个的属性），不是文件表格
  const bool factsShown = shown && view.kind == contracts::kKindCartridge && !view.failed && !view.loading;
  factsScroll_->setVisible(factsShown);
  if (factsShown && (view.cartridgeProperties != previous.cartridgeProperties || view.cartridgeTitle != previous.cartridgeTitle)) {
    auto stack = std::make_unique<Stack>();
    stack->setPadding(Insets::all(kHeaderPadding));
    auto title = std::make_unique<Label>(view.cartridgeTitle);
    title->setWrap(false);
    title->setFontSize(kTitleFontSize);
    title->setFontWeight(kTitleFontWeight);
    stack->addChild(std::move(title));
    auto facts = std::make_unique<Facts>();
    for (const contracts::CartridgePropertyRow& row : view.cartridgeProperties) facts->addFact(row.label, row.value);
    stack->addChild(std::move(facts));
    factsScroll_->setContent(std::move(stack));
    factsScroll_->setScrollTop(0);
  }
  // 有说明时不显示列表（表头与“文件夹是空的”不能压在说明上）；显示属性清单时也不显示表格；没有说明时表头一直显示
  listScroll_->setVisible(notice.empty() && !factsShown);

  // 表头四列固定不变，镜像里没有的字段显示“-”
  table_->setColumns({{tr(kColumnName), kNameColumnWidth, false}, {tr(kColumnType), 70, false}, {tr(kColumnSize), 90, true}, {tr(kColumnModified), 120, false}});
  // 读取中还没有内容，不能显示“这个文件夹是空的”；没选镜像时表头下面是提示
  const char* emptyText = "";
  if (!shown) emptyText = treeUsable ? tr(kNoImageNotice) : "";
  else if (!view.loading) emptyText = tr(kEmptyFolder);
  table_->setEmptyText(emptyText);

  std::vector<FileTableRow> rows;
  if (shown && !view.failed && !view.directory.empty()) {
    FileTableRow parent;
    parent.id = kParentRowId;
    parent.icon = IconId::ArrowUp;
    parent.cells = {kParentName};
    rows.push_back(std::move(parent));
  }
  if (shown && !view.failed) {
    for (const contracts::DiskEntryRow& entry : view.entries) {
      FileTableRow row;
      row.id = entry.name;
      row.icon = entryIcon(entry);
      row.folder = entry.directory;
      const auto orDash = [](const std::string& text) { return text.empty() ? std::string(kNoValue) : text; };
      row.cells = {entry.name, orDash(entry.type), orDash(entry.size), orDash(entry.modified)};
      rows.push_back(std::move(row));
    }
  }
  table_->setRows(std::move(rows));
  table_->setFooterText(shown && !view.failed ? view.info : std::string());
  tryStartRename();
}

void FileManagerContent::tryStartRename() {
  if (pendingRename_.empty()) return;
  const auto found = std::find_if(imageView_.entries.begin(), imageView_.entries.end(), [this](const contracts::DiskEntryRow& row) { return row.name == pendingRename_; });
  if (found == imageView_.entries.end()) return;
  const std::string name = pendingRename_;
  pendingRename_.clear();
  table_->setSelection({name});
  if (host() != nullptr) host()->setFocus(table_, false);
  table_->beginRename(name);
}

// ---------------------------------------------------------------- 右键菜单

void FileManagerContent::showTreeMenu(const std::string& id, Point position) {
  if (treeView_.state != contracts::FileManagerState::Ready) return;
  const contracts::DiskTreeNode* node = findNode(id);
  const bool isFile = node != nullptr && !node->directory;
  // 新建与粘贴的目标文件夹：点在文件夹上是它自己，点在镜像上是它所在的文件夹，点在空白处是目录本身
  const std::string folder = folderFor(id);
  std::vector<MenuItem> items;
  if (isFile) {
    for (MenuItem& action : fileActionItems(node->kind)) items.push_back(std::move(action));
  }
  MenuItem submenu = menuItem("new", tr(kMenuNewImage), model_.blankKinds().empty(), "", IconId::FolderPlus, isFile);
  for (const contracts::DiskBlankKind& kind : model_.blankKinds()) submenu.items.push_back(menuItem((std::string(kCommandNewPrefix) + kind.id).c_str(), kind.title.c_str()));
  items.push_back(std::move(submenu));
  items.push_back(menuItem(kCommandNewFolder, tr(kMenuNewFolder), false, "", IconId::FolderPlus));
  // “在文件资源管理器中显示”在新建两项之后：文件与文件夹同一位置，同组
  if (node != nullptr) items.push_back(menuItem(kCommandReveal, tr(kMenuReveal), false, "", IconId::FolderOpen));
  if (node != nullptr) {
    items.push_back(menuItem(kCommandCut, tr(kMenuCut), false, "Ctrl+X", IconId::Cut, true));
    items.push_back(menuItem(kCommandCopy, tr(kMenuCopy), false, "Ctrl+C", IconId::Copy));
  }
  items.push_back(menuItem(kCommandPaste, tr(kMenuPaste), !model_.hasItemClipboard(), "Ctrl+V", IconId::Clipboard, node == nullptr));
  if (node != nullptr) {
    items.push_back(menuItem(kCommandCopyPath, tr(kMenuCopyPath), false, "", IconId::Copy, true));
    items.push_back(menuItem(kCommandRename, tr(kMenuRename), false, "F2", IconId::Pencil, true));
    items.push_back(menuItem(kCommandDelete, tr(kMenuDelete), false, "Delete", IconId::Trash));
  }
  const std::weak_ptr<bool> alive = alive_;
  menu_->open(position, std::move(items), [this, alive, id, folder](const std::string& command) {
    if (alive.expired() || !*alive.lock()) return;
    if (runFileAction(model_, command, id)) return;
    if (command.rfind(kCommandNewPrefix, 0) == 0) {
      model_.createImage(folder, command.substr(std::string(kCommandNewPrefix).size()), [this, alive](const std::string& path) {
        if (alive.expired() || !*alive.lock()) return;
        pendingTreeRename_ = path;
      });
    } else if (command == kCommandNewFolder) newTreeFolder(folder);
    else if (command == kCommandCut) model_.cutItems({id});
    else if (command == kCommandCopy) model_.copyItems({id});
    else if (command == kCommandCopyPath) copyPath(id);
    else if (command == kCommandPaste) model_.pasteItems(folder);
    else if (command == kCommandRename) tree_->beginRename(id);
    else if (command == kCommandDelete) model_.removeItems({id});
  });
}

void FileManagerContent::copyPath(const std::string& relative) {
  if (host() != nullptr) host()->setClipboardText(windowsPath(treeView_.root, relative));
}

std::string FileManagerContent::folderFor(const std::string& id) const {
  const contracts::DiskTreeNode* node = findNode(id);
  if (node == nullptr) return {};
  if (node->directory) return node->path;
  const std::size_t slash = node->path.find_last_of('/');
  return slash == std::string::npos ? std::string() : node->path.substr(0, slash);
}

void FileManagerContent::newTreeFolder(const std::string& parent) {
  const std::weak_ptr<bool> alive = alive_;
  model_.makeItemFolder(parent, [this, alive](const std::string& path) {
    if (alive.expired() || !*alive.lock()) return;
    pendingTreeRename_ = path;
  });
}

bool FileManagerContent::canDropOnFolder(const std::string& id, const std::string& target) const {
  // 放回它原来所在的文件夹、放进它自己或它里面都不行
  if (target == id || folderFor(id) == target) return false;
  return target.size() <= id.size() || target.compare(0, id.size(), id) != 0 || target[id.size()] != '/';
}

bool FileManagerContent::handleTreeKey(const KeyEvent& event) {
  if ((event.modifiers & kModifierAlt) != 0) return false;
  const bool ctrl = (event.modifiers & kModifierCtrl) != 0;
  const bool shift = (event.modifiers & kModifierShift) != 0;
  const std::string id = tree_->focusedId();
  switch (event.virtualKey) {
    case kKeyF2:
      if (ctrl || shift || id.empty()) return false;
      tree_->beginRename(id);
      return true;
    case kKeyDelete:
      if (id.empty()) return false;
      model_.removeItems({id});
      return true;
    case kKeyX:
      if (!ctrl || shift || id.empty()) return false;
      model_.cutItems({id});
      return true;
    case kKeyC:
      if (!ctrl || shift || id.empty()) return false;
      model_.copyItems({id});
      return true;
    case kKeyV:
      if (!ctrl || shift || !model_.hasItemClipboard()) return false;
      model_.pasteItems(folderFor(id));
      return true;
    default:
      return false;
  }
}

void FileManagerContent::showListMenu(const std::vector<std::string>& ids, Point position, bool highlightFirst) {
  if (!imageShown() || imageView_.failed || imageView_.loading) return;
  if (!floppyShown()) {
    // 音频、图片：右边只有这一个文件，菜单是它能做的事，点在空白处没有菜单（卡带右边是属性清单，不经过这里）
    if (ids.empty()) return;
    const std::weak_ptr<bool> weak = alive_;
    const std::string path = imageView_.image;
    std::vector<MenuItem> actions = fileActionItems(imageView_.kind);
    actions.push_back(menuItem(kCommandReveal, tr(kMenuReveal), false, "", IconId::FolderOpen));
    actions.push_back(menuItem(kCommandCopyPath, tr(kMenuCopyPath), false, "", IconId::Copy, true));
    menu_->open(position, std::move(actions), [this, weak, path](const std::string& command) {
      if (weak.expired() || !*weak.lock()) return;
      if (command == kCommandCopyPath) copyPath(path);
      else runFileAction(model_, command, path);
    }, highlightFirst);
    return;
  }
  std::vector<std::string> names;
  for (const std::string& id : ids) {
    if (id != kParentRowId) names.push_back(id);
  }
  const bool modify = imageView_.canModify();
  const bool selection = !names.empty();
  std::vector<MenuItem> items;
  if (selection) {
    const bool folder = names.size() == 1 && std::any_of(imageView_.entries.begin(), imageView_.entries.end(), [&names](const contracts::DiskEntryRow& row) { return row.name == names.front() && row.directory; });
    if (folder) items.push_back(menuItem(kCommandOpen, tr(kMenuOpen), false, "Enter"));
    items.push_back(menuItem(kCommandRename, tr(kMenuRename), !modify, "F2", IconId::Pencil, folder));
    items.push_back(menuItem(kCommandCut, tr(kMenuCut), !modify, "Ctrl+X", IconId::Cut, true));
    items.push_back(menuItem(kCommandCopy, tr(kMenuCopy), false, "Ctrl+C", IconId::Copy));
    items.push_back(menuItem(kCommandPaste, tr(kMenuPaste), !modify || !model_.hasClipboard(), "Ctrl+V", IconId::Clipboard));
    items.push_back(menuItem(kCommandDelete, tr(kMenuDelete), !modify, "Delete", IconId::Trash, true));
    items.push_back(menuItem(kCommandNewFolder, tr(kMenuNewFolder), !modify || !imageView_.subdirectories, "", IconId::FolderPlus, true));
  } else {
    items.push_back(menuItem(kCommandPaste, tr(kMenuPaste), !modify || !model_.hasClipboard(), "Ctrl+V", IconId::Clipboard));
    items.push_back(menuItem(kCommandNewFolder, tr(kMenuNewFolder), !modify || !imageView_.subdirectories, "", IconId::FolderPlus, true));
  }
  items.push_back(menuItem(kCommandUndo, tr(kMenuUndo), !modify || imageView_.undoDepth == 0, "Ctrl+Z", IconId::ArrowBackUp));
  const std::weak_ptr<bool> alive = alive_;
  menu_->open(position, std::move(items), [this, alive](const std::string& command) {
    if (alive.expired() || !*alive.lock()) return;
    runListCommand(command);
  }, highlightFirst);
}

void FileManagerContent::runListCommand(const std::string& command) {
  if (command == kCommandOpen) commandOpen();
  else if (command == kCommandRename) commandRename();
  else if (command == kCommandCut) commandCut();
  else if (command == kCommandCopy) commandCopy();
  else if (command == kCommandPaste) commandPaste();
  else if (command == kCommandDelete) commandDelete();
  else if (command == kCommandNewFolder) commandNewFolder();
  else if (command == kCommandUndo) commandUndo();
}

// ---------------------------------------------------------------- 键盘与命令

bool FileManagerContent::handleListKey(const KeyEvent& event) {
  if ((event.modifiers & kModifierAlt) != 0) return false;
  const bool ctrl = (event.modifiers & kModifierCtrl) != 0;
  const bool shift = (event.modifiers & kModifierShift) != 0;
  switch (event.virtualKey) {
    case kKeyF2:
      if (ctrl || shift) return false;
      commandRename();
      return true;
    case kKeyDelete:
      commandDelete();
      return true;
    case kKeyBack:
      if (ctrl || shift) return false;
      if (!imageView_.directory.empty()) model_.goUp();
      return true;
    case kKeyX:
      if (!ctrl || shift) return false;
      commandCut();
      return true;
    case kKeyC:
      if (!ctrl || shift) return false;
      commandCopy();
      return true;
    case kKeyV:
      if (!ctrl || shift) return false;
      commandPaste();
      return true;
    case kKeyZ:
      if (!ctrl || shift) return false;
      commandUndo();
      return true;
    default:
      return false;
  }
}

bool FileManagerContent::onKeyDown(const KeyEvent& event) {
  // 焦点在树上时 Ctrl+Z 也撤销当前镜像里的操作
  if (event.virtualKey == kKeyZ && (event.modifiers & kModifierCtrl) != 0 && (event.modifiers & (kModifierShift | kModifierAlt)) == 0) {
    commandUndo();
    return true;
  }
  return false;
}

std::vector<std::string> FileManagerContent::selectedNames() const {
  std::vector<std::string> names;
  for (const std::string& id : table_->selectedIds()) {
    if (id != kParentRowId) names.push_back(id);
  }
  return names;
}

Rect FileManagerContent::focusAnchor() const {
  const Rect row = table_->rowRect(table_->focusId());
  if (row.width > 0) return row;
  const Rect area = listScroll_->bounds();
  return Rect{area.x + kNoticeMargin, area.y + kNoticeMargin, area.width / 2.0, 22.0};
}

void FileManagerContent::showHint(const Rect& anchor, const std::string& text) {
  if (host() == nullptr) return;
  if (hint_ == nullptr) hint_ = std::make_unique<HintBubble>(*host());
  hint_->show(anchor, text);
}

bool FileManagerContent::requireModify(const Rect& anchor) {
  // 非软盘文件里没有可以改的内容，不提示
  if (!floppyShown()) return false;
  if (imageView_.canModify()) return true;
  if (imageShown() && !imageView_.failed && !imageView_.loading) showHint(anchor, imageView_.readOnlyReason.empty() ? std::string(tr(kHintReadOnly)) : imageView_.readOnlyReason);
  return false;
}

void FileManagerContent::commandOpen() {
  const std::vector<std::string> names = selectedNames();
  if (names.size() == 1) model_.openFolder(names.front());
}

void FileManagerContent::commandRename() {
  const std::vector<std::string> names = selectedNames();
  if (names.empty() || !requireModify(focusAnchor())) return;
  const std::string focus = table_->focusId();
  table_->beginRename(std::find(names.begin(), names.end(), focus) != names.end() ? focus : names.front());
}

void FileManagerContent::commandDelete() {
  const std::vector<std::string> names = selectedNames();
  if (names.empty() || !requireModify(focusAnchor())) return;
  model_.remove(names);
}

void FileManagerContent::commandCut() {
  const std::vector<std::string> names = selectedNames();
  if (names.empty() || !requireModify(focusAnchor())) return;
  model_.cut(names);
}

void FileManagerContent::commandCopy() {
  const std::vector<std::string> names = selectedNames();
  if (!floppyShown() || names.empty()) return;
  model_.copy(names);
}

void FileManagerContent::commandPaste() {
  if (!imageShown() || !model_.hasClipboard() || !requireModify(focusAnchor())) return;
  model_.paste();
}

void FileManagerContent::commandNewFolder() {
  if (!imageShown() || !requireModify(focusAnchor())) return;
  if (!imageView_.subdirectories) {
    showHint(focusAnchor(), imageView_.formatName + tr(kHintNoFolders));
    return;
  }
  const std::weak_ptr<bool> alive = alive_;
  model_.makeFolder([this, alive](const std::string& name) {
    if (alive.expired() || !*alive.lock()) return;
    pendingRename_ = name;
    tryStartRename();
  });
}

void FileManagerContent::commandUndo() {
  if (!imageShown() || !floppyShown()) return;
  if (imageView_.undoDepth == 0) {
    showHint(focusAnchor(), tr(kHintNothingToUndo));
    return;
  }
  if (!requireModify(focusAnchor())) return;
  model_.undo();
}

// ---------------------------------------------------------------- 拖放

void FileManagerContent::startDrag(const std::vector<std::string>& ids) {
  std::vector<std::string> names;
  for (const std::string& id : ids) {
    if (id != kParentRowId) names.push_back(id);
  }
  if (names.empty() || !imageShown() || !floppyShown()) return;
  ActiveDrag drag{++nextToken_, imageView_.image, imageView_.directory, names};
  const std::weak_ptr<bool> alive = alive_;
  model_.exportEntries(names, [this, alive, drag](std::vector<contracts::DiskExportItem> items) {
    if (alive.expired() || !*alive.lock() || items.empty()) return;
    activeDrag_ = drag;
    dragHost_.startDrag(items, drag.token);
    activeDrag_.reset();
    dragLeave();
  });
}

std::optional<FileManagerContent::DropTarget> FileManagerContent::dropTarget(Point point, bool internal) {
  if (!imagePaneShown_ || !listScroll_->bounds().contains(point) || !imageShown() || !floppyShown() || imageView_.failed || imageView_.loading) return std::nullopt;
  // 本程序拖出来的东西里，没有在拖的镜像条目（比如从树里拖出去又拖回来的文件）不能放
  if (internal && !activeDrag_) return std::nullopt;
  const std::optional<std::string> row = table_->rowIdAt(point);
  std::string folder;
  if (row && *row != kParentRowId) {
    const auto found = std::find_if(imageView_.entries.begin(), imageView_.entries.end(), [&row](const contracts::DiskEntryRow& entry) { return entry.name == *row; });
    if (found != imageView_.entries.end() && found->directory) folder = found->name;
  }
  // 本程序拖出来的条目只能放到文件夹上（放在别处还是原来的文件夹，不用动）
  if (internal && folder.empty()) return std::nullopt;
  // 拖的条目自己是这个文件夹：不能放进自己里面
  if (internal && activeDrag_ && std::find(activeDrag_->names.begin(), activeDrag_->names.end(), folder) != activeDrag_->names.end()) return std::nullopt;
  return DropTarget{folder};
}

bool FileManagerContent::dragOver(bool internal, Point point) {
  // 树里的条目拖到树里的文件夹上：移动，标出能放进的文件夹
  if (internal && treeDrag_) {
    table_->setDropHighlight("");
    if (!overTree(point)) {
      tree_->setDropFolder("");
      return false;
    }
    const std::string folder = tree_->folderAt(point);
    const bool valid = canDropOnFolder(*treeDrag_, folder);
    tree_->setDropFolder(valid ? folder : std::string());
    return valid;
  }
  // 别的程序拖进来的文件拖到左边的树里：复制进目录，标出要放进的文件夹
  if (!internal && overTree(point)) {
    table_->setDropHighlight("");
    tree_->setDropFolder(tree_->folderAt(point));
    return true;
  }
  tree_->setDropFolder("");
  const std::optional<DropTarget> target = dropTarget(point, internal);
  if (!target) {
    table_->setDropHighlight("");
    return false;
  }
  if (!imageView_.canModify()) {
    table_->setDropHighlight("");
    // 这次拖放只提示一次，别一直重新计时
    if (!dropHintShown_) {
      dropHintShown_ = true;
      showHint(Rect{point.x, point.y, 1.0, 1.0}, imageView_.readOnlyReason.empty() ? std::string(tr(kHintReadOnly)) : imageView_.readOnlyReason);
    }
    return false;
  }
  table_->setDropHighlight(target->folder);
  return true;
}

void FileManagerContent::dragLeave() {
  table_->setDropHighlight("");
  tree_->setDropFolder("");
  dropHintShown_ = false;
}

bool FileManagerContent::overTree(Point point) const {
  return treeView_.state == contracts::FileManagerState::Ready && treeScroll_->bounds().contains(point) && tree_->bounds().contains(point);
}

void FileManagerContent::startPathDrag(const std::string& id) {
  if (findNode(id) == nullptr || treeView_.root.empty()) return;
  treeDrag_ = id;
  dragHost_.startPathDrag({windowsPath(treeView_.root, id)}, ++nextToken_);
  treeDrag_.reset();
  dragLeave();
}

void FileManagerContent::dropFiles(Point point, const std::vector<std::string>& paths) {
  if (overTree(point)) {
    const std::string folder = tree_->folderAt(point);
    dragLeave();
    if (!paths.empty()) model_.copyInPaths(paths, folder);
    return;
  }
  const std::optional<DropTarget> target = dropTarget(point, false);
  dragLeave();
  if (!target || !imageView_.canModify() || paths.empty()) return;
  model_.importPaths(paths, target->folder);
}

void FileManagerContent::dropInternal(Point point) {
  if (treeDrag_) {
    const std::string id = *treeDrag_;
    const bool onTree = overTree(point);
    const std::string folder = onTree ? tree_->folderAt(point) : std::string();
    dragLeave();
    if (onTree && canDropOnFolder(id, folder)) model_.moveItems({id}, folder);
    return;
  }
  const std::optional<DropTarget> target = dropTarget(point, true);
  const std::optional<ActiveDrag> drag = activeDrag_;
  dragLeave();
  if (!target || !drag || !imageView_.canModify() || drag->image != imageView_.image || drag->directory != imageView_.directory) return;
  // 没有子目录的文件系统里没有文件夹可放，走不到这里；有的话立即移动
  model_.moveInto(drag->names, target->folder);
}

}  // namespace ember::win32::ui
