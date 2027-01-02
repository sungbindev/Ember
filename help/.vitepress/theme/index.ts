/*
 * ------------------------------------------------------------------------
 * 名称：index.ts
 * 说明：帮助站点的主题入口：在 VitePress 默认主题上加载简洁风格的覆盖样式（白底、令牌配色），
 *       页面滚动条与主窗口一致；顶栏放应用标志与“帮助中心”。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-12
 * 备注：颜色数值取自模拟器浅色主题的令牌（仓库根目录 win32-ui-kit tokens.hpp 的 light），此处是站点副本，
 *       令牌改动时同步这里；不再引用组件库源码（站点独立构建）。
 * ------------------------------------------------------------------------
 */

import type { Theme } from 'vitepress';
import DefaultTheme from 'vitepress/theme';
import { defineComponent, h } from 'vue';
import logoUrl from '../../../resources/ember-logo.png';
import './style.css';
import { PageScrollbar } from './PageScrollbar';

/** 用户可见的文字。 */
const TEXT = {
  title: 'Ember',
  subtitle: '帮助中心'
} as const;

/** 顶栏品牌：标志、名称与副名，插到 VitePress 导航栏标题的位置。 */
const Brand = defineComponent({
  name: 'HelpBrand',
  setup() {
    return () =>
      h('span', { class: 'help-brand' }, [
        h('img', { class: 'help-brand__logo', src: logoUrl, alt: '', draggable: false }),
        h('span', { class: 'help-brand__name' }, TEXT.title),
        h('span', { class: 'help-brand__sub' }, TEXT.subtitle)
      ]);
  }
});

/** 默认主题的布局，外加品牌与页面滚动条。 */
const Layout = defineComponent({
  name: 'HelpLayout',
  setup() {
    return () => h(DefaultTheme.Layout, null, { 'nav-bar-title-before': () => h(Brand), 'layout-bottom': () => h(PageScrollbar) });
  }
});

export default {
  extends: DefaultTheme,
  Layout
} satisfies Theme;