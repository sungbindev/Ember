/*
 * ------------------------------------------------------------------------
 * 名称：i18n-check.d.mts
 * 说明：i18n-check.mjs 的类型声明，供测试与其他脚本引用。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-13
 * ------------------------------------------------------------------------
 */

/** 多语言检查的范围配置。 */
export interface I18nScope {
  include: string[];
  exclude: string[];
}

/** 源码扫描结果：原文键的用法与遗漏的字面量。 */
export interface I18nScan {
  keys: Map<string, { kinds: Set<string>; files: Set<string> }>;
  leftovers: { file: string; value: string; line: number }[];
}

/** 语言包检查结果。 */
export interface I18nCheckResult {
  problems: string[];
  coverage: Map<string, { translated: number; total: number }>;
}

/** 读取范围配置。 */
export function loadScope(root?: string): I18nScope;

/** 扫描范围内全部源文件。 */
export function scanSources(root?: string): I18nScan;

/** 核对全部语言包：键、占位符、复数形式、覆盖情况与遗漏的字面量。 */
export function check(root?: string, options?: { allowMissing?: boolean; leftover?: boolean }): I18nCheckResult;