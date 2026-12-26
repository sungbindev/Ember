/*
 * ------------------------------------------------------------------------
 * 名称：cpp-literals.d.mts
 * 说明：cpp-literals.mjs 的类型声明，供测试与其他脚本引用。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-13
 * ------------------------------------------------------------------------
 */

/** 取译文的函数名：调用的第一个参数是原文键。 */
export const TRANSLATE_FUNCTIONS: Set<string>;

/** 词法单元：字符串字面量（已合并相邻的）、标识符与标点。 */
export interface CppToken {
  kind: 'string' | 'id' | 'punct';
  value: string;
  start: number;
  end: number;
  pieces?: { start: number; end: number }[];
}

/** 源文件里的译文调用与遗漏字面量。 */
export interface CppAnalysis {
  translated: { function: string; key: string; start: number }[];
  untranslated: { value: string; start: number; end: number }[];
}

/** 扫描一个源文件，返回词法单元。 */
export function tokenize(text: string): CppToken[];

/** 分析一个源文件：tr 系列调用里的原文键与不在这些调用里的含汉字字面量。 */
export function analyze(text: string): CppAnalysis;

/** 递归列出目录下的 C++ 源文件（.cpp、.hpp、.h），跳过路径里含 skip 中任一片段的。 */
export function listSources(directory: string, skip?: string[]): string[];

/** 读取并分析文件。 */
export function analyzeFile(file: string): CppAnalysis;