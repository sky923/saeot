<p align="center">
  <img src="docs-site/assets/app-icon-256.png" alt="saeot (새옷) App Icon — Obsidian Glass Wipe" width="88" height="88" />
</p>

# saeot (새옷) — Ultra-Lightweight macOS Font & Color Emoji Engine for Windows 11

<p align="center">
  <strong>English</strong> · <a href="README.ko.md">한국어</a> · <a href="FAQ.md">FAQ</a> · <a href="SECURITY.md">Security &amp; Trust</a> · <a href="https://sky923.github.io/saeot/">Website</a>
</p>

<p align="center">
  <a href="https://sky923.github.io/saeot/"><img src="https://img.shields.io/badge/Website-sky923.github.io%2Fsaeot-10b981?style=flat-square" alt="Website" /></a>
  <a href="https://github.com/sky923/saeot/releases"><img src="https://img.shields.io/github/v/release/sky923/saeot?style=flat-square&color=10b981&label=Release" alt="Latest Stable Release" /></a>
  <a href="https://github.com/sky923/saeot/stargazers"><img src="https://img.shields.io/github/stars/sky923/saeot?style=flat-square" alt="GitHub Stars" /></a>
  <img src="https://img.shields.io/badge/Windows%2011-x64%20%7C%20x86%20%7C%20ARM64-0078d4?style=flat-square" alt="Windows 11 x64 x86 ARM64" />
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-MIT%20(FTL%20%2B%20BSD--2--Clause)-blue?style=flat-square" alt="License" /></a>
  <img src="https://img.shields.io/badge/i18n-English%20%7C%20한국어%20%7C%20日本語%20%7C%20简体中文%20%7C%20繁體中文-6366f1?style=flat-square" alt="Multilanguage" />
</p>

**saeot** (*"new clothes"* in Korean) replaces Windows 11 ClearType's subpixel RGB fringing and grid-fitting distortion with a **FreeType 2.13.3** **macOS CoreGraphics / CoreText** rendering pipeline — bringing smooth, unhinted macOS grayscale typography and full-color emojis to File Explorer, browsers, IDEs, `conhost.exe` (`cmd`/`pwsh`), legacy Win32 titlebars, and classic Win32 apps **without modifying any Windows system files**.

- **Official Website (EN / KO / JA / ZH-CN / ZH-TW auto-detected)**: https://sky923.github.io/saeot/
- **Releases (`master` = Release / `develop` = Beta · x64 / ARM64 / x86)**: https://github.com/sky923/saeot/releases
- **Frequently Asked Questions (SmartScreen, Anti-Cheat, MacType, CIG, DPI, Recovery)**: [FAQ.md](FAQ.md)

<p align="center">
  <img src="docs-site/assets/comparison-macos-vs-native.png" alt="saeot macOS Sequoia + Color Emoji vs Windows Native ClearType 1:1 Comparison" width="880" />
</p>

> **Experimental Version & Transparency Notice**
> - **Experimental status**: saeot is actively stabilizing compatibility across the entire Windows app ecosystem (excluding protected OS/kernel/security processes). By installing or using it, you implicitly accept the local-only diagnostic logging and AS-IS terms shown in the installer and Settings → **User Terms**.
> - **Unsigned binaries & SmartScreen**: Release binaries are built publicly via [GitHub Actions](.github/workflows/build-release.yml) with `SHA256SUMS.txt` checksums, but are not EV code-signed yet — Windows SmartScreen or heuristic AV scanners may show a warning. You can audit the full C++20 source and build locally in ~2 minutes. See [SECURITY.md](SECURITY.md) and [FAQ.md](FAQ.md).
> - **Anti-Cheat safety**: Kernel/PPL processes and major anti-cheat engines are excluded by default (`ObRegisterCallbacks` handle-stripping detection included). For competitive online games (Vanguard, EAC, BattlEye, FACEIT, etc.), we still conservatively recommend pausing saeot (`Ctrl+Alt+Shift+F12` or Tray → Pause) while gaming.
> - **Privacy**: 100% offline/local — zero telemetry. Diagnostic logs stay strictly on your machine (`%ProgramData%\saeot\logs\saeot_errors.jsonl`; full trace log `saeot_diag.jsonl` is OFF by default).
> - **ARM64 status**: Native ARM64 inline trampolines are cross-compiled and packaged in CI, but have not yet been verified on physical Snapdragon/ARM64 hardware — feedback from ARM64 testers is very welcome!

---

## How It Works

```mermaid
flowchart LR
    U["User Control\nsaeot_tray (Light/Dark UI)\nsaeot_cli"] <--> IPC[("SharedControl IPC v2\nLock-Free Atomic State & Alerts")]
    IPC <--> SVC["saeot_svc.exe\nWinEvent + 500ms Delta Sweep\nKernel Sandbox & Headless CUI Filter"]
    SVC -->|"Selective GUI Injection\n(saeot_helper32 for x86)"| HOOK["saeot_hook*.dll\nGDI · Uniscribe · DirectWrite\nDirect2D · GDI+ · Titlebar Overlay"]
    HOOK --> FT["MacOSFreeTypeEngine\nUnhinted · Stem Darkening · EBDT Bypass\nCOLRv1/sbix Emoji · SYMBOL · 8-Slot CJK/Script Fallback"]
    HOOK -->|"Fault / SEH -> Instant Native Bypass"| ERR["saeot_errors.jsonl\n+ Plain-Language Settings/Tray Alerts"]
```

---

## Key Features

| Area | Highlights |
|---|---|
| **Zero-Dependency Native Builds** | **Windows 10 (1809+ / 22H2) & Windows 11** `x64`, `x86` (MinHook), and `ARM64` (custom inline trampolines) built with static `/MT` CRT — **0 external runtime DLLs** and **0 modified Windows system files** |
| **Full-Stack Rendering** | GDI (`ExtTextOut`/`TextOut`/`PolyTextOut`/`GetGlyphOutline`/`XFORM` up to `16384×2048` 8K rows), Uniscribe (`ScriptTextOut` respecting `fNoGlyphIndex`), DirectWrite (`dwrite`/`DWriteCore`/`BitmapRenderTarget`), Direct2D 1.1+, GDI+, visible `conhost.exe` (`cmd`/`pwsh`), selective Windows font-install progress dialogs (`dllhost.exe` COM Surrogate), legacy Win32 titlebar overlays, and optional self-rendering (`ApplyToTray`) |
| **System-Wide Font Substitution** | Chrome-style connected 3-tier WinUI 3 **Font Substitution** tabs with per-tab independent enable checkboxes (**1st Font Group Rules > 2nd Windows UI System Fonts > 3rd Common Style Fonts**) & `saeot_cli fontsub` across GDI, DirectWrite, GDI+, UxTheme & legacy Windows UI — with live Unicode `cmap` missing-region detection across **all 3 tiers**, per-slot system-default fallback (default ON), region-filtered companion font pickers, automatic **circular-substitution (infinite-loop) detection & runtime blocking**, and zero `C:\Windows\Fonts` modifications |
| **macOS Keyboard Input *(Experimental)*** | Chrome-style 2-tab WinUI 3 **macOS Keyboard Input** page, tray toggles & `saeot_cli macinput` offering ① **94 macOS Option (`⌥`) / Option+Shift (`⌥+⇧`) special character shortcuts** (physical scan-code IME-independent, 5 dead keys 1-tap direct, per-item disable passthrough, excluded apps) and ② **macOS-style Subword (`CamelCase` + acronyms + digits + symbols) cursor navigation & deletion** (`←/→/Backspace/Delete`, default OFF, configurable UIA-unavailable fallback to `Ctrl+←/→/BS/Del` vs original passthrough, excluded apps). Auto-detects Korean 103/106-key (`Left Alt`) vs standard keyboard (`Both Alt`), supports consecutive inputs while holding trigger, and completely unhooks `WH_KEYBOARD_LL` when disabled or when anti-cheat/protected games run |
| **Pixel-Locked HiDPI Titlebars** | 0px X/Y alignment with Windows 11 DWM across `100%–600%` DPI (`16384×384`, 6K/8K ready) and 11 Win32 window border styles (`Sizable`, `FixedDialog`, `FixedSingle`, `Fixed3D`, `ToolWindow`, `Maximized`), Smart 1:1 Lockstep drag & targeted native DWM handoff synced to OS animation settings |
| **Multi-Script, Platform Symbols, Raster & Color Emoji** | `COLRv1`/`COLRv0`/`sbix`/`CBDT` full-color emojis (**full UTS #51 ZWJ, Fitzpatrick skin-tone, composite family/couple/handshake `👨‍👩‍👧‍👦 👩‍❤️‍👨 🫱🏻‍🫲🏿`, and color keycap `1️⃣ #️⃣` OpenType shaping & cell-fitted alignment across `conhost.exe`, GDI, and legacy titlebars**), built-in **"Saeot Symbols"** vector TrueType fallback (**Apple Logo ``/`U+F8FF`/`U+F302`/`U+F179`/`U+E711`/`U+F0035`, 28 Apple Keyboard symbols `⌘⌥⌃⇧⇪⌫⌦⎋⏎⏻…`, Nintendo Switch/DS/3DS controller buttons `U+E000–E124`, and Linux Tux Penguin `U+F17C`/`U+F31A`/`U+E712`/`U+F033D`**, active ONLY while saeot is ON without modifying `C:\Windows\Fonts`), guaranteed on legacy titlebars, GDI/Uniscribe, and DirectWrite even when **Font Substitution** or missing-region policies are enabled, `SYMBOL_CHARSET` (`Webdings`/`Wingdings`/`Symbol`/`Marlett`), charset-ordered multi-script fallback, and **hybrid `Raster Fonts` (`Terminal`) rendering** |
| **Fine-Grained Controls & Update Channels** | Grayscale / LCD (RGB/BGR) / Aliased 1-bit, Hinting (`None`/`Light`/`Standard`), Subpixel (`1`/`2`/`4`/`8`), EBDT embedded-bitmap bypass & on-demand `gasp` unhinted + optional **Hanja-only `glyf` optical stem darkening** mirrors (`ebdt_cache` + `unhint_cache`, `chromium-boost <off\|hanja\|all>`, default `off`), Windows 11 system Dark/Light mode (`auto`/`light`/`dark`), work-area auto-fit UI, and **channel-aware GitHub Releases updater (`release` stable-only default / `beta` latest across both)** with smart tray visibility, Settings/CLI update banners, and post-upgrade restart list |
| **7-Layer Safety & 0.001s Recovery** | Global `LastErrorGuard`, kernel sandbox & 3-layer anti-cheat isolation (`CIG`/`Win32kLockdown`/`Untrusted`/PPL + BattlEye/EAC/Vanguard launcher/directory/parent exclusion + suspended-process guard), per-process SEH circuit breaker, isolated `saeot_errors.jsonl` with plain-language OS error explanations, and instant **`Ctrl+Alt+Shift+F12`** native rollback |

### WinUI 3 Live Settings Window (v2.4.1)

<p align="center">
  <img src="docs-site/assets/settings-en.png" alt="saeot v2.3.0 WinUI 3 Settings — Rendering & Live FreeType Preview" width="840" />
</p>
<p align="center">
  <img src="docs-site/assets/macinput-en.png" alt="saeot v2.3.0 WinUI 3 — macOS Keyboard Input (Experimental)" width="840" />
</p>
<p align="center">
  <img src="docs-site/assets/brand-icons-showcase.png" alt="saeot v2.3.0 Obsidian Glass Wipe App Icon & Windows 11 3-State System Tray Icon" width="840" />
</p>

---

## Installation & Build (Windows 10 1809+ / Windows 11 · x64 / ARM64 / x86)

### 1) System Installer Package (Recommended)

Download the installer for your architecture (`saeot-v2.4.1-win11-<arch>-setup.exe`) from [GitHub Releases](https://github.com/sky923/saeot/releases).

> [!NOTE]
> **Windows 11 Smart App Control Notice:** Because `saeot` is distributed as an unsigned open-source build, Windows 11 **Smart App Control (SAC)** in *On* mode will block installation and execution outright (unlike SmartScreen, SAC offers no *Run anyway* button or per-app exclusion). To run `saeot`, switch SAC to *Off* under **Windows Security → App & browser control → Smart App Control settings** (on older Windows 11 builds this cannot be undone without resetting Windows — check the on-screen notice first; standard Defender & SmartScreen remain active). Details: [FAQ.md](FAQ.md#1-1-windows-11-smart-app-control-is-blocking-installation-or-execution--what-should-i-do)

| Mode | Command / Action | Details |
|---|---|---|
| **Interactive Setup** | Run `saeot-*-setup.exe` | Requests UAC admin → **User Terms** → customizable install directory (default `C:\Program Files\saeot`) → auto-start registration |
| **Silent Install** | `saeot-*-setup.exe /S` | Zero-click install (displays User Terms & auto-accepts) |
| **Custom Path Silent** | `saeot-*-setup.exe /S /DIR="D:\Apps\saeot"` | Installs to custom folder and registers verified install path (`HKLM\SOFTWARE\saeot`) |
| **Clean Uninstall (Prompt or Skip Flag)** | `saeot_setup.exe /UNINSTALL` *(`/DELETE-SETTINGS` \| `/KEEP-SETTINGS`)* · `saeot_cli uninstall` *(`--delete-settings` \| `--keep-settings`)* | Interactive uninstall asks whether to **also delete user settings & logs (`saeot.ini`, `font_sub.ini`, `mac_input.ini`, `logs`)**; passing `/DELETE-SETTINGS` (`/PURGE`) or `/KEEP-SETTINGS` decides immediately and skips the prompt (zero leftovers across install folder, caches, `AppUserModelId` & registry) |
| **CLI Status, Control & Upgrade** | `saeot_cli status [--brief\|--font <name>]` / `fontsub` / `macinput` / `channel <release\|beta>` / `upgrade` / `theme <auto\|light\|dark>` / `chromium-boost <off\|hanja\|all>` | Inspect a full rendering & input status report (engine, optical/OS registry sync, caches/symbols, 3-tier font substitution + cycle diagnostics, macOS Keyboard Input (Experimental), session app rollup & error logs) or trace any single font, configure font substitution / macOS input, switch update channels, or upgrade (SHA-256 verified) |
| **Instant Native Rollback** | `Ctrl + Alt + Shift + F12` | Immediately reverts all processes to native Windows ClearType in 0.001s |
| **Manual Uninstall (Installed or Source-Built)** | [Step-by-Step Guide](docs/04-safety-and-recovery.md#5-언인스톨러-없이-수동으로-완전-제거하는-방법-설치-패키지--직접-빌드-등록-공통) · [Web Guide ↗](https://sky923.github.io/saeot/download.html#manual-uninstall) | Restore Task Scheduler, ClearType/`Avalon.Graphics`, font shadows & registry keys and delete install, build (`build/`·`dist/`), and source folders using only built-in Windows tools |

### 2) Build from Source (Developers)

```powershell
# 1. Clone repository with submodules (FreeType 2.13.3 + MinHook v1.3.4)
git clone --recursive https://github.com/sky923/saeot.git
cd saeot

# 2. Verify build toolchain (add -InstallMissing to auto-install missing tools)
pwsh -NoProfile -ExecutionPolicy Bypass -File .\scripts\setup-build-env.ps1

# 3. Build Release for installed architectures + package installers & ZIPs [Standard user]
pwsh -NoProfile -ExecutionPolicy Bypass -File .\scripts\build.ps1 -Config Release -Arch all -Package

# 4. Run the 163-item automated verification suite [Standard user]
.\dist\saeot_tests.exe

# 5. Register auto-start & launch / full uninstall [Administrator recommended]
.\dist\saeot_cli.exe install
.\dist\saeot_cli.exe uninstall
```

---

## Browser & App Coverage

| Browser / Framework | Chrome / UI (Tabs, Menus) | Content Rendering | Notes |
|---|---|---|---|
| **Mozilla Firefox** *(Recommended)* | **Direct FreeType** | **Direct FreeType (Parent + WebRender GPU)** | Content `Win32kLockdown` sandbox safely respected (`SANDBOX (Lock)`) |
| **Chrome · Edge · WebView2** | **Direct FreeType** | **Light/Dark balanced `Avalon.Graphics` + `unhint_cache` (`gasp 0x000A`) & `ebdt_cache` mirrors + optional Hanja-only `glyf` boost (`off` default / `hanja` / `all`)** | Never bypasses kernel CIG (`MicrosoftSignedOnly`); default `off` keeps balanced rendering while `hanja` sharpens dense ideographs without touching Hangul/Kana/Latin |
| **Modern Windows 11 Apps (WinUI 2 · WinUI 3)** | **Direct FreeType** *(WinUI 3 apps, File Explorer, Notepad, Terminal, Settings)* | **Direct `DWriteCore.dll` + DirectWrite + Direct2D** | AppContainer permissions are configured automatically at install. **Restart already-open WinUI apps once** so pre-cached glyphs refresh. Signature-locked Store apps (CIG/PPL) & embedded WebView2 keep OS security intact with OS calibration only; Lock Screen & Task Manager are safely excluded |
| **Electron · Qt · CEF · MFC · Classic Win32** | **Direct FreeType** | **100% Direct FreeType** | Early `QueueUserAPC` injection, Qt 96 DPI (100% scale) `GGO_METRICS` zero-clipping fix, `ScriptTextOut` `fNoGlyphIndex`, `SYMBOL`, multi-script fallback |
| **Windows Console (`conhost.exe`)** | **Visible windows only** | **Variable `wght`, color emoji & hybrid `Raster Fonts`** | Headless ConPTY instances are skipped (`HEADLESS`) |

---

## Star History

<a href="https://star-history.com/#sky923/saeot&Date">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="https://api.star-history.com/svg?repos=sky923/saeot&type=Date&theme=dark" />
    <source media="(prefers-color-scheme: light)" srcset="https://api.star-history.com/svg?repos=sky923/saeot&type=Date" />
    <img alt="Star History Chart" src="https://api.star-history.com/svg?repos=sky923/saeot&type=Date" />
  </picture>
</a>

---

## Documentation

| Document | Description |
|---|---|
| [FAQ.md](FAQ.md) | Frequently Asked Questions (Security, SmartScreen, Anti-Cheat, MacType, Chrome CIG, DPI/6K/8K, Raster Fonts, Recovery) — English & Korean |
| [SECURITY.md](SECURITY.md) | Security architecture, unsigned binary verification, process exclusion policy, and vulnerability reporting |
| [README.ko.md](README.ko.md) | 한국어 README (Korean overview) |
| [docs/01-architecture.md](docs/01-architecture.md) | System architecture, Mermaid runtime sequence, and module breakdown *(KO)* |
| [docs/02-macos-rendering-spec.md](docs/02-macos-rendering-spec.md) | 6-stage macOS rendering pipeline, symbol/multi-script fallback, and presets *(KO)* |
| [docs/03-windows-font-apis.md](docs/03-windows-font-apis.md) | GDI / Uniscribe / DirectWrite / D2D / GDI+ hook map & Chrome/Edge CIG dual calibration *(KO)* |
| [docs/04-safety-and-recovery.md](docs/04-safety-and-recovery.md) | 7-layer safety architecture, mandatory exclusions, recovery paths & step-by-step manual uninstall guide *(KO)* |
| [docs/05-build-and-deployment.md](docs/05-build-and-deployment.md) | Build & packaging pipeline, CLI reference, and troubleshooting *(KO)* |
| [docs/06-changelog-and-worklog.md](docs/06-changelog-and-worklog.md) | Full release changelog & verification history *(KO)* |
| [docs/07-color-emoji-rendering.md](docs/07-color-emoji-rendering.md) | Color emoji formats, `conhost.exe` hybrid rendering, and Win32 titlebar overlay spec *(KO)* |
| [lang/README.md](lang/README.md) | Guide for adding community `.lang` localization packs |

---

## License & Third-Party Notices

| Component | License | Notes |
|---|---|---|
| **saeot & ARM64 Inline Hooks** | [MIT License](LICENSE) | Original implementation, 0 external runtime DLLs |
| **FreeType 2.13.3** | The FreeType Project License (FTL) | Portions © 2024 The FreeType Project — [THIRD_PARTY_LICENSES.txt](THIRD_PARTY_LICENSES.txt) |
| **MinHook v1.3.4 & HDE 32/64** | BSD 2-Clause License | Statically linked in x86/x64 builds |
