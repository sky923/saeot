# saeot 시스템 아키텍처 (System Architecture)

## 1. 핵심 목표 요약

| 영역 | 설계 목표 | 구현 방식 |
|---|---|---|
| **지원 환경** | Windows 11 전 아키텍처·배율·테마 | `x64` · `x86(WoW64)` · `ARM64` 네이티브, Per-Monitor DPI v2, 다크/라이트, WinUI 3/AppContainer |
| **렌더링 품질** | ClearType 배제 & macOS 동일 질감 | FreeType 2.13.3 무힌팅, 광학 스템 다크닝, 분수 서브픽셀, 감마 인식 블렌딩, 컬러 이모지(`COLRv1`/`sbix`/`CBDT`) |
| **전 계층 커버리지** | 레거시부터 모던·콘솔·다국어까지 | GDI · Uniscribe · DirectWrite(`DWriteCore`) · Direct2D · GDI+ · `conhost.exe` · 레거시 타이틀바 · `SYMBOL_CHARSET` · 8슬롯 다국어 폴백 |
| **경량·안전성** | 유휴 CPU 0% · 시스템 파일 무수정 | `SetWinEventHook` 이벤트 기반 주입, 제로카피 파일 매핑, 커널 샌드박스 존중, `LastErrorGuard`, SEH 서킷 브레이커, `Ctrl+Alt+Shift+F12` 즉시 복구 |

---

## 2. 전체 시스템 아키텍처

```mermaid
flowchart TB
    subgraph CTRL["사용자 제어 계층"]
        TRAY["saeot_tray.exe\n순정 '옷' 트레이(ClearType↔초선명) · saeot.Desktop\n자체 렌더링(ApplyToTray) · EBDT/진단 창 · F12"]
        CLI["saeot_cli.exe\ninstall · uninstall"]
    end

    IPC[("공유 메모리 IPC\nGlobal\\SaeotSharedControl_v2\nenabled · config · generation · displayEpoch\ncigProtected · ebdtMirrors · diagAlertEpoch")]

    subgraph SVC["백그라운드 인젝션 데몬"]
        SVCE["saeot_svc.exe\nSetWinEventHook · 500ms 델타 스윕 · BFS 트리\n커널 샌드박스 필터 · Avalon/EBDT 동기화"]
        H32["saeot_helper32.exe\n32비트 WoW64 온디맨드 주입"]
    end

    subgraph TARGET["대상 GUI 프로세스 (x64 / x86 / ARM64)"]
        HOOK["saeot_hook*.dll (/MT 정적 링크, 외부 DLL 0개)"]
        API["API 훅 계층\nGDI · Uniscribe · DirectWrite · D2D · GDI+\nCreateProcess 조기 APC · 타이틀바 오버레이"]
        SEH["안전 보호 계층\nLastErrorGuard · SEH 서킷 브레이커"]
        ENG["MacOSFreeTypeEngine\n제로카피 폰트 매핑 · 스템 다크닝\n컬러 이모지 · 8슬롯 다국어 폴백"]
    end

    subgraph LOGS["로컬 진단 로그 (외부 전송 없음)"]
        DLOG["saeot_diag.jsonl\n전체 시도·정상 이력"]
        ELOG["saeot_errors.jsonl\nWARN · ERROR · FAULT 전용"]
    end

    TRAY <-->|"락-프리 읽기 / 설정 쓰기"| IPC
    CLI <-->|"상태 조회 / 제어"| IPC
    SVCE <-->|"활성 상태 · 텔레메트리"| IPC
    SVCE -->|"x64 / ARM64 주입"| HOOK
    SVCE -->|"x86 감지 시 온디맨드 호출"| H32
    H32 -->|"x86 주입"| HOOK
    IPC -.->|"O(1) 원자적 상태·설정 조회"| HOOK
    HOOK --> API --> SEH --> ENG
    SVCE --> DLOG
    HOOK --> DLOG
    SEH -->|"실패 시 분리 기록"| ELOG
    ELOG -.->|"실시간 실패 알림"| IPC
```

---

## 3. 실제 런타임 동작 프로세스 (탐지 → 주입 → 렌더링 → 장애 알림)

```mermaid
sequenceDiagram
    participant App as 새 Windows GUI 앱
    participant Parent as 부모 프로세스 (훅 활성)
    participant Svc as saeot_svc.exe
    participant Hook as saeot_hook*.dll
    participant IPC as SharedControl v2
    participant Tray as saeot_tray.exe

    alt 후킹된 부모가 동일 아키텍처 GUI 자식 실행
        Parent->>App: CreateProcessW (CREATE_SUSPENDED)
        Parent->>App: 런타임 아키텍처(IsWow64Process2) & 샌드박스 검사
        Parent->>App: QueueUserAPC(LoadLibraryW) 후 ResumeThread
    else CLI/외부에서 실행된 새 GUI 창 또는 가시 conhost.exe
        App->>Svc: WinEvent (CREATE/SHOW/FG) 또는 500ms 델타 스윕
        Svc->>Svc: 제외목록 · 비가시 CUI · 커널 샌드박스(CIG/Win32k/Untrusted) 판별
        Svc->>App: LoadLibraryW 원격 주입 (x86은 saeot_helper32 위임)
    end

    App->>Hook: DllMain -> DeferredInitThread (MH_ApplyQueued 일괄 활성화)
    Hook->>IPC: enabled & config 원자적 확인 (읽기 전용 샌드박스 보호)
    App->>Hook: GDI / ScriptTextOut / DirectWrite / D2D / GDI+ 텍스트 호출
    Hook->>Hook: FreeType macOS 래스터화 (이모지 · 심볼 · 다국어 폴백)

    alt 예외(SEH) 또는 렌더링 실패 발생
        Hook->>IPC: ReportDiagFailure + 프로세스 로컬 서킷 브레이커 작동
        Hook->>App: 즉시 Windows 순정 API 폴백 (크래시 차단)
        IPC-->>Tray: 실시간 호환성 알림 배너 & 오류 코드 쉬운 해설 표시
    end
```

---

## 4. 모듈 구성

| 디렉터리 | 주요 산출물 | 핵심 책임 |
|---|---|---|
| `src/common/` | `saeot_common.lib` | 공유 메모리 IPC v2, INI 설정 영구 저장(`saeot.ini` · `font_sub.ini` · `mac_input.ini`), 3단계 폰트 교체 및 순환·누락 영역 엔진(`saeot_font_sub`), macOS 키 입력 94종 단축키·서브워드 경계·연속 입력 추적기(`saeot_mac_input`), 구조화 JSONL 진단 로거(`saeot_diag.jsonl`/`saeot_errors.jsonl`) & 한/영 오류 코드 해설, EBDT/무힌팅 미러 캐시, PE/모듈/커널 샌드박스/가시 콘솔 탐지기(`saeot_process_probe`), 워치독·`Avalon.Graphics` 백업/복원 |
| `src/engine/` | `saeot_engine.lib` | FreeType 2.13.3 정적 링크 macOS 엔진, 제로카피 파일 매핑 로더, 광학 스템 다크닝, X/Y 분수 서브픽셀 캐시, 감마 LUT 블렌더, 컬러 이모지(`COLRv1`/`COLRv0`/`sbix`/`CBDT`), `FT_ENCODING_MS_SYMBOL`, 8슬롯 다국어 폴백 캐스케이드 |
| `src/hook/` | `saeot_hook64.dll`<br>`saeot_hook32.dll`<br>`saeot_hookarm64.dll` | 외부 DLL 의존성 0개(`/MT`). GDI/Uniscribe(`ScriptTextOut` `fNoGlyphIndex` 준수·`SYMBOL_CHARSET`·`GetGlyphOutline`·`XFORM`), DirectWrite(`dwrite`/`DWriteCore`·`BitmapRenderTarget`·EBDT 미러), Direct2D 1.1+, GDI+, `CreateProcess` 조기 APC(`IsWow64Process2` 검증), `LastErrorGuard`, `LoadLibraryExW`+`LdrRegisterDllNotification`, 레거시 타이틀바 Smart 1:1 Lockstep + DWM Handoff, `SaeotSetProcessEnabled` 프로세스 단위 실시간 토글 |
| `src/service/` | `saeot_svc.exe`<br>`saeot_helper32.exe` | 이벤트 기반 초경량 일반화 인젝터, BFS 프로세스 트리·가시 `conhost.exe` 선별 주입, 커널 샌드박스(CIG/`Win32kLockdown`/`Untrusted`)·비가시 CUI·정상 종료/`LowerToken()` 레이스 필터링, `Avalon.Graphics`/EBDT 미러 동기화, **실험적 `macOS 키 입력 지원` 엔진(`mac_input_engine`: `WH_KEYBOARD_LL` + STA UIA · 비활성/안티치트 시 훅 완전 해제)** |
| `src/ui/` | `saeot_tray.exe` | Windows 11 **WinUI 3 (C++/WinRT Self-Contained)** 설정 창 & 트레이 컨트롤러. 라이트/다크 자동 테마, 실시간 FreeType 미리보기, 크롬 스타일 연결형 3탭 폰트 교체, **크롬 스타일 2탭 `macOS 키 입력 지원 (실험적 기능)`**, EBDT 미러·진단 로그·업데이트 채널, `AppUserModelID(saeot.Desktop)` 알림, `Ctrl+Alt+Shift+F12` 단축키 |
| `src/setup/` | `saeot_setup.exe` | UAC 관리자 권한 자체 압축 해제(Windows LZMS) 설치·제거 패키지. 약관 동의 페이지(조용한 설치 `/S` 시에도 자동 동의 + 화면 표시), 설치 경로 지정(기본 `C:\Program Files\saeot`), AppContainer/LPAC ACL, `HKLM\SOFTWARE\saeot`·`Uninstall`·`PATH`·시작 메뉴 등록 및 `saeot_cli install`/`uninstall` 연동 |
| `src/cli/` | `saeot_cli.exe` | `status [--brief\|--font]`, `fontsub`, **`macinput` (실험적)**, `channel`/`update`/`upgrade`, `install`/`uninstall` 기반 제어·진단·복구 유틸리티 |
| `scripts/` | `build.ps1`, `setup-build-env.ps1` | x64/x86/ARM64 통합 빌드·핫스왑(AppContainer/LPAC ACL 자동 유지) 및 `*-setup.exe` / ZIP / SHA256 패키징 |
| `tests/` | `saeot_tests.exe` | **163항목** 핵심 기능·회귀 자동화 검증 스위트 (IPC, 공식 설치 경로 검증, 설정/약관, FreeType/이모지/심볼, GDI/DirectWrite/Direct2D/UxTheme/Skia/EBDT, 타이틀바 1:1 Lockstep/DWM Handoff/`WS_EX_LAYERED`, `conhost.exe`, `LastError` 보존, 3단계 폰트 교체·누락 영역·무한 순환 차단, **macOS 키 입력 94종 단축키(`⌥`)·서브워드 이동/삭제(`←/→/BS/Del`)·연속 입력 추적기·안티치트 가드**, 분리형 진단 로깅) |

---

## 5. 핵심 설계 원칙

| 원칙 | 구현 세부 | 효과 |
|---|---|---|
| **제로 외부 런타임** | `/MT` 정적 CRT + `FreeType`/`MinHook` 정적 링크, 핵심 시스템 DLL(`kernel32`/`user32`/`gdi32`/`advapi32`)만 정적 의존 | 임의 작업 디렉터리·AppContainer·LPAC 프로세스에서도 로드 실패 없음 |
| **시스템 파일 무변경** | OS 파일 패치 0바이트, 메모리 내 API 후킹만 수행 | `enabled = 0` 전환 시 0.001초 내 Windows 11 순정 100% 복귀 |
| **제로카피 & 이벤트 기반** | `PAGE_READONLY` 파일 매핑 폰트 공유 + `SetWinEventHook(OUTOFCONTEXT)` + `MsgWaitForMultipleObjects` | 사설 RAM 90%+ 절감, 유휴 CPU `0.00%` |
| **무암시 TLS & `LastError` 보존** | `saeot_hook` 내 `thread_local`/함수 지역 `static` 배제, Win32 `TlsAlloc` + 전역 `LastErrorGuard` | 조기 주입 스레드 `gs:[0x58]` 크래시 및 `SystemSettings.exe` `LastError` 변질 원천 차단 |
