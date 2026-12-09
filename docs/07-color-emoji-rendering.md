# macOS 스타일 컬러 이모지 폰트 렌더링 명세 (Color Emoji Specification)

## 1. 개요

macOS(CoreGraphics / CoreText)에서는 텍스트와 컬러 이모지(`Apple Color Emoji`, `Segoe UI Emoji`, `Noto Color Emoji` 등)가 한 문장 안에서 자연스럽게 혼합되어 렌더링됩니다. 반면 일반 GDI 앱이나 단순 FreeType 텍스트 렌더러는 컬러 폰트 테이블(`COLR/CPAL`, `sbix`, `CBDT/CBLC`)을 처리하지 못해 이모지가 **흑백 윤곽선(□ 또는 단색)**으로 깨지거나, 텍스트용 스템 다크닝(Stem Darkening)이 이모지 레이어에 잘못 적용되어 색 경계에 테두리 잡티가 생기는 문제가 발생합니다.

saeot는 macOS와 동일한 품질의 컬러 이모지 렌더링을 위해 다음 **4가지 컬러 이모지 포맷과 자동 폰트 폴백 체인**을 전면 구현했습니다.

---

## 2. 지원하는 컬러 이모지 포맷

| 포맷 | 대표 폰트 | 렌더링 방식 (saeot 구현) |
|---|---|---|
| **COLRv1 (OpenType Vector Gradients)** | Windows 11 `seguiemj.ttf` (Segoe UI Emoji Fluent 3D), Noto Color Emoji COLRv1 | FreeType 2.13.3의 `FT_Get_Color_Glyph_Paint` / `FT_Get_Paint` / `FT_Get_Colorline_Stops`를 사용하여 페인트 트리(Paint Tree)를 직접 평가합니다. 선형(Linear), 방사형(Radial 2-Circle), 스윕(Sweep) 그라디언트, 2D 아핀 변환 스택, 글리프 클립 마스크, Porter-Duff / CSS 합성 모드(`SRC_OVER`, `MULTIPLY`, `SCREEN`, `OVERLAY`, `PLUS` 등)를 32비트 Premultiplied BGRA로 고정밀 벡터 래스터화합니다. |
| **COLRv0 (OpenType Solid Layers)** | 구형 Segoe UI Emoji, Twemoji COLR | `FT_Get_Color_Glyph_Layer` + `FT_Palette_Select`로 각 컬러 레이어의 벡터 윤곽선을 무힌팅(`FT_LOAD_NO_HINTING`) 래스터화한 뒤 CPAL 팔레트 색상(또는 전경색 인덱스 `0xFFFF`)으로 `SRC_OVER` 합성합니다. |
| **sbix (Apple Color Emoji Bitmap PNG)** | `Apple Color Emoji.ttc` / `.ttf` | SFNT `sbix` 테이블 헤더와 스트라이크(20~160px)를 직접 파싱하여 요청 크기(`ppem`)에 최적인 PNG 스트라이크를 추출하고, Windows 내장 WIC(`windowscodecs.dll`, 외부 DLL 의존성 없음)로 디코딩한 뒤 macOS와 동일한 고품질 **Mitchell-Netravali 바이큐빅 리샘플링**으로 축소/확대합니다. |
| **CBDT / CBLC (Google Bitmap Emoji)** | 클래식 `NotoColorEmoji.ttf` | FreeType `FT_LOAD_COLOR` (`FT_PIXEL_MODE_BGRA`) 및 스트라이크 선택(`FT_Select_Size`) + 바이큐빅 리샘플링으로 컬러 비트맵을 선명하게 스케일링합니다. |

---

## 3. macOS 동일 렌더링을 위한 핵심 세부 규칙

1. **컬러 이모지 스템 다크닝 자동 차단**:
   - 일반 텍스트에는 macOS 광학 스템 다크닝(`FT_Outline_EmboldenXY`)을 적용하지만, 컬러 폰트(`FT_HAS_COLOR(face)` 또는 `COLR`/`sbix`/`CBDT` 보유)에는 스템 다크닝을 **자동 비활성화**합니다.
   - 이를 통해 이모지 레이어 간 겹침/이음새(seam) 아티팩트를 원천 차단하고, DirectWrite의 `TranslateColorGlyphRun` 레이어 렌더링에서도 완벽한 색 경계를 유지합니다.
2. **Premultiplied BGRA 풀컬러 합성**:
   - `CachedGlyph`에 `isColorBgra` 플래그를 추가하여 32비트 Premultiplied BGRA 픽셀을 직접 캐싱합니다.
   - GDI 및 프리뷰 버퍼 합성 시 전경 텍스트 색상으로 덮어쓰지 않고, `MacOSGammaBlender::BlendPremultipliedBGRA`로 원본 이모지의 풀컬러와 부드러운 알파 채널을 라이트/다크 배경 모두에 정확히 합성합니다.
3. **macOS 스타일 자동 이모지 폴백 캐스케이드 (Emoji Cascade)**:
   - 한글/영문 본문 폰트(`Malgun Gothic`, `Segoe UI` 등)로 텍스트를 그릴 때 이모지 코드포인트(`U+1F300..U+1FAFF`, `U+2600..U+27BF` 등)가 해당 폰트에 없거나 단색 기호만 있고 이모지 변형 선택자(`U+FE0F`)가 따라오면, macOS CoreText와 동일하게 시스템 컬러 이모지 폰트로 자동 폴백합니다.
   - **자동 탐색 우선순위**:
     1. `%LOCALAPPDATA%\Microsoft\Windows\Fonts\Apple Color Emoji*.ttf/.ttc` 또는 `C:\Windows\Fonts\Apple Color Emoji*` (사용자가 Apple Color Emoji를 설치한 경우 최우선 사용!)
     2. `C:\Windows\Fonts\seguiemj.ttf` (Windows 11 기본 Fluent 3D COLRv1 이모지 폰트)
     3. `NotoColorEmoji.ttf` / `Twemoji*.ttf`
4. **DirectWrite / Direct2D 컬러 이모지 호환성 보장**:
   - Windows 11의 Direct2D, WinUI 3, Windows Terminal, Chromium/Edge/VS Code 등은 `IDWriteFactory2/4::TranslateColorGlyphRun`으로 컬러 이모지를 레이어별로 분해해 렌더링합니다.
   - saeot의 `dwrite_hook.cpp`는 `IDWriteFontFace`가 컬러 폰트임을 감지하면:
     - 개별 레이어 벡터는 스템 다크닝 없이 순수 무힌팅 그레이스케일로 깔끔하게 래스터화하고,
     - `sbix`/`CBDT` 비트맵 전용 베이스 이모지나 색 레이어가 깨지지 않도록 안전하게 분기합니다.


---

## 5. 레거시 Windows API 순정 UI 컬러 이모지 강제 업그레이드 (v1.2)

Windows 11에서 기존 레거시 Win32 UI(`TextOutW`, `DrawTextW`, `DrawTextExW`, `DrawThemeTextEx`, `Button`, `Static`, `Edit`, `ListView`, `Menu`, `MessageBox`, .NET WinForms/GDI+)는 다음과 같은 이유로 기본적으로 이모지를 흑백 선화로 변환해 출력합니다:

1. **Windows 11 내부 비공개 우회 경로**: `TextOutW`와 Uniscribe `ScriptTextOut`(`DrawTextW`/`DrawThemeTextEx`/표준 Win32 컨트롤의 최종 출력 지점)이 공개 `ExtTextOutW` 대신 내부 `gdi32full.dll!ExtTextOutWImpl`을 직접 호출합니다.
2. **GDI FontLink 단색 심볼 폴백**: `DrawTextW`가 Uniscribe로 이모지(`❤️`, `✨`, `🔥` 등)를 셰이핑할 때 컬러 이모지 폰트 대신 단색 폰트(`Segoe UI Symbol` 등)의 글리프 인덱스를 선택하는 경우가 많습니다.
3. **UxTheme 32비트 ARGB DIB 알파 보존**: `DrawThemeTextEx`는 투명 32비트 DIB(`alpha = 0`)에 텍스트를 그린 뒤 `AlphaBlend`로 합성합니다.

### saeot의 해결 구현
- **이중 모듈 전 API 후킹 (`src/hook/gdi_hook.cpp`)**:
  - `gdi32.dll` 및 `gdi32full.dll`의 `ExtTextOutW/A`, `TextOutW/A`, `PolyTextOutW` 동시 후킹
  - `gdi32full.dll` / `usp10.dll`의 **`ScriptTextOut`** 직접 후킹 (`pwGlyphs`, `piAdvance`/`piJustify`, `pGoffset` 완벽 지원) → `DrawTextW`, `DrawTextExW`, `DrawThemeTextEx` 및 모든 Win32 컨트롤이 컬러 이모지 파이프라인으로 통합됨
- **역방향 CMAP 단색 이모지 자동 승격 (`LookupEmojiCodepointForGlyph`)**:
  - `ScriptTextOut` / `ETO_GLYPH_INDEX`가 단색 폰트(`Segoe UI Symbol`, `Malgun Gothic` 등)의 이모지 글리프 인덱스를 전달하더라도, 이모지 코드포인트로 역매핑하여 시스템 컬러 이모지 폰트(`Apple Color Emoji` / Windows 11 `seguiemj.ttf` COLRv1)의 풀컬러 이모지로 자동 업그레이드합니다.
- **Porter-Duff 정밀 알파 합성 (`BlendPremultipliedBGRA`)**:
  - `outA = srcA + dstA * (1 - srcA)`로 투명 UxTheme ARGB DIB에서도 검은 테두리 없이 자연스럽게 합성됩니다.
- **GDI+ / .NET WinForms 지원 (`src/hook/d2d_gdiplus_hook.cpp`)**:
  - `GdipDrawString` 후킹으로 문자열에 이모지가 포함된 경우 saeot의 풀컬러 macOS 파이프라인으로 자동 라우팅합니다.
- **검증 증거**: [legacy_win32_emoji_proof.png](../dist/legacy_win32_emoji_proof.png) (`TextOutW` / `DrawTextW` 57/57 테스트 PASS)

---

## 5.5 Windows 기본 콘솔 (`conhost.exe` · `cmd` / `pwsh`) 풀컬러 이모지 & 폰트 렌더링 (v1.4.9)

Windows 11 기본 콘솔 호스트(`conhost.exe`)는 `GdiEngine::_FlushBufferLines`에서 순수 ASCII 줄은 `ExtTextOutW(..., ETO_OPAQUE | ETO_CLIPPED | ETO_IGNORELANGUAGE, lpDx)`로, 한글·이모지가 포함된 줄은 `ScriptStringAnalyse(SSA_GLYPHS | SSA_FALLBACK, piDx)` → `ScriptStringOut` → `ScriptTextOut` 경로로 렌더링합니다. 순정 GDI에서는 이모지가 흑백 단색 윤곽선으로만 출력됩니다.

`saeot` v1.4.9는 다음 메커니즘으로 `conhost.exe`의 `cmd`·`pwsh` 창에서도 macOS 폰트와 풀컬러 이모지를 선명하게 렌더링합니다:
1. **가시 콘솔 창 전용 선별 인젝션**: `win32k`가 `ConsoleWindowClass`의 `GetWindowThreadProcessId()`를 `cmd.exe`/`pwsh.exe`로 스푸핑하므로, `saeot_process_probe`가 `TH32CS_SNAPTHREAD` + `EnumThreadWindows`로 실제 가시 `ConsoleWindowClass`를 소유한 `conhost.exe` PID만 찾아 주입합니다(백그라운드 헤드리스 ConPTY `conhost.exe`/`OpenConsole.exe`는 미주입 유지).
2. **제로카피 `seguiemj.ttf` 매핑 + 54바이트 `'head'` 2차 캐시**: `ScriptStringOut`이 매 라인마다 폴백 `HFONT`를 선택하더라도 12.9MB 폰트를 반복 복사하지 않고 O(1)로 캐시 히트하며, Uniscribe OpenType GSUB 셰이핑이 유지되므로 단일 이모지(`😀 🚀 🔥 ❤️ ✨ ✅ ⚡ ⭐`)뿐 아니라 **ZWJ 시퀀스(`👩‍💻`, `👨‍👩‍👧‍👦`)와 피부톤 조합(`👍🏽`)**까지 풀컬러 `COLRv1`으로 렌더링합니다.
3. **고정폭 콘솔 셀(`lpDx`) 비율 맞춤 스케일링 & 터미널 기호 보존**:
   - 컬러 이모지 비트맵이 콘솔이 할당한 셀 너비(`lpDx`) 또는 줄 높이(`tmHeight`)를 초과하면 비율을 유지해 축소·중앙 정렬함으로써 인접 문자(`😀🚀🔥`)와의 겹침이나 잘림을 방지합니다.
   - 단색 글리프 승격 시 대상 이모지 폰트에 실제 컬러 글리프가 존재하는지(`HasColorGlyph`) 검증해 박스 드로잉(`─ │ ┌`), 프롬프트 화살표(`❯`) 등 터미널 기호가 훼손되지 않도록 보호합니다.
   - GDI 가변 폰트(`Cascadia Mono Light`/`Bold` 등)의 `wght` 축을 자동 적용해 콘솔 글꼴 굵기를 정확히 재현합니다.

---

## 6. 레거시 Win32 윈도우 타이틀바 컬러 이모지 & macOS 폰트 오버레이 (v1.3)

### 6.1 문제 원인: `dwm.exe` 아웃-오브-프로세스 제목 표시줄 렌더링
Windows 11에서 표준 `WS_CAPTION`을 가진 레거시 Win32 창(Regedit, 클래식 Win32 앱, WinForms, MFC, MessageBox, 대화상자 등)은 클라이언트 영역 밖의 제목 표시줄을 앱 프로세스가 아니라 보호 프로세스(PPL)인 **`dwm.exe` (`uDWM.dll`)**가 직접 그립니다. `dwm.exe`의 레거시 캡션 경로는 단색 폰트 렌더링만 수행하며, PPL 프로세스 특성상 외부 DLL을 주입해서도 안 됩니다.

### 6.2 saeot의 인-프로세스 비침투 해결 구조 (`src/hook/titlebar_hook.h/.cpp`)
saeot는 `dwm.exe`에 전혀 손대지 않고, 대상 앱 프로세스 내부에서 다음 5단계로 레거시 타이틀바에 macOS 폰트와 풀컬러 이모지를 구현합니다:

1. **초경량 메시지 필터 후킹**:
   - `user32.dll`의 `DefWindowProcW`, `DefWindowProcA`, `DefDlgProcW`(32비트 WoW64에서는 `ntdll!NtdllDefWindowProc_*`의 `FF 25 [ptr]` 간접 점프를 따라 실제 `user32!RealDefWindowProc*` 후킹), `ShowWindow`, `SetWindowTextW`, `SetWindowTextA`를 후킹합니다.
   - `WM_WINDOWPOSCHANGED`, `WM_NCACTIVATE`, `WM_SETTEXT`, `WM_NCPAINT`, `WM_SHOWWINDOW`, `WM_DESTROY`, `WM_DPICHANGED`, `WM_DISPLAYCHANGE`, `WM_THEMECHANGED`, `WM_SETTINGCHANGE`, `WM_STYLECHANGED`, `WM_ENTERSIZEMOVE`, `WM_EXITSIZEMOVE`, `WM_SYSCOMMAND` 이외의 99.9% 메시지는 단 1회 정수 비교 후 즉시 통과(오버헤드 ~1ns)합니다.
2. **순수 레거시 DWM 캡션 기하학 판별**:
   - `DWMWA_EXTENDED_FRAME_BOUNDS`와 `ClientToScreen({0, 0})`의 차이(`topChromeH >= 20px @96DPI`) 및 `DWMWA_CAPTION_BUTTON_BOUNDS` 유효성을 검사하여, 자체 탭/타이틀바를 그리는 모던 커스텀 크롬 앱(`Chrome_WidgetWin_*`, `CabinetWClass`, `ApplicationFrameWindow`, `CASCADIA_HOSTING_WINDOW_CLASS`, `MozillaWindowClass`)에는 절대 겹치지 않습니다.
3. **네이티브 Windows 11 크롬 100% 보존 + 단색 제목만 숨김**:
   - `uxtheme.dll`의 `SetWindowThemeAttribute(hwnd, WTA_NONCLIENT, { WTNCA_NODRAWCAPTION, WTNCA_NODRAWCAPTION })`를 동적 로드하여 호출합니다(정적 DLL 의존성 0개 유지).
   - Windows 11 26H2 실측 검증 결과, DWM의 단색 제목 텍스트만 완전히 숨겨지고 둥근 모서리·그림자·아이콘·최소화/최대화/닫기 버튼·Snap Layout·드래그·다크/라이트/강조색 배경은 100% 네이티브 그대로 유지됩니다.
4. **동일 프로세스 소유 클릭-투과 프리멀티플라이드 ARGB 오버레이**:
   - `WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW` 스타일과 `hwndOwner = targetHwnd`로 오버레이를 생성하여 마우스 클릭/드래그/더블클릭/우클릭 시스템 메뉴와 Z-order·최소화·종료 수명 주기를 OS가 네이티브로 처리하게 합니다.
   - `MacOSFreeTypeEngine::RenderStringToPremulBGRA`로 시스템 UI 폰트(`segoeui.ttf`) + 자동 CJK 폴백(`malgun.ttf`) + 풀컬러 이모지(`Apple Color Emoji` / `seguiemj.ttf` COLRv1) + 말줄임(`…`) 처리를 수행해 `UpdateLayeredWindow(ULW_ALPHA)`로 투명 합성합니다.
   - 다크 모드(`DWMWA_USE_IMMERSIVE_DARK_MODE`), Windows 강조색 타이틀바(`ColorPrevalence` + `AccentColor` 휘도 판별), 활성/비활성 상태에 맞는 정확한 전경색을 자동 선택합니다.
5. **제로 래스터화 드래그, 불필요 픽셀 완전 차단 및 즉시 원복**:
  - 창 이동 및 테두리 직접 드래그(`WM_ENTERSIZEMOVE`~`WM_EXITSIZEMOVE`) 시에는 `SetWindowPos`만 호출하여 0ms 지연·재래스터화 0%로 부드럽게 따라옵니다.
  - **DWM 창 전환 애니메이션 동기화 (v1.4.8)**: 최대화·복원·최소화(`WM_SYSCOMMAND` `SC_MAXIMIZE`/`SC_RESTORE`/`SC_MINIMIZE`, `ShowWindow`) 및 비드래그 스냅/크기 점프 시 DWM 애니메이션 구간(`260ms`, OS 애니메이션 비활성화 시 `0ms`) 동안 오버레이 전용 `OverlayWndProc` 타이머로 오버레이를 즉시 숨겼다가 창 애니메이션 완료 후 3단계 페이드인으로 자연스럽게 복귀시킵니다.
  - `DefWindowProcW/A`·`DefDlgProcW` 실행 직전(`PreHideNativeCaptionIfTracked`) 및 테마/스타일 변경 시 `WTNCA_NODRAWCAPTION`을 재보장하여 원본 단색 캡션 픽셀 잔상을 차단합니다.
  - 오버레이 창 자체에 `DWMWA_NCRENDERING_POLICY = DWMNCRP_DISABLED`와 `DWMWA_WINDOW_CORNER_PREFERENCE = DWMWCP_DONOTROUND`를 설정해 Windows 11 DWM이 1px 테두리·모서리 그림자를 덧그리지 않게 방지합니다.
  - DPI-Unaware 레거시 앱의 물리/논리 좌표 불일치 보정, 아이콘 유무(`GCLP_HICONSM`/`GCLP_HICON`) 기반 여백(`34px @96DPI`), 상하 경계 내부 클리핑을 적용합니다.
  - 제어/방향 문자(`U+200B..200F`, `U+202A..202E`, `U+2060..206F`, `U+FEFF`, `U+E0020..E007F`), 단독 피부톤 수식자(`U+1F3FB..1F3FF`), 키캡 결합 문자(`U+20E3`), `.notdef`(`gidx == 0`) 스킵(`IsIgnorableNonSpacingCodepoint`)과 엄격한 프리멀티플라이드 알파(`B, G, R <= A`) 및 COLRv1 `ClipBox` 클리핑으로 잡티 픽셀을 0으로 유지합니다.
  - saeot를 끄거나 언로드하면 즉시 오버레이를 파괴하고 `WTNCA_NODRAWCAPTION = 0`을 복원해 순정 타이틀바로 돌아갑니다. `saeot.ini`의 `[Rendering] EnableTitlebarEmoji=1` 또는 트레이 제어 창 체크박스로 개별 켜기/끄기가 가능합니다.
