# 안전 장치 및 순정 복구 시스템 (Safety & Recovery Architecture)

> **목차:** [1. 다층 방어 흐름](#1-다층-방어defense-in-depth-동작-흐름) · [2. 7단계 안전 장치](#2-7단계-안전-장치-체계) · [3. 순정 복구 경로](#3-순정-복구-및-제거-경로-5가지) · [4. 필수 제외 목록](#4-필수-제외-프로세스-목록-built-in-exclusion-list) · [5. 수동 완전 제거 가이드](#manual-uninstall)

## 1. 다층 방어(Defense-in-Depth) 동작 흐름

```mermaid
flowchart TD
    BOOT["Windows 로그온 / 서비스 시작"] --> SM{"안전 모드(SM_CLEANBOOT)\n또는 Left Ctrl+Shift?"}
    SM -->|"Yes"| SAFE["즉시 비활성 / 순정 대기"]
    SM -->|"No"| WD{"워치독:\n60초 내 3회 비정상 종료?"}
    WD -->|"Yes"| SAFE
    WD -->|"No"| FILTER["프로세스 필터링\n필수 제외 · 비가시 CUI · 커널 보호 사전 감지\n(CIG · ACG · Win32kLockdown · Untrusted · PPL · ObRegisterCallbacks)"]

    FILTER -->|"안전 대상만 통과"| HOOK["훅 실행 (LastErrorGuard + __try/__except)"]
    HOOK -->|"정상"| RENDER["FreeType 렌더링"]
    HOOK -->|"SEH 예외 발생"| CB["프로세스 로컬 서킷 브레이커\ng_processCircuitBroken = true"]
    CB --> NAT["해당 앱 즉시 순정 Windows API 우회"]
    CB --> ERR["saeot_errors.jsonl 분리 기록\n+ IPC v2 실시간 알림"]
    ERR --> UI["설정 창 경고 배너 · 트레이 알림\n오류 코드 해설"]

    USER["긴급 복구 / 제거\nCtrl+Alt+Shift+F12 / saeot_cli uninstall"] --> KILL["enabled=0 · emergencyKill=1\nClearType & Avalon 원본 레지스트리 복원"]
```

---

## 2. 7단계 안전 장치 체계

| 단계 | 안전 장치 | 트리거 | 동작 |
|---|---|---|---|
| **① O(1) 전역 토글** | `Global\SaeotSharedControl_v2` 원자적 플래그 | 트레이/CLI `off` | 정수 비교 1회로 전 API 순정 패스스루(재시작 불필요) |
| **② 긴급 복구 단축키** | `Ctrl + Alt + Shift + F12` | 전역 단축키 | `emergencyKill=1`, 화면 갱신, 백업 ClearType·`Avalon.Graphics` 복원 |
| **③ 안전 모드 중단** | `GetSystemMetrics(SM_CLEANBOOT)` | 안전 모드 부팅 | 서비스·트레이·훅 DLL 즉시 중단 |
| **④ 부팅 우회 키** | `Left Ctrl + Left Shift` | 로그인 직후 | `enabled=0` 순정 대기 모드로 시작 |
| **⑤ SEH 서킷 브레이커** | `__try / __except` + `saeot_errors.jsonl` | 훅 예외/오류 | 크래시 차단 → 해당 프로세스 순정 우회 → 분리 로깅·실시간 알림 |
| **⑥ 크래시 루프 워치독** | `%ProgramData%\saeot\watchdog.state` | 60초 내 3회 종료 | 안전 우회 모드 진입으로 무한 재시작 차단 |
| **⑦ 커널·OS·안티치트 보호** | `LastErrorGuard` · PPL/`ObRegisterCallbacks` 감지 · 키 훅 해제 | 모든 훅·주입 경로 | `GetLastError()` 보존, 보호 프로세스 건너뜀, 비활성·게임 시 `WH_KEYBOARD_LL` 해제, OS 파일 무수정 |

---

## 3. 순정 복구 및 제거 경로 (5가지)

| 수단 | 실행 | 설명 |
|---|---|---|
| **전역 단축키** | `Ctrl + Alt + Shift + F12` | 0.001초 즉시 복원 |
| **트레이 메뉴** | 트레이 아이콘 우클릭 → `새옷 완전히 끄기` | 엔진·트레이 종료 후 기본 렌더링 복원 |
| **CLI 제거** | `saeot_cli uninstall` *(`--delete-settings` \| `--keep-settings`)* | 자동 시작·캐시·레지스트리(`AppUserModelId` 포함)·데이터 정리. 플래그로 질문 생략 |
| **시스템 앱 제거** | Windows 설정 → 앱 제거 또는 `saeot_setup.exe /UNINSTALL` *(`/DELETE-SETTINGS` \| `/KEEP-SETTINGS` \| `/S`)* | `.ini` 삭제/보존 선택, 잔여물 0% 정리(잠긴 DLL은 다음 재부팅 시 삭제) |
| **수동 완전 제거** | [5. 수동 완전 제거 가이드](#manual-uninstall) | Windows 기본 도구만으로 100% 복원·삭제 |

---

## 4. 필수 제외 프로세스 목록 (Built-in Exclusion List)

| 분류 | 제외 대상 | 이유 |
|---|---|---|
| **핵심 OS · 커널** | `System`, `Registry`, `smss`, `csrss`, `wininit`, `winlogon`, `services`, `lsass`, `lsaiso`, `svchost`, `dwm`, `fontdrvhost`, `sihost`, `ctfmon`, `LogonUI`, `LockApp`, `Taskmgr`, `audiodg` | 시스템 안정성 및 PPL 보호 |
| **보안 · 안티치트** | `MsMpEng`, `NisSrv`, `SecurityHealthService`, `SgrmBroker`, `EasyAntiCheat*`, `start_protected_game`, `BEService*`, `BEClient*`, `BELauncher`, `*_be.exe`/`*_eac.exe`/`*_zk.exe`/`*_uc.exe`, `ExecPubg`/`TslGame*`, `vgtray`/`vgc`/`vgm`, `EAAntiCheat*`, `SGuard64`, `faceit*`, `gamemon*`, `xhunter1`, `xxd-0.xem` + 게임 폴더 안티치트 표식·부모 계보 격리 | 조기 APC·`saeot_svc`·`DllMain` 3중 제외 + `ObRegisterCallbacks` 감지 |
| **콘솔 · COM · MSI (선별)** | `conhost.exe`, `OpenConsole.exe`, `dllhost.exe`, `msiexec.exe` | 헤드리스 ConPTY·백그라운드 COM·Session 0/무인 MSI는 제외, 가시 콘솔·폰트 설치창·인터랙티브 MSI UI만 선별 주입 |
| **CLI · 빌드 · 백그라운드** | `cmd`, `pwsh`, `powershell`, `git`, `p4`, `node`, `python`, `cl`, `link`, `ninja`, `cmake`, `msbuild`, `SearchIndexer`, `RuntimeBroker`, `backgroundTaskHost`, `WmiPrvSE`, `TiWorker`, `TrustedInstaller`, `WerFault` + 비가시 CUI 필터 | 불필요 주입 차단, 유휴 CPU 0% 유지 |
| **사용자 지정** | 설정 **렌더링·미리보기 → 호환성** 탭 (`saeot.ini` `[ExcludeProcesses]`·`[ExcludeProcessComments]`) | 개별 앱 제외·일시 토글·코멘트 관리 |

---

<a id="manual-uninstall"></a>
## 5. 언인스톨러 없이 수동으로 완전 제거하는 방법 (설치 패키지 · 직접 빌드 공통)

언인스톨러(`saeot_setup.exe /UNINSTALL`)나 `saeot_cli uninstall` 없이 **Windows 기본 도구만으로** 태스크 스케줄러·레지스트리를 복원하고 설치 폴더·빌드 산출물·소스코드를 삭제하는 절차입니다.

> **참고:** 새옷은 `C:\Windows\Fonts`, `gdi32.dll`, `dwrite.dll` 등 OS 파일을 수정하지 않으며 커널 드라이버나 SCM 서비스(`services.msc`)도 설치하지 않습니다.

### 설치 패키지 vs 직접 빌드(`saeot_cli install`) 변경 범위

| 변경 영역 | 설치 패키지 (`setup.exe`) | 직접 빌드 (`build.ps1`) + 등록 |
|---|---|---|
| **작업 스케줄러 (`\saeot\SaeotService` · `SaeotTray`)** | 생성 (`C:\Program Files\saeot\...`) | 생성 (`<소스>\dist\...`) |
| **표준 사용자 시작 (`HKCU\...\Run`)** | 표준 사용자 모드 시 생성 | 표준 권한 `install` 시 생성 |
| **ClearType · `Avalon.Graphics` 레지스트리** | 변경 *(백업: `native_registry_backup.ini`)* | 변경 *(백업: `native_registry_backup.ini`)* |
| **사용자 폰트 섀도우 (`HKCU\...\Fonts`) · Firefox 마커** | 생성 | 생성 |
| **런타임 레지스트리 (`HKCU\Software\saeot`, `AppUserModelId\saeot.Desktop`)** | 생성 | 생성 |
| **시스템 설치 메타 (`HKLM\SOFTWARE\saeot`, `Uninstall`, `App Paths`, `Path`, 시작 메뉴)** | 생성 | 미생성 *(수동 등록 시만 확인)* |
| **공통 데이터 · 캐시 (`%ProgramData%\saeot`, `%LOCALAPPDATA%\saeot`, `%TEMP%\saeot-*`)** | 생성 | 생성 |
| **삭제할 폴더** | `C:\Program Files\saeot` *(또는 `/DIR`)* | `<소스>\build`, `<소스>\dist` *(또는 `<소스>` 전체)* |

---

### 1단계: 프로세스 종료

1. 실행 중이면 **`Ctrl + Alt + Shift + F12`**를 눌러 훅을 해제합니다.
2. **작업 관리자**(`Ctrl + Shift + Esc` → 세부 정보)에서 아래 프로세스를 종료합니다.
   - `saeot_svc.exe`, `saeot_tray.exe`, `saeot_helper32.exe`, `saeot_setup.exe`
   - *(구버전)* `winfont_svc.exe`, `winfont_tray.exe`, `winfont_helper32.exe`

> 열린 앱이 `saeot_hook*.dll`(또는 `*.old.*`)을 점유 중이면 2단계에서 자동 시작을 지운 뒤 **7단계에서 재부팅**하면 잠금이 해제됩니다.

---

### 2단계: 작업 스케줄러 · 시작 프로그램 제거

1. **작업 스케줄러 (`Win + R` → `taskschd.msc`)**:
   - **작업 스케줄러 라이브러리 → `saeot`**에서 `SaeotService`, `SaeotTray`와 빈 `saeot` 폴더를 삭제합니다(구버전 `WinFont` 폴더도 동일).
   - 각 작업의 **동작** 탭에서 실행 경로가 설치 폴더인지 `<소스>\dist\`인지 확인할 수 있습니다.
2. **레지스트리 (`regedit`)** *(표준 사용자 등록 시)*:
   - `HKCU\Software\Microsoft\Windows\CurrentVersion\Run`에서 `SaeotService`, `SaeotTray`(구버전 `WinFont*`) 값을 삭제합니다.

---

### 3단계: 폰트 섀도우 · `Saeot Symbols` · FontLink 정리

1. **`regedit`**에서 아래 3곳을 정리합니다.
   - **`HKCU\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Fonts`**: `Saeot Symbols (TrueType)` 및 이름에 `(saeot)`/`[saeot]` 또는 경로에 `\saeot\sym_fonts\`·`\saeot\fonts\`·`saeot_symbols.ttf`가 포함된 값 삭제 *(개인 설치 폰트는 유지)*.
   - **`HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Fonts`** *(구버전 v1.6.2~v1.6.5)*: `Saeot Symbols (TrueType)`가 있으면 삭제.
   - **`HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\FontLink\SystemLink`** *(구버전)*: `saeot_symbols.ttf` 줄만 제거.
2. `services.msc`에서 **Windows Font Cache Service(`FontCache`)**를 다시 시작합니다.

---

### 4단계: ClearType · `Avalon.Graphics` 원본 복원

최초 실행 시 저장된 백업은 `%LOCALAPPDATA%\saeot\native_registry_backup.ini`(또는 `%ProgramData%\saeot\`)에 있습니다(**7단계 전 복원**).

#### 방법 A (권장): Windows ClearType 튜너
- `Win + R` → **`cttune`** 실행 후 마법사를 완료합니다.

#### 방법 B: `regedit` 수동 복원
1. **`HKCU\Control Panel\Desktop`**: `[Desktop]` 백업 값 또는 기본값 설정:
   - `FontSmoothing` (`REG_SZ`) = `"2"`
   - `FontSmoothingType` (`REG_DWORD`) = `2`
   - `FontSmoothingGamma` (`REG_DWORD`) = `1200` *(유효 범위 `1000`~`2200` 유지)*
   - `FontSmoothingOrientation` (`REG_DWORD`) = `1`
2. **`HKCU\Software\Microsoft\Avalon.Graphics\DISPLAY*`**:
   - `[Avalon_DISPLAY*]`가 `Existed=0`이면 6개 값 삭제(빈 키 삭제 가능). `Existed=1`이면 `Has_<이름>=1`은 복원, `0`은 삭제.
   - 대상 6개 값: `GammaLevel`, `EnhancedContrastLevel`, `GrayscaleEnhancedContrastLevel`, `ClearTypeLevel`, `PixelStructure`, `TextContrastLevel`

---

### 5단계: Firefox / Gecko 프로필 정리 *(사용 시)*

1. 프로필 폴더(`%APPDATA%\Mozilla\Firefox\Profiles`, Waterfox·LibreWolf·Floorp·Zen·Thunderbird 등)를 엽니다.
2. 아래 마커 구간만 삭제합니다(파일이 비면 파일 삭제, 바깥 사용자 설정 유지).
   - `chrome\userContent.css`: `/* >>> SAEOT-SYMBOLS-BEGIN` ~ `/* <<< SAEOT-SYMBOLS-END <<< */`
   - `user.js`: `// >>> SAEOT-SYMBOLS-BEGIN` ~ `// <<< SAEOT-SYMBOLS-END <<<`

---

### 6단계: 설치 · 런타임 레지스트리 · `PATH` · 바로가기 제거

1. **`regedit`**에서 존재하는 키 삭제:
   - 공통: `HKCU\Software\saeot` (`ChromiumRvaCache` 포함), `HKCU\Software\Classes\AppUserModelId\saeot.Desktop`
   - 설치 패키지: `HKLM\SOFTWARE\saeot`, `HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\saeot`, `HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\App Paths\saeot_cli.exe` (`WOW6432Node` 포함)
   - 셸 아이콘 설정 사용 시: `HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\Explorer\Shell Icons`의 `29`·`77` 값(새옷 `.ico` 경로인 경우만 삭제)
2. **환경 변수 (`sysdm.cpl` → 고급 → 환경 변수)**: `Path`에서 `C:\Program Files\saeot`(및 수동 추가한 `<소스>\dist`) 제거.
3. **시작 메뉴 바로가기**: `C:\ProgramData\Microsoft\Windows\Start Menu\Programs\새옷 (Saeot).lnk` 삭제.

---

### 7단계: 폴더 삭제 및 재부팅

> `saeot_hook*.dll`이 사용 중이면 **1~6단계 완료 후 먼저 재부팅**한 뒤 삭제하세요.

#### A. 공통 데이터 · 캐시 · 임시 폴더

| 구분 | 경로 | 내용 |
|---|---|---|
| **시스템 데이터** | `C:\ProgramData\saeot` | `ebdt_cache`, `unhint_cache`, `sym_fonts`, `fonts`, `icons`, `logs`, `.ini`, `watchdog.state`, `native_registry_backup.ini` |
| **사용자 데이터** | `%LOCALAPPDATA%\saeot` | `.ini`, `update_cache.ini`, `saeot.ico`, `logs`, `native_registry_backup.ini` |
| **임시 폴더** | `%TEMP%\saeot-upgrade`, `%TEMP%\saeot-*-ui-*` | 업그레이드·설치 마법사 임시 파일 |

#### B. 설치 폴더 *(설치 패키지)*

- `C:\Program Files\saeot` *(또는 `/DIR` 경로)*

#### C. 빌드 산출물 · 소스코드 *(직접 빌드)*

| 목적 | 경로 |
|---|---|
| **산출물만 삭제** | `<소스>\build`, `<소스>\dist`, `<소스>\src\ui\packages`·`obj`·`bin` |
| **소스까지 삭제** | `<소스>` 폴더 전체 |
| ***(선택)* WinUI 3 NuGet 캐시** | `%USERPROFILE%\.nuget\packages\microsoft.windowsappsdk` · `microsoft.windows.cppwinrt` · `microsoft.windows.implementationlibrary` |

삭제 후 **Windows 재부팅**으로 마무리합니다.

---

### (선택) 관리자 PowerShell 일괄 수행 · 잔여 점검 스크립트

상단 3개 변수(`$InstallDir`, `$SourceDir`, `$DeleteWholeSourceRepo`)만 환경에 맞게 수정해 실행하세요.

<details>
<summary><strong>관리자 PowerShell 일괄 수동 제거 · 검증 스크립트 펼치기</strong></summary>

```powershell
# [설정] 환경에 맞게 조정하세요
$InstallDir            = 'C:\Program Files\saeot'
$SourceDir             = ''       # 예: 'C:\Projects\saeot' (설치 패키지만 사용 시 '' 유지)
$DeleteWholeSourceRepo = $false   # $true = 소스 전체 삭제 / $false = build·dist 산출물만 삭제

# 1단계: 프로세스 종료
'saeot_svc','saeot_tray','saeot_helper32','saeot_setup','winfont_svc','winfont_tray','winfont_helper32' |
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

# 3단계: 폰트 섀도우 · Saeot Symbols · 구버전 FontLink 정리
$hkcuFonts = 'HKCU:\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Fonts'
if (Test-Path $hkcuFonts) {
    $props = (Get-Item $hkcuFonts).Property
    $item  = Get-ItemProperty $hkcuFonts
    foreach ($p in $props) {
        $val = [string]$item.$p
        if ($p -eq 'Saeot Symbols (TrueType)' -or $p -match '\(saeot\)|\[saeot\]' -or $val -match '\\saeot\\(sym_fonts|fonts)\\|saeot_symbols\.ttf') {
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

# 4단계: ClearType 및 Avalon.Graphics 원본 백업 복원 + 즉시 반영
$backupIni = @("$env:LOCALAPPDATA\saeot\native_registry_backup.ini", "$env:ProgramData\saeot\native_registry_backup.ini") |
    Where-Object { Test-Path $_ } | Select-Object -First 1
$ini = @{}
if ($backupIni) {
    $sec = ''
    foreach ($line in (Get-Content $backupIni -ErrorAction SilentlyContinue)) {
        $t = $line.Trim()
        if ($t -match '^\[(.+)\]$') { $sec = $Matches[1]; if (-not $ini.ContainsKey($sec)) { $ini[$sec] = @{} } }
        elseif ($sec -and $t -match '^([^=]+)=(.*)$') { $ini[$sec][$Matches[1].Trim()] = $Matches[2].Trim() }
    }
}
$fsSmooth = if ($ini['Desktop'] -and $ini['Desktop']['FontSmoothing']) { $ini['Desktop']['FontSmoothing'] } else { '2' }
$fsType   = if ($ini['Desktop'] -and $ini['Desktop']['FontSmoothingType']) { [int]$ini['Desktop']['FontSmoothingType'] } else { 2 }
$fsGamma  = if ($ini['Desktop'] -and $ini['Desktop']['FontSmoothingGamma']) { [int]$ini['Desktop']['FontSmoothingGamma'] } else { 1200 }
$fsOrient = if ($ini['Desktop'] -and $ini['Desktop']['FontSmoothingOrientation']) { [int]$ini['Desktop']['FontSmoothingOrientation'] } else { 1 }
if ($fsType -notin 1,2) { $fsType = 2 }
if ($fsGamma -lt 1000 -or $fsGamma -gt 2200) { $fsGamma = 1200 }
if ($fsOrient -notin 0,1) { $fsOrient = 1 }

$deskKey = 'HKCU:\Control Panel\Desktop'
Set-ItemProperty -Path $deskKey -Name 'FontSmoothing'            -Value $fsSmooth -Type String
Set-ItemProperty -Path $deskKey -Name 'FontSmoothingType'        -Value $fsType   -Type DWord
Set-ItemProperty -Path $deskKey -Name 'FontSmoothingGamma'       -Value $fsGamma  -Type DWord
Set-ItemProperty -Path $deskKey -Name 'FontSmoothingOrientation' -Value $fsOrient -Type DWord

$avalonVals = 'GammaLevel','EnhancedContrastLevel','GrayscaleEnhancedContrastLevel','ClearTypeLevel','PixelStructure','TextContrastLevel'
Get-ChildItem 'HKCU:\Software\Microsoft\Avalon.Graphics' -ErrorAction SilentlyContinue | ForEach-Object {
    $disp = $_.PSChildName
    $bSec = $ini["Avalon_$disp"]
    if ($bSec -and $bSec['Existed'] -eq '1') {
        foreach ($v in $avalonVals) {
            if ($bSec["Has_$v"] -eq '1' -and $bSec[$v]) {
                Set-ItemProperty -Path $_.PSPath -Name $v -Value ([int]$bSec[$v]) -Type DWord -ErrorAction SilentlyContinue
            } else {
                Remove-ItemProperty -Path $_.PSPath -Name $v -ErrorAction SilentlyContinue
            }
        }
    } else {
        foreach ($v in $avalonVals) { Remove-ItemProperty -Path $_.PSPath -Name $v -ErrorAction SilentlyContinue }
        if ($bSec -and $bSec['Existed'] -eq '0' -and ((Get-Item $_.PSPath).Property.Count -eq 0)) {
            Remove-Item -Path $_.PSPath -ErrorAction SilentlyContinue
        }
    }
}
Add-Type -Namespace SaeotManual -Name NativeSpi -MemberDefinition @'
[System.Runtime.InteropServices.DllImport("user32.dll", SetLastError=true)]
public static extern bool SystemParametersInfoW(uint uiAction, uint uiParam, System.IntPtr pvParam, uint fWinIni);
'@ -ErrorAction SilentlyContinue
[void][SaeotManual.NativeSpi]::SystemParametersInfoW(0x200D, 0, [IntPtr]$fsGamma,  1)
[void][SaeotManual.NativeSpi]::SystemParametersInfoW(0x2013, 0, [IntPtr]$fsOrient, 1)
[void][SaeotManual.NativeSpi]::SystemParametersInfoW(0x200B, 0, [IntPtr]$fsType,   1)
[void][SaeotManual.NativeSpi]::SystemParametersInfoW(0x004B, ([uint32]($fsSmooth -ne '0')), [IntPtr]::Zero, 3)

# 5단계: Firefox / Gecko 프로필 마커 제거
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

# 6단계: 설치 · 런타임 레지스트리 · PATH · 바로가기 제거
@(
    'HKLM:\SOFTWARE\saeot',
    'HKLM:\SOFTWARE\WOW6432Node\saeot',
    'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\saeot',
    'HKLM:\SOFTWARE\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall\saeot',
    'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\App Paths\saeot_cli.exe',
    'HKCU:\Software\saeot',
    'HKCU:\Software\Classes\AppUserModelId\saeot.Desktop'
) | ForEach-Object { Remove-Item -Path $_ -Recurse -Force -ErrorAction SilentlyContinue }

$pathsToStrip = @($InstallDir)
if ($SourceDir) { $pathsToStrip += (Join-Path $SourceDir 'dist') }
$normStrip = $pathsToStrip | Where-Object { $_ } | ForEach-Object { $_.Trim().TrimEnd('\').ToLowerInvariant() }
foreach ($envKey in 'HKLM:\SYSTEM\CurrentControlSet\Control\Session Manager\Environment','HKCU:\Environment') {
    if (-not (Test-Path $envKey)) { continue }
    $curPath = (Get-Item $envKey).GetValue('Path', $null, 'DoNotExpandEnvironmentNames')
    if ($null -eq $curPath) { continue }
    $parts = ($curPath -split ';') | Where-Object { $_ -and ($normStrip -notcontains $_.Trim().TrimEnd('\').ToLowerInvariant()) }
    $joined = $parts -join ';'
    if ($joined -ne $curPath) { Set-ItemProperty -Path $envKey -Name 'Path' -Value $joined -Type ExpandString }
}
Remove-Item "$env:ProgramData\Microsoft\Windows\Start Menu\Programs\새옷 (Saeot).lnk" -Force -ErrorAction SilentlyContinue

# 7단계: 폴더 삭제 (잠긴 DLL이 남으면 재부팅 후 재실행)
$dirsToDelete = @($InstallDir, "$env:ProgramData\saeot", "$env:LOCALAPPDATA\saeot", "$env:TEMP\saeot-upgrade")
if ($SourceDir -and (Test-Path $SourceDir)) {
    if ($DeleteWholeSourceRepo) {
        $dirsToDelete += $SourceDir
    } else {
        $dirsToDelete += @(
            (Join-Path $SourceDir 'build'),
            (Join-Path $SourceDir 'dist'),
            (Join-Path $SourceDir 'src\ui\packages'),
            (Join-Path $SourceDir 'src\ui\obj'),
            (Join-Path $SourceDir 'src\ui\bin')
        )
    }
}
$dirsToDelete | Where-Object { $_ -and (Test-Path $_) } |
    ForEach-Object { Remove-Item -Path $_ -Recurse -Force -ErrorAction SilentlyContinue }
Get-ChildItem $env:TEMP -Directory -Filter 'saeot-*-ui-*' -ErrorAction SilentlyContinue |
    Remove-Item -Recurse -Force -ErrorAction SilentlyContinue

# 잔여 항목 점검
Write-Host "`n=== 수동 제거 완료 · 잔여 항목 점검 ===" -ForegroundColor Cyan
Write-Host "  작업 스케줄러 (\saeot): $((schtasks /Query /TN '\saeot\SaeotService' 2>$null) -ne $null)"
Write-Host "  HKLM/HKCU saeot 키 존재: $((Test-Path 'HKLM:\SOFTWARE\saeot') -or (Test-Path 'HKCU:\Software\saeot'))"
Write-Host "  ClearType 설정: Smooth=$((Get-ItemProperty $deskKey).FontSmoothing), Type=$((Get-ItemProperty $deskKey).FontSmoothingType), Gamma=$((Get-ItemProperty $deskKey).FontSmoothingGamma)"
Write-Host "  잔여 폴더: $(@($dirsToDelete | Where-Object { $_ -and (Test-Path $_) }) -join ', ')"
Write-Host "  (잔여 폴더가 있으면 재부팅 후 해당 폴더만 삭제하세요.)" -ForegroundColor Green
```

</details>

---

*Copyright © 2026-2027 sky923 (새옷 · saeot) · MIT License*
