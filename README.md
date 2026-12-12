# 새옷 (saeot) — Windows 11용 초경량 macOS 폰트 & 컬러 이모지 엔진

<p align="center">
  <a href="https://sky923.github.io/saeot/"><img src="https://img.shields.io/badge/Website-sky923.github.io%2Fsaeot-10b981?style=flat-square" alt="Website" /></a>
  <a href="https://github.com/sky923/saeot/releases"><img src="https://img.shields.io/github/v/release/sky923/saeot?include_prereleases&style=flat-square&color=d97706&label=Experimental" alt="Experimental Version" /></a>
  <a href="https://github.com/sky923/saeot/stargazers"><img src="https://img.shields.io/github/stars/sky923/saeot?style=flat-square" alt="GitHub Stars" /></a>
  <img src="https://img.shields.io/badge/Windows%2011-x64%20%7C%20x86%20%7C%20ARM64-0078d4?style=flat-square" alt="Windows 11 x64 x86 ARM64" />
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-MIT%20(FTL%20%2B%20BSD--2--Clause)-blue?style=flat-square" alt="License" /></a>
  <img src="https://img.shields.io/badge/i18n-한국어%20%7C%20English%20%7C%20Extensible-6366f1?style=flat-square" alt="Multilanguage" />
</p>

**새옷 (`saeot`)**은 Windows 11의 ClearType 대신 **FreeType 2.13.3** 기반 **macOS CoreGraphics / CoreText 렌더링 파이프라인**을 구현해, 탐색기·브라우저·개발 도구·`conhost.exe`(`cmd`/`pwsh`)·레거시 Win32 타이틀바·심볼/다국어 폰트까지 시스템 파일 수정 없이 실시간 적용하는 오픈소스 엔진입니다.

- **공식 배포 사이트 (GitHub Pages)**: https://sky923.github.io/saeot/
- **실험적 버전 다운로드 (x64 / ARM64 / x86)**: https://github.com/sky923/saeot/releases

> **실험적 버전(Experimental Version) 안내 및 사용자 약관**  
> 새옷은 건드리면 안 되는 필수 OS·보안 보호 프로세스를 제외한 **모든 Windows 프로그램에서 안정적으로 동작하는 것**을 목표로 호환성을 집중 개선 중인 실험적 버전입니다.  
> 전체 렌더링 시도는 `%ProgramData%\saeot\logs\saeot_diag.jsonl`에, 경고·오류·예외는 별도 파일(`%ProgramData%\saeot\logs\saeot_errors.jsonl`)에 로컬 기록되며(외부 자동 전송 없음), 문제 발생 시 설정 창과 트레이에서 쉬운 오류 코드 해설과 함께 즉시 알려줍니다. 본 버전을 설치·실행·사용하면 사용자 약관(`saeot_cli terms` · 설정 창 **[사용자 약관...]**)에 **암묵적으로 동의**한 것으로 간주됩니다.

---

## 실제 동작 프로세스

```mermaid
flowchart LR
    U["사용자 제어\nsaeot_tray (옷 배지)\nsaeot_cli"] <--> IPC[("SharedControl IPC v2\n잠금 없는 원자적 설정·알림")]
    IPC <--> SVC["saeot_svc.exe\nWinEvent + 500ms 델타 스윕\n커널 샌드박스·비가시 CUI 필터"]
    SVC -->|"안전 GUI 프로세스 선별 주입\n(x86은 saeot_helper32)"| HOOK["saeot_hook*.dll\nGDI · Uniscribe · DirectWrite\nDirect2D · GDI+ · 타이틀바"]
    HOOK --> FT["MacOSFreeTypeEngine\n무힌팅 · 스템 다크닝 · EBDT 무시\n컬러 이모지 · SYMBOL · 8슬롯 다국어 폴백"]
    HOOK -->|"오류·SEH 발생 시 즉시 순정 우회"| ERR["saeot_errors.jsonl\n+ 트레이/설정 창 실시간 해설 알림"]
```

---

## 주요 특징 요약

| 영역 | 핵심 기능 |
|---|---|
| **전 아키텍처 네이티브** | Windows 11 `x64` · `x86`(MinHook) · `ARM64`(자체 인라인 트램펄린) `/MT` 정적 빌드, 외부 DLL 의존성 **0개** |
| **전 계층 렌더링** | GDI(`ExtTextOut`/`GetGlyphOutline`/`XFORM`), Uniscribe(`ScriptTextOut` `fNoGlyphIndex` 준수), DirectWrite(`dwrite`/`DWriteCore`/`BitmapRenderTarget`), Direct2D 1.1+, GDI+, 가시 `conhost.exe`(`cmd`/`pwsh`), 레거시 Win32 타이틀바(Smart 1:1 Lockstep + DWM Handoff), 설정 창·트레이 자체 렌더링(`ApplyToTray`) |
| **심볼 · 다국어 · 컬러 이모지** | `SYMBOL_CHARSET`(`Webdings`/`Wingdings`/`Symbol`/`Marlett`) FreeType 렌더링, 문자셋별 8슬롯 제로카피 다국어 폴백(`GB2312`·`Big5`·`Shift-JIS`·`Thai`·`Arabic` 등), `COLRv1`/`COLRv0`/`sbix`/`CBDT` 풀컬러 이모지 |
| **픽셀 · EBDT 제어** | 그레이스케일·LCD(RGB/BGR)·Aliased 1-bit, 힌팅(`없음`/`약하게`/`표준`), 서브픽셀(`1`/`2`/`4`/`8`), EBDT 내장 비트맵 무시(Chrome·Edge CIG용 `ebdt_cache` 미러 포함), 설정 자동 저장 및 원클릭 복원 |
| **진단 · 안전장치** | `LastErrorGuard` 전역 `GetLastError()` 보존, 커널 샌드박스(`CIG`/`Win32kLockdown`/`Untrusted`) 존중, SEH 서킷 브레이커, 분리형 오류 로그(`saeot_errors.jsonl`) + 전용 EBDT/진단 검사 창, `Ctrl+Alt+Shift+F12` 0.001초 복구 |

---

## 빠른 시작: Clone & 빌드 (Windows 11 x86 / x64 / ARM64)

```powershell
# 1. 저장소 복제 (서브모듈 포함)
git clone --recursive https://github.com/sky923/saeot.git
cd saeot

# 2. 빌드 환경 점검 (누락 도구 자동 설치: -InstallMissing)
pwsh -NoProfile -ExecutionPolicy Bypass -File .\scripts\setup-build-env.ps1

# 3. 전체 아키텍처 Release 빌드 및 ZIP 패키징 [일반 권한]
pwsh -NoProfile -ExecutionPolicy Bypass -File .\scripts\build.ps1 -Config Release -Arch all -Package

# 4. 50항목 핵심 자동화 검증 스위트 실행 [일반 권한]
.\dist\saeot_tests.exe

# 5. 설치 및 자동 시작 등록 [★ 관리자 권한 권장]
pwsh -NoProfile -ExecutionPolicy Bypass -File .\scripts\install.ps1
```

---

## 명령어 및 실행 권한 안내

| 작업 | 명령어 | 권장 권한 | 설명 |
|---|---|---|---|
| **빌드 & 패키징** | `pwsh -File .\scripts\build.ps1 -Arch all -Package` | **일반 권한** | x64/x86/ARM64 빌드·핫스왑(ACL 자동 유지) + ZIP/SHA256 생성 |
| **테스트** | `.\dist\saeot_tests.exe` | **일반 권한** | **50항목** 핵심 기능·회귀 자동 검증 스위트 (x64 · x86) |
| **설치 / 제거** | `.\scripts\install.ps1` / `.\scripts\uninstall.ps1` | **★ 관리자 권한 권장** | WinUI 3/UWP·작업 표시줄까지 적용 + Task Scheduler 등록/삭제 |
| **켜기 / 끄기 / 설정 창** | `saeot_cli on` / `off` / `gui` | 일반 *(전체 UI는 관리자 권장)* | 즉시 활성화/순정 전환 및 Per-Monitor DPI v2 설정 창 열기 |
| **상태 / 앱 진단** | `saeot_cli status` / `diagnose [필터]` | **일반 권한** | 활성·권한·EBDT·CIG·실패 감지 상태 및 앱별 훅(`HOOKED`/`CIG`/`SANDBOX`/`HEADLESS`) 확인 |
| **진단 로그 / 사용자 약관** | `saeot_cli logs [clear]` / `terms` | **일반 권한** | `saeot_errors.jsonl` 쉬운 오류 코드 해설 조회·초기화 및 사용자 약관 전문 확인 |
| **스타일 / 픽셀 / EBDT** | `style` / `pixel` / `hinting` / `subpixel` / `lcdfilter` / `ebdt` | **일반 권한** | 프리셋·픽셀 옵션·EBDT 미러 목록/갱신 실시간 제어 |
| **긴급 복구** | `Ctrl + Alt + Shift + F12` 또는 `.\scripts\restore-native.ps1` | **일반 권한** | 바이너리 없이도 100% Windows 11 순정 상태로 즉시 복원 |

---

## 브라우저 · 앱별 적용 범위

| 브라우저 / 앱 | UI (탭·주소창·메뉴) | 본문 렌더링 | 비고 |
|---|---|---|---|
| **Mozilla Firefox** *(권장)* | **FreeType 직접 적용** | **부모·WebRender GPU FreeType 직접 적용** | 콘텐츠 `Win32kLockdown` 샌드박스는 안전 보호(`SANDBOX (Lock)`) |
| **Chrome · Edge · WebView2** | **FreeType 직접 적용** | **`Avalon.Graphics` 동기화 + `ebdt_cache` 미러** | 커널 CIG(`MicrosoftSignedOnly`) 비우회, 공식 OS 경로로 보정 |
| **Electron · Qt · CEF · MFC · WinUI 3** | **FreeType 직접 적용** | **FreeType 100% 직접 적용** | `QueueUserAPC` 조기 주입, `ScriptTextOut` `fNoGlyphIndex`·`SYMBOL`·다국어 폴백 지원 |
| **Windows 기본 콘솔 (`conhost.exe`)** | **가시 창만 선별 적용** | **가변 `wght` + 셀 맞춤 풀컬러 이모지** | 헤드리스 ConPTY 미주입(`HEADLESS`) 유지 |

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

## 상세 문서 목차

| 문서 | 내용 |
|---|---|
| [01-architecture.md](docs/01-architecture.md) | 시스템 아키텍처, 런타임 시퀀스(Mermaid) 및 모듈 구성표 |
| [02-macos-rendering-spec.md](docs/02-macos-rendering-spec.md) | 6단계 macOS 렌더링 파이프라인, 심볼·다국어 글리프 해석 흐름 및 프리셋표 |
| [03-windows-font-apis.md](docs/03-windows-font-apis.md) | GDI·Uniscribe·DirectWrite·D2D·GDI+ 후킹 맵 및 Chrome/Edge CIG 이중 보정 흐름 |
| [04-safety-and-recovery.md](docs/04-safety-and-recovery.md) | 7단계 안전 장치 흐름도, 제외 프로세스 및 4가지 순정 복구 경로 |
| [05-build-and-deployment.md](docs/05-build-and-deployment.md) | 빌드·배포 파이프라인, 권한·CLI 레퍼런스, 브라우저 가이드 및 트러블슈팅 |
| [06-changelog-and-worklog.md](docs/06-changelog-and-worklog.md) | 버전별 전체 개발·버그 수정 이력 및 자동화 검증 결과 |
| [07-color-emoji-rendering.md](docs/07-color-emoji-rendering.md) | 4대 컬러 이모지 포맷, `conhost.exe` 및 레거시 Win32 타이틀바 오버레이 명세 |
| [lang/README.md](lang/README.md) | 다국어 언어팩 추가 및 번역 가이드 |

---

## 라이선스 및 오픈소스 고지

| 구성요소 | 라이선스 | 비고 |
|---|---|---|
| **새옷 (`saeot`) & ARM64 인라인 훅** | [MIT License](LICENSE) | 자체 구현, 외부 의존성 0개 |
| **FreeType 2.13.3** | The FreeType Project License (FTL) | Portions © 2024 The FreeType Project — [THIRD_PARTY_LICENSES.txt](THIRD_PARTY_LICENSES.txt) |
| **MinHook v1.3.4 & HDE 32/64** | BSD 2-Clause License | x86/x64 빌드 정적 링크 |
