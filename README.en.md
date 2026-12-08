<div align="center">

<img src="DOC/unlockzip-icon.png" alt="UnlockZip Logo" width="112" height="112" />

# UnlockZip

**Modern Win11 Mica UI · Auto Cloud Decrypt · Zstandard & Archive Expander**

[简体中文](README.md) · **English**

[![Latest Release](https://img.shields.io/github/v/release/Xitaoyou/7-Zip-ZS-PwFree?include_prereleases&style=flat-square&color=0078D4&label=Download)](https://github.com/Xitaoyou/7-Zip-ZS-PwFree/releases)
[![Windows CI](https://img.shields.io/github/actions/workflow/status/Xitaoyou/7-Zip-ZS-PwFree/build-windows.yml?branch=master&label=Windows%20CI&style=flat-square)](https://github.com/Xitaoyou/7-Zip-ZS-PwFree/actions/workflows/build-windows.yml)
[![Platform](https://img.shields.io/badge/Windows%2010%20%2F%2011-x64%20%7C%20ARM64-0078D4?style=flat-square)](#download--install)
[![License](https://img.shields.io/badge/License-LGPL--2.1%20%2F%20BSD-2ea44f?style=flat-square)](COPYING)

<br />

<img src="DOC/social-preview.png" alt="UnlockZip v3.0 Banner" width="760" />

<br />

**UnlockZip v3.0** is a ground-up modernization built on [7-Zip Zstandard (7-Zip-ZS)](https://github.com/mcmilk/7-Zip-zstd):  
Combining a **high-speed native C++ Core** with a **borderless Windows 11 Mica + WebView2 frontend**, it delivers a pure drag-and-drop workbench, 100k-entry virtual scrolling archive explorer, **instant native shell context menu**, **PwFree multi-core auto-decryption**, and **Evihcra standard DEFLATE archive expansion** — **100% open-source, zero ads, zero background bloat**.

[Download Releases](https://github.com/Xitaoyou/7-Zip-ZS-PwFree/releases) · [Key Features](#key-features) · [Architecture](#dual-track-architecture) · [Comparison](#why-unlockzip) · [Privacy](#privacy--settings)

</div>

---

## Why UnlockZip

| Feature | UnlockZip v3.0 | Stock 7-Zip | Commercial Tools |
| :--- | :---: | :---: | :---: |
| **Auto Cloud/Local Password Recovery (PwFree)** | ✅ Built-in & Seamless | ❌ None | ⚠️ Paid or None |
| **Win11 Mica Borderless UI + Virtual List** | ✅ Modern & Fluid | ❌ Legacy Win32 | ✅ Modern UI |
| **Ad-Free & Open Source** | ✅ 100% Open Source | ✅ Open Source | ❌ Ads / Paywalls |
| **Instant Right-Click Shell Menu** | ✅ Native Fast Path (No Browser Wait) | ✅ Fast | ⚠️ Bloated Menus |
| **Zstd / Brotli / LZ4 / Fast-LZMA2** | ✅ Full Native Codecs | ❌ Missing | ⚠️ Partial |
| **Evihcra Archive Expander** | ✅ Built-in (Standard RFC 1951 ZIP) | ❌ None | ❌ None |

---

## Key Features

### 1. PwFree Auto-Decryption (Open Encrypted Archives Effortlessly)
Before prompting for a password, PwFree runs a fast, zero-trust recovery pipeline and falls back cleanly if no match is found:
1. **In-Memory Cache (0ms)**: Instant reuse of previously verified passwords.
2. **Cloud Hash Lookup (~100ms)**: Queries only the archive's one-way MD5 digest — **never uploads file contents or filenames**.
3. **In-Memory Dictionary**: Supports `ETag` / `304` conditional caching without touching disk.
4. **Hardware-Accelerated Verification**: Multi-threaded verification (up to 16 threads) using native SHA-NI / ARMv8 assembly and Windows CNG PBKDF2/HMAC.

### 2. Win11 Mica Workbench & 100k+ Entry Virtual Scrolling
- **Unified Borderless Titlebar**: Integrates app branding, clickable archive breadcrumbs, live in-archive search, theme toggle, and window controls into one clean row.
- **Pure Drag-and-Drop Workbench**: Drop files/folders to jump straight into streamlined compression; drop any archive to browse its contents with progressive disclosure for advanced options.
- **Virtual Scrolling & Cached Shell Icons**: Renders only visible viewport rows (`38px`) with in-memory PNG icon caching by file extension.

### 3. Clean, Flat Context Menu
- Zero email clutter or forced cascading submenus.
- **On files/folders**: `Add to "name.zip"`, `Add to "name.7z"`, `Add to archive...`.
- **On archives**: `Unlock with UnlockZip (Cloud)`, `Extract Here`, `Extract to "name\"`, `Extract to...`.

### 4. Evihcra-Style Archive Expansion
- Integrated directly into compression levels (**Expand 2x / 3x / 5x / 10x / Max**), generating 100% standard ZIP/ZIP64 archives via Kraft-complete RFC 1951 Dynamic Huffman blocks that extract byte-for-byte identically in any standard extractor.

---

## Dual-Track Architecture

- **Main App (`UnlockZip.exe`)**: Embedded single-file React/Tailwind frontend hosted in WebView2 over Win11 Mica, communicating asynchronously with `C++ Core` via JSON-RPC.
- **Shell Fast Path (`7-zip.dll` + `7zG.exe`)**: Right-click menu & one-click extract/compress execute purely natively (`<20ms`) without waiting for WebView2 startup.

---

## Download & Install

Grab the latest build from [**Releases**](https://github.com/Xitaoyou/7-Zip-ZS-PwFree/releases) (Windows 10 / Windows 11 x64 & ARM64):

| Package | Description |
| :--- | :--- |
| **`UnlockZip-x64-setup.exe`** | **Recommended**: Installer with clean Explorer context menu & uninstaller |
| **`UnlockZip-x64-portable.zip`** | Portable archive — extract and run anywhere |

---

## Privacy & Settings

- Only a one-way MD5 hash is queried when `UseCloud` is enabled; file contents and directory names never leave your machine.
- Configure theme (`System / Light / Dark`), PwFree toggles, and auto-updates directly from the in-app **Settings** panel.

---

## Build from Source

Requires Visual Studio 2022 (MSVC v143) and Node.js 20+:

```powershell
cd frontend
npm ci
npm run build
cd ..

pwsh -ExecutionPolicy Bypass -File scripts/fetch-webview2.ps1

cd CPP
set SUBSYS=6.00
build-it.cmd -all
```

---

<div align="center">
If you find UnlockZip useful, please consider giving it a ⭐ <strong>Star</strong>!
</div>
