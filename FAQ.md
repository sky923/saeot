# Frequently Asked Questions (FAQ) — saeot (새옷)

<p align="center">
  <a href="#english-faq"><strong>English FAQ</strong></a> · <a href="#한국어-faq"><strong>한국어 FAQ</strong></a> · <a href="https://sky923.github.io/saeot/faq.html">Interactive Web FAQ ↗</a> · <a href="README.md">README</a> · <a href="SECURITY.md">SECURITY.md</a>
</p>

---

<a id="english-faq"></a>
## English FAQ

**Quick Index**
- **Security & Trust**: [1. SmartScreen / AV](#1-why-does-windows-smartscreen-or-my-antivirus-warn-about-saeot) · [1-1. Smart App Control](#1-1-windows-11-smart-app-control-is-blocking-installation-or-execution--what-should-i-do) · [2. Admin UAC](#2-why-does-the-installer-ask-for-administrator-privileges) · [3. Anti-Cheat](#3-is-saeot-safe-to-use-with-anti-cheat-games-vanguard-easyanticheat-battleye-faceit) · [4. Privacy & Telemetry](#4-does-saeot-collect-telemetry-or-connect-to-the-internet)
- **Rendering & Compatibility**: [5. vs. MacType](#5-how-is-saeot-different-from-mactype) · [6. Chrome/Edge vs Firefox](#6-why-do-chrome--edge-web-pages-behave-differently-from-firefox) · [7. Modern WinUI Apps](#7-does-saeot-work-with-modern-windows-11-apps-winui-2--winui-3--explorer-notepad-terminal-settings-store) · [8. 6K/8K & DPI](#8-what-resolutions-dpi-scales-and-monitors-are-supported) · [9. conhost & Raster Fonts](#9-does-saeot-support-legacy-conhostexe-cmdpwsh-and-raster-fonts-terminal) · [10. ARM64](#10-does-saeot-work-on-windows-11-arm64-snapdragon-x-etc)
- **Performance & Recovery**: [11. CPU & RAM](#11-how-much-cpu-and-ram-does-saeot-use) · [12. App Exclusions / Crashes](#12-what-if-a-specific-app-looks-wrong-or-crashes) · [13. Pause & Uninstall](#13-how-do-i-pause-or-completely-uninstall-saeot) · [14. Manual Uninstall](#14-how-do-i-manually-uninstall-saeot-installed-or-built-from-source--registered-without-using-the-uninstaller-or-saeot_cli) · [15. macOS Keyboard Input](#15-how-does-the-experimental-macos-keyboard-input-feature-work-and-is-it-safe-with-games--anti-cheat)

### Security, Trust & Antivirus

#### 1. Why does Windows SmartScreen or my antivirus warn about `saeot`?
Two reasons:
1. **Unsigned open-source binaries**: Release executables do not have a paid EV Code Signing certificate yet, so Windows SmartScreen shows an "Unknown publisher" warning by default.
2. **Process-level hooking**: Because `saeot` hooks GDI/DirectWrite font rendering APIs inside running GUI applications via `CreateRemoteThread` / `QueueUserAPC` (just like MacType, Windhawk, or Special K), heuristic antivirus engines can flag it as a false positive.

**How to verify before running:**
- Every release is compiled publicly from this repository by [GitHub Actions](.github/workflows/build-release.yml) with `SHA256SUMS.txt`.
- You can inspect 100% of the C++20 source code (zero obfuscation, zero external closed-source DLLs) and build it yourself locally via `.\scripts\build.ps1`.
- See [SECURITY.md](SECURITY.md) for full details.

#### 1-1. Windows 11 Smart App Control is blocking installation or execution — what should I do?
Unlike regular Windows SmartScreen, **Smart App Control (SAC)** enforces a hard block with **no "More info → Run anyway" button and no per-app/folder allowlist** (`Unblock-File` and Microsoft Defender exclusions do not affect SAC). Because `saeot` is currently distributed as an **unsigned open-source build**, PCs with Smart App Control set to **On** will block both `saeot-*-setup.exe` and its hook DLLs.
- To install and run `saeot`, open **Windows Security → App & browser control → Smart App Control settings** and switch it to **Off** (Microsoft Defender real-time protection and SmartScreen remain active).
- **Important**: On older Windows 11 builds, turning Smart App Control off cannot be reversed without resetting/reinstalling Windows (newer Windows 11 updates are rolling out a re-enable toggle — check the on-screen notice in Settings before deciding).
- Every official release is built publicly on GitHub Actions from this repository with verifiable `SHA256SUMS.txt` digests.

#### 2. Why does the installer ask for Administrator privileges?
Administrator privileges are only needed so `saeot` can:
- Install into `C:\Program Files\saeot` and grant `ALL APPLICATION PACKAGES` read/execute ACLs so WinUI 3 / UWP / AppContainer apps can load `saeot_hook*.dll`.
- Render fonts consistently in elevated apps (Task Scheduler, Regedit, elevated terminals, installers) and register an elevated startup task.
- **Zero Windows system files (`C:\Windows\Fonts`, `gdi32.dll`, `dwrite.dll`, etc.) are ever modified or replaced.**

#### 3. Is `saeot` safe to use with Anti-Cheat games (Vanguard, EasyAntiCheat, BattlEye, FACEIT)?
`saeot` maintains a built-in mandatory exclusion list covering **30+ protected OS, PPL, security, and anti-cheat processes**, and proactively inspects `ObRegisterCallbacks` handle-stripping and kernel sandbox policies before touching any process.
However, kernel-mode anti-cheat drivers are notoriously strict about global user-mode injectors. **When playing competitive online games with kernel anti-cheat, we conservatively recommend pausing or closing `saeot` first** (`Ctrl+Alt+Shift+F12` or Tray → *Quit saeot completely*).

#### 4. Does `saeot` collect telemetry or connect to the internet?
- **Zero telemetry**: Diagnostic logs (`%ProgramData%\saeot\logs\saeot_errors.jsonl`; optional trace log `saeot_diag.jsonl` is OFF by default) are stored **100% locally** and never uploaded automatically.
- **Only network access**: `saeot_tray.exe` and `saeot_cli.exe` only make read-only HTTPS requests to `api.github.com/repos/sky923/saeot/releases` when checking for or downloading updates (verified via BCrypt SHA-256 against `SHA256SUMS.txt`). `saeot_hook*.dll` has **zero network imports** (`winhttp`/`wininet`/`ws2_32` are never linked).

---

### Rendering, Browsers & Compatibility

#### 5. How is `saeot` different from MacType?
| Aspect | MacType | saeot (새옷) |
|---|---|---|
| **Windows 11 24H2–26H2 & DirectWrite** | Primarily GDI-focused; limited modern DirectWrite/WinUI 3/CIG support | Built from scratch for Windows 11 across **GDI, Uniscribe, DirectWrite, Direct2D, GDI+, WinUI 3** |
| **Chrome / Edge CIG Sandbox** | Typically bypassed or requires disabling `--no-sandbox` / renderer flags | **Respects CIG (`MicrosoftSignedOnly`)** — uses Light/Dark balanced `Avalon.Graphics` macOS gamma/contrast sync + on-demand unhinted `gasp` (`unhint_cache`) & `ebdt_cache` mirrors |
| **Color Emojis & Legacy Titlebars** | No legacy Win32 color emoji or titlebar overlay | Full **`COLRv1`/`COLRv0`/`sbix`/`CBDT` color emoji** in legacy Win32 apps, `conhost.exe`, and 0px-aligned Win32 titlebars |
| **6K/8K HiDPI & `Raster Fonts`** | Legacy limits | Tested up to **6K/8K (`16384px`) & `100%–600%` DPI**, hybrid `Raster Fonts` (`Terminal`) non-English rendering |
| **Architecture & Dependencies** | x86/x64 | Native `x64` / `x86` / `ARM64` static `/MT` builds with **0 external DLLs** |

#### 6. Why do Chrome / Edge web pages behave differently from Firefox?
Modern Chromium/Edge renderer processes run under Windows' **Code Integrity Guard (CIG / `MicrosoftSignedOnly`)**, which blocks unsigned third-party DLLs at the OS kernel level.
Rather than weakening browser security by disabling CIG, `saeot`:
1. Applies full FreeType rendering to the Chrome/Edge **browser UI** (tabs, omnibox, menus) and **Electron / CEF** apps without CIG.
2. Automatically calibrates Chromium's official DirectWrite `Avalon.Graphics` registry contrast/gamma parameters to Light/Dark balanced macOS curves (preventing Dark Mode over-dimming while softening Light Mode edges).
3. Lazily mirrors EBDT-bearing and hinted TrueType fonts into `%ProgramData%\saeot\ebdt_cache\` and `%ProgramData%\saeot\unhint_cache\` with `gasp` grid-fitting cleared (`0x000A`, leaving `C:\Windows\Fonts` and color emoji fonts untouched) so Chromium's CIG DirectWrite renderer draws smooth macOS-like unhinted curves instead of harsh grid-fitted strokes or jagged embedded bitmaps.

For **100% direct FreeType rendering on web page content**, **Mozilla Firefox** is recommended (its parent & WebRender GPU processes receive direct FreeType rendering while respecting `Win32kLockdown` content sandboxes).

#### 7. Does `saeot` work with modern Windows 11 apps (WinUI 2 / WinUI 3 — Explorer, Notepad, Terminal, Settings, Store)?
Yes — with clear, security-first boundaries:

| Modern Windows 11 App Type | Examples | How `saeot` Handles It |
|---|---|---|
| **Standard WinUI 3 apps** | Third-party Windows App SDK apps (packaged or unpackaged) | **Direct FreeType rendering** across bundled `DWriteCore.dll`, OS `dwrite.dll`, and Direct2D (`ID2D1DeviceContext`) |
| **Built-in WinUI 2 / XAML apps** | File Explorer, Notepad, Windows Terminal, Windows Settings | **Direct FreeType rendering** — installer automatically grants AppContainer read/execute ACLs and detects hosted `CoreWindow` windows |
| **Signature-locked Store / system apps** | Microsoft Store (`WinStore.App.exe`) and other CIG/PPL-hardened apps | **OS calibration only (not hooked)** — `saeot` never weakens Microsoft/Store signature locks; OS `Avalon.Graphics` contrast/gamma tuning applies instead |
| **Embedded WebView2 inside WinUI apps** | Web pages shown inside a WinUI app | **OS calibration + unhinted/EBDT font mirrors** (same safe path as Chrome/Edge) |
| **Critical OS system hosts** | Lock Screen (`LockApp.exe`), Task Manager (`Taskmgr.exe`), `dwm.exe` | **Excluded by design** for system stability |

**Two quick tips for everyday use:**
- **Restart already-open apps once**: WinUI apps cache their text textures when they first launch. Apps opened *after* `saeot` starts look crisp right away; if Explorer, Notepad, or a WinUI app was already open beforehand, simply close and reopen it once.
- **Special text fallback**: Vertical text (`isSideways`), arbitrarily rotated text, and outline-free bitmap color emojis automatically fall back to native Windows DirectWrite so nothing ever breaks or clips.

#### 8. What resolutions, DPI scales, and monitors are supported?
- **Resolutions**: Tested from `720p`/`1080p` up to **6K (`6144×3456`) and 8K (`7680×4320`) / Super-Ultrawide** (up to `16384×2048` GDI rows and `16384×384` titlebars).
- **DPI Scales**: Verified across **`100%`–`400%` DPI** (`96`–`384 DPI`, with headroom up to `600%` DPI + Windows Accessibility Text Size scaling). Titlebars align to **0px X/Y** with Windows 11 DWM across 11 Win32 window border styles.
- **Small / High-Scale Screens**: Settings Panel and Setup Wizard automatically scale to fit compact monitor work areas (e.g., `1080p@150%`, `768p@100%`, `1440p@200%`, `4K@300%`) without clipping buttons.

#### 9. Does `saeot` support legacy `conhost.exe` (`cmd`/`pwsh`) and `Raster Fonts` (`Terminal`)?
Yes! `saeot` selectively attaches only to visible `ConsoleWindowClass` windows (skipping headless ConPTY), supports variable font `wght` axes (e.g., Cascadia Mono Light/Bold) and cell-fitted full-color emojis, and includes a **hybrid `Raster Fonts` (`Terminal`) mode**: 7-bit ASCII stays authentic native raster bitmaps while non-English scripts (Korean, Japanese, Chinese, Cyrillic, Greek, accented Latin, box-drawing) and emojis render cleanly via FreeType instead of broken OEM `` ` `` symbols.

#### 10. Does `saeot` work on Windows 11 ARM64 (Snapdragon X, etc.)?
`saeot` includes custom native ARM64 inline trampoline hooks and is built and packaged for `ARM64` in GitHub Actions CI. However, **ARM64 builds have not yet been verified on physical ARM64 hardware** — please treat ARM64 as early-experimental and report results via GitHub Issues!

---

### Performance, Troubleshooting & Recovery

#### 11. How much CPU and RAM does `saeot` use?
- **Idle CPU**: `< 0.1%` (event-driven via `SetWinEventHook` + lightweight 500ms delta sweep).
- **RAM**: A few MB for `saeot_svc.exe` + `saeot_tray.exe`, plus a bounded per-process LRU glyph cache (`4,096` glyphs) and zero-copy font file mapping for large emoji/fallback fonts.

#### 12. What if a specific app looks wrong or crashes?
1. Check Settings → **Diagnostic Logs** (`%ProgramData%\saeot\logs\saeot_errors.jsonl`) — `saeot` translates Win32 / HRESULT / SEH error codes into plain-language explanations.
2. Add the app's executable name under **`[ExcludeProcesses]`** in `%LOCALAPPDATA%\saeot\saeot.ini` (or `%ProgramData%\saeot\saeot.ini`), e.g. `myapp.exe=1`.
3. If an unexpected exception ever occurs inside a hook, the **per-process SEH circuit breaker** catches it, prevents the app from crashing, and falls back that process to native Windows rendering automatically.
4. Please open a **Compatibility Report** on GitHub Issues with the relevant lines from `saeot_errors.jsonl`.

#### 13. How do I pause or completely uninstall `saeot`?
- **0.001s instant rollback**: Press **`Ctrl + Alt + Shift + F12`** at any time (or Tray → *Quit saeot completely*).
- **Complete zero-leftover uninstall (with settings delete/keep option)**:
  - Run **Windows Settings → Apps → Installed apps → saeot → Uninstall** (or `saeot_setup.exe /UNINSTALL`) or elevated `saeot_cli uninstall`.
  - Interactive uninstall asks whether to **also delete user settings & logs (`saeot.ini`, `font_sub.ini`, `mac_input.ini`, `logs`)** (checked by default for zero leftovers; uncheck to keep only your `.ini` settings).
  - Pass **`/DELETE-SETTINGS`** (aliases: `/PURGE`, `--delete-settings`) or **`/KEEP-SETTINGS`** (aliases: `/KEEP-DATA`, `--keep-settings`) to decide immediately and **skip the confirmation prompt** (works both with and without `/S`; `/UNINSTALL /S` defaults to full zero-leftover deletion unless `/KEEP-SETTINGS` is passed).
  - Restores backed-up native ClearType/`Avalon.Graphics` registry values, removes startup tasks, caches (`ebdt_cache`, `unhint_cache`, `sym_fonts`, `%TEMP%\saeot-upgrade`), `AppUserModelId\saeot.Desktop`, registry metadata, and the install folder (`saeot_setup.exe` self-cleans cleanly after exit; any hook DLL held open by running apps auto-removes on next reboot).
- **Windows 10 compatibility**: Supported on **Windows 10 1809+ / 22H2** and **Windows 11** (`x64` / `x86` / `ARM64`). On Windows 10, WinUI 3 Settings & Setup windows automatically keep the native Windows 10 titlebar (with dark-mode support and full-width header controls), and legacy titlebar overlays skip Windows 11-only Top Snap Bar / rounded-corner calls.

#### 14. How do I manually uninstall `saeot` (installed OR built from source & registered) without using the uninstaller or `saeot_cli`?
`saeot` **never modifies Windows system files** (`C:\Windows\Fonts`, `gdi32.dll`, `dwrite.dll`) and installs **no kernel drivers or Windows SCM services**. Whether you used the installer (`saeot-*-setup.exe`) or built from source (`build.ps1`) and registered via `dist\saeot_cli.exe install`, you can restore every OS setting and delete all files with built-in Windows tools in 7 steps:
1. **Stop processes** (Task Manager → Details): press `Ctrl+Alt+Shift+F12` if running, then terminate `saeot_svc.exe`, `saeot_tray.exe`, `saeot_helper32.exe`, and `saeot_setup.exe`.
2. **Remove Task Scheduler & startup entries**: in Task Scheduler (`taskschd.msc`), delete `\saeot\SaeotService` & `\saeot\SaeotTray` *(which point to `C:\Program Files\saeot\` or `<repo>\dist\`)* and the empty `\saeot` folder (plus legacy `\WinFont`), and delete `SaeotService` / `SaeotTray` under `HKCU\Software\Microsoft\Windows\CurrentVersion\Run` if present.
3. **Clean per-user symbol font shadows**: in `HKCU\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Fonts`, delete `"Saeot Symbols (TrueType)"` and any value referencing `(saeot)`, `[saeot]`, `\saeot\sym_fonts\`, `\saeot\fonts\`, or `saeot_symbols.ttf` (also check legacy `HKLM\...\Fonts` & `FontLink\SystemLink` if upgrading from v1.6.2–v1.6.5), then restart the **Windows Font Cache Service** (`FontCache`).
4. **Restore native ClearType & `Avalon.Graphics`**: run Windows' built-in ClearType Text Tuner (`Win + R` → `cttune`), or restore your exact pre-install values from `%LOCALAPPDATA%\saeot\native_registry_backup.ini` (`[Desktop]` & `[Avalon_DISPLAY*]`, keeping `FontSmoothingGamma` in `1000–2200`) into `HKCU\Control Panel\Desktop` and `HKCU\Software\Microsoft\Avalon.Graphics\DISPLAY*` (deleting the 6 saeot values where `Existed=0`).
5. **Clean Firefox / Gecko profiles *(if used)***: remove only the `SAEOT-SYMBOLS-BEGIN` … `SAEOT-SYMBOLS-END` comment blocks from `chrome\userContent.css` and `user.js` inside `%APPDATA%\Mozilla\Firefox\Profiles\<profile>` (and Waterfox/LibreWolf/Floorp/Zen/Thunderbird if applicable).
6. **Remove install/runtime registry keys, `PATH` & Start Menu shortcut**: delete `HKCU\Software\saeot` (incl. `ChromiumRvaCache`), `HKCU\Software\Classes\AppUserModelId\saeot.Desktop`, and *(if installed via setup)* `HKLM\SOFTWARE\saeot`, `HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\saeot`, and `HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\App Paths\saeot_cli.exe`; remove `C:\Program Files\saeot` (and `<repo>\dist` if manually added) from System/User `Path`; delete `C:\ProgramData\Microsoft\Windows\Start Menu\Programs\새옷 (saeot).lnk`.
7. **Delete install folder, data/caches, build outputs & source repo, then reboot**: delete `%ProgramData%\saeot`, `%LOCALAPPDATA%\saeot`, `%TEMP%\saeot-*`, `C:\Program Files\saeot` *(if installed)*, and for source builds delete `<repo>\build`, `<repo>\dist` *(incl. hot-swap `*.old.*`)*, `<repo>\src\ui\packages|obj|bin` — or delete the entire `<repo>` folder (and optionally unused WinUI 3 packages under `%USERPROFILE%\.nuget\packages\`). If an open app locks `saeot_hook*.dll`, reboot first after Steps 1–6 and then delete the remaining folder.

See the full installed vs. source-build comparison, GUI steps, and copyable PowerShell script in [docs/04-safety-and-recovery.md](docs/04-safety-and-recovery.md#manual-uninstall) or on the [Website Manual Uninstall Guide ↗](https://sky923.github.io/saeot/download.html#manual-uninstall).

#### 15. How does the experimental "macOS Keyboard Input" feature work, and is it safe with games / anti-cheat?
- **Two independent features (both default OFF)**:
  1. **macOS Special Character Shortcuts (94 shortcuts)**: Uses physical scan codes (works identically in Korean or English IME) with 5 dead keys (`` ` ``, `e`, `u`, `i`, `n`) outputting immediately in 1 tap. Any disabled shortcut passes through as the original `Trigger + Key`.
  2. **macOS-Style Subword (`CamelCase` + Symbol) Cursor Navigation & Deletion**: Moves or selects across CamelCase boundaries, acronyms (`XMLHttp`), digits, whitespace, and punctuation via `Trigger + ←/→` (`+ Shift`), and deletes one subword backward or forward via `Trigger + Backspace / Delete`, with selectable behavior when UI Automation cannot inspect a control (`Ctrl+←/→/BS/Del` fallback vs original passthrough).
- **Smart Trigger Key**: Defaults to `Auto`, which automatically chooses **Left Alt** on Korean 103/106-key keyboards (preserving the right Han/Eng key) and **Both Alt** on standard keyboards.
- **Zero-Footprint Anti-Cheat Protection**: Whenever both features are OFF — or whenever any anti-cheat or protected game process runs — `saeot_svc.exe` completely removes `WH_KEYBOARD_LL` via `UnhookWindowsHookEx`. You can also add per-feature excluded apps (e.g., `code.exe`, `windowsterminal.exe`) in Settings or via `saeot_cli macinput`.

---

<a id="한국어-faq"></a>
## 한국어 FAQ

**빠른 목차**
- **보안 · 신뢰**: [1. SmartScreen / 백신](#1-windows-smartscreen이나-백신에서-경고가-뜨는-이유는-무엇인가요) · [1-1. 스마트 앱 컨트롤](#1-1-windows-11-스마트-앱-컨트롤smart-app-control이-설치나-실행을-막는-경우-어떻게-해야-하나요) · [2. 관리자 권한](#2-설치-시-관리자-권한uac이-필요한-이유는-무엇인가요) · [3. 안티치트](#3-안티치트vanguard-easyanticheat-battleye-faceit-등가-있는-게임과-함께-써도-안전한가요) · [4. 개인정보 · 텔레메트리](#4-외부로-데이터를-전송하거나-텔레메트리를-수집하나요)
- **렌더링 · 호환성**: [5. MacType 비교](#5-기존-mactype과-어떤-점이-다른가요) · [6. Chrome/Edge vs Firefox](#6-chrome--edge-본문과-firefox의-적용-방식이-다른-이유는-무엇인가요) · [7. WinUI 최신 앱](#7-탐색기메모장설정스토어-같은-windows-11-최신-앱winui-2--winui-3도-지원하나요) · [8. 6K/8K · DPI](#8-어떤-해상도와-dpi-배율까지-지원하나요) · [9. conhost · 래스터 폰트](#9-conhostexe의-raster-fontsterminal에서도-한글과-이모지가-나오나요) · [10. ARM64](#10-arm64snapdragon-x-등에서도-동작하나요)
- **성능 · 복구**: [11. CPU · 메모리](#11-cpu와-메모리-사용량은-어느-정도인가요) · [12. 앱 제외 · 오류](#12-특정-프로그램에서-글자가-깨지거나-오류가-나면-어떻게-하나요) · [13. 중지 · 완전 제거](#13-즉시-끄거나-흔적-없이-완전히-제거하려면-어떻게-하나요) · [14. 수동 완전 제거](#14-새옷-설치-또는-직접-빌드-후-등록한-상태에서-언인스톨러saeot_cli-없이-수동으로-완전-제거하려면-어떻게-하나요) · [15. macOS 키 입력](#15-실험적-기능인-macos-키-입력-지원은-어떻게-동작하며-게임안티치트에서-안전한가요)

### 보안 · 신뢰 · 백신

#### 1. Windows SmartScreen이나 백신에서 경고가 뜨는 이유는 무엇인가요?
두 가지 이유 때문입니다.
1. **미서명 오픈소스 바이너리**: 유료 EV 코드 서명 인증서가 아직 없어 Windows SmartScreen이 "알 수 없는 게시자" 경고를 표시합니다.
2. **프로세스 후킹 동작**: `saeot`은 MacType·Windhawk·Special K 등과 마찬가지로 실행 중인 GUI 앱의 GDI/DirectWrite 폰트 API를 후킹(`CreateRemoteThread`/`QueueUserAPC`)하므로 일부 백신의 휴리스틱 엔진이 오탐(False Positive)을 낼 수 있습니다.

**실행 전 검증 방법:**
- 모든 릴리즈는 [GitHub Actions](.github/workflows/build-release.yml)에서 100% 공개 소스로부터 빌드되며 `SHA256SUMS.txt` 해시를 함께 제공합니다.
- C++20 전체 소스를 직접 검토하고 `.\scripts\build.ps1`로 약 2분 만에 로컬 빌드할 수 있습니다. 자세한 내용은 [SECURITY.md](SECURITY.md)를 확인하세요.

#### 1-1. Windows 11 스마트 앱 컨트롤(Smart App Control)이 설치나 실행을 막는 경우 어떻게 해야 하나요?
Windows 11의 **스마트 앱 컨트롤(SAC)**은 일반 SmartScreen과 달리 **“추가 정보 → 실행” 버튼이나 특정 앱·폴더 예외 등록 기능이 없는 강제 차단 정책**입니다(파일 속성 차단 해제나 Defender 예외 추가도 효과가 없습니다). `saeot`은 현재 **미서명 오픈소스 배포**이므로 스마트 앱 컨트롤이 **켜기** 상태인 PC에서는 설치기와 훅 DLL 실행이 차단됩니다.
- 사용하려면 **Windows 보안 → 앱 및 브라우저 컨트롤 → 스마트 앱 컨트롤 설정**에서 **끄기**로 변경해야 합니다(꺼도 기본 Microsoft Defender 실시간 보호와 SmartScreen은 유지됩니다).
- **주의**: 기존 Windows 11 빌드에서는 스마트 앱 컨트롤을 한 번 끄면 Windows 초기화 없이 다시 켤 수 없으므로(일부 최신 업데이트에서는 재활성화 가능) 설정 화면의 안내 문구를 확인한 뒤 결정해 주세요.
- 모든 공식 릴리즈는 공개 소스로부터 GitHub Actions에서 자동 빌드되며 `SHA256SUMS.txt`로 무결성을 검증할 수 있습니다.

#### 2. 설치 시 관리자 권한(UAC)이 필요한 이유는 무엇인가요?
- `C:\Program Files\saeot` 설치 및 WinUI 3 / UWP / AppContainer 앱이 `saeot_hook*.dll`을 읽을 수 있도록 `ALL APPLICATION PACKAGES` 권한(ACL)을 부여하기 위함입니다.
- 관리자 권한으로 실행된 앱(작업 스케줄러, 레지스트리 편집기, 관리자 터미널 등)에도 폰트를 일관되게 적용하고 자동 시작 작업을 등록합니다.
- **`C:\Windows\Fonts`, `gdi32.dll`, `dwrite.dll` 등 Windows 시스템 파일은 단 하나도 수정하지 않습니다.**

#### 3. 안티치트(Vanguard, EasyAntiCheat, BattlEye, FACEIT 등)가 있는 게임과 함께 써도 안전한가요?
`saeot`은 **30종 이상의 필수 OS·PPL·보안·안티치트 프로세스를 원천 제외**하고 `ObRegisterCallbacks` 핸들 스트리핑을 감지해 보호 프로세스를 건드리지 않습니다.
다만 커널 안티치트는 전역 인젝터에 매우 민감하므로, **경쟁형 온라인 게임 실행 시에는 보수적으로 `Ctrl+Alt+Shift+F12` 또는 트레이 → `새옷 완전히 끄기`로 중지한 뒤 플레이하는 것을 권장**합니다.

#### 4. 외부로 데이터를 전송하거나 텔레메트리를 수집하나요?
- **텔레메트리 0%**: 오류 로그(`%ProgramData%\saeot\logs\saeot_errors.jsonl`, 선택적 전체 시도 로그 `saeot_diag.jsonl`은 기본 꺼짐)는 **100% 로컬에만 저장**되며 외부로 자동 전송되지 않습니다.
- **유일한 네트워크 통신**: 업데이트 확인/업그레이드 시 `saeot_tray.exe`·`saeot_cli.exe`가 `api.github.com/repos/sky923/saeot/releases`를 조회하고 `SHA256SUMS.txt`를 검증할 때만 사용합니다. 훅 DLL(`saeot_hook*.dll`)에는 네트워크 API 임포트가 전혀 없습니다.

---

### 렌더링 · 브라우저 · 호환성

#### 5. 기존 MacType과 어떤 점이 다른가요?
| 항목 | MacType | 새옷 (saeot) |
|---|---|---|
| **Windows 10/11 현대 API** | 주로 GDI 중심 · DirectWrite/WinUI 3/CIG 지원 제한 | **GDI · Uniscribe · DirectWrite · Direct2D · GDI+ · WinUI 3** 전면 통합 지원 |
| **Chrome / Edge CIG 샌드박스** | 우회하거나 `--no-sandbox` 등 보안 옵션 완화 필요 | **CIG(`MicrosoftSignedOnly`) 존중** — `Avalon.Graphics` 균형 동기화 + `unhint_cache`/`ebdt_cache` 미러 적용 |
| **컬러 이모지 · 레거시 타이틀바** | 레거시 Win32 컬러 이모지 · 타이틀바 오버레이 미지원 | 레거시 Win32·`conhost.exe`·0px 정렬 타이틀바에 **`COLRv1`/`sbix`/`CBDT` 풀컬러 이모지** 지원 |
| **6K/8K HiDPI · 래스터 폰트** | 구형 해상도 기준 | **6K/8K(`16384px`) · `100%~600%` DPI** 및 `Raster Fonts`(`Terminal`) 하이브리드 렌더링 |
| **아키텍처 · 의존성** | x86/x64 중심 | 네이티브 `x64` / `x86` / `ARM64` 정적 `/MT` 빌드 (**외부 DLL 0개**) |

#### 6. Chrome / Edge 본문과 Firefox의 적용 방식이 다른 이유는 무엇인가요?
Chrome과 Edge의 웹 페이지 렌더러 프로세스는 Windows 커널의 **CIG(`MicrosoftSignedOnly`)** 보호를 받아 서명되지 않은 DLL 로드가 차단됩니다. `saeot`은 브라우저 보안을 약화시키지 않기 위해 UI(탭·주소창·메뉴)는 FreeType으로 직접 렌더링하고, 본문은 라이트/다크 균형 `Avalon.Graphics` 파라미터 동기화 + 온디맨드 `gasp` 무힌팅(`0x000A`) · EBDT 제거 미러(`unhint_cache` + `ebdt_cache`)로 macOS에 가까운 부드러운 곡선으로 보정합니다. 웹 본문까지 **100% 직접 FreeType 렌더링**을 원하시면 **Mozilla Firefox** 사용을 권장합니다.

#### 7. 탐색기·메모장·설정·스토어 같은 Windows 11 최신 앱(WinUI 2 / WinUI 3)도 지원하나요?
네! Windows 11 최신 앱은 보안 잠금 여부에 따라 아래처럼 깔끔하게 동작합니다.

| Windows 11 최신 앱 유형 | 대표 예시 | 새옷 적용 방식 |
|---|---|---|
| **일반 최신 WinUI 3 앱** | Windows App SDK로 만든 일반 Windows 11 앱 | **macOS 글꼴 직접 적용** (`DWriteCore.dll` · `dwrite.dll` · Direct2D 통합 지원) |
| **Windows 11 기본 최신 앱 (WinUI 2 / XAML)** | 파일 탐색기, 메모장, Windows Terminal, Windows 설정 | **macOS 글꼴 직접 적용** (설치 시 샌드박스 읽기 권한 자동 설정 + 실제 창 자동 탐지) |
| **보안 잠금이 걸린 일부 스토어·시스템 앱** | Microsoft Store 등 Microsoft 서명 파일만 허용하는 앱 | **OS 기본 보정만 안전 적용** (보안을 깨지 않기 위해 직접 개입하지 않고 감마·대비만 보정) |
| **WinUI 앱 안의 웹 화면 (WebView2)** | 최신 앱 안에 띄워진 웹 페이지 영역 | **OS 보정 + 폰트 미러** (Chrome / Edge 웹 본문과 동일한 안전한 보정 방식) |
| **시스템 핵심 화면** | 잠금 화면(`LockApp.exe`), 작업 관리자(`Taskmgr.exe`), `dwm.exe` | **안정성을 위해 의도적 제외** |

**사용할 때 알아두면 좋은 팁:**
- **이미 열어 둔 앱은 한 번 껐다 켜 주세요**: 새옷을 켜기 전에 이미 열려 있던 탐색기·메모장·WinUI 앱은 예전 글자 그림을 기억(캐시)하고 있을 수 있어, 한 번 닫았다가 다시 열면 모든 글자에 부드럽게 적용됩니다.
- **세로쓰기·회전된 특수 글자**: 글자가 깨지지 않도록 Windows 기본 방식으로 안전하게 자동 전환됩니다.

#### 8. 어떤 해상도와 DPI 배율까지 지원하나요?
- **해상도**: `720p`/`1080p`부터 **6K(`6144×3456`)·8K(`7680×4320`)·슈퍼울트라와이드**(`16384×2048` GDI 행, `16384×384` 타이틀바)까지 지원합니다.
- **DPI 배율**: `100% ~ 400%`(`96 ~ 384 DPI`) 전 구간에서 DWM 타이틀바 수직·수평 **0px 정렬**을 검증했으며, 접근성 텍스트 확대를 포함해 최대 `600%`까지 여유 상한을 둡니다.
- **소형/고배율 화면**: `1080p@150%`, `768p@100%`, `1440p@200%`, `4K@300%`에서도 환경설정창과 설치창이 작업영역에 맞게 자동 축소·중앙 배치되어 버튼이 잘리지 않습니다.

#### 9. `conhost.exe`의 `Raster Fonts`(`Terminal`)에서도 한글과 이모지가 나오나요?
네! `v1.4.26`부터 **하이브리드 래스터 폰트 렌더링**을 지원합니다. 7-bit ASCII는 원본 `Terminal` 비트맵 폰트를 그대로 유지하면서, 한글·일본어·중국어·키릴·그리스어·확장 라틴(`é`)·박스 드로잉(`┌─█`)·컬러 이모지(`😍`)는 FreeType 다국어·COLRv1 폴백으로 콘솔 셀 크기에 맞춰 선명하게 합성합니다.

#### 10. ARM64(Snapdragon X 등)에서도 동작하나요?
자체 구현한 ARM64 인라인 트램펄린 훅이 포함되어 GitHub Actions에서 네이티브 빌드·패키징되지만, **실제 ARM64 기기 실측 검증은 아직 완료되지 않은 초기 실험적 빌드**입니다. ARM64 기기에서 테스트해 보신 분들은 GitHub Issues로 결과를 공유해 주시면 큰 도움이 됩니다.

---

### 성능 · 문제 해결 · 완전 복구

#### 11. CPU와 메모리 사용량은 어느 정도인가요?
- **평상시 유휴 CPU**: `0.1%` 미만 (`SetWinEventHook` 이벤트 기반 + 경량 500ms 델타 스윕).
- **메모리**: 서비스/트레이 수 MB + 프로세스당 유한 LRU 글리프 캐시(`4,096`개) 및 대용량 폰트 제로카피 매핑.

#### 12. 특정 프로그램에서 글자가 깨지거나 오류가 나면 어떻게 하나요?
1. 설정 창 **[진단 로그...]**에서 쉬운 오류 코드 해설(`%ProgramData%\saeot\logs\saeot_errors.jsonl`)을 확인하세요.
2. `%LOCALAPPDATA%\saeot\saeot.ini`(또는 `%ProgramData%\saeot\saeot.ini`)의 **`[ExcludeProcesses]`** 섹션에 `myapp.exe=1` 형식으로 추가해 개별 제외할 수 있습니다.
3. 훅 내부에서 예외가 발생하더라도 **프로세스별 SEH 서킷 브레이커**가 앱 종료를 막고 해당 프로세스만 자동으로 순정 폰트로 복귀합니다.
4. `saeot_errors.jsonl`의 관련 항목을 GitHub Issues에 제보해 주시면 빠르게 호환성을 개선합니다.

#### 13. 즉시 끄거나 흔적 없이 완전히 제거하려면 어떻게 하나요?
- **0.001초 즉시 복구**: 언제든 **`Ctrl + Alt + Shift + F12`**를 누르거나 트레이 → **새옷 완전히 끄기**를 클릭하세요.
- **잔여물 없는 완전 제거 (사용자 설정 삭제 여부 선택 / 파라미터 생략)**:
  - **Windows 설정 → 앱 → 설치된 앱 → 새옷(saeot) 제거**(`saeot_setup.exe /UNINSTALL`) 또는 관리자 PowerShell `saeot_cli uninstall`을 실행하세요.
  - 대화형 제거 화면에서 **사용자 설정 및 로그(`saeot.ini`, `font_sub.ini`, `mac_input.ini`, `logs`) 동시 삭제 여부**를 선택할 수 있습니다(기본 체크됨 — 체크 해제 시 `.ini` 설정만 보존하고 나머지 캐시·로그·프로그램·레지스트리는 모두 삭제).
  - **`/DELETE-SETTINGS`**(별칭: `/PURGE`, `--delete-settings`) 또는 **`/KEEP-SETTINGS`**(별칭: `/KEEP-DATA`, `--keep-settings`) 파라미터를 전달하면 **묻는 과정을 생략하고 즉시 선택한 정책대로 제거를 진행**합니다(`/S` 조용한 제거는 기본 전체 삭제, `/S /KEEP-SETTINGS`는 설정 보존).
  - 자동 시작 작업, ClearType/`Avalon.Graphics` 백업 원복, `ebdt_cache`·`unhint_cache`·`sym_fonts`·`%TEMP%\saeot-upgrade`, `AppUserModelId\saeot.Desktop` 및 `saeot_setup.exe`·설치 폴더까지 잔여물 없이 정리합니다(열린 앱이 훅 DLL을 사용 중이면 다음 재부팅 시 자동 삭제 예약).
- **Windows 10 지원**: **Windows 10 1809+ / 22H2** 및 **Windows 11**(`x64` / `x86` / `ARM64`)을 모두 지원합니다. Windows 10에서는 WinUI 3 설정/설치 창이 네이티브 Windows 10 타이틀바로 자동 전환되어 드래그·닫기 버튼이 정상 동작하며, 레거시 타이틀바 훅도 Windows 11 전용 DWM 호출을 자동 우회합니다.

#### 14. 새옷 설치 또는 직접 빌드 후 등록한 상태에서 언인스톨러·`saeot_cli` 없이 수동으로 완전 제거하려면 어떻게 하나요?
새옷은 설치 패키지로 설치했든 직접 소스 빌드(`build.ps1`) 후 `dist\saeot_cli.exe install`로 등록했든 **`C:\Windows\Fonts`, `gdi32.dll`, `dwrite.dll` 등 Windows 시스템 파일을 수정하지 않으며** 커널 드라이버나 Windows SCM 서비스도 설치하지 않습니다. 언인스톨러 없이 Windows 기본 도구만으로 아래 7단계를 진행하면 레지스트리·태스크 스케줄러 복원과 설치/빌드/소스 폴더 삭제까지 100% 수동 제거할 수 있습니다.
1. **프로세스 종료**: `Ctrl+Alt+Shift+F12` 입력 후 작업 관리자(세부 정보)에서 `saeot_svc.exe`, `saeot_tray.exe`, `saeot_helper32.exe`, `saeot_setup.exe` 종료.
2. **태스크 스케줄러 · 시작 프로그램 제거**: 작업 스케줄러(`taskschd.msc`)에서 `\saeot\SaeotService`·`\saeot\SaeotTray`*(설치 폴더 또는 `<소스 폴더>\dist` 실행 등록)* 및 `\saeot` 폴더 삭제 + `HKCU\Software\Microsoft\Windows\CurrentVersion\Run`의 `SaeotService`/`SaeotTray` 값 삭제.
3. **사용자 폰트 섀도우 정리**: `HKCU\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Fonts`에서 `Saeot Symbols (TrueType)` 및 `(saeot)`/`[saeot]`/`\saeot\sym_fonts\`/`\saeot\fonts\`/`saeot_symbols.ttf` 항목 삭제(구버전 사용 시 `HKLM\...\Fonts`·`FontLink\SystemLink`도 확인) 후 **Windows Font Cache Service(`FontCache`)** 재시작.
4. **ClearType · `Avalon.Graphics` 원본 레지스트리 복원**: `Win + R` → **`cttune`**(ClearType 텍스트 튜너) 실행 또는 `%LOCALAPPDATA%\saeot\native_registry_backup.ini`의 `[Desktop]`·`[Avalon_DISPLAY*]` 백업 값을 참고해 `HKCU\Control Panel\Desktop`(감마 `1000~2200` 유지)과 `HKCU\Software\Microsoft\Avalon.Graphics\DISPLAY*` 복원/정리.
5. **Firefox / Gecko 프로필 정리 *(사용 시)***: `%APPDATA%\Mozilla\Firefox\Profiles\<프로필>` 등의 `chrome\userContent.css`와 `user.js`에서 `SAEOT-SYMBOLS-BEGIN` ~ `SAEOT-SYMBOLS-END` 마커 구간만 삭제.
6. **설치·런타임 레지스트리 · `PATH` · 바로가기 삭제**: `HKCU\Software\saeot`(`ChromiumRvaCache` 포함), `HKCU\Software\Classes\AppUserModelId\saeot.Desktop` 및 *(설치 패키지 사용 시)* `HKLM\SOFTWARE\saeot`, `HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\saeot`, `HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\App Paths\saeot_cli.exe` 삭제, 시스템/사용자 `Path`에서 `C:\Program Files\saeot`(및 수동 추가한 `<소스 폴더>\dist`) 제거, `C:\ProgramData\Microsoft\Windows\Start Menu\Programs\새옷 (saeot).lnk` 삭제.
7. **설치 폴더 · 데이터/캐시 · 빌드 산출물 · 소스코드 삭제 및 재부팅**: `%ProgramData%\saeot`, `%LOCALAPPDATA%\saeot`, `%TEMP%\saeot-*`, `C:\Program Files\saeot`*(설치 시)* 삭제. 직접 빌드했다면 `<소스 폴더>\build`, `<소스 폴더>\dist`*(핫스왑 `*.old.*` 포함)*, `<소스 폴더>\src\ui\packages|obj|bin` 또는 `<소스 폴더>` 전체(선택: `%USERPROFILE%\.nuget\packages\` 내 WinUI 3 캐시) 삭제. 훅 DLL이 잠겨 있으면 1~6단계 완료 후 **먼저 재부팅**한 뒤 삭제하세요.

설치 vs 직접 빌드 비교표, 상세 GUI 절차, 원본 백업 복원+검증 PowerShell 명령어는 [docs/04-safety-and-recovery.md](docs/04-safety-and-recovery.md#manual-uninstall) 또는 [공식 사이트 수동 제거 가이드 ↗](https://sky923.github.io/saeot/download.html#manual-uninstall)에서 확인할 수 있습니다.

#### 15. 실험적 기능인 'macOS 키 입력 지원'은 어떻게 동작하며 게임·안티치트에서 안전한가요?
- **독립 제어 가능한 2가지 기능 (모두 기본값 꺼짐)**:
  1. **macOS 특수문자 단축키 (94종)**: 한/영 IME 상태와 무관하게 물리 스캔코드 기준으로 동작하며, 데드키 5종(`` ` ``, `e`, `u`, `i`, `n`)은 2타 대기 없이 1타로 즉시 출력됩니다. 체크를 해제한 항목은 원본 `트리거 키 + 문자`로 그대로 전달됩니다.
  2. **macOS식 서브워드(`CamelCase` + 기호) 커서 이동·삭제**: `트리거 키 + ←/→`(`Shift` 병용 시 범위 선택)로 대소문자 구분(`get|User|ID`), 약어(`XML|Http`), 숫자·공백·특수문자 경계 단위로 이동하며, `트리거 키 + Backspace / Delete`로 이전·다음 서브워드 단위로 삭제합니다. UI Automation 조회가 불가능한 컨트롤에서는 `Ctrl+←/→/BS/Del` 폴백 또는 원본 입력 수용을 선택할 수 있습니다.
- **키보드 자동 감지**: 기본 트리거 키 `자동`은 한국어 103/106키 키보드에서는 오른쪽 한/영 키를 보존하기 위해 **왼쪽 Alt**를, 표준 키보드에서는 **양쪽 Alt**를 자동 선택합니다.
- **안티치트·게임 완전 보호**: 두 기능이 모두 꺼져 있거나 안티치트·보호 게임이 실행되면 `saeot_svc.exe`가 `WH_KEYBOARD_LL` 키보드 훅을 즉시 `UnhookWindowsHookEx`로 시스템에서 완전히 해제합니다. 또한 기능별 예외 프로그램(`code.exe`, `windowsterminal.exe` 등)을 설정 창이나 `saeot_cli macinput`으로 지정할 수 있습니다.
