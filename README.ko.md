<p align="center">
  <img src="docs-site/assets/app-icon-256.png" alt="새옷 (saeot) 앱 아이콘 — 옵시디언 글래스 스플릿" width="88" height="88" />
</p>

# 새옷 (saeot) — Windows 10 / 11용 초경량 macOS 폰트 & 컬러 이모지 엔진

<p align="center">
  <a href="README.md">English</a> · <strong>한국어</strong> · <a href="FAQ.md">FAQ</a> · <a href="SECURITY.md">보안 · 신뢰 정책</a> · <a href="https://sky923.github.io/saeot/">공식 사이트</a>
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

**새옷 (`saeot`)**은 Windows ClearType의 RGB 색 번짐과 과도한 그리드 힌팅 대신 **FreeType 2.13.3** 기반 **macOS CoreGraphics / CoreText 렌더링 파이프라인**을 적용하는 오픈소스 엔진입니다. 탐색기·브라우저·개발 도구·`conhost.exe`(`cmd`/`pwsh`)·레거시 Win32 타이틀바까지 **Windows 시스템 파일 수정 없이** 실시간으로 선명한 글꼴과 풀컬러 이모지를 제공합니다.

- **공식 사이트 (5개 언어 자동 감지)**: https://sky923.github.io/saeot/
- **다운로드 (`master` = 정식 Release · `develop` = 베타 Beta)**: https://github.com/sky923/saeot/releases
- **자주 묻는 질문 (SmartScreen · 스마트 앱 컨트롤 · 안티치트 · MacType 비교 · 복구)**: [FAQ.md](FAQ.md)

<p align="center">
  <img src="docs-site/assets/comparison-macos-vs-native.png" alt="새옷 macOS Sequoia + 컬러 이모지 vs Windows 기본 ClearType 1:1 비교" width="880" />
</p>

> [!IMPORTANT]
> **보안 · 투명성 안내**
> - **미서명 오픈소스 빌드**: [GitHub Actions](.github/workflows/build-release.yml)에서 공개 소스로 빌드되며 `SHA256SUMS.txt`를 제공합니다. EV 코드 서명이 아직 없어 SmartScreen·스마트 앱 컨트롤 경고가 표시될 수 있습니다([SECURITY.md](SECURITY.md) · [FAQ.md](FAQ.md)).
> - **안티치트 안전**: PPL·커널 보호 프로세스 및 주요 안티치트는 기본 제외됩니다(`ObRegisterCallbacks` 감지 포함). 경쟁형 온라인 게임(Vanguard·EAC·BattlEye·FACEIT) 실행 시에는 `Ctrl+Alt+Shift+F12`로 일시 중지를 권장합니다.
> - **100% 로컬 동작**: 텔레메트리가 없으며, 오류 로그는 `%ProgramData%\saeot\logs\saeot_errors.jsonl`에만 로컬 저장됩니다(전체 시도 로그 `saeot_diag.jsonl`은 기본 꺼짐).
> - **ARM64 안내**: CI에서 네이티브 크로스컴파일·패키징되지만, 실기기 검증은 아직 진행 중입니다.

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
| **무의존 네이티브 빌드** | Windows 10 (1809+/22H2) · Windows 11(`x64`·`x86`·`ARM64`) 정적 `/MT` 빌드 — **외부 런타임 DLL 0개 · OS 파일 무수정**. |
| **전 계층 폰트 렌더링** | GDI(8K `16384×2048` 지원)·Uniscribe·DirectWrite(`dwrite`/`DWriteCore`)·Direct2D·GDI+·가시 `conhost.exe`·폰트 설치 대화상자·레거시 Win32 타이틀바 전면 지원. |
| **3단계 시스템 폰트 교체** | **1순위 폰트군 규칙 > 2순위 윈도우 UI 시스템 폰트(크기 포함) > 3순위 공통 스타일**을 레거시 Win32와 모던 WinUI 3/XAML 전반에 적용. 누락 문자 영역 보완·무한 순환 자동 차단 지원. |
| **컬러 이모지 & 전용 기호** | `COLRv1`/`sbix`/`CBDT` 풀컬러 이모지(ZWJ·피부색·키캡 포함)와 내장 **Saeot Symbols**(``, `⌘⌥⌃⇧`, 닌텐도 버튼, 리눅스 턱스)를 새옷 활성 중에만 제공(폰트 교체 중에도 항상 보장). |
| **HiDPI 0px 타이틀바** | `100%~600%` DPI · 11종 창 스타일 0px DWM 정렬, 1:1 락스텝 드래그 및 OS 애니메이션 연동 네이티브 DWM 인계. |
| **macOS 키 입력 지원 *(실험적)*** | 94종 Option(`⌥`)/Option+Shift(`⌥+⇧`) 특수문자 단축키(데드키 5종 1타 즉시 · 한/영 무관) + 서브워드(`CamelCase`/기호) 이동·삭제. 비활성·게임 시 `WH_KEYBOARD_LL` 즉시 완전 해제. |
| **세밀한 제어 · 업데이트 채널** | 그레이스케일/LCD/1-bit, 힌팅, 서브픽셀, EBDT/`gasp` 무힌팅 및 선택적 한자 보강 미러(`chromium-boost`), 5개 언어 기본 내장, 다크/라이트 UI, `release`/`beta` 자동 업데이터(SHA-256). |
| **7단계 안전장치 · 0.001초 복구** | 전역 `LastErrorGuard`, 커널 샌드박스·안티치트 3중 격리, SEH 서킷 브레이커, 쉬운 오류 해설, **`Ctrl+Alt+Shift+F12`** 즉시 순정 복원. |

### WinUI 3 실시간 설정 창 (v2.6.0)

<p align="center">
  <img src="docs-site/assets/settings-ko.png" alt="새옷 v2.6.0 WinUI 3 설정 창 — 렌더링 및 실시간 미리보기" width="840" />
</p>
<p align="center">
  <img src="docs-site/assets/macinput-ko.png" alt="새옷 v2.6.0 WinUI 3 — macOS 키 입력 지원 (실험적 기능)" width="840" />
</p>
<p align="center">
  <img src="docs-site/assets/brand-icons-showcase.png" alt="새옷 v2.6.0 옵시디언 글래스 스플릿 앱 아이콘 및 Windows 11 3상태 시스템 트레이 아이콘" width="840" />
</p>

---

## 설치 및 소스 빌드

### 1) 관리자 시스템 설치 패키지 (권장)

[GitHub Releases](https://github.com/sky923/saeot/releases)에서 아키텍처별 설치 파일(`saeot-v2.6.0-win11-<arch>-setup.exe`)을 내려받아 실행합니다.

> [!NOTE]
> **Windows 11 스마트 앱 컨트롤(SAC) 안내:** 미서명 오픈소스 배포이므로 SAC가 *켜기* 상태인 PC에서는 설치·실행이 강제 차단됩니다(*추가 정보 → 실행* 미제공). 사용하려면 **Windows 보안 → 앱 및 브라우저 컨트롤 → 스마트 앱 컨트롤 설정**에서 *끄기*가 필요합니다(기존 Windows 11 빌드에서는 끄기 전 화면 안내 확인 · Defender/SmartScreen은 유지). 자세히: [FAQ.md](FAQ.md#1-1-windows-11-스마트-앱-컨트롤smart-app-control이-설치나-실행을-막는-경우-어떻게-해야-하나요)

| 작업 | 명령 / 동작 | 요약 |
|---|---|---|
| **대화형 설치** | `saeot-*-setup.exe` 실행 | UAC 관리자 승격 → 사용자 약관 동의 → 설치 경로 지정(기본 `C:\Program Files\saeot`) → 자동 시작 등록 |
| **조용한 설치** | `saeot-*-setup.exe /S [/DIR="D:\Apps\saeot"]` | 클릭 없이 자동 설치(약관 화면 표시 및 자동 동의) |
| **잔여물 없는 제거** | `saeot_setup.exe /UNINSTALL [/DELETE-SETTINGS \| /KEEP-SETTINGS]` | 대화형에서 `.ini` 설정 삭제/보존 선택, 플래그 전달 시 질문 생략 후 잔여물 0% 정리 |
| **CLI 상태 · 제어** | `saeot_cli status [--brief \| --font <폰트>]` · `fontsub` · `macinput` · `upgrade` | 통합 렌더링·폰트 교체·순환 진단 리포트, 개별 폰트 추적, 채널 전환(`release`/`beta`), SHA-256 업그레이드 |
| **긴급 순정 복구** | `Ctrl + Alt + Shift + F12` | `0.001초` 만에 Windows 기본 ClearType으로 즉시 복귀 |
| **수동 완전 제거** | [수동 제거 가이드](docs/04-safety-and-recovery.md#manual-uninstall) · [웹 가이드 ↗](https://sky923.github.io/saeot/download.html#manual-uninstall) | 언인스톨러 없이 태스크 스케줄러·레지스트리 복원 및 설치/빌드/소스 폴더 100% 삭제 |

### 2) 소스 빌드 (개발자용)

```powershell
# 1. 저장소 복제 (서브모듈 포함)
git clone --recursive https://github.com/sky923/saeot.git
cd saeot

# 2. 빌드 환경 점검 (누락 도구 자동 설치: -InstallMissing)
pwsh -NoProfile -ExecutionPolicy Bypass -File .\scripts\setup-build-env.ps1

# 3. 전체 아키텍처 Release 빌드 + 관리자 설치 패키지 생성 [일반 권한]
pwsh -NoProfile -ExecutionPolicy Bypass -File .\scripts\build.ps1 -Config Release -Arch all -Package

# 4. 174항목 핵심 자동화 검증 스위트 실행 [일반 권한]
.\dist\x64\saeot_tests.exe

# 5. 자동 시작 등록·시작 / 완전 제거 [관리자 권한 권장]
.\dist\x64\saeot_cli.exe install
.\dist\x64\saeot_cli.exe uninstall
```

---

## 브라우저 · 앱별 적용 범위

| 브라우저 / 앱 | UI (탭·주소창·메뉴) | 본문 렌더링 | 비고 |
|---|---|---|---|
| **Mozilla Firefox** *(권장)* | **FreeType 직접 적용** | **부모 · WebRender GPU FreeType 직접 적용** | 콘텐츠 `Win32kLockdown` 샌드박스 안전 보호(`SANDBOX (Lock)`) |
| **Chrome · Edge · WebView2** | **FreeType 직접 적용** | **`Avalon.Graphics` + `unhint_cache`/`ebdt_cache` 미러 (+ 선택적 한자 보강)** | 커널 CIG(`MicrosoftSignedOnly`) 비우회; 기본 `off` 균형 유지, `hanja` 선택 시 한자만 선명 보강 |
| **Windows 11 최신 앱 (WinUI 2 / 3)** | **FreeType 직접 적용** | **`DWriteCore.dll` + DirectWrite + Direct2D 직접 적용** | AppContainer 권한 자동 설정 · 이미 열린 앱은 1회 재시작 권장 · CIG 스토어 앱은 OS 보정만 적용 |
| **Electron · Qt · CEF · MFC · Win32** | **FreeType 직접 적용** | **100% FreeType 직접 적용** | 조기 APC 주입, Qt 96 DPI 0px 클리핑 방지, `SYMBOL`·다국어 폴백 |
| **Windows 기본 콘솔 (`conhost.exe`)** | **가시 창만 선별 적용** | **가변 `wght` · 풀컬러 이모지 · `Raster Fonts` 하이브리드** | 헤드리스 ConPTY 미주입(`HEADLESS`) |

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
| [FAQ.md](FAQ.md) | 자주 묻는 질문 (보안·SmartScreen·안티치트·MacType 비교·Chrome CIG·HiDPI·래스터 폰트·복구) |
| [SECURITY.md](SECURITY.md) | 보안 아키텍처, 미서명 빌드 검증, 프로세스 제외 정책 및 취약점 제보 |
| [docs/01-architecture.md](docs/01-architecture.md) | 시스템 아키텍처, 런타임 시퀀스(Mermaid) 및 모듈 구성표 |
| [docs/02-macos-rendering-spec.md](docs/02-macos-rendering-spec.md) | 6단계 macOS 렌더링 파이프라인, 심볼·다국어 글리프 해석 흐름 및 프리셋표 |
| [docs/03-windows-font-apis.md](docs/03-windows-font-apis.md) | GDI·Uniscribe·DirectWrite·D2D·GDI+ 후킹 맵 및 Chrome/Edge CIG 이중 보정 흐름 |
| [docs/04-safety-and-recovery.md](docs/04-safety-and-recovery.md) | 7단계 안전 장치 흐름도, 제외 프로세스, 순정 복구 경로 및 수동 완전 제거 가이드 |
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
