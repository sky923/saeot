# 빌드, 배포 및 운영 가이드 (Build & Deployment)

## 1. 빌드 · 검증 · 배포 파이프라인

```mermaid
flowchart LR
    SRC["소스 코드\n(C++20 · FreeType · MinHook)"] --> BUILD["scripts/build.ps1\nCMake + Ninja + MSVC /MT\nx64 · x86 · ARM64"]
    BUILD --> ACL["핫스왑 복사 + 자동 ACL\nS-1-15-2-1 (AppContainer)\nS-1-15-2-2 (LPAC)"]
    ACL --> TEST["saeot_tests.exe\n50항목 핵심 검증 스위트\n(x64 · x86)"]
    TEST -->|"로컬 사용"| INST["scripts/install.ps1\n레지스트리 백업 · Task Scheduler\nsaeot_svc + saeot_tray 실행"]
    TEST -->|"v* 태그 푸시"| CI["GitHub Actions\nx64/x86/ARM64 ZIP + SHA256SUMS\nGitHub Release + Pages 자동 배포"]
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
| `saeot_tray.exe` | x64 | 임베드 `saeot.ico`·`VERSIONINFO`·`AppUserModelID`(`새옷 (saeot)` 알림), 한국어 `옷` 배지, 자체 렌더링(`ApplyToTray`) 옵션, 설정·미리보기·EBDT/진단 검사 창, `Ctrl+Alt+Shift+F12` |
| `saeot_cli.exe` | x64 | CLI 제어, 앱 진단(`diagnose`), 오류 로그 해설(`logs`), 약관(`terms`) |
| `saeot_tests.exe` | x64 / x86 | **50항목** 핵심 기능·회귀 자동화 검증 스위트 |

---

## 3. 권한 가이드 및 트레이 배지 상태

| 작업 | 권장 권한 | 이유 |
|---|---|---|
| `scripts\build.ps1`, `saeot_tests.exe` | **일반 권한** | 컴파일·테스트는 관리자 권한 불필요 |
| `scripts\install.ps1` / `saeot_cli install` | **★ 관리자 권한 권장** | `Global\` IPC v2 생성(WinUI 3/UWP 필수), 작업 표시줄·탐색기·고권한 앱 적용, Task Scheduler `/RL HIGHEST` 등록 |
| `on` / `off` / `status` / `diagnose` / `logs` / `terms` / `gui` | **일반 권한** | 일상 제어·진단·로그 해설·약관 조회 (`on` 전체 UI는 관리자 권장) |
| `stop` / `uninstall` | **★ 관리자 권한 권장** | 관리자 실행 데몬 및 최고 권한 스케줄러 항목 완전 정리 |

| 트레이 배지 | 상태 | 설명 |
|---|---|---|
| **초록 배지 (`옷`)** | `● 활성` | macOS 폰트 및 컬러 이모지 적용 중 |
| **회색 배지 (`옷`)** | `○ 비활성` | Windows 기본 폰트로 일시 전환 (엔진 대기) |
| **주황 배지 (`!`)** | `⚠ 중지됨` | 백그라운드 엔진 미실행 또는 긴급 중지 상태 |

---

## 4. CLI 명령어 레퍼런스

| 카테고리 | 명령어 | 설명 |
|---|---|---|
| **전원 · 설치** | `saeot_cli on` / `off` / `stop` / `install` / `uninstall` | 활성화, 즉시 순정 전환, 완전 중지, 자동 시작 등록/제거 |
| **상태 · 진단** | `saeot_cli status` / `diagnose [필터]` | 활성·권한·CIG·EBDT·실패 감지 요약 / 앱별 엔진·훅(`HOOKED`/`CIG`/`SANDBOX`/`HEADLESS`) 진단 |
| **로그 · 약관** | `saeot_cli logs [clear]` / `terms` | 오류 전용 로그(`saeot_errors.jsonl`) 쉬운 코드 해설 조회·초기화 / 실험적 버전 약관 전문 |
| **스타일 · 픽셀** | `style sequoia\|light\|strong\|classic`<br>`pixel grayscale\|rgb\|bgr\|aliased` · `hinting` · `subpixel` · `lcdfilter` | 프리셋 및 픽셀/힌팅/서브픽셀/LCD 필터 실시간 전환 |
| **EBDT 미러** | `ebdt on\|off\|list\|cache\|refresh` | 내장 비트맵 무시 토글, 폰트별 미러 상태 조회, 전체 캐싱 및 재생성 |
| **기타** | `gui` / `lang auto\|ko\|en` / `reset` | 설정 창 열기, 언어 전환, 폰트 설정 기본값 복원 |

---

## 5. Windows 브라우저 · 앱별 적용 범위

| 브라우저 / 앱 유형 | UI (탭·주소창·메뉴) | 본문 렌더링 방식 | 비고 |
|---|---|---|---|
| **Mozilla Firefox** *(권장)* | **FreeType 직접 적용** | **부모·WebRender GPU FreeType 직접 적용** | 콘텐츠 `Win32kLockdown` 샌드박스는 안전 보호(`SANDBOX (Lock)`) |
| **Chrome · Edge · WebView2** | **FreeType 직접 적용** | **`Avalon.Graphics` 감마·대비 동기화 + `ebdt_cache` 미러** | 커널 CIG(`MicrosoftSignedOnly`) 비우회, 공식 OS 경로로 보정 *(기존 탭은 재시작 시 반영)* |
| **Electron · Qt · CEF · MFC · WinUI 3** | **FreeType 직접 적용** | **FreeType 100% 직접 적용** | `QueueUserAPC` 조기 주입, `ScriptTextOut` `fNoGlyphIndex`·`SYMBOL_CHARSET`·다국어 폴백 지원 |
| **Windows 기본 콘솔 (`conhost.exe`)** | **가시 창만 선별 적용** | **가변 `wght` + 고정폭 셀 맞춤 풀컬러 이모지** | 헤드리스 ConPTY는 미주입(`HEADLESS`) 유지 |

> **왜 Chrome·Edge 웹 렌더러는 CIG를 우회하지 않나요?**  
> 커널의 `MicrosoftSignedOnly` 정책은 일반 EV 코드 서명·Store(MSIX)·WHQL 서명으로 통과할 수 없는 OS 보안 경계입니다. `saeot`는 보안을 침해하지 않고 `Avalon.Graphics` 및 `DWriteFontProxy` EBDT 미러 공식 경로로 보정하며, 웹 본문까지 100% FreeType이 필요하면 **Firefox** 사용을 권장합니다.

---

## 6. 트러블슈팅 요약

| 증상 | 확인 / 해결 방법 |
|---|---|
| **Chrome·Edge 설정 변경 미반영** | Edge 시작 부스트(Startup Boost) 포함 모든 `chrome.exe`/`msedge.exe` 백그라운드 프로세스 종료 후 재실행 |
| **업데이트 후 기존 실행 앱 미반영** | `build.ps1`은 안전 핫스왑(`*.old.*`)을 수행하므로 기존 실행 중이던 앱을 재시작하면 최신 DLL이 로드됨 |
| **특정 앱 텍스트 이상 또는 제외 필요** | `%ProgramData%\saeot\saeot.ini` `[ExcludeProcesses]`에 `app.exe=1` 추가 |
| **오류 원인 확인 및 로그 정리** | 설정 창 **[진단 로그 확인...]** 또는 `saeot_cli logs`에서 쉬운 해설 확인 (`%ProgramData%\saeot\logs\saeot_errors.jsonl`), 초기화는 `saeot_cli logs clear` |
| **즉시 Windows 순정 복구** | `Ctrl + Alt + Shift + F12`, `saeot_cli stop`, 부팅 시 `Left Ctrl + Left Shift`, 또는 `scripts\restore-native.ps1` |
