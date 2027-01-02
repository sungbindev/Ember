/*
 * ------------------------------------------------------------------------
 * 名称：i18n-gen.d.mts
 * 说明：i18n-gen.mjs 的类型声明，供测试与其他脚本引用。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-13
 * ------------------------------------------------------------------------
 */

/** 需要语言包的语言：标签与 C++ 里的名字。 */
export const CATALOG_LANGUAGES: { tag: string; name: string }[];

/** 复数形式的键里，原文与类别之间的分隔符。 */
export const PLURAL_SEPARATOR: string;

/** 读取一种语言的源文件，展开复数形式；文件不存在时为空。 */
export function readLocale(root: string, tag: string): Map<string, string>;

/** 生成全部语言包的 C++ 文件，返回写出的条目总数。 */
export function generateCatalogs(root?: string): number;