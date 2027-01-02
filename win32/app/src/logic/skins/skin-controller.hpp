/*
 * ------------------------------------------------------------------------
 * 名称：skin-controller.hpp
 * 说明：电视皮肤模块的控制器：管理皮肤列表与当前选用的皮肤（解码图片、
 *       记住选择），给运行模块提供当前皮肤，给对话框提供模型（导入图片或皮肤包、导出皮肤包、
 *       删除、改名、屏幕区域与指示灯的各项设置、预览图上的拖动）。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-20
 * 备注：选中的皮肤就是正在使用与编辑的皮肤，
 *       改动立即保存并通知订阅者（运行模块据此更新主窗口里的画面）；
 *       只有选中的皮肤才在内存里放着解码后的图片，换选时释放其他的；
 *       图片读不出时当作没有皮肤，并用外壳通知说明；
 *       拖动过程中只更新内存里的配置，拖动结束才保存；
 *       规则见 skin-rules.hpp 与 docs/05-界面.md 第 4.10 节。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "contracts/shell/confirmation.hpp"
#include "contracts/shell/file-dialog.hpp"
#include "contracts/shell/shell-registry.hpp"
#include "contracts/skins/image-decoder.hpp"
#include "contracts/skins/skin-frame-source.hpp"
#include "contracts/skins/skin-manager-model.hpp"
#include "contracts/skins/skin-package.hpp"
#include "contracts/skins/skin-source.hpp"
#include "contracts/skins/skin-store.hpp"
#include "logic/skins/skin-rules.hpp"

namespace ember::win32::logic {

/** 电视皮肤模块的控制器。 */
class SkinController final : public contracts::SkinSource, public contracts::SkinManagerModel {
 public:
  /**
   * @param store 皮肤存储。
   * @param decoder 图片解码。
   * @param packages 皮肤包的打包与解包。
   * @param dialog 文件选择窗口：导入时请用户选图片或皮肤包，导出时请用户选保存位置。
   * @param confirmation 确认询问：删除皮肤前问用户。
   */
  SkinController(contracts::SkinStore& store, contracts::ImageDecoder& decoder, contracts::SkinPackageCodec& packages, contracts::FileDialog& dialog, contracts::Confirmation& confirmation);

  /**
   * 接上外壳：失败时用外壳通知说明。
   * @returns 断开的函数。
   */
  std::function<void()> attach(contracts::ShellApi& shell);

  /** 接上正在运行的画面的来源（预览里画真实的画面），必须比控制器活得久；不接就没有真实画面。 */
  void setFrameSource(contracts::SkinFrameSource& source) { frameSource_ = &source; }

  /** 菜单里列出的皮肤（不含“无”），标出选中的。 */
  [[nodiscard]] std::vector<contracts::SkinListItem> menuSkins() const;

  // ---- SkinSource ----
  [[nodiscard]] std::shared_ptr<const shared::SkinPackage> current() const override { return current_; }

  // ---- SkinManagerModel ----
  [[nodiscard]] contracts::SkinManagerView view() const override;
  void selectSkin(const std::string& id) override;
  void addSkin() override;
  void importSkin() override;
  void exportSelected() override;
  void removeSelected() override;
  void restoreSelected() override;
  void rename(const std::string& name) override;
  void setLockRatio(bool lock) override;
  void setScreenRoundness(int value) override;
  void setScreenBendX(int value) override;
  void setScreenBendY(int value) override;
  void setBezelLightStrength(int value) override;
  void setBezelLightSpread(int value) override;
  void setLedEnabled(bool enabled) override;
  void setLedShape(shared::SkinLedShape shape) override;
  void setLedSize(int value) override;
  void setLedColor(shared::SkinLedColor color) override;
  [[nodiscard]] contracts::SkinHit hit(double x, double y, double tolerance) const override;
  void beginDrag(const contracts::SkinHit& hit, double x, double y) override;
  void dragTo(double x, double y) override;
  void endDrag() override;
  [[nodiscard]] std::shared_ptr<const contracts::SkinPreviewBitmap> previewBitmap(int maxWidth, int maxHeight) const override;
  [[nodiscard]] std::shared_ptr<const contracts::SkinPreviewBitmap> liveFrame() const override { return frameSource_ != nullptr ? frameSource_->latestFrame() : nullptr; }
  [[nodiscard]] std::function<void()> subscribe(std::function<void()> handler) override;

 private:
  /** 一个皮肤：配置、是否内置、解码后的图片（只有选中的才有）。 */
  struct Entry {
    shared::SkinConfig config;
    bool builtIn{false};
    std::shared_ptr<const shared::SkinImage> image;
    bool imageFailed{false};
  };
  /** 预览位图的缓存：同一张图、同一个大小不重复缩小。 */
  struct PreviewCache {
    std::shared_ptr<const shared::SkinImage> image;
    int width{0};
    int height{0};
    std::shared_ptr<const contracts::SkinPreviewBitmap> bitmap;
  };

  void reloadEntries();
  [[nodiscard]] Entry* selectedEntry();
  [[nodiscard]] const Entry* selectedEntry() const;
  /** 解出选中皮肤的图片；读不出来时用通知说明。 */
  void ensureImage(Entry& entry);
  void rebuildCurrent();
  void changed();
  /** 把用户选的图片文件添加为新皮肤并选用。 */
  void addPicture(const std::string& path);
  /** 把用户选的皮肤包导入为新皮肤并选用。 */
  void importPackage(const std::string& path);
  /** 把解码好的图片与配置作为新的用户皮肤存起来并选用。 */
  void addAndSelect(shared::SkinConfig config, const std::vector<std::uint8_t>& bytes, shared::SkinImage image);
  /** 用修改后的配置替换选中的用户皮肤；persist 为真时写盘，失败用通知说明。 */
  void commit(shared::SkinConfig config, bool persist);
  void report(const std::string& text);
  [[nodiscard]] int imageWidth() const;
  [[nodiscard]] int imageHeight() const;

  contracts::SkinStore& store_;
  contracts::ImageDecoder& decoder_;
  contracts::SkinPackageCodec& packages_;
  contracts::FileDialog& dialog_;
  contracts::Confirmation& confirmation_;
  contracts::ShellApi* shell_{nullptr};
  contracts::SkinFrameSource* frameSource_{nullptr};
  std::vector<Entry> entries_;
  std::string selected_;
  std::shared_ptr<const shared::SkinPackage> current_;
  bool lockRatio_{true};
  std::optional<SkinDragState> drag_;
  mutable PreviewCache preview_;
  std::map<int, std::function<void()>> listeners_;
  int nextListener_{1};
};

}  // namespace ember::win32::logic
