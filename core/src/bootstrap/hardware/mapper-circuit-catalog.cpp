/*
 * ------------------------------------------------------------------------
 * 名称：mapper-circuit-catalog.cpp
 * 说明：组装根：电路目录的实现，见 mapper-circuit-catalog.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-18
 * 备注：无
 * ------------------------------------------------------------------------
 */

#include "bootstrap/hardware/mapper-circuit-catalog.hpp"

#include <string>

#include "logic/hardware/mapper-chips/bitmap-text/bitmap-text.hpp"
#include "logic/hardware/mapper-chips/drip/drip.hpp"
#include "logic/hardware/mapper-chips/jy-irq/jy-irq.hpp"
#include "logic/hardware/mapper-chips/mmc2/mmc2.hpp"
#include "logic/hardware/mapper-chips/mmc5/mmc5.hpp"
#include "logic/hardware/mapper-chips/mmc5-audio/mmc5-audio.hpp"
#include "logic/hardware/mapper-chips/namco163-audio/namco163-audio.hpp"
#include "logic/hardware/mapper-chips/rainbow/rainbow.hpp"
#include "logic/hardware/mapper-chips/sunsoft-5b/sunsoft-5b.hpp"
#include "logic/hardware/mapper-chips/vrc6-audio/vrc6-audio.hpp"
#include "logic/hardware/mapper-chips/vrc7-audio/vrc7-audio.hpp"
#include "logic/hardware/mapper-chips/vrc-irq/vrc-irq.hpp"
#include "logic/hardware/mapper-chips/mmc3/mmc3.hpp"
#include "logic/hardware/mapper-chips/nametable-band/nametable-band.hpp"
#include "logic/hardware/mapper-chips/nametable-font/nametable-font.hpp"
#include "logic/hardware/mapper-chips/nametable-pattern/nametable-pattern.hpp"
#include "logic/hardware/mapper-chips/nametable-quarter/nametable-quarter.hpp"
#include "shared/errors/core-error.hpp"

namespace ember::bootstrap::hardware {

bool StandardCircuitCatalog::knows(std::string_view type) const {
  return type == "mmc3" || type == "mmc2" || type == "mmc4" || type == "mmc5" || type == "mmc5-audio" || type == "rainbow" || type == "jy-irq" || type == "vrc-irq" || type == "vrc6-audio" || type == "vrc7-audio" || type == "sunsoft-5b" || type == "namco163-audio" || type == "drip" || type == "nametable-pattern" || type == "nametable-font" || type == "nametable-band" || type == "nametable-quarter" || type == "bitmap-text";
}

std::unique_ptr<contracts::hardware::MapperCircuit> StandardCircuitCatalog::create(std::string_view type, contracts::hardware::IrqLine& irq, const contracts::hardware::CircuitOptions& options) const {
  using logic::hardware::mapper_chips::Mmc2;
  if (type == "mmc3") return std::make_unique<logic::hardware::mapper_chips::Mmc3>(irq, options.revA, options.mcAcc, options.chrLatch);
  if (type == "mmc2") return std::make_unique<Mmc2>(Mmc2::Model::Mmc2);
  if (type == "mmc4") return std::make_unique<Mmc2>(Mmc2::Model::Mmc4);
  if (type == "mmc5") return std::make_unique<logic::hardware::mapper_chips::Mmc5>(irq);
  if (type == "mmc5-audio") return std::make_unique<logic::hardware::mapper_chips::Mmc5Audio>(options);
  if (type == "rainbow") return std::make_unique<logic::hardware::mapper_chips::Rainbow>(irq, options);
  if (type == "jy-irq") return std::make_unique<logic::hardware::mapper_chips::JyIrq>(irq);
  if (type == "vrc-irq") return std::make_unique<logic::hardware::mapper_chips::VrcIrq>(irq, options);
  if (type == "vrc6-audio") return std::make_unique<logic::hardware::mapper_chips::Vrc6Audio>(options);
  if (type == "vrc7-audio") return std::make_unique<logic::hardware::mapper_chips::Vrc7Audio>(options);
  if (type == "sunsoft-5b") return std::make_unique<logic::hardware::mapper_chips::Sunsoft5b>(options);
  if (type == "namco163-audio") return std::make_unique<logic::hardware::mapper_chips::Namco163Audio>(options);
  if (type == "drip") return std::make_unique<logic::hardware::mapper_chips::Drip>(options);
  if (type == "nametable-pattern") return std::make_unique<logic::hardware::mapper_chips::NametablePattern>();
  if (type == "nametable-font") return std::make_unique<logic::hardware::mapper_chips::NametableFont>();
  if (type == "nametable-band") return std::make_unique<logic::hardware::mapper_chips::NametableBand>();
  if (type == "nametable-quarter") return std::make_unique<logic::hardware::mapper_chips::NametableQuarter>();
  if (type == "bitmap-text") return std::make_unique<logic::hardware::mapper_chips::BitmapText>();
  throw shared::CoreError(contracts::hardware::ERROR_CIRCUIT_UNKNOWN, "没有这种电路：" + std::string(type));
}

}  /* namespace ember::bootstrap::hardware */
