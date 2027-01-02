/*
 * ------------------------------------------------------------------------
 * 名称：filemanager-content-test.cpp
 * 说明：媒体库内容的测试：新建空白镜像后新镜像出现在树里即进入行内改名、只选中扩展名前的部分；
 *       新建文件夹同样接着改名；树里选中镜像时右边显示它的内容（选中卡带时显示属性清单而不是文件表格）；软盘镜像的右键菜单能载入软驱 A 与软驱 B；“复制路径”把文件或文件夹的 Windows 完整路径放进剪贴板。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-30
 * 备注：模型用替身，新建操作同步回调并把新节点加进树；右键菜单经根容器的鼠标事件操作。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <memory>
#include <optional>
#include <string>

#include "win32/ui/context-menu.hpp"
#include "win32/ui/menu.hpp"
#include "win32/ui/root.hpp"
#include "win32/ui/scroll-area.hpp"
#include "win32/ui/tree.hpp"
#include "support/fake-filemanager.hpp"
#include "ui/filemanager/filemanager-content.hpp"

namespace {

using namespace ember::win32;
using ::win32::ui::MenuPopup;
using ::win32::ui::Point;
using ::win32::ui::Rect;

constexpr int kVkReturn = 0x0D;

struct Scene {
  test::FakeFileManagerModel model;
  test::FakeFileManagerDragHost dragHost;
  ::win32::ui::Root root{::win32::ui::ThemeName::Dark, 1.0};
  ui::FileManagerContent* content{nullptr};

  Scene() {
    model.treeView.state = contracts::FileManagerState::Ready;
    model.treeView.root = "D:/disks";
    contracts::DiskTreeNode folder;
    folder.path = "sub";
    folder.name = "sub";
    folder.directory = true;
    folder.kind = "folder";
    contracts::DiskTreeNode image;
    image.path = "a.dsk";
    image.name = "a.dsk";
    image.kind = contracts::kKindFloppy;
    model.treeView.nodes = {folder, image};
    model.kinds = {{"pyramid", "金字塔 140 KB"}};
    auto created = std::make_unique<ui::FileManagerContent>(model, dragHost);
    content = created.get();
    root.setContent(std::move(created));
    root.layout({900, 500});
  }

  /** 在树的空白处右键打开菜单，返回最上层的弹层。 */
  MenuPopup* openTreeMenu() {
    const Rect tree = content->tree().bounds();
    const Point blank{tree.x + 20, tree.bottom() - 10};
    root.mouseMove(blank, 0);
    root.mouseDown(blank, ::win32::ui::MouseButton::Right, 0);
    root.mouseUp(blank, ::win32::ui::MouseButton::Right, 0);
    EXPECT_TRUE(content->contextMenu().isOpen());
    auto* popup = dynamic_cast<MenuPopup*>(root.floatingLayers().back());
    EXPECT_NE(popup, nullptr);
    return popup;
  }

  /** 悬停到第 index 项打开子菜单，点子菜单第 subIndex 项。 */
  void chooseSubItem(MenuPopup* popup, std::size_t index, std::size_t subIndex) {
    const Rect item = popup->itemRect(index);
    root.mouseMove(Point{item.x + item.width / 2, item.y + item.height / 2}, 0);
    MenuPopup* sub = popup->sub();
    ASSERT_NE(sub, nullptr);
    const Rect subItem = sub->itemRect(subIndex);
    const Point at{subItem.x + subItem.width / 2, subItem.y + subItem.height / 2};
    root.mouseMove(at, 0);
    root.mouseDown(at, ::win32::ui::MouseButton::Left, 0);
    root.mouseUp(at, ::win32::ui::MouseButton::Left, 0);
  }
};

TEST(FileManagerContent, ANewImageEntersInlineRenameWithOnlyTheBaseNameSelected) {
  Scene s;
  MenuPopup* menu = s.openTreeMenu();
  ASSERT_NE(menu, nullptr);
  s.chooseSubItem(menu, 0, 0);
  ASSERT_EQ(s.model.createdImages.size(), 1u);
  EXPECT_EQ(s.model.createdImages[0], "pyramid");
  // 新镜像出现在树里即选中并进入行内改名
  EXPECT_EQ(s.content->tree().selectedId(), "新建镜像.dsk");
  EXPECT_TRUE(s.content->tree().renaming());
  // 只选中扩展名前的部分：输入一个字符替换的是基名，扩展名保留
  s.root.character(U'X');
  s.root.keyDown(kVkReturn, 0, false);
  ASSERT_EQ(s.model.renames.size(), 1u);
  EXPECT_EQ(s.model.renames[0].first, "新建镜像.dsk");
  EXPECT_EQ(s.model.renames[0].second, "X.dsk");
}

TEST(FileManagerContent, ANewFolderEntersInlineRenameToo) {
  Scene s;
  MenuPopup* menu = s.openTreeMenu();
  ASSERT_NE(menu, nullptr);
  // 第二项是“新建文件夹”
  const Rect item = menu->itemRect(1);
  const Point at{item.x + item.width / 2, item.y + item.height / 2};
  s.root.mouseMove(at, 0);
  s.root.mouseDown(at, ::win32::ui::MouseButton::Left, 0);
  s.root.mouseUp(at, ::win32::ui::MouseButton::Left, 0);
  ASSERT_EQ(s.model.createdFolders.size(), 1u);
  EXPECT_EQ(s.content->tree().selectedId(), "新建文件夹");
  EXPECT_TRUE(s.content->tree().renaming());
}

TEST(FileManagerContent, AFloppyImageCanBeLoadedIntoDriveAOrDriveB) {
  Scene s;
  // 树里第 0 行是文件夹 sub，第 1 行是 a.dsk；右键菜单的第 0 项载入软驱 A，第 1 项载入软驱 B
  for (const std::size_t menuIndex : {0u, 1u}) {
    const Rect row = s.content->tree().rowRect(1);
    const Point onRow{row.x + row.width / 2, row.y + row.height / 2};
    s.root.mouseMove(onRow, 0);
    s.root.mouseDown(onRow, ::win32::ui::MouseButton::Right, 0);
    s.root.mouseUp(onRow, ::win32::ui::MouseButton::Right, 0);
    auto* popup = dynamic_cast<MenuPopup*>(s.root.floatingLayers().back());
    ASSERT_NE(popup, nullptr);
    const Rect item = popup->itemRect(menuIndex);
    const Point at{item.x + item.width / 2, item.y + item.height / 2};
    s.root.mouseMove(at, 0);
    s.root.mouseDown(at, ::win32::ui::MouseButton::Left, 0);
    s.root.mouseUp(at, ::win32::ui::MouseButton::Left, 0);
  }
  ASSERT_EQ(s.model.loaded.size(), 2u);
  EXPECT_EQ(s.model.loaded[0], (std::pair<std::string, int>{"a.dsk", 0}));
  EXPECT_EQ(s.model.loaded[1], (std::pair<std::string, int>{"a.dsk", 1}));
}

TEST(FileManagerContent, CopyPathPutsTheWindowsFullPathOfAFolderOrFileOnTheClipboard) {
  Scene s;
  std::string copied;
  s.root.setClipboardHandlers([] { return std::optional<std::string>(); }, [&copied](std::string_view text) { copied = std::string(text); });
  // 文件夹 sub（第 0 行）的菜单：新建空白镜像、新建文件夹、在文件资源管理器中显示、剪切、复制、粘贴、复制路径（粘贴下面单独一组）；镜像 a.dsk（第 1 行）的“复制路径”是第 8 项
  const struct {
    std::size_t row;
    std::size_t menuIndex;
    const char* expected;
  } cases[] = {{0, 6, "D:\\disks\\sub"}, {1, 8, "D:\\disks\\a.dsk"}};
  for (const auto& c : cases) {
    const Rect row = s.content->tree().rowRect(c.row);
    const Point onRow{row.x + row.width / 2, row.y + row.height / 2};
    s.root.mouseMove(onRow, 0);
    s.root.mouseDown(onRow, ::win32::ui::MouseButton::Right, 0);
    s.root.mouseUp(onRow, ::win32::ui::MouseButton::Right, 0);
    auto* popup = dynamic_cast<MenuPopup*>(s.root.floatingLayers().back());
    ASSERT_NE(popup, nullptr);
    const Rect item = popup->itemRect(c.menuIndex);
    const Point at{item.x + item.width / 2, item.y + item.height / 2};
    s.root.mouseMove(at, 0);
    s.root.mouseDown(at, ::win32::ui::MouseButton::Left, 0);
    s.root.mouseUp(at, ::win32::ui::MouseButton::Left, 0);
    EXPECT_EQ(copied, c.expected);
  }
}

TEST(FileManagerContent, AFolderCanBeShownInTheFileExplorerFromItsMenu) {
  Scene s;
  const Rect row = s.content->tree().rowRect(0);
  const Point onRow{row.x + row.width / 2, row.y + row.height / 2};
  s.root.mouseMove(onRow, 0);
  s.root.mouseDown(onRow, ::win32::ui::MouseButton::Right, 0);
  s.root.mouseUp(onRow, ::win32::ui::MouseButton::Right, 0);
  auto* popup = dynamic_cast<MenuPopup*>(s.root.floatingLayers().back());
  ASSERT_NE(popup, nullptr);
  // 文件夹菜单的第 2 项是“在文件资源管理器中显示”（新建空白镜像、新建文件夹之后）
  const Rect item = popup->itemRect(2);
  const Point at{item.x + item.width / 2, item.y + item.height / 2};
  s.root.mouseMove(at, 0);
  s.root.mouseDown(at, ::win32::ui::MouseButton::Left, 0);
  s.root.mouseUp(at, ::win32::ui::MouseButton::Left, 0);
  EXPECT_EQ(s.model.revealed, (std::vector<std::string>{"sub"}));
}

TEST(FileManagerContent, DraggingATreeItemStartsASystemDragOfItsRealFileLikeTheFileList) {
  Scene s;
  const Rect row = s.content->tree().rowRect(1);
  const Point start{row.x + row.width / 2, row.y + row.height / 2};
  s.root.mouseMove(start, 0);
  s.root.mouseDown(start, ::win32::ui::MouseButton::Left, 0);
  // 没拖过一小段距离不算拖动
  s.root.mouseMove(Point{start.x + 2, start.y}, 0);
  EXPECT_TRUE(s.dragHost.pathDrags.empty());
  // 拖过一小段就把它在磁盘上的完整路径交给系统的拖放，树自己不再处理放下
  s.root.mouseMove(Point{start.x + 10, start.y + 30}, 0);
  ASSERT_EQ(s.dragHost.pathDrags.size(), 1u);
  EXPECT_EQ(s.dragHost.pathDrags[0], (std::vector<std::string>{"D:\\disks\\a.dsk"}));
  s.root.mouseUp(Point{start.x + 10, start.y + 30}, ::win32::ui::MouseButton::Left, 0);
  EXPECT_TRUE(s.model.moved.empty());
}

TEST(FileManagerContent, ATreeItemDraggedOntoAFolderInTheTreeIsMovedThere) {
  Scene s;
  const Rect itemRow = s.content->tree().rowRect(1);
  const Rect folderRow = s.content->tree().rowRect(0);
  const Point onFolder{folderRow.x + folderRow.width / 2, folderRow.y + folderRow.height / 2};
  bool accepted = false;
  s.dragHost.duringPathDrag = [&] {
    accepted = s.content->dragOver(true, onFolder);
    s.content->dropInternal(onFolder);
  };
  const Point start{itemRow.x + itemRow.width / 2, itemRow.y + itemRow.height / 2};
  s.root.mouseMove(start, 0);
  s.root.mouseDown(start, ::win32::ui::MouseButton::Left, 0);
  s.root.mouseMove(Point{start.x, start.y + 30}, 0);
  EXPECT_TRUE(accepted);
  ASSERT_EQ(s.model.moved.size(), 1u);
  EXPECT_EQ(s.model.moved[0], (std::pair<std::vector<std::string>, std::string>{{"a.dsk"}, "sub"}));
}

TEST(FileManagerContent, ATreeItemCannotBeDroppedBackIntoItsOwnFolderOrOutsideTheTree) {
  Scene s;
  const Rect itemRow = s.content->tree().rowRect(1);
  const Rect tree = s.content->tree().bounds();
  const Point blank{tree.x + 20, tree.bottom() - 10};
  bool acceptedBlank = true;
  bool acceptedOutside = true;
  s.dragHost.duringPathDrag = [&] {
    // a.dsk 已经在目录本身里，放在空白处等于没动；窗口里树之外也不能放
    acceptedBlank = s.content->dragOver(true, blank);
    acceptedOutside = s.content->dragOver(true, Point{tree.right() + 100, 10});
    s.content->dropInternal(blank);
  };
  const Point start{itemRow.x + itemRow.width / 2, itemRow.y + itemRow.height / 2};
  s.root.mouseMove(start, 0);
  s.root.mouseDown(start, ::win32::ui::MouseButton::Left, 0);
  s.root.mouseMove(Point{start.x, start.y + 30}, 0);
  EXPECT_FALSE(acceptedBlank);
  EXPECT_FALSE(acceptedOutside);
  EXPECT_TRUE(s.model.moved.empty());
}

TEST(FileManagerContent, WindowsFilesDroppedOnTheTreeAreCopiedIntoTheFolderUnderThePointer) {
  Scene s;
  const Rect folderRow = s.content->tree().rowRect(0);
  const Point onFolder{folderRow.x + folderRow.width / 2, folderRow.y + folderRow.height / 2};
  EXPECT_TRUE(s.content->dragOver(false, onFolder));
  s.content->dropFiles(onFolder, {"C:\\in\\a.nes"});
  // 放在空白处是目录本身
  const Rect tree = s.content->tree().bounds();
  const Point blank{tree.x + 20, tree.bottom() - 10};
  EXPECT_TRUE(s.content->dragOver(false, blank));
  s.content->dropFiles(blank, {"C:\\in\\games", "C:\\in\\b.wav"});
  ASSERT_EQ(s.model.copiedIn.size(), 2u);
  EXPECT_EQ(s.model.copiedIn[0], (std::pair<std::vector<std::string>, std::string>{{"C:\\in\\a.nes"}, "sub"}));
  EXPECT_EQ(s.model.copiedIn[1], (std::pair<std::vector<std::string>, std::string>{{"C:\\in\\games", "C:\\in\\b.wav"}, ""}));
}

TEST(FileManagerContent, AWindowsDragCarryingTheInternalMarkerIsNotTreatedAsForeignFiles) {
  Scene s;
  const Rect folderRow = s.content->tree().rowRect(0);
  const Point onFolder{folderRow.x + folderRow.width / 2, folderRow.y + folderRow.height / 2};
  // 没有在拖的条目时，带窗口内部标记的拖放不能放，也不会当成别的程序拖来的文件复制进目录
  EXPECT_FALSE(s.content->dragOver(true, onFolder));
  s.content->dropInternal(onFolder);
  EXPECT_TRUE(s.model.copiedIn.empty());
  EXPECT_TRUE(s.model.moved.empty());
}

TEST(FileManagerContent, SelectingACartridgeShowsThePropertyListInsteadOfTheFileTable) {
  Scene s;
  contracts::DiskTreeNode cartridge;
  cartridge.path = "game.nes";
  cartridge.name = "game.nes";
  cartridge.kind = contracts::kKindCartridge;
  s.model.treeView.nodes.push_back(cartridge);
  s.model.imageView.selected = true;
  s.model.imageView.kind = contracts::kKindCartridge;
  s.model.imageView.image = "game.nes";
  s.model.imageView.imageName = "game.nes";
  s.model.imageView.cartridgeTitle = "NES 属性";
  s.model.imageView.cartridgeProperties = {{"mapper", "0"}, {"变体", "0"}, {"程序区", "16 KB"}, {"文件大小", "16,400"}, {"文件 CRC32", "11223344"}, {"程序区 CRC32", "AABBCCDD"}};
  s.model.notify();
  s.root.layout({900, 500});
  EXPECT_TRUE(s.content->facts().visible());
  // 换成软盘镜像时属性清单收起，回到文件表格
  s.model.imageView.kind = contracts::kKindFloppy;
  s.model.imageView.cartridgeProperties.clear();
  s.model.notify();
  EXPECT_FALSE(s.content->facts().visible());
}

}  // namespace