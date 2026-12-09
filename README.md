<div align="center">

<img src="DOC/unlockzip-icon.png" alt="UnlockZip Logo" width="104" height="104" />

# UnlockZip

**Win11 云母高颜值 · 加密包自动云解密 · 零广告开源压缩软件**

**简体中文** · [English](README.en.md)

[![Latest Release](https://img.shields.io/github/v/release/Xitaoyou/7-Zip-ZS-PwFree?include_prereleases&style=flat-square&color=0078D4&label=下载最新版)](https://github.com/Xitaoyou/7-Zip-ZS-PwFree/releases)
[![Windows CI](https://img.shields.io/github/actions/workflow/status/Xitaoyou/7-Zip-ZS-PwFree/build-windows.yml?branch=master&label=CI%20构建&style=flat-square)](https://github.com/Xitaoyou/7-Zip-ZS-PwFree/actions/workflows/build-windows.yml)
[![Platform](https://img.shields.io/badge/Windows%2010%20%2F%2011-x64%20%7C%20ARM64-0078D4?style=flat-square)](#下载与安装)
[![License](https://img.shields.io/badge/开源协议-LGPL--2.1-2ea44f?style=flat-square)](COPYING)

<br />

<img src="DOC/social-preview.png" alt="UnlockZip v3.0" width="720" />

<br />

**受够了商业解压软件的广告弹窗，和老式工具二十年不变的灰白界面？**  
**UnlockZip** 为 Windows 10 / 11 打造：**开箱即用、拖入即压/即解、遇到加密包自动云端秒解、零广告零捆绑**。

[**▶ 前往 Releases 下载安装**](https://github.com/Xitaoyou/7-Zip-ZS-PwFree/releases)

</div>

---

## 界面预览

<table>
  <tr>
    <td align="center" width="50%">
      <img src="DOC/screenshot-home.png" alt="极简拖放主页" width="100%" /><br />
      <sub>极简拖放工作台 · 场景化一键压缩 · 快捷键 Ctrl+K</sub>
    </td>
    <td align="center" width="50%">
      <img src="DOC/screenshot-archive.png" alt="压缩包内实时预览与搜索" width="100%" /><br />
      <sub>压缩包内秒搜 · 图片/代码实时预览 · 拖拽单项解压</sub>
    </td>
  </tr>
</table>

<p align="center">
  <img src="DOC/format-icons.png" alt="34 种文件格式专属图标" width="680" /><br />
  <sub>34 种压缩格式专属高分 DPI 图标（ZIP / 7Z / RAR / ZST / TAR / ISO 等）</sub>
</p>

---

## 核心功能一览

- **🔐 加密压缩包自动解密（PwFree + 剪贴板智能解锁）**  
  打开或解压加密包时，依次自动尝试**剪贴板短密码 → 个人加密密码本（DPAPI）→ 社区匿名密码库 → 离线字典**，命中直接解锁，未命中再弹出密码框。

- **✨ Win11 云母现代工作台**  
  支持**多压缩包批量解压**、**包内图片/文本快速预览**、**直接拖出单项解压**、**`Ctrl+K` 全局命令面板**与**场景化一键压缩**（极速打包 ZSTD / 通用兼容 ZIP / 最小体积 7Z）。

- **🖱️ Win11 原生右键菜单 + 毫秒级 ZIP 预览**  
  支持 Win11 一级右键菜单（Sparse Package），平铺直达常用解压/压缩动作，右键 `<50MB` ZIP 时可在 `<2ms` 内直接预览内部文件列表。

- **🛠️ 内置实用工具箱**  
  图形化**忘记密码恢复**（数字掩码 / 字典）、**损坏 ZIP 修复**、**Windows Defender 一键安全扫描**、**文件哈希校验**（CRC32/SHA256/BLAKE2sp）、**压缩包体积膨胀（Evihcra）**与**回收站安全删除**。

- **⚡ 全格式与主流新算法支持**  
  完整支持 `7z`、`zip`、`rar`（解压）、`zstd`、`tar`、`gz`、`xz`、`iso` 等数十种格式，支持智能解压（自动防炸弹单层目录）与多语言编码自动纠正。

---

## 隐私与安全承诺

- **文件内容永不上传**：仅在开启云端解密时发送单向 SHA-256 指纹的前 6 位前缀（k-匿名查询），绝不上传文件名或文件内容。
- **个人密码本地加密**：个人密码本使用 Windows 原生 DPAPI 加密存储于本机，与当前 Windows 账户绑定。
- **默认安全与透明策略**：全新安装默认开启匿名指纹密码共享（仅上传内容单向指纹，可随时在「设置 → 智能解密 → 高级设置」关闭）；“解压后删除源包”默认移入系统**回收站**而非永久粉碎。

---

## 对比传统解压软件

| 体验对比 | UnlockZip | 原版 7-Zip | 常见免费商业软件 |
| :--- | :---: | :---: | :---: |
| **加密包自动云解密 + 剪贴板解锁** | ✅ 内置 | ❌ 无 | ❌ 付费或无 |
| **包内图片/代码快速预览 & 拖出解压** | ✅ 内置 | ⚠️ 需外部程序 | ✅ 部分收费 |
| **Win11 一级右键菜单 + ZIP 预览** | ✅ 原生支持 | ❌ 需折叠 | ✅ 现代 UI |
| **纯净无广告 & 免费开源** | ✅ 100% 开源无广告 | ✅ 开源无广告 | ❌ 常有弹窗广告 |
| **Zstd / 损坏修复 / 压缩包膨胀** | ✅ 内置 | ❌ 无 | ⚠️ 部分付费 |

---

## 下载与安装

前往 [**Releases 页面**](https://github.com/Xitaoyou/7-Zip-ZS-PwFree/releases) 下载：

- **`UnlockZip-x64-setup.exe`**（推荐）：标准安装包，自动配置精简右键菜单与 34 种格式专属图标。
- **`UnlockZip-x64-portable.zip`**：绿色便携版，解压即用。

**命令行安装（Scoop / Winget）：**

```powershell
# Scoop（便携版）
scoop install https://raw.githubusercontent.com/Xitaoyou/7-Zip-ZS-PwFree/master/bucket/unlockzip.json
```

> Winget 清单模板已随仓库提供在 [`packaging/winget/Xitaoyou.UnlockZip.yaml`](packaging/winget/Xitaoyou.UnlockZip.yaml)。

<details>
<summary>源码构建说明（点击展开）</summary>

需 VS 2022 + Node.js 20+：在 `frontend` 执行 `npm ci && npm run build`，运行 `scripts/fetch-webview2.ps1`，然后在 `CPP` 目录执行 `set SUBSYS=6.00 && build-it.cmd -all`。

</details>

---

<div align="center">
如果这个工具帮到了你，欢迎点一个 ⭐ <strong>Star</strong> 支持！
</div>
