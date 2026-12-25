<p align="center">
  <img src="docs-site/assets/app-icon-256.png" alt="새옷 (saeot) 앱 아이콘 — 옵시디언 글래스 스플릿" width="88" height="88" />
</p>

# 새옷 (saeot) — Windows 11용 초경량 macOS 폰트 & 컬러 이모지 엔진

<p align="center">
  <a href="README.md">English</a> · <strong>한국어</strong> · <a href="FAQ.md">FAQ</a> · <a href="SECURITY.md">보안 · 신뢰 정책</a> · <a href="https://sky923.github.io/saeot/">공식 사이트</a>
</p>

<p align="center">
  <a href="https://sky923.github.io/saeot/"><img src="https://img.shields.io/badge/Website-sky923.github.io%2Fsaeot-10b981?style=flat-square" alt="Website" /></a>
  <a href="https://github.com/sky923/saeot/releases"><img src="https://img.shields.io/github/v/release/sky923/saeot?style=flat-square&color=10b981&label=Release" alt="최신 안정 버전" /></a>
  <a href="https://github.com/sky923/saeot/stargazers"><img src="https://img.shields.io/github/stars/sky923/saeot?style=flat-square" alt="GitHub Stars" /></a>
  <img src="https://img.shields.io/badge/Windows%2011-x64%20%7C%20x86%20%7C%20ARM64-0078d4?style=flat-square" alt="Windows 11 x64 x86 ARM64" />
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-MIT%20(FTL%20%2B%20BSD--2--Clause)-blue?style=flat-square" alt="License" /></a>
  <img src="https://img.shields.io/badge/i18n-한국어%20%7C%20English%20%7C%20日本語%20%7C%20简体中文%20%7C%20Extensible-6366f1?style=flat-square" alt="Multilanguage" />
</p>

**새옷 (`saeot`)**은 Windows 11의 ClearType 대신 **FreeType 2.13.3** 기반 **macOS CoreGraphics / CoreText 렌더링 파이프라인**을 구현해, 탐색기·브라우저·개발 도구·`conhost.exe`(`cmd`/`pwsh`)·레거시 Win32 타이틀바·심볼/래스터/다국어 폰트까지 시스템 파일 수정 없이 실시간 적용하는 오픈소스 엔진입니다.

- **공식 배포 사이트 (GitHub Pages · 한국어/English/日本語/简体中文)**: https://sky923.github.io/saeot/
- **배포 다운로드 (`master` = Release / `develop` = Beta · x64 / ARM64 / x86)**: https://github.com/sky923/saeot/releases
- **자주 묻는 질문 (SmartScreen · 백신 · 안티치트 · MacType 비교 · Chrome CIG · 복구)**: [FAQ.md](FAQ.md)

<p align="center">
  <img src="docs-site/assets/comparison-macos-vs-native.png" alt="새옷 macOS Sequoia + 컬러 이모지 vs Windows 기본 ClearType 1:1 비교" width="880" />
</p>

> **실험적 버전(Experimental Version) · 보안 및 투명성 안내**
> - **실험적 버전 성격**: 새옷은 건드리면 안 되는 필수 OS·보안 보호 프로세스를 제외한 **모든 Windows 프로그램에서 안정적으로 동작하는 것**을 목표로 호환성을 집중 개선 중인 실험적 버전입니다. 본 버전을 설치·실행·사용하면 설치 마법사 및 설정 창 **[사용자 약관...]**에 명시된 약관에 암묵적으로 동의한 것으로 간주됩니다.
> - **미서명 바이너리 & SmartScreen**: GitHub Actions에서 100% 소스 공개 빌드 및 `SHA256SUMS.txt`를 제공하지만, EV 코드 서명이 없어 Windows SmartScreen이나 일부 백신 휴리스틱 경고가 표시될 수 있습니다. 자세한 내용은 [SECURITY.md](SECURITY.md)와 [FAQ.md](FAQ.md)를 참고하세요.
> - **안티치트(Anti-Cheat) 안내**: PPL/커널 보호 프로세스 및 주요 안티치트는 원천 제외되지만, 경쟁형 온라인 게임(Vanguard, EAC, BattlEye, FACEIT 등) 실행 시에는 안전을 위해 `Ctrl+Alt+Shift+F12` 또는 트레이 일시 정지를 권장합니다.
> - **로컬 전용 로그**: 오류 로그는 `%ProgramData%\saeot\logs\saeot_errors.jsonl`에 로컬 저장되며 외부로 자동 전송되지 않습니다(전체 시도 로그 `saeot_diag.jsonl`은 기본 꺼짐).
> - **ARM64 안내**: ARM64 네이티브 인라인 훅은 CI 크로스컴파일·패키징까지 완료되었으나 실기기 검증은 아직 진행 중인 실험적 빌드입니다.

---

## 실제 동작 프로세스

```mermaid
flowchart LR
    U["사용자 제어\nsaeot_tray (순정 '옷' 트레이 · 다크모드)\nsaeot_cli"] <--> IPC[("SharedControl IPC v2\n잠금 없는 원자적 설정·알림")]
    IPC <--> SVC["saeot_svc.exe\nWinEvent + 500ms 델타 스윕\n커널 샌드박스·비가시 CUI 필터"]
    SVC -->|"안전 GUI 프로세스 선별 주입\n(x86은 saeot_helper32)"| HOOK["saeot_hook*.dll\nGDI · Uniscribe · DirectWrite\nDirect2D · GDI+ · 타이틀바"]
    HOOK --> FT["MacOSFreeTypeEngine\n무힌팅 · 스템 다크닝 · EBDT 무시\n컬러 이모지 · SYMBOL · Raster 하이브리드"]
    HOOK -->|"오류·SEH 발생 시 즉시 순정 우회"| ERR["saeot_errors.jsonl\n+ 트레이/설정 창 실시간 해설 알림"]
```

---

## 주요 특징 요약

| 영역 | 핵심 기능 |
|---|---|
| **전 아키텍처 네이티브** | **Windows 10 (1809+ / 22H2) · Windows 11** `x64` · `x86`(MinHook) · `ARM64`(자체 인라인 트램펄린) `/MT` 정적 빌드, 외부 DLL 의존성 **0개** |
| **전 계층 렌더링** | GDI(`ExtTextOut`/`GetGlyphOutline`/`XFORM`, 8K `16384×2048` 와이드 행 지원), Uniscribe(`ScriptTextOut` `fNoGlyphIndex` 준수), DirectWrite(`dwrite`/`DWriteCore`/`BitmapRenderTarget`), Direct2D 1.1+, GDI+, 가시 `conhost.exe`(`cmd`/`pwsh`), 시스템 폰트 설치 프로그레스 창(선별 `dllhost.exe`), 레거시 Win32 타이틀바(100%~600% DPI · 11종 창 스타일 0px 정렬), 설정 창·트레이 자체 렌더링(`ApplyToTray`) |
| **시스템 전역 폰트 교체** | `C:\Windows\Fonts` 무수정으로 WinUI 3 **폰트 교체** 크롬 스타일 연결형 3탭(탭별 독립 활성화 체크박스 · **1순위 폰트군 별 대체 규칙 > 2순위 윈도우 UI 시스템 폰트 교체 > 3순위 공통 스타일 대표 폰트 교체**)·`saeot_cli fontsub` 제공. **3개 티어 전체**의 실시간 유니코드 `cmap` 누락 문자 영역(한·중·일 C/J/K 및 주요 영역) 분석, 항목별 시스템 UI 기본 폰트 폴백(기본 켜짐) 및 누락 영역별 지원 폰트 필터링 보완 지정, **규칙·영역 폴백 간 무한 순환 자동 경고 및 렌더링 시 차단**, 등록(초록)/미등록·순환 차단(붉은색) 시각 구분 지원 |
| **macOS 키 입력 지원 *(실험적 기능)*** | WinUI 3 **macOS 키 입력 지원** 크롬 스타일 2탭·트레이 토글·`saeot_cli macinput`으로 ① **macOS Option(`⌥`)/Option+Shift(`⌥+⇧`) 94종 특수문자 단축키**(한/영 무관 물리 스캔코드 · 데드키 5종 1타 즉시 출력 · 항목별 비활성화 시 원본 키 유지 · 예외 앱 관리) 및 ② **macOS식 서브워드(`CamelCase`+약어+숫자+공백+기호) 커서 이동·삭제**(기본 꺼짐 · `←/→/Backspace/Delete` · UIA 불가 시 `Ctrl+←/→/BS/Del` 폴백 또는 원본 입력 수용 선택 · 예외 앱 관리) 제공. 한국어 103/106키 자동 감지(`왼쪽 Alt`) / 표준 키보드(`양쪽 Alt`), 트리거 홀드 연속 입력 지원, 비활성 또는 안티치트·보호 게임 실행 시 `WH_KEYBOARD_LL` 즉시 완전 해제 |
| **플랫폼 기호 · 심볼 · 래스터 · 컬러 이모지** | **내장 `"Saeot Symbols"` 벡터 TrueType 폴백(애플 로고 ``/`U+F8FF`/`U+F302`/`U+F179`/`U+E711`/`U+F0035`, 애플 키보드 기호 28종 `⌘⌥⌃⇧⇪⌫⌦⎋⏎⏻…`, 닌텐도 Switch/DS/3DS 버튼 66종 `U+E000–E124`, 리눅스 턱스 펭귄 `U+F17C`/`U+F31A`/`U+E712`/`U+F033D` — 새옷 활성화 중에만 표시되며 `C:\Windows\Fonts` 무수정·비활성 시 즉시 원복)** 및 `COLRv1`/`COLRv0`/`sbix`/`CBDT` 풀컬러 이모지(**`conhost.exe`·GDI·레거시 타이틀바 전역 UTS #51 ZWJ·피부색·합성 가족/커플/악수(`👨‍👩‍👧‍👦 👩‍❤️‍👨 🫱🏻‍🫲🏿`)·컬러 키캡(`1️⃣ #️⃣`) OpenType 조립 및 셀 폭 정규화**, 폰트 교체 활성화·누락 영역 시스템 기본 폴백/미허용·보완 폰트 지정 상태에서도 레거시 타이틀바·GDI/Uniscribe·DirectWrite 전반에서 항상 정상 표시 보장), `SYMBOL_CHARSET`(`Webdings`/`Wingdings`/`Symbol`/`Marlett`) FreeType 렌더링, **`Raster Fonts`(`Terminal`) 하이브리드 비영어권·이모지 렌더링**, 문자셋별 다국어 폴백 |
| **픽셀 · EBDT · 한자 보강 · 다크모드 · 업데이트 채널** | 그레이스케일·LCD(RGB/BGR)·Aliased 1-bit, 힌팅(`없음`/`약하게`/`표준`), 서브픽셀(`1`/`2`/`4`/`8`), EBDT 내장 비트맵 무시 및 Chrome·Edge CIG용 온디맨드 `gasp` 무힌팅 + 선택적 **한자 전용 `glyf` 광학 획 보강** 미러(`chromium-boost <off\|hanja\|all>`, 기본 `off`), 시스템 다크모드(`auto`/`light`/`dark`), 저해상도/고배율 작업영역 자동 피팅, **채널별 GitHub 릴리즈 업데이터(`release` 안정 전용 기본 / `beta` 최신 통합)** · 트레이 조건부 메뉴 · 설정/CLI 업데이트 알림 |
| **진단 · 안전장치** | `LastErrorGuard` 전역 `GetLastError()` 보존, 커널 샌드박스(`CIG`/`Win32kLockdown`/`Untrusted`/PPL) · 안티치트(BattlEye/EAC/Vanguard 런처·폴더·부모 계보) 3중 격리 및 일시 정지 프로세스 가드, SEH 서킷 브레이커, 분리형 오류 로그(`saeot_errors.jsonl`) + 전용 EBDT/진단 검사 창, `Ctrl+Alt+Shift+F12` 0.001초 복구 |

### WinUI 3 실시간 설정 창 (v2.4.0)

<p align="center">
  <img src="docs-site/assets/settings-ko.png" alt="새옷 v2.3.0 WinUI 3 설정 창 — 렌더링 및 실시간 미리보기" width="840" />
</p>
<p align="center">
  <img src="docs-site/assets/macinput-ko.png" alt="새옷 v2.3.0 WinUI 3 — macOS 키 입력 지원 (실험적 기능)" width="840" />
</p>
<p align="center">
  <img src="docs-site/assets/brand-icons-showcase.png" alt="새옷 v2.3.0 옵시디언 글래스 스플릿 앱 아이콘 및 Windows 11 3상태 시스템 트레이 아이콘" width="840" />
</p>

---

## 설치 및 소스 빌드 (Windows 10 1809+ / Windows 11 · x64 / ARM64 / x86)

### 1) 관리자 시스템 설치 패키지 (권장)

[GitHub Releases](https://github.com/sky923/saeot/releases)에서 아키텍처별 설치 파일(`saeot-v2.4.0-win11-<arch>-setup.exe`)을 내려받아 실행합니다.

> [!NOTE]
> **Windows 11 스마트 앱 컨트롤(Smart App Control) 안내:** `saeot`은 미서명 오픈소스 배포이므로 Windows 11의 **스마트 앱 컨트롤**이 *켜기* 상태인 PC에서는 설치·실행이 강제 차단될 수 있습니다(일반 SmartScreen과 달리 *추가 정보 → 실행*이나 예외 등록 불가). 사용하려면 **Windows 보안 → 앱 및 브라우저 컨트롤 → 스마트 앱 컨트롤 설정**에서 *끄기*가 필요하며, 일부 Windows 11 빌드에서는 한 번 끄면 초기화 없이 다시 켤 수 없으므로 화면 안내를 먼저 확인하세요(꺼도 기본 Defender·SmartScreen은 유지). 자세한 내용: [FAQ.md](FAQ.md#1-1-windows-11-스마트-앱-컨트롤smart-app-control이-설치나-실행을-막는-경우-어떻게-해야-하나요)

| 설치 방식 | 명령 / 동작 | 특징 |
|---|---|---|
| **대화형 설치** | `saeot-*-setup.exe` 실행 | 관리자 권한(UAC) 자동 요청 · **사용자 약관 동의 페이지** · 설치 경로 지정(기본 `C:\Program Files\saeot`) · 자동 시작 등록 |
| **조용한 설치** | `saeot-*-setup.exe /S` | 클릭 없이 자동 설치 진행 (**사용자 약관 자동 동의 + 화면 표시**) |
| **경로 지정 + 조용한 설치** | `saeot-*-setup.exe /S /DIR="D:\Apps\saeot"` | 지정 경로에 설치 후 `HKLM\SOFTWARE\saeot` 공식 설치 경로 등록(설정 창에서 정상 설치 여부 표시) |
| **완전 제거 (설정 삭제 여부 선택 / 생략)** | `saeot_setup.exe /UNINSTALL` *(`/DELETE-SETTINGS` \| `/KEEP-SETTINGS`)* · `saeot_cli uninstall` *(`--delete-settings` \| `--keep-settings`)* | 대화형 제거 시 **사용자 설정·로그(`saeot.ini`, `font_sub.ini`, `mac_input.ini`, `logs`) 동시 삭제 여부**를 선택하며, `/DELETE-SETTINGS`(`/PURGE`) 또는 `/KEEP-SETTINGS` 파라미터를 주면 질문 단계를 건너뛰고 즉시 제거 수행 (프로그램·캐시·레지스트리·`AppUserModelId`·`saeot_setup.exe`·설치 폴더 잔여물 0%) |
| **CLI 통합 상태 · 제어 · 업그레이드** | `saeot_cli status [--brief\|--font <폰트>]` / `fontsub` / `macinput` / `channel <release\|beta>` / `upgrade` / `theme <auto\|light\|dark>` / `chromium-boost <off\|hanja\|all>` | 통합 폰트 렌더링 상태(엔진·광학/OS 레지스트리·미러 캐시/심볼·3단계 폰트 교체·순환 검사·macOS 키 입력(실험적)·세션 앱 분포·진단 로그) 및 개별 폰트 추적, 폰트 교체·macOS 키 입력 편집, 채널 전환·SHA-256 업그레이드 |
| **긴급 순정 복구** | `Ctrl + Alt + Shift + F12` | 언제든 0.001초 내 Windows 기본 폰트 렌더링으로 즉시 복원 |
| **언인스톨러 없이 수동 완전 제거 (설치 · 직접 빌드 공통)** | [수동 제거 가이드](docs/04-safety-and-recovery.md#5-언인스톨러-없이-수동으로-완전-제거하는-방법-설치-패키지--직접-빌드-등록-공통) · [웹 가이드 ↗](https://sky923.github.io/saeot/download.html#manual-uninstall) | 언인스톨러·`saeot_cli` 없이 태스크 스케줄러·레지스트리 원본 복원 및 설치 폴더·빌드 산출물·소스코드까지 100% 수동 완전 삭제 |

### 2) 소스 빌드 (개발자용)

```powershell
# 1. 저장소 복제 (서브모듈 포함)
git clone --recursive https://github.com/sky923/saeot.git
cd saeot

# 2. 빌드 환경 점검 (누락 도구 자동 설치: -InstallMissing)
pwsh -NoProfile -ExecutionPolicy Bypass -File .\scripts\setup-build-env.ps1

# 3. 전체 아키텍처 Release 빌드 + 관리자 설치 패키지(*-setup.exe) 생성 [일반 권한]
pwsh -NoProfile -ExecutionPolicy Bypass -File .\scripts\build.ps1 -Config Release -Arch all -Package

# 4. 163항목 핵심 자동화 검증 스위트 실행 [일반 권한]
.\dist\saeot_tests.exe

# 5. CLI로 자동 시작 등록·시작 / 제거 [★ 관리자 권한 권장]
.\dist\saeot_cli.exe install
.\dist\saeot_cli.exe uninstall
```

---

## 브라우저 · 앱별 적용 범위

| 브라우저 / 앱 | UI (탭·주소창·메뉴) | 본문 렌더링 | 비고 |
|---|---|---|---|
| **Mozilla Firefox** *(권장)* | **FreeType 직접 적용** | **부모·WebRender GPU FreeType 직접 적용** | 콘텐츠 `Win32kLockdown` 샌드박스는 안전 보호(`SANDBOX (Lock)`) |
| **Chrome · Edge · WebView2** | **FreeType 직접 적용** | **라이트/다크 균형 `Avalon.Graphics` + `unhint_cache`/`ebdt_cache` 미러 + 선택적 한자 전용 `glyf` 획 보강(`off` 기본 / `hanja` / `all`)** | 커널 CIG(`MicrosoftSignedOnly`) 비우회, 기본 `off`(균형) 유지 및 `hanja` 선택 시 한글·가나·영문 균형은 유지하고 복잡한 한자만 선명 보강 |
| **Windows 11 최신 앱 (WinUI 2 · WinUI 3)** | **FreeType 직접 적용** *(일반 WinUI 3 · 탐색기 · 메모장 · 터미널 · 설정)* | **`DWriteCore.dll` + DirectWrite + Direct2D 직접 적용** | 설치 시 샌드박스(AppContainer) 권한 자동 설정. 이미 켜 둔 앱은 **한 번 껐다 켜면** 전체 적용됨. Microsoft Store 등 서명 잠금(CIG/PPL) 앱·앱 내 WebView2는 보안을 유지하며 OS 보정만 적용, 잠금화면·작업관리자는 안전 제외 |
| **Electron · Qt · CEF · MFC · 클래식 Win32** | **FreeType 직접 적용** | **FreeType 100% 직접 적용** | `QueueUserAPC` 조기 주입, Qt 96 DPI(100% 배율) `GGO_METRICS` 0px 클리핑 방지, `ScriptTextOut` `fNoGlyphIndex`·`SYMBOL`·다국어 폴백 지원 |
| **Windows 기본 콘솔 (`conhost.exe`)** | **가시 창만 선별 적용** | **가변 `wght` · 풀컬러 이모지 · `Raster Fonts` 하이브리드** | 헤드리스 ConPTY 미주입(`HEADLESS`) 유지 |

---

## 상세 문서 목차

| 문서 | 내용 |
|---|---|
| [FAQ.md](FAQ.md) | 자주 묻는 질문 (보안·SmartScreen·안티치트·MacType 비교·Chrome CIG·HiDPI·래스터 폰트·복구) |
| [SECURITY.md](SECURITY.md) | 보안 아키텍처, 미서명 빌드 검증, 프로세스 제외 정책 및 취약점 제보 |
| [docs/01-architecture.md](docs/01-architecture.md) | 시스템 아키텍처, 런타임 시퀀스(Mermaid) 및 모듈 구성표 |
| [docs/02-macos-rendering-spec.md](docs/02-macos-rendering-spec.md) | 6단계 macOS 렌더링 파이프라인, 심볼·다국어 글리프 해석 흐름 및 프리셋표 |
| [docs/03-windows-font-apis.md](docs/03-windows-font-apis.md) | GDI·Uniscribe·DirectWrite·D2D·GDI+ 후킹 맵 및 Chrome/Edge CIG 이중 보정 흐름 |
| [docs/04-safety-and-recovery.md](docs/04-safety-and-recovery.md) | 7단계 안전 장치 흐름도, 제외 프로세스, 순정 복구 경로 및 언인스톨러 없는 7단계 수동 완전 제거 가이드 |
| [docs/05-build-and-deployment.md](docs/05-build-and-deployment.md) | 빌드·배포 파이프라인, 권한·CLI 레퍼런스, 브라우저 가이드 및 트러블슈팅 |
| [docs/06-changelog-and-worklog.md](docs/06-changelog-and-worklog.md) | 버전별 전체 개발·버그 수정 이력 및 자동화 검증 결과 |
| [docs/07-color-emoji-rendering.md](docs/07-color-emoji-rendering.md) | 4대 컬러 이모지 포맷, `conhost.exe` 및 레거시 Win32 타이틀바 오버레이 명세 |
| [lang/README.md](lang/README.md) | 다국어 언어팩 추가 및 번역 가이드 |

---

## 라이선스 및 오픈소스 고지

| 구성요소 | 라이선스 | 비고 |
|---|---|---|
| **새옷 (`saeot`) & ARM64 인라인 훅** | [MIT License](LICENSE) | 자체 구현, 외부 의존성 0개 |
| **FreeType 2.13.3** | The FreeType Project License (FTL) | Portions © 2024 The FreeType Project — [THIRD_PARTY_LICENSES.txt](THIRD_PARTY_LICENSES.txt) |
| **MinHook v1.3.4 & HDE 32/64** | BSD 2-Clause License | x86/x64 빌드 정적 링크 |
