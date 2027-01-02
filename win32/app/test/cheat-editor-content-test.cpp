/*
 * ------------------------------------------------------------------------
 * 名称：cheat-editor-content-test.cpp
 * 说明：“添加金手指”“编辑金手指”对话框内容的测试：按模型填输入框、保存时交出填写的内容、
 *       输入中的内容不被刷新冲掉、按输入方式与种类显示各输入项（点圆形单选切换）、
 *       编辑已有的一项时的信息行与可改的输入项、对话框最小大小不随情形变化、销毁后取消订阅。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-10
 * 备注：用控件库的离屏根容器测试，模型是假的。
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <memory>

#include "win32/ui/root.hpp"
#include "support/fake-cheats-model.hpp"
#include "ui/cheats/cheat-editor-content.hpp"

namespace ember::win32 {
namespace {

using test::cheatRow;
using test::FakeCheats;

struct Scene {
  // 模型要比根容器活得久：控件销毁时还要取消订阅
  FakeCheats model;
  ::win32::ui::Root root{::win32::ui::ThemeName::Dark, 1.0};
  ui::CheatEditorContent* content{nullptr};

  Scene() {
    model.current.load = contracts::CheatsLoad::Ready;
    model.current.available = true;
    model.current.powered = true;
    model.current.rows = {cheatRow(1, "生命", false, true), cheatRow(2, "无敌", true, false)};
    model.current.rows[1].code = "SXIOPO";
    model.current.editor.open = true;
    model.current.editor.revision = 1;
    model.current.editor.draft.useCode = true;
    auto created = std::make_unique<ui::CheatEditorContent>(model);
    content = created.get();
    root.setContent(std::move(created));
    root.layout({680, 320});
  }

  /** 模型换了编辑区的内容。 */
  void reopen(const contracts::CheatEditor& editor) {
    model.current.editor = editor;
    model.current.editor.open = true;
    ++model.current.editor.revision;
    model.notify();
    root.layout({680, 320});
  }

  void clickAt(::win32::ui::Point at) {
    root.mouseMove(at, 0);
    root.mouseDown(at, ::win32::ui::MouseButton::Left, 0, 0);
    root.mouseUp(at, ::win32::ui::MouseButton::Left, 0);
  }

  void click(const ::win32::ui::Widget& widget) {
    const auto& box = widget.bounds();
    clickAt({box.x + box.width / 2, box.y + box.height / 2});
  }

  /** 点一组横排单选的第一项或最后一项。 */
  void clickFirst(const ::win32::ui::Widget& group) { clickAt({group.bounds().x + 4, group.bounds().y + group.bounds().height / 2}); }
  void clickLast(const ::win32::ui::Widget& group) { clickAt({group.bounds().x + group.bounds().width - 4, group.bounds().y + group.bounds().height / 2}); }

  void type(::win32::ui::Widget& input, const std::u32string& text) {
    click(input);
    for (const char32_t c : text) root.character(c);
  }
};

contracts::CheatEditor fieldsEditor(bool patch) {
  contracts::CheatEditor editor;
  editor.draft.useCode = false;
  editor.draft.patch = patch;
  editor.draft.address = "$0075";
  editor.draft.value = "66";
  editor.draft.compare = "16";
  return editor;
}

TEST(CheatEditorContent, AddingByCodeShowsTheCodeAndHidesTheAddressInputs) {
  Scene s;
  EXPECT_TRUE(s.content->modeShown());
  EXPECT_TRUE(s.content->codeShown());
  EXPECT_FALSE(s.content->kindShown());
  EXPECT_FALSE(s.content->addressShown());
  EXPECT_FALSE(s.content->widthShown());
  EXPECT_FALSE(s.content->valueShown());
  EXPECT_FALSE(s.content->compareShown());
  EXPECT_EQ(s.content->modeGroup().value(), "code");
}

TEST(CheatEditorContent, SaveAndCancelSitAtTheRightEdge) {
  Scene s;
  const auto& save = s.content->saveButton().bounds();
  const auto& cancel = s.content->cancelButton().bounds();
  EXPECT_LT(save.x, cancel.x);
  EXPECT_GT(save.x, 680.0 / 2);
  EXPECT_GT(cancel.right(), 680.0 - 40);
}

TEST(CheatEditorContent, SaveHandsTheFilledCodeAndNameToTheModel) {
  Scene s;
  contracts::CheatEditor editor;
  editor.draft.useCode = true;
  editor.draft.code = "SXIOPO";
  s.reopen(editor);
  EXPECT_EQ(s.content->codeInput().value(), "SXIOPO");
  s.type(s.content->nameInput(), U"无敌");
  s.click(s.content->saveButton());
  ASSERT_EQ(s.model.calls.size(), 1U);
  EXPECT_EQ(s.model.calls[0], "save");
  EXPECT_TRUE(s.model.savedDraft.useCode);
  EXPECT_EQ(s.model.savedDraft.code, "SXIOPO");
  EXPECT_EQ(s.model.savedDraft.name, "无敌");
  s.click(s.content->cancelButton());
  EXPECT_EQ(s.model.calls.back(), "cancel");
}

TEST(CheatEditorContent, AddingAPatchShowsTheCompareValueInsteadOfTheWidth) {
  Scene s;
  s.reopen(fieldsEditor(true));
  EXPECT_EQ(s.content->modeGroup().value(), "fields");
  EXPECT_EQ(s.content->kindGroup().value(), "patch");
  EXPECT_FALSE(s.content->codeShown());
  EXPECT_TRUE(s.content->kindShown());
  EXPECT_TRUE(s.content->addressShown());
  EXPECT_FALSE(s.content->widthShown());
  EXPECT_TRUE(s.content->valueShown());
  EXPECT_TRUE(s.content->compareShown());
  s.click(s.content->saveButton());
  EXPECT_FALSE(s.model.savedDraft.useCode);
  EXPECT_TRUE(s.model.savedDraft.patch);
  EXPECT_EQ(s.model.savedDraft.address, "$0075");
  EXPECT_EQ(s.model.savedDraft.value, "66");
  EXPECT_EQ(s.model.savedDraft.compare, "16");
}

TEST(CheatEditorContent, AddingAFreezeShowsTheWidthAndNoCompareValue) {
  Scene s;
  auto editor = fieldsEditor(false);
  editor.draft.width = 2;
  s.reopen(editor);
  EXPECT_TRUE(s.content->widthShown());
  EXPECT_FALSE(s.content->compareShown());
  EXPECT_EQ(s.content->widthSelect().value(), "2");
  s.click(s.content->saveButton());
  EXPECT_FALSE(s.model.savedDraft.patch);
  EXPECT_EQ(s.model.savedDraft.width, 2);
}

TEST(CheatEditorContent, ClickingTheRoundRadiosSwitchesWhichInputsAreShown) {
  Scene s;
  s.reopen(fieldsEditor(false));
  EXPECT_EQ(s.content->kindGroup().value(), "freeze");
  s.clickLast(s.content->kindGroup());
  EXPECT_EQ(s.content->kindGroup().value(), "patch");
  EXPECT_TRUE(s.content->compareShown());
  EXPECT_FALSE(s.content->widthShown());
  s.clickFirst(s.content->modeGroup());
  EXPECT_EQ(s.content->modeGroup().value(), "code");
  EXPECT_TRUE(s.content->codeShown());
  EXPECT_FALSE(s.content->addressShown());
  EXPECT_FALSE(s.content->kindShown());
}

TEST(CheatEditorContent, EditingAFreezeShowsTheInfoLineAndOnlyNameValueAndWidth) {
  Scene s;
  contracts::CheatEditor editor;
  editor.editId = 1;
  editor.draft.useCode = false;
  editor.draft.name = "生命";
  editor.draft.value = "99";
  editor.draft.width = 1;
  s.reopen(editor);
  EXPECT_EQ(s.content->infoText(), "$0075 · 冻结");
  EXPECT_FALSE(s.content->modeShown());
  EXPECT_FALSE(s.content->kindShown());
  EXPECT_FALSE(s.content->addressShown());
  EXPECT_TRUE(s.content->widthShown());
  EXPECT_TRUE(s.content->valueShown());
  EXPECT_FALSE(s.content->compareShown());
  s.click(s.content->saveButton());
  EXPECT_FALSE(s.model.savedDraft.useCode);
  EXPECT_FALSE(s.model.savedDraft.patch);
  EXPECT_EQ(s.model.savedDraft.name, "生命");
  EXPECT_EQ(s.model.savedDraft.value, "99");
}

TEST(CheatEditorContent, EditingAPatchOnlyShowsTheName) {
  Scene s;
  contracts::CheatEditor editor;
  editor.editId = 2;
  editor.editingPatch = true;
  editor.draft.useCode = false;
  editor.draft.patch = true;
  editor.draft.name = "无敌";
  s.reopen(editor);
  EXPECT_EQ(s.content->infoText(), "$0075 · 补丁 · SXIOPO");
  EXPECT_FALSE(s.content->addressShown());
  EXPECT_FALSE(s.content->widthShown());
  EXPECT_FALSE(s.content->valueShown());
  EXPECT_FALSE(s.content->compareShown());
  s.click(s.content->saveButton());
  EXPECT_TRUE(s.model.savedDraft.patch);
  EXPECT_EQ(s.model.savedDraft.name, "无敌");
}

TEST(CheatEditorContent, KeepsWhatTheUserTypedUntilTheModelReplacesTheEditor) {
  Scene s;
  s.type(s.content->nameInput(), U"abc");
  s.model.notify();
  EXPECT_EQ(s.content->nameInput().value(), "abc");
  contracts::CheatEditor editor;
  editor.draft.name = "新的";
  s.reopen(editor);
  EXPECT_EQ(s.content->nameInput().value(), "新的");
}

TEST(CheatEditorContent, TheMinimumSizeDoesNotDependOnTheSituation) {
  Scene s;
  const ::win32::ui::Size first = s.content->minimumSize();
  EXPECT_DOUBLE_EQ(first.width, 360);
  EXPECT_GT(first.height, 0);
  s.reopen(fieldsEditor(true));
  const ::win32::ui::Size second = s.content->minimumSize();
  EXPECT_DOUBLE_EQ(second.width, first.width);
  EXPECT_DOUBLE_EQ(second.height, first.height);
  EXPECT_TRUE(s.content->compareShown()) << "算最小大小不能改掉现在显示的内容";
}

TEST(CheatEditorContent, UnsubscribesWhenDestroyed) {
  FakeCheats model;
  model.current.load = contracts::CheatsLoad::Ready;
  {
    ::win32::ui::Root root{::win32::ui::ThemeName::Dark, 1.0};
    root.setContent(std::make_unique<ui::CheatEditorContent>(model));
    EXPECT_EQ(model.handlers.size(), 1U);
  }
  EXPECT_TRUE(model.handlers.empty());
}

}  // namespace
}  // namespace ember::win32
