# 빌드, 배포 및 운영 가이드 (Build & Deployment)

## 1. 빌드 요구 사항

- **OS**: Windows 11 (x64)
- **컴파일러**: Visual Studio 2022 / 18 (MSVC v14.3+ — x64 및 x86 타겟 모두 포함)
- **빌드 도구**: CMake 3.20+, Ninja
- **Windows SDK**: 10.0.22621.0 이상 (검증 환경: `10.0.26100.0`)
- **서드파티 의존성** (`third_party/`에 내장):
  - `FreeType 2.13.3` (정적 라이브러리 빌드, 외부 zlib/png/harfbuzz 의존성 제거)
  - `MinHook 1.3.4` (x64/x86 정적 라이브러리 빌드)

---

## 2. 빌드 절차

### 원클릭 x64 + x86 릴리스 빌드 *(일반 사용자 권한으로 실행 가능)*
```powershell
pwsh -NoProfile -ExecutionPolicy Bypass -File C:\Projects\saeot\scripts\build.ps1 -Config Release
```

### 산출물 (`C:\Projects\saeot\dist\`)
| 파일명 | 아키텍처 | 설명 |
|---|---|---|
| `saeot_hook64.dll` | x64 | 64비트 프로세스용 폰트 렌더링·컬러 이모지·레거시 타이틀바 대체 DLL (외부 런타임 의존성 0개) |
| `saeot_hook32.dll` | x86 | 32비트(WoW64) 프로세스용 대체 DLL |
| `saeot_svc.exe` | x64 | `SetWinEventHook` 이벤트 기반 초경량 데몬/GUI 선별 인젝터 (유휴 CPU 0.00%) |
| `saeot_helper32.exe` | x86 | 32비트 GUI 앱 감지 시 온디맨드로 호출되는 보조 인젝터 |
| `saeot_tray.exe` | x64 | `TaskbarCreated` + 로그온 자동 재등록 트레이 아이콘(초록/회색/주황), 상태 배너·호환성 문제 알림 배너·프리뷰 제어 창, 전용 EBDT 미러/진단 로그 검사 창, 사용자 약관, `Ctrl+Alt+Shift+F12` 단축키 관리 |
| `saeot_cli.exe` | x64 | 간결한 명령줄 컨트롤러, 권한/앱 진단, 오류 로그 해설(`logs`), 사용자 약관(`terms`) 및 긴급 복구 도구 |
| `saeot_tests.exe` | x64 | 197항목 자동화 검증 스위트 및 비교 이미지 생성기 |

---

## 3. 설치 및 실행 권한 가이드

### 시스템 시작 시 항상 활성화하도록 등록 *(★ 관리자 권한 PowerShell 권장)*
```powershell
pwsh -NoProfile -ExecutionPolicy Bypass -File C:\Projects\saeot\scripts\install.ps1
```

| 작업 | 권장 권한 | 이유 |
|---|---|---|
| `scripts\build.ps1`, `saeot_tests.exe` | **일반 권한** | 컴파일 및 단위/통합 테스트는 관리자 권한이 필요하지 않음 |
| `scripts\install.ps1` / `saeot_cli install` | **★ 관리자 권한 권장** | `Global\` IPC 생성(WinUI 3/UWP 앱 필수), 작업 표시줄·탐색기·관리자 앱까지 100% 적용, Task Scheduler `/RL HIGHEST` 자동 시작 등록 |
| `saeot_cli on` | 일반 *(전체 UI는 관리자 권장)* | 백그라운드 엔진이 꺼져 있으면 자동 시작 후 활성화 |
| `saeot_cli off` / `status` / `style` / `gui` | **일반 권한** | 즉시 전환, 상태·권한 확인, 스타일 변경, 제어 창 열기 |
| `saeot_cli stop` | 일반 *(관리자 실행 중이면 관리자)* | 실행 중인 엔진/트레이 종료 및 Windows 기본 복원 |
| `scripts\uninstall.ps1` / `saeot_cli uninstall` | **★ 관리자 권한 권장** | 관리자 권한으로 등록된 작업 스케줄러 항목까지 완전 삭제 |
| `scripts\restore-native.ps1` / `Ctrl+Alt+Shift+F12` | **일반 권한** *(작업 삭제 시 관리자)* | 긴급 Windows 11 순정 복원 |

설치 스크립트는 다음 작업을 수행합니다:
1. 현재 권한(관리자/일반)을 진단해 안내 배너를 출력합니다.
2. `icacls`로 `saeot_hook64.dll`과 `saeot_hook32.dll`에 `ALL APPLICATION PACKAGES (S-1-15-2-1)` 및 Chromium LPAC 샌드박스용 `ALL RESTRICTED APPLICATION PACKAGES (S-1-15-2-2)` 읽기/실행 권한을 부여합니다.
3. 현재 사용자의 Windows 순정 ClearType 및 `HKCU\Software\Microsoft\Avalon.Graphics` 설정을 `%LOCALAPPDATA%\saeot\native_registry_backup.ini`(및 `%ProgramData%\saeot\` 미러)에 최초 1회 무손실 백업합니다.
4. 기본 설정 파일 `%ProgramData%\saeot\saeot.ini`를 생성합니다.
5. 관리자 권한이면 Task Scheduler(`saeot\saeotService` `/RL HIGHEST`, `saeot\saeotTray`)에 등록하고 기존 중복 `HKCU\Run` 항목을 정리합니다(일반 권한이면 `HKCU\Run`에 폴백 등록).
6. `saeot_svc.exe --daemon`과 `saeot_tray.exe`를 즉시 시작합니다.

### 트레이 아이콘 및 창 상태 표시
- **초록 배지 (`A`)**: `● 활성` — macOS 폰트 및 컬러 이모지 적용 중
- **회색 배지 (`A`)**: `○ 비활성` — Windows 기본 폰트로 일시 전환(엔진 대기 중)
- **주황 배지 (`!`)**: `⚠ 중지됨` — 백그라운드 엔진 미실행 또는 긴급 중지 상태

---

## 4. 설정 파일 (`%ProgramData%\saeot\saeot.ini`)

```ini
[Rendering]
; Preset: 0=macOS Sequoia, 1=macOS Light, 2=macOS Strong, 3=macOS Classic LCD, 4=Custom
Preset=0
; RenderMode: 0=Grayscale(권장), 1=LCD RGB, 2=Windows Native Bypass, 3=LCD BGR, 4=Aliased 1-bit Mono
RenderMode=0
; HintingMode: 0=None(macOS 무힌팅 권장), 1=Light(수직 정렬), 2=Normal(픽셀 격자 맞춤)
HintingMode=0
; LcdFilterMode: 0=Light(권장), 1=Default(표준), 2=None(원시)
LcdFilterMode=0
StemDarkeningStrength=0.550
Gamma=1.800
DarkTextContrast=1.450
LightTextContrast=1.120
LcdFilterStrength=0.000
SubpixelPhases=4
EnableColorEmoji=1
EnableTitlebarEmoji=1
; IgnoreEmbeddedBitmaps: 1=시스템 폰트의 EBDT/EBLC 내장 비트맵 무시 후 벡터 아웃라인 렌더링(기본 권장), 0=내장 비트맵 스트라이크 사용
IgnoreEmbeddedBitmaps=1

[Hooks]
GDI=1
DirectWrite=1
Direct2D=1
GdiPlus=1
ForceDisableClearType=1
MinPpem=5
MaxPpem=256

[ExcludeProcesses]
; 특정 앱에서 saeot를 비활성화하려면 아래와 같이 추가합니다.
; game_launcher.exe=1
```

---

## 5. CLI 명령어 레퍼런스

```powershell
# 현재 동작 상태, 실행 권한(관리자/일반), 적용 앱 수 확인 [일반 권한]
.\dist\saeot_cli.exe status

# 실행 중 GUI/폰트 앱별 아키텍처·서브시스템·렌더링 엔진·훅 상태 정밀 진단 [일반 권한]
.\dist\saeot_cli.exe diagnose
.\dist\saeot_cli.exe diagnose p4merge
.\dist\saeot_cli.exe diagnose conhost      # 가시 콘솔 창은 HOOKED, 백그라운드 ConPTY는 HEADLESS 표시

# macOS 폰트 켜기 (엔진이 꺼져 있으면 자동 시작) [일반 / 전체 UI는 관리자 권장]
.\dist\saeot_cli.exe on

# 즉시 Windows 기본 폰트로 전환 (엔진 대기) [일반 권한]
.\dist\saeot_cli.exe off

# 스타일 변경 (sequoia | light | strong | classic) [일반 권한]
.\dist\saeot_cli.exe style sequoia

# 필수 픽셀 옵션 변경 [일반 권한]
.\dist\saeot_cli.exe pixel grayscale      # grayscale | rgb | bgr | aliased
.\dist\saeot_cli.exe hinting none         # none | light | normal
.\dist\saeot_cli.exe subpixel 4           # 1 | 2 | 4 | 8
.\dist\saeot_cli.exe lcdfilter light      # light | default | none

# EBDT 내장 비트맵 무시 옵션 및 폰트별 미러 캐시 상태 확인·갱신 [일반 권한]
.\dist\saeot_cli.exe ebdt on              # EBDT 무시 켜기 (폰트별 미러 선택 활성화 · 부드러운 벡터 아웃라인)
.\dist\saeot_cli.exe ebdt off             # EBDT 무시 끄기 (원본 폰트의 내장 비트맵 스트라이크 사용)
.\dist\saeot_cli.exe ebdt list            # 시스템 EBDT 폰트 목록 + 폰트별 미러 유효/선택 상태 인디케이터 출력
.\dist\saeot_cli.exe ebdt cache           # 설치된 모든 EBDT 폰트 미러 캐싱 및 무결성 검증
.\dist\saeot_cli.exe ebdt refresh         # 오래된 고아 미러 정리 + 전체 EBDT 미러 재생성·ACL 재적용·브라우저 캐시 무효화

# 호환성 진단 오류 로그 조회·초기화 및 실험적 버전 사용자 약관 확인 [일반 권한]
.\dist\saeot_cli.exe logs                  # saeot_errors.jsonl 최근 오류 및 쉬운 원인·오류 코드 해설 출력
.\dist\saeot_cli.exe logs clear            # 진단/오류 로그 파일 및 알림 초기화
.\dist\saeot_cli.exe terms                 # 실험적 버전 사용자 약관 전문 출력

# 상태 배너 · 실시간 미리보기 · 설정 창 열기 [일반 권한]
.\dist\saeot_cli.exe gui

# saeot 완전 중지 및 Windows 기본 복구 [일반 / 관리자 실행 중이면 관리자]
.\dist\saeot_cli.exe stop

# 부팅 시 자동 실행 등록 및 시작 [★ 관리자 권한 권장]
.\dist\saeot_cli.exe install

# 자동 실행 해제 및 완전 제거 [★ 관리자 권한 권장]
.\dist\saeot_cli.exe uninstall
```
> 기존 명령 별칭(`enable`, `disable`, `start`, `preset`, `preview`, `emergency-stop`)도 하위 호환을 위해 그대로 지원됩니다.

### `saeot_cli status` 항목 해석 — `Chromium CIG` 표시 안내

Chrome·Edge·WebView2 등 크로미움 계열 브라우저가 실행 중일 때 `saeot_cli status`에 아래와 같은 줄이 표시될 수 있습니다:

```text
  EBDT 무시:      켜짐 (내장 비트맵 무시 · 부드러운 윤곽선 렌더링)
  EBDT 미러:      ● 유효 · 폰트별 미러 선택 활성 (9/9 캐시 검증됨 | Edge/Chrome 선택 12회)
  적용 프로세스:  12개 (서비스 PID 4320 / 트레이 PID 5112)
  Chromium CIG:   8개 렌더러 보호됨 (Avalon.Graphics macOS 감마·대비 자동 동기화)
```

- **`EBDT 미러` 상태 인디케이터**: `saeot`가 설치된 모든 시스템/사용자 EBDT 폰트를 `%ProgramData%\saeot\ebdt_cache\`(원본 `C:\Windows\Fonts` 무수정)에 사전 캐싱·검증해 두며, EBDT 무시가 켜지면 `● 유효 · 폰트별 미러 선택 활성`으로 표시되고 Edge/Chrome 브라우저 프로세스를 통해 CIG 렌더러로 전달된 미러 선택 횟수를 실시간으로 확인할 수 있습니다. 트레이 설정 창에서도 컬러 인디케이터 바 + **`미러 갱신`** / **`폰트별 미러 확인...`** 버튼으로 언제든 재캐싱·검증할 수 있습니다.

- **`Chromium CIG` (Code Integrity Guard)**: 최신 Chrome·Edge는 각 웹페이지 탭을 담당하는 렌더러 프로세스(`--type=renderer`)에 Windows 커널 보안 정책(`MicrosoftSignedOnly`)을 강제합니다. Microsoft 서명이 없는 외부 DLL(`saeot_hook64.dll`)을 강제 주입하면 커널이 차단하며 탭이 `"앗, 이런!" (STATUS_INVALID_IMAGE_HASH)` 오류로 종료될 수 있습니다.
- **`N개 렌더러 보호됨`**: 현재 실행 중인 크로미움 웹페이지/웹뷰 렌더러 중 CIG가 감지된 프로세스 수입니다. `saeot`는 탭 크래시를 막기 위해 해당 프로세스의 DLL 주입을 의도적으로 건너뛰어 안전하게 보호합니다.
- **`Avalon.Graphics macOS 감마·대비 자동 동기화`**: DLL을 직접 넣을 수 없는 CIG 보호 웹페이지 탭에서는 크로미움 자체 엔진(Skia + DirectWrite)이 동작합니다. 최신 Chrome(132+)·Edge는 Windows 레지스트리의 `HKCU\Software\Microsoft\Avalon.Graphics\<DISPLAY*>`(`GammaLevel`, `EnhancedContrastLevel`, `GrayscaleEnhancedContrastLevel`, `ClearTypeLevel`)와 `FontSmoothing` 값을 참조하므로, `saeot`가 선택한 프리셋(`Light` / `Sequoia` / `Strong`)·슬라이더·픽셀 모드에 맞춰 이 값을 자동 동기화하여 macOS에 가까운 굵기와 대비(그레이스케일)로 보정합니다.
- **적용 범위 요약**:
  - **`적용 프로세스`**: 브라우저 UI(탭 바·주소창·메뉴), Electron 앱(VS Code·Discord 등), Firefox 및 일반 Windows 앱 — `saeot` FreeType 엔진이 직접 폰트를 렌더링합니다(무힌팅·광학 스템 다크닝 100% 적용).
  - **`Chromium CIG` 보호 렌더러**: 보안 정책상 FreeType DLL을 직접 주입하지 않고 `Avalon.Graphics` 감마·대비·그레이스케일 동기화로 근사 보정되는 Chrome·Edge 웹페이지 탭입니다(FreeType 자체로 치환되는 것은 아니므로 일반 앱과 미세한 힌팅 차이는 남을 수 있습니다).

---

## 6. Windows 브라우저 선택 및 렌더링 적용 범위 가이드

Windows 11에서는 브라우저별 보안 샌드박스 정책(CIG)에 따라 `saeot`의 적용 방식이 달라집니다. 사용 목적에 맞게 브라우저와 설정을 선택하세요.

### 6.1 브라우저별 `saeot` 적용 범위 비교

| 브라우저 / 앱 유형 | UI (탭 바·주소창·메뉴) | 웹페이지 본문 렌더링 방식 | 비고 |
|---|---|---|---|
| **Mozilla Firefox** *(권장: 100% FreeType)* | **FreeType 100% 직접 적용** | **FreeType 100% 직접 적용** (무힌팅 · 광학 스템 다크닝 · 모든 픽셀/힌팅 옵션 반영) | 렌더러에 `MicrosoftSignedOnly` CIG를 강제하지 않아 웹페이지 본문까지 macOS 렌더링을 그대로 적용 |
| **Google Chrome / Microsoft Edge / WebView2** | **FreeType 직접 적용** *(비-CIG 호스트)* | **`Avalon.Graphics` macOS 감마·대비 동기화 + EBDT 제거 미러 자동 공급** *(Skia + DirectWrite)* | 웹페이지 렌더러(`--type=renderer`)가 Windows 커널 CIG로 보호되어 DLL 미주입 대신 감마·대비 보정 및 `DWriteFontProxy` 미러 리다이렉션으로 EBDT 무시 완벽 적용 *(이미 열려 있던 탭은 브라우저 재시작 시 반영)* |
| **기타 크로미움 계열** *(Brave, Vivaldi, Opera, Whale, Arc 등)* | **FreeType 직접 적용** | **비-CIG 프로세스는 FreeType 직접 적용 / CIG 프로세스는 `Avalon.Graphics` 보정** | 크로미움 버전 및 렌더러 CIG 정책에 따라 자동 판별 |
| **Electron 앱** *(VS Code, Cursor, Discord, Slack, Notion, Obsidian 등)* | **FreeType 100% 직접 적용** | **FreeType 100% 직접 적용** | 대부분 렌더러 CIG를 강제하지 않으므로 웹 뷰 본문까지 직접 적용 |
| **Qt · QtWebEngine · CEF 앱** *(P4V, OBS, Wireshark, VirtualBox, VLC, Qt Creator 등)* | **FreeType 100% 직접 적용** | **FreeType 100% 직접 적용** | `GetGlyphOutlineW/A`·`GM_ADVANCED` `XFORM`·전이 `dwrite.dll` 후킹 및 `QtWebEngineProcess.exe`/`jcef_helper.exe` 자식 자동 탐지 *(단, `-platform windows:fontengine=freetype` 등 자체 내장 래스터라이저 강제 시 제외)* |
| **Windows 기본 콘솔 (`conhost.exe` · `cmd` / `pwsh`)** | **FreeType + 풀컬러 이모지 직접 적용** | **가시 `ConsoleWindowClass`만 선별 적용** | `EnumThreadWindows` 스레드 창 탐지로 PID 스푸핑 우회(헤드리스 ConPTY 미주입 유지), 가변 폰트 `wght`·고정폭 셀 맞춤 `COLRv1`/`sbix` 풀컬러 이모지·타이틀바 오버레이 지원 |

### 6.2 왜 "Microsoft 서명 DLL"로 Chrome·Edge CIG를 통과할 수 없나요?

Chrome·Edge 렌더러에 걸린 `MicrosoftSignedOnly` 정책은 **Microsoft 자체 제품/OS 루트 서명 체인**이 있는 바이너리만 허용합니다.

- **일반 유료 코드 서명(EV 인증서) 불가**: DigiCert·Sectigo 등에서 발급받은 EV 인증서로 서명해도 "개발자/회사 서명"일 뿐 "Microsoft 서명"이 아니므로 커널에서 동일하게 차단됩니다.
- **WHQL / Partner Center 드라이버 서명 불가**: 커널 드라이버(`.sys`) 및 하드웨어 드라이버 패키지 전용 심사 경로이며, 타 프로세스에 주입되는 일반 사용자 모드 후킹 DLL은 대상이 아닙니다.
- **Microsoft Store(MSIX) 서명 불가**: 스토어 앱 서명은 `StoreSignedOnly` 범주이며, Chrome·Edge가 강제하는 `MicrosoftSignedOnly`에는 포함되지 않습니다.

이 때문에 대형 백신·보안 회사조차 Chrome CIG 도입 이후 렌더러 DLL 인젝션을 중단하고 공식 API/확장 방식으로 전환했습니다. `saeot` 역시 브라우저 보안을 우회하거나 안정성을 해치지 않고, Windows와 크로미움이 공식 지원하는 `Avalon.Graphics` 동기화 경로를 사용합니다.

### 6.3 브라우저 선택 및 가독성 최적화 권장 가이드

1. **웹페이지 본문까지 100% macOS FreeType 렌더링을 원한다면 → Firefox 사용 권장**
   - 무힌팅 곡선, 광학 스템 다크닝, 1/4px 서브픽셀, 모든 슬라이더·픽셀 모드 변경이 웹페이지 본문에 실시간 100% 반영됩니다.
2. **Chrome · Edge를 메인 브라우저로 사용하면서 가독성을 극대화하려면:**
   - **프리셋/대비 상향 + 브라우저 완전 재시작**: 웹 글자가 얇게 느껴지면 `saeot_cli style strong` 또는 설정 창의 **획 보정 / 라이트 대비**를 올린 뒤, 작업 관리자에서 백그라운드 `chrome.exe` / `msedge.exe`까지 완전히 종료 후 다시 실행하세요.
   - **브라우저 기본 글꼴 교체**: Chrome/Edge 설정의 기본 글꼴을 `Pretendard`, `Noto Sans KR`, `SUIT`처럼 획 균형이 좋은 최신 산세리프 폰트로 지정하면 Windows DirectWrite 힌팅 특유의 얇아짐을 크게 줄일 수 있습니다.

---

## 7. 문제 해결 (Troubleshooting)

- **Google Chrome · Microsoft Edge · WebView2에서 폰트 변경 적용**: Chrome 118+ 및 Edge 렌더러는 OS CIG 보안 정책을 강제하므로 `saeot`가 브라우저/WebView2 호스트(`msedge.exe`, `msedgewebview2.exe`, `chrome.exe`) DirectWrite 후킹과 모니터별 `HKCU\Software\Microsoft\Avalon.Graphics` 실시간 감마·대비 동기화를 함께 적용합니다.
  - 이미 실행 중이던 Chrome/Edge는 **모든 창을 닫고 재실행**하면 최신 DirectWrite·`Avalon.Graphics` 설정이 즉시 반영됩니다.
  - 특히 **Microsoft Edge**는 **시작 부스트(Startup Boost)** 기능으로 인해 창을 닫아도 `msedge.exe`가 백그라운드에 상주할 수 있으므로, 즉시 반영이 필요할 때는 Edge 설정(`edge://settings/system`)에서 백그라운드 실행을 끄거나 작업 관리자에서 `msedge.exe`를 완전히 종료한 뒤 재실행하세요.
- **Qt / P4V / OBS / Wireshark 등 데스크톱 앱에서 폰트 반영**: `saeot` v1.4.3부터 `GetGlyphOutlineW/A`, `GM_ADVANCED` `XFORM` 변환, 전이적 `dwrite.dll` 지연 로드, `QtWebEngineProcess.exe` 자식 렌더러 및 `EVENT_OBJECT_CREATE` 조기 주입을 모두 지원합니다.
  - 이미 실행 중이던 P4V·Qt 앱이 `QTextureGlyphCache`에 기존 글리프를 캐싱하고 있었다면 앱을 완전히 종료한 뒤 재실행하세요.
  - 만약 해당 Qt 앱 폴더의 `qt.conf`나 실행 옵션에 `-platform windows:fontengine=freetype`이 지정되어 있으면 OS 폰트 API 대신 Qt 자체 FreeType을 사용하므로, `saeot` 렌더링을 적용하려면 기본값(`gdi` 또는 `directwrite`)을 사용하세요.
- **업데이트/재빌드 후 이미 실행 중인 앱(Firefox 등)에 새 DLL 적용**: `scripts\build.ps1`은 실행 중인 앱이 사용 중인 `saeot_hook64.dll`을 안전하게 핫스왑(`*.old.*`)하므로, 업데이트 이전에 이미 열려 있던 브라우저·앱은 **완전히 종료 후 재실행**하면 최신 DLL이 적용됩니다.
- **특정 앱의 텍스트가 어색하거나 깨질 때**: `%ProgramData%\saeot\saeot.ini`의 `[ExcludeProcesses]`에 해당 실행 파일명(예: `myapp.exe=1`)을 추가하세요. 만약 예외가 발생하면 saeot의 SEH 서킷 브레이커가 자동으로 해당 프로세스만 순정 렌더링으로 전환합니다.
- **부팅 직후 saeot를 켜지 않고 진입하고 싶을 때**: Windows 로그인 시 **`Left Ctrl + Left Shift`**를 누르고 있거나 안전 모드로 부팅하세요.
- **즉시 순정으로 돌아가고 싶을 때**: **`Ctrl + Alt + Shift + F12`**를 누르거나 `scripts\restore-native.ps1`을 실행하세요.
- **로그 확인**:
  - 일반 서비스 로그: `%ProgramData%\saeot\logs\saeot.log` (서비스 시작, 워치독, SEH 서킷 브레이커 이력)
  - 전체 진단 이벤트(JSONL): `%ProgramData%\saeot\logs\saeot_diag.jsonl`
  - **오류 전용 진단 로그(JSONL)**: `%ProgramData%\saeot\logs\saeot_errors.jsonl` (WARN/ERROR/FAULT만 분리 기록, 권한 제한 프로세스는 `%LOCALAPPDATA%\saeot\logs\saeot_errors.jsonl` 폴백). 트레이 설정 창의 **[진단 로그 확인...]** 전용 창이나 `saeot_cli logs`에서 Win32/HRESULT/SEH 오류 코드의 쉬운 해설과 함께 확인·복사·초기화할 수 있습니다.
