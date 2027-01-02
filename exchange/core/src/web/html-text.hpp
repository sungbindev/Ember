/*
 * ------------------------------------------------------------------------
 * 名称：html-text.hpp
 * 说明：把网页转成上网软件能显示的文字：title 排作第一行，之后从 body 起只排文字与换行，链接加 [n] 编号，按列宽折行；GB2312、UTF-8 与 Latin-1 网页都转成 UTF-8 处理。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：只做文本浏览器要的内容：script、style 与注释丢弃，图片显示替代文字，表单与框架不处理；
 *       标签边界与 <br> 的换行合并，不产生空行（纯文本 renderPlain 的空行是原文，原样保留）；
 *       折行按显示列宽（汉字 2 列），ASCII 单词不拆开，超过一行的单词按列硬拆。
 * ------------------------------------------------------------------------
 */

#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "web/url.hpp"

namespace ember::exchange {

/** 一行里的一段文字；link 不小于 0 时它属于第 link 个链接。 */
struct TextSpan {
  std::string text;
  int link{-1};
};

struct TextLine {
  std::vector<TextSpan> spans;
};

struct TextLink {
  /** 绝对网址。 */
  std::string href;
  /** 链接第一次出现的行号（从 0 起）。 */
  std::size_t line{0};
};

/** 排好版的文档。 */
struct TextDocument {
  /** 网页 title，也排作页面第一行。 */
  std::string title;
  std::vector<TextLine> lines;
  std::vector<TextLink> links;
};

/** UTF-8 文字的显示列数（汉字 2 列）。 */
[[nodiscard]] std::size_t columnsOf(const std::string& utf8);

/** 按网页的编码声明（Content-Type 或 meta）把正文转成 UTF-8；没有声明时合法的 UTF-8 原样用，否则当 GBK。 */
[[nodiscard]] std::string pageToUtf8(const std::string& body, const std::string& contentType);

/** 网页（UTF-8）排版；base 用来解析相对链接。 */
[[nodiscard]] TextDocument renderHtml(const std::string& html, const Url& base, std::size_t width);

/** 纯文本（UTF-8）排版。 */
[[nodiscard]] TextDocument renderPlain(const std::string& text, std::size_t width);

}  // namespace ember::exchange
