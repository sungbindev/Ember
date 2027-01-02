/*
 * ------------------------------------------------------------------------
 * 名称：config.mts
 * 说明：Ember 帮助站点的 VitePress 配置：只有使用手册（帮助中心），白色简洁风格、固定浅色、
 *       左侧分组目录、离线本地搜索；构建输出到仓库根目录的 build/ember/help。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-12
 * 备注：站点由外壳在本机回环地址上提供，只能用 .html 结尾的链接（cleanUrls 保持关闭）；
 *       插件、调试接口与 FC Dev 的开发手册在 fcdev.cn 站点，不在这里；
 *       菜单路径与按键用带 class 的行内代码标记（`…`{.help-path} / {.help-kbd}），样式在主题 style.css。
 * ------------------------------------------------------------------------
 */

import { defineConfig } from 'vitepress';
import { HELP_BUILD_DIRECTORY } from '../../tools/build/build-paths.mjs';

/** markdown.config 回调的参数类型，直接取 VitePress 自己的声明（与它内置的 markdown-it 版本一致）。 */
type MarkdownConfig = NonNullable<NonNullable<Parameters<typeof defineConfig>[0]['markdown']>['config']>;
/** VitePress 传入的 markdown-it 实例。 */
type MarkdownItInstance = Parameters<MarkdownConfig>[0];
/** 块级解析规则。 */
type BlockRule = Parameters<MarkdownItInstance['block']['ruler']['before']>[2];

/**
 * 注册“::: help-alert 标题 … :::”块（做法同 VitePress 内置的 tip 等容器，不引额外依赖）。
 * @param md VitePress 传入的 markdown-it 实例
 */
function helpAlertContainer(md: MarkdownItInstance) {
  const name = 'help-alert';
  const rule: BlockRule = (state, startLine, endLine, silent) => {
    const start = state.bMarks[startLine] + state.tShift[startLine];
    const max = state.eMarks[startLine];
    if (state.src.slice(start, start + 3) !== ':::') return false;
    const params = state.src.slice(start + 3, max);
    if (params.trim().split(' ', 2)[0] !== name) return false;
    if (silent) return true;
    let nextLine = startLine;
    while (++nextLine < endLine) {
      const lineStart = state.bMarks[nextLine] + state.tShift[nextLine];
      const lineMax = state.eMarks[nextLine];
      if (state.src.slice(lineStart, lineMax).trim() === ':::') break;
    }
    const oldParent = state.parentType;
    const oldLineMax = state.lineMax;
    // 容器内的解析上下文，同 markdown-it-container 的写法；@types 的 ParentType 联合没列这个运行时取值
    (state as { parentType: string }).parentType = 'container';
    state.lineMax = nextLine;
    const open = state.push(`container_${name}_open`, 'div', 1);
    open.info = params;
    open.block = true;
    state.md.block.tokenize(state, startLine + 1, nextLine);
    state.push(`container_${name}_close`, 'div', -1).block = true;
    state.parentType = oldParent;
    state.lineMax = oldLineMax;
    state.line = nextLine + 1;
    return true;
  };
  md.block.ruler.before('fence', `container_${name}`, rule, { alt: ['paragraph', 'reference', 'blockquote', 'list'] });
  const render = (tokens: { nesting: number; info: string }[], idx: number): string => {
    const token = tokens[idx];
    if (token.nesting === 1) {
      const title = md.renderInline(token.info.trim().slice(name.length).trim());
      return `<div class="help-alert"><div><p class="custom-block-title">${title}</p>\n`;
    }
    return '</div></div>\n';
  };
  md.renderer.rules[`container_${name}_open`] = render;
  md.renderer.rules[`container_${name}_close`] = render;
}

/** markdown-it 的 token 类型（取 VitePress 自己的声明）。 */
type MarkdownToken = ReturnType<MarkdownItInstance['parse']>[number];

/** 一个顶层块：类型与它在 token 数组里的起止位置（不含 end）。 */
interface TopBlock {
  kind: 'text' | 'image' | 'other';
  start: number;
  end: number;
}

/** 只含图片的段落算“图片块”。 */
function isImageParagraph(tokens: MarkdownToken[], index: number): boolean {
  const inline = tokens[index + 1];
  if (tokens[index].type !== 'paragraph_open' || inline?.type !== 'inline' || !inline.children) return false;
  const parts = inline.children.filter((child) => !(child.type === 'softbreak' || (child.type === 'text' && child.content.trim() === '')));
  return parts.length > 0 && parts.every((child) => child.type === 'image');
}

/** 把 token 数组切成顶层块。 */
function topBlocks(tokens: MarkdownToken[]): TopBlock[] {
  const blocks: TopBlock[] = [];
  let index = 0;
  while (index < tokens.length) {
    const token = tokens[index];
    let end = index + 1;
    if (token.nesting === 1) {
      while (end < tokens.length && !(tokens[end].level === token.level && tokens[end].nesting === -1)) end += 1;
      end += 1;
    }
    let kind: TopBlock['kind'] = 'other';
    if (token.level === 0) {
      if (isImageParagraph(tokens, index)) kind = 'image';
      else if (['paragraph_open', 'bullet_list_open', 'ordered_list_open', 'blockquote_open'].includes(token.type)) kind = 'text';
    }
    blocks.push({ kind, start: index, end });
    index = end;
  }
  return blocks;
}

/**
 * 截图与它前面的文字左右排列：紧跟在一段文字（段落、列表）后面的一张或连续几张图，
 * 和它们前面直到上一个标题、表格、提示条为止的文字一起包进一个左文右图的容器（样式在主题 style.css）。
 * @param md VitePress 传入的 markdown-it 实例
 */
function helpSplitImages(md: MarkdownItInstance) {
  md.core.ruler.push('help_split_images', (state) => {
    const blocks = topBlocks(state.tokens);
    const output: MarkdownToken[] = [];
    const html = (content: string): MarkdownToken => {
      const token = new state.Token('html_block', '', 0);
      token.content = content;
      token.block = true;
      return token;
    };
    let run: TopBlock[] = [];
    let cursor = 0;
    for (let i = 0; i < blocks.length; i += 1) {
      const block = blocks[i];
      if (block.kind === 'text') {
        run.push(block);
        continue;
      }
      if (block.kind === 'image' && run.length > 0) {
        let last = i;
        while (last + 1 < blocks.length && blocks[last + 1].kind === 'image') last += 1;
        output.push(...state.tokens.slice(cursor, run[0].start));
        output.push(html('<div class="help-split"><div class="help-split__text">\n'));
        output.push(...state.tokens.slice(run[0].start, block.start));
        output.push(html('</div><div class="help-split__image">\n'));
        output.push(...state.tokens.slice(block.start, blocks[last].end));
        output.push(html('</div></div>\n'));
        cursor = blocks[last].end;
        i = last;
        run = [];
        continue;
      }
      run = [];
    }
    output.push(...state.tokens.slice(cursor));
    state.tokens = output;
    return true;
  });
}

/** 用户可见的文字。 */
const TEXT = {
  title: 'Ember 帮助中心',
  description: 'Ember 学习机仿真模拟器使用手册：学习机开机、玩游戏、软盘磁带、键盘手柄、常见问题',
  search: '搜索'
} as const;

/** 左侧目录：按用途分组，顺序即阅读顺序。 */
const SIDEBAR = [
  {
    text: '开始',
    items: [
      { text: '帮助中心', link: '/manual/' },
      { text: '学习机开机', link: '/manual/boot' },
      { text: '支持的学习机文件', link: '/manual/supported-files' },
      { text: '玩游戏', link: '/manual/play' }
    ]
  },
  {
    text: '遇到问题',
    items: [
      { text: '常见问题', link: '/manual/faq' },
      { text: '我的学习机不在列表里', link: '/manual/other-machines' }
    ]
  },
  {
    text: '功能',
    items: [
      { text: '软盘、磁带与打印机', link: '/manual/media' },
      { text: '联网：用裕兴学习机上网', link: '/manual/network' },
      { text: '键盘与手柄', link: '/manual/input' },
      { text: '画面与声音', link: '/manual/display' },
      { text: '设置', link: '/manual/settings' }
    ]
  },
  {
    text: '关于',
    items: [
      { text: '更新与反馈', link: '/manual/feedback' },
      { text: '更新记录', link: '/manual/changelog' }
    ]
  }
];

export default defineConfig({
  lang: 'zh-CN',
  title: TEXT.title,
  description: TEXT.description,
  outDir: HELP_BUILD_DIRECTORY,
  // 固定白底浅色，不跟随系统（用户要求白色背景）
  appearance: false,
  // debug、plugin、api、fcdev 是 fcdev.cn 站点的文档源（api、fcdev 由站点构建生成），不进内置帮助
  srcExclude: ['debug/**', 'plugin/**', 'api/**', 'fcdev/**'],
  vite: { build: { chunkSizeWarningLimit: 2000 } },
  markdown: {
    theme: { light: 'github-light', dark: 'github-light' },
    // 首页顶部的蓝框提示条：::: help-alert 标题 … :::
    config(md) {
      helpAlertContainer(md);
      helpSplitImages(md);
    }
  },
  themeConfig: {
    siteTitle: '帮助中心',
    nav: [{ text: 'fcdev.cn', link: 'https://fcdev.cn' }],
    sidebar: SIDEBAR,
    outline: { level: 2, label: '本页内容' },
    docFooter: { prev: '上一页', next: '下一页' },
    returnToTopLabel: '回到顶部',
    sidebarMenuLabel: '菜单',
    darkModeSwitchLabel: '外观',
    lightModeSwitchTitle: '浅色',
    darkModeSwitchTitle: '深色',
    search: {
      provider: 'local',
      options: {
        translations: {
          button: { buttonText: TEXT.search, buttonAriaLabel: TEXT.search },
          modal: {
            displayDetails: '显示详细列表',
            resetButtonTitle: '清除查询条件',
            backButtonTitle: '关闭搜索',
            noResultsText: '没有找到结果',
            footer: { selectText: '选择', selectKeyAriaLabel: '回车', navigateText: '切换', navigateUpKeyAriaLabel: '上箭头', navigateDownKeyAriaLabel: '下箭头', closeText: '关闭', closeKeyAriaLabel: 'Esc' }
          }
        }
      }
    }
  }
});