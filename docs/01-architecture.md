# saeot 시스템 아키텍처 (System Architecture)

## 1. 핵심 설계 목표

| 영역 | 목표 | 구현 |
|---|---|---|
| **지원 환경** | Windows 10/11 전 아키텍처·배율·테마 | `x64`·`x86(WoW64)`·`ARM64` 네이티브, Per-Monitor DPI v2, 다크/라이트, WinUI 3/AppContainer |
| **렌더링 품질** | ClearType 배제·균일 그레이스케일 | FreeType 2.13.3 무힌팅, 광학 스템 다크닝, 분수 서브픽셀, 감마 블렌딩, 컬러 이모지(`COLRv1`/`sbix`/`CBDT`) |
| **API 커버리지** | 레거시·모던·콘솔·다국어 통합 | GDI·Uniscribe·DirectWrite(`DWriteCore`)·Direct2D·GDI+(`PARGB`)·`conhost.exe`·레거시 타이틀바·`SYMBOL_CHARSET`·8슬롯 폴백 |
| **경량·안전성** | 유휴 CPU 0% · OS 파일 무수정 | `SetWinEventHook` 주입, 제로카피 매핑, 커널 샌드박스 존중, `LastErrorGuard`, SEH 서킷 브레이커, `Ctrl+Alt+Shift+F12` 복구 |

---

## 2. 전체 시스템 아키텍처

```mermaid
flowchart TB
    subgraph CTRL["사용자 제어 계층"]
        TRAY["saeot_tray.exe\n트레이 아이콘(ClearType↔초선명) · saeot.Desktop\nWinUI 3 설정·미리보기·진단 · F12"]
        CLI["saeot_cli.exe\nstatus · fontsub · system · install · uninstall"]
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
        DLOG["saeot_diag.jsonl\n전체 시도 이력 (선택)"]
        ELOG["saeot_errors.jsonl\nWARN · ERROR · FAULT 전용"]
    end

    TRAY <-->|"락-프리 읽기 / 설정 쓰기"| IPC
    CLI <-->|"상태 조회 / 제어"| IPC
    SVCE <-->|"활성 상태 · 텔레메트리"| IPC
    SVCE -->|"x64 / ARM64 주입"| HOOK
    SVCE -->|"x86 감지 시 호출"| H32
    H32 -->|"x86 주입"| HOOK
    IPC -.->|"O(1) 원자적 상태 조회"| HOOK
    HOOK --> API --> SEH --> ENG
    SVCE --> DLOG
    HOOK --> DLOG
    SEH -->|"실패 분리 기록"| ELOG
    ELOG -.->|"실시간 실패 알림"| IPC
```

---

## 3. 런타임 동작 시퀀스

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
        Parent->>App: 아키텍처(IsWow64Process2) & 샌드박스 검사
        Parent->>App: QueueUserAPC(LoadLibraryW) 후 ResumeThread
    else 외부 실행 GUI 창 또는 가시 conhost.exe
        App->>Svc: WinEvent (CREATE/SHOW/FG) 또는 500ms 델타 스윕
        Svc->>Svc: 제외목록 · 비가시 CUI · 커널 샌드박스(CIG/ACG/Win32k/Untrusted) 판별
        Svc->>App: LoadLibraryW 원격 주입 (x86은 saeot_helper32 위임)
    end

    App->>Hook: DllMain -> DeferredInitThread (MH_ApplyQueued 일괄 활성화)
    Hook->>IPC: enabled & config 원자적 확인 (읽기 전용 샌드박스 보호)
    App->>Hook: GDI / ScriptTextOut / DirectWrite / D2D / GDI+ 텍스트 호출
    Hook->>Hook: FreeType 래스터화 (이모지 · 심볼 · 다국어 폴백)

    alt 예외(SEH) 또는 렌더링 실패 발생
        Hook->>IPC: ReportDiagFailure + 프로세스 로컬 서킷 브레이커 작동
        Hook->>App: 즉시 Windows 순정 API 폴백 (크래시 차단)
        IPC-->>Tray: 실시간 알림 배너 & 오류 코드 해설 표시
    end
```

---

## 4. 모듈 구성

| 디렉터리 | 산출물 | 책임 |
|---|---|---|
| `src/common/` | `saeot_common.lib` | 공유 메모리 IPC v2, INI 저장(`saeot.ini`·`font_sub.ini`·`mac_input.ini`), 투명 NFD→NFC 조합·매핑 엔진(`saeot_nfd`), 3단계 폰트 교체·순환/누락 영역 엔진, 셸 아이콘 오버레이(`saeot_system_icons`), macOS 키 입력(94종·서브워드), 새옷 전용 성능 텔레메트리 IPC(`saeot_perf_ipc`), JSONL 진단 로거 및 5개 언어 해설, EBDT/무힌팅 미러, 커널 샌드박스 탐지, `Avalon.Graphics` 백업/복원 |
| `src/engine/` | `saeot_engine.lib` | FreeType 2.13.3 정적 엔진, 제로카피 매핑, 스템 다크닝, 분수 서브픽셀 캐시, 감마 LUT 블렌더, 컬러 이모지(`COLRv1`/`COLRv0`/`sbix`/`CBDT`), `FT_ENCODING_MS_SYMBOL`, 8슬롯 다국어 폴백 |
| `src/hook/` | `saeot_hook64.dll`<br>`saeot_hook32.dll`<br>`saeot_hookarm64.dll` | 외부 DLL 0개(`/MT`). GDI/Uniscribe, DirectWrite(`dwrite`/`DWriteCore`/Typographic), Direct2D 1.1+, GDI+(`PARGB`), 조기 APC, `LastErrorGuard`, `LoadLibraryExW`+`LdrRegisterDllNotification`, 레거시 타이틀바 오버레이 |
| `src/service/` | `saeot_svc.exe`<br>`saeot_helper32.exe` | 이벤트 기반 인젝터, BFS 트리·가시 `conhost.exe`/인터랙티브 MSI 선별 주입, 샌드박스·안티치트 필터, `Avalon.Graphics`/EBDT 동기화, 실험적 `macOS 키 입력 지원`(`WH_KEYBOARD_LL` + STA UIA) |
| `src/ui/` | `saeot_tray.exe` | WinUI 3(C++/WinRT) 설정 창·트레이. 시스템 테마 컬러·상시 깊이 그림자, 실시간 FreeType 미리보기·NFD→NFC 및 클립보드 NFD 감시(`AddClipboardFormatListener`)·호환성 예외 리스트(코멘트), 3탭 폰트 교체(`*` 교체 배지), 시스템 디자인 설정(셸 아이콘), 3탭 `macOS 키 입력 지원(실험적)`, 3탭 통합 스크롤 `진단 · 로그`(로그·새옷 전용 성능 모니터·EBDT 미러 캐시), `일반`(업데이트 통합·자동 확인 배지·개발자 링크), 트레이 오류 붉은 `!` 배지, `Ctrl+Alt+Shift+F12` |
| `src/setup/` | `saeot_setup.exe` | UAC 자체 압축 해제(LZMS) 설치·제거 패키지. 약관 동의(`/S`), 경로 지정, AppContainer/LPAC ACL, 설치 메타데이터·`PATH`·시작 메뉴 등록 및 완전 제거 |
| `src/cli/` | `saeot_cli.exe` | `status [--brief\|--font]`, `nfd-render`, `nfd-clipboard`, `fontsub`, `system`, `macinput`, `channel`/`update`/`upgrade`, `install`/`uninstall` |
| `scripts/` | `build.ps1`, `setup-build-env.ps1` | x64/x86/ARM64 빌드·핫스왑(ACL 유지) 및 `*-setup.exe`/ZIP/SHA256 패키징 |
| `tests/` | `saeot_tests.exe` | **288항목** 자동화 검증 스위트 (비관리자 Medium-IL 무권한 실행 — IPC, FreeType/이모지/심볼, GDI/Uniscribe/DirectWrite/D2D/GDI+/EBDT, 투명 NFD→NFC·터미널(WT PowerShell/Git Bash·conhost)·단독 Git Bash(`mintty`)·클립보드 NFD 감지, 타이틀바·`conhost.exe`·`wt.exe`, 폰트 교체·`dlig` 가드·고정폭 보호·순환 차단, 셸 아이콘, 멀티 모니터·혼합 DPI·언인스톨러, 7-Zip APC·Office/Excel·JetBrains JBR 외부 FreeType 호환, 앱별 Grayscale AA 감지/전환, 성능 모니터·오류 알림·설정 창 통합, macOS 키 입력) |

---

## 5. 핵심 설계 원칙

| 원칙 | 구현 | 효과 |
|---|---|---|
| **외부 런타임 0개** | `/MT` 정적 CRT + `FreeType`/`MinHook` 정적 링크, 핵심 시스템 DLL만 정적 의존 | AppContainer·LPAC·임의 경로에서 로드 실패 없음 |
| **OS 파일 무수정** | 파일 패치 0바이트, 메모리 API 후킹만 수행 | `enabled = 0` 시 0.001초 내 순정 복귀 |
| **제로카피 & 이벤트 기반** | `PAGE_READONLY` 매핑 공유 + `SetWinEventHook(OUTOFCONTEXT)` + `MsgWaitForMultipleObjects` | 사설 RAM 90%+ 절감, 유휴 CPU `0.00%` |
| **무암시 TLS & `LastError` 보존** | 훅 DLL 내 `thread_local`/지역 `static` 배제, `TlsAlloc` + `LastErrorGuard` | 조기 주입 `gs:[0x58]` 크래시 및 `LastError` 변질 차단 |

---

*Copyright © 2026-2027 sky923 (새옷 · saeot) · MIT License*
