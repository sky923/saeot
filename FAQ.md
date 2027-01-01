# Frequently Asked Questions (FAQ) — saeot (새옷)

<p align="center">
  <a href="#english-faq"><strong>English FAQ</strong></a> · <a href="#한국어-faq"><strong>한국어 FAQ</strong></a> · <a href="https://sky923.github.io/saeot/faq.html">Interactive Web FAQ ↗</a> · <a href="README.md">README</a> · <a href="SECURITY.md">SECURITY.md</a>
</p>

---

<a id="english-faq"></a>
## English FAQ

**Quick Index**
- **Security & Trust**: [1. SmartScreen / AV](#1-why-does-windows-smartscreen-or-my-antivirus-warn-about-saeot) · [1-1. Smart App Control](#1-1-windows-11-smart-app-control-is-blocking-installation-or-execution--what-should-i-do) · [2. Admin UAC](#2-why-does-the-installer-ask-for-administrator-privileges) · [3. Anti-Cheat](#3-is-saeot-safe-to-use-with-anti-cheat-games-vanguard-easyanticheat-battleye-faceit) · [4. Privacy & Telemetry](#4-does-saeot-collect-telemetry-or-connect-to-the-internet)
- **Rendering & Compatibility**: [5. vs. MacType](#5-how-is-saeot-different-from-mactype) · [6. Chrome/Edge vs Firefox](#6-why-do-chrome--edge-web-pages-behave-differently-from-firefox) · [7. Modern WinUI Apps](#7-does-saeot-work-with-modern-windows-11-apps-winui-2--winui-3--explorer-notepad-terminal-settings-store) · [8. 6K/8K & DPI](#8-what-resolutions-dpi-scales-and-monitors-are-supported) · [9. conhost & Raster Fonts](#9-does-saeot-support-legacy-conhostexe-cmdpwsh-and-raster-fonts-terminal) · [10. ARM64](#10-does-saeot-work-on-windows-11-arm64-snapdragon-x-etc) · [10-1. NFD → NFC Display & Clipboard](#10-1-how-does-transparent-nfd--nfc-rendering-and-clipboard-nfd-detection-work)
- **Performance & Recovery**: [11. CPU & RAM](#11-how-much-cpu-and-ram-does-saeot-use) · [12. App Exclusions / Crashes](#12-what-if-a-specific-app-looks-wrong-or-crashes) · [13. Pause & Uninstall](#13-how-do-i-pause-or-completely-uninstall-saeot) · [14. Manual Uninstall](#14-how-do-i-manually-uninstall-saeot-installed-or-built-from-source--registered-without-using-the-uninstaller-or-saeot_cli) · [15. macOS Keyboard Input](#15-how-does-the-experimental-macos-keyboard-input-feature-work-and-is-it-safe-with-games--anti-cheat)

### Security, Trust & Antivirus

#### 1. Why does Windows SmartScreen or my antivirus warn about `saeot`?
Two reasons:
1. **Unsigned binaries**: Releases lack a paid EV certificate, so SmartScreen flags an unknown publisher.
2. **Process hooking**: `saeot` hooks GDI/DirectWrite APIs via `CreateRemoteThread`/`QueueUserAPC` (like MacType or Windhawk), which heuristic AV engines may flag.

**Verification:**
- Every release is compiled publicly by [GitHub Actions](.github/workflows/build-release.yml) with `SHA256SUMS.txt`.
- All C++20 source is open and buildable locally via `.\scripts\build.ps1`. See [SECURITY.md](SECURITY.md).

#### 1-1. Windows 11 Smart App Control is blocking installation or execution — what should I do?
**Smart App Control (SAC)** enforces a hard block with no *Run anyway* button or allowlist. When SAC is **On**, unsigned builds and hook DLLs are blocked.
- Switch SAC to **Off** in **Windows Security → App & browser control → Smart App Control settings** (Defender and SmartScreen stay active).
- On older Windows 11 builds, turning SAC off requires a Windows reset to re-enable; check the Settings notice first.
- Verify every official release with `SHA256SUMS.txt`.

#### 2. Why does the installer ask for Administrator privileges?
Elevation is used only to:
- Install into `C:\Program Files\saeot` and set `ALL APPLICATION PACKAGES` read/execute ACLs for WinUI 3/UWP apps.
- Hook elevated desktop apps (Regedit, Task Scheduler, elevated terminals) and register optional auto-start.
- **No Windows system files (`C:\Windows\Fonts`, `gdi32.dll`, `dwrite.dll`) are modified.**

#### 3. Is `saeot` safe to use with Anti-Cheat games (Vanguard, EasyAntiCheat, BattlEye, FACEIT)?
`saeot` excludes **30+ OS, PPL, security, and anti-cheat processes** and respects `ObRegisterCallbacks` handle stripping. Because kernel anti-cheats are strict toward injectors, **pause or exit `saeot` before competitive online games** (`Ctrl+Alt+Shift+F12` or Tray → *Quit saeot completely*).

#### 4. Does `saeot` collect telemetry or connect to the internet?
- **Zero telemetry**: Logs (`%ProgramData%\saeot\logs\saeot_errors.jsonl`; `saeot_diag.jsonl` OFF by default) stay strictly local.
- **Only network access**: `saeot_tray.exe` and `saeot_cli.exe` query `api.github.com/repos/sky923/saeot/releases` for updates (SHA-256 verified). `saeot_hook*.dll` has no networking imports.

---

### Rendering, Browsers & Compatibility

#### 5. How is `saeot` different from MacType?
| Aspect | MacType | saeot (새옷) |
|---|---|---|
| **Modern Windows APIs** | GDI-focused; limited DirectWrite/WinUI 3/CIG | Unified **GDI, Uniscribe, DirectWrite, Direct2D, GDI+, WinUI 3** |
| **Chrome / Edge CIG** | Often requires disabling sandbox flags | **Respects CIG** via balanced `Avalon.Graphics` + `unhint_cache`/`ebdt_cache` mirrors |
| **Color Emoji & Titlebars** | Not supported | **`COLRv1`/`COLRv0`/`sbix`/`CBDT` color emoji** in Win32, `conhost.exe`, and 0px-aligned titlebars |
| **HiDPI & `Raster Fonts`** | Legacy limits | Up to **8K (`16384px`), `100%–600%` DPI**, hybrid `Raster Fonts` (`Terminal`) |
| **Architectures** | x86/x64 | Static `/MT` **`x64` / `x86` / `ARM64`**, 0 external DLLs |

#### 6. Why do Chrome / Edge web pages behave differently from Firefox?
Chrome/Edge renderers enforce kernel **CIG (`MicrosoftSignedOnly`)**, blocking unsigned DLLs. Instead of weakening browser security, `saeot`:
1. Applies direct FreeType only to Chrome/Edge **native browser UI** (tabs, address bar, menus in the non-CIG main process). **WebUI pages** (`Settings`, DevTools), **WebView2**, and **web content** run in CIG renderers.
2. Syncs `Avalon.Graphics` gamma/contrast for Light/Dark balance.
3. Supplies unhinted `gasp` (`unhint_cache`) and EBDT-free (`ebdt_cache`) font mirrors (leaving `C:\Windows\Fonts` untouched).

Use **Mozilla Firefox** for direct FreeType rendering on both browser UI and web content (Parent + WebRender GPU; `Win32kLockdown` and `CIG+ACG` sandboxes respected).

#### 7. Does `saeot` work with modern Windows 11 apps (WinUI 2 / WinUI 3 — Explorer, Notepad, Terminal, Settings, Store)?
Yes:

| App Type | Examples | Handling |
|---|---|---|
| **Standard WinUI 3** | Windows App SDK apps (non-CIG) | **DirectWrite (`DWriteCore.dll`/`dwrite.dll`) FreeType** + Direct2D grayscale & color emoji |
| **Built-in WinUI 2 / XAML** | Explorer, Notepad, Windows Terminal, Settings | **DirectWrite (`dwrite.dll`) FreeType** + Direct2D grayscale & color emoji (AppContainer ACLs set at install) |
| **Signature-locked Store apps** | Microsoft Store (`WinStore.App.exe`) | **OS calibration only** (CIG/PPL respected; not injected) |
| **Embedded WebView2** | Web views inside WinUI apps | **OS calibration + font mirrors** (same as Chrome/Edge CIG) |
| **Critical OS hosts** | Lock Screen, Task Manager, `dwm.exe` | **Excluded** for stability |

- **Already-open apps**: Close and reopen once to refresh cached glyph atlases.
- **Vertical/rotated text**: Automatically falls back to native DirectWrite.

#### 8. What resolutions, DPI scales, and monitors are supported?
- **Resolutions**: `720p` to **6K/8K / Super-Ultrawide** (`16384×2048` GDI rows, `16384×384` titlebars).
- **DPI**: Verified `100%–400%` (`96–384 DPI`, headroom to `600%`), 0px titlebar alignment across 11 border styles, auto-scaled Settings/Setup dialogs on compact screens.

#### 9. Does `saeot` support legacy `conhost.exe` (`cmd`/`pwsh`) and `Raster Fonts` (`Terminal`)?
Yes. `saeot` attaches only to visible `ConsoleWindowClass` windows (skipping headless ConPTY), supports variable `wght` axes and cell-fitted color emoji, and renders hybrid `Raster Fonts` (native 7-bit ASCII bitmaps + FreeType non-English scripts, box-drawing, and color emoji).

#### 10. Does `saeot` work on Windows 11 ARM64 (Snapdragon X, etc.)?
Native ARM64 inline hooks are built and packaged in CI, but **physical ARM64 verification is still pending**. Report field results on GitHub Issues.

#### 10-1. How does Transparent NFD → NFC rendering and Clipboard NFD detection work?
Decomposed Unicode (NFD) strings from cross-platform files or messages (Hangul Jamo, Japanese Kana Dakuten/Handakuten, Vietnamese/European combining marks) are rendered visually as composed NFC across **DirectWrite, Uniscribe, GDI, and GDI+** without modifying underlying filenames, paths, or document buffers.
- **Terminal NFD Caret & Editing Parity (default ON)**: Normalizes NFD ConPTY input in Windows Terminal (PowerShell & Git Bash) and keeps PSReadLine / `conhost` caret positions aligned without modifying stdout or source files. Toggle under **Settings → Font Rendering** (or `saeot_cli nfd-render nfc|off`).
- **Clipboard NFD Detection (default ON — Notify)**: Alerts you when copied text contains NFD so you can convert it to NFC with one click (or switch to *Auto-convert*). File copies (`CF_HDROP`) are strictly ignored so filenames remain intact.

---

### Performance, Troubleshooting & Recovery

#### 11. How much CPU and RAM does `saeot` use?
- **Idle CPU**: `< 0.1%` (`SetWinEventHook` + 500ms delta sweep).
- **RAM**: A few MB for service/tray, bounded per-process LRU cache (`4,096` glyphs), zero-copy font file mapping. Inspect live saeot-only CPU, GPU, memory, and I/O under **Settings → Diagnostics & Logs → Performance**.

#### 12. What if a specific app looks wrong or crashes?
1. Open Settings → **Diagnostics & Logs → Logs** (`%ProgramData%\saeot\logs\saeot_errors.jsonl`) for plain-language error codes and one-click Quick Actions to exclude affected apps. Unread errors overlay a red `!` badge on the crisp tray icon.
2. Open Settings → **Rendering & Preview → Compatibility** to add the app (with an optional note and quick enable/disable toggle) — saved to `[ExcludeProcesses]` in `saeot.ini`.
3. Hook exceptions trigger a per-process **SEH circuit breaker**, preventing crashes and reverting that app to native rendering.
4. Report issues with relevant `saeot_errors.jsonl` lines on GitHub Issues.

#### 13. How do I pause or completely uninstall `saeot`?
- **Instant pause**: Press **`Ctrl + Alt + Shift + F12`** (or Tray → *Quit saeot completely*).
- **Clean uninstall**: Run **Windows Settings → Apps → saeot → Uninstall** (`saeot_setup.exe /UNINSTALL`) or elevated `saeot_cli uninstall`.
  - Interactive mode asks whether to delete or keep `.ini` settings (checked by default).
  - Pass **`/DELETE-SETTINGS`** (`/PURGE`, `--delete-settings`) or **`/KEEP-SETTINGS`** (`/KEEP-DATA`, `--keep-settings`) to skip the prompt (`/S` defaults to full deletion).
  - Restores ClearType/`Avalon.Graphics` backups, removes tasks, caches, registry keys, and install files (locked hook DLLs clear on next reboot).
- **Windows 10**: Supports **Windows 10 1809+/22H2** and **Windows 11** (`x64`/`x86`/`ARM64`).

#### 14. How do I manually uninstall `saeot` (installed OR built from source & registered) without using the uninstaller or `saeot_cli`?
`saeot` modifies no OS files and installs no kernel drivers or SCM services. Remove it in 7 steps:
1. **Stop processes**: Press `Ctrl+Alt+Shift+F12`, then end `saeot_svc.exe`, `saeot_tray.exe`, `saeot_helper32.exe`, `saeot_setup.exe`.
2. **Remove auto-start**: Delete `\saeot\SaeotService`, `\saeot\SaeotTray`, and `\saeot` in `taskschd.msc` (plus `SaeotService`/`SaeotTray` in `HKCU\Software\Microsoft\Windows\CurrentVersion\Run`).
3. **Clean font shadows**: Delete `Saeot Symbols (TrueType)` and `(saeot)`/`[saeot]`/`\saeot\` entries under `HKCU\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Fonts` (and legacy `HKLM` keys if upgrading from v1.6.2–v1.6.5), then restart `FontCache`.
4. **Restore ClearType & `Avalon.Graphics`**: Run `Win + R` → `cttune`, or restore `%LOCALAPPDATA%\saeot\native_registry_backup.ini` (`FontSmoothingGamma` in `1000–2200`).
5. **Clean Firefox profiles *(if used)***: Delete `SAEOT-SYMBOLS-BEGIN`…`END` blocks from `chrome\userContent.css` and `user.js`.
6. **Remove registry, `PATH` & shortcut**: Delete `HKCU\Software\saeot`, `HKCU\Software\Classes\AppUserModelId\saeot.Desktop`, `HKLM\SOFTWARE\saeot`, `Uninstall\saeot`, `App Paths\saeot_cli.exe`; strip install/`dist` from `Path`; delete `C:\ProgramData\Microsoft\Windows\Start Menu\Programs\새옷 (Saeot).lnk`.
7. **Delete folders & reboot**: Delete `%ProgramData%\saeot`, `%LOCALAPPDATA%\saeot`, `%TEMP%\saeot-*`, `C:\Program Files\saeot`, and for source builds `<repo>\build`, `<repo>\dist` (or `<repo>`). If a hook DLL is locked, reboot after Steps 1–6 first.

Full guide & PowerShell script: [docs/04-safety-and-recovery.md](docs/04-safety-and-recovery.md#manual-uninstall) · [Web Guide ↗](https://sky923.github.io/saeot/download.html#manual-uninstall).

#### 15. How does the experimental "macOS Keyboard Input" feature work, and is it safe with games / anti-cheat?
- **Unified 3-tab UI (default OFF)**:
  1. **94 Special Character Shortcuts**: Scan-code based (IME-independent), 5 dead keys (`` ` ``, `e`, `u`, `i`, `n`) output in 1 tap; unchecked items pass through. High-res transparent PNG fallback for Google Docs is optional (default OFF).
  2. **Subword (`CamelCase`/symbol) Navigation & Deletion**: `Trigger + ←/→` (`+Shift`) and `Trigger + Backspace/Delete`, with UIA fallback choice (`Ctrl+←/→/BS/Del` vs passthrough).
  3. **Compatibility**: Manage per-feature exclusions with enable/disable toggles, notes, scope filter, and read-only built-in anti-cheat/game protection rules.
- **Trigger Key**: Supports CapsLock, Left/Right/Both Alt, or Auto (Left Alt on Korean 103/106 keyboards).
- **Anti-Cheat safety**: Removes `WH_KEYBOARD_LL` via `UnhookWindowsHookEx` whenever OFF or when games/anti-cheat run.

---

<a id="한국어-faq"></a>
## 한국어 FAQ

**빠른 목차**
- **보안 · 신뢰**: [1. SmartScreen / 백신](#1-windows-smartscreen이나-백신에서-경고가-뜨는-이유는-무엇인가요) · [1-1. 스마트 앱 컨트롤](#1-1-windows-11-스마트-앱-컨트롤smart-app-control이-설치나-실행을-막는-경우-어떻게-해야-하나요) · [2. 관리자 권한](#2-설치-시-관리자-권한uac이-필요한-이유는-무엇인가요) · [3. 안티치트](#3-안티치트vanguard-easyanticheat-battleye-faceit-등가-있는-게임과-함께-써도-안전한가요) · [4. 개인정보 · 텔레메트리](#4-외부로-데이터를-전송하거나-텔레메트리를-수집하나요)
- **렌더링 · 호환성**: [5. MacType 비교](#5-기존-mactype과-어떤-점이-다른가요) · [6. Chrome/Edge vs Firefox](#6-chrome--edge-본문과-firefox의-적용-방식이-다른-이유는-무엇인가요) · [7. WinUI 최신 앱](#7-탐색기메모장설정스토어-같은-windows-11-최신-앱winui-2--winui-3도-지원하나요) · [8. 6K/8K · DPI](#8-어떤-해상도와-dpi-배율까지-지원하나요) · [9. conhost · 래스터 폰트](#9-conhostexe의-raster-fontsterminal에서도-한글과-이모지가-나오나요) · [10. ARM64](#10-arm64snapdragon-x-등에서도-동작하나요) · [10-1. NFD → NFC 표시 · 클립보드](#10-1-nfd--nfc-투명-렌더링과-클립보드-nfd-감지는-어떻게-동작하나요)
- **성능 · 복구**: [11. CPU · 메모리](#11-cpu와-메모리-사용량은-어느-정도인가요) · [12. 앱 제외 · 오류](#12-특정-프로그램에서-글자가-깨지거나-오류가-나면-어떻게-하나요) · [13. 중지 · 완전 제거](#13-즉시-끄거나-흔적-없이-완전히-제거하려면-어떻게-하나요) · [14. 수동 완전 제거](#14-새옷-설치-또는-직접-빌드-후-등록한-상태에서-언인스톨러saeot_cli-없이-수동으로-완전-제거하려면-어떻게-하나요) · [15. macOS 키 입력](#15-실험적-기능인-macos-키-입력-지원은-어떻게-동작하며-게임안티치트에서-안전한가요)

### 보안 · 신뢰 · 백신

#### 1. Windows SmartScreen이나 백신에서 경고가 뜨는 이유는 무엇인가요?
두 가지 이유 때문입니다.
1. **미서명 빌드**: 유료 EV 코드 서명이 없어 SmartScreen 경고가 뜹니다.
2. **프로세스 후킹**: MacType·Windhawk처럼 GUI 앱의 폰트 API를 후킹(`CreateRemoteThread`/`QueueUserAPC`)해 일부 백신이 오탐할 수 있습니다.

**검증 방법:**
- 모든 릴리스는 [GitHub Actions](.github/workflows/build-release.yml) 공개 빌드이며 `SHA256SUMS.txt`를 제공합니다.
- C++20 소스를 직접 검토하고 `.\scripts\build.ps1`로 로컬 빌드할 수 있습니다([SECURITY.md](SECURITY.md)).

#### 1-1. Windows 11 스마트 앱 컨트롤(Smart App Control)이 설치나 실행을 막는 경우 어떻게 해야 하나요?
**스마트 앱 컨트롤(SAC)**은 *추가 정보 → 실행* 버튼과 예외 목록이 없는 강제 차단 정책입니다. SAC가 **켜기** 상태면 미서명 빌드와 훅 DLL이 차단됩니다.
- **Windows 보안 → 앱 및 브라우저 컨트롤 → 스마트 앱 컨트롤 설정**에서 **끄기**로 변경하세요(Defender·SmartScreen 유지).
- 구형 Windows 11 빌드에서는 한 번 끄면 초기화 없이 다시 켤 수 없으므로 설정 안내를 먼저 확인하세요.
- 공식 릴리스는 `SHA256SUMS.txt`로 무결성을 검증할 수 있습니다.

#### 2. 설치 시 관리자 권한(UAC)이 필요한 이유는 무엇인가요?
- `C:\Program Files\saeot` 설치 및 WinUI 3/UWP 앱용 `ALL APPLICATION PACKAGES` 권한(ACL) 부여.
- 관리자 권한 앱(작업 스케줄러·레지스트리 편집기·관리자 터미널) 폰트 적용 및 자동 시작 등록.
- **`C:\Windows\Fonts`, `gdi32.dll`, `dwrite.dll` 등 OS 파일은 수정하지 않습니다.**

#### 3. 안티치트(Vanguard, EasyAntiCheat, BattlEye, FACEIT 등)가 있는 게임과 함께 써도 안전한가요?
**30종 이상의 OS·PPL·보안·안티치트 프로세스**를 원천 제외하고 `ObRegisterCallbacks` 보호를 존중합니다. 커널 안티치트는 인젝터에 민감하므로 **경쟁 게임 전에는 `Ctrl+Alt+Shift+F12` 또는 트레이 → `새옷 완전히 끄기`로 중지**하세요.

#### 4. 외부로 데이터를 전송하거나 텔레메트리를 수집하나요?
- **텔레메트리 없음**: 로그(`%ProgramData%\saeot\logs\saeot_errors.jsonl`, `saeot_diag.jsonl` 기본 꺼짐)는 로컬에만 저장됩니다.
- **유일한 네트워크 통신**: 업데이트 확인·업그레이드 시 `saeot_tray.exe`·`saeot_cli.exe`가 `api.github.com/repos/sky923/saeot/releases`를 조회하고 SHA-256을 검증합니다. 훅 DLL에는 네트워크 임포트가 없습니다.

---

### 렌더링 · 브라우저 · 호환성

#### 5. 기존 MacType과 어떤 점이 다른가요?
| 항목 | MacType | 새옷 (saeot) |
|---|---|---|
| **Windows 현대 API** | GDI 중심 · DirectWrite/WinUI 3 제한 | **GDI · Uniscribe · DirectWrite · Direct2D · GDI+ · WinUI 3** 통합 |
| **Chrome / Edge CIG** | 샌드박스 완화 필요 | **CIG 유지** — `Avalon.Graphics` 동기화 + `unhint_cache`/`ebdt_cache` 미러 |
| **컬러 이모지 · 타이틀바** | 미지원 | Win32·`conhost.exe`·0px 정렬 타이틀바 **`COLRv1`/`sbix`/`CBDT` 컬러 이모지** |
| **HiDPI · 래스터 폰트** | 구형 해상도 기준 | **8K(`16384px`) · `100%~600%` DPI**, `Raster Fonts`(`Terminal`) 하이브리드 |
| **아키텍처** | x86/x64 중심 | 정적 `/MT` **`x64` / `x86` / `ARM64`**, 외부 DLL 0개 |

#### 6. Chrome / Edge 본문과 Firefox의 적용 방식이 다른 이유는 무엇인가요?
Chrome·Edge 렌더러는 커널 **CIG(`MicrosoftSignedOnly`)**로 미서명 DLL을 차단합니다. 새옷은 보안을 유지한 채 비-CIG 메인 프로세스의 **네이티브 UI(탭·주소창·메뉴)**에만 FreeType을 직접 적용하고, CIG 렌더러로 그려지는 **웹 본문·WebUI(설정·DevTools)·WebView2**는 `Avalon.Graphics` 동기화와 무힌팅 `gasp`(`unhint_cache`)·EBDT 제거(`ebdt_cache`) 미러로 보정합니다. 웹 본문까지 직접 FreeType을 원하면 **Mozilla Firefox**(부모·WebRender GPU 직접 적용, 콘텐츠 샌드박스 보호)를 권장합니다.

#### 7. 탐색기·메모장·설정·스토어 같은 Windows 11 최신 앱(WinUI 2 / WinUI 3)도 지원하나요?
네:

| 앱 유형 | 예시 | 적용 방식 |
|---|---|---|
| **일반 WinUI 3** | Windows App SDK 앱 (비-CIG) | **DirectWrite(`DWriteCore.dll`·`dwrite.dll`) FreeType** + Direct2D 그레이스케일·컬러 이모지 |
| **기본 WinUI 2 / XAML** | 탐색기, 메모장, Windows Terminal, 설정 | **DirectWrite(`dwrite.dll`) FreeType** + Direct2D 그레이스케일·컬러 이모지 (AppContainer ACL 자동 설정) |
| **서명 잠금 스토어 앱** | Microsoft Store (`WinStore.App.exe`) | **OS 보정만 적용** (CIG/PPL 유지 · 미주입) |
| **앱 내 WebView2** | WinUI 내 웹 화면 | **OS 보정 + 폰트 미러** (Chrome/Edge CIG 동일) |
| **시스템 핵심 호스트** | 잠금 화면, 작업 관리자, `dwm.exe` | **안정성 제외** |

- **이미 열린 앱**: 글자 캐시 갱신을 위해 한 번 닫았다가 다시 여세요.
- **세로쓰기·회전 텍스트**: 깨짐 방지를 위해 Windows 기본 DirectWrite로 자동 전환됩니다.

#### 8. 어떤 해상도와 DPI 배율까지 지원하나요?
- **해상도**: `720p`~**6K/8K·슈퍼울트라와이드**(`16384×2048` GDI 행, `16384×384` 타이틀바).
- **DPI**: `100%~400%`(상한 `600%`)에서 11종 창 스타일 타이틀바 **0px 정렬**, 소형/고배율 화면에서 설정·설치 창 자동 축소.

#### 9. `conhost.exe`의 `Raster Fonts`(`Terminal`)에서도 한글과 이모지가 나오나요?
네. 가시 `ConsoleWindowClass`만 선별 적용하며, 7-bit ASCII는 원본 `Terminal` 비트맵을 유지하고 한글·CJK·박스 드로잉·컬러 이모지만 FreeType으로 콘솔 셀에 맞춰 합성합니다.

#### 10. ARM64(Snapdragon X 등)에서도 동작하나요?
자체 ARM64 인라인 훅이 포함되어 CI에서 빌드·패키징되지만, **실기기 검증은 진행 중**입니다. 테스트 결과는 GitHub Issues로 공유해 주세요.

#### 10-1. NFD → NFC 투명 렌더링과 클립보드 NFD 감지는 어떻게 동작하나요?
타 OS에서 온 파일명·문서·메시지의 NFD 자모·결합문자(한글 자모, 일본어 탁점/반탁점, 베트남어·유럽어 결합 기호)를 원본 파일명이나 앱 버퍼 수정 없이 **DirectWrite·Uniscribe·GDI·GDI+** 전 계층에서 NFC 완성형처럼 렌더링합니다.
- **터미널(WT · conhost) NFD 캐럿·편집 보정 (기본 켜짐)**: Windows Terminal(PowerShell·Git Bash)의 ConPTY 입력과 `conhost` 캐럿 위치를 보정해 NFD 입력·편집 시 캐럿 이탈과 자모 깨짐을 방지합니다. 설정 **폰트 렌더링** 탭 또는 `saeot_cli nfd-render nfc|off`에서 켜기·끄기를 전환할 수 있습니다.
- **클립보드 NFD 감지 (기본 켜짐 · 알림)**: NFD 텍스트 복사 시 클릭 한 번으로 NFC 변환하는 알림을 표시합니다(*자동 변환* 선택 가능). 파일 복사(`CF_HDROP`)는 건드리지 않아 파일 경로가 안전합니다.

---

### 성능 · 문제 해결 · 완전 복구

#### 11. CPU와 메모리 사용량은 어느 정도인가요?
- **유휴 CPU**: `0.1%` 미만(`SetWinEventHook` + 500ms 델타 스윕).
- **메모리**: 서비스/트레이 수 MB, 프로세스당 유한 LRU 캐시(`4,096`개), 대용량 폰트 제로카피 매핑. 설정 **진단 · 로그 → 성능** 탭에서 새옷 전용 실시간 CPU·GPU·메모리·I/O 그래프와 `saeot 프로세스`를 확인할 수 있습니다.

#### 12. 특정 프로그램에서 글자가 깨지거나 오류가 나면 어떻게 하나요?
1. 설정 창 **진단 · 로그 → 로그**(`%ProgramData%\saeot\logs\saeot_errors.jsonl`)에서 오류 해설과 원클릭 예외 추가(빠른 조치)를 확인합니다. 미확인 오류는 선명한 트레이 아이콘 위에 붉은 `!` 배지로 표시됩니다.
2. 설정 창 **렌더링·미리보기 → 호환성** 탭에서 실행 파일을 예외 목록에 추가합니다(선택 코멘트 및 토글 지원 · `saeot.ini` `[ExcludeProcesses]`에 저장).
3. 훅 예외 시 **SEH 서킷 브레이커**가 크래시를 막고 해당 앱만 순정 폰트로 전환합니다.
4. 관련 로그를 GitHub Issues에 제보해 주세요.

#### 13. 즉시 끄거나 흔적 없이 완전히 제거하려면 어떻게 하나요?
- **즉시 중지**: **`Ctrl + Alt + Shift + F12`** 또는 트레이 → **새옷 완전히 끄기**.
- **완전 제거**: **Windows 설정 → 앱 → 새옷 제거**(`saeot_setup.exe /UNINSTALL`) 또는 관리자 `saeot_cli uninstall`.
  - 대화형에서 `.ini` 설정 삭제/보존 선택(기본 체크).
  - **`/DELETE-SETTINGS`**(`/PURGE`, `--delete-settings`) 또는 **`/KEEP-SETTINGS`**(`/KEEP-DATA`, `--keep-settings`)로 질문 생략 가능(`/S` 기본은 전체 삭제).
  - ClearType/`Avalon.Graphics` 백업 원복, 작업·캐시·레지스트리·설치 폴더 삭제(잠긴 DLL은 다음 재부팅 시 삭제).
- **Windows 10**: **Windows 10 1809+/22H2** · **Windows 11**(`x64`/`x86`/`ARM64`) 지원.

#### 14. 새옷 설치 또는 직접 빌드 후 등록한 상태에서 언인스톨러·`saeot_cli` 없이 수동으로 완전 제거하려면 어떻게 하나요?
OS 파일 수정, 커널 드라이버, SCM 서비스가 없습니다. 아래 7단계로 제거합니다.
1. **프로세스 종료**: `Ctrl+Alt+Shift+F12` 후 `saeot_svc.exe`, `saeot_tray.exe`, `saeot_helper32.exe`, `saeot_setup.exe` 종료.
2. **자동 실행 제거**: `taskschd.msc`에서 `\saeot\SaeotService`·`\saeot\SaeotTray`·`\saeot` 삭제, `HKCU\Software\Microsoft\Windows\CurrentVersion\Run`의 `SaeotService`·`SaeotTray` 삭제.
3. **폰트 섀도우 정리**: `HKCU\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Fonts`에서 `Saeot Symbols (TrueType)` 및 `(saeot)`/`[saeot]`/`\saeot\` 항목 삭제(구버전 `HKLM` 포함) 후 `FontCache` 재시작.
4. **ClearType·`Avalon.Graphics` 복원**: `Win + R` → `cttune` 실행 또는 `%LOCALAPPDATA%\saeot\native_registry_backup.ini` 기준 복원(`FontSmoothingGamma` `1000~2200`).
5. **Firefox 프로필 정리 *(사용 시)***: `chrome\userContent.css`·`user.js`에서 `SAEOT-SYMBOLS-BEGIN`~`END` 구간 삭제.
6. **레지스트리·`PATH`·바로가기 삭제**: `HKCU\Software\saeot`, `AppUserModelId\saeot.Desktop`, `HKLM\SOFTWARE\saeot`, `Uninstall\saeot`, `App Paths\saeot_cli.exe` 삭제; `Path`에서 설치/`dist` 경로 제거; 시작 메뉴 `새옷 (Saeot).lnk` 삭제.
7. **폴더 삭제 및 재부팅**: `%ProgramData%\saeot`, `%LOCALAPPDATA%\saeot`, `%TEMP%\saeot-*`, `C:\Program Files\saeot`, 직접 빌드 시 `<소스>\build`·`dist`(또는 `<소스>`) 삭제. 훅 DLL이 잠겨 있으면 1~6단계 후 먼저 재부팅하세요.

상세 절차 및 PowerShell 스크립트: [docs/04-safety-and-recovery.md](docs/04-safety-and-recovery.md#manual-uninstall) · [웹 가이드 ↗](https://sky923.github.io/saeot/download.html#manual-uninstall).

#### 15. 실험적 기능인 'macOS 키 입력 지원'은 어떻게 동작하며 게임·안티치트에서 안전한가요?
- **통합 3탭 구성 (기본 꺼짐)**:
  1. **특수문자 94종**: 물리 스캔코드 기준(한/영 무관), 데드키 5종(`` ` ``, `e`, `u`, `i`, `n`) 1타 즉시 출력, 비활성 항목은 원본 전달. Google Docs 고해상도 투명 PNG 자동 붙여넣기는 선택 옵션(기본 비활성화)입니다.
  2. **서브워드(`CamelCase`/기호) 이동·삭제**: `트리거 + ←/→`(`+Shift`), `트리거 + Backspace/Delete`. UIA 불가 시 폴백(`Ctrl+←/→/BS/Del`) 또는 원본 수용 선택.
  3. **호환성**: 특수문자·서브워드 예외 앱을 토글(목록 유지)·코멘트·적용 대상·검색으로 통합 관리하며, 읽기 전용 내장 안티치트/게임 보호 목록을 표시합니다.
- **트리거 키**: CapsLock, 왼쪽/오른쪽/양쪽 Alt, 자동(한국어 103/106키는 왼쪽 Alt) 지원.
- **안티치트 보호**: 비활성 또는 게임·안티치트 실행 시 `WH_KEYBOARD_LL`을 `UnhookWindowsHookEx`로 완전 해제합니다.

---

*Copyright © 2026-2027 sky923 (새옷 · saeot) · MIT License*
