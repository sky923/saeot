<p align="center">
  <img src="docs-site/assets/app-icon-256.png" alt="saeot (새옷) App Icon — Obsidian Glass Wipe" width="88" height="88" />
</p>

# saeot (새옷) — Ultra-Lightweight macOS Font & Color Emoji Engine for Windows 10 / 11

<p align="center">
  <strong>English</strong> · <a href="README.ko.md">한국어</a> · <a href="FAQ.md">FAQ</a> · <a href="SECURITY.md">Security &amp; Trust</a> · <a href="https://sky923.github.io/saeot/">Official Website</a>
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

**saeot** (*"new clothes"* in Korean) replaces Windows ClearType's RGB color fringing and aggressive grid-fitting with a **FreeType 2.13.3** **macOS CoreGraphics / CoreText** rendering pipeline. It delivers smooth, unhinted macOS grayscale typography and full-color emojis across Explorer, browsers, IDEs, `conhost.exe` (`cmd`/`pwsh`), and legacy Win32 apps — **without modifying any Windows system files**.

- **Official Website (5 languages auto-detected)**: https://sky923.github.io/saeot/
- **Downloads (`master` = Stable Release · `develop` = Beta)**: https://github.com/sky923/saeot/releases
- **FAQ (SmartScreen, Smart App Control, Anti-Cheat, MacType, CIG, Recovery)**: [FAQ.md](FAQ.md)

<p align="center">
  <img src="docs-site/assets/comparison-macos-vs-native.png" alt="saeot macOS Sequoia + Color Emoji vs Windows Native ClearType 1:1 Comparison" width="880" />
</p>

> [!IMPORTANT]
> **Transparency & Safety Summary**
> - **Unsigned open-source builds**: Compiled publicly by [GitHub Actions](.github/workflows/build-release.yml) with `SHA256SUMS.txt`. Not EV code-signed yet, so SmartScreen / Smart App Control may warn — see [SECURITY.md](SECURITY.md) and [FAQ.md](FAQ.md).
> - **Anti-Cheat safety**: Kernel/PPL and major anti-cheat processes are excluded by default (`ObRegisterCallbacks` detection included). For competitive games (Vanguard, EAC, BattlEye, FACEIT), pausing via `Ctrl+Alt+Shift+F12` is still recommended.
> - **100% local & offline**: Zero telemetry. Errors log locally to `%ProgramData%\saeot\logs\saeot_errors.jsonl` (full trace log `saeot_diag.jsonl` is OFF by default).
> - **ARM64 status**: Cross-compiled and packaged in CI, pending physical Snapdragon/ARM64 hardware verification.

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
| **Zero-Dependency Native Builds** | Windows 10 (1809+/22H2) & Windows 11 (`x64`, `x86`, `ARM64`) with static `/MT` CRT — **0 external runtime DLLs** and **0 modified OS files**. |
| **Full-Stack Font Rendering** | Covers GDI (up to 8K `16384×2048`), Uniscribe, DirectWrite (`dwrite`/`DWriteCore`), Direct2D, GDI+, visible `conhost.exe`, font-install dialogs, and legacy Win32 titlebars. |
| **3-Tier Font Substitution** | System-wide font & Windows UI size replacement (**Custom Rules > Windows UI > Common Styles**) across legacy Win32 and modern WinUI 3/XAML — with live missing-region detection, per-region companion fallbacks, and circular-loop blocking. |
| **Color Emojis & Platform Symbols** | Full-color `COLRv1`/`sbix`/`CBDT` emojis (incl. ZWJ, skin tones & keycaps) plus built-in **Saeot Symbols** (``, `⌘⌥⌃⇧`, Nintendo buttons, Linux Tux) active only while saeot is ON — guaranteed even under Font Substitution. |
| **Pixel-Locked HiDPI Titlebars** | 0px DWM alignment across `100%–600%` DPI and 11 Win32 border styles, 1:1 lockstep drag, and animation-synced native DWM handoff. |
| **macOS Keyboard Input *(Experimental)*** | Opt-in 94 macOS Option (`⌥`) / Option+Shift (`⌥+⇧`) shortcuts (1-tap dead keys, IME-independent) + macOS-style Subword (`CamelCase`/symbol) cursor navigation & deletion. Completely unhooks `WH_KEYBOARD_LL` when OFF or in games. |
| **Fine Controls & Update Channels** | Grayscale / LCD / Aliased modes, Hinting, Subpixel, EBDT/`gasp` unhinted & optional Hanja-only `glyf` mirrors (`chromium-boost`), 5 built-in languages, Dark/Light UI, and `release` / `beta` auto-updater (SHA-256 verified). |
| **7-Layer Safety & 0.001s Rollback** | Global `LastErrorGuard`, kernel sandbox & 3-layer anti-cheat isolation, per-process SEH circuit breaker, plain-language error inspector, and instant **`Ctrl+Alt+Shift+F12`** native rollback. |

### WinUI 3 Live Settings Window (v2.6.0)

<p align="center">
  <img src="docs-site/assets/settings-en.png" alt="saeot v2.6.0 WinUI 3 Settings — Rendering & Live FreeType Preview" width="840" />
</p>
<p align="center">
  <img src="docs-site/assets/macinput-en.png" alt="saeot v2.6.0 WinUI 3 — macOS Keyboard Input (Experimental)" width="840" />
</p>
<p align="center">
  <img src="docs-site/assets/brand-icons-showcase.png" alt="saeot v2.6.0 Obsidian Glass Wipe App Icon & Windows 11 3-State System Tray Icon" width="840" />
</p>

---

## Installation & Build

### 1) System Installer Package (Recommended)

Download `saeot-v2.6.0-win11-<arch>-setup.exe` (`x64` / `arm64` / `x86`) from [GitHub Releases](https://github.com/sky923/saeot/releases).

> [!NOTE]
> **Windows 11 Smart App Control (SAC):** Unsigned builds are hard-blocked when SAC is *On* (no *Run anyway* button). Switch SAC to *Off* in **Windows Security → App & browser control → Smart App Control settings** (check the on-screen notice on older Windows 11 builds; Defender & SmartScreen remain active). Details: [FAQ.md](FAQ.md#1-1-windows-11-smart-app-control-is-blocking-installation-or-execution--what-should-i-do)

| Action | Command | Summary |
|---|---|---|
| **Interactive Install** | `saeot-*-setup.exe` | UAC elevation → User Terms → customizable folder (default `C:\Program Files\saeot`) → auto-start |
| **Silent Install** | `saeot-*-setup.exe /S [/DIR="D:\Apps\saeot"]` | Zero-click install (shows & auto-accepts User Terms) |
| **Clean Uninstall** | `saeot_setup.exe /UNINSTALL [/DELETE-SETTINGS \| /KEEP-SETTINGS]` | Interactive prompt to delete or keep `.ini` settings; pass flag to skip prompt with zero leftovers |
| **CLI Control & Status** | `saeot_cli status [--brief \| --font <name>]` · `fontsub` · `macinput` · `upgrade` | Full rendering/substitution/cycle report, font tracer, channel switch (`release`/`beta`), SHA-256 upgrade |
| **Instant Rollback** | `Ctrl + Alt + Shift + F12` | Reverts all apps to native Windows ClearType in `0.001s` |
| **Manual Uninstall** | [Step-by-Step Guide](docs/04-safety-and-recovery.md#manual-uninstall) · [Web Guide ↗](https://sky923.github.io/saeot/download.html#manual-uninstall) | Restore Task Scheduler, ClearType/`Avalon.Graphics`, font shadows & remove all files using Windows tools only |

### 2) Build from Source (Developers)

```powershell
# 1. Clone repository with submodules (FreeType 2.13.3 + MinHook v1.3.4)
git clone --recursive https://github.com/sky923/saeot.git
cd saeot

# 2. Verify build toolchain (add -InstallMissing to auto-install missing tools)
pwsh -NoProfile -ExecutionPolicy Bypass -File .\scripts\setup-build-env.ps1

# 3. Build Release for installed architectures + package installers & ZIPs [Standard user]
pwsh -NoProfile -ExecutionPolicy Bypass -File .\scripts\build.ps1 -Config Release -Arch all -Package

# 4. Run the 174-item automated verification suite [Standard user]
.\dist\x64\saeot_tests.exe

# 5. Register auto-start & launch / full uninstall [Administrator recommended]
.\dist\x64\saeot_cli.exe install
.\dist\x64\saeot_cli.exe uninstall
```

---

## Browser & App Coverage

| Browser / Framework | Chrome / UI | Content Rendering | Notes |
|---|---|---|---|
| **Mozilla Firefox** *(Recommended)* | **Direct FreeType** | **Direct FreeType (Parent + WebRender GPU)** | Content `Win32kLockdown` sandbox safely respected (`SANDBOX (Lock)`) |
| **Chrome · Edge · WebView2** | **Direct FreeType** | **`Avalon.Graphics` + `unhint_cache` / `ebdt_cache` mirrors (+ optional Hanja `glyf` boost)** | Never bypasses kernel CIG (`MicrosoftSignedOnly`); default `off` stays balanced while `hanja` sharpens CJK ideographs |
| **Modern Windows 11 (WinUI 2 / 3)** | **Direct FreeType** | **Direct `DWriteCore.dll` + DirectWrite + Direct2D** | AppContainer ACLs configured at install; restart already-open WinUI apps once. CIG Store apps use OS calibration only |
| **Electron · Qt · CEF · MFC · Win32** | **Direct FreeType** | **100% Direct FreeType** | Early `QueueUserAPC` injection, Qt 96 DPI zero-clipping, `SYMBOL` & multi-script fallback |
| **Windows Console (`conhost.exe`)** | **Visible windows only** | **Variable `wght`, color emoji & hybrid `Raster Fonts`** | Headless ConPTY instances skipped (`HEADLESS`) |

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
| [FAQ.md](FAQ.md) | Frequently Asked Questions (Security, SmartScreen, Anti-Cheat, MacType, CIG, DPI, Recovery) — EN & KO |
| [SECURITY.md](SECURITY.md) | Security architecture, unsigned binary verification, process exclusions, and vulnerability reporting |
| [README.ko.md](README.ko.md) | 한국어 README (Korean overview) |
| [docs/01-architecture.md](docs/01-architecture.md) | System architecture, Mermaid runtime sequence, and module breakdown *(KO)* |
| [docs/02-macos-rendering-spec.md](docs/02-macos-rendering-spec.md) | 6-stage macOS rendering pipeline, symbol/multi-script fallback, and presets *(KO)* |
| [docs/03-windows-font-apis.md](docs/03-windows-font-apis.md) | GDI / Uniscribe / DirectWrite / D2D / GDI+ hook map & Chrome/Edge CIG dual calibration *(KO)* |
| [docs/04-safety-and-recovery.md](docs/04-safety-and-recovery.md) | 7-layer safety architecture, exclusions, recovery paths & manual uninstall guide *(KO)* |
| [docs/05-build-and-deployment.md](docs/05-build-and-deployment.md) | Build & packaging pipeline, CLI reference, and troubleshooting *(KO)* |
| [docs/06-changelog-and-worklog.md](docs/06-changelog-and-worklog.md) | Release changelog & verification history *(KO)* |
| [docs/07-color-emoji-rendering.md](docs/07-color-emoji-rendering.md) | Color emoji formats, `conhost.exe` hybrid rendering, and Win32 titlebar overlay spec *(KO)* |
| [lang/README.md](lang/README.md) | Guide for adding community `.lang` localization packs |

---

## License & Third-Party Notices

| Component | License | Notes |
|---|---|---|
| **saeot & ARM64 Inline Hooks** | [MIT License](LICENSE) | Original implementation, 0 external runtime DLLs |
| **FreeType 2.13.3** | The FreeType Project License (FTL) | Portions © 2024 The FreeType Project — [THIRD_PARTY_LICENSES.txt](THIRD_PARTY_LICENSES.txt) |
| **MinHook v1.3.4 & HDE 32/64** | BSD 2-Clause License | Statically linked in x86/x64 builds |
