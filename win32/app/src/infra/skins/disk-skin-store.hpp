/*
 * ------------------------------------------------------------------------
 * 名称：disk-skin-store.hpp
 * 说明：电视皮肤存储的实现：内置皮肤读自随程序嵌入的资源包（skins/<id>/skin.json 与图片），
 *       用户皮肤放在用户数据目录的 skins/<id>/ 文件夹里（skin.json 与图片），
 *       选用的皮肤记在 skins/selection.json。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-13
 * 备注：标识与图片文件名都按 shared/skin 的规则校验，磁盘路径只由校验过的标识与文件名拼出；
 *       写 skin.json 先写同目录的临时文件再改名，写到一半断电不会留下半个文件；
 *       资源包与选用记录的文件存储由组装根注入，必须比本对象活得久。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "contracts/resources/resource-archive.hpp"
#include "contracts/skins/skin-store.hpp"
#include "platform/files/json-file-store.hpp"

namespace ember::win32::infra {

/** 存在磁盘与资源包里的电视皮肤。 */
class DiskSkinStore final : public contracts::SkinStore {
 public:
  /**
   * @param directory 用户皮肤所在的目录（用户数据目录下的 skins）。
   * @param builtIn 资源包，内置皮肤读自它；为空时没有内置皮肤。
   * @param selection 记录选用皮肤的文件存储。
   */
  DiskSkinStore(std::filesystem::path directory, const contracts::ResourceArchive* builtIn, platform::JsonFileStore& selection);

  [[nodiscard]] std::vector<shared::SkinConfig> list() override;
  [[nodiscard]] bool isBuiltIn(const std::string& id) const override;
  [[nodiscard]] bool isModified(const std::string& id) const override;
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> readImage(const std::string& id) override;
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> readFile(const std::string& path, std::string& error) override;
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> readPackageFile(const std::string& path, std::string& error) override;
  [[nodiscard]] bool writePackageFile(const std::string& path, const std::vector<std::uint8_t>& content, std::string& error) override;
  [[nodiscard]] std::string newId() override;
  [[nodiscard]] bool add(const shared::SkinConfig& config, const std::vector<std::uint8_t>& image, std::string& error) override;
  [[nodiscard]] bool save(const shared::SkinConfig& config, std::string& error) override;
  [[nodiscard]] bool restore(const std::string& id, std::string& error) override;
  [[nodiscard]] bool remove(const std::string& id, std::string& error) override;
  [[nodiscard]] std::string selected() override;
  void select(const std::string& id) override;

 private:
  [[nodiscard]] std::vector<shared::SkinConfig> builtInConfigs() const;
  [[nodiscard]] std::vector<shared::SkinConfig> userConfigs() const;
  [[nodiscard]] std::optional<shared::SkinConfig> configOf(const std::string& id) const;
  [[nodiscard]] std::optional<shared::SkinConfig> builtInConfig(const std::string& id) const;
  [[nodiscard]] std::optional<shared::SkinConfig> userConfig(const std::string& id) const;
  [[nodiscard]] bool writeConfig(const shared::SkinConfig& config, std::string& error) const;

  std::filesystem::path directory_;
  const contracts::ResourceArchive* builtIn_;
  platform::JsonFileStore& selection_;
  unsigned counter_{0};
};

}  // namespace ember::win32::infra
