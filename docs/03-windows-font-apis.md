# Windows 11 폰트 렌더링 API 후킹 및 보안 경계 명세

## 1. Windows 11 API 계층별 후킹 라우팅 맵

```mermaid
flowchart TD
    APP["대상 프로세스 텍스트 출력"] --> L1["GDI\ngdi32.dll + gdi32full.dll"]
    APP --> L2["Uniscribe\nusp10.dll / gdi32full.dll"]
    APP --> L3["DirectWrite\ndwrite.dll + DWriteCore.dll"]
    APP --> L4["Direct2D / GDI+\nd2d1.dll · gdiplus.dll"]
    APP --> L5["레거시 타이틀바\nuser32.dll"]

    L1 -->|"ExtTextOutW/A · TextOutW/A\nPolyTextOutW · GetGlyphOutlineW/A\nGetFontData(EBDT 마스킹)"| GDI_CORE["RenderGdiTextCore_Impl\nGM_ADVANCED XFORM · 32비트 DIB 알파\nSYMBOL_CHARSET · 8슬롯 다국어 폴백"]
    L2 -->|"ScriptTextOut"| NOGID{"psa->fNoGlyphIndex?"}
    NOGID -->|"1 (Batang/Gulim/ChooseFont)"| CHAR_MODE["원본 UTF-16 코드포인트 모드\n(ETO_GLYPH_INDEX 해제)"]
    NOGID -->|"0 (정상 셰이핑)"| GID_MODE["글리프 인덱스 모드\n(단색 이모지 -> 컬러 승격)"]
    CHAR_MODE --> GDI_CORE
    GID_MODE --> GDI_CORE

    L3 -->|"CreateGlyphRunAnalysis 0/2/3\nBitmapRenderTarget::DrawGlyphRun\nCreateRenderingParams\nLocalFontFileLoader(EBDT 미러)"| DW_CORE["SaeotGlyphRunAnalysis\n무힌팅 1x1/3x1 텍스처\n합성 이탤릭(m21) · Variable 축"]
    L4 -->|"SetTextAntialiasMode\nGdipSetTextRenderingHint\nGdipDrawString"| GDI_CORE
    L5 -->|"DefWindowProc/ShowWindow/SetWindowText\nWH_CALLWNDPROCRET(conhost 드래그)"| TB_CORE["WTNCA_NODRAWCAPTION\n클릭-투과 ARGB 오버레이"]

    GDI_CORE --> FT["MacOSFreeTypeEngine"]
    DW_CORE --> FT
    TB_CORE --> FT
```

---

## 2. 렌더링 계층별 후킹 상세 표

| 계층 | 후킹 대상 모듈 · API | 대표 적용 앱 | 핵심 처리 사항 |
|---|---|---|---|
| **GDI** | `gdi32full.dll` + `gdi32.dll`: `ExtTextOutW/A`, `TextOutW/A`, `PolyTextOutW`, `GetGlyphOutlineW/A`, `GetFontData` | 클래식 Win32, MFC(`SQL Server Profiler`), Qt GDI(`P4V`·`OBS`·`Wireshark`), `conhost.exe`, CAD | `GetTextFaceW` 실제 실현 폰트명 반영, `HFONT` + 54바이트 `'head'` 2차 캐시, `GM_ADVANCED` `XFORM`·`lfWidth != 0`·가변 `wght`, `SYMBOL_CHARSET`(`FT_ENCODING_MS_SYMBOL`), DBCS `lpDx` 가드, 32비트 XRGB/반투명 ARGB 알파 계약 보존 |
| **Uniscribe** | `gdi32full.dll` / `usp10.dll`: `ScriptTextOut` | `DrawTextW`, `DrawThemeTextEx`, `ChooseFont`, ListBox/Menu, `conhost.exe` 한글·이모지 | **`psa->fNoGlyphIndex == 1` 시 `ETO_GLYPH_INDEX` 해제**(`Batang`/`Dotum`/`Gulim` 깨짐 원천 차단), `HasColorGlyph` 검증 기반 단색→컬러 이모지 승격, 논리 RTL 안전 통과 |
| **DirectWrite** | `dwrite.dll` + `DWriteCore.dll`: `Factory0~3`, `FontFace0~3`, `BitmapRenderTarget`, `LocalFontFileLoader`, `RenderingParams` | 탐색기, 설정, Windows Terminal, WinUI 3, Firefox, Electron, Qt 6, Office/Scintilla/Sublime Text | 다중 VTable(최대 4종), `@font-face` 지문 검증, `IDWriteFontFace5` 가변 축, 수평 전단(`m21`), 탑다운 `IDWriteBitmapRenderTarget` + `GdiFlush()`, `EBDT` 마스킹 및 `ebdt_cache` 미러 리다이렉션 |
| **Direct2D / GDI+** | `d2d1.dll`: 팩토리/디바이스/컨텍스트 + `SetTextAntialiasMode`(slot 34)<br>`gdiplus.dll`: `GdipSetTextRenderingHint`, `GdipDrawString` | WinUI 3, 모던 Win32, .NET WinForms | DXGI 레이스-프리 배치 후킹(`MH_QueueEnableHook`), ClearType 차단 및 단일행 `StringFormat`·`SYMBOL_CHARSET`·이모지 GDI+ 텍스트 FreeType 라우팅 |
| **프로세스 · 로더** | `CreateProcessW/A`, `LoadLibraryExW`, `ntdll!LdrRegisterDllNotification` | `P4V`→`P4Merge`, 동적 플러그인 로드 앱 | GUI 자식 `WinMain` 이전 `QueueUserAPC` 주입(`IsWow64Process2` 런타임 아키텍처 대조로 `.NET AnyCPU` 교차 APC 차단), 로더 락 데드락 방지 락 순서, `LastErrorGuard` |
| **레거시 타이틀바** | `user32.dll` (`DefWindowProcW/A`, `DefDlgProcW`, `ShowWindow`, `SetWindowTextW/A`) + 스레드 `WH_CALLWNDPROCRET` | Regedit, `conhost.exe`, MFC/WinForms 대화상자 | `dwm.exe` 무접촉, `WTNCA_NODRAWCAPTION` + 클릭-투과 ARGB 오버레이, DWM 최대화 애니메이션 260ms 동기화 |

---

## 3. Chrome · Edge · WebView2 (CIG) 이중 보정 및 한자 전용 `glyf` 보강 흐름

```mermaid
flowchart LR
    CFG["saeot 설정 변경\n프리셋 · 크로미움 보강(off|hanja|all)\n힌팅 · EBDT 무시"] --> SVC["saeot_svc.exe"]
    SVC -->|"1. EBDT 제거 + 무힌팅 gasp(0x000A)\n+ 선택적 한자 전용 glyf 광학 획 보강"| CACHE["%ProgramData%\\saeot\\ebdt_cache\\ & unhint_cache\\\n원본 C:\\Windows\\Fonts 무수정\nAppContainer + LPAC ACL"]
    SVC -->|"2. 모드별 모니터 감마·대비 동기화\n(hanja/off: 균형 1.73 | all: 전역 1.26)"| AVALON["HKCU\\...\\Avalon.Graphics\\DISPLAY*\nGammaLevel · EnhancedContrast\nClearTypeLevel · PixelStructure"]

    CACHE -->|"IDWriteLocalFontFileLoader 후킹"| BROWSER["비-CIG 브라우저 호스트\nmsedge.exe / chrome.exe\n(UI는 FreeType 직접 적용)"]
    BROWSER -->|"DWriteFontProxy Mojo IPC\n+ CreateRenderingParams 동기화"| CIG["CIG 보호 웹 렌더러\n(--type=renderer, DLL 미주입)"]
    AVALON -->|"Skia + DirectWrite 공식 참조"| CIG
```

---

## 4. Windows 11 보안 경계 및 프로세스 분류 정책

| 보안 경계 / 프로세스 유형 | 감지 기준 | `saeot` 처리 방식 |
|---|---|---|
| **AppContainer / LPAC (WinUI 3 · UWP)** | `TokenIsAppContainer` / Low IL (`0x1000`) | `saeot_hook*.dll`에 `S-1-15-2-1`·`S-1-15-2-2` RX ACL 자동 부여(핫스왑 유지), `Global\SaeotSharedControl_v2` 읽기 전용 보호 |
| **CIG (`MicrosoftSignedOnly` / `StoreSignedOnly`)** | `GetProcessMitigationPolicy(ProcessSignaturePolicy)` | DLL 미주입(`CIG (Avalon)` 표시), `Avalon.Graphics` + `ebdt_cache` 미러 공급 (`LowerToken()` 레이스 사후 재검사 포함) |
| **Win32kLockdown / Untrusted (`IL=0x0`)** | `DisallowWin32kSystemCalls` 또는 `SECURITY_MANDATORY_UNTRUSTED_RID` | Firefox 콘텐츠 등 커널 잠금 샌드박스 안전 건너뜀(`SANDBOX (Lock)` 표시; 부모·WebRender GPU는 정상 후킹) |
| **가시 vs 헤드리스 콘솔 호스트** | `EnumThreadWindows` 기반 `ConsoleWindowClass` 가시성 | 실제 화면 표시 `conhost.exe`만 선별 주입, 백그라운드 ConPTY는 `HEADLESS` 유지 |
| **자체 내장 래스터라이저** | Qt `-platform windows:fontengine=freetype`, Blender/ImGui 등 | OS 폰트 API 미경유로 훅 경계 외 (`saeot_cli diagnose`로 엔진 확인 가능) |

---

## 5. WinUI (Windows 11 최신 앱) 지원 범위 상세 안내

Windows 11의 최신 기본 앱(파일 탐색기, 메모장, Windows Terminal, 설정 등)과 최신 Windows App SDK 기반 앱들은 **WinUI 2 / UWP / XAML Islands / WinUI 3**를 사용합니다. 새옷은 이 앱들의 내부 엔진과 샌드박스 권한을 고려해 아래와 같이 동작합니다.

### 5.1 앱 유형별 적용 범위 (한눈에 보기)

| WinUI 앱 유형 | 대표 예시 | 적용 방식 | 사용자 참고 사항 |
|---|---|---|---|
| **일반 최신 WinUI 3 앱** | Windows App SDK 기반 서드파티 앱(비패키지 / 일반 패키지) | **FreeType 직접 적용** (`DWriteCore.dll` + `dwrite.dll` + `d2d1.dll`) | 설치 시 자동 부여되는 AppContainer 권한으로 별도 설정 없이 macOS 글꼴·색 번짐 제거·실시간 ON/OFF 적용 |
| **Windows 11 기본 최신 앱 (WinUI 2 / XAML Islands)** | 파일 탐색기, 메모장, Windows Terminal, Windows 설정(`SystemSettings.exe`) 등 | **FreeType 직접 적용** (`dwrite.dll` + `d2d1.dll` + `CoreWindow` 탐지) | `ApplicationFrameHost` 내부의 실제 `CoreWindow` 창까지 자동 탐지하며, `GetLastError()` 보존 및 DXGI 충돌 방지 적용 |
| **강력한 보안 잠금(CIG / PPL)이 걸린 일부 스토어·시스템 앱** | Microsoft Store(`WinStore.App.exe`) 등 Microsoft/Store 서명 강제 앱 | **OS 공식 보정만 적용** (DLL 미주입) | Windows 보안을 약화시키지 않기 위해 훅을 주입하지 않고 `Avalon.Graphics` 감마·대비와 폰트 스무딩 보정만 안전하게 적용 |
| **WinUI 앱 내부의 웹 화면 (WebView2)** | WinUI 앱 안에 삽입된 웹 페이지 영역 | **OS 공식 보정 + 폰트 미러** (Chrome/Edge와 동일) | WebView2 렌더러는 Chromium CIG 샌드박스이므로 `Avalon.Graphics` + `unhint_cache`/`ebdt_cache` 미러로 보정 |
| **필수 시스템 핵심 호스트** | 잠금 화면(`LockApp.exe`), 작업 관리자(`Taskmgr.exe`), `dwm.exe`, `sihost.exe` | **의도적 제외** | OS 안정성 보호를 위해 후킹 대상에서 원천 제외 |

### 5.2 동작 원리 및 실사용 팁

- **별도 수동 설정 불필요**: 설치 마법사(`saeot_setup.exe`)와 `saeot_svc.exe`가 훅 DLL에 `ALL APPLICATION PACKAGES`(`S-1-15-2-1`)·`ALL RESTRICTED APPLICATION PACKAGES`(`S-1-15-2-2`) 읽기·실행 권한을 자동 부여하고, 공유 메모리(`Global\SaeotSharedControl_v2`)도 AppContainer에서 안전하게 읽을 수 있도록 구성합니다.
- **이미 켜 둔 WinUI 앱은 재시작 권장**: 새옷을 켜기 전에 이미 열려 있던 탐색기·메모장·WinUI 앱은 시작 시 만든 글자 캐시(글리프 아틀라스)를 유지할 수 있습니다. 앱을 한 번 닫았다가 다시 열면 모든 글자에 깔끔하게 반영됩니다.
- **특수 텍스트 안전 폴백**: 세로쓰기(`isSideways`), 임의 회전(`m12 != 0`) 텍스트, 아웃라인 없는 비트맵 전용 컬러 이모지는 깨짐을 막기 위해 Windows 기본 DirectWrite로 자동 처리됩니다.
- **전 아키텍처 동일 지원**: `x64`, `x86`, `ARM64` 빌드 모두 `DWriteCore.dll` 및 AppContainer 지원이 동일하게 포함됩니다.
