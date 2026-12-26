/*
 * ------------------------------------------------------------------------
 * 名称：machine-handlers.cpp
 * 说明：machines 模块的外壳请求处理的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-25
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "entry/machines/machine-handlers.hpp"

#include <cstdint>
#include <limits>

#include "entry/main-requests/param-reader.hpp"
#include "shared/i18n/i18n.hpp"

namespace ember::win32::entry {

using ::ember::i18n::tr;
using ::ember::i18n::trf;

MainRequestHandlers createMachineHandlers(MachineDependencies dependencies) {
  MainRequestHandlers handlers;

  handlers["machines.openRom"] = [dependencies](const nlohmann::json& params, contracts::CoreReplyHandler done) {
    const ParamReader reader(params, {"machine"});
    const std::string machine = reader.requiredString("machine");
    const auto path = dependencies.dialog.pickFile({tr("添加 ROM"), {{tr("ROM 文件"), {"rom"}}}, "rom", dependencies.romDirectoryPath});
    if (!path) {
      done(contracts::CoreReply::success({{"canceled", true}}));
      return;
    }
    dependencies.core.request("machines.setRom", nlohmann::json{{"machine", machine}, {"path", *path}}, [done](contracts::CoreReply reply) {
      done(reply.ok ? contracts::CoreReply::success({{"canceled", false}, {"machine", reply.result.value("machine", nlohmann::json(nullptr))}}) : std::move(reply));
    });
  };

  handlers["machines.openCardRom"] = [dependencies](const nlohmann::json& params, contracts::CoreReplyHandler done) {
    const ParamReader reader(params, {"machine", "slot"});
    const std::string machine = reader.requiredString("machine");
    const std::int64_t slot = reader.requiredInteger("slot", 1, std::numeric_limits<std::int32_t>::max());
    const auto path = dependencies.dialog.pickFile({tr("导入卡 ROM"), {{tr("卡 ROM 文件"), {"rom"}}}, "cardRom", dependencies.romDirectoryPath + "\\" + machine + "\\cards"});
    if (!path) {
      done(contracts::CoreReply::success({{"canceled", true}}));
      return;
    }
    dependencies.core.request("machines.importCardRom", nlohmann::json{{"machine", machine}, {"slot", slot}, {"path", *path}}, [done](contracts::CoreReply reply) {
      done(reply.ok ? contracts::CoreReply::success({{"canceled", false}, {"slots", reply.result.value("slots", nlohmann::json::array())}}) : std::move(reply));
    });
  };

  handlers["machines.openRoms"] = [dependencies](const nlohmann::json& params, contracts::CoreReplyHandler done) {
    const ParamReader reader(params, {});
    const auto path = dependencies.dialog.pickDirectory({tr("从目录添加 ROM"), "romFolder"});
    if (!path) {
      done(contracts::CoreReply::success({{"canceled", true}}));
      return;
    }
    dependencies.core.request("machines.setRoms", nlohmann::json{{"path", *path}}, [done](contracts::CoreReply reply) {
      if (!reply.ok) {
        done(std::move(reply));
        return;
      }
      done(contracts::CoreReply::success({{"canceled", false}, {"added", reply.result.value("added", nlohmann::json::array())}, {"versions", reply.result.value("versions", 0)}, {"cards", reply.result.value("cards", 0)}, {"skipped", reply.result.value("skipped", nlohmann::json::array())}}));
    });
  };

  handlers["machines.openRomDirectory"] = [dependencies](const nlohmann::json& params, contracts::CoreReplyHandler done) {
    const ParamReader reader(params, {});
    const std::string error = dependencies.romDirectory.open();
    done(error.empty() ? contracts::CoreReply::success(nlohmann::json::object()) : contracts::CoreReply::failure("machines.romDirectoryUnavailable", trf("无法打开 ROM 目录：{error}", {{"error", error}})));
  };

  handlers["machines.downloadRoms"] = [dependencies](const nlohmann::json& params, contracts::CoreReplyHandler done) {
    const ParamReader reader(params, {});
    // 下载解包在工作线程，结果回到界面线程；无论成功失败都删临时文件
    dependencies.romArchive.fetch([dependencies, done](const contracts::RomArchiveResult& result) {
      if (!result.ok) {
        dependencies.romArchive.discard();
        done(contracts::CoreReply::failure("machines.downloadFailed", result.error));
        return;
      }
      dependencies.core.request("machines.setRoms", nlohmann::json{{"path", result.directory}}, [dependencies, done](contracts::CoreReply reply) {
        dependencies.romArchive.discard();
        done(std::move(reply));
      });
    });
  };

  return handlers;
}

}  // namespace ember::win32::entry
