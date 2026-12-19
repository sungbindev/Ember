/*
 * ------------------------------------------------------------------------
 * 名称：fake-filemanager.hpp
 * 说明：媒体库模型与拖放宿主的替身：树与镜像内容直接给定，操作记下调用；
 *       新建文件夹与新建镜像同步回调并把新节点加进树，供界面测试核对“新建后接着重命名”。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-30
 * 备注：只实现测试用到的行为，其余操作空实现；内容变化时调用订阅者。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "contracts/filemanager/filemanager-model.hpp"

namespace ember::win32::test {

/** 媒体库模型的替身。 */
class FakeFileManagerModel final : public contracts::FileManagerModel {
 public:
  contracts::DiskTreeView treeView;
  contracts::DiskImageView imageView;
  std::vector<contracts::DiskBlankKind> kinds;
  /** 记下的操作。 */
  std::vector<std::pair<std::string, std::string>> renames;
  std::vector<std::string> createdImages;
  std::vector<std::string> createdFolders;
  /** 载入软驱的记录：镜像路径与软驱编号。 */
  std::vector<std::pair<std::string, int>> loaded;
  std::vector<std::string> expanded;
  std::vector<std::string> selected;
  /** 复制进目录的记录：路径与目标文件夹。 */
  std::vector<std::pair<std::vector<std::string>, std::string>> copiedIn;
  /** 显示文件的记录。 */
  std::vector<std::string> revealed;
  /** 移动文件与文件夹的记录：路径与目标文件夹。 */
  std::vector<std::pair<std::vector<std::string>, std::string>> moved;

  contracts::DiskTreeView tree() const override { return treeView; }
  contracts::DiskImageView image() const override { return imageView; }
  std::vector<contracts::DiskBlankKind> blankKinds() const override { return kinds; }
  bool hasClipboard() const override { return false; }
  std::vector<std::string> cutNames() const override { return {}; }
  void chooseRoot() override {}
  void expandFolder(const std::string& path) override { expanded.push_back(path); }
  void selectImage(const std::string& path) override { selected.push_back(path); }
  void openFolder(const std::string&) override {}
  void goUp() override {}
  void rename(const std::string& name, const std::string& newName) override { renames.emplace_back(name, newName); }
  void remove(const std::vector<std::string>&) override {}
  void moveInto(const std::vector<std::string>&, const std::string&) override {}
  void makeFolder(std::function<void(const std::string&)> onCreated) override {
    createdFolders.emplace_back("新建文件夹");
    if (onCreated) onCreated("新建文件夹");
    notify();
  }
  void undo() override {}
  void cut(const std::vector<std::string>&) override {}
  void copy(const std::vector<std::string>&) override {}
  void paste() override {}
  void importPaths(const std::vector<std::string>&, const std::string&) override {}
  void exportEntries(const std::vector<std::string>&, std::function<void(std::vector<contracts::DiskExportItem>)> done) override {
    if (done) done({});
  }
  void createImage(const std::string& directory, const std::string& kind, std::function<void(const std::string&)> onCreated) override {
    const std::string path = directory.empty() ? "新建镜像.dsk" : directory + "/新建镜像.dsk";
    createdImages.push_back(kind);
    contracts::DiskTreeNode node;
    node.path = path;
    node.name = "新建镜像.dsk";
    node.kind = contracts::kKindFloppy;
    treeView.nodes.push_back(node);
    if (onCreated) onCreated(path);
    notify();
  }
  void loadIntoDrive(const std::string& path, int drive) override { loaded.emplace_back(path, drive); }
  void reveal(const std::string& path) override { revealed.push_back(path); }
  void runCartridge(const std::string&) override {}
  void loadTape(const std::string&) override {}
  void openFile(const std::string&) override {}
  void renameItem(const std::string& path, const std::string& newName) override {
    renames.emplace_back(path, newName);
    for (auto& node : treeView.nodes) {
      if (node.path == path) {
        node.name = newName;
        node.path = path.substr(0, path.find_last_of('/') + 1) + newName;
      }
    }
    notify();
  }
  void removeItems(const std::vector<std::string>&) override {}
  void moveItems(const std::vector<std::string>& paths, const std::string& target) override { moved.emplace_back(paths, target); }
  void makeItemFolder(const std::string& parent, std::function<void(const std::string&)> onCreated) override {
    const std::string path = parent.empty() ? "新建文件夹" : parent + "/新建文件夹";
    createdFolders.push_back(path);
    contracts::DiskTreeNode node;
    node.path = path;
    node.name = "新建文件夹";
    node.directory = true;
    node.kind = "folder";
    treeView.nodes.push_back(node);
    if (onCreated) onCreated(path);
    notify();
  }
  void cutItems(const std::vector<std::string>&) override {}
  void copyItems(const std::vector<std::string>&) override {}
  void pasteItems(const std::string&) override {}
  void copyInPaths(const std::vector<std::string>& paths, const std::string& targetFolder) override { copiedIn.emplace_back(paths, targetFolder); }
  bool hasItemClipboard() const override { return false; }
  std::vector<std::string> cutItemPaths() const override { return {}; }
  std::function<void()> subscribe(std::function<void()> handler) override {
    handlers_.push_back(std::move(handler));
    return [this] { handlers_.clear(); };
  }

  void notify() {
    for (const auto& handler : handlers_) handler();
  }

 private:
  std::vector<std::function<void()>> handlers_;
};

/** 拖放宿主的替身：只记下发起的拖动。 */
class FakeFileManagerDragHost final : public contracts::FileManagerDragHost {
 public:
  int drags{0};
  /** 拖出真实文件的记录：每次的路径列表。 */
  std::vector<std::vector<std::string>> pathDrags;
  /** 拖放进行期间要做的事（真实的拖放会在这期间把拖动经过与放下交给窗口）。 */
  std::function<void()> duringPathDrag;
  void startDrag(const std::vector<contracts::DiskExportItem>&, std::uint64_t) override { ++drags; }
  void startPathDrag(const std::vector<std::string>& paths, std::uint64_t) override {
    pathDrags.push_back(paths);
    if (duringPathDrag) duringPathDrag();
  }
};

}  // namespace ember::win32::test