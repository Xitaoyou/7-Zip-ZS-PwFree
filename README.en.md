<div align="center">

<img src="DOC/unlockzip-icon.png" alt="UnlockZip Logo" width="104" height="104" />

# UnlockZip

**Modern Win11 Mica UI · Auto Cloud Decrypt · Zero Ads Open-Source Archiver**

[简体中文](README.md) · **English**

[![Latest Release](https://img.shields.io/github/v/release/Xitaoyou/7-Zip-ZS-PwFree?include_prereleases&style=flat-square&color=0078D4&label=Download)](https://github.com/Xitaoyou/7-Zip-ZS-PwFree/releases)
[![Windows CI](https://img.shields.io/github/actions/workflow/status/Xitaoyou/7-Zip-ZS-PwFree/build-windows.yml?branch=master&label=CI%20Build&style=flat-square)](https://github.com/Xitaoyou/7-Zip-ZS-PwFree/actions/workflows/build-windows.yml)
[![Platform](https://img.shields.io/badge/Windows%2010%20%2F%2011-x64%20%7C%20ARM64-0078D4?style=flat-square)](#download--install)
[![License](https://img.shields.io/badge/License-LGPL--2.1-2ea44f?style=flat-square)](COPYING)

<br />

<img src="DOC/social-preview.png" alt="UnlockZip v3.0" width="720" />

<br />

**Tired of ad-filled archive tools and dated gray dialogs?**  
**UnlockZip** brings a clean **Windows 11 Mica drag-and-drop UI**, **automatic password recovery**, and a **fast, clutter-free context menu** — **100% free, open-source, and zero ads**.

[**▶ Download Latest Release**](https://github.com/Xitaoyou/7-Zip-ZS-PwFree/releases)

</div>

---

## Screenshots

<table>
  <tr>
    <td align="center" width="50%">
      <img src="DOC/screenshot-home.png" alt="Minimal Drop Workbench" width="100%" /><br />
      <sub>Drop Workbench · 1-Click Scenario Presets · Ctrl+K Command Palette</sub>
    </td>
    <td align="center" width="50%">
      <img src="DOC/screenshot-archive.png" alt="Archive Explorer & Instant Preview" width="100%" /><br />
      <sub>Instant Search · Built-in Image/Code Preview · Drag-Out Extract</sub>
    </td>
  </tr>
</table>

<p align="center">
  <img src="DOC/format-icons.png" alt="34 Custom Format Icons" width="680" /><br />
  <sub>34 Custom High-DPI Archive Format Icons (ZIP / 7Z / RAR / ZST / TAR / ISO, etc.)</sub>
</p>

---

## Key Features

- **🔐 Automatic Password Recovery & Clipboard Smart Unlock**  
  Automatically tries **short clipboard passwords → local DPAPI personal vault → k-anonymous community vault → offline dictionary** before prompting.

- **✨ Modern Win11 Mica Workbench**  
  Includes **multi-archive batch extract**, **built-in image/text preview drawer**, **native drag-out extract**, **`Ctrl+K` Command Palette**, and **1-click scenario presets** (Fast ZSTD / Compatible ZIP / Smallest 7Z).

- **🖱️ Native Win11 Context Menu + Sub-2ms ZIP Preview**  
  Supports Windows 11 top-level Explorer menu (Sparse Package) and previews the first 10 entries of `<50MB` ZIPs directly in the context menu in `<2ms`.

- **🛠️ Built-in Power Tools**  
  Graphical **Password Recovery** (numeric mask / dictionary), **Broken ZIP Repair**, **Windows Defender 1-Click Scan**, **File Hashing** (CRC32/SHA256/BLAKE2sp), **Archive Expander (Evihcra)**, and **Recycle Bin safe delete**.

- **⚡ Wide Format Support**  
  Supports `7z`, `zip`, `rar` (extract), `zstd`, `tar`, `gz`, `xz`, `iso`, and more, with Smart Extract and automatic CJK/UTF-8 filename encoding detection.

---

## Privacy & Security Promise

- **Your files never leave your PC**: Cloud lookup only queries a 6-hex prefix of a one-way SHA-256 fingerprint (k-anonymity). Filenames and contents are never uploaded.
- **Local DPAPI encryption**: Personal saved passwords are encrypted locally using Windows DPAPI tied to your user account.
- **Transparent & safe defaults**: Anonymous fingerprint password sharing is enabled by default for fresh installs (never uploads filenames or contents; toggle off anytime in Settings → Smart Unlock → Advanced); "Delete archive after extract" safely moves files to the **Recycle Bin**.

---

## Comparison

| Feature | UnlockZip | Stock 7-Zip | Commercial Tools |
| :--- | :---: | :---: | :---: |
| **Auto Password Recovery + Clipboard** | ✅ Built-in | ❌ None | ❌ Paid / None |
| **Instant Image/Code Preview & Drag-Out** | ✅ Built-in | ⚠️ External app | ✅ Often Paid |
| **Win11 Top-Level Menu + ZIP Preview** | ✅ Native | ❌ Submenu only | ✅ Modern UI |
| **Ad-Free & Open Source** | ✅ 100% Open Source | ✅ Open Source | ❌ Ads / Paywalls |
| **Zstd / ZIP Repair / Archive Expander** | ✅ Built-in | ❌ None | ⚠️ Often Paid |

---

## Download & Install

Get the latest version from [**Releases**](https://github.com/Xitaoyou/7-Zip-ZS-PwFree/releases):

- **`UnlockZip-x64-setup.exe`** *(Recommended)*: Installer with clean Explorer context menu & 34 custom format icons.
- **`UnlockZip-x64-portable.zip`**: Portable edition — extract and run anywhere.

**Package Managers (Scoop / Winget):**

```powershell
# Scoop (Portable)
scoop install https://raw.githubusercontent.com/Xitaoyou/7-Zip-ZS-PwFree/master/bucket/unlockzip.json
```

> Winget manifest template is included at [`packaging/winget/Xitaoyou.UnlockZip.yaml`](packaging/winget/Xitaoyou.UnlockZip.yaml).

<details>
<summary>Build from Source</summary>

Requires VS 2022 + Node.js 20+: build `frontend` (`npm ci && npm run build`), run `scripts/fetch-webview2.ps1`, then in `CPP` run `set SUBSYS=6.00 && build-it.cmd -all`.

</details>

---

<div align="center">
If UnlockZip saves you time, please consider giving it a ⭐ <strong>Star</strong>!
</div>
