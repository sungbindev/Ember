/*
 * ------------------------------------------------------------------------
 * 名称：skin-store.hpp
 * 说明：电视皮肤的存储：列出皮肤、读出皮肤图片、读用户选的图片或皮肤包文件、
 *       新增、保存、删除用户皮肤、把皮肤包写到用户选的路径，以及记住当前选用的皮肤。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-13
 * 备注：皮肤分内置的（随程序，只读）与用户的（在用户数据目录里，
 *       每个皮肤一个文件夹：skin.json 加图片）；
 *       业务代码只经标识引用皮肤，不接触磁盘路径；
 *       读文件与写文件的路径只来自用户在系统文件选择窗口里的选择；具体实现在 infra/skins。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "shared/skin/skin-config.hpp"

namespace ember::win32::contracts {

/** 电视皮肤的存储。 */
class SkinStore {
 public:
  virtual ~SkinStore() = default;

  /** 全部皮肤的配置：内置的在前，用户的按名字排序；配置或图片读不出的皮肤不在其中。 */
  [[nodiscard]] virtual std::vector<shared::SkinConfig> list() = 0;

  /** 是否内置皮肤。 */
  [[nodiscard]] virtual bool isBuiltIn(const std::string& id) const = 0;

  /** 内置皮肤的设置是否被用户改过（有存下来的修改）；用户皮肤总是否。 */
  [[nodiscard]] virtual bool isModified(const std::string& id) const = 0;

  /** 读出一个皮肤的图片文件内容；读不出时没有值。 */
  [[nodiscard]] virtual std::optional<std::vector<std::uint8_t>> readImage(const std::string& id) = 0;

  /**
   * 读出用户选的图片文件：检查扩展名与大小。
   * @param path 用户在文件选择窗口里选的路径。
   * @param error 失败时的说明（面向用户）。
   */
  [[nodiscard]] virtual std::optional<std::vector<std::uint8_t>> readFile(const std::string& path, std::string& error) = 0;

  /**
   * 读出用户选的皮肤包文件：检查扩展名与大小。
   * @param path 用户在文件选择窗口里选的路径。
   * @param error 失败时的说明（面向用户）。
   */
  [[nodiscard]] virtual std::optional<std::vector<std::uint8_t>> readPackageFile(const std::string& path, std::string& error) = 0;

  /**
   * 把皮肤包写到用户选的路径：先写同目录的临时文件再改名，已有的同名文件被替换。
   * @param error 失败时的说明（面向用户）。
   */
  [[nodiscard]] virtual bool writePackageFile(const std::string& path, const std::vector<std::uint8_t>& content, std::string& error) = 0;

  /** 一个新的、没被占用的用户皮肤标识。 */
  [[nodiscard]] virtual std::string newId() = 0;

  /** 新增用户皮肤：写下配置与图片；失败时没有留下任何文件。 */
  [[nodiscard]] virtual bool add(const shared::SkinConfig& config, const std::vector<std::uint8_t>& image, std::string& error) = 0;

  /** 保存皮肤的配置；内置皮肤的修改另存在用户目录里，图片仍用内置的。 */
  [[nodiscard]] virtual bool save(const shared::SkinConfig& config, std::string& error) = 0;

  /** 把内置皮肤还原成默认配置（丢掉存下来的修改）；不是内置皮肤时失败。 */
  [[nodiscard]] virtual bool restore(const std::string& id, std::string& error) = 0;

  /** 删除用户皮肤（含图片）；内置皮肤不能删除。 */
  [[nodiscard]] virtual bool remove(const std::string& id, std::string& error) = 0;

  /** 当前选用的皮肤标识；空串是不使用皮肤。 */
  [[nodiscard]] virtual std::string selected() = 0;

  /** 记住选用的皮肤；空串是不使用。 */
  virtual void select(const std::string& id) = 0;
};

}  // namespace ember::win32::contracts
