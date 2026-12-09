# Windows 11 폰트 렌더링 API 분석 및 대체 구현 명세

Windows 11에서는 애플리케이션의 프레임워크와 세대에 따라 여러 가지 폰트 렌더링 파이프라인이 혼재되어 사용됩니다. saeot는 이들을 모두 분석하여 단일 FreeType macOS 엔진으로 통합 대체합니다.

---

## 1. Windows 11 텍스트 렌더링 스택 지도

| 렌더링 계층 | 주요 DLL | 사용하는 대표 앱 | saeot 대체 전략 |
|---|---|---|---|
| **GDI (Win32 Classic · Qt · OpenGL/CAD · `conhost.exe`)** | `gdi32full.dll`, `gdi32.dll`, `user32.dll` | 클래식 제어판, 메모장(구), 파일 대화상자, Win32 앱, 메뉴/컨트롤, **Windows 콘솔 호스트(`conhost.exe` `cmd`/`pwsh`)**, **Qt GDI 앱(P4V·OBS·Wireshark·VirtualBox·VLC·Qt Creator)**, OpenGL/D3D/CAD 도구 | `ExtTextOutW/A`, `TextOutW/A`, `PolyTextOutW`, **`GetGlyphOutlineW/A`**(`GGO_GRAY8/4/2_BITMAP`·`GGO_BITMAP`·`MAT2`·`GGO_GLYPH_INDEX`) 이중 모듈 후킹 → **`GM_ADVANCED` `XFORM`(스케일/기울임/서브픽셀) 및 `lfWidth != 0` 지원**, GDI 가변 폰트 `wght` 축 적용, `HFONT` + 54바이트 `'head'` 메타 2차 캐싱 & `seguiemj.ttf` 제로카피 매핑, 고정폭 콘솔 셀(`lpDx`) 맞춤 풀컬러 이모지 스케일링, CJK/이모지 자동 폴백, 불투명 영역 GPU 리드백 생략, 투명 32비트 ARGB UxTheme 표면 보존 |
| **Uniscribe (복합 스크립트 · `conhost.exe` 한글/이모지)** | `usp10.dll`, `gdi32full.dll` | 한글 조합/자간, `DrawTextW/ExW`, `DrawThemeTextEx`, 표준 Win32 컨트롤, **`conhost.exe` `ScriptStringAnalyse`/`ScriptStringOut`** | `ScriptTextOut` 직접 후킹 (`pwGlyphs`/`piAdvance`/`piJustify`/`pGoffset` 지원) + 단색 심볼 글리프의 풀컬러 이모지 역매핑 승격(`HasColorGlyph` 검증으로 터미널 기호 보존) |
| **DirectWrite (현대 표준 · Qt 6 · WinUI 3 · GDI-Interop)** | `dwrite.dll`, `DWriteCore.dll` | Windows 11 탐색기, 설정, 작업표시줄, Windows Terminal, Visual Studio, WPF, WinUI 3 / Windows App SDK, Edge/Chromium/Electron/QtWebEngine, **Qt 6(P4V·P4Merge)**, Office/RichEdit/Scintilla | `DWriteCreateFactory` + **`DWriteCoreCreateFactory`** + `SHARED`/`ISOLATED` 즉시 프로빙 → `IDWriteFactory/1/2/3`의 `CreateGlyphRunAnalysis`(0/2/3 모두 `ALIASED` EBDT 업그레이드 포함) COM 대체 + `CreateFontFaceFromHdc` 선행 프로빙 + **`IDWriteBitmapRenderTarget::DrawGlyphRun`** & `IDWriteBitmapRenderTarget1::SetTextAntialiasMode` 후킹 + 모든 `CreateRenderingParams` 오버라이드 + `IDWriteLocalFontFileLoader` 제로 카피·미러 리다이렉션 |
| **Direct2D 1.0 / 1.1+** | `d2d1.dll` | WinUI 3, 탐색기, 메모장, 터미널, Edge/WebView2, 모던 Win32 앱 | `D2D1CreateFactory` / `D2D1CreateDevice` / `D2D1CreateDeviceContext` / `ID2D1Factory1::CreateDevice` / `ID2D1Device::CreateDeviceContext` + **`ID2D1RenderTarget::SetTextAntialiasMode`(vtable 34)** 전 경로 후킹으로 ClearType 강제 차단 |
| **GDI+** | `gdiplus.dll` | .NET WinForms, 레거시 그래픽 유틸리티 | `GdipSetTextRenderingHint`에서 ClearType 차단(`TextRenderingHintAntiAlias`) 및 `GdipDrawString`(이모지 포함 및 일반 단일행 텍스트) macOS 파이프라인 라우팅 |
| **레거시 Win32 타이틀바** | `user32.dll`, `uxtheme.dll`(동적), `dwmapi.dll`(동적) | Regedit, 클래식 Win32 앱, WinForms/MFC/대화상자/MessageBox 등 표준 `WS_CAPTION` 창 | `DefWindowProcW/A`·`DefDlgProcW`·`ShowWindow`·`SetWindowTextW/A` 후킹 → `WTNCA_NODRAWCAPTION`으로 DWM 단색 제목만 숨기고 동일 프로세스 소유 클릭-투과 ARGB 레이어드 오버레이에 macOS 폰트 + 풀컬러 이모지 렌더링 |

---

## 2. 계층별 상세 후킹 메커니즘

### 2.1 GDI / `gdi32full.dll` (Windows 11 핵심 주의사항)
Windows 10/11에서는 기존 `gdi32.dll`의 많은 구현이 내부적으로 `gdi32full.dll`로 이전되었습니다. `user32.dll`, `comctl32.dll`, `uxtheme.dll` 등은 `gdi32.dll`을 거치지 않고 `gdi32full.dll`의 `ExtTextOutW`를 직접 호출합니다.
- **saeot 처리**: `gdi32full.dll`과 `gdi32.dll`의 함수 주소가 서로 다른 Windows 11 26H2 특성을 반영해 양쪽 모듈의 `ExtTextOutW/A`, `TextOutW/A`, `PolyTextOutW`, **`GetGlyphOutlineW/A`** 및 `ScriptTextOut`을 모두 후킹하고 `ReentrancyGuard`로 중복 진입을 차단합니다.
- **Qt / OpenGL / D3D / CAD 글리프 비트맵 추출 (`GetGlyphOutlineW/A`)**:
  - `saeot`가 그레이스케일 모드에서 `FE_FONTSMOOTHINGSTANDARD`를 활성화하면 Qt GDI 폰트 엔진(`QWindowsFontEngine::alphaMapForGlyph`)과 OpenGL/D3D/CAD 도구들은 `ExtTextOutW` 대신 `GetGlyphOutlineW(..., GGO_GRAY8_BITMAP | GGO_GLYPH_INDEX, ...)`로 글리프 마스크를 직접 추출해 캐시합니다.
  - `saeot`는 `GGO_GRAY8_BITMAP`(0..64), `GGO_GRAY4_BITMAP`(0..16), `GGO_GRAY2_BITMAP`(0..4), `GGO_BITMAP`(1-bit) 요청을 FreeType macOS 파이프라인으로 래스터화해 4바이트 정렬 stride와 원본 `GGO_METRICS` 셀 증분(`gmCellIncX/Y`)을 보존해 반환하며, 벡터 윤곽선(`GGO_NATIVE`/`GGO_BEZIER`) 및 순수 메트릭(`GGO_METRICS`) 조회는 네이티브 GDI로 그대로 통과시킵니다.
- **폰트 캐시 안전성, 가변 폰트 `wght`, `GM_ADVANCED` `XFORM` 및 `lfWidth != 0` 지원**:
  - GDI `HFONT` 핸들은 `DeleteObject` 직후 즉시 재사용될 수 있으므로 `(HFONT, lfFaceName 해시, lfWidth, lfWeight, lfItalic, ppem)`을 모두 검증합니다. 또한 `ScriptStringOut`이 임시 폴백 `HFONT`를 매 프레임 생성하는 `conhost.exe` 등에서의 12.9MB(`seguiemj.ttf`)/11MB(`malgun.ttf`) 반복 복사를 없애기 위해, 54바이트 SFNT `'head'` + 물리 폰트 메타데이터 2차 캐시(`g_gdiFaceKeyByMeta`)와 `Segoe UI Emoji` 제로카피 파일 매핑 경로를 사용합니다.
  - `Cascadia Mono Light` / `Segoe UI Variable` / `Bahnschrift` 등 GDI에서 선택된 OpenType Variable Font에 대해 `outTm.tmWeight`를 `wght` 축에 자동 반영합니다.
  - `lfWidth != 0` 폰트는 OS/2 `xAvgCharWidth` 대비 비율이 합리적 범위(`0.40~2.50`)이면 `ppemX`를 정밀 스케일링해 FreeType으로 렌더링하고, 극단적 변형만 네이티브로 위임합니다.
  - Qt `drawGDIGlyph` 등이 High-DPI(125%/150%/200%)·기울임·서브픽셀 보정에 사용하는 `GM_ADVANCED` + `SetWorldTransform`(`eM11`/`eM22` 스케일, `eM21` 기울임, `eDx`/`eDy` 이동)을 지원하며, 1:1 `BitBlt` 수행 동안 일시적으로 단위 `XFORM`을 적용한 뒤 RAII 가드로 원본 `XFORM`을 100% 복원합니다.
  - `GetFontData(hdc, 'head', 0, buf, 54)`로 추출한 SFNT `head` 테이블 54바이트와 UTF-16BE `name` 테이블을 매칭하며, `MS Shell Dlg` / `MS Shell Dlg 2` / `System` 등 논리 폰트 치환 시 `GetTextFaceW`로 실제 물리 폰트명을 해소해 한글/CJK `.ttc` 컬렉션(`굴림`/`돋움`/`바탕`/`궁서` 등) 및 Qt/Win32 대화상자에서도 정확한 서브페이스를 선택합니다.
  - `TA_CENTER`/`TA_RIGHT` 정렬 시 변경된 소수 X 좌표에 맞춰 서브픽셀 위상을 재정렬하며, 기본 폰트(`Segoe UI` 등)에 글리프가 없는 한글/CJK 문자는 OS 파일 매핑된 시스템 CJK 폰트(`malgun.ttf` 등)로 자동 폴백합니다.
- **고속 DIB 렌더링 및 투명 ARGB 보존**:
  1. 대상 `HDC`의 텍스트 바운딩 박스, `ETO_CLIPPED` 사각형, `GetClipBox`, `GetTextAlign`, `GetBkMode`, `GetTextColor`, `GetBkColor`, `GetWorldTransform` 상태를 조회합니다.
  2. 불투명 배경 채우기(`ETO_OPAQUE` 또는 `OPAQUE` 모드)가 전체 `drawRect`를 덮는 경우 **비용이 큰 GPU→CPU 리드백 `BitBlt`을 생략**하여 스크롤/UI 프레임 성능을 크게 높입니다.
  3. UxTheme `BeginBufferedPaint`의 투명 32비트 ARGB 메모리 DC(`alpha == 0`)를 감지하면 `BlendGrayscalePremulBGRAWithLuma`로 정확한 프리멀티플라이드 알파를 유지합니다.
  4. 문자열당 전경 휘도(`luma`)를 1회 선계산하여 픽셀 블렌딩 루프를 3~5배 가속합니다.
- **EBDT 내장 비트맵 무시 (Zero System File Modification)**:
  - 시스템 폰트(`calibri.ttf`, `cambria.ttc`, `cour.ttf`, `lucon.ttf`, `gulim.ttc`, `batang.ttc`, `msgothic.ttc`, `simsun.ttc` 등)의 원본 파일을 일절 수정하지 않고, `IgnoreEmbeddedBitmaps=1`(기본 켜짐) 시 `gdi32full.dll`/`gdi32.dll`의 **`GetFontData`** 에서 `EBDT`/`EBLC`/`EBSC`/`bdat`/`bloc` 테이블 조회를 `GDI_ERROR`로 마스킹하고 FreeType에 `FT_LOAD_NO_BITMAP`을 적용해 부드러운 벡터 아웃라인으로 렌더링합니다.
  - 반대로 `IgnoreEmbeddedBitmaps=0`이면 `GetFontData`를 그대로 통과시키고, FreeType 엔진에서 `FT_Select_Size`로 가장 근접한 내장 비트맵 스트라이크(`±0.75px`)를 `MONO`/`GRAY2`/`GRAY4`/`GRAY` 포맷으로 언패킹해 원본 비트맵 렌더링을 보존합니다(컬러 이모지 테이블 `CBDT`/`CBLC`/`COLR`/`sbix`는 항상 보존).
- **재진입 방지 (Thread-Local Re-entrancy Guard)**: 후킹 내부에서 GDI API 호출 시 무한 재귀가 발생하지 않도록 `thread_local int g_reentrancyDepth`로 보호합니다.

### 2.2 DirectWrite (`dwrite.dll`) — Windows 11의 심장
Windows 11 UI와 모던 앱의 90% 이상은 DirectWrite를 사용합니다. DirectWrite에서 ClearType을 없애고 FreeType macOS 렌더링으로 100% 대체하는 가장 정교하고 강력한 지점은 **`IDWriteGlyphRunAnalysis`** 입니다.

1. **`DWriteCreateFactory` 후킹 및 다중 VTable 지원 (`VTableSlotTable`)**:
   앱이 `DWriteCreateFactory(factoryType, iid, &factory)`를 호출하면, `DWRITE_FACTORY_TYPE_SHARED`와 `ISOLATED` 팩토리 모두 프로빙하여 `IDWriteFactory`~`IDWriteFactory3` 및 `IDWriteFontFace`~`IDWriteFontFace3`의 VTable 메서드를 **메서드당 최대 4개 구현 VTable**까지 동시 후킹합니다(로컬 폰트 페이스뿐만 아니라 `@font-face` 메모리 로더·Chromium `DWriteFontProxy` 커스텀 페이스도 락-프리 Fast-Path로 자동 감지·후킹).
2. **`CreateGlyphRunAnalysis` 가로채기**:
   `IDWriteFactory::CreateGlyphRunAnalysis`, `IDWriteFactory2::CreateGlyphRunAnalysis`, `IDWriteFactory3::CreateGlyphRunAnalysis` 호출 시:
   - 먼저 원본 `IDWriteGlyphRunAnalysis`를 생성(메트릭/폴백 안전망 용도)하거나 직접 글리프 런 정보(`glyphRun->fontFace`, `fontEmSize`, `glyphIndices`, `glyphAdvances`, `glyphOffsets`, `pixelsPerDip`, `transform`, `baselineOriginX/Y`)를 수신합니다.
   - **수평 전단(합성 이탤릭/기울임) 지원**: Chromium/Skia가 한글·웹폰트의 `font-style: italic/oblique`에 전달하는 수평 전단 행렬(`DWRITE_MATRIX::m21 != 0, m12 == 0`)을 거부하지 않고 FreeType `FT_Outline_Transform`(`skewX`)으로 직접 렌더링합니다.
   - **제로 카피 OS 파일 매핑 우선 경로 + 청크 폴백**: `IDWriteFontFileLoader`에서 `IDWriteLocalFontFileLoader::GetFilePathFromKey()`를 먼저 조회하여 로컬 시스템 폰트(`C:\Windows\Fonts\*`)는 메모리 복사 없이 `PAGE_READONLY` 파일 매핑으로 전 프로세스가 공유합니다. 임베디드/웹폰트·Chromium 프록시 스트림에는 `ReadFileFragment()` 메모리 로더(단일 읽기 실패 시 256KB 청크 폴백)를 사용합니다.
   - `saeotGlyphRunAnalysis` COM 객체를 생성해 호출자(Direct2D, Skia, WPF, WinUI 등)에게 반환하며, Chromium/Electron 프로세스(`IsSkiaChromiumProcess()`)에서는 Skia 자체 감마 프리블렌드 LUT와의 이중 대비 증폭을 방지해 라이트/다크 모드 모두 균일한 굵기를 유지합니다.
3. **`CreateAlphaTexture` & `GetAlphaTextureBounds` 대체**:
   - 호출자가 `DWRITE_TEXTURE_CLEARTYPE_3x1`을 요청하더라도 **ClearType을 생성하지 않습니다!**
   - 대신 FreeType으로 macOS 무힌팅 + 스템 다크닝 + 적응형 서브픽셀 위상 보정 글리프들을 래스터화하여:
     - `MacOS_Modern_Grayscale` 모드: 각 픽셀의 R, G, B 3바이트에 동일한 macOS 그레이스케일 커버리지 `(A, A, A)`를 기록합니다 → 호출자(D2D/Skia/WPF)의 3x1 셰이더를 그대로 통과하면서도 **색 번짐이 전혀 없는 완벽한 macOS 그레이스케일 렌더링**이 화면에 출력됩니다!
     - `DWRITE_TEXTURE_ALIASED_1x1` 요청 시: 1바이트 그레이스케일 커버리지 `A`를 기록합니다.
     - `MacOS_Classic_LCD` 모드: FreeType Light LCD 필터의 `(R, G, B)`를 기록합니다.
4. **`GetAlphaBlendParams` & 모든 `CreateRenderingParams` 계열 오버라이드 (v1.3)**:
   - SDK `10.0.26100.0` 기준 검증된 VTable 슬롯을 모두 후킹합니다:
     - `IDWriteFactory::CreateRenderingParams` (slot 10), `CreateMonitorRenderingParams` (slot 11), `CreateCustomRenderingParams` (slot 12)
     - `IDWriteFactory1::CreateCustomRenderingParams` (slot 25)
     - `IDWriteFactory2::CreateCustomRenderingParams` (slot 29)
     - `IDWriteFactory3::CreateCustomRenderingParams` (slot 32)
   - `clearTypeLevel = 0.0f` (Grayscale 모드), `gamma = config.gamma` (기본 `1.8f`), `DWRITE_PIXEL_GEOMETRY_FLAT`, `DWRITE_GRID_FIT_MODE_DISABLED`, `DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC`을 반환하여 모든 모던 앱에서 ClearType 누수를 원천 차단합니다.
5. **동적 웹폰트(`@font-face`) · 가변 폰트 · TTC · DPI/해상도 전환 무결성 보장 (v1.3.2 ~ v1.3.3)**:
   - **DPI·해상도 변환 정밀 보정**: Windows 11 `dwrite.dll` 실측에 맞춰 `originX = (baselineOriginX * transform->m11 + transform->dx) * pixelsPerDip`, `originY = (baselineOriginY * transform->m22 + transform->dy) * pixelsPerDip` 공식을 적용하고, 반전/퇴화 변환(`m11 <= 0 || m22 <= 0`)은 네이티브 DirectWrite로 안전 위임합니다.
   - **텍스처 슬롯 자동 일치 및 모니터 전환 보존**: `m_original->GetAlphaTextureBounds()`를 조회해 DirectWrite가 요구하는 `1x1` vs `3x1` 슬롯(및 `OUTLINE` 빈 슬롯)과 100% 일치시키며, `CreateMonitorRenderingParams` 호출 시 `IDWriteFactory3::CreateCustomRenderingParams`를 우선 사용해 설정한 픽셀 기하학(`FLAT`/`RGB`/`BGR`)과 `gridFitMode`(`DISABLED`/`DEFAULT`/`ENABLED`)를 DPI 변경 직후에도 그대로 유지합니다.
   - **웹폰트 지문 검증 및 가변 폰트**: 파이어폭스 등 브라우저가 동적 웹폰트 서브셋을 빈번하게 생성·해제할 때 발생하는 `IDWriteFontFace*` 힙 포인터 재사용 문제를 차단하기 위해, `ComputeFontFaceFingerprint()`가 타입·인덱스·글리프 수·메트릭·SFNT 테이블(`head`/`cmap`/`glyf`/`CFF `/`CFF2`/`name`) 샘플·`IDWriteFontFace5` 가변 축 값을 고속 해싱해 매 호출마다 캐시 동일성과 글리프 개수를 검증합니다.
   - 256KB 이하 웹폰트 전체 해싱 + 최대 256개 페이스 진정한 LRU 캐싱을 적용하며, 명시적 TTC 인덱스가 유효하지 않거나 글리프 수가 불일치하면 인덱스 `0`으로 임의 폴백하지 않고 안전하게 네이티브 DirectWrite로 위임합니다.
   - `IDWriteFontFace5` 가변 폰트(`wght`/`wdth`/`opsz` 등)의 축 좌표를 `faceKey`에 반영하고 FreeType `FT_Set_Var_Design_Coordinates`로 정확히 적용합니다.
6. **DirectWrite GDI-Interop (`IDWriteBitmapRenderTarget::DrawGlyphRun` & `IDWriteBitmapRenderTarget1`)**:
   - RichEdit, Office/Outlook, Scintilla DirectWrite, 커스텀 `IDWriteTextRenderer` 등이 `IDWriteGdiInterop::CreateBitmapRenderTarget`으로 생성한 32비트 DIB 타겟에 `DrawGlyphRun`(slot 3)을 호출하면, `GetMemoryDC()`의 32비트 `DIBSECTION` 픽셀 버퍼에 FreeType macOS 엔진 + 감마 블렌더로 직접 합성하고 `blackBoxRect`를 정확히 채워 반환합니다(`IDWriteBitmapRenderTarget1::SetTextAntialiasMode` slot 12도 동시 오버라이드).
7. **DirectWrite EBDT 테이블 마스킹 (`IDWriteFontFace::TryGetFontTable`, slot 12) · `IDWriteFactory::CreateFontFace` (slot 9) · Chromium/Edge `IDWriteLocalFontFileLoader` 미러 리다이렉션 (v1.4.4 ~ v1.4.5)**:
   - `IDWriteFactory::CreateFontFace`(slot 9)와 `HookFontFaceVTableIfNew()`에서 커스텀 로더/웹폰트를 포함한 모든 `IDWriteFontFace`의 `TryGetFontTable`(slot 12) 및 `GetRecommendedRenderingMode`(slots 15/27/34/44)를 생성 직후 즉시 후킹합니다. `IgnoreEmbeddedBitmaps=1`일 때 `EBDT`/`EBLC`/`EBSC`/`bdat`/`bloc` 조회에 `*exists = FALSE`를 반환하고, `CreateGlyphRunAnalysis2/3`에서 `ALIASED`/`GDI_CLASSIC`/`GDI_NATURAL`을 `1x1` 텍스처 계약을 유지하면서 `NATURAL_SYMMETRIC`(+`GRAYSCALE`)으로 승격합니다(`CBDT`/`CBLC`/`COLR`/`sbix`/`SVG ` 컬러 이모지 테이블은 절대 숨기지 않음).
   - **Chrome · Edge · WebView2 CIG 보호 렌더러 대응 (`IDWriteLocalFontFileLoader` slots 3/4/5 + `ebdt_cache`)**: CIG로 보호되어 훅 DLL이 주입되지 않는 크로미움 렌더러도 브라우저 프로세스의 `DWriteFontProxyImpl` / `FontDataServiceImpl`을 통해 시스템 폰트를 공급받습니다. `saeot`는 서비스 기동·설치·갱신 시 시스템/사용자 EBDT 폰트 전체를 `C:\Windows\Fonts` 원본 무수정 상태로 `%ProgramData%\saeot\ebdt_cache\`(AppContainer `S-1-15-2-1` + LPAC `S-1-15-2-2` 읽기 ACL 부여, `EBDT`/`EBLC`/`EBSC`/`bdat`/`bloc` 제거 및 `gasp` `GASP_DOGRAY | GASP_SYMMETRIC_SMOOTHING` 정규화)에 사전 캐싱하고, 브라우저 프로세스의 `GetFilePathLengthFromKey`(slot 4)·`GetFilePathFromKey`(slot 5)·`CreateStreamFromKey`(slot 3)에서 `ebdt_cache` 미러를 반환해 Chromium `custom_font_path_set` → `base::File` Mojo IPC 경로로 CIG 렌더러에도 EBDT 없는 폰트를 안전하게 전달합니다. 실시간 리다이렉션 횟수는 `SaeotSharedControl::totalEbdtMirrorRedirects`에 집계되어 GUI/CLI 상태 인디케이터에 표시됩니다.
8. **실시간 비활성화 연동 및 `WM_DISPLAYCHANGE` 캐시 동기화**:
   - 사용자가 saeot를 끄면(`enabled == 0`), `saeotGlyphRunAnalysis`가 생성해둔 원본 `IDWriteGlyphRunAnalysis`로 모든 호출을 즉시 위임합니다. 또한 해상도·DPI가 변경되면 공유 메모리의 `displayEpoch`가 증가해 모든 후킹 프로세스가 이전 DPI의 글리프 캐시를 자동으로 비웁니다.

### 2.3 Direct2D 1.0/1.1+ (`d2d1.dll`) & GDI+ (`gdiplus.dll`)
- **Direct2D**: `D2D1CreateFactory` 외에 이미 로드된 `d2d1.dll`에 즉시 임시 팩토리/타겟을 프로빙하여 `CreateHwndRenderTarget`(slot 14), `CreateDxgiSurfaceRenderTarget`(slot 15), `CreateDCRenderTarget`(slot 16), `ID2D1Factory1::CreateDevice`(slot 17), `ID2D1Device::CreateDeviceContext`(slot 4), `D2D1CreateDevice`, `D2D1CreateDeviceContext` 및 최대 4종 구현 VTable의 `ID2D1RenderTarget::SetTextAntialiasMode`(slot 34)를 후킹하여 픽셀 모드(`Grayscale` / `Aliased` / `LCD RGB·BGR`)를 정확히 반영합니다.
- **GDI+**: `GdipSetTextRenderingHint`에서 픽셀 모드·힌팅 설정(`AntiAlias`/`AntiAliasGridFit`/`SingleBitPerPixelGridFit`)을 적용하고, `GdipDrawString`은 `GdipGetPageUnit`·`GdipIsMatrixIdentity`·`GdipGetStringFormatFlags/Align/LineAlign` 검증을 거쳐 `StringFormat`이 지정된 일반 단일행(좌/중/우 정렬) 텍스트와 이모지 문자열까지 macOS FreeType 파이프라인으로 라우팅합니다.

### 2.4 레거시 Win32 타이틀바 (`src/hook/titlebar_hook.cpp`)
- `dwm.exe`는 보호 프로세스(PPL)이므로 절대 인젝션하지 않고, 앱 프로세스 내부에서 표준 `WS_CAPTION` 레거시 창만 기하학적으로 판별하여 `SetWindowThemeAttribute(WTNCA_NODRAWCAPTION)` + 동일 프로세스 소유 클릭-투과(`WS_EX_TRANSPARENT | WS_EX_LAYERED`) 오버레이로 macOS 폰트와 풀컬러 이모지를 렌더링합니다. `WM_DPICHANGED`·`WM_DISPLAYCHANGE` 시 `PhysicalToLogicalPointForPerMonitorDPI`로 물리/논리 좌표를 정확히 변환하고 `WTNCA_NODRAWCAPTION`을 재보장합니다. 상세 명세는 [07-color-emoji-rendering.md](07-color-emoji-rendering.md)를 참고하세요.

---

## 3. Windows 11 특수 보안 경계(AppContainer / PPL) 대응

1. **AppContainer / LPAC / UWP / 패키지형 WinUI 3 앱** (예: Windows 설정, Windows Terminal, 메모장, 계산기, Chromium/Edge/WebView2 샌드박스):
   - 일반 AppContainer 프로세스는 `ALL APPLICATION PACKAGES` (`S-1-15-2-1`), 크로미움 LPAC(Less Privileged AppContainer) 샌드박스 프로세스는 `ALL RESTRICTED APPLICATION PACKAGES` (`S-1-15-2-2`) 읽기/실행 권한이 없는 DLL을 로드할 수 없으며, `Local\` 네임스페이스 공유 메모리에도 접근할 수 없습니다.
   - `saeot_svc.exe` 및 `install.ps1`은 `saeot_hook64.dll`/`saeot_hook32.dll`에 **`S-1-15-2-1`과 `S-1-15-2-2` Read & Execute ACL을 모두 자동 부여**하며, **관리자 권한으로 설치/실행 시 `S:(ML;;NW;;;S-1-16-0)`(No-Write-Up) 무결성 레이블이 포함된 `Global\SaeotSharedControl_v1` 네임스페이스를 생성**해 Low/Untrusted/LPAC 프로세스도 안전하게 설정을 읽을 수 있습니다.
   - 낮은 무결성(Low/Untrusted Integrity) 또는 샌드박스 렌더러가 `FILE_MAP_READ` 읽기 전용으로 매핑되더라도 `SharedControlHandle::IsReadOnly()` 검사로 쓰기 연산을 자동 차단하여 접근 위반 크래시를 원천 예방합니다.
2. **PPL (Protected Process Light) 및 커널 핵심 프로세스**:
   - `csrss.exe`, `lsass.exe`, `wininit.exe`, `winlogon.exe`, `smss.exe`, `services.exe`, `dwm.exe`, `MsMpEng.exe` 등은 OS 보안 및 안정성을 위해 인젝션 대상에서 원천 제외됩니다.
3. **Google Chrome · Microsoft Edge · WebView2 · Brave · Vivaldi · Opera · Whale · Arc (CIG `RendererCodeIntegrity` + Skia) 파이프라인 대응**:
   - 최신 Chrome·Edge의 각 웹페이지 탭을 담당하는 렌더러 프로세스(`--type=renderer`)는 Windows 커널 보안 정책 **Code Integrity Guard (`MicrosoftSignedOnly`)** 를 강제하므로 비서명 DLL 로드가 차단됩니다. `saeot_svc.exe`는 `GetProcessMitigationPolicy(ProcessSignaturePolicy)`로 CIG 프로세스를 사전 판별해 DLL 주입을 의도적으로 건너뛰어 `STATUS_INVALID_IMAGE_HASH`("앗, 이런!") 탭 크래시를 원천 예방하며, 보호 중인 렌더러 수를 `saeot_cli status`의 `Chromium CIG: N개 렌더러 보호됨` 항목으로 투명하게 표시합니다.
   - CIG가 적용되지 않는 브라우저 UI(탭 바·주소창·메뉴), Edge Startup Boost(`msedge.exe --no-startup-window`), 임베디드 **Edge WebView2(`msedgewebview2.exe`)**, Electron 앱(VS Code·Discord 등)은 `EVENT_OBJECT_NAMECHANGE`(탭 전환 즉시 감지) + 2초 경량 크로미움 동기화로 빠르게 후킹하고, 지연 부착 시 `HWND_MESSAGE`(`gfx::SingletonHwnd`)에 즉시 `WM_SETTINGCHANGE`를 보내 기존 `SkStrikeCache`를 무효화합니다.
   - 동시에 **이중 경로**로 크로미움 브라우저의 UI와 웹 페이지 모두를 일관되게 처리합니다:
     1. **비-CIG 호스트(브라우저 UI · Electron · WebView2 호스트 등) — FreeType 직접 렌더링**: `DWRITE_FACTORY_TYPE_SHARED`·`ISOLATED` 다중 VTable 후킹, `IDWriteFontFace{,1,2,3}::GetRecommendedRenderingMode`(슬롯 `15`/`27`/`34`/`44`) 후킹, 합성 이탤릭 수평 전단(`m21 != 0`) 및 분수 Y 서브픽셀 위상(`fractionalY`) 지원으로 무힌팅·광학 스템 다크닝을 100% 직접 적용합니다.
     2. **CIG 보호 웹페이지 렌더러 — `Avalon.Graphics` macOS 감마·대비 자동 동기화 + `DWriteFontProxy` EBDT 제거 미러 공급**: DLL을 직접 주입할 수 없는 Chrome 132+·Edge 웹페이지 탭은 크로미움 자체 Skia+DirectWrite 엔진으로 그려지므로, `HKCU\Software\Microsoft\Avalon.Graphics\<DISPLAY*>` (`GammaLevel`: `Light 1562 → Sequoia 1421 → Strong 1256` 단조 보정, `EnhancedContrastLevel` / `GrayscaleEnhancedContrastLevel` `0..400`, `ClearTypeLevel`, `PixelStructure`, `TextContrastLevel`) 및 `SPI_SETFONTSMOOTHING*`를 실시간 동기화하는 동시에, 브라우저 프로세스의 `IDWriteLocalFontFileLoader` 후킹을 통해 `ebdt_cache`의 EBDT 제거 미러 폰트를 Mojo IPC로 전달해 CIG 렌더러에서도 EBDT 내장 비트맵 무시 옵션이 100% 동작하도록 보장합니다(비활성화/복구 시 원본 레지스트리 및 시스템 폰트 100% 무손실 유지).
4. **일반화된 GUI · 고속 기동 · 자식/멀티프로세스 데스크톱 앱 자동 대응 (`P4V`, `P4Merge`, `OBS`, `Wireshark`, `VirtualBox`, `VLC`, `Qt Creator`, `JetBrains JCEF`, WinForms/WPF/Electron/CEF 등 — v1.4.6)**:
   - **앱 이름 하드코딩 제거 (PE 서브시스템 + 런타임 모듈 분류기 `saeot_process_probe`)**: `QueryExecutablePeInfo()`로 `IMAGE_SUBSYSTEM_WINDOWS_GUI` vs `CUI`를 판별하고, `ClassifyProcessRenderingModules()` 및 `IsCurrentProcessSkiaChromiumRuntime()`(모듈 + `GetHandleVerifier`/`IsSandboxedProcess` export)으로 모든 Qt/Chromium/Skia/WPF/Java/GDI+/DWriteCore 앱을 이름 목록 없이 자동 식별합니다.
   - **GUI 자식 프로세스 `WinMain` 이전 선행 주입 (`process_hook.cpp`)**: 이미 후킹된 부모 프로세스(`explorer.exe`, `p4v.exe`, IDE 등)가 동일 아키텍처의 `IMAGE_SUBSYSTEM_WINDOWS_GUI` 자식 프로세스(예: `p4v.exe` → `p4merge.exe`)를 `CreateProcessW/A`로 실행하면 `CREATE_SUSPENDED` + `QueueUserAPC(LoadLibraryW)`로 `WinMain`/`QApplication` 실행 **이전**에 훅 DLL을 로드합니다(CLI/CUI·제외·CIG·샌드박스는 즉시 우회).
   - **일괄 훅 활성화(`MH_ApplyQueued`) + `LdrRegisterDllNotification` 지연 로드 감지**: 초기 58여 개 훅을 단일 스레드 정지(~1~2ms)로 일괄 활성화하고 `DeferredInitThread`에 `THREAD_PRIORITY_HIGHEST`를 부여해 고속 기동 앱의 첫 프레임 글리프 캐시 레이스를 제거합니다. 또한 `Hook_LoadLibraryExW`에 더해 `ntdll!LdrRegisterDllNotification`을 등록해 `LdrLoadDll`·delay-load·COM·Qt 플러그인으로 로드되는 `dwrite.dll`/`DWriteCore.dll`/`d2d1.dll`/`gdiplus.dll`/`usp10.dll`까지 누락 없이 후킹합니다.
   - **500ms 신규 GUI 델타 스윕 · 손자 포함 프로세스 트리(BFS) · 지수 백오프**: CLI 부모(`git`/`p4`/`pwsh`)에서 실행된 GUI 앱도 500ms 델타 스윕과 BFS 서브트리 탐색으로 즉시 포착하며, 지수 백오프(`250ms → 750ms → 2s → 5s`)와 로더 락 중복 주입 방지로 초기 연속 창 이벤트에서 재시도가 소진되는 문제를 해결했습니다.
   - **자체 내장 래스터라이저 경계**: 특정 앱이 OS 폰트 API(GDI/DirectWrite)를 전혀 거치지 않고 자체 번들 FreeType/stb_truetype으로 `.ttf`를 직접 래스터화하도록 설정된 경우(예: Qt `-platform windows:fontengine=freetype`, JetBrains JBR 내부 FreeType, Blender/ImGui)는 OS API 후킹 경계 밖에 해당합니다(`saeot_cli diagnose [필터]`로 로드된 엔진 즉시 확인 가능).
