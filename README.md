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

## 核心功能一览

- **🔐 加密压缩包自动解密（PwFree）**  
  打开或解压加密压缩包时自动尝试云端密码库与离线字典，命中直接解锁，无需手动翻找密码；若未命中再平滑弹出密码框。*（仅查询文件指纹，绝不上传文件内容。）*

- **✨ Win11 云母极简工作台**  
  无边框一体顶栏 + 拖放操作：拖入普通文件直接打包，拖入压缩包秒开内部目录与搜索；常用功能一眼直达，专业参数收进“高级选项”，小白也能轻松上手。

- **🖱️ 清爽好用的右键菜单**  
  告别又长又乱的多级折叠菜单与“发送邮件”等无用项：
  - 右键文件：`添加到 "xxx.zip"` / `添加到 "xxx.7z"` / `添加到压缩包...`
  - 右键压缩包：`用 UnlockZip 云解密打开` / `解压到当前文件夹` / `解压到同名文件夹` / `解压到指定位置...`
  - 右键响应极快，点击直接执行，不卡顿。

- **📦 压缩包体积膨胀（Evihcra）**  
  在压缩等级中直接提供 **膨胀 2x / 3x / 5x / 10x / 极限膨胀**，生成的 `.zip` 可被任何常见解压工具正常无损还原。

- **⚡ 全格式与主流新算法支持**  
  完整支持 `7z`、`zip`、`rar`（解压）、`zstd`、`tar`、`gz`、`xz`、`iso` 等数十种格式，解压后自动打开目标文件夹。

---

## 对比传统解压软件

| 体验对比 | UnlockZip | 原版 7-Zip | 常见免费商业软件 |
| :--- | :---: | :---: | :---: |
| **加密包自动云解密** | ✅ 内置 | ❌ 无 | ❌ 付费或无 |
| **Win11 云母现代界面** | ✅ 简约美观 | ❌ 老旧界面 | ✅ 现代 UI |
| **右键菜单精简不卡顿** | ✅ 平铺直达 | ⚠️ 菜单偏杂 | ⚠️ 常含推广项 |
| **纯净无广告 & 免费开源** | ✅ 100% 开源无广告 | ✅ 开源无广告 | ❌ 常有弹窗广告 |
| **Zstd & 压缩包膨胀** | ✅ 内置 | ❌ 无 | ❌ 无 |

---

## 下载与安装

前往 [**Releases 页面**](https://github.com/Xitaoyou/7-Zip-ZS-PwFree/releases) 选择对应版本：

- **`UnlockZip-x64-setup.exe`**（推荐）：标准安装包，自动配置精简右键菜单与文件关联。
- **`UnlockZip-x64-portable.zip`**：绿色便携版，解压即用。

<details>
<summary>隐私说明与源码构建（点击展开）</summary>

- **隐私**：仅在开启云解密时查询压缩包单向 MD5 摘要，绝不上传文件名或文件内容；可在软件右上角「设置」中随时关闭。
- **构建**：需 VS 2022 + Node.js 20+：在 `frontend` 执行 `npm ci && npm run build`，运行 `scripts/fetch-webview2.ps1`，然后在 `CPP` 目录执行 `set SUBSYS=6.00 && build-it.cmd -all`。

</details>

---

<div align="center">
如果这个工具帮到了你，欢迎点一个 ⭐ <strong>Star</strong> 支持！
</div>
