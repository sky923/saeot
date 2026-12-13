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

## 3. 순정 복구 경로 (4가지)

| 수단 | 실행 방법 | 비고 |
|---|---|---|
| **전역 단축키** | `Ctrl + Alt + Shift + F12` | 메뉴 없이 0.001초 즉시 복원 |
| **트레이 메뉴** | 트레이 아이콘(`옷`) 우클릭 → `Windows 기본으로 일시 전환` / `트레이 아이콘만 닫기 (엔진 유지)` / `새옷 완전히 끄기 (엔진·트레이 종료)` | 상황별 전용 알림(`완전 종료됨`·`일시 중지됨`·`트레이 닫힘`) 및 비동기 무효화로 프리징·유령 아이콘 0 |
| **CLI 제거** | `saeot_cli uninstall` | 관리자 실행 중이면 관리자 PowerShell에서 자동 시작 작업·레지스트리까지 완전 복원 |
| **시스템 앱 제거** | Windows 설정 → 앱 → `새옷 (saeot)` 제거 (`saeot_setup.exe /UNINSTALL`) | `saeot_cli uninstall` 수행 후 설치 파일·레지스트리·PATH·시작 메뉴 일괄 정리 |

---

## 4. 필수 제외 프로세스 목록 (Built-in Exclusion List)

| 분류 | 제외 대상 프로세스 | 이유 |
|---|---|---|
| **핵심 OS · 커널** | `System`, `Registry`, `smss`, `csrss`, `wininit`, `winlogon`, `services`, `lsass`, `lsaiso`, `svchost`, `dwm`, `fontdrvhost`, `sihost`, `ctfmon`, `LogonUI`, `LockApp`, `Taskmgr`, `audiodg` | 시스템 안정성 및 PPL 보호 |
| **보안 · 안티치트** | `MsMpEng`, `NisSrv`, `SecurityHealthService`, `SgrmBroker`, `EasyAntiCheat*`, `start_protected_game`, `BEService*`, `BEClient*`, `BELauncher`, **`*_be.exe`/`*_eac.exe`/`*_zk.exe`/`*_uc.exe`**, `ExecPubg`/`TslGame*`, `vgtray`/`vgc`/`vgm`, `EAAntiCheat*`, `SGuard64`, `faceit*`, `gamemon*`, `xhunter1`, `xxd-0.xem` + **게임 폴더 내 `BattlEye\`/`EasyAntiCheat\`/`BEClient_x64.dll`/형제 `*_BE.exe` 자동 감지 & 부모 계보 격리** | 보안 제품, 안티치트 런처 및 보호 게임 프로세스를 `CreateProcess` 조기 APC·`saeot_svc`·`DllMain` 3중 경로에서 원천 제외 (추가로 `ObRegisterCallbacks` 핸들 권한 박탈 감지 유지) |
| **콘솔 호스트 (선별)** | `conhost.exe`, `OpenConsole.exe` | 헤드리스 ConPTY 제외, 화면에 표시된 `ConsoleWindowClass`만 선별 주입 |
| **CLI · 빌드 · 백그라운드** | `cmd`, `pwsh`, `powershell`, `git`, `p4`, `node`, `python`, `cl`, `link`, `ninja`, `cmake`, `msbuild`, `SearchIndexer`, `RuntimeBroker`, `backgroundTaskHost`, `WmiPrvSE`, `dllhost`, `TiWorker`, `TrustedInstaller`, `WerFault` + 비가시 CUI 창 자동 필터 | 불필요한 주입 방지 및 유휴 CPU 0% 유지 |
| **사용자 지정** | `%ProgramData%\saeot\saeot.ini`의 `[ExcludeProcesses]` | 사용자가 원하는 특정 앱 개별 제외 |
