<p align="center">
  <img src="docs-site/assets/app-icon-256.png" alt="saeot (새옷) App Icon" width="88" height="88" />
</p>

# saeot (새옷) — Pure Grayscale Font & Color Emoji Engine for Windows 10 / 11

<p align="center">
  <strong>English</strong> · <a href="README.ko.md">한국어</a> · <a href="README.ja.md">日本語</a> · <a href="README.zh-CN.md">简体中文</a> · <a href="README.zh-TW.md">繁體中文</a> · <a href="FAQ.md">FAQ</a> · <a href="SECURITY.md">Security &amp; Trust</a> · <a href="https://sky923.github.io/saeot/">Official Website</a>
</p>

<p align="center">
  <a href="https://sky923.github.io/saeot/"><img src="https://img.shields.io/badge/Website-sky923.github.io%2Fsaeot-047857?style=flat-square" alt="Website" /></a>
  <a href="https://github.com/sky923/saeot/releases"><img src="https://img.shields.io/github/v/release/sky923/saeot?style=flat-square&color=047857&label=Release" alt="Latest Stable Release" /></a>
  <a href="https://github.com/sky923/saeot/stargazers"><img src="https://img.shields.io/github/stars/sky923/saeot?style=flat-square" alt="GitHub Stars" /></a>
  <img src="https://img.shields.io/badge/Windows%2010%20%2F%2011-x64%20%7C%20x86%20%7C%20ARM64-0078d4?style=flat-square" alt="Windows 10 / 11 x64 x86 ARM64" />
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-MIT%20(FTL%20%2B%20BSD--2--Clause)-blue?style=flat-square" alt="License" /></a>
  <img src="https://img.shields.io/badge/i18n-EN%20%7C%20한국어%20%7C%20日本語%20%7C%20简体中文%20%7C%20繁體中文-6366f1?style=flat-square" alt="Multilanguage" />
</p>

<p align="center">
  <a href="#how-it-works">How It Works</a> · <a href="#key-features">Key Features</a> · <a href="#installation--build">Install &amp; Build</a> · <a href="#browser--app-coverage">Browser Coverage</a> · <a href="#documentation">Docs</a>
</p>

**saeot** (*"new clothes"* in Korean) replaces ClearType RGB fringing and aggressive grid-fitting with a **FreeType 2.13.3** unhinted grayscale and optical stem-darkening pipeline. It renders clean typography and full-color emoji across Explorer, browsers, IDEs, `conhost.exe`, and legacy Win32 apps without modifying OS files.

- **Website (5 languages)**: https://sky923.github.io/saeot/
- **Releases (`master` = Release · `develop` = Beta)**: https://github.com/sky923/saeot/releases
- **FAQ**: [FAQ.md](FAQ.md)

<p align="center">
  <img src="docs-site/assets/comparison-macos-vs-native.png" alt="saeot Pure Grayscale + Color Emoji vs Windows ClearType 1:1 Comparison" width="880" />
</p>

> [!IMPORTANT]
> **Security & Safety**
> - **Unsigned builds**: Compiled publicly via [GitHub Actions](.github/workflows/build-release.yml) with `SHA256SUMS.txt`. SmartScreen or Smart App Control may warn — see [SECURITY.md](SECURITY.md) and [FAQ.md](FAQ.md).
> - **Anti-Cheat**: Protected OS/PPL and major anti-cheat processes are excluded (`ObRegisterCallbacks` detected). Pause with `Ctrl+Alt+Shift+F12` before competitive games (Vanguard, EAC, BattlEye, FACEIT).
> - **Local only**: Zero telemetry. Errors log to `%ProgramData%\saeot\logs\saeot_errors.jsonl` (`saeot_diag.jsonl` is OFF by default).
> - **ARM64**: Cross-compiled in CI; physical ARM64 hardware testing is still pending.

---

## How It Works

```mermaid
flowchart LR
    U["User Control\nsaeot_tray (WinUI 3)\nsaeot_cli"] <--> IPC[("SharedControl IPC v2\nLock-Free Atomic State & Alerts")]
    IPC <--> SVC["saeot_svc.exe\nWinEvent + 500ms Delta Sweep\nSandbox & Headless CUI Filter"]
    SVC -->|"Selective GUI Injection\n(saeot_helper32 for x86)"| HOOK["saeot_hook*.dll\nGDI · Uniscribe · DirectWrite\nDirect2D · GDI+ · Titlebar Overlay"]
    HOOK --> FT["MacOSFreeTypeEngine\nUnhinted · Stem Darkening · EBDT Bypass\nCOLRv1/sbix Emoji · Multi-Script Fallback"]
    HOOK -->|"Fault / SEH -> Instant Native Bypass"| ERR["saeot_errors.jsonl\n+ Plain-Language Settings Alerts"]
```

---

## Key Features

| Area | Highlights |
|---|---|
| **Zero-Dependency Native Builds** | Windows 10 (1809+/22H2) & Windows 11 (`x64`, `x86`, `ARM64`), static `/MT` CRT — **0 external DLLs**, **0 OS file edits**. |
| **Full-Stack Font Rendering** | GDI (up to 8K `16384×2048`), Uniscribe, DirectWrite (`dwrite`/`DWriteCore`), Direct2D, GDI+ (`PARGB`), Java Swing/JBR (`freetype.dll`), visible `conhost.exe`, interactive MSI dialogs, and legacy Win32 titlebars. |
| **Transparent NFD → NFC & Clipboard** | Renders decomposed NFD scripts (Hangul Jamo, Japanese Kana, Vietnamese/European combining marks) as composed NFC across DirectWrite/Uniscribe/GDI/GDI+ and terminals (`wt.exe` PowerShell/Git Bash, `conhost`) without mutating text/paths, plus live NFC↔NFD editor & **clipboard NFD detection/conversion** (`CF_HDROP`-safe). |
| **3-Tier Font Substitution** | System-wide font and UI size replacement (**Custom Rules > Windows UI > Common Styles**) for Win32 and WinUI 3/XAML, with `*` replacement badges, missing-region fallbacks, in-app copy/paste, and cycle blocking. |
| **Color Emoji & Platform Symbols** | `COLRv1`/`sbix`/`CBDT` color emoji (ZWJ, skin tones, keycaps) plus **Saeot Symbols** (``, `⌘⌥⌃⇧`, Nintendo, Tux) while active — preserved under Font Substitution. |
| **HiDPI Titlebars & Shell Icons** | 0px DWM alignment (`100%–600%` DPI, 11 border styles), 1:1 drag tracking, animation-synced DWM handoff, and per-size shortcut arrow / UAC shield icon customization. |
| **macOS Keyboard Input** | 3-tab UI (**Special Characters** · **Subword Navigation** · **Compatibility**): opt-in 94 Option (`⌥`/`⌥+⇧`) shortcuts (2-step combining accents or 1-tap, optional Google Docs PNG fallback default OFF), subword (`CamelCase`/symbol) move & delete, unified exclusion toggles/notes & read-only anti-cheat/game catalog. |
| **Controls, Monitor & Auto-Updater** | System theme-colored WinUI 3 UI with always-on scroll depth, unified **Diagnostics & Logs** (Logs · saeot-only Performance Monitor · EBDT), **General** auto-check updates (`release`/`beta` SHA-256), tray red `!` unread-error badge, and 5 built-in languages. |
| **7-Layer Safety & 0.001s Rollback** | `LastErrorGuard`, kernel sandbox & 3-layer anti-cheat isolation, SEH circuit breaker, plain-language error inspector, and **`Ctrl+Alt+Shift+F12`** instant rollback. |

### WinUI 3 Live Settings Window

<p align="center">
  <img src="docs-site/assets/settings-en.png" alt="saeot WinUI 3 Settings — Rendering & Live FreeType Preview" width="840" />
</p>
<p align="center">
  <img src="docs-site/assets/nfd-en.png" alt="saeot WinUI 3 — Transparent NFD to NFC Rendering & Clipboard NFD Detection" width="840" />
</p>
<p align="center">
  <img src="docs-site/assets/macinput-en.png" alt="saeot WinUI 3 — macOS Keyboard Input" width="840" />
</p>
<p align="center">
  <img src="docs-site/assets/brand-icons-showcase.png" alt="saeot App Icon & Windows 11 3-State System Tray Icon" width="840" />
</p>

---

## Installation & Build

### 1) System Installer (Recommended)

Download `saeot-v2.18.0-win11-<arch>-setup.exe` (`x64` / `arm64` / `x86`) from [GitHub Releases](https://github.com/sky923/saeot/releases).

> [!NOTE]
> **Windows 11 Smart App Control (SAC):** When SAC is *On*, unsigned builds are blocked without a *Run anyway* option. Turn SAC *Off* in **Windows Security → App & browser control → Smart App Control settings** (check the on-screen notice on older builds; Defender and SmartScreen stay active). Details: [FAQ.md](FAQ.md#1-1-windows-11-smart-app-control-is-blocking-installation-or-execution--what-should-i-do)

| Action | Command | Summary |
|---|---|---|
| **Interactive Install** | `saeot-*-setup.exe` | UAC → User Terms → target folder (default `C:\Program Files\saeot`) → auto-start |
| **Silent Install** | `saeot-*-setup.exe /S [/DIR="D:\Apps\saeot"]` | Unattended install (shows and auto-accepts User Terms) |
| **Clean Uninstall** | `saeot_setup.exe /UNINSTALL [/DELETE-SETTINGS \| /KEEP-SETTINGS]` | Prompts to delete or keep `.ini` settings; flags skip the prompt |
| **CLI Control** | `saeot_cli status [--brief \| --font <name>]` · `nfd-render` · `nfd-clipboard` · `fontsub` · `system` · `macinput` · `upgrade` | Diagnostics, NFD→NFC & clipboard modes, font tracer, shell icons, channel switch (`release`/`beta`), SHA-256 upgrade |
| **Instant Rollback** | `Ctrl + Alt + Shift + F12` | Restores native ClearType in `0.001s` |
| **Manual Uninstall** | [Step-by-Step Guide](docs/04-safety-and-recovery.md#manual-uninstall) · [Web Guide ↗](https://sky923.github.io/saeot/download.html#manual-uninstall) | Restore Task Scheduler, registry, and remove all files using Windows tools only |

### 2) Build from Source

```powershell
# 1. Clone with submodules (FreeType 2.13.3 + MinHook v1.3.4)
git clone --recursive https://github.com/sky923/saeot.git
cd saeot

# 2. Check build toolchain (-InstallMissing installs missing tools)
pwsh -NoProfile -ExecutionPolicy Bypass -File .\scripts\setup-build-env.ps1

# 3. Build Release + installers & ZIPs [Standard user]
pwsh -NoProfile -ExecutionPolicy Bypass -File .\scripts\build.ps1 -Config Release -Arch all -Package

# 4. Run 288-item test suite [Standard user]
.\dist\x64\saeot_tests.exe

# 5. Register auto-start / full uninstall [Administrator recommended]
.\dist\x64\saeot_cli.exe install
.\dist\x64\saeot_cli.exe uninstall
```

---

## Browser & App Coverage

| Browser / Framework | Chrome / UI | Content Rendering | Notes |
|---|---|---|---|
| **Mozilla Firefox** *(Recommended)* | **Direct FreeType** *(Parent + WebRender)* | **Direct FreeType (Parent + WebRender GPU)** | Content `Win32kLockdown` & `CIG+ACG` sandboxes respected (`SANDBOX (Lock)`) |
| **Chrome · Edge · WebView2** | **Direct FreeType on native browser UI only** *(WebUI Settings/DevTools & WebView2 use CIG OS calibration)* | **`Avalon.Graphics` + `unhint_cache`/`ebdt_cache` mirrors (+ optional Hanja boost)** | Respects kernel CIG (`MicrosoftSignedOnly`); GPU/utility subprocesses skipped; default `off`, `hanja` boosts CJK ideographs |
| **Modern Windows 11 (WinUI 2 / 3)** | **Direct FreeType on non-CIG apps** *(Explorer, Notepad, Terminal, Settings; signature-locked apps use OS calibration)* | **DirectWrite (`dwrite`/`DWriteCore`) FreeType + Direct2D grayscale & color emoji** | AppContainer ACLs set at install; restart already-open WinUI apps once. CIG Store apps & WebView2 use OS calibration |
| **Electron · Qt · CEF · MFC · Win32** | **Direct FreeType on GDI/DirectWrite UI** *(excludes self-rasterizers & CIG/ACG apps)* | **DirectWrite, GDI, GDI+ & `GetGlyphOutline`** | Early `QueueUserAPC` injection, Safe Font-Only Mode for CEF/GPU overlays, Qt 96 DPI zero-clipping |
| **Windows Console (`conhost.exe`)** | **Direct FreeType on visible windows only** *(incl. titlebar; ConPTY skipped)* | **GDI/Uniscribe variable `wght`, color emoji & hybrid `Raster Fonts`** | Headless ConPTY skipped (`HEADLESS`) |

---

## Star History

<a href="https://star-history.com/#sky923/saeot&Date">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="https://api.star-history.com/svg?repos=sky923/saeot&type=Date&theme=dark" />
    <source media="(prefers-color-scheme: light)" srcset="https://api.star-history.com/svg?repos=sky923/saeot&type=Date&theme=light" />
    <img alt="Star History Chart" src="https://api.star-history.com/svg?repos=sky923/saeot&type=Date" />
  </picture>
</a>

---

## Documentation

| Document | Description |
|---|---|
| [FAQ.md](FAQ.md) | Frequently Asked Questions (Security, Anti-Cheat, MacType, CIG, DPI, Recovery) — EN & KO |
| [SECURITY.md](SECURITY.md) | Privilege boundaries, unsigned binary verification, exclusions, vulnerability reporting |
| [README.ko.md](README.ko.md) | 한국어 README |
| [README.ja.md](README.ja.md) | 日本語 README |
| [README.zh-CN.md](README.zh-CN.md) | 简体中文 README |
| [README.zh-TW.md](README.zh-TW.md) | 繁體中文 README |
| [docs/01-architecture.md](docs/01-architecture.md) | System architecture, runtime sequence, and modules *(KO)* |
| [docs/02-macos-rendering-spec.md](docs/02-macos-rendering-spec.md) | 6-stage rendering pipeline, fallback chain, and presets *(KO)* |
| [docs/03-windows-font-apis.md](docs/03-windows-font-apis.md) | API hook map & Chrome/Edge CIG dual calibration *(KO)* |
| [docs/04-safety-and-recovery.md](docs/04-safety-and-recovery.md) | 7-layer safety, exclusions, recovery & manual uninstall *(KO)* |
| [docs/05-build-and-deployment.md](docs/05-build-and-deployment.md) | Build & packaging pipeline, CLI reference, troubleshooting *(KO)* |
| [docs/06-changelog-and-worklog.md](docs/06-changelog-and-worklog.md) | Release changelog & verification history *(KO)* |
| [docs/07-color-emoji-rendering.md](docs/07-color-emoji-rendering.md) | Color emoji formats, `conhost.exe`, and Win32 titlebar overlay *(KO)* |
| [lang/README.md](lang/README.md) | Guide for adding `.lang` localization packs |

---

## License & Third-Party Notices

| Component | License | Notes |
|---|---|---|
| **saeot & ARM64 Inline Hooks** | [MIT License](LICENSE) | Copyright © 2026-2027 sky923 · Original code, 0 external runtime DLLs |
| **FreeType 2.13.3** | The FreeType Project License (FTL) | Portions © 2024 The FreeType Project — [THIRD_PARTY_LICENSES.txt](THIRD_PARTY_LICENSES.txt) |
| **MinHook v1.3.4 & HDE 32/64** | BSD 2-Clause License | Statically linked in x86/x64 builds |

---

*Copyright © 2026-2027 sky923 (saeot) · MIT License*
