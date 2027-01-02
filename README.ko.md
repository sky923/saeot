<p align="center">
  <img src="docs-site/assets/app-icon-256.png" alt="새옷 (saeot) 앱 아이콘" width="88" height="88" />
</p>

# 새옷 (saeot) — Windows 10 / 11 순수 그레이스케일 폰트 & 컬러 이모지 엔진

<p align="center">
  <a href="README.md">English</a> · <strong>한국어</strong> · <a href="README.ja.md">日本語</a> · <a href="README.zh-CN.md">简体中文</a> · <a href="README.zh-TW.md">繁體中文</a> · <a href="FAQ.md">FAQ</a> · <a href="SECURITY.md">보안 · 신뢰 정책</a> · <a href="https://sky923.github.io/saeot/">공식 사이트</a>
</p>

<p align="center">
  <a href="https://sky923.github.io/saeot/"><img src="https://img.shields.io/badge/Website-sky923.github.io%2Fsaeot-047857?style=flat-square" alt="Website" /></a>
  <a href="https://github.com/sky923/saeot/releases"><img src="https://img.shields.io/github/v/release/sky923/saeot?style=flat-square&color=047857&label=Release" alt="최신 안정 버전" /></a>
  <a href="https://github.com/sky923/saeot/stargazers"><img src="https://img.shields.io/github/stars/sky923/saeot?style=flat-square" alt="GitHub Stars" /></a>
  <img src="https://img.shields.io/badge/Windows%2010%20%2F%2011-x64%20%7C%20x86%20%7C%20ARM64-0078d4?style=flat-square" alt="Windows 10 / 11 x64 x86 ARM64" />
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-MIT%20(FTL%20%2B%20BSD--2--Clause)-blue?style=flat-square" alt="License" /></a>
  <img src="https://img.shields.io/badge/i18n-한국어%20%7C%20English%20%7C%20日本語%20%7C%20简体中文%20%7C%20繁體中文-6366f1?style=flat-square" alt="Multilanguage" />
</p>

<p align="center">
  <a href="#실제-동작-프로세스">동작 구조</a> · <a href="#주요-특징-요약">주요 특징</a> · <a href="#설치-및-소스-빌드">설치 · 빌드</a> · <a href="#브라우저--앱별-적용-범위">브라우저 지원</a> · <a href="#상세-문서-목차">상세 문서</a>
</p>

**새옷 (`saeot`)**은 ClearType의 RGB 색 번짐과 강한 그리드 힌팅 대신 **FreeType 2.13.3** 무힌팅 그레이스케일과 광학 획 보정을 적용하는 오픈소스 엔진입니다. 탐색기·브라우저·IDE·`conhost.exe`·레거시 Win32 타이틀바까지 **OS 파일 수정 없이** 선명한 글꼴과 풀컬러 이모지를 렌더링합니다.

- **공식 사이트 (5개 언어)**: https://sky923.github.io/saeot/
- **다운로드 (`master` = Release · `develop` = Beta)**: https://github.com/sky923/saeot/releases
- **FAQ**: [FAQ.md](FAQ.md)

<p align="center">
  <img src="docs-site/assets/comparison-macos-vs-native.png" alt="새옷 순수 그레이스케일 + 컬러 이모지 vs Windows 기본 ClearType 1:1 비교" width="880" />
</p>

> [!IMPORTANT]
> **보안 · 안전 안내**
> - **미서명 빌드**: [GitHub Actions](.github/workflows/build-release.yml)에서 공개 빌드되며 `SHA256SUMS.txt`를 제공합니다. EV 코드 서명이 없어 SmartScreen·스마트 앱 컨트롤 경고가 뜰 수 있습니다([SECURITY.md](SECURITY.md), [FAQ.md](FAQ.md)).
> - **안티치트**: PPL·보안·주요 안티치트 프로세스는 기본 제외됩니다(`ObRegisterCallbacks` 감지). 경쟁 게임(Vanguard·EAC·BattlEye·FACEIT) 전에는 `Ctrl+Alt+Shift+F12`로 중지를 권장합니다.
> - **100% 로컬**: 텔레메트리 없음. 오류만 `%ProgramData%\saeot\logs\saeot_errors.jsonl`에 기록합니다(`saeot_diag.jsonl` 기본 꺼짐).
> - **ARM64**: CI 크로스컴파일 지원. 실기기 검증은 진행 중입니다.

---

## 실제 동작 프로세스

```mermaid
flowchart LR
    U["사용자 제어\nsaeot_tray (WinUI 3)\nsaeot_cli"] <--> IPC[("SharedControl IPC v2\n잠금 없는 원자적 설정·알림")]
    IPC <--> SVC["saeot_svc.exe\nWinEvent + 500ms 델타 스윕\n커널 샌드박스·비가시 CUI 필터"]
    SVC -->|"안전 GUI 프로세스 선별 주입\n(x86은 saeot_helper32)"| HOOK["saeot_hook*.dll\nGDI · Uniscribe · DirectWrite\nDirect2D · GDI+ · 타이틀바"]
    HOOK --> FT["MacOSFreeTypeEngine\n무힌팅 · 스템 다크닝 · EBDT 무시\n컬러 이모지 · SYMBOL · 다국어 폴백"]
    HOOK -->|"오류·SEH 발생 시 즉시 순정 우회"| ERR["saeot_errors.jsonl\n+ 설정 창 실시간 오류 해설"]
```

---

## 주요 특징 요약

| 영역 | 핵심 기능 |
|---|---|
| **무의존 네이티브 빌드** | Windows 10 (1809+/22H2) · Windows 11(`x64`·`x86`·`ARM64`) 정적 `/MT` — **외부 DLL 0개 · OS 파일 무수정**. |
| **전 계층 폰트 렌더링** | GDI(8K `16384×2048`)·Uniscribe·DirectWrite(`dwrite`/`DWriteCore`)·Direct2D·GDI+(`PARGB`)·Java Swing/JBR(`freetype.dll`)·가시 `conhost.exe`·인터랙티브 MSI·레거시 타이틀바. |
| **투명 NFD → NFC · 클립보드 감지** | 원본 파일명·문자열 수정 없이 한글 자모·일본어 탁점·베트남어/유럽어 NFD를 DirectWrite·Uniscribe·GDI·GDI+ 및 터미널(`wt.exe` PowerShell·Git Bash, `conhost`)에서 자연스럽게 NFC로 렌더링하며, 실시간 NFC↔NFD 쌍방 편집 테스트와 **클립보드 NFD 알림·변환**(`CF_HDROP` 제외)을 제공. |
| **3단계 시스템 폰트 교체** | **폰트군 규칙 > 윈도우 UI(크기 포함) > 공통 스타일**을 Win32와 WinUI 3/XAML에 적용. `*` 교체 배지·누락 영역 보완·인앱 복사/붙여넣기·순환 차단. |
| **컬러 이모지 & 전용 기호** | `COLRv1`/`sbix`/`CBDT` 풀컬러 이모지(ZWJ·피부색·키캡)와 **Saeot Symbols**(``, `⌘⌥⌃⇧`, 닌텐도, Tux)를 활성 중에만 제공(폰트 교체 중 유지). |
| **HiDPI 타이틀바 & 셸 아이콘** | `100%~600%` DPI · 11종 창 스타일 0px 정렬, 1:1 드래그 추적, 애니메이션 연동 DWM 인계, 크기별 바로가기 화살표·UAC 방패 아이콘 변경. |
| **macOS 키 입력 지원 *(실험적)*** | **특수문자 단축키** · **서브워드 커서 이동** · **호환성** 3탭 통합: 94종 Option(`⌥`/`⌥+⇧`) 단축키(데드키 1타·Google Docs PNG 붙여넣기 기본 꺼짐), 서브워드 이동·삭제, 예외 토글·코멘트·내장 안티치트/게임 보호 목록. |
| **세밀한 제어 · 성능 모니터 · 업데이터** | 시스템 테마 컬러·상시 깊이 그림자 WinUI 3 설정 창, 통합 **진단 · 로그**(로그·새옷 전용 성능 모니터·EBDT), **일반** 자동 업데이트 확인(`release`/`beta` SHA-256), 트레이 붉은 `!` 오류 배지, 5개 언어. |
| **7단계 안전장치 · 0.001초 복구** | `LastErrorGuard`, 커널 샌드박스·안티치트 3중 격리, SEH 서킷 브레이커, 오류 해설, **`Ctrl+Alt+Shift+F12`** 즉시 복원. |

### WinUI 3 실시간 설정 창

<p align="center">
  <img src="docs-site/assets/settings-ko.png" alt="새옷 WinUI 3 설정 창 — 렌더링 및 실시간 미리보기" width="840" />
</p>
<p align="center">
  <img src="docs-site/assets/nfd-ko.png" alt="새옷 WinUI 3 — NFD → NFC 투명 렌더링 및 클립보드 NFD 감지" width="840" />
</p>
<p align="center">
  <img src="docs-site/assets/macinput-ko.png" alt="새옷 WinUI 3 — macOS 키 입력 지원" width="840" />
</p>
<p align="center">
  <img src="docs-site/assets/brand-icons-showcase.png" alt="새옷 앱 아이콘 및 Windows 11 3상태 시스템 트레이 아이콘" width="840" />
</p>

---

## 설치 및 소스 빌드

### 1) 관리자 설치 패키지 (권장)

[GitHub Releases](https://github.com/sky923/saeot/releases)에서 `saeot-v2.18.2-win11-<arch>-setup.exe`를 내려받아 실행합니다.

> [!NOTE]
> **Windows 11 스마트 앱 컨트롤(SAC):** 미서명 빌드이므로 SAC가 *켜기*면 설치·실행이 차단됩니다(*추가 정보 → 실행* 없음). **Windows 보안 → 앱 및 브라우저 컨트롤 → 스마트 앱 컨트롤 설정**에서 *끄기*로 전환하세요(구형 빌드는 화면 안내 확인 · Defender/SmartScreen 유지). 자세히: [FAQ.md](FAQ.md#1-1-windows-11-스마트-앱-컨트롤smart-app-control이-설치나-실행을-막는-경우-어떻게-해야-하나요)

| 작업 | 명령 / 동작 | 요약 |
|---|---|---|
| **대화형 설치** | `saeot-*-setup.exe` | UAC → 약관 동의 → 경로 지정(기본 `C:\Program Files\saeot`) → 자동 시작 |
| **조용한 설치** | `saeot-*-setup.exe /S [/DIR="D:\Apps\saeot"]` | 클릭 없이 설치(약관 표시 및 자동 동의) |
| **잔여물 없는 제거** | `saeot_setup.exe /UNINSTALL [/DELETE-SETTINGS \| /KEEP-SETTINGS]` | `.ini` 삭제/보존 선택, 플래그 지정 시 질문 생략 |
| **CLI 제어** | `saeot_cli status [--brief \| --font <폰트>]` · `nfd-render` · `nfd-clipboard` · `fontsub` · `system` · `macinput` · `upgrade` | 통합 진단, NFD→NFC·클립보드 설정, 폰트 추적, 셸 아이콘, 채널(`release`/`beta`), SHA-256 업그레이드 |
| **긴급 복구** | `Ctrl + Alt + Shift + F12` | `0.001초` 만에 Windows 기본 ClearType 복원 |
| **수동 제거** | [수동 제거 가이드](docs/04-safety-and-recovery.md#manual-uninstall) · [웹 가이드 ↗](https://sky923.github.io/saeot/download.html#manual-uninstall) | 언인스톨러 없이 작업 스케줄러·레지스트리 복원 및 파일 삭제 |

### 2) 소스 빌드

```powershell
# 1. 저장소 복제 (서브모듈 포함)
git clone --recursive https://github.com/sky923/saeot.git
cd saeot

# 2. 빌드 환경 점검 (누락 도구 설치: -InstallMissing)
pwsh -NoProfile -ExecutionPolicy Bypass -File .\scripts\setup-build-env.ps1

# 3. 전체 아키텍처 Release 빌드 + 설치 패키지 [일반 권한]
pwsh -NoProfile -ExecutionPolicy Bypass -File .\scripts\build.ps1 -Config Release -Arch all -Package

# 4. 288항목 자동화 테스트 [일반 권한]
.\dist\x64\saeot_tests.exe

# 5. 자동 시작 등록 / 완전 제거 [관리자 권장]
.\dist\x64\saeot_cli.exe install
.\dist\x64\saeot_cli.exe uninstall
```

---

## 브라우저 · 앱별 적용 범위

| 브라우저 / 앱 | UI | 본문 렌더링 | 비고 |
|---|---|---|---|
| **Mozilla Firefox** *(권장)* | **FreeType 직접 적용** *(부모 · WebRender)* | **부모·WebRender GPU 직접 적용** | 콘텐츠 `Win32kLockdown`·`CIG+ACG` 샌드박스 보호(`SANDBOX (Lock)`) |
| **Chrome · Edge · WebView2** | **네이티브 UI만 FreeType 직접 적용** *(WebUI 설정·DevTools·WebView2는 CIG OS 보정)* | **`Avalon.Graphics` + `unhint_cache`/`ebdt_cache` 미러 (+ 한자 보강)** | 커널 CIG(`MicrosoftSignedOnly`) 유지 · GPU/유틸리티 미주입 · 기본 `off`, `hanja` 선택 시 한자 보강 |
| **Windows 11 최신 앱 (WinUI 2 / 3)** | **비-CIG 앱 FreeType 직접 적용** *(탐색기·메모장·터미널·설정 · 서명 잠금 앱은 OS 보정)* | **DirectWrite(`dwrite`·`DWriteCore`) FreeType + Direct2D 그레이스케일·컬러 이모지** | AppContainer ACL 자동 설정 · 열린 앱은 1회 재시작 · 서명 잠금 스토어 앱·WebView2는 OS 보정 |
| **Electron · Qt · CEF · MFC · Win32** | **GDI·DirectWrite 기반 UI FreeType 직접 적용** *(자체 래스터라이저·CIG/ACG 앱 제외)* | **DirectWrite·GDI·GDI+·`GetGlyphOutline` 직접 적용** | 조기 APC 주입, CEF/GPU 오버레이는 안전 폰트 전용 모드, Qt 96 DPI 클리핑 방지 |
| **Windows 콘솔 (`conhost.exe`)** | **가시 창만 FreeType 직접 적용** *(타이틀바 포함 · ConPTY 제외)* | **GDI·Uniscribe 가변 `wght` · 컬러 이모지 · `Raster Fonts` 하이브리드** | 헤드리스 ConPTY 제외(`HEADLESS`) |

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

## 상세 문서 목차

| 문서 | 내용 |
|---|---|
| [FAQ.md](FAQ.md) | 자주 묻는 질문 (보안·안티치트·MacType·Chrome CIG·DPI·복구) |
| [SECURITY.md](SECURITY.md) | 보안 경계, 미서명 검증, 프로세스 제외 및 취약점 제보 |
| [README.md](README.md) · [README.ja.md](README.ja.md) · [README.zh-CN.md](README.zh-CN.md) · [README.zh-TW.md](README.zh-TW.md) | English · 日本語 · 简体中文 · 繁體中文 README |
| [docs/01-architecture.md](docs/01-architecture.md) | 시스템 아키텍처, 런타임 시퀀스, 모듈 구성 |
| [docs/02-macos-rendering-spec.md](docs/02-macos-rendering-spec.md) | 6단계 렌더링 파이프라인, 폴백 체인, 프리셋 |
| [docs/03-windows-font-apis.md](docs/03-windows-font-apis.md) | API 후킹 맵, Chrome/Edge CIG 이중 보정 |
| [docs/04-safety-and-recovery.md](docs/04-safety-and-recovery.md) | 7단계 안전장치, 제외 목록, 복구 및 수동 제거 |
| [docs/05-build-and-deployment.md](docs/05-build-and-deployment.md) | 빌드·배포 파이프라인, CLI 레퍼런스, 트러블슈팅 |
| [docs/06-changelog-and-worklog.md](docs/06-changelog-and-worklog.md) | 버전별 변경·검증 이력 |
| [docs/07-color-emoji-rendering.md](docs/07-color-emoji-rendering.md) | 컬러 이모지 포맷, `conhost.exe`, Win32 타이틀바 명세 |
| [lang/README.md](lang/README.md) | 다국어 `.lang` 언어팩 추가 가이드 |

---

## 라이선스 및 오픈소스 고지

| 구성요소 | 라이선스 | 비고 |
|---|---|---|
| **새옷 (`saeot`) & ARM64 인라인 훅** | [MIT License](LICENSE) | Copyright © 2026-2027 sky923 · 자체 구현, 외부 DLL 0개 |
| **FreeType 2.13.3** | The FreeType Project License (FTL) | Portions © 2024 The FreeType Project — [THIRD_PARTY_LICENSES.txt](THIRD_PARTY_LICENSES.txt) |
| **MinHook v1.3.4 & HDE 32/64** | BSD 2-Clause License | x86/x64 정적 링크 |

---

*Copyright © 2026-2027 sky923 (새옷 · saeot) · MIT License*
