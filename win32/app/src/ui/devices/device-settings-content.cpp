/*
 * ------------------------------------------------------------------------
 * 名称：device-settings-content.cpp
 * 说明：设备接入对话框内容的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-07
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "ui/devices/device-settings-content.hpp"

#include <algorithm>
#include <memory>
#include <vector>

#include "shared/i18n/i18n.hpp"





namespace ember::win32::ui {

using ::ember::i18n::tr;

using ::ember::i18n::trNoop;

namespace {

using namespace ::win32::ui;

/** 用户可见的文字。 */
constexpr const char* kTapeLabel = trNoop("磁带机");
constexpr const char* kVirtual = trNoop("虚拟设备");
constexpr const char* kPhysical = trNoop("物理设备");
constexpr const char* kInputLabel = trNoop("声音输入");
constexpr const char* kOutputLabel = trNoop("声音输出");
constexpr const char* kNone = trNoop("不接");
constexpr const char* kValueVirtual = "virtual";
constexpr const char* kValuePhysical = "physical";

/** 对话框内容的最小宽度（逻辑像素）：下拉框与说明文字有足够的宽度，设备名称不至于被截得太短。 */
constexpr double kMinContentWidth = 420;
/** 估算最小高度时每个提示按两行算，磁带机一项的说明按三行算。 */
constexpr const char* kSizingHint = trNoop("占位\n占位");
constexpr const char* kSizingDescription = trNoop("占位\n占位\n占位");

}  // namespace

DeviceSettingsContent::DeviceSettingsContent(contracts::DeviceSettingsModel& model) : model_(model) {
  auto stack = std::make_unique<Stack>();

  auto failed = std::make_unique<State>();
  failed->setError(true);
  failed->setVisible(false);
  failed_ = static_cast<State*>(stack->addChild(std::move(failed)));

  auto tapeField = std::make_unique<Field>();
  tapeField->setLabel(tr(kTapeLabel));
  auto source = std::make_unique<RadioGroup>();
  source->setVertical(true);
  source->setOptions({{kValueVirtual, tr(kVirtual), false}, {kValuePhysical, tr(kPhysical), false}});
  source->setValue(kValueVirtual);
  source->setOnChange([this](const std::string& value) { model_.setTapePhysical(value == kValuePhysical); });
  tapeSource_ = source.get();
  tapeField->setControl(std::move(source));
  tapeField->setVisible(false);
  tapeField_ = static_cast<Field*>(stack->addChild(std::move(tapeField)));

  const auto makeDevice = [this, &stack](const char* label, Field*& field, Select*& select, const std::function<void(const std::string&)>& onChange) {
    auto created = std::make_unique<Field>();
    created->setLabel(label);
    auto device = std::make_unique<Select>();
    device->setPlaceholder(tr(kNone));
    device->setAllowEmpty(true);
    device->setOnChange(onChange);
    // 展开之前重新读设备列表：读到后下拉框原地换成新的选项
    device->setOnOpen([this] { model_.refreshDevices(); });
    select = device.get();
    created->setControl(std::move(device));
    created->setVisible(false);
    field = static_cast<Field*>(stack->addChild(std::move(created)));
  };
  makeDevice(tr(kInputLabel), inputField_, input_, [this](const std::string& value) { model_.setTapeInput(value); });
  makeDevice(tr(kOutputLabel), outputField_, output_, [this](const std::string& value) { model_.setTapeOutput(value); });

  stack_ = static_cast<Stack*>(addChild(std::move(stack)));
  refresh();
  unsubscribe_ = model_.subscribe([this] { refresh(); });
  // 对话框显示时读一次设备列表
  model_.refreshDevices();
}

DeviceSettingsContent::~DeviceSettingsContent() {
  if (unsubscribe_) unsubscribe_();
}

Size DeviceSettingsContent::measure(Size available) { return stack_->measure(available); }

Size DeviceSettingsContent::minimumSize() {
  if (host() == nullptr) return Size{};
  const double width = std::max({kMinContentWidth, tapeSource_->measure(Size{}).width});
  // 两个下拉框切到物理设备时才出现，提示也随状态变化，高度按全部显示、提示各两行算
  const bool inputShown = inputField_->visible();
  const bool outputShown = outputField_->visible();
  inputField_->setVisible(true);
  outputField_->setVisible(true);
  const bool tapeShown = tapeField_->visible();
  tapeField_->setVisible(true);
  Field* fields[] = {inputField_, outputField_};
  for (Field* field : fields) field->setDescription(tr(kSizingHint));
  tapeField_->setDescription(tr(kSizingDescription));
  const double height = stack_->measure(Size{width, 0}).height;
  inputField_->setVisible(inputShown);
  outputField_->setVisible(outputShown);
  tapeField_->setVisible(tapeShown);
  // 把说明与提示换回模型给的内容
  const contracts::DeviceSettingsView view = model_.view();
  tapeField_->setDescription(view.tape.description);
  inputField_->setDescription(view.tape.inputHint);
  outputField_->setDescription(view.tape.outputHint);
  return Size{width, height};
}

void DeviceSettingsContent::arrange(const Rect& bounds) {
  setBounds(bounds);
  stack_->arrange(bounds);
}

void DeviceSettingsContent::refresh() {
  const contracts::DeviceSettingsView view = model_.view();
  const bool ready = view.load == contracts::DeviceSettingsLoad::Ready;
  std::string signature = std::to_string(static_cast<int>(view.load)) + '\x1f' + view.message;

  failed_->setVisible(view.load == contracts::DeviceSettingsLoad::Failed);
  failed_->setText(view.message);
  tapeField_->setVisible(ready);
  inputField_->setVisible(ready && view.tape.physical);
  outputField_->setVisible(ready && view.tape.physical);

  if (ready) {
    tapeField_->setDescription(view.tape.description);
    tapeSource_->setValue(view.tape.physical ? kValuePhysical : kValueVirtual);
    std::vector<SelectOption> inputs;
    for (const contracts::DeviceChoice& choice : view.tape.inputs) inputs.push_back({choice.value, choice.label});
    input_->setOptions(std::move(inputs));
    input_->setValue(view.tape.input);
    inputField_->setDescription(view.tape.inputHint);
    std::vector<SelectOption> outputs;
    for (const contracts::DeviceChoice& choice : view.tape.outputs) outputs.push_back({choice.value, choice.label});
    output_->setOptions(std::move(outputs));
    output_->setValue(view.tape.output);
    outputField_->setDescription(view.tape.outputHint);
    signature += '\x1e' + std::string(view.tape.physical ? "p" : "v") + view.tape.description + '\x1e' + view.tape.inputHint + '\x1e' + view.tape.outputHint;
  }

  // 下拉框是否显示、说明与提示的文字这类会改变高度的内容变了才重新布局
  if (signature != layoutSignature_) {
    layoutSignature_ = signature;
    requestLayout();
  }
}

}  // namespace ember::win32::ui
