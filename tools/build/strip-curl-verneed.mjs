/*
 * ------------------------------------------------------------------------
 * 名称：strip-curl-verneed.mjs
 * 说明：从 Linux 版电话局的 ELF64 可执行文件里删掉 libcurl.so.4 的版本需求项（.gnu.version_r 里的记录）：patchelf 清除符号的版本引用后这条记录仍残留，libcurl 没有版本符号的系统（如 CentOS 的 NSS 版）加载时会报“no version information available”警告。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-15
 * 备注：由 build-exchange.mjs 在 patchelf 清符号版本之后调用，也可单独运行：node strip-curl-verneed.mjs <ELF 文件>；
 *       删除方式是后面的记录整体前移、节尾清零，文件大小不变；记录间都是相对偏移，前移后 vn_next 不需要改；
 *       DT_VERNEEDNUM 与节头 sh_info 里的条目数各减一；仍有符号引用该项的版本时拒绝修改。
 * ------------------------------------------------------------------------
 */

import { readFileSync, writeFileSync } from 'node:fs';

const file = process.argv[2];
const lib = process.argv[3] ?? 'libcurl.so.4';
if (!file) {
  console.error('用法：node strip-curl-verneed.mjs <ELF 文件> [库名]');
  process.exit(1);
}
const buf = readFileSync(file);

if (buf.readUInt32LE(0) !== 0x464c457f || buf[4] !== 2 || buf[5] !== 1) throw new Error('不是小端 ELF64 文件');
const eShoff = Number(buf.readBigUInt64LE(0x28));
const eShentsize = buf.readUInt16LE(0x3a);
const eShnum = buf.readUInt16LE(0x3c);
const sections = [];
for (let i = 0; i < eShnum; i++) {
  const p = eShoff + i * eShentsize;
  sections.push({
    header: p,
    type: buf.readUInt32LE(p + 4),
    offset: Number(buf.readBigUInt64LE(p + 0x18)),
    size: Number(buf.readBigUInt64LE(p + 0x20)),
    link: buf.readUInt32LE(p + 0x28),
  });
}
const verneed = sections.find((s) => s.type === 0x6ffffffe); // SHT_GNU_verneed
if (!verneed) process.exit(0);
const dynamicSection = sections.find((s) => s.type === 6); // SHT_DYNAMIC
const dynstr = sections[dynamicSection.link];
const str = (off) => {
  let end = dynstr.offset + off;
  while (end < buf.length && buf[end] !== 0) end++;
  return buf.toString('utf8', dynstr.offset + off, end);
};

// 沿 vn_next 走版本需求链，找到该库的记录
let p = verneed.offset;
let removed = null;
for (;;) {
  const next = buf.readUInt32LE(p + 12);
  const cnt = buf.readUInt16LE(p + 2);
  if (str(buf.readUInt32LE(p + 4)) === lib) removed = { at: p, size: 16 + cnt * 16 };
  if (next === 0) break;
  p += next;
}
if (!removed) process.exit(0);

// 仍有符号引用该项的 vernaux 索引时不能删（先由 patchelf 清符号版本）
const versym = sections.find((s) => s.type === 0x6fffffff); // SHT_GNU_versym
const auxIndices = [];
for (let i = 0; i < buf.readUInt16LE(removed.at + 2); i++) auxIndices.push(buf.readUInt16LE(removed.at + 16 + i * 16 + 6));
for (let i = 0; i < versym.size / 2; i++) {
  const v = buf.readUInt16LE(versym.offset + i * 2) & 0x7fff;
  if (auxIndices.includes(v)) throw new Error(`仍有符号引用 ${lib} 的版本，先清除符号的版本引用`);
}

// 删除记录：后面的字节整体前移、节尾清零，文件大小不变
const end = verneed.offset + verneed.size;
buf.copy(buf, removed.at, removed.at + removed.size, end);
buf.fill(0, end - removed.size, end);

// DT_VERNEEDNUM 与节头 sh_info 里的条目数各减一
for (let q = dynamicSection.offset; q < dynamicSection.offset + dynamicSection.size; q += 16) {
  const tag = buf.readBigUInt64LE(q);
  if (tag === 0x6fffffffn) {
    buf.writeBigUInt64LE(buf.readBigUInt64LE(q + 8) - 1n, q + 8);
    break;
  }
  if (tag === 0n) break;
}
buf.writeUInt32LE(buf.readUInt32LE(verneed.header + 0x2c) - 1, verneed.header + 0x2c);
writeFileSync(file, buf);