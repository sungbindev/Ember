/*
 * ------------------------------------------------------------------------
 * 名称：rainbow.hpp
 * 说明：Rainbow 开发卡（mapper 682）的电路（实现 MapperCircuit 契约）：程序/图案/名称表换页寄存器、
 *       扫描线与 CPU 周期 IRQ、窗口分屏、扩展属性/背景/填充/精灵模式、OAM 更新代码生成、
 *       NMI/IRQ 向量重定向、Wi-Fi 寄存器与 2 方波加锯齿波扩展音源；不含存储。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-31
 * 备注：寄存器 $4100-$4785；换页寄存器（$4100-$414F、$4126-$4129）由脚本按电路状态设窗口，
 *       FPGA RAM 指针（$415C-$415F）与 $6000 起的闪存/RAM 写入由脚本经存储区处理。
 *       扫描线判定同 MMC5（连续 3 次同名表读），IRQ 在目标行的第 offset 次显存读触发；
 *       帧内状态在 3 个 CPU 周期无显存读时清除。窗口分屏按取指的行/列坐标与滚动取 FPGA RAM。
 *       扩展属性/背景用 FPGA RAM 的字节选调色板与 4K 图案页；精灵扩展用每精灵的扩展数据选页。
 *       OAM 更新：读 $4280/$4282 生成一段 6502 代码（把 FPGA RAM 页写到 $2004 或 $42xx），
 *       CPU 从 $4280 起执行它。音源是 VRC6 式 2 方波加锯齿波，输出可送扩展脚或 $4011。
 *       Wi-Fi 只有寄存器标志，没有实际的数据通路（与参考实现一致）。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "contracts/hardware/expansion-audio.hpp"
#include "contracts/hardware/irq-line.hpp"
#include "contracts/hardware/mapper-circuit-catalog.hpp"
#include "contracts/hardware/mapper-circuit.hpp"

namespace ember::logic::hardware::mapper_chips {

/** Rainbow 开发卡的电路。 */
class Rainbow final : public contracts::hardware::MapperCircuit {
 public:
  Rainbow(contracts::hardware::IrqLine& irq, const contracts::hardware::CircuitOptions& options);

  void reset() override;
  void softReset() override;
  void resetIrq() override;
  void disableIrq() override;
  void writeRegister(std::uint16_t address, std::uint8_t value) override;
  [[nodiscard]] std::optional<std::uint8_t> readRegister(std::uint16_t address) override;

  [[nodiscard]] bool watchesCpuCycle() const override { return true; }
  void onCpuCycle() override;
  [[nodiscard]] bool watchesPpuRegisters() const override { return true; }
  void onPpuRegisterWrite(std::uint16_t address, std::uint8_t value) override;
  [[nodiscard]] bool watchesVideoRead() const override { return true; }
  void onVideoRead(std::uint16_t address) override;
  [[nodiscard]] bool interceptsCpuReads() const override { return true; }
  [[nodiscard]] std::optional<std::uint8_t> readCpuAddress(std::uint16_t address) override;

  [[nodiscard]] bool readsNametable() const override { return true; }
  [[nodiscard]] std::optional<std::uint8_t> readNametable(std::uint16_t address, const contracts::hardware::VideoSource& source) const override;
  [[nodiscard]] bool readsVideo() const override { return true; }
  [[nodiscard]] std::optional<std::uint8_t> readVideo(std::uint16_t address, const contracts::hardware::VideoSource& source) const override;
  [[nodiscard]] bool remapsVideoRead() const override { return true; }
  [[nodiscard]] std::uint16_t remapVideoRead(std::uint16_t address) const override;

  [[nodiscard]] std::size_t bankSize(contracts::hardware::BankSpace space, std::uint16_t address) const override;
  [[nodiscard]] unsigned bank(contracts::hardware::BankSpace space, std::uint16_t address) const override;

  void catchUp() override;
  [[nodiscard]] bool hasAudio() const override { return true; }
  void mixAudio(std::vector<float>& samples) override;

  [[nodiscard]] std::vector<contracts::hardware::CircuitStateField> state() const override;
  [[nodiscard]] std::optional<std::uint32_t> stateValue(std::string_view name) const override;
  void saveState(contracts::hardware::StateWriter& out) const override;
  void loadState(contracts::hardware::StateReader& in) override;

 private:
  /** 名称表/窗口的显示控制（$412A-$412F 的字节）。 */
  struct NtControl {
    bool attrExt{false};
    bool bgExt{false};
    std::uint8_t fpgaRamSrc{0};
    bool fillMode{false};
    std::uint8_t source{0};

    [[nodiscard]] std::uint8_t toByte() const {
      return static_cast<std::uint8_t>((attrExt ? 1U : 0U) | (bgExt ? 2U : 0U) | (fpgaRamSrc << 2U) | (fillMode ? 0x20U : 0U) | (source << 6U));
    }
    void fromByte(std::uint8_t value) {
      attrExt = (value & 1U) != 0;
      bgExt = (value & 2U) != 0;
      fpgaRamSrc = (value >> 2U) & 3U;
      fillMode = (value & 0x20U) != 0;
      source = (value >> 6U) & 3U;
    }
  };

  /** 一个 VRC6 式方波声道（无频率移位）。 */
  struct Pulse {
    std::uint8_t volume{0};
    std::uint8_t duty{0};
    bool ignoreDuty{false};
    std::uint16_t frequency{1};
    bool enabled{false};
    std::int32_t timer{1};
    std::uint8_t step{0};

    void write(unsigned reg, std::uint8_t value);
    void clock();
    [[nodiscard]] unsigned output() const;
  };

  /** VRC6 式锯齿波声道。 */
  struct Saw {
    std::uint8_t rate{0};
    std::uint8_t accumulator{0};
    std::uint16_t frequency{1};
    bool enabled{false};
    std::int32_t timer{1};
    std::uint8_t step{0};

    void write(unsigned reg, std::uint8_t value);
    void clock();
    [[nodiscard]] unsigned output() const;
  };

  /** 执行复位序列（上电与软复位都执行）。 */
  void applyResetSequence();
  /** 按当前窗口坐标与滚动更新“在窗口内”标志。 */
  void updateInWindow();
  /** 汇总 IRQ 输出。 */
  void updateIrq();
  /** 应答 CPU IRQ。 */
  void ackCpuIrq();
  /** 按 OAM 的 Y 坐标算本行可见的 8 个精灵。 */
  void processSpriteEval();
  /** 扫描线判定（每次显存读）。 */
  void detectScanline(std::uint16_t address);
  /** 生成 OAM 慢更新/扩展更新代码。 */
  void generateOamSlowUpdate();
  void generateExtUpdate();
  /** 推进一个 CPU 周期并报告音频电平。 */
  void step();
  /** 按图案来源读一个取指地址。 */
  [[nodiscard]] std::uint8_t readChr(std::uint32_t fetchAddr, std::uint16_t ppuAddr, const contracts::hardware::VideoSource& source) const;
  /** 读扩展 RAM（FPGA RAM）的一个字节（OAM 代码的立即数用）。 */
  [[nodiscard]] std::uint8_t mapperRamByte(std::size_t offset) const;

  contracts::hardware::IrqLine& irq_;
  contracts::hardware::SignalSource source_;
  contracts::hardware::ExpansionAudio audio_;
  /** 读接线里的扩展 RAM；没有接时为空。 */
  std::function<std::uint8_t(std::size_t)> mapperRamRead_;

  /* 换页寄存器（脚本按这些设窗口）。 */
  std::array<std::uint16_t, 8> highBanks_{};
  std::array<std::uint16_t, 2> lowBanks_{};
  std::array<std::uint16_t, 16> chrBanks_{};
  std::uint8_t fpgaRamBank_{0};
  std::uint8_t highMode_{0};
  std::uint8_t lowMode_{0};
  std::uint8_t chrMode_{0};
  std::uint8_t chrSource_{0};
  std::array<std::uint8_t, 4> ntBanks_{};
  std::array<NtControl, 4> ntControl_{};

  /* 显示模式。 */
  bool windowEnabled_{false};
  bool spriteExtMode_{false};
  std::uint8_t bgExtModeOffset_{0};
  std::uint8_t fillModeTileIndex_{0};
  std::uint8_t fillModeAttrIndex_{0};
  NtControl windowControl_{};
  std::uint8_t windowBank_{0};
  std::uint8_t windowX1_{0};
  std::uint8_t windowX2_{0};
  std::uint8_t windowY1_{0};
  std::uint8_t windowY2_{0};
  std::uint8_t windowScrollX_{0};
  std::uint8_t windowScrollY_{0};
  bool inWindow_{false};

  /* 扫描线与 CPU IRQ。 */
  bool slIrqEnabled_{false};
  bool slIrqPending_{false};
  std::uint8_t slIrqScanline_{0};
  std::uint8_t slIrqOffset_{0};
  std::uint16_t cpuIrqCounter_{0};
  std::uint16_t cpuIrqReloadValue_{0};
  bool cpuIrqEnabled_{false};
  bool cpuIrqPending_{false};
  bool cpuIrqEnableAfterAck_{false};
  bool cpuIrqAckOn4011_{false};

  /* PPU 取指跟踪。 */
  std::uint16_t lastPpuReadAddr_{0};
  std::int16_t scanlineCounter_{0};
  std::uint8_t ppuIdleCounter_{0};
  std::uint8_t ntReadCounter_{0};
  std::uint8_t ppuReadCounter_{0};
  bool inFrame_{false};
  bool inHBlank_{false};
  std::uint8_t jitterCounter_{0};
  bool parityCounter_{false};
  std::uint8_t ntFetchCounter_{0};
  bool overrideTileFetch_{false};
  std::uint8_t extData_{0};

  /* 精灵扩展与 OAM。 */
  std::array<std::uint8_t, 64> spriteExtData_{};
  std::array<std::uint8_t, 64> oamPosY_{};
  std::array<std::uint8_t, 8> oamMappings_{};
  std::uint8_t spriteExtBank_{0};
  bool largeSprites_{false};
  std::uint8_t oamAddr_{0};
  std::uint8_t oamSpriteLimit_{0};
  std::uint8_t oamExtUpdatePage_{0};
  std::uint8_t oamSlowUpdatePage_{0};
  std::array<std::uint8_t, 0x506> oamCode_{};
  bool oamCodeLocked_{false};

  /* 向量重定向。 */
  bool nmiVectorEnabled_{false};
  bool irqVectorEnabled_{false};
  std::uint16_t nmiVectorAddr_{0};
  std::uint16_t irqVectorAddr_{0};

  /* Wi-Fi（只有寄存器标志）。 */
  bool espEnabled_{false};
  bool wifiIrqEnabled_{false};
  bool wifiIrqPending_{false};
  bool dataSent_{false};
  bool dataReceived_{false};
  bool dataReady_{false};
  std::uint8_t sendSrcAddr_{0};
  std::uint8_t recvDstAddr_{0};

  /* 音源。 */
  Pulse pulse1_;
  Pulse pulse2_;
  Saw saw_;
  bool outputExpPin6_{false};
  bool outputExpPin9_{false};
  bool outputTo4011_{false};
  std::uint8_t volume_{0};
  std::uint8_t lastOutput_{0};

  /** 最近一次显存读要替换的名称表字节，空表示不替换。 */
  std::optional<std::uint8_t> pendingNt_;
  /** 最近一次显存读要替换的图案取指地址，空表示不替换。 */
  std::optional<std::uint32_t> pendingVideo_;

  /* 最近一次名称表取指的上下文（供 readNametable/readVideo 用源存储算替换字节）。 */
  bool ntFetchActive_{false};
  bool ntFetchIsAttr_{false};
  bool ntFetchInWindow_{false};
  std::uint16_t ntFetchMapAddr_{0};
  unsigned ntFetchShift_{0};
  NtControl ntFetchCtrl_{};
  /** 扩展模式取 FPGA RAM 字节的地址（名称表数据取指时记下），空表示无扩展。 */
  std::optional<std::size_t> pendingExtAddr_;
};

}  // namespace ember::logic::hardware::mapper_chips