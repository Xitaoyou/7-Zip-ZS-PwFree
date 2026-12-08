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

## Key Features

- **🔐 Automatic Password Recovery (PwFree)**  
  Automatically checks the cloud password database and offline dictionary before prompting for a password. *(Only a one-way MD5 hash is queried — your files never leave your PC.)*

- **✨ Clean Win11 Mica Workbench**  
  Drop files to compress, or drop an archive to browse and search inside immediately. Simple controls up front, advanced options tucked neatly away.

- **🖱️ Fast, Clutter-Free Context Menu**  
  No nested submenus or email spam:
  - Files/Folders: `Add to "name.zip"`, `Add to "name.7z"`, `Add to archive...`
  - Archives: `Unlock with UnlockZip (Cloud)`, `Extract Here`, `Extract to "name\"`, `Extract to...`

- **📦 Archive Expander (Evihcra)**  
  Built-in **Expand 2x / 3x / 5x / 10x / Max** presets that produce standard `.zip` files extractable by any normal archiver.

- **⚡ Wide Format Support**  
  Supports `7z`, `zip`, `rar` (extract), `zstd`, `tar`, `gz`, `xz`, `iso`, and more, with auto-open destination folder on completion.

---

## Comparison

| Feature | UnlockZip | Stock 7-Zip | Commercial Tools |
| :--- | :---: | :---: | :---: |
| **Auto Password Recovery** | ✅ Built-in | ❌ None | ❌ Paid / None |
| **Modern Win11 Mica UI** | ✅ Clean & Minimal | ❌ Legacy UI | ✅ Modern UI |
| **Clean Right-Click Menu** | ✅ Flat & Fast | ⚠️ Cluttered | ⚠️ Often Bloated |
| **Ad-Free & Open Source** | ✅ 100% Open Source | ✅ Open Source | ❌ Ads / Paywalls |
| **Zstd & Archive Expander** | ✅ Built-in | ❌ None | ❌ None |

---

## Download & Install

Get the latest version from [**Releases**](https://github.com/Xitaoyou/7-Zip-ZS-PwFree/releases):

- **`UnlockZip-x64-setup.exe`** *(Recommended)*: Installer with clean Explorer context menu & file associations.
- **`UnlockZip-x64-portable.zip`**: Portable edition — extract and run anywhere.

<details>
<summary>Privacy & Build from Source</summary>

- **Privacy**: Only queries a one-way MD5 digest when cloud lookup is enabled; toggle anytime in Settings.
- **Build**: Requires VS 2022 + Node.js 20+: build `frontend` (`npm ci && npm run build`), run `scripts/fetch-webview2.ps1`, then in `CPP` run `set SUBSYS=6.00 && build-it.cmd -all`.

</details>

---

<div align="center">
If UnlockZip saves you time, please consider giving it a ⭐ <strong>Star</strong>!
</div>
