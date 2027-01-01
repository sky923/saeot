<p align="center">
  <img src="docs-site/assets/app-icon-256.png" alt="saeot (새옷) 應用程式圖示" width="88" height="88" />
</p>

# saeot (새옷) — Windows 10 / 11 純灰階字型與全彩表情符號算繪引擎

<p align="center">
  <a href="README.md">English</a> · <a href="README.ko.md">한국어</a> · <a href="README.ja.md">日本語</a> · <a href="README.zh-CN.md">简体中文</a> · <strong>繁體中文</strong> · <a href="FAQ.md">FAQ</a> · <a href="SECURITY.md">安全與信任</a> · <a href="https://sky923.github.io/saeot/">官方網站</a>
</p>

<p align="center">
  <a href="https://sky923.github.io/saeot/"><img src="https://img.shields.io/badge/Website-sky923.github.io%2Fsaeot-047857?style=flat-square" alt="Website" /></a>
  <a href="https://github.com/sky923/saeot/releases"><img src="https://img.shields.io/github/v/release/sky923/saeot?style=flat-square&color=047857&label=Release" alt="最新穩定版" /></a>
  <a href="https://github.com/sky923/saeot/stargazers"><img src="https://img.shields.io/github/stars/sky923/saeot?style=flat-square" alt="GitHub Stars" /></a>
  <img src="https://img.shields.io/badge/Windows%2010%20%2F%2011-x64%20%7C%20x86%20%7C%20ARM64-0078d4?style=flat-square" alt="Windows 10 / 11 x64 x86 ARM64" />
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-MIT%20(FTL%20%2B%20BSD--2--Clause)-blue?style=flat-square" alt="License" /></a>
  <img src="https://img.shields.io/badge/i18n-EN%20%7C%20한국어%20%7C%20日本語%20%7C%20简体中文%20%7C%20繁體中文-6366f1?style=flat-square" alt="Multilanguage" />
</p>

<p align="center">
  <a href="#運作架構">運作架構</a> · <a href="#核心功能">核心功能</a> · <a href="#安裝與原始碼建置">安裝與建置</a> · <a href="#瀏覽器與應用程式覆蓋範圍">瀏覽器覆蓋</a> · <a href="#文件目錄">文件</a>
</p>

**saeot（새옷）** 採用 **FreeType 2.13.3** 無微調（Unhinted）純灰階與光學筆畫補正管線，取代 Windows ClearType 的 RGB 色偏與強網格對齊。**無需修改任何系統檔案**，即可在檔案總管、瀏覽器、IDE、`conhost.exe` 與傳統 Win32 標題列呈現清晰字型與全彩表情符號。

- **官方網站（5 種語言）**: https://sky923.github.io/saeot/
- **版本下載（`master` = Release · `develop` = Beta）**: https://github.com/sky923/saeot/releases
- **常見問題**: [FAQ.md](FAQ.md)

<p align="center">
  <img src="docs-site/assets/comparison-macos-vs-native.png" alt="saeot 純灰階 + 全彩表情符號與 Windows ClearType 1:1 像素比對" width="880" />
</p>

> [!IMPORTANT]
> **安全與信任說明**
> - **未簽署建置**: 由 [GitHub Actions](.github/workflows/build-release.yml) 公開編譯並附帶 `SHA256SUMS.txt`。若出現 SmartScreen 或智慧型應用程式控制（SAC）提示，請參閱 [SECURITY.md](SECURITY.md) 與 [FAQ.md](FAQ.md)。
> - **防作弊保護**: 預設排除受保護 OS/PPL 與主流防作弊程序（自動偵測 `ObRegisterCallbacks`）。遊玩競技遊戲（Vanguard、EAC、BattlEye、FACEIT）前建議按 `Ctrl+Alt+Shift+F12` 暫停。
> - **純本機運作**: 零遙測。僅將錯誤寫入 `%ProgramData%\saeot\logs\saeot_errors.jsonl`（`saeot_diag.jsonl` 預設關閉）。
> - **ARM64**: 已於 CI 交叉編譯，實體 ARM64 硬體測試持續進行中。

---

## 運作架構

```mermaid
flowchart LR
    U["使用者控制\nsaeot_tray (WinUI 3)\nsaeot_cli"] <--> IPC[("SharedControl IPC v2\n無鎖原子狀態與警示")]
    IPC <--> SVC["saeot_svc.exe\nWinEvent + 500ms 增量掃描\n沙箱與無介面 CUI 過濾"]
    SVC -->|"選擇性注入安全 GUI 程序\n(x86 由 saeot_helper32 負責)"| HOOK["saeot_hook*.dll\nGDI · Uniscribe · DirectWrite\nDirect2D · GDI+ · 標題列覆蓋層"]
    HOOK --> FT["MacOSFreeTypeEngine\n無微調 · 筆畫增濃 · EBDT 略過\nCOLRv1/sbix 表情符號 · 多語系回退"]
    HOOK -->|"例外 / SEH 立即切換回原生算繪"| ERR["saeot_errors.jsonl\n+ 設定視窗白話錯誤說明"]
```

---

## 核心功能

| 領域 | 重點特色 |
|---|---|
| **零相依原生建置** | 支援 Windows 10 (1809+/22H2) 與 Windows 11（`x64` / `x86` / `ARM64`），靜態 `/MT` CRT — **0 個外部 DLL、0 個系統檔案修改**。 |
| **全層級字型算繪** | 涵蓋 GDI（支援 8K `16384×2048`）、Uniscribe、DirectWrite（`dwrite`/`DWriteCore`）、Direct2D、GDI+（`PARGB`）、Java Swing/JBR（`freetype.dll`）、可見 `conhost.exe`、互動式 MSI 與傳統 Win32 標題列。 |
| **透明 NFD → NFC 與剪貼簿偵測** | 不修改原文字與檔名，透明將韓文字母、日文濁音/半濁音及越南/歐洲組合字元於 DirectWrite/Uniscribe/GDI/GDI+ 及終端機（`wt.exe` PowerShell/Git Bash、`conhost`）中自然以 NFC 算繪，並提供即時 NFC↔NFD 雙向測試與 **剪貼簿 NFD 通知/轉換**（略過 `CF_HDROP` 檔案複製）。 |
| **三層全域字型替換** | 依 **自訂字型規則 > Windows UI（含字級）> 通用樣式** 優先順序套用於 Win32 與 WinUI 3/XAML，支援 `*` 替換徽章、缺字區段補齊、程式內複製/貼上與循環阻擋。 |
| **全彩表情符號與專屬符號** | 支援 `COLRv1`/`sbix`/`CBDT` 全彩表情符號（ZWJ、膚色、鍵帽）及啟用期間生效的 **Saeot Symbols**（``、`⌘⌥⌃⇧`、Nintendo、Tux），字型替換下完整保留。 |
| **HiDPI 標題列與殼層圖示** | `100%–600%` DPI 與 11 種邊框 0px 對齊、1:1 拖曳同步，支援依圖示尺寸自訂捷徑箭頭與 UAC 盾牌圖示。 |
| **macOS 鍵盤輸入 *(實驗性)*** | **特殊字元快速鍵** · **子詞游標移動** · **相容性** 三分頁整合：94 種 Option（`⌥`/`⌥+⇧`）快速鍵（死鍵一按即出，Google Docs PNG 自動貼上預設關閉）、子詞移動/刪除、例外開關/備註與唯讀內建防作弊/遊戲保護清單。 |
| **細緻控制、效能監視與自動更新** | 跟隨系統主題色與常駐景深陰影的 WinUI 3 設定視窗，整合 **診斷與日誌**（日誌·saeot 專用效能監視·EBDT）、**一般** 自動更新檢查（`release`/`beta` SHA-256）、系統匣紅色 `!` 未讀錯誤徽章與 5 種內建語言。 |
| **7 層安全防護與 0.001 秒還原** | `LastErrorGuard`、核心沙箱與三層防作弊隔離、SEH 熔斷機制、白話錯誤診斷，按 **`Ctrl+Alt+Shift+F12`** 立即還原。 |

### WinUI 3 即時設定視窗

<p align="center">
  <img src="docs-site/assets/settings-en.png" alt="saeot WinUI 3 設定視窗 — 算繪與即時 FreeType 預覽" width="840" />
</p>
<p align="center">
  <img src="docs-site/assets/nfd-en.png" alt="saeot WinUI 3 — 透明 NFD → NFC 算繪與剪貼簿 NFD 偵測" width="840" />
</p>
<p align="center">
  <img src="docs-site/assets/macinput-en.png" alt="saeot WinUI 3 — macOS 鍵盤輸入支援" width="840" />
</p>
<p align="center">
  <img src="docs-site/assets/brand-icons-showcase.png" alt="saeot 應用程式圖示與 Windows 11 三態系統匣圖示" width="840" />
</p>

---

## 安裝與原始碼建置

### 1) 系統安裝程式（建議）

前往 [GitHub Releases](https://github.com/sky923/saeot/releases) 下載 `saeot-v2.18.0-win11-<arch>-setup.exe`（`x64` / `arm64` / `x86`）執行安裝。

> [!NOTE]
> **Windows 11 智慧型應用程式控制 (SAC):** 開啟 SAC 時會封鎖未簽署程式（無「仍要執行」選項）。請至 **Windows 安全性 → 應用程式與瀏覽器控制 → 智慧型應用程式控制設定** 設為 *關閉*（Defender 與 SmartScreen 維持運作）。詳見 [FAQ.md](FAQ.md)。

| 操作 | 指令 | 說明 |
|---|---|---|
| **互動安裝** | `saeot-*-setup.exe` | UAC → 使用條款 → 目標路徑（預設 `C:\Program Files\saeot`）→ 自動啟動 |
| **靜默安裝** | `saeot-*-setup.exe /S [/DIR="D:\Apps\saeot"]` | 無人值守安裝（顯示並自動同意條款） |
| **徹底解除安裝** | `saeot_setup.exe /UNINSTALL [/DELETE-SETTINGS \| /KEEP-SETTINGS]` | 詢問是否刪除 `.ini` 設定，帶參數可略過詢問 |
| **CLI 控制** | `saeot_cli status [--brief \| --font <名>]` · `nfd-render` · `nfd-clipboard` · `fontsub` · `system` · `macinput` · `upgrade` | 狀態診斷、NFD→NFC 與剪貼簿設定、字型追蹤、殼層圖示、頻道切換（`release`/`beta`）與 SHA-256 升級 |
| **立即還原** | `Ctrl + Alt + Shift + F12` | `0.001 秒` 還原 Windows 原生 ClearType |
| **手動解除安裝** | [分步指南](docs/04-safety-and-recovery.md#manual-uninstall) · [網頁指南 ↗](https://sky923.github.io/saeot/download.html#manual-uninstall) | 僅用 Windows 內建工具清理排程、登錄檔與檔案 |

### 2) 從原始碼建置

```powershell
# 1. 複製儲存庫與子模組 (FreeType 2.13.3 + MinHook v1.3.4)
git clone --recursive https://github.com/sky923/saeot.git
cd saeot

# 2. 檢查建置環境（加 -InstallMissing 自動補齊缺少工具）
pwsh -NoProfile -ExecutionPolicy Bypass -File .\scripts\setup-build-env.ps1

# 3. 編譯 Release + 產生安裝程式與 ZIP [一般使用者]
pwsh -NoProfile -ExecutionPolicy Bypass -File .\scripts\build.ps1 -Config Release -Arch all -Package

# 4. 執行 288 項自動化測試 [一般使用者]
.\dist\x64\saeot_tests.exe

# 5. 註冊自動啟動 / 完全移除 [建議系統管理員]
.\dist\x64\saeot_cli.exe install
.\dist\x64\saeot_cli.exe uninstall
```

---

## 瀏覽器與應用程式覆蓋範圍

| 瀏覽器 / 框架 | 介面 UI | 內文算繪 | 備註 |
|---|---|---|---|
| **Mozilla Firefox** *(建議)* | **FreeType 直接套用** *(主程序 + WebRender)* | **主程序與 WebRender GPU 直接套用** | 尊重內容程序 `Win32kLockdown` 與 `CIG+ACG` 沙箱（`SANDBOX (Lock)`） |
| **Chrome · Edge · WebView2** | **僅原生瀏覽器 UI 直接套用** *(WebUI 設定/DevTools 與 WebView2 採 CIG 系統校準)* | **`Avalon.Graphics` + `unhint_cache`/`ebdt_cache` 鏡像（+ 選用漢字強化）** | 尊重核心 CIG（`MicrosoftSignedOnly`）；略過 GPU/工具子程序；預設 `off`，選 `hanja` 強化漢字 |
| **Windows 11 現代應用程式 (WinUI 2 / 3)** | **非 CIG 程式直接套用** *(檔案總管、記事本、終端機、設定；簽章鎖定程式採系統校準)* | **DirectWrite（`dwrite`/`DWriteCore`）FreeType + Direct2D 灰階與全彩表情符號** | 安裝時設定 AppContainer ACL；已開啟的 WinUI 程式重啟一次即生效 |
| **Electron · Qt · CEF · MFC · Win32** | **GDI / DirectWrite 介面直接套用** *(不含自訂光柵化器及 CIG/ACG 程式)* | **DirectWrite、GDI、GDI+ 與 `GetGlyphOutline`** | 早期 `QueueUserAPC` 注入、CEF/GPU 疊層安全純字型模式、Qt 96 DPI 零裁切 |
| **Windows 主控台 (`conhost.exe`)** | **僅可見視窗直接套用** *(含標題列；略過 ConPTY)* | **GDI/Uniscribe 可變 `wght`、全彩表情符號與混合 `Raster Fonts`** | 略過無介面 ConPTY（`HEADLESS`） |

---

## 文件目錄

| 文件 | 說明 |
|---|---|
| [README.md](README.md) · [README.ko.md](README.ko.md) · [README.ja.md](README.ja.md) · [README.zh-CN.md](README.zh-CN.md) | English · 한국어 · 日本語 · 简体中文 README |
| [FAQ.md](FAQ.md) | 常見問題（安全、防作弊、MacType、CIG、DPI、還原） |
| [SECURITY.md](SECURITY.md) | 權限邊界、未簽署驗證、排除程序與漏洞回報 |
| [docs/01-architecture.md](docs/01-architecture.md) | 系統架構、執行時序與模組說明 *(KO)* |
| [docs/02-macos-rendering-spec.md](docs/02-macos-rendering-spec.md) | 六階段算繪管線、回退鏈與預設集 *(KO)* |
| [docs/03-windows-font-apis.md](docs/03-windows-font-apis.md) | API Hook 對照與 Chrome/Edge CIG 雙重校準 *(KO)* |
| [docs/04-safety-and-recovery.md](docs/04-safety-and-recovery.md) | 七層安全防護、排除清單、還原與手動移除 *(KO)* |
| [docs/05-build-and-deployment.md](docs/05-build-and-deployment.md) | 建置封裝流程與 CLI 參考 *(KO)* |
| [docs/06-changelog-and-worklog.md](docs/06-changelog-and-worklog.md) | 版本更新紀錄與驗證歷程 *(KO)* |
| [docs/07-color-emoji-rendering.md](docs/07-color-emoji-rendering.md) | 彩色表情符號格式、`conhost.exe` 與 Win32 標題列覆蓋層 *(KO)* |
| [lang/README.md](lang/README.md) | `.lang` 多語系套件新增指南 |

---

## 授權與第三方聲明

| 元件 | 授權條款 | 備註 |
|---|---|---|
| **saeot 與 ARM64 內聯 Hook** | [MIT License](LICENSE) | Copyright © 2026-2027 sky923 · 原創實作，0 個外部執行階段 DLL |
| **FreeType 2.13.3** | The FreeType Project License (FTL) | Portions © 2024 The FreeType Project — [THIRD_PARTY_LICENSES.txt](THIRD_PARTY_LICENSES.txt) |
| **MinHook v1.3.4 & HDE 32/64** | BSD 2-Clause License | x86/x64 建置靜態連結 |

---

*Copyright © 2026-2027 sky923 (saeot) · MIT License*
