/*
 * ------------------------------------------------------------------------
 * 名称：media.cpp
 * 说明：介质模块的登记：创建盘片镜像文件的磁盘存取、磁带文件的磁盘存取（FFmpeg 库解码）、打印页的 PNG 与 PDF 保存及介质服务，登记“打印机”分组的设置项与 media.* 请求，把打印机输出的接收方绑定到运行模块创建的转接对象上。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-15
 * 备注：取用 preferences 与 runtime 模块的服务，须排在它们之后登记；打印页的保存目录读首选项 printer.outputDirectory，为空时用用户数据目录下的 printer-output；
 *       每输出一页读取一次，所以修改后立即生效；盘片镜像的自动写回与镜像文件被外部修改的同步由介质服务订阅驱动器的修改通知与系统的文件变化通知（在这里注入）完成，核心停止时先写回再停模拟线程。
 * ------------------------------------------------------------------------
 */

#include "bootstrap/modules/media.hpp"

#include <memory>
#include <chrono>
#include <string>
#include <variant>

#include "bootstrap/machines/common/floppy-activity-relay.hpp"
#include "bootstrap/machines/common/pc-link-host-relay.hpp"
#include "bootstrap/machines/common/printer-output-relay.hpp"
#include "contracts/devices/device-service.hpp"
#include "contracts/machines/generated/machines.hpp"
#include "contracts/hardware/floppy-drive.hpp"
#include "contracts/hardware/tape-deck.hpp"
#include "contracts/media/media-service.hpp"
#include "contracts/preferences/preference-service.hpp"
#include "contracts/runtime/runtime-service.hpp"
#include "infra/media/disk-floppy-image-store.hpp"
#include "infra/media/disk-tape-store.hpp"
#include "infra/media/pclink-directory.hpp"
#include "infra/media/pdf-printer-page-store.hpp"
#include "infra/media/png-printer-page-store.hpp"
#include "logic/media/media-manager.hpp"
#include "logic/media/printer-service.hpp"
#include "platform/files/os-file-watch.hpp"
#include "requests/media/media-requests.hpp"
#include "shared/errors/core-error.hpp"
#include "shared/i18n/i18n.hpp"

namespace ember::bootstrap {

using ::ember::i18n::trNoop;

using ::ember::i18n::tr;

using ::ember::i18n::trf;

namespace {

void registerPrinterSettings(contracts::preferences::PreferenceService& service) {
  namespace api = contracts::preferences;
  service.addGroup({contracts::media::SETTING_PRINTER_GROUP, trNoop("打印机")});
  service.addSetting({.id = contracts::media::SETTING_PRINTER_OUTPUT_DIRECTORY,
                      .group = contracts::media::SETTING_PRINTER_GROUP,
                      .label = trNoop("输出保存位置"),
                      .description = trNoop("打印机输出的每一页保存成 PNG 图片或 PDF 文件（格式在打印机面板里选），文件名按日期时间自动生成；留空时保存在用户数据目录下的 printer-output。"),
                      .kind = api::SettingKind::Text,
                      .maxLength = 260,
                      .picker = "directory",
                      .defaultValue = std::string()});
}

/** 登记 PC 通讯电缆共享目录的设置与读取请求。 */
void addPcLinkDirectoryRequests(platform::RequestRouter& router, const std::shared_ptr<infra::media::PcLinkDirectory>& directory) {
  namespace contract = contracts::machines;
  router.add("machines", contract::MACHINES_SET_PC_LINK_DIRECTORY_REQUEST, [directory](const nlohmann::json& params, const platform::CancellationToken&) {
    const auto parsed = contract::parseMachinesSetPcLinkDirectoryParams(params, "params");
    directory->setRoot(parsed.path);
    if (!parsed.path.empty() && !directory->ready()) {
      throw shared::CoreError("machines.pcLinkDirectoryInvalid", trf("共享目录不存在或不是目录：{path}", {{"path", parsed.path}}));
    }
    return nlohmann::json(contract::MachinesSetPcLinkDirectoryResult{directory->root()});
  });
  router.add("machines", contract::MACHINES_GET_PC_LINK_DIRECTORY_REQUEST, [directory](const nlohmann::json& params, const platform::CancellationToken&) {
    static_cast<void>(contract::parseMachinesGetPcLinkDirectoryParams(params, "params"));
    return nlohmann::json(contract::MachinesGetPcLinkDirectoryResult{directory->root()});
  });
}

}  // namespace

void registerMedia(ModuleRegistry& registry) {
  auto preferences = registry.services.require<contracts::preferences::PreferenceService>();
  registerPrinterSettings(*preferences);

  const auto userData = registry.userDataPath;
  const auto printerDirectory = [preferences, userData] {
    const auto value = preferences->value(contracts::media::SETTING_PRINTER_OUTPUT_DIRECTORY);
    const auto* text = std::get_if<std::string>(&value);
    if (text != nullptr && !text->empty()) return *text;
    const auto fallback = (userData / "printer-output").u8string();
    return std::string(fallback.begin(), fallback.end());
  };
  auto printer = std::make_shared<logic::media::PrinterService>(std::make_shared<infra::media::PngPrinterPageStore>(), std::make_shared<infra::media::PdfPrinterPageStore>(), printerDirectory, registry.events,
                                                                registry.errors);
  registry.services.require<PrinterOutputRelay>()->bind(printer);

  /* PC 通讯电缆的共享目录：绑定到运行模块创建的转接对象，界面选目录时经 machines.setPcLinkDirectory 设置根部。 */
  auto pcLinkDirectory = std::make_shared<infra::media::PcLinkDirectory>();
  registry.services.require<PcLinkHostRelay>()->bind(pcLinkDirectory);
  addPcLinkDirectoryRequests(registry.requests, pcLinkDirectory);

  auto service = std::make_shared<logic::media::MediaManager>(std::make_shared<infra::media::DiskFloppyImageStore>(), std::make_shared<infra::media::DiskTapeStore>(registry.errors),
                                                              registry.services.require<contracts::runtime::RuntimeService>(), registry.events, printer,
                                                              registry.services.require<contracts::hardware::TapeControl>(),
                                                              registry.services.require<contracts::hardware::FloppyDrives>()->units,
                                                              registry.errors, platform::createOsFileWatchFactory(), true, std::chrono::seconds(5),
                                                              registry.services.require<contracts::devices::DeviceService>());
  registry.services.provide<contracts::media::MediaService>(service);
  registry.services.require<FloppyActivityRelay>()->bind(service);
  requests::media::addMediaRequests(registry.requests, service);
  // 后登记的先停：本模块排在运行模块之后，所以核心停止时先把未写回的盘片修改写回，再停模拟线程。
  registry.stopHandlers.push_back([service] { service->shutdown(); });
}

}  // namespace ember::bootstrap
