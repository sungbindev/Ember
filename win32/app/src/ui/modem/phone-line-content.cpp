/*
 * ------------------------------------------------------------------------
 * 名称：phone-line-content.cpp
 * 说明：首选项“调制解调器”分组内容（电话线设置）的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "ui/modem/phone-line-content.hpp"

#include <algorithm>
#include <memory>

#include "shared/i18n/i18n.hpp"

namespace ember::win32::ui {

using ::ember::i18n::tr;
using ::ember::i18n::trNoop;

namespace {

using namespace ::win32::ui;

/** 去掉两端的空格与制表符。 */
std::string trimmed(const std::string& text) {
  const auto first = text.find_first_not_of(" \t");
  return first == std::string::npos ? std::string() : text.substr(first, text.find_last_not_of(" \t") - first + 1);
}

/** 用户可见的文字。 */
constexpr const char* kHostLabel = trNoop("电话局地址");
constexpr const char* kHostHint = trNoop("地址与端口都留空，就不接电话线。");
constexpr const char* kHostPlaceholder = trNoop("IP 地址或域名");
constexpr const char* kRestoreDefault = trNoop("恢复默认");
constexpr const char* kPortLabel = trNoop("电话局端口");
constexpr const char* kPortPlaceholder = trNoop("默认 6860");
/** 官方测试电话局的地址与端口，以及先注册再连接的提示。 */
constexpr const char* kOfficialHint = trNoop("官方测试电话局：地址 112.126.58.130，端口 6860。\n先注册账号，再把地址与端口填到上面连接。");
constexpr const char* kRegisterButton = trNoop("注册电话局账号");
/** 估算最小高度时状态说明按两行算。 */
constexpr const char* kSizingStatus = trNoop("占位\n占位");

/** 内容的最小宽度（逻辑像素）。 */
constexpr double kMinContentWidth = 360;

}  // namespace

PhoneLineContent::PhoneLineContent(contracts::PhoneLineModel& model) : model_(model) {
  auto stack = std::make_unique<Stack>();

  // 一项：标签、输入框（回车、失去焦点时生效）、可选的说明，以及输入框右边可选的“恢复默认”按钮
  const auto makeInput = [this, &stack](const char* label, const char* placeholder, TextInput*& input, const char* hint, bool withRestore) {
    auto field = std::make_unique<Field>();
    field->setLabel(tr(label));
    if (hint != nullptr) field->setDescription(tr(hint));
    auto text = std::make_unique<TextInput>();
    text->setPlaceholder(tr(placeholder));
    text->setOnEnter([this] { apply(); });
    text->setOnBlur([this] { apply(); });
    text->setOnChange([this](const std::string&) { updateRestore(); });
    input = text.get();
    if (withRestore) {
      // 输入框占满行里剩余的宽度，“恢复默认”按钮在右边
      auto row = std::make_unique<Row>();
      row->setGrow(row->addChild(std::move(text)), 1);
      auto restore = std::make_unique<Button>(tr(kRestoreDefault));
      restore->setCompact(true);
      restore->setOnClick([this] { restoreDefault(); });
      restore_ = static_cast<Button*>(row->addChild(std::move(restore)));
      field->setControl(std::move(row));
    } else {
      field->setControl(std::move(text));
    }
    stack->addChild(std::move(field));
  };
  makeInput(kHostLabel, kHostPlaceholder, hostInput_, kHostHint, true);
  makeInput(kPortLabel, kPortPlaceholder, portInput_, nullptr, false);

  // 连接状态说明只有说明文字，没有控件
  statusField_ = static_cast<Field*>(stack->addChild(std::make_unique<Field>()));

  // 官方测试电话局的地址与端口说明，加一个打开注册账号页面的按钮
  auto official = std::make_unique<Field>();
  official->setDescription(tr(kOfficialHint));
  auto registerButton = std::make_unique<Button>(tr(kRegisterButton));
  registerButton->setOnClick([this] { model_.openRegistration(); });
  register_ = registerButton.get();
  official->setControl(std::move(registerButton));
  stack->addChild(std::move(official));

  stack_ = static_cast<Stack*>(addChild(std::move(stack)));
  refresh();
  unsubscribe_ = model_.subscribe([this] { refresh(); });
}

PhoneLineContent::~PhoneLineContent() {
  if (unsubscribe_) unsubscribe_();
  // 内容销毁（关闭首选项、切到别的分组）时还没提交的修改立即生效
  apply();
}

Size PhoneLineContent::measure(Size available) { return stack_->measure(available); }

/** 宽度用最小宽度；高度按状态说明两行算，算完把真实的说明放回去。 */
Size PhoneLineContent::minimumSize() {
  if (host() == nullptr) return Size{};
  const double width = kMinContentWidth;
  statusField_->setDescription(tr(kSizingStatus));
  const double height = stack_->measure(Size{width, 0}).height;
  statusField_->setDescription(model_.view().status);
  return Size{width, height};
}

void PhoneLineContent::arrange(const Rect& bounds) {
  setBounds(bounds);
  stack_->arrange(bounds);
}

/** 地址或端口与保存着的不一样才提交；端口留空按默认端口比较，文字不合格的说明由模型用通知给出。 */
void PhoneLineContent::apply() {
  const contracts::PhoneLineView view = model_.view();
  const std::string host = trimmed(hostInput_->value());
  std::string port = trimmed(portInput_->value());
  if (port.empty() && !host.empty()) port = view.defaultPort;
  if (host == view.host && port == view.port) return;
  reset_ = true;
  model_.connect(hostInput_->value(), portInput_->value());
}

/** 把输入框填回默认的地址与端口并立即生效。 */
void PhoneLineContent::restoreDefault() {
  const contracts::PhoneLineView view = model_.view();
  hostInput_->setValue(view.defaultHost);
  portInput_->setValue(view.defaultPort);
  updateRestore();
  apply();
}

/** 输入框里的地址或端口与默认的不一样时才显示“恢复默认”；端口留空等于默认端口。 */
void PhoneLineContent::updateRestore() {
  const contracts::PhoneLineView view = model_.view();
  const std::string port = trimmed(portInput_->value());
  const bool changed = !view.defaultHost.empty() && (trimmed(hostInput_->value()) != view.defaultHost || (!port.empty() && port != view.defaultPort));
  if (restore_->visible() == changed) return;
  restore_->setVisible(changed);
  requestLayout();
}

/** 按模型刷新：输入框、状态说明、“恢复默认”是否显示。 */
void PhoneLineContent::refresh() {
  const contracts::PhoneLineView view = model_.view();
  // 保存着的地址或端口变了、或刚提交过才换输入框里的文字，否则不打断用户正在输入
  if (reset_ || view.host != shown_.host || view.port != shown_.port) {
    hostInput_->setValue(view.host);
    portInput_->setValue(view.port);
  }
  reset_ = false;
  shown_ = view;
  statusField_->setDescription(view.status);
  updateRestore();
  // 状态说明的文字变了才重新布局
  if (view.status != layoutSignature_) {
    layoutSignature_ = view.status;
    requestLayout();
  }
}

}  // namespace ember::win32::ui
