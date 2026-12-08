<div align="center">

<img src="DOC/unlockzip-icon.png" alt="UnlockZip Logo" width="112" height="112" />

# UnlockZip

**Win11 云母现代界面 · 加密包云端秒解 · 全算法开源压缩神器**

**简体中文** · [English](README.en.md)

[![Latest Release](https://img.shields.io/github/v/release/Xitaoyou/7-Zip-ZS-PwFree?include_prereleases&style=flat-square&color=0078D4&label=Download)](https://github.com/Xitaoyou/7-Zip-ZS-PwFree/releases)
[![Windows CI](https://img.shields.io/github/actions/workflow/status/Xitaoyou/7-Zip-ZS-PwFree/build-windows.yml?branch=master&label=Windows%20CI&style=flat-square)](https://github.com/Xitaoyou/7-Zip-ZS-PwFree/actions/workflows/build-windows.yml)
[![Platform](https://img.shields.io/badge/Windows%2010%20%2F%2011-x64%20%7C%20ARM64-0078D4?style=flat-square)](#下载与安装)
[![License](https://img.shields.io/badge/License-LGPL--2.1%20%2F%20BSD-2ea44f?style=flat-square)](COPYING)

<br />

<img src="DOC/social-preview.png" alt="UnlockZip v3.0 Banner" width="760" />

<br />

**UnlockZip v3.0** 基于 [7-Zip Zstandard (7-Zip-ZS)](https://github.com/mcmilk/7-Zip-zstd) 进行彻底的架构级重构：  
采用 **高性能纯原生 C++ Core + WebView2 现代前端** 双轨架构，带来 Windows 11 原生云母（Mica）纯拖拽工作台与 10 万级文件虚拟滚动浏览器；同时保留 **纯原生毫秒级右键通道**、**PwFree 多核硬件加速云端自动解密**、**Evihcra 膨胀打包** 与全部现代压缩算法——**开源免费、零广告、零后台驻留**。

[立即下载 Releases](https://github.com/Xitaoyou/7-Zip-ZS-PwFree/releases) · [核心亮点](#核心亮点) · [架构与速度](#双轨架构为什么既好看又快) · [对比传统工具](#为什么选择-unlockzip) · [隐私与配置](#隐私安全与配置)

</div>

---

## 为什么选择 UnlockZip

| 对比维度 | UnlockZip v3.0 | 原版 7-Zip | 商业免费解压软件 |
| :--- | :---: | :---: | :---: |
| **加密包自动云解密（PwFree）** | ✅ 原生无感内置 | ❌ 无 | ⚠️ 付费或无 |
| **Win11 云母（Mica）现代界面** | ✅ 无边框一体化顶栏 + 虚拟滚动 | ❌ 二十年前灰白界面 | ✅ 现代 UI |
| **纯净无广告 & 开源可验证** | ✅ 100% 开源无广告无捆绑 | ✅ 开源无广告 | ❌ 常含广告/弹窗 |
| **右键菜单与一键操作速度** | ✅ 纯原生极速通道（不拉起浏览器核） | ✅ 极快 | ⚠️ 菜单臃肿 |
| **Zstd / Brotli / Fast-LZMA2** | ✅ 全算法原生支持 | ❌ 不支持 | ⚠️ 部分支持 |
| **Evihcra 膨胀压缩包** | ✅ 内置支持（标准 DEFLATE 无损还原） | ❌ 无 | ❌ 无 |

---

## 核心亮点

### 1. PwFree 智能云端 / 离线自动解密（双击即解）
打开或解压加密压缩包时，PwFree 在弹出密码框前自动按耗时从低到高执行多级恢复链；未命中则无缝切入现代密码输入框：
1. **Seed / Cache（0ms）**：即时命中已恢复密码缓存。
2. **Cloud 云端 MD5 实时查询（~100ms）**：仅发送单向 MD5 摘要匹配云端密码库，**绝不上传任何文件内容**。
3. **Dict 纯内存字典**：支持 `ETag` / `304` 增量缓存与动态分片，不写磁盘临时文件。
4. **多核硬件加速校验**：7z（SHA-NI / ARMv8 硬件汇编）与 WinZip AES（Windows CNG）最高 16 线程并发验证，**零信任本地完整校验通过才采纳**。

### 2. Win11 云母纯拖拽工作台 & 10 万级文件秒开
- **一体化无边框顶栏**：Logo、面包屑路径导航、包内实时过滤搜索、明暗主题切换与窗口控制融为一体，告别老式双顶栏。
- **纯拖拽工作台**：拖入普通文件/文件夹直接进入极简压缩配置；拖入压缩包秒开内部结构；支持 `高级选项` 渐进式展开，小白开箱即用。
- **虚拟滚动（Virtual Scrolling）**：面对数万文件的巨型压缩包，前端仅渲染可视区行节点，扩展名图标按内存 PNG 缓存，丝滑不卡顿。

### 3. 精简现代右键菜单（Bandizip 式平铺风格）
- **去掉全部冗余项**：彻底移除“发送邮件”、强制层叠折叠与多余校验子菜单。
- **右键普通文件/文件夹**：仅保留 `添加到 "xxx.zip"`、`添加到 "xxx.7z"`、`添加到压缩包...`。
- **右键压缩包**：仅保留 `用 UnlockZip 云解密打开`、`解压到当前文件夹`、`解压到 "xxx\"`、`解压到指定文件夹...`。

### 4. 内置 Evihcra 膨胀压缩包（反网盘/反审查实用工具）
- 集成在压缩等级中（**膨胀 2x / 3x / 5x / 10x / 极限膨胀**），基于符合 **RFC 1951** 的 Kraft 完备动态霍夫曼 DEFLATE 块构造 100% 标准 ZIP/ZIP64，任何主流解压器均可**字节级无损还原**。

---

## 双轨架构：为什么既好看又快？

```text
  打开主程序 / 拖入压缩包 ──► UnlockZip.exe (Win11 Mica + WebView2 单实例内嵌前端)
                                      │ 异步 JSON-RPC + 内存虚拟滚动
                                      ▼
                            [ C++ Core 高速引擎 ]
                    (7z / Zstd / PwFree / ArchiveExpander)
                                      ▲
                                      │ 纯原生毫秒级拉起（不等待浏览器核）
  资源管理器右键一键解压/压缩 ──► 7-zip.dll + 7zG.exe
```

- **单文件内嵌前端**：前端打包为单文件 `RCDATA` 内嵌于 `UnlockZip.exe`，磁盘零散落文件。
- **右键不等待浏览器**：右键弹出与“解压到当前 / 添加到 .7z”直接走纯原生通道，响应保持 `< 20ms`。

---

## 下载与安装

前往 [**Releases 页面**](https://github.com/Xitaoyou/7-Zip-ZS-PwFree/releases) 下载最新版本（支持 **Windows 10 / Windows 11** x64 与 ARM64）：

| 发行包 | 适用场景 |
| :--- | :--- |
| **`UnlockZip-x64-setup.exe`** | **推荐**：Windows x64 安装包，自动注册精简右键菜单、开始菜单与卸载程序 |
| **`UnlockZip-x64-portable.zip`** | Windows x64 绿色便携版，解压即用 |

---

## 隐私安全与配置

- **隐私承诺**：仅在启用云查询时发送压缩包单向 MD5 摘要，**不上传文件名、目录结构或文件数据**；HTTPS 默认禁止静默降级明文。
- **可视化设置中心**：点击右上角齿轮图标即可一键切换浅色/深色/跟随系统、开关 PwFree 云解密、配置自动检测更新与立即更新。

---

## 从源码构建

需要 Visual Studio 2022（MSVC v143）与 Node.js 20+：

```powershell
# 1. 构建单文件现代前端
cd frontend
npm ci
npm run build
cd ..

# 2. 拉取 WebView2 头文件与静态库
pwsh -ExecutionPolicy Bypass -File scripts/fetch-webview2.ps1

# 3. 编译全部 Windows 二进制 (x64)
cd CPP
set SUBSYS=6.00
build-it.cmd -all
```

---

<div align="center">
如果这个项目帮到了你，欢迎点一个 ⭐ <strong>Star</strong> 支持持续更新！
</div>
