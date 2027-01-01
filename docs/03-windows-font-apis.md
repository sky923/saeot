# Windows 폰트 렌더링 API 후킹 및 보안 경계 명세

## 1. API 계층별 후킹 라우팅 맵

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
    L4 -->|"SetTextAntialiasMode\nGdipSetTextRenderingHint\nGdipDrawString (PARGB)"| GDI_CORE
    L5 -->|"DefWindowProc/ShowWindow/SetWindowText\nWH_CALLWNDPROCRET(conhost 드래그)"| TB_CORE["WTNCA_NODRAWCAPTION\n클릭-투과 ARGB 오버레이"]

    GDI_CORE --> FT["MacOSFreeTypeEngine"]
    DW_CORE --> FT
    TB_CORE --> FT
```

---

## 2. 렌더링 계층별 후킹 상세

| 계층 | 후킹 모듈 · API | 대표 적용 앱 | 핵심 처리 |
|---|---|---|---|
| **GDI** | `gdi32full.dll` + `gdi32.dll`: `ExtTextOutW/A`, `TextOutW/A`, `PolyTextOutW`, `GetTextExtentPoint32W/ExPointW`, `GetGlyphOutlineW/A`, `GetFontData` | Win32, MFC, Qt GDI(`P4V`·`OBS`·`Wireshark`), `conhost.exe`, CAD | 실현 폰트명(`GetTextFaceW`), `'head'` 2차 캐시, 투명 NFD→NFC 조합, `XFORM`·`lfWidth`·가변 `wght`, `SYMBOL_CHARSET`, DBCS `lpDx` 가드, 32비트 DIB 알파·밑줄/취소선 보존 |
| **Uniscribe** | `gdi32full.dll` / `usp10.dll`: `ScriptShape`, `ScriptShapeOpenType`, `ScriptTextOut` | `DrawTextW`, `DrawThemeTextEx`, `ChooseFont`, ListBox/Menu, `conhost.exe` | `ScriptShape*` 투명 NFD→NFC 조합·원본 클러스터 매핑 보존, `fNoGlyphIndex == 1` 시 `ETO_GLYPH_INDEX` 해제(`Batang`/`Gulim` 보호), 단색→컬러 이모지 승격, RTL 통과 |
| **DirectWrite** | `dwrite.dll` + `DWriteCore.dll`: `Factory0~6`, `FontCollection2`, `FontSet/4`, `FontFallback/Builder`, `TextAnalyzer::GetGlyphs`, `BitmapRenderTarget`, `LocalFontFileLoader` | 탐색기, 설정, Terminal, WinUI 3, Firefox, Electron, Qt 6, Office/Sublime | 다중 VTable, `MapCharacters`/`GetGlyphs` 투명 NFD→NFC 프록시·클러스터 매핑, Typographic 폰트·크기 치환, `IDWriteFontFace5` 가변 축, `BitmapRenderTarget` 알파 보존, `ALIASED` 보존, `EBDT`/`unhint_cache` 미러 |
| **Direct2D** | `d2d1.dll`: 팩토리·디바이스(ID2D1Device2/4 정확한 슬롯)·컨텍스트, `DrawText`(slot 27), `DrawTextLayout`(slot 28), `SetTextAntialiasMode`(slot 34) | WinUI 3, 모던 Win32 | 글리프 래스터화는 DirectWrite(FreeType)에 위임하고, D2D 계층에서 배치 후킹으로 ClearType 차단(그레이스케일 강제)과 컬러 이모지(`ENABLE_COLOR_FONT`) 활성화 |
| **GDI+** | `gdiplus.dll`: `GdipSetTextRenderingHint`, `GdipDrawString`, `GdipGetImageGraphicsContext`, `GdipDeleteGraphics` | .NET WinForms, `Samsung Settings`, `Excel`, 레거시 도구 | 이미지 기반 `Graphics`를 `PixelFormat32bppPARGB` 오프스크린 합성(크로마키 검은 테두리 차단), Metafile/프린터 네이티브 보존 |
| **프로세스 · 로더** | `CreateProcessW/A`, `LoadLibraryExW`, `ntdll!LdrRegisterDllNotification` | `P4V`→`P4Merge`, 동적 플러그인 앱 | `WinMain` 전 `QueueUserAPC` 주입(`IsWow64Process2` 검증), 로더 락 안전 순서, `LastErrorGuard` |
| **레거시 타이틀바** | `user32.dll` (`DefWindowProc`, `DefDlgProc`, `ShowWindow`, `SetWindowText`) + `WH_CALLWNDPROCRET` | Regedit, `conhost.exe`, MFC/WinForms | `dwm.exe` 무접촉, `WTNCA_NODRAWCAPTION` + ARGB 오버레이, 애니메이션 연동 DWM 인계 |

---

## 3. Chrome · Edge · WebView2 (CIG) 이중 보정 및 한자 `glyf` 보강

```mermaid
flowchart LR
    CFG["saeot 설정 변경\n프리셋 · 크로미움 보강(off|hanja|all)\n힌팅 · EBDT 무시"] --> SVC["saeot_svc.exe"]
    SVC -->|"1. EBDT 제거 + 무힌팅 gasp(0x000A)\n+ 선택적 한자 전용 glyf 광학 획 보강"| CACHE["%ProgramData%\\saeot\\ebdt_cache\\ & unhint_cache\\\n원본 C:\\Windows\\Fonts 무수정\nAppContainer + LPAC ACL"]
    SVC -->|"2. 모드별 모니터 감마·대비 동기화\n(hanja/off: 균형 1.73 | all: 전역 1.26)"| AVALON["HKCU\\...\\Avalon.Graphics\\DISPLAY*\nGammaLevel · EnhancedContrast\nClearTypeLevel · PixelStructure"]

    CACHE -->|"IDWriteLocalFontFileLoader 후킹"| BROWSER["비-CIG 브라우저 호스트\nmsedge.exe / chrome.exe\n(네이티브 UI만 FreeType 직접 적용\nWebUI·WebView2는 CIG 렌더러)"]
    BROWSER -->|"DWriteFontProxy Mojo IPC\n+ CreateRenderingParams 동기화"| CIG["CIG 보호 웹 렌더러\n(--type=renderer, DLL 미주입)"]
    AVALON -->|"Skia + DirectWrite 공식 참조"| CIG
```

---

## 4. 보안 경계 및 프로세스 분류 정책

| 경계 / 프로세스 유형 | 감지 기준 | 처리 방식 |
|---|---|---|
| **AppContainer / LPAC (WinUI 3 · UWP)** | `TokenIsAppContainer` / Low IL (`0x1000`) | 훅 DLL에 `S-1-15-2-1`·`S-1-15-2-2` RX ACL 부여, `Global\SaeotSharedControl_v2` 읽기 전용 보호 |
| **CIG (`MicrosoftSignedOnly` / `StoreSignedOnly`) · ACG (`ProhibitDynamicCode`)** | `GetProcessMitigationPolicy(ProcessSignaturePolicy / ProcessDynamicCodePolicy)` | DLL 미주입(`CIG (Avalon)` / ACG 우회), `Avalon.Graphics` + 미러 공급(`LowerToken()` 재검사 포함) |
| **Win32kLockdown / Untrusted (`IL=0x0`)** | `DisallowWin32kSystemCalls` / `UNTRUSTED_RID` | Firefox 콘텐츠 등 안전 건너뜀(`SANDBOX (Lock)`); 부모·WebRender GPU는 후킹 |
| **CEF · GPU 오버레이 UI** | `libcef.dll` · 오버레이 모듈(`nvspcap*`, `rtsshooks*`, `gameoverlayrenderer*`) 등 | **안전 폰트 전용 모드**(GDI·DirectWrite·GDI+만 활성; D2D·CreateProcess·타이틀바 훅 제외, GPU/유틸리티 서브프로세스 미주입) |
| **가시 콘솔 / 터미널 / 인터랙티브 MSI** | `ConsoleWindowClass` 가시성 / `WindowsTerminal.exe`·`mintty.exe`·대화형 `pwsh`/`powershell` / 세션·UI 인자 판별 | 화면 표시 `conhost.exe`·인터랙티브 `msiexec.exe` 선별 주입(ConPTY·서비스·무인 설치 제외); `WindowsTerminal.exe` ConPTY 입력 NFD→NFC 보정 및 대화형 `pwsh`/`powershell` 콘솔 전용 모드 커서 패리티; `mintty.exe`(단독 Git Bash) 기동 완료 후 경량 GDI/타이틀바 전용 부착(`git-bash.exe` 런처 제외) |
| **자체 래스터라이저** | Qt `-platform windows:fontengine=freetype`, Blender/ImGui | OS 폰트 API 미경유(`saeot_cli diagnose`로 확인) |

---

## 5. Windows 11 최신 앱 (WinUI) 지원 범위

| 유형 | 예시 | 적용 방식 | 비고 |
|---|---|---|---|
| **일반 WinUI 3** | Windows App SDK 앱 (비-CIG) | **DirectWrite(`DWriteCore.dll`·`dwrite.dll`) FreeType** + Direct2D 그레이스케일·컬러 이모지 | AppContainer ACL 자동 부여 |
| **기본 WinUI 2 / XAML** | 탐색기, 메모장, Windows Terminal, 설정 | **DirectWrite(`dwrite.dll`) FreeType** + Direct2D 그레이스케일·컬러 이모지 (`CoreWindow` 탐지) | `GetLastError()` 보존, DXGI 충돌 방지 |
| **서명 잠금 앱 (CIG / PPL)** | Microsoft Store (`WinStore.App.exe`) | **OS 보정만 적용** (미주입) | `Avalon.Graphics` 감마·대비 보정 |
| **앱 내 WebView2** | WinUI 내 웹 화면 | **OS 보정 + 폰트 미러** (미주입 CIG 렌더러) | Chrome/Edge CIG와 동일 |
| **시스템 핵심 호스트** | 잠금 화면, 작업 관리자, `dwm.exe`, `sihost.exe` | **제외** | OS 안정성 보호 |

- **이미 열린 앱**: 글리프 캐시 갱신을 위해 한 번 닫았다가 다시 여세요.
- **특수 텍스트**: 세로쓰기(`isSideways`), 회전(`m12 != 0`), 아웃라인 없는 비트맵 컬러 이모지는 네이티브 DirectWrite로 폴백합니다.
- **아키텍처**: `x64`, `x86`, `ARM64` 동일 지원.

---

*Copyright © 2026-2027 sky923 (새옷 · saeot) · MIT License*
