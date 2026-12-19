# 안전 장치 및 순정 복구 시스템 (Safety & Recovery Architecture)

## 1. 다층 방어(Defense-in-Depth) 동작 흐름

```mermaid
flowchart TD
    BOOT["Windows 로그온 / 서비스 시작"] --> SM{"안전 모드(SM_CLEANBOOT)\n또는 Left Ctrl+Shift?"}
    SM -->|"Yes"| SAFE["즉시 완전 비활성 / 순정 대기"]
    SM -->|"No"| WD{"워치독:\n60초 내 3회 비정상 종료?"}
    WD -->|"Yes"| SAFE
    WD -->|"No"| FILTER["프로세스 필터링\n필수 제외 · 비가시 CUI · 커널 보호 사전 감지\n(CIG · Win32kLockdown · Untrusted · PPL · ObRegisterCallbacks)"]

    FILTER -->|"안전 대상만 통과"| HOOK["훅 실행 (LastErrorGuard + __try/__except)"]
    HOOK -->|"정상"| RENDER["macOS FreeType 렌더링"]
    HOOK -->|"SEH 예외 발생"| CB["프로세스 로컬 서킷 브레이커\ng_processCircuitBroken = true"]
    CB --> NAT["해당 앱 즉시 순정 Windows API 우회"]
    CB --> ERR["saeot_errors.jsonl 분리 기록\n+ IPC v2 실시간 알림"]
    ERR --> UI["설정 창 경고 배너 · 트레이 알림\n쉬운 오류 코드 해설 제공"]

    USER["사용자 긴급 복구 / 제거\nCtrl+Alt+Shift+F12 / saeot_cli uninstall"] --> KILL["enabled=0 · emergencyKill=1\nClearType & Avalon 원본 레지스트리 복원"]
```

---

## 2. 7단계 안전 장치 체계

| 단계 | 안전 장치 | 트리거 조건 | 즉시 동작 |
|---|---|---|---|
| **① O(1) 즉시 전역 토글** | `Global\SaeotSharedControl_v2` 원자적 플래그 | 트레이/CLI `off` | 단 1회 정수 비교 후 전 API 순정 패스스루 (앱 재시작 불필요) |
| **② 긴급 복구 단축키** | `Ctrl + Alt + Shift + F12` | 전역 단축키 입력 | `emergencyKill=1`, 비동기 화면 갱신, 백업된 ClearType·`Avalon.Graphics` 무손실 복원 |
| **③ 안전 모드 자동 중단** | `GetSystemMetrics(SM_CLEANBOOT)` | 안전 모드 부팅 | 서비스·트레이·훅 DLL 모두 즉시 중단 |
| **④ 부팅 우회 키** | `Left Ctrl + Left Shift` | 로그인 직후 누름 | `enabled=0` 순정 안전 대기 모드로 시작 |
| **⑤ SEH 서킷 브레이커 & 분리 로깅** | `__try / __except` + `saeot_errors.jsonl` | 후킹 내부 예외/오류 | 크래시 차단 → 해당 프로세스만 영구 순정 우회 → `saeot_errors.jsonl` 기록 + 설정 창·트레이 실시간 알림 |
| **⑥ 크래시 루프 워치독** | `%ProgramData%\saeot\watchdog.state` | 60초 내 3회 비정상 종료 | 자동 안전 우회 모드 진입으로 무한 재시작 차단 |
| **⑦ 커널·OS·안티치트 무결성 보호** | `LastErrorGuard` · PPL(`NtQueryInformationProcess`) & `ObRegisterCallbacks` 핸들 권한 박탈(`NtQueryObject`) 사전 감지 · 시스템 파일 0바이트 수정 | 모든 훅/인젝션 경로 | `TlsGetValue` `GetLastError()` 변질 차단(`SystemSettings.exe` 보호), CIG/`Win32kLockdown`/`Untrusted`/PPL 및 커널 안티치트(Vanguard/EAC/BattlEye)·EDR 보호 게임 프로세스를 `VirtualAllocEx` 전에 0회 재시도로 안전 건너뜀 |

---

## 3. 순정 복구 및 제거 경로 (5가지)

| 수단 | 실행 방법 | 비고 |
|---|---|---|
| **전역 단축키** | `Ctrl + Alt + Shift + F12` | 메뉴 없이 0.001초 즉시 복원 |
| **트레이 메뉴** | 트레이 아이콘(`옷`) 우클릭 → `새옷 완전히 끄기 (엔진·트레이 종료)` | 엔진과 트레이를 즉시 안전 종료하고 Windows 기본 렌더링으로 복원 |
| **CLI 제거** | `saeot_cli uninstall` | 관리자 PowerShell에서 실행 시 자동 시작 작업·캐시·레지스트리까지 완전 복원 |
| **시스템 앱 제거** | Windows 설정 → 앱 → `새옷 (saeot)` 제거 (`saeot_setup.exe /UNINSTALL`) | `saeot_cli uninstall` 수행 후 설치 파일·레지스트리·PATH·시작 메뉴 일괄 정리 |
| **수동 완전 제거** | 아래 [5. 언인스톨러 없이 수동으로 완전 제거하는 방법](#5-언인스톨러-없이-수동으로-완전-제거하는-방법-한-땀-한-땀-수동-언인스톨-가이드) 참조 | 언인스톨러나 `saeot_cli`를 전혀 실행하지 않고 Windows 기본 도구만으로 100% 수동 제거 |

---

## 4. 필수 제외 프로세스 목록 (Built-in Exclusion List)

| 분류 | 제외 대상 프로세스 | 이유 |
|---|---|---|
| **핵심 OS · 커널** | `System`, `Registry`, `smss`, `csrss`, `wininit`, `winlogon`, `services`, `lsass`, `lsaiso`, `svchost`, `dwm`, `fontdrvhost`, `sihost`, `ctfmon`, `LogonUI`, `LockApp`, `Taskmgr`, `audiodg` | 시스템 안정성 및 PPL 보호 |
| **보안 · 안티치트** | `MsMpEng`, `NisSrv`, `SecurityHealthService`, `SgrmBroker`, `EasyAntiCheat*`, `start_protected_game`, `BEService*`, `BEClient*`, `BELauncher`, **`*_be.exe`/`*_eac.exe`/`*_zk.exe`/`*_uc.exe`**, `ExecPubg`/`TslGame*`, `vgtray`/`vgc`/`vgm`, `EAAntiCheat*`, `SGuard64`, `faceit*`, `gamemon*`, `xhunter1`, `xxd-0.xem` + **게임 폴더 내 `BattlEye\`/`EasyAntiCheat\`/`BEClient_x64.dll`/형제 `*_BE.exe` 자동 감지 & 부모 계보 격리** | 보안 제품, 안티치트 런처 및 보호 게임 프로세스를 `CreateProcess` 조기 APC·`saeot_svc`·`DllMain` 3중 경로에서 원천 제외 (추가로 `ObRegisterCallbacks` 핸들 권한 박탈 감지 유지) |
| **콘솔 · COM Surrogate (선별)** | `conhost.exe`, `OpenConsole.exe`, `dllhost.exe` | 헤드리스 ConPTY 및 백그라운드 COM Surrogate는 미주입 유지하고, 화면에 표시된 `ConsoleWindowClass`와 시스템 폰트 설치 프로그레스(`fontext.dll`)·관리자 파일 작업 등 가시 UI 다이얼로그 호스트만 선별 주입 |
| **CLI · 빌드 · 백그라운드** | `cmd`, `pwsh`, `powershell`, `git`, `p4`, `node`, `python`, `cl`, `link`, `ninja`, `cmake`, `msbuild`, `SearchIndexer`, `RuntimeBroker`, `backgroundTaskHost`, `WmiPrvSE`, `TiWorker`, `TrustedInstaller`, `WerFault` + 비가시 CUI 창 자동 필터 | 불필요한 주입 방지 및 유휴 CPU 0% 유지 |
| **사용자 지정** | `%ProgramData%\saeot\saeot.ini`의 `[ExcludeProcesses]` | 사용자가 원하는 특정 앱 개별 제외 |

---

## 5. 언인스톨러 없이 수동으로 완전 제거하는 방법 (한 땀 한 땀 수동 언인스톨 가이드)

언인스톨러(`saeot_setup.exe /UNINSTALL`)나 `saeot_cli uninstall`을 실행할 수 없거나, **새옷의 실행 파일을 전혀 건드리지 않고 Windows 기본 도구만으로 직접 하나씩 확인하며 완전히 제거**하고 싶을 때 아래 7단계를 순서대로 진행하면 흔적 없이 100% Windows 11 순정 상태로 돌아옵니다.

> **안심하고 진행하세요:** 새옷은 `C:\Windows\Fonts`, `gdi32.dll`, `dwrite.dll` 등 **Windows 시스템 파일을 단 1바이트도 수정하지 않으며**, 커널 드라이버나 Windows SCM 서비스(`services.msc`)도 설치하지 않습니다. 아래 항목만 정리하면 설치 이전 상태로 완벽히 복구됩니다.

---

### 1단계: 실행 중인 새옷 프로세스 종료

1. 새옷이 켜져 있다면 먼저 **`Ctrl + Alt + Shift + F12`**를 눌러 모든 훅을 즉시 패스스루 상태로 전환합니다(이미 꺼져 있거나 반응이 없으면 건너뛰세요).
2. **작업 관리자**(`Ctrl + Shift + Esc`) → **세부 정보(Details)** 탭에서 아래 프로세스가 보이면 우클릭 → **작업 끝내기**로 종료합니다.
   - `saeot_svc.exe`
   - `saeot_tray.exe`
   - `saeot_helper32.exe`
   - *(구버전/레거시 흔적이 있는 경우)* `winfont_svc.exe`, `winfont_tray.exe`, `winfont_helper32.exe`

> **참고:** 이미 열려 있던 앱(탐색기·브라우저 등)의 메모리에 `saeot_hook64.dll` / `saeot_hook32.dll` / `saeot_hookarm64.dll`이 로드되어 있을 수 있습니다. 2단계에서 자동 시작을 먼저 지운 뒤 **7단계에서 PC를 재부팅**하면 모든 DLL 잠금이 깨끗하게 해제됩니다.

---

### 2단계: 자동 시작(작업 스케줄러 & 시작 프로그램 레지스트리) 제거

1. **작업 스케줄러 (`Win + R` → `taskschd.msc`)**:
   - 왼쪽 트리에서 **작업 스케줄러 라이브러리 → `saeot`** 폴더를 엽니다.
   - 안의 **`SaeotService`**, **`SaeotTray`** 작업을 각각 우클릭 → **삭제**합니다.
   - 비어 있는 **`saeot`** 폴더도 우클릭 → **폴더 삭제**합니다.
   - *(구버전 사용 이력이 있다면)* **`WinFont`** 폴더의 `WinFontService`, `WinFontTray` 및 폴더도 동일하게 삭제합니다.
2. **레지스트리 편집기 (`Win + R` → `regedit`)** *(표준 사용자 모드로 자동 시작을 등록했던 경우)*:
   - 경로: `HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Run`
   - 오른쪽 목록에 **`SaeotService`**, **`SaeotTray`** *(구버전: `WinFontService`, `WinFontTray`)* 값이 있으면 삭제합니다.

---

### 3단계: 사용자 폰트 섀도우 · `Saeot Symbols` · FontLink 정리

1. **레지스트리 편집기 (`regedit`)**에서 아래 3곳을 확인합니다.
   - **`HKEY_CURRENT_USER\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Fonts`** *(핵심)*:
     - **`Saeot Symbols (TrueType)`** 값을 삭제합니다.
     - 이름에 **`(saeot)`** 또는 **`[saeot]`**가 포함되거나, 데이터(경로)에 **`\saeot\sym_fonts\`** 또는 **`saeot_symbols.ttf`**가 들어 있는 값을 모두 삭제합니다.
     - *(본인이 직접 설치한 일반 사용자 폰트는 절대 건드리지 마세요.)*
   - **`HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Fonts`** *(구버전 v1.6.2~v1.6.5 잔여 확인용)*:
     - **`Saeot Symbols (TrueType)`** 값이 남아 있으면 삭제합니다. *(최신 버전은 HKLM에 쓰지 않습니다.)*
   - **`HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\Windows NT\CurrentVersion\FontLink\SystemLink`** *(구버전 잔여 확인용)*:
     - 다중 문자열 값 중 **`saeot_symbols.ttf`**가 적힌 줄이 있다면 **해당 줄만** 지우고 기존 Windows 기본 줄은 유지합니다.
2. **Windows 폰트 캐시 갱신**:
   - `Win + R` → `services.msc`에서 **Windows Font Cache Service**(`FontCache`)를 찾아 우클릭 → **다시 시작**합니다(7단계 재부팅 시에도 자동으로 갱신됩니다).

---

### 4단계: ClearType 및 DirectWrite(`Avalon.Graphics`) 순정 설정 복원

새옷은 최초 실행 시 원래 Windows 설정을 아래 파일에 백업해 둡니다(7단계에서 폴더를 삭제하기 전에 먼저 확인하세요).
- `%LOCALAPPDATA%\saeot\native_registry_backup.ini` (또는 `%ProgramData%\saeot\native_registry_backup.ini`)

#### 방법 A (가장 간단·권장): Windows 기본 ClearType 튜너 실행
1. `Win + R` → **`cttune`** 입력 후 실행합니다(**ClearType 텍스트 튜너**).
2. **"ClearType 켜기"**를 체크하고 화면 안내에 따라 마법사를 완료합니다.
3. Windows가 `Control Panel\Desktop`과 `Avalon.Graphics` 값을 순정 기본 상태로 자동 재작성합니다.

#### 방법 B (직접 레지스트리 복원): `regedit`에서 수동 복구
1. **`HKEY_CURRENT_USER\Control Panel\Desktop`**:
   - `FontSmoothing` (`REG_SZ`) = `"2"`
   - `FontSmoothingType` (`REG_DWORD`) = `2` *(ClearType)*
   - `FontSmoothingGamma` (`REG_DWORD`) = `1200` *(또는 백업 INI의 `[Desktop]` 값, 유효 범위 `1000`~`2200`)*
   - `FontSmoothingOrientation` (`REG_DWORD`) = `1` *(RGB)*
2. **`HKEY_CURRENT_USER\Software\Microsoft\Avalon.Graphics\DISPLAY1`** *(다중 모니터는 `DISPLAY2` 등 모든 `DISPLAY*` 하위 키 확인)*:
   - 아래 6개 값을 백업 INI의 `[Avalon_DISPLAY*]` 원래 값으로 되돌리거나, 원래 존재하지 않았던 값이면 삭제합니다.
     - `GammaLevel`
     - `EnhancedContrastLevel`
     - `GrayscaleEnhancedContrastLevel`
     - `ClearTypeLevel`
     - `PixelStructure`
     - `TextContrastLevel`

---

### 5단계: Firefox / Gecko 브라우저 프로필의 심볼 CSS · JS 블록 제거 *(해당 브라우저 사용 시)*

새옷은 Firefox 계열 브라우저에서 웹폰트 환경의 Apple/Nintendo/Linux 기호 표시를 위해 프로필에 전용 마커 구간을 추가합니다.

1. 파일 탐색기 주소창에 아래 경로 중 사용 중인 브라우저의 프로필 폴더를 엽니다.
   - `%APPDATA%\Mozilla\Firefox\Profiles`
   - *(해당 브라우저를 사용 중인 경우)* `%APPDATA%\Waterfox\Profiles`, `%APPDATA%\LibreWolf\Profiles`, `%APPDATA%\Floorp\Profiles`, `%APPDATA%\zen\Profiles`, `%APPDATA%\Thunderbird\Profiles`
2. 각 프로필 폴더(예: `xxxxxxxx.default-release`) 안에서 아래 두 파일이 있으면 메모장으로 엽니다.
   - **`chrome\userContent.css`**:
     - `/* >>> SAEOT-SYMBOLS-BEGIN` 줄부터 `/* <<< SAEOT-SYMBOLS-END <<< */` 줄까지만 삭제합니다.
     - 다른 내용이 없고 파일이 완전히 비면 `userContent.css`를 삭제하고, `chrome` 폴더도 비어 있으면 삭제합니다.
   - **`user.js`**:
     - `// >>> SAEOT-SYMBOLS-BEGIN` 줄부터 `// <<< SAEOT-SYMBOLS-END <<<` 줄까지만 삭제합니다.
     - 파일이 완전히 비면 `user.js`를 삭제합니다.
   - *(마커 바깥에 사용자가 직접 작성한 CSS·설정은 그대로 보존됩니다.)*

---

### 6단계: 설치 레지스트리 · 알림 ID · 시스템 `PATH` · 시작 메뉴 바로가기 제거

1. **레지스트리 편집기 (`regedit`)**에서 아래 키(폴더)가 존재하면 삭제합니다.
   - `HKEY_LOCAL_MACHINE\SOFTWARE\saeot` *(32비트 뷰: `HKLM\SOFTWARE\WOW6432Node\saeot`도 있으면 삭제)*
   - `HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\saeot` *(Windows 설정 → 설치된 앱 목록 항목)*
   - `HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\Windows\CurrentVersion\App Paths\saeot_cli.exe`
   - `HKEY_CURRENT_USER\Software\saeot` *(하위 `ChromiumRvaCache` 포함 전체 삭제)*
   - `HKEY_CURRENT_USER\Software\Classes\AppUserModelId\saeot.Desktop` *(Windows 알림 식별자)*
2. **시스템 환경 변수 `Path`에서 설치 경로 제거**:
   - `Win + R` → `sysdm.cpl` → **고급** 탭 → **환경 변수(N)...**
   - 아래쪽 **시스템 변수** 목록에서 **`Path`** 선택 → **편집** → `C:\Program Files\saeot` *(또는 직접 지정했던 설치 폴더)* 항목을 삭제하고 **확인**을 누릅니다.
3. **시작 메뉴 바로가기 삭제**:
   - 파일 탐색기에서 아래 바로가기 파일이 있으면 삭제합니다.
   - `C:\ProgramData\Microsoft\Windows\Start Menu\Programs\새옷 (saeot).lnk`

---

### 7단계: 프로그램 폴더 · 데이터/캐시 폴더 · 임시 폴더 삭제 및 재부팅

> **팁:** `C:\Program Files\saeot\saeot_hook*.dll` 파일이 "다른 프로그램에서 열려 있어 삭제할 수 없습니다"라고 나오면, 1~6단계를 마친 상태에서 **먼저 Windows를 재부팅**한 뒤 아래 폴더를 삭제하세요. 자동 시작이 이미 제거되어 재부팅 후에는 아무 프로세스도 DLL을 잡지 않습니다.

파일 탐색기에서 아래 폴더가 존재하면 모두 삭제합니다.

| 구분 | 경로 | 포함 내용 |
|---|---|---|
| **설치 폴더** | `C:\Program Files\saeot` *(또는 사용자 지정 경로)* | 실행 파일, 훅 DLL, 언어팩, 언인스톨러 |
| **시스템 데이터 · 캐시** | `C:\ProgramData\saeot` (`%ProgramData%\saeot`) | `ebdt_cache`, `unhint_cache`, `sym_fonts`, `fonts`, `logs`, `saeot.ini`, `font_sub.ini`, `watchdog.state`, `native_registry_backup.ini` |
| **사용자 설정 · 로그** | `%LOCALAPPDATA%\saeot` | `saeot.ini`, `font_sub.ini`, `saeot.ico`, `logs`, `native_registry_backup.ini` |
| **임시 스테이징 *(있을 경우)*** | `%TEMP%\saeot-upgrade`, `%TEMP%\saeot-setup-ui-*`, `%TEMP%\saeot-uninst-ui-*` | 업그레이드·설치 마법사 임시 파일 |

모든 폴더를 삭제한 뒤 **Windows를 한 번 재부팅**(또는 로그아웃 후 재로그인)하면 수동 완전 제거가 100% 끝납니다.

---

### (선택) 관리자 PowerShell로 위 7단계를 직접 확인하며 실행하는 명령어

언인스톨러 실행 파일 없이 Windows 기본 PowerShell 명령만으로 직접 1~7단계를 수행하려면 **관리자 권한 PowerShell**에서 아래 블록을 단계별로 실행할 수 있습니다. *(사용자 지정 경로에 설치했다면 첫 줄 `$InstallDir`만 수정하세요.)*

```powershell
# [설정] 설치 폴더 (기본값과 다르면 경로 수정)
$InstallDir = 'C:\Program Files\saeot'

# 1단계: 실행 중인 새옷 프로세스 종료
'saeot_svc','saeot_tray','saeot_helper32','winfont_svc','winfont_tray','winfont_helper32' |
    ForEach-Object { Get-Process -Name $_ -ErrorAction SilentlyContinue | Stop-Process -Force }

# 2단계: 작업 스케줄러 및 시작 프로그램(Run) 제거
foreach ($tn in '\saeot\SaeotService','\saeot\SaeotTray','\WinFont\WinFontService','\WinFont\WinFontTray') {
    schtasks /Delete /F /TN $tn 2>$null | Out-Null
}
try {
    $ts = New-Object -ComObject Schedule.Service; $ts.Connect()
    $root = $ts.GetFolder('\')
    foreach ($folder in 'saeot','WinFont') { try { $root.DeleteFolder($folder, 0) } catch {} }
} catch {}
foreach ($v in 'SaeotService','SaeotTray','WinFontService','WinFontTray') {
    Remove-ItemProperty -Path 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run' -Name $v -ErrorAction SilentlyContinue
}

# 3단계: HKCU/HKLM 폰트 섀도우 · Saeot Symbols · 구버전 FontLink 정리
$hkcuFonts = 'HKCU:\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Fonts'
if (Test-Path $hkcuFonts) {
    $props = (Get-Item $hkcuFonts).Property
    $item  = Get-ItemProperty $hkcuFonts
    foreach ($p in $props) {
        $val = [string]$item.$p
        if ($p -eq 'Saeot Symbols (TrueType)' -or $p -match '\(saeot\)|\[saeot\]' -or $val -match '\\saeot\\sym_fonts\\|saeot_symbols\.ttf') {
            Remove-ItemProperty -Path $hkcuFonts -Name $p -ErrorAction SilentlyContinue
        }
    }
}
Remove-ItemProperty -Path 'HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Fonts' -Name 'Saeot Symbols (TrueType)' -ErrorAction SilentlyContinue
$flKey = 'HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion\FontLink\SystemLink'
if (Test-Path $flKey) {
    $reg = Get-Item $flKey
    foreach ($p in $reg.Property) {
        $lines = @($reg.GetValue($p))
        if ($lines -match 'saeot_symbols\.ttf') {
            $clean = @($lines | Where-Object { $_ -notmatch 'saeot_symbols\.ttf' })
            Set-ItemProperty -Path $flKey -Name $p -Value ([string[]]$clean) -Type MultiString -ErrorAction SilentlyContinue
        }
    }
}
Restart-Service FontCache -Force -ErrorAction SilentlyContinue

# 4단계: ClearType 및 Avalon.Graphics 순정 복원 (이후 cttune 실행 권장)
Set-ItemProperty -Path 'HKCU:\Control Panel\Desktop' -Name 'FontSmoothing' -Value '2' -Type String
Set-ItemProperty -Path 'HKCU:\Control Panel\Desktop' -Name 'FontSmoothingType' -Value 2 -Type DWord
Set-ItemProperty -Path 'HKCU:\Control Panel\Desktop' -Name 'FontSmoothingGamma' -Value 1200 -Type DWord
Set-ItemProperty -Path 'HKCU:\Control Panel\Desktop' -Name 'FontSmoothingOrientation' -Value 1 -Type DWord
Get-ChildItem 'HKCU:\Software\Microsoft\Avalon.Graphics' -ErrorAction SilentlyContinue | ForEach-Object {
    foreach ($v in 'GammaLevel','EnhancedContrastLevel','GrayscaleEnhancedContrastLevel','ClearTypeLevel','PixelStructure','TextContrastLevel') {
        Remove-ItemProperty -Path $_.PSPath -Name $v -ErrorAction SilentlyContinue
    }
}

# 5단계: Firefox / Gecko 프로필에서 saeot 마커 블록만 제거
$geckoRoots = @('Mozilla\Firefox','Waterfox','LibreWolf','Floorp','zen','Thunderbird') |
    ForEach-Object { Join-Path $env:APPDATA "$_\Profiles" }
foreach ($root in $geckoRoots) {
    if (-not (Test-Path $root)) { continue }
    Get-ChildItem $root -Directory -ErrorAction SilentlyContinue | ForEach-Object {
        $css = Join-Path $_.FullName 'chrome\userContent.css'
        if (Test-Path $css) {
            $txt = [regex]::Replace((Get-Content $css -Raw -Encoding UTF8), '(?s)/\* >>> SAEOT-SYMBOLS-BEGIN.*?/\* <<< SAEOT-SYMBOLS-END <<< \*/\r?\n?', '').Trim()
            if ($txt) { Set-Content $css -Value ($txt + "`n") -Encoding UTF8 } else {
                Remove-Item $css -Force -ErrorAction SilentlyContinue
                $cdir = Split-Path $css
                if ((Get-ChildItem $cdir -ErrorAction SilentlyContinue).Count -eq 0) { Remove-Item $cdir -Force -ErrorAction SilentlyContinue }
            }
        }
        $ujs = Join-Path $_.FullName 'user.js'
        if (Test-Path $ujs) {
            $txt = [regex]::Replace((Get-Content $ujs -Raw -Encoding UTF8), '(?s)// >>> SAEOT-SYMBOLS-BEGIN.*?// <<< SAEOT-SYMBOLS-END <<<\r?\n?', '').Trim()
            if ($txt) { Set-Content $ujs -Value ($txt + "`n") -Encoding UTF8 } else { Remove-Item $ujs -Force -ErrorAction SilentlyContinue }
        }
    }
}

# 6단계: 설치 레지스트리 · 알림 ID · 시스템 PATH · 시작 메뉴 바로가기 제거
@(
    'HKLM:\SOFTWARE\saeot',
    'HKLM:\SOFTWARE\WOW6432Node\saeot',
    'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\saeot',
    'HKLM:\SOFTWARE\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall\saeot',
    'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\App Paths\saeot_cli.exe',
    'HKCU:\Software\saeot',
    'HKCU:\Software\Classes\AppUserModelId\saeot.Desktop'
) | ForEach-Object { Remove-Item -Path $_ -Recurse -Force -ErrorAction SilentlyContinue }

$envKey = 'HKLM:\SYSTEM\CurrentControlSet\Control\Session Manager\Environment'
$normInstall = $InstallDir.TrimEnd('\').ToLowerInvariant()
$curPath = (Get-Item $envKey).GetValue('Path', '', 'DoNotExpandEnvironmentNames')
$newParts = ($curPath -split ';') | Where-Object { $_ -and ($_.Trim().TrimEnd('\').ToLowerInvariant() -ne $normInstall) }
Set-ItemProperty -Path $envKey -Name 'Path' -Value ($newParts -join ';') -Type ExpandString
Remove-Item "$env:ProgramData\Microsoft\Windows\Start Menu\Programs\새옷 (saeot).lnk" -Force -ErrorAction SilentlyContinue

# 7단계: 설치 폴더 · 데이터/캐시 폴더 · 임시 폴더 삭제 (잠긴 DLL이 남으면 재부팅 후 동일 명령 재실행)
Remove-Item -Path $InstallDir, "$env:ProgramData\saeot", "$env:LOCALAPPDATA\saeot", "$env:TEMP\saeot-upgrade" -Recurse -Force -ErrorAction SilentlyContinue
Get-ChildItem $env:TEMP -Directory -Filter 'saeot-*-ui-*' -ErrorAction SilentlyContinue | Remove-Item -Recurse -Force -ErrorAction SilentlyContinue

Write-Host '수동 제거 완료! 잠긴 파일 정리 및 순정 ClearType 반영을 위해 PC를 재부팅하세요.' -ForegroundColor Green
```
