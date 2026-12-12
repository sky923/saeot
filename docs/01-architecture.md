# saeot 시스템 아키텍처 (System Architecture)

## 1. 개요

**saeot**는 **Windows 11**의 기본 폰트 렌더링 엔진(ClearType / GDI / DirectWrite / Direct2D / GDI+)을 **FreeType 기반의 macOS CoreGraphics/CoreText 스타일 렌더링 엔진**으로 실시간 대체하는 시스템입니다.

핵심 목표는 다음 네 가지입니다.

1. **Windows 11 완벽 지원**: x64 및 x86(WoW64) 프로세스, 고해상도(HiDPI) 모니터, 다크 모드, Windows 11 24H2/26H2(`gdi32full.dll`, `dwrite.dll`, `d2d1.dll`, AppContainer/WinUI 3, 레거시 Win32 타이틀바 포함) 환경을 지원합니다.
2. **ClearType 완전 배제 & macOS 동일 렌더링**: Windows ClearType의 힌팅(Grid-Fitting)과 3배 수평 RGB LCD 서브픽셀 방식을 사용하지 않고, FreeType의 무힌팅(Unhinted) 윤곽선, 광학 스템 다크닝(Stem Darkening / Font Smoothing), 적응형 서브픽셀 위치 보정(Fractional Positioning), macOS 감마 보정 알파 블렌딩 및 풀컬러 이모지(`COLRv1`/`COLRv0`/`sbix`/`CBDT`)를 구현합니다.
3. **전 계층 폰트 API 대체 및 일반화된 GUI·폰트 엔진 자동 탐지**: GDI(`ExtTextOutW/A`, `TextOutW/A`, `PolyTextOutW`, **`GetGlyphOutlineW/A`**, `GM_ADVANCED` `XFORM`, `lfWidth != 0`, `GetTextFaceW` 논리 폰트 치환 해소), Uniscribe(`ScriptTextOut`), DirectWrite(`dwrite.dll` + **`DWriteCore.dll`**, `IDWriteFactory/1/2/3`, `IDWriteFontFace/1/2/3::GetRecommendedRenderingMode`, `CreateFontFaceFromHdc` 선행 프로빙, **`IDWriteBitmapRenderTarget::DrawGlyphRun`**), Direct2D 1.0/1.1+(`ID2D1DeviceContext`, `SetTextAntialiasMode`), GDI+(`GdipSetTextRenderingHint`, `StringFormat` 포함 단일행 `GdipDrawString`), `LoadLibraryExW` + **`ntdll!LdrRegisterDllNotification`** 지연 로드 감지, 레거시 Win32 타이틀바(`WTNCA_NODRAWCAPTION` + 클릭-투과 ARGB 오버레이)를 포괄합니다. 또한 앱 이름 하드코딩 대신 **PE 헤더(`IMAGE_SUBSYSTEM_WINDOWS_GUI`) + 로드 모듈 분류기(`saeot_process_probe`) + `CreateProcessW/A` `QueueUserAPC` 조기 주입**으로 `P4V`·`P4Merge`·고속 기동 Qt/Win32/WPF/Electron/CEF/QtWebEngine 앱과 손자 프로세스까지 첫 프레임 전에 자동 적용하며, CIG 보호 렌더러는 모니터별 `Avalon.Graphics` 및 EBDT 제거 미러로 안전하게 보정합니다.
4. **초경량 이벤트 기반 동작 & 무중단 안전 복구**: OS 제로 카피 파일 매핑 폰트 공유, `SetWinEventHook` 이벤트 기반 GUI 선별 인젝션(유휴 CPU 0.00%), 동적 상태 아이콘(초록/회색/주황), 그리고 `Ctrl+Alt+Shift+F12` 긴급 복구·안전 모드 자동 감지·SEH 서킷 브레이커·워치독을 통해 언제든 즉시 Windows 순정 렌더링으로 100% 되돌릴 수 있습니다.

---

## 2. 전체 아키텍처 다이어그램

```
+---------------------------------------------------------------------------+
|                         사용자 제어 및 관리 계층                           |
|                                                                           |
|   +------------------------+        +--------------------------------+    |
|   |   saeot_tray.exe     |        |        saeot_cli.exe         |    |
|   | - 동적 상태 아이콘     |        | - on / off / status / style    |    |
|   |   (초록/회색/주황)     |        | - gui / stop                   |    |
|   | - 상태 배너 & 프리뷰   |        | - install / uninstall          |    |
|   | - 긴급 복구 단축키     |        | - 실행 권한 자동 진단 및 안내  |    |
|   |   (Ctrl+Alt+Shift+F12) |        |                                |    |
|   +-----------+------------+        +----------------+---------------+    |
|               |                                      |                    |
+---------------+--------------------------------------+--------------------+
                |  Lock-Free Read / Safe Write         |
                v                                      v
+---------------------------------------------------------------------------+
|           전역 공유 메모리 제어 블록 (Global\saeotSharedControl_v1)       |
|  - enabled / emergencyKill / generation   - serviceElevated / displayEpoch  |
|  - saeotConfig (macOS 파라미터 + enableTitlebarEmoji)                   |
|  - cigProtectedProcesses (CIG 보호 Chromium 렌더러 실시간 집계)          |
|  - 읽기 전용 매핑(AppContainer/LPAC 샌드박스) 쓰기 자동 차단 + 배치      |
+---------------------------------------------------------------------------+
                ^                                      ^
                | (O(1) 나노초 단위 상태 확인)         |
+---------------+--------------------+   +-------------+--------------------+
|       saeot_svc.exe              |   |    타겟 GUI 프로세스 (x64/x86)   |
| - 로그온 자동시작 (최고 권한 권장) |   | +------------------------------+ |
| - SetWinEventHook (OUTOFCONTEXT)   |   | | saeot_hook64.dll / 32.dll  | |
|   -> 글로벌 WH_CBT 제거, CPU 0%    |   | | (FreeType + MinHook 정적링크)| |
| - GUI/UWP/브라우저 렌더러 선별주입 |   | |                              | |
| - CLI/컴파일러/백그라운드 원천제외 |   | | [API Hook Layer]             | |
| - AppContainer ACL 자동 설정       |   | |  - GDI / gdi32full / Script  | |
| - 안전모드 / 워치독 / 우회키 감시  |   | |  - DirectWrite (Factory0~3)  | |
+------------------------------------+   | |  - Direct2D 1.1+ / GDI+      | |
                                         | |  - Legacy Titlebar Overlay   | |
                                         | |         |                    | |
                                         | |         v                    | |
                                         | | [SEH Circuit Breaker]        | |
                                         | |         |                    | |
                                         | |         v                    | |
                                         | | [saeot Core Engine]        | |
                                         | |  - Zero-Copy Mapped Fonts    | |
                                         | |  - FreeType 2.13.3 + Emoji   | |
                                         | |  - Stem Darkening / Subpixel | |
                                         | |  - Fast Luma Gamma Blend LUT | |
                                         | +------------------------------+ |
                                         +----------------------------------+
```

---

## 3. 모듈 구성

| 디렉터리 / 타겟 | 결과물 | 역할 |
|---|---|---|
| `src/common/` | `saeot_common.lib` | 공유 메모리 IPC(`SaeotSharedControl` v2, 진단 실패 실시간 알림 및 읽기 전용 안전 보호 포함), INI 설정, **구조화 JSONL 진단 로거(`saeot_diag`: 전체 시도 `saeot_diag.jsonl` / 오류 전용 `saeot_errors.jsonl` 분리 및 한/영 오류 코드 쉬운 해설 엔진)**, EBDT 미러 캐시, 일반화 PE 서브시스템·렌더링 모듈 분류기 및 가시 `ConsoleWindowClass` 스레드 탐지기(`saeot_process_probe`), 권한 감지, 제외 프로세스 목록, 안전 모드/워치독/`Avalon.Graphics`·ClearType 무손실 백업/복원 |
| `src/engine/` | `saeot_engine.lib` | FreeType 2.13.3 정적 링크 기반 macOS 엔진 (제로 카피 OS 파일 매핑 폰트 로더, 스템 다크닝, 적응형 X/Y 분수 서브픽셀 캐시, 고속 감마 블렌더, COLRv1/COLRv0/sbix/CBDT 컬러 이모지, CJK 폴백) |
| `src/hook/` | `saeot_hook64.dll`<br>`saeot_hook32.dll`<br>`saeot_hookarm64.dll` | 외부 DLL 의존성 제로의 인젝션 후킹 DLL. GDI(`ExtTextOut`/`TextOut`/`PolyTextOut`/`GetGlyphOutline`/`GetFontData`/`GM_ADVANCED` `XFORM`, 32비트 XRGB·반투명 ARGB DIB 알파 계약 보존, `SYMBOL_CHARSET` 네이티브 패스스루), Uniscribe, DirectWrite(`dwrite.dll`+`DWriteCore.dll`, `Factory0~3`+`FontFace0~3`+`LocalFontFileLoader`+탑다운 `BitmapRenderTarget`), DXGI 레이스-프리 Direct2D 1.1+, GDI+, `CreateProcessW/A` GUI 자식 조기 주입(`process_hook`, `QueueUserAPC`), 일괄 훅 활성화(`MH_ApplyQueued`), Win32 `TlsAlloc` 무암시TLS 상태 관리 + **`LastErrorGuard` 전역 `GetLastError()` 보존**, `LoadLibraryExW`+`LdrRegisterDllNotification`, DWM 애니메이션 동기화 레거시 Win32 타이틀바 오버레이(`titlebar_hook`) 및 SEH 서킷 브레이커 |
| `src/service/` | `saeot_svc.exe`<br>`saeot_helper32.exe` | `SetWinEventHook(OUTOFCONTEXT)` + 500ms 신규 GUI 델타 스윕 + 손자 포함 프로세스 트리(BFS) + 가시 `conhost.exe`/`OpenConsole.exe` 선별 인젝션 + **커널 샌드박스(CIG·Win32kLockdown·Untrusted) / 비가시 CUI / 종료 레이스 사전·사후 필터링** 기반 초경량 일반화 인젝터 (지수 백오프 및 로더 락 중복 주입 방지, `LowerToken()` 레이스 및 핫스왑 ACL 자가 복구, `Avalon.Graphics`/EBDT 미러 동기화, 32비트 헬퍼 온디맨드 실행) |
| `src/tray/` | `saeot_tray.exe` | Per-Monitor DPI v2 동적 스케일링, `TaskbarCreated` 수신(UIPI 허용) + 로그온 지연 재시도(`Shell_NotifyIconW` 500ms 자동 재등록), 상태 배지 아이콘(초록/회색/주황), 상태 배너 + **실시간 호환성 문제 감지 알림 배너**, 필수 픽셀 옵션, **전용 커스텀 Win32 모달 창(폰트별 EBDT 미러 상태 검사기 · 진단 로그/오류 코드 해설 검사기)**, 사용자 약관 안내, `WM_DISPLAYCHANGE` 전역 캐시 동기화, `Ctrl+Alt+Shift+F12` 단축키 |
| `src/cli/` | `saeot_cli.exe` | 간결한 CLI 컨트롤러 (`on`, `off`, `status`, `diagnose [필터]`, **`logs [clear]`**, **`terms`**, `style`, `pixel`, `hinting`, `subpixel`, `lcdfilter`, `ebdt`, `lang`, `reset`, `gui`, `stop`, `install`, `uninstall`), 권한 안내 및 UTF-8/UTF-16 네이티브 출력 |
| `scripts/` | `build.ps1`, `install.ps1`<br>`uninstall.ps1`, `restore-native.ps1` | 권한 자동 진단 배너 및 AppContainer/LPAC(`S-1-15-2-1`/`S-1-15-2-2`) ACL이 포함된 통합 빌드, 설치, 제거 및 독립 순정 복구 스크립트 |
| `tests/` | `saeot_tests.exe` | **197개** 자동화 검증 스위트 (커널 샌드박스 정책 분류기[CIG/Win32kLockdown/Untrusted], `Hook_LoadLibraryExW`/`TlsGetValue` `GetLastError()` 보존 회귀 [`SystemSettings.exe` NULL 역참조 재현], 구조화 JSONL 진단·`saeot_errors.jsonl` 분리·한/영 오류 코드 해설·실시간 IPC 알림·실험적 버전 사용자 약관, PE/모듈 일반화 분류, `conhost.exe`/`OpenConsole.exe` 가시성 게이팅 및 `GdiEngine` 풀컬러 이모지, `DefWindowProcW` 우회 `WM_WINDOWPOSCHANGED` 타이틀바 드래그 추적, `shellext.dll`/`gdiplus.dll` 로더-락 데드락 회귀, `CreateProcessW` `QueueUserAPC` 조기 주입, Factory0 `ALIASED` 1x1 계약, 32비트 DIB 알파 보존·`SYMBOL_CHARSET`, Sublime Text 2x 탑다운 `IDWriteBitmapRenderTarget`, EBDT 미러 캐시·CIG 리다이렉션, `GetGlyphOutlineW/A`·`GM_ADVANCED` `XFORM`, Chrome `SHARED`/Avalon 단조 보정, 150% DPI 정렬, 픽셀 모드 & 힌팅, Variable Font, 타이틀바 DWM 애니메이션 동기화 라이브 테스트) |

---

## 4. 핵심 설계 원칙

### 4.1 제로 외부 런타임 의존성 (Zero External DLL Dependencies)
후킹 DLL(`saeot_hook64.dll`, `saeot_hook32.dll`)은 시스템 내 임의의 프로세스(특수 작업 디렉터리, 샌드박스, AppContainer 포함)에 로드됩니다. 따라서:
- C/C++ 런타임은 `/MT` (정적 링크)로 빌드합니다.
- `FreeType`과 `MinHook`도 모두 정적 라이브러리(`.lib`)로 링크합니다.
- DLL이 동적으로 의존하는 것은 Windows 핵심 시스템 DLL(`kernel32.dll`, `user32.dll`, `gdi32.dll`, `advapi32.dll`)뿐이며, `dwrite.dll`/`d2d1.dll`/`gdiplus.dll` 등은 대상 프로세스가 해당 DLL을 로드할 때(`LoadLibraryExW` 지연 후킹 포함) 안전하게 후킹합니다.

### 4.2 시스템 파일 무변경 (Zero System File Modification)
Windows의 `gdi32.dll`, `dwrite.dll` 등의 시스템 파일을 패치하거나 교체하지 않습니다. 모든 대체 작업은 메모리 내(In-Memory) API 후킹으로만 동작하며, 공유 메모리의 `enabled` 플래그를 `0`으로 바꾸는 순간 **0.001초 이내에 모든 프로세스가 100% 순정 Windows 렌더링으로 복귀**합니다.

### 4.3 다중 아키텍처 동시 지원 (x64 + x86 WoW64)
Windows 11은 64비트 OS이지만 많은 기존 Win32 앱, 유틸리티가 32비트(WoW64)로 동작합니다. `saeot_svc.exe`(x64)는 64비트 GUI 프로세스에는 `saeot_hook64.dll`을 직접 인젝션하고, 32비트 GUI 프로세스가 감지될 때만 `saeot_helper32.exe`를 온디맨드로 호출해 `saeot_hook32.dll`을 인젝션합니다(상시 백그라운드 헬퍼 폴링 없음).

### 4.4 초경량 성능 설계 (Zero-Copy & Event-Driven)
- **제로 카피 OS 파일 매핑**: 시스템 폰트(`malgun.ttf`, `segoeui.ttf`, `seguiemj.ttf` 등)를 `PAGE_READONLY` 파일 매핑으로 공유하여 프로세스마다 수십 MB 폰트를 복사하지 않고 OS 페이지 캐시의 단일 물리 메모리를 공유합니다(**사설 RAM 90% 이상 절감**).
- **이벤트 기반 선별 인젝션**: 글로벌 `WH_CBT` 훅과 2초 전체 프로세스 폴링을 제거하고 `SetWinEventHook(WINEVENT_OUTOFCONTEXT)` + `MsgWaitForMultipleObjects`로 전환하여 유휴 CPU **0.00%**를 유지하며, CLI/컴파일러/인덱서/백그라운드 워커에는 인젝션하지 않습니다.
- **락-프리 & 배치 핫패스**: 설정 버전 원자적 검사(0 락), 텔레메트리 32회 배치 플러시(CPU 코어 간 캐시라인 경합 제거), 불투명 GDI 그리기 시 GPU 리드백 `BitBlt` 생략, 비동기 화면 갱신(`RDW_UPDATENOW` 제거)을 적용합니다.
