/*
 * ------------------------------------------------------------------------
 * 名称：fake-cheats-model.hpp
 * 说明：金手指对话框测试用的假模型：记下操作，内容由测试直接改。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-10
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <functional>
#include <map>
#include <string>
#include <vector>

#include "contracts/cheats/cheats-model.hpp"

namespace ember::win32::test {

/** 假的金手指模型。 */
class FakeCheats final : public contracts::CheatsModel {
 public:
  contracts::CheatsView current;
  std::vector<std::string> calls;
  contracts::CheatDraft savedDraft;
  contracts::CheatSearchInput lastSearch;
  std::map<int, std::function<void()>> handlers;

  [[nodiscard]] contracts::CheatsView view() const override { return current; }
  void setMasterEnabled(bool enabled) override { calls.push_back(enabled ? "master on" : "master off"); }
  void setEnabled(int id, bool enabled) override { calls.push_back("enable " + std::to_string(id) + (enabled ? " on" : " off")); }
  void remove(int id) override { calls.push_back("remove " + std::to_string(id)); }
  void clearAll() override { calls.push_back("clear"); }
  void beginAdd() override { calls.push_back("add"); }
  void beginEdit(int id) override { calls.push_back("edit " + std::to_string(id)); }
  void beginAddFromMatch(int address, int width) override { calls.push_back("addFromMatch " + std::to_string(address) + " " + std::to_string(width)); }
  void cancelEditor() override { calls.push_back("cancel"); }
  contracts::CheatDraftCheck save(const contracts::CheatDraft& draft) override {
    calls.push_back("save");
    savedDraft = draft;
    return nextCheck;
  }
  void importFile() override { calls.push_back("import"); }
  void exportFile() override { calls.push_back("export"); }
  contracts::CheatSearchCheck searchStart(const contracts::CheatSearchInput& input) override {
    calls.push_back("searchStart");
    lastSearch = input;
    return {};
  }
  contracts::CheatSearchCheck searchFilter(const contracts::CheatSearchInput& input) override {
    calls.push_back("searchFilter");
    lastSearch = input;
    return {};
  }
  void searchClose() override { calls.push_back("searchClose"); }
  [[nodiscard]] std::function<void()> subscribe(std::function<void()> handler) override {
    const int id = static_cast<int>(handlers.size()) + 1;
    handlers[id] = std::move(handler);
    return [this, id] { handlers.erase(id); };
  }
  void notify() {
    const auto copy = handlers;
    for (const auto& [id, handler] : copy) handler();
  }

  /** 下一次保存返回的检查结果。 */
  contracts::CheatDraftCheck nextCheck;
};

/** 表格里的一行金手指。 */
inline contracts::CheatRow cheatRow(int id, const std::string& name, bool patch, bool enabled) {
  contracts::CheatRow result;
  result.id = id;
  result.name = name;
  result.patch = patch;
  result.enabled = enabled;
  result.kind = patch ? "补丁" : "冻结";
  result.address = "$0075";
  result.value = "99 ($63)";
  return result;
}

}  // namespace ember::win32::test
