/*
 * ------------------------------------------------------------------------
 * 名称：media-handlers.cpp
 * 说明：media 模块的外壳请求处理的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-19
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "entry/media/media-handlers.hpp"

#include <functional>
#include <vector>

#include "entry/main-requests/dropped-path.hpp"
#include "entry/main-requests/param-reader.hpp"
#include "shared/i18n/i18n.hpp"

namespace ember::win32::entry {

using ::ember::i18n::tr;
using ::ember::i18n::trf;

namespace {

/** 软盘镜像常见的扩展名。 */
const std::vector<std::string> kFloppyExtensions{"img", "ima", "vfd", "dsk", "flp", "do", "po", "d13", "2mg", "2img", "nib", "woz"};
/** 磁带可以用的声音文件扩展名（ffmpeg 能解码的常见格式）。 */
const std::vector<std::string> kSoundExtensions{"m4a", "mp3", "wav", "aac", "flac", "ogg", "opus", "mp4", "mka"};

constexpr const char* kDroppedNotFound = "media.droppedNotFound";
constexpr const char* kPrinterDirectoryUnavailable = "media.printerDirectoryUnavailable";
constexpr const char* kPhysicalAttached = "media.physicalAttached";

/** 磁带机已接入物理设备时的错误说明：action 是要做的事，如“载入磁带”。 */
std::string physicalAttachedText(const std::string& action) { return trf("磁带机已接入物理设备，不能{action}；在“设置→设备接入”里改回虚拟磁带机后使用", {{"action", action}}); }

/** 读出 media.tapeStatus 回复里磁带机是否接入了物理设备。 */
bool tapePhysical(const contracts::CoreReply& reply) {
  if (!reply.ok || !reply.result.is_object() || !reply.result.contains("status") || !reply.result["status"].is_object()) return false;
  const auto& status = reply.result["status"];
  return status.contains("physical") && status["physical"].is_object() && status["physical"].value("attached", false);
}

/** 先读磁带机的状态：已接入物理设备时直接回复错误（不弹出系统窗口），读不到状态时原样回复这个错误，否则继续 proceed。 */
void unlessTapePhysical(contracts::CoreGateway& core, const std::string& action, contracts::CoreReplyHandler done, std::function<void()> proceed) {
  core.request("media.tapeStatus", nlohmann::json::object(), [action, done = std::move(done), proceed = std::move(proceed)](contracts::CoreReply current) {
    if (!current.ok) {
      done(std::move(current));
      return;
    }
    if (tapePhysical(current)) {
      done(contracts::CoreReply::failure(kPhysicalAttached, physicalAttachedText(action)));
      return;
    }
    proceed();
  });
}

/** 选择文件或取拖入的文件：取消时 canceled 为 true，拖入的文件找不到时直接回复错误。 */
enum class PickOutcome { Picked, Canceled, DroppedMissing };

PickOutcome pick(contracts::FileDialog& dialog, const contracts::DroppedFilesService& dropped, const std::optional<std::int64_t>& droppedId, const std::vector<std::string>& extensions,
                 const contracts::FileDialogOptions& options, std::string& path) {
  if (droppedId) {
    const auto resolved = resolveDroppedPath(dropped, *droppedId, extensions);
    if (!resolved) return PickOutcome::DroppedMissing;
    path = *resolved;
    return PickOutcome::Picked;
  }
  const auto picked = dialog.pickFile(options);
  if (!picked) return PickOutcome::Canceled;
  path = *picked;
  return PickOutcome::Picked;
}

/** 核心回复里的状态包装成“已选择”的结果。 */
contracts::CoreReply withStatus(contracts::CoreReply reply) {
  if (!reply.ok) return reply;
  return contracts::CoreReply::success({{"canceled", false}, {"status", reply.result.value("status", nlohmann::json(nullptr))}});
}

}  // namespace

MainRequestHandlers createMediaHandlers(MediaDependencies dependencies) {
  MainRequestHandlers handlers;

  handlers["media.openFloppy"] = [dependencies](const nlohmann::json& params, contracts::CoreReplyHandler done) {
    const ParamReader reader(params, {"drive", "droppedId"});
    const std::int64_t drive = reader.requiredInteger("drive", 0, 3);
    const auto droppedId = reader.integer("droppedId", 1, INT64_MAX);
    std::string path;
    switch (pick(dependencies.dialog, dependencies.dropped, droppedId, kFloppyExtensions, {tr("载入软盘镜像"), {{tr("软盘镜像"), kFloppyExtensions}, {tr("所有文件"), {"*"}}}, "floppy" + std::to_string(drive)}, path)) {
      case PickOutcome::DroppedMissing:
        done(contracts::CoreReply::failure(kDroppedNotFound, tr("拖入的文件已失效或不是软盘镜像，请重新拖入")));
        return;
      case PickOutcome::Canceled:
        done(contracts::CoreReply::success({{"canceled", true}}));
        return;
      case PickOutcome::Picked:
        break;
    }
    dependencies.core.request("media.floppyInsert", nlohmann::json{{"drive", drive}, {"path", path}}, [done](contracts::CoreReply reply) { done(withStatus(std::move(reply))); });
  };

  handlers["media.openTape"] = [dependencies](const nlohmann::json& params, contracts::CoreReplyHandler done) {
    const ParamReader reader(params, {"droppedId"});
    const auto droppedId = reader.integer("droppedId", 1, INT64_MAX);
    // 磁带机接入了物理设备时，在弹出文件选择窗口之前就拒绝
    unlessTapePhysical(dependencies.core, tr("载入磁带"), done, [dependencies, droppedId, done] {
      std::string path;
      switch (pick(dependencies.dialog, dependencies.dropped, droppedId, kSoundExtensions, {tr("载入磁带"), {{tr("声音文件"), kSoundExtensions}, {tr("所有文件"), {"*"}}}, "tape"}, path)) {
        case PickOutcome::DroppedMissing:
          done(contracts::CoreReply::failure(kDroppedNotFound, tr("拖入的文件已失效或不是声音文件，请重新拖入")));
          return;
        case PickOutcome::Canceled:
          done(contracts::CoreReply::success({{"canceled", true}}));
          return;
        case PickOutcome::Picked:
          break;
      }
      dependencies.core.request("media.tapeLoad", nlohmann::json{{"path", path}}, [done](contracts::CoreReply reply) { done(withStatus(std::move(reply))); });
    });
  };

  handlers["media.openTapeRecording"] = [dependencies](const nlohmann::json& params, contracts::CoreReplyHandler done) {
    const ParamReader reader(params, {});
    // 磁带机里已有磁带时不弹窗口，直接在这盘磁带上从当前位置开始录；没有磁带时选择录音文件，录成一盘新磁带
    dependencies.core.request("media.tapeStatus", nlohmann::json::object(), [dependencies, done](contracts::CoreReply current) {
      if (!current.ok) {
        done(std::move(current));
        return;
      }
      if (tapePhysical(current)) {
        // 物理接入时录音总是选保存文件，把声音输入录成 WAV
        const auto capturePath = dependencies.dialog.pickSaveFile({tr("保存录音"), {{tr("WAV 声音文件"), {"wav"}}}, "tapeRecording"});
        if (!capturePath) {
          done(contracts::CoreReply::success({{"canceled", true}}));
          return;
        }
        dependencies.core.request("media.tapeRecord", nlohmann::json{{"path", *capturePath}}, [done](contracts::CoreReply reply) { done(withStatus(std::move(reply))); });
        return;
      }
      const bool loaded = current.result.is_object() && current.result.contains("status") && current.result["status"].is_object() && current.result["status"].value("loaded", false);
      if (loaded) {
        dependencies.core.request("media.tapeRecord", nlohmann::json::object(), [done](contracts::CoreReply reply) { done(withStatus(std::move(reply))); });
        return;
      }
      const auto path = dependencies.dialog.pickSaveFile({tr("保存录音"), {{tr("WAV 声音文件"), {"wav"}}}, "tapeRecording"});
      if (!path) {
        done(contracts::CoreReply::success({{"canceled", true}}));
        return;
      }
      dependencies.core.request("media.tapeRecord", nlohmann::json{{"path", *path}}, [done](contracts::CoreReply reply) { done(withStatus(std::move(reply))); });
    });
  };

  handlers["media.openPrinterDirectory"] = [dependencies](const nlohmann::json& params, contracts::CoreReplyHandler done) {
    const ParamReader reader(params, {});
    // 目录取自核心当前的打印机状态，界面不能指定
    dependencies.core.request("media.printerStatus", nlohmann::json::object(), [dependencies, done](contracts::CoreReply current) {
      if (!current.ok) {
        done(std::move(current));
        return;
      }
      const std::string directory = current.result.is_object() && current.result.contains("status") && current.result["status"].is_object() ? current.result["status"].value("directory", std::string()) : std::string();
      if (directory.empty()) {
        done(contracts::CoreReply::failure(kPrinterDirectoryUnavailable, tr("无法打开图片目录：读不到打印机的保存位置")));
        return;
      }
      const std::string error = dependencies.directories.open(directory);
      done(error.empty() ? contracts::CoreReply::success(nlohmann::json::object()) : contracts::CoreReply::failure(kPrinterDirectoryUnavailable, trf("无法打开图片目录：{error}", {{"error", error}})));
    });
  };

  return handlers;
}

}  // namespace ember::win32::entry
