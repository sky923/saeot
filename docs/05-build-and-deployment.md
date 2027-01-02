# 빌드, 배포 및 운영 가이드 (Build & Deployment)

## 1. 빌드 · 검증 · 배포 파이프라인

```mermaid
flowchart LR
    SRC["소스 코드\n(C++20 · FreeType · MinHook)"] --> BUILD["scripts/build.ps1\nCMake + Ninja + MSVC /MT\nx64 · x86 · ARM64"]
    BUILD --> ACL["핫스왑 복사 + 자동 ACL\nS-1-15-2-1 (AppContainer)\nS-1-15-2-2 (LPAC)"]
    ACL --> TEST["saeot_tests.exe\n288항목 검증 스위트\n(일반 권한 · x64 · x86)"]
    TEST -->|"시스템 설치"| INST["saeot-*-setup.exe (UAC)\n약관 동의 · 경로 지정 · /S\nsaeot_cli install 연동"]
    TEST -->|"master → release (vX.Y.Z)\ndevelop → beta (vX.Y.Z-beta.N)"| CI["GitHub Actions\nx64/x86/ARM64 *-setup.exe + ZIP + SHA256SUMS\nGitHub Release + Pages 자동 배포"]
```

---

## 2. 빌드 요구 사항 및 산출물 (`dist\`)

| 항목 | 사양 |
|---|---|
| **OS / SDK** | Windows 10/11 · Windows SDK `10.0.22621.0+` (검증: `10.0.26100.0`) |
| **툴체인** | Visual Studio 2022 / 18 (MSVC v14.3+ x64/x86/ARM64), CMake 3.20+, Ninja |
| **내장 서드파티** | `FreeType 2.13.3` (정적, 외부 zlib/png/harfbuzz 제외), `MinHook 1.3.4` (정적) |

```powershell
# 전체 아키텍처 빌드 [일반 권한]
pwsh -NoProfile -ExecutionPolicy Bypass -File .\scripts\build.ps1 -Config Release -Arch all -Package
```

| 산출물 | 아키텍처 | 역할 |
|---|---|---|
| `saeot_hook64.dll` / `32.dll` / `arm64.dll` | x64 / x86 / ARM64 | 외부 DLL 0개 폰트·이모지·심볼·다국어·타이틀바 훅 |
| `saeot_svc.exe` | x64 / ARM64 / x86 | 이벤트 기반 인젝터 데몬 (유휴 CPU 0.00%) |
| `saeot_helper32.exe` | x86 | 32비트 WoW64 GUI 보조 인젝터 |
| `saeot_tray.exe` | x64 | WinUI 3 설정 창·미리보기·NFD 클립보드 감시·성능 모니터·진단·업데이트·트레이(`옷` 상태+붉은 `!` 오류 배지)·`Ctrl+Alt+Shift+F12` |
| `saeot_setup.exe` | x64 / x86 / ARM64 | UAC 자체 압축 해제(LZMS) 설치·제거 패키지 (설치·업데이트 후 재시작 권장 대화상자) |
| `saeot_cli.exe` | x64 | `status`, `nfd-render`, `nfd-clipboard`, `fontsub`, `system`, `macinput`, `channel`/`update`/`upgrade`, `install`/`uninstall` |
| `saeot_tests.exe` | x64 / x86 | **288항목** 자동화 검증 스위트 (일반 권한 실행) |

---

## 3. 권한 및 트레이 아이콘 상태

| 작업 | 권한 | 이유 |
|---|---|---|
| `scripts\build.ps1`, `saeot_tests.exe` | **일반 권한** | 빌드·패키징·테스트에 승격 불필요 |
| `saeot-*-setup.exe` | **관리자 (UAC)** | `C:\Program Files\saeot` 설치, AppContainer/LPAC ACL, 설치 메타·`PATH`·자동 시작 등록 |
| `saeot_cli install` / `uninstall` | **관리자 권장** | `Global\` IPC v2, WinUI 3/UWP, Task Scheduler `/RL HIGHEST` 등록·제거 |

| 트레이 아이콘 | 상태 | 설명 |
|---|---|---|
| **초선명 단색 (`옷`)** | `● 활성` | 다크 작업표시줄 순백 / 라이트 순흑 — 엔진 동작 중 |
| **초선명 단색 (`옷`) + 붉은 `!`** | `● 활성 (오류)` | 선명한 활성 아이콘 유지 + 미확인 오류 표시 (`진단 · 로그` 열람 시 해제) |
| **ClearType RGB 색번짐 (`옷`)** | `○ 비활성` | Windows 기본 폰트로 일시 전환 |
| **ClearType + 앰버 `!`** | `⚠ 중지됨` | 백그라운드 엔진 미실행 또는 긴급 중지 |

---

## 4. 설치 옵션 및 CLI 명령어

| 작업 | 명령어 | 설명 |
|---|---|---|
| **대화형 설치** | `saeot-v2.19.0-win11-x64-setup.exe` | UAC → 약관 동의 → 경로 선택(기본 `C:\Program Files\saeot`) → 자동 시작 |
| **조용한 설치** | `saeot-v2.19.0-win11-x64-setup.exe /S [/DIR="D:\Apps\saeot"]` | 무인 설치(약관 표시·자동 동의) |
| **통합 상태 조회** | `saeot_cli status [--brief \| --font "<폰트명>"]` | 엔진·파이프라인·NFD→NFC·폰트 교체·순환·셸 아이콘·macOS 키 입력·진단 리포트 및 개별 폰트 추적 |
| **NFD → NFC 표시 · 클립보드** | `saeot_cli nfd-render <nfc\|off>` · `nfd-clipboard <notify\|auto\|off>` | 원본 비변경 NFC 렌더링(기본 `nfc`) 및 클립보드 NFD 알림/자동 변환(기본 `notify`, 파일 복사 제외) |
| **폰트 교체** | 설정 **폰트 교체** 3탭 / `saeot_cli fontsub` | 1순위 폰트군 > 2순위 윈도우 UI(크기 포함) > 3순위 공통 스타일, 누락 영역 보완, 순환 차단 |
| **시스템 디자인 설정 (셸 아이콘)** | 설정 **시스템 디자인 설정** / `saeot_cli system` | 크기별 바로가기 화살표·UAC 방패 아이콘 숨김/교체 및 탐색기 캐시 초기화 |
| **macOS 키 입력 *(실험적)*** | 설정 **macOS 키 입력 지원** 3탭 / `saeot_cli macinput` | 특수문자 94종(데드키 1타·Google Docs PNG 기본 꺼짐) · 서브워드 이동/삭제 · 호환성 예외 통합 관리. 비활성·게임 시 `WH_KEYBOARD_LL` 해제 |
| **업데이트 채널** | `saeot_cli channel <release\|beta>` · `update` · `upgrade` | `release`(안정 버전 전용) / `beta`(전 채널 최고 버전), SHA-256 검증 |
| **UI 테마 / 크로미움 보강** | `saeot_cli theme <auto\|light\|dark>` · `chromium-boost <off\|hanja\|all>` | UI 다크/라이트 전환, 크로미움 기본(`off`)/한자(`hanja`)/전역(`all`) 선택 |
| **패키지 제거** | `saeot_setup.exe /UNINSTALL [/DELETE-SETTINGS \| /KEEP-SETTINGS \| /S]` | 대화형 `.ini` 삭제 선택, 플래그로 질문 생략 |
| **CLI 설치 · 제거** | `saeot_cli install` · `uninstall [--delete-settings \| --keep-settings]` | 자동 시작 등록·제거 및 순정 복원 |
| **수동 제거** | [수동 완전 제거 가이드](04-safety-and-recovery.md#manual-uninstall) | 언인스톨러 없이 작업 스케줄러·레지스트리 복원 및 파일 삭제 |

---

## 5. 브라우저 · 앱별 적용 범위

| 유형 | UI | 본문 | 비고 |
|---|---|---|---|
| **Mozilla Firefox** *(권장)* | **FreeType 직접 적용** *(부모 · WebRender)* | **부모·WebRender GPU 직접 적용** | `Win32kLockdown`·`CIG+ACG` 보호(`SANDBOX (Lock)`) |
| **Chrome · Edge · WebView2** | **네이티브 UI만 FreeType 직접 적용** *(WebUI·WebView2는 CIG OS 보정)* | **`Avalon.Graphics` + `unhint_cache`/`ebdt_cache` 미러 (+ 한자 보강)** | CIG(`MicrosoftSignedOnly`) 비우회 · GPU/유틸리티 미주입; 기존 탭은 재시작 시 반영 |
| **Windows 11 최신 앱 (WinUI 2 · 3)** | **비-CIG 앱 FreeType 직접 적용** *(서명 잠금 앱은 OS 보정)* | **DirectWrite(`dwrite`·`DWriteCore`) FreeType + Direct2D 그레이스케일·컬러 이모지** | AppContainer ACL 자동 설정 · 서명 잠금 스토어 앱·WebView2는 OS 보정 |
| **Electron · Qt · CEF · MFC · Win32** | **GDI·DirectWrite 기반 UI FreeType 직접 적용** *(자체 래스터라이저·CIG/ACG 제외)* | **DirectWrite·GDI·GDI+·`GetGlyphOutline` 직접 적용** | 조기 APC 주입, CEF/GPU 오버레이는 안전 폰트 전용 모드, `SYMBOL_CHARSET`·다국어 폴백 |
| **Windows 콘솔 (`conhost.exe`)** | **가시 창만 FreeType 직접 적용** *(타이틀바 포함 · ConPTY 제외)* | **GDI·Uniscribe 가변 `wght` + 셀 맞춤 컬러 이모지 · `Raster Fonts`** | 헤드리스 ConPTY 제외(`HEADLESS`) |

> 커널 `MicrosoftSignedOnly`(CIG)는 일반 코드 서명으로 통과할 수 없는 보안 경계입니다. `saeot`는 CIG를 우회하지 않고 `Avalon.Graphics`와 미러로 보정하며, 웹 본문 직접 FreeType이 필요하면 **Firefox**를 권장합니다.

---

## 6. 트러블슈팅

| 증상 | 조치 |
|---|---|
| **Chrome·Edge 설정 미반영** | 시작 부스트 포함 `chrome.exe`/`msedge.exe` 완전 종료 후 재실행 |
| **업데이트 후 기존 앱 미반영** | 업그레이드 후 안내되는 재시작 필요 앱 재실행(잠긴 DLL은 `.old.*` 핫스왑) |
| **특정 앱 이상** | 설정 **렌더링·미리보기 → 호환성** 탭에서 예외 추가(토글·코멘트 지원, `saeot.ini` `[ExcludeProcesses]` 저장) |
| **오류 확인** | 설정 **진단 · 로그 → 로그**에서 해설·원클릭 예외 추가 확인 (`%ProgramData%\saeot\logs\saeot_errors.jsonl`) |
| **즉시 복구 / 수동 제거** | `Ctrl + Alt + Shift + F12`, `saeot_cli uninstall`, 또는 [수동 제거 가이드](04-safety-and-recovery.md#manual-uninstall) |

---

*Copyright © 2026-2027 sky923 (새옷 · saeot) · MIT License*
