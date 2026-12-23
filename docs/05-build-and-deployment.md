# 빌드, 배포 및 운영 가이드 (Build & Deployment)

## 1. 빌드 · 검증 · 배포 파이프라인

```mermaid
flowchart LR
    SRC["소스 코드\n(C++20 · FreeType · MinHook)"] --> BUILD["scripts/build.ps1\nCMake + Ninja + MSVC /MT\nx64 · x86 · ARM64"]
    BUILD --> ACL["핫스왑 복사 + 자동 ACL\nS-1-15-2-1 (AppContainer)\nS-1-15-2-2 (LPAC)"]
    ACL --> TEST["saeot_tests.exe\n163항목 핵심 검증 스위트\n(x64 · x86)"]
    TEST -->|"시스템 설치"| INST["saeot-*-setup.exe (UAC 관리자)\n약관 동의 · 경로 지정 · /S 조용한 설치\nsaeot_cli install 연동"]
    TEST -->|"master → release (vX.Y.Z)\ndevelop → beta (vX.Y.Z-beta.N)"| CI["GitHub Actions\nx64/x86/ARM64 *-setup.exe + ZIP + SHA256SUMS\n채널별 GitHub Release + Pages 자동 배포"]
```

---

## 2. 빌드 요구 사항 및 산출물 (`dist\`)

| 항목 | 요구 사양 |
|---|---|
| **OS / SDK** | Windows 11 · Windows SDK `10.0.22621.0+` (검증: `10.0.26100.0`) |
| **툴체인** | Visual Studio 2022 / 18 (MSVC v14.3+ x64/x86/ARM64), CMake 3.20+, Ninja |
| **내장 서드파티** | `FreeType 2.13.3` (정적, 외부 zlib/png/harfbuzz 제거), `MinHook 1.3.4` (정적) |

```powershell
# 원클릭 전체 아키텍처 빌드 (일반 사용자 권한)
pwsh -NoProfile -ExecutionPolicy Bypass -File .\scripts\build.ps1 -Config Release -Arch all -Package
```

| 산출물 | 아키텍처 | 역할 |
|---|---|---|
| `saeot_hook64.dll` / `32.dll` / `arm64.dll` | x64 / x86 / ARM64 | 외부 의존성 0개의 폰트·이모지·심볼·다국어·타이틀바 훅 DLL |
| `saeot_svc.exe` | x64 (또는 ARM64/x86) | 이벤트 기반 초경량 일반화 인젝터 데몬 (유휴 CPU 0.00%) |
| `saeot_helper32.exe` | x86 | 32비트 WoW64 GUI 앱 온디맨드 보조 인젝터 |
| `saeot_tray.exe` | x64 | 옵시디언 글래스 스플릿 `saeot.ico`·`VERSIONINFO`·`AppUserModelID`(`새옷 (saeot)` 알림), 무배경 순정 정자체 `옷` 트레이 아이콘(활성 초선명 ↔ 비활성 ClearType RGB 색번짐 ↔ 중지 앰버 `!`), 자체 렌더링(`ApplyToTray`), 설정·미리보기·EBDT/진단 검사 창, `Ctrl+Alt+Shift+F12` |
| `saeot_setup.exe` | x64 / x86 / ARM64 | UAC 관리자 자체 압축 해제(LZMS) 설치·제거 패키지 (약관 동의 페이지 · 조용한 설치 `/S` 시 자동 동의+표시 · 경로 지정 `/DIR`) |
| `saeot_cli.exe` | x64 | `status [--brief\|--font <폰트>]` 통합 폰트 렌더링·입력 상태 리포트, `fontsub` 3단계 폰트 교체/누락 영역/순환 검사, **`macinput` (실험적: 특수문자·서브워드 제어)**, `install`/`uninstall` 자동 시작 등록·제거 및 순정 복원 |
| `saeot_tests.exe` | x64 / x86 | **163항목** 핵심 기능·회귀 자동화 검증 스위트 |

---

## 3. 권한 가이드 및 트레이 배지 상태

| 작업 | 권장 권한 | 이유 |
|---|---|---|
| `scripts\build.ps1`, `saeot_tests.exe` | **일반 권한** | 컴파일·패키징(`*-setup.exe`)·테스트는 관리자 권한 불필요 |
| `saeot-*-setup.exe` | **★ 관리자 권한 (UAC 자동 요청)** | 기본 `C:\Program Files\saeot`(또는 `/DIR`) 설치, AppContainer/LPAC ACL, `HKLM\SOFTWARE\saeot` 공식 설치 등록, `PATH`·시작 메뉴·자동 시작 등록 |
| `saeot_cli install` / `saeot_cli uninstall` | **★ 관리자 권한 권장** | `Global\` IPC v2·작업 표시줄·WinUI 3/UWP 적용 및 Task Scheduler `/RL HIGHEST` 등록·완전 제거 |

| 트레이 아이콘 | 상태 | 설명 |
|---|---|---|
| **초선명 단색 (`옷`)** | `● 활성` | 다크 작업표시줄 순백(`#FFFFFF`) · 라이트 작업표시줄 순흑(`#141414`) 무배경 단선 — macOS 폰트·컬러 이모지 적용 중 |
| **ClearType RGB 색번짐 (`옷`)** | `○ 비활성` | 실제 RGB LCD 극성(다크=좌 시안/우 주황 · 라이트=좌 주황/우 시안, 수평선 번짐 0) — Windows 기본 폰트로 일시 전환 |
| **ClearType + 우하단 앰버 `!`** | `⚠ 중지됨` | Windows Security 스타일 소형 앰버(`#F59E0B`) `!` 배지 — 백그라운드 엔진 미실행 또는 긴급 중지 상태 |

---

## 4. 설치 패키지 옵션 및 `saeot_cli` 설치 · 제거

| 방식 | 명령어 | 설명 |
|---|---|---|
| **대화형 관리자 설치** | `saeot-v2.3.3-win11-x64-setup.exe` | UAC 관리자 승격 → **사용자 약관 동의** → 설치 위치 선택(기본 `C:\Program Files\saeot`) → 설치 및 자동 시작 (Windows 10 1809+/22H2 · Windows 11 지원) |
| **조용한 설치 (약관 자동 동의 + 표시)** | `saeot-v2.3.3-win11-x64-setup.exe /S` | 클릭 없이 자동 설치 진행하며 사용자 약관 및 자동 동의 상태를 화면에 표시 |
| **설치 경로 지정** | `saeot-v2.3.3-win11-x64-setup.exe /S /DIR="D:\Apps\saeot"` | 지정 폴더에 설치하고 공식 설치 경로(`HKLM\SOFTWARE\saeot`) 등록 |
| **종합 폰트 렌더링 상태 확인 (`status`)** | `saeot_cli status` · `--brief` · `--font "<폰트명>"` | 엔진·권한·설치 / 파이프라인·광학·ClearType·Avalon·레거시 리부트 대기 / EBDT·무힌팅 미러·플랫폼 심볼 / 3단계 폰트 교체·누락 영역·무한 순환 검사 / 세션 앱 후킹 분포·글리프 통계 / **macOS 키 입력 지원(실험적)** / 진단 로그 통합 리포트 및 개별 폰트 실시간 치환·영역 추적 |
| **폰트 교체 (Font Substitution)** | 설정 창 **폰트 교체** 크롬 연결형 3탭 / `saeot_cli fontsub` (`rules`, `fallback`, `region`, `regions`) | 3단계 우선순위(**1순위 폰트군 별 규칙 > 2순위 윈도우 UI 시스템 폰트 > 3순위 공통 스타일 대표 폰트**), 탭별 독립 활성화 체크박스, 규칙별 시스템 기본 폰트 폴백(기본 ON), 누락 문자 영역별 지원 폰트 자동완성 보완 지정, **무한 순환 자동 경고 및 렌더링 시 차단** (`%ProgramData%\saeot\font_sub.ini` UTF-8) |
| **macOS 키 입력 지원 *(실험적 기능)*** | 설정 창 **macOS 키 입력 지원** 2탭 / 트레이 토글 / `saeot_cli macinput [status\|chars\|subword]` | ① **macOS Option(`⌥`)/Option+Shift(`⌥+⇧`) 94종 특수문자 단축키**(한/영 무관 물리 스캔코드 · 데드키 5종 1타 즉시 출력 · 항목별 비활성화 시 원본 유지 · 예외 앱 관리) 및 ② **macOS식 서브워드(`CamelCase`+기호) 커서 이동·삭제**(`←/→/Backspace/Delete` · 기본 꺼짐 · UIA 불가 시 `Ctrl+←/→/BS/Del` 폴백 또는 원본 입력 수용 · 예외 앱 관리). 한국어 103/106키 `왼쪽 Alt` / 표준 키보드 `양쪽 Alt` 자동 감지, 트리거 홀드 연속 입력 지원, 비활성·안티치트 시 `WH_KEYBOARD_LL` 즉시 완전 해제 (`%LOCALAPPDATA%\saeot\mac_input.ini` UTF-8) |
| **업데이트 채널 & 자동 업그레이드** | 설정 창 **업데이트 채널** / `saeot_cli channel <release\|beta>` · `update` · `upgrade` | `release`(기본: `master` 안정 버전만 업데이트) / `beta`(`release`+`beta` 중 최고 SemVer 리비전 업데이트). 트레이 메뉴는 실제 업데이트 존재 시에만 표시, 설정 창 오픈·CLI 실행 시 현재 채널의 업데이트 자동 안내 |
| **UI 다크모드 · 테마 설정** | 설정 창 **UI 테마** / `saeot_cli theme <auto\|light\|dark>` | 환경설정 패널·서브 다이얼로그·트레이 메뉴 시스템 다크모드 자동 추적(`auto`/`system`) 또는 `light`·`dark` 즉시 전환 |
| **크로미움 보강 모드** | 설정 창 **크로미움 보강** / `saeot_cli chromium-boost <off\|hanja\|all>` | `off`(기본: 라이트/다크 균형 + 순수 무힌팅 미러), `hanja`(한자 글리프만 광학 획 보강, 한글·가나·영문 순정 균형), `all`(전역 감마/대비 보강) 선택 |
| **시스템 패키지 제거 (대화형)** | `saeot_setup.exe /UNINSTALL` *(또는 Windows 설정 → 앱 제거)* | 확인 화면에서 **사용자 설정·로그(`saeot.ini`, `font_sub.ini`, `mac_input.ini`, `logs`) 동시 삭제 여부**를 선택 후 엔진·작업·캐시·레지스트리(`AppUserModelId` 포함)·`saeot_setup.exe`·설치 폴더까지 잔여물 없이 정리 |
| **시스템 패키지 제거 (질문 생략 · 자동화)** | `saeot_setup.exe /UNINSTALL /DELETE-SETTINGS` · `/KEEP-SETTINGS` *(또는 `/S` 병용)* | `/DELETE-SETTINGS`(`/PURGE`) 또는 `/KEEP-SETTINGS`(`/KEEP-DATA`) 지정 시 확인 질문 단계를 건너뛰고 즉시 선택한 정책대로 제거 수행 (`/S` 기본은 설정 포함 전체 삭제) |
| **CLI 자동 시작 설치** | `saeot_cli install` | Task Scheduler(`/RL HIGHEST`) 자동 시작 등록 및 엔진·트레이 시작 |
| **CLI 완전 제거 · 순정 복구** | `saeot_cli uninstall` *(`--delete-settings` \| `--keep-settings` \| `-y`)* | 자동 시작 해제, 프로세스 중지, Windows 순정 폰트 복원 및 캐시·데이터 정리(플래그 지정 시 설정 삭제 질문 생략) |
| **언인스톨러 없이 수동 제거** | [수동 완전 제거 가이드 (설치 · 직접 빌드 공통)](04-safety-and-recovery.md#5-언인스톨러-없이-수동으로-완전-제거하는-방법-설치-패키지--직접-빌드-등록-공통) | 언인스톨러·`saeot_cli` 없이 태스크 스케줄러·레지스트리 원본 복원 및 설치 폴더·빌드 산출물(`build/`·`dist/`)·소스코드 완전 삭제 |

---

## 5. Windows 브라우저 · 앱별 적용 범위

| 브라우저 / 앱 유형 | UI (탭·주소창·메뉴) | 본문 렌더링 방식 | 비고 |
|---|---|---|---|
| **Mozilla Firefox** *(권장)* | **FreeType 직접 적용** | **부모·WebRender GPU FreeType 직접 적용** | 콘텐츠 `Win32kLockdown` 샌드박스는 안전 보호(`SANDBOX (Lock)`) |
| **Chrome · Edge · WebView2** | **FreeType 직접 적용** | **라이트/다크 균형 `Avalon.Graphics` + `unhint_cache`/`ebdt_cache` 미러 + 선택적 한자 전용 `glyf` 보강 (`chromium-boost`)** | 커널 CIG(`MicrosoftSignedOnly`) 비우회, `off`(기본) 균형 유지 및 `hanja` 선택 시 한자만 선명 보강 *(기존 탭은 재시작 시 반영)* |
| **Electron · Qt · CEF · MFC · WinUI 3** | **FreeType 직접 적용** | **FreeType 100% 직접 적용** | `QueueUserAPC` 조기 주입, `ScriptTextOut` `fNoGlyphIndex`·`SYMBOL_CHARSET`·다국어 폴백 지원 |
| **Windows 기본 콘솔 (`conhost.exe`)** | **가시 창만 선별 적용** | **가변 `wght` + 고정폭 셀 맞춤 풀컬러 이모지** | 헤드리스 ConPTY는 미주입(`HEADLESS`) 유지 |

> **왜 Chrome·Edge 웹 렌더러는 CIG를 우회하지 않나요?**  
> 커널의 `MicrosoftSignedOnly` 정책은 일반 EV 코드 서명·Store(MSIX)·WHQL 서명으로 통과할 수 없는 OS 보안 경계입니다. `saeot`는 보안을 침해하지 않고 `Avalon.Graphics` 및 `DWriteFontProxy` EBDT 미러 공식 경로로 보정하며, 웹 본문까지 100% FreeType이 필요하면 **Firefox** 사용을 권장합니다.

---

## 6. 트러블슈팅 요약

| 증상 | 확인 / 해결 방법 |
|---|---|
| **Chrome·Edge 설정 변경 미반영** | Edge 시작 부스트(Startup Boost) 포함 모든 `chrome.exe`/`msedge.exe` 백그라운드 프로세스 종료 후 재실행 |
| **업데이트 후 기존 실행 앱 미반영** | 업그레이드 완료 직후 표시되는 **재시작 필요 프로세스 목록**의 앱을 재시작하면 최신 훅 DLL이 즉시 적용됨 (`saeot_setup.exe`가 잠긴 DLL을 `.old.*`로 안전 핫스왑) |
| **특정 앱 텍스트 이상 또는 제외 필요** | `%ProgramData%\saeot\saeot.ini` `[ExcludeProcesses]`에 `app.exe=1` 추가 |
| **오류 원인 확인 및 로그 정리** | 설정 창 **[진단 로그...]** 전용 창에서 쉬운 오류 코드 해설 확인 및 초기화 (`%ProgramData%\saeot\logs\saeot_errors.jsonl`) |
| **즉시 Windows 순정 복구 / 수동 제거** | `Ctrl + Alt + Shift + F12`, `saeot_cli uninstall`, Windows 설정 → 앱 제거, 또는 [언인스톨러 없는 수동 완전 제거 가이드 (설치 · 직접 빌드 공통)](04-safety-and-recovery.md#5-언인스톨러-없이-수동으로-완전-제거하는-방법-설치-패키지--직접-빌드-등록-공통) |
