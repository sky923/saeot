# 안전 장치 및 순정 복구 시스템 (Safety & Recovery Architecture)

시스템 전역 폰트 렌더링 엔진은 탐색기(Explorer), 로그인 화면, 터미널 등 OS의 모든 텍스트 출력에 관여합니다. 따라서 **어떤 상황에서도 화면이 깨지거나 시스템 사용이 불가능해지지 않도록** 다층 방어(Defense-in-Depth) 안전 수단을 설계했습니다.

---

## 1. 7단계 안전 장치 체계

### ① O(1) 즉시 전역 토글 (Instant Native Passthrough)
- 모든 후킹된 프로세스는 공유 메모리 `Global\SaeotSharedControl_v2`의 `atomic<uint32_t> enabled` 및 `emergency_kill` 플래그를 참조합니다.
- 비활성화 시 모든 GDI / DirectWrite / Direct2D / GDI+ 후크는 **단 하나의 원자적 정수 비교 후 즉시 원본 Windows API로 분기**합니다.
- 앱 재시작이나 로그오프 없이 즉시 100% Windows 순정 렌더링으로 돌아옵니다.

### ② 글로벌 긴급 복구 단축키 (Emergency Kill Switch Hotkey)
- **`Ctrl + Alt + Shift + F12`**
- `saeot_tray.exe`가 시스템 전역 단축키로 등록합니다.
- 글자가 안 보이거나 화면이 이상할 때 메뉴를 찾을 필요 없이 단축키를 누르면 즉시:
  1. 공유 메모리의 `emergency_kill = 1`, `enabled = 0` 설정
  2. 모든 창에 `WM_SETTINGCHANGE` / `RedrawWindow` 브로드캐스트하여 즉시 순정 폰트로 재그리기
  3. 백업해둔 Windows 순정 ClearType 및 모니터별 `HKCU\Software\Microsoft\Avalon.Graphics` 레지스트리 설정을 원본 그대로 무손실 복원(최초 적용 시 존재하지 않던 키/값은 자동 정리)

### ③ 안전 모드 자동 비활성화 (Safe Mode Auto-Bypass)
- `saeot_svc.exe`, `saeot_tray.exe`, `saeot_hook*.dll` 모두 초기화 시 `GetSystemMetrics(SM_CLEANBOOT)`를 확인합니다.
- 반환값이 `0`이 아니면(안전 모드 또는 네트워킹 사용 안전 모드) **즉시 모든 동작을 중단**하고 순정 상태로 유지합니다.

### ④ 부팅 시 수동 우회 키 (Boot-Time Bypass Key)
- Windows 로그인 직후 **`Left Ctrl + Left Shift`** 키를 누르고 있으면 `saeot_svc.exe`와 `saeot_tray.exe`가 이를 감지하여 `enabled = 0` (순정 안전 대기 모드)로 시작합니다.

### ⑤ 프로세스별 SEH 예외 격리 및 서킷 브레이커 (Per-Process Circuit Breaker)
- 모든 후킹 엔트리 포인트(`Hook_ExtTextOutW`, `saeotGlyphRunAnalysis::CreateAlphaTexture` 등)는 Win32 Structured Exception Handling (`__try / __except`)으로 감싸져 있습니다.
- 만약 손상된 폰트 파일이나 특정 앱의 비표준 메모리 상태로 인해 예외(Access Violation 등)가 발생하면:
  1. 예외를 안전하게 포착하여 **앱이 크래시하지 않도록 방지**합니다.
  2. 해당 프로세스 내부의 로컬 서킷 브레이커(`g_processCircuitBroken = true`)를 작동시켜 **그 프로세스의 모든 후킹을 영구 우회**합니다.
  3. 즉시 원본 Windows 순정 API를 호출하여 정상적으로 글자를 출력합니다.
  4. 전체 렌더링 시도 로그는 `%ProgramData%\saeot\logs\saeot_diag.jsonl`에, 경고·오류·SEH 예외 등 **문제가 발생한 내역은 별도의 오류 전용 파일 `%ProgramData%\saeot\logs\saeot_errors.jsonl`**에 JSONL 형식으로 분리 기록합니다(권한 제한 프로세스에서는 `%LOCALAPPDATA%\saeot\logs\`로 자동 폴백).
  5. 오류 기록 즉시 공유 메모리(`SaeotSharedControl` v2)의 진단 알림 에폭이 갱신되어, 설정 창 배너와 트레이 알림이 사용자에게 호환성 문제 발생을 즉시 알리고 **진단 로그 검사 창**에서 Win32/HRESULT/SEH 오류 코드의 쉬운 해설을 제공합니다.

### ⑥ 부팅 크래시 루프 워치독 (Crash-Loop Watchdog)
- `saeot_svc.exe`는 시작 시 `%ProgramData%\saeot\watchdog.state`에 타임스탬프와 비정상 종료 횟수를 기록합니다.
- 60초 이내에 3회 이상 비정상 종료(정상 종료 마커 없이 재시작)가 감지되면, 서비스가 자동으로 **안전 우회 모드(`enabled = 0`)**로 진입하여 무한 크래시 루프를 차단합니다.

### ⑦ 시스템 파일 무변경 & 다중 복구 수단
- OS 시스템 파일(`C:\Windows\System32\*`)은 단 1바이트도 수정하지 않습니다.
- 다음 4가지 경로 중 어느 것으로든 순정 복구가 가능합니다:
  1. **단축키**: `Ctrl + Alt + Shift + F12`
  2. **트레이 메뉴**: 트레이 아이콘 우클릭 → `macOS 폰트 끄기 (Windows 기본)` 또는 `긴급 복구` / `saeot 완전 중지`
  3. **CLI 도구**: `saeot_cli.exe off` 또는 `saeot_cli.exe stop` 또는 `saeot_cli.exe uninstall` (기존 `disable`/`emergency-stop` 별칭 호환)
  4. **독립 PowerShell 스크립트**: `scripts\restore-native.ps1` (saeot 바이너리가 전혀 없어도 서비스 중지, 작업 스케줄러 제거, 백업된 순정 ClearType 및 `Avalon.Graphics` 레지스트리 완전 복원 수행)
- `BroadcastSystemFontRefresh()`는 비동기 무효화(`RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_FRAME`, 동기 `RDW_UPDATENOW` 미사용)를 사용하여 전환 시 데스크톱 프리징 없이 즉시 복귀합니다.
- 샌드박스/AppContainer 읽기 전용 공유 메모리 매핑(`IsReadOnly() == true`)에서는 텔레메트리 쓰기를 수행하지 않아 `0xC0000005` 예외를 원천 방지합니다.
- **Win32 `GetLastError()` 무결성 보존 (`LastErrorGuard`, v1.4.11)**: `TlsGetValue()`는 성공 시 호출 스레드의 `TEB->LastErrorValue`를 무조건 `0`(`ERROR_SUCCESS`)으로 초기화합니다. `ReadHookTlsBits`/`WriteHookTlsBits`와 `Hook_LoadLibraryExW`·`OnLdrDllNotification`·타이틀바/프로세스 훅 전역에 `LastErrorGuard`를 적용해, `SystemSettings.exe`(`SystemSettings.DataModel.dll`)처럼 실패 시 `GetLastError() == ERROR_MOD_NOT_FOUND(126)`을 검사해 폴백 분기를 타는 OS·UWP·Win32 앱이 오동작하거나 NULL 역참조로 크래시하지 않도록 보장합니다.
- **커널 샌드박스 정책 사전·사후 감지 (`QueryProcessKernelSandboxBlock`, v1.4.12)**: `saeot_svc.exe`는 인젝션 전과 실패 직후 모두 `ProcessSignaturePolicy`(CIG `MicrosoftSignedOnly`/`StoreSignedOnly`), `ProcessSystemCallDisablePolicy`(`DisallowWin32kSystemCalls` / Win32kLockdown — Firefox 콘텐츠 프로세스 등), `TokenIntegrityLevel`(`SECURITY_MANDATORY_UNTRUSTED_RID` / `USER_LOCKDOWN`)를 검사해 OS 커널이 비서명 DLL 로드를 차단하는 샌드박스 프로세스를 안전하게 건너뜁니다. Chromium/Edge/Electron의 `LowerToken()` 레이스와 단명 CUI 도구(`vswhere.exe` 등)의 비가시 COM 창·정상 종료 레이스까지 걸러내 불필요한 원격 스레드 생성과 오탐 오류를 원천 차단합니다(`saeot_cli diagnose`에 `CIG (Avalon)` / `SANDBOX (Lock)` 구분 표시).

---

## 2. 필수 제외 프로세스 목록 (Built-in Exclusion List)

시스템 안정성, 보안(PPL/안티치트), 그리고 **초경량 메모리/CPU 유지**를 위해 다음 프로세스들은 설정과 무관하게 항상 인젝션 및 후킹에서 제외됩니다:
- 핵심 OS 프로세스: `System`, `Registry`, `smss.exe`, `csrss.exe`, `wininit.exe`, `winlogon.exe`, `services.exe`, `lsass.exe`, `lsaiso.exe`, `svchost.exe`, `dwm.exe`, `fontdrvhost.exe`, `sihost.exe`, `ctfmon.exe`, `LogonUI.exe`, `Taskmgr.exe`, `audiodg.exe`
- **콘솔 호스트 가시성 선별 게이팅 (`conhost.exe` / `OpenConsole.exe`, v1.4.9)**: 백그라운드 헤드리스 ConPTY 및 숨김 콘솔 호스트는 주입하지 않고(`saeot_cli diagnose`에 `HEADLESS` 표시), 실제 화면에 표시된 `ConsoleWindowClass` 창(`cmd`/`pwsh` 실행 창)을 소유한 호스트 프로세스만 선별 인젝션합니다.
- 보안/백신/안티치트 프로세스: `MsMpEng.exe`, `NisSrv.exe`, `SecurityHealthService.exe`, `SgrmBroker.exe`, `EasyAntiCheat.exe`, `BEService.exe`, `vgtray.exe`, `vgc.exe`
- saeot 자체 프로세스: `saeot_svc.exe`, `saeot_helper32.exe`, `saeot_cli.exe`, `saeot_tray.exe`
- 헤드리스 CLI / 컴파일러 / 인덱서 / 백그라운드 워커: `cmd.exe`, `pwsh.exe`, `powershell.exe`, `git.exe`, `ssh.exe`, `node.exe`, `python.exe`, `pythonw.exe`, `cl.exe`, `link.exe`, `lib.exe`, `ninja.exe`, `cmake.exe`, `msbuild.exe`, `mspdbsrv.exe`, `SearchIndexer.exe`, `SearchProtocolHost.exe`, `SearchFilterHost.exe`, `RuntimeBroker.exe`, `backgroundTaskHost.exe`, `WmiPrvSE.exe`, `dllhost.exe`, `TiWorker.exe`, `TrustedInstaller.exe`, `MoUsoCoreWorker.exe`, `smartscreen.exe`, `msiexec.exe`, `spoolsv.exe`, `WerFault.exe`, `wermgr.exe`
- 사용자가 `%ProgramData%\saeot\saeot.ini`의 `[ExcludeProcesses]`에 추가한 임의의 앱 (예: 특정 게임, 안티치트 런처 등)
