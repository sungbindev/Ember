---
layout: page
title: 帮助中心
---

<!-- 首页与使用手册是同一页：打开帮助直接看到内容，不再单独做欢迎页 -->

<script setup>
import { onMounted } from 'vue';
onMounted(() => {
  if (typeof window !== 'undefined') window.location.replace('manual/index.html');
});
</script>

正在打开[帮助中心](manual/index.md)…