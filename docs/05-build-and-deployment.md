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
| `saeot_tray.exe` | x64 | 동적 상태 배지 아이콘(초록/회색/주황), 상태 배너·프리뷰 제어 창, `Ctrl+Alt+Shift+F12` 단축키 관리 |
| `saeot_cli.exe` | x64 | 간결한 명령줄 컨트롤러, 권한 진단 및 긴급 복구 도구 |
| `saeot_tests.exe` | x64 | 84항목 자동화 검증 스위트 및 비교 이미지 생성기 |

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
2. `icacls`로 `saeot_hook64.dll`과 `saeot_hook32.dll`에 `ALL APPLICATION PACKAGES (S-1-15-2-1)` 읽기/실행 권한을 부여합니다.
3. 현재 사용자의 Windows 순정 ClearType 레지스트리 설정을 `%ProgramData%\saeot\native_registry_backup.ini`에 최초 1회 백업합니다.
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

---

## 6. 문제 해결 (Troubleshooting)

- **업데이트/재빌드 후 이미 실행 중인 앱(Firefox 등)에 새 DLL 적용**: `scripts\build.ps1`은 실행 중인 앱이 사용 중인 `saeot_hook64.dll`을 안전하게 핫스왑(`*.old.*`)하므로, 업데이트 이전에 이미 열려 있던 브라우저·앱은 **완전히 종료 후 재실행**하면 최신 DLL이 적용됩니다.
- **특정 앱의 텍스트가 어색하거나 깨질 때**: `%ProgramData%\saeot\saeot.ini`의 `[ExcludeProcesses]`에 해당 실행 파일명(예: `myapp.exe=1`)을 추가하세요. 만약 예외가 발생하면 saeot의 SEH 서킷 브레이커가 자동으로 해당 프로세스만 순정 렌더링으로 전환합니다.
- **부팅 직후 saeot를 켜지 않고 진입하고 싶을 때**: Windows 로그인 시 **`Left Ctrl + Left Shift`**를 누르고 있거나 안전 모드로 부팅하세요.
- **즉시 순정으로 돌아가고 싶을 때**: **`Ctrl + Alt + Shift + F12`**를 누르거나 `scripts\restore-native.ps1`을 실행하세요.
- **로그 확인**: `%ProgramData%\saeot\logs\saeot.log`에서 서비스 시작, 워치독, SEH 서킷 브레이커 이력을 확인할 수 있습니다.
