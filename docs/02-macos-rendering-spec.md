# macOS 폰트 렌더링 명세 및 FreeType 구현 원리

## 1. Windows ClearType vs macOS CoreGraphics/CoreText

Windows와 macOS의 폰트 렌더링은 **설계 철학 자체**가 근본적으로 다릅니다.

| 비교 항목 | Windows ClearType (GDI / DirectWrite 기본) | macOS CoreGraphics / CoreText (saeot 목표) |
|---|---|---|
| **힌팅 (Grid-Fitting)** | 강한 TrueType 바이트코드 / ClearType 힌팅 적용. 글자 획을 픽셀 격자에 강제로 맞춤 → 원형 디자인 왜곡 | **무힌팅 (No Hinting)**. 서체 디자이너가 만든 원래 베지어 곡선과 자간 비율을 100% 보존 |
| **안티앨리어싱 방식** | 수평 3배 RGB 서브픽셀 오버샘플링 + 샤프 LCD 필터 (색 번짐 발생, OLED/회전 모니터에 취약) | **순수 그레이스케일 안티앨리어싱** (macOS Mojave 10.14 ~ Sequoia 15+ 표준) + 선택적 클래식 약한 LCD 모드 |
| **획 두께 보정 (Font Smoothing)** | 없음 (힌팅으로 1px 스템 강제) | **광학 스템 다크닝 (Stem Darkening / Dilation)**. 힌팅을 끈 대신 작은 글자가 얇아 보이지 않도록 미세한 가로/세로 윤곽선 팽창 적용 |
| **글리프 수평 배치** | 정수 픽셀 스냅(GDI) 또는 제한적 서브픽셀 | **연속 분수 서브픽셀 배치 (Fractional Subpixel Positioning)** (1/4 픽셀 단위 위상 캐싱) → 균일한 자간 |
| **알파 블렌딩 감마** | Windows ClearType 전용 RGB 대비 보정 (약 1.8~2.2) | **전경 밝기 인식 macOS 감마 곡선 블렌딩**. 밝은 배경 위 어두운 글자(감마 ~1.8~2.0)와 다크 모드의 밝은 글자 모두에서 일관된 광학 무게 유지 |

---

## 2. saeot의 FreeType macOS 렌더링 파이프라인

saeot의 `src/engine/`은 ClearType을 완전히 배제하고 다음 6단계 파이프라인으로 macOS 렌더링을 정확히 재현합니다.

### 단계 1: 윤곽선 로드 및 힌팅 옵션 (Outline Loading & Hinting)
```cpp
// 기본값 (kHintingNone — macOS 표준):
FT_Int32 loadFlags = FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP | FT_LOAD_NO_AUTOHINT;
```
- **없음 (`kHintingNone`, 기본/권장)**: TrueType/CFF 힌팅과 오토힌트를 비활성화하여 글자 곡선과 자간 비율을 100% 보존합니다(`DWRITE_GRID_FIT_MODE_DISABLED`).
- **약하게 (`kHintingLight`)**: `FT_LOAD_TARGET_LIGHT` — 수직 방향만 부드럽게 그리드 정렬하여 100% 배율 1080p 모니터에서 가로 획 선명도를 높이면서 수평 자간을 유지합니다.
- **표준 (`kHintingNormal`)**: `FT_LOAD_TARGET_NORMAL` / `FT_LOAD_TARGET_LCD` (`DWRITE_GRID_FIT_MODE_ENABLED`) — 픽셀 격자에 가장 선명하게 정렬합니다.
- 모든 모드에서 `FT_LOAD_NO_BITMAP`으로 거친 내장 비트맵(EBDT/EBLC)을 배제하며, FreeType 내부 `no-stem-darkening = 1` 설정 후 saeot의 통합 광학 스템 다크닝을 일관 적용합니다.

### 단계 2: 합성 스타일 및 가변 폰트(Variable Font) 처리
- **가변 폰트 (OpenType Variable Fonts)**: DirectWrite `IDWriteFontFace5`의 `HasVariations()` / `GetFontAxisValues()`로 `wght`·`wdth`·`opsz` 등 가변 축 좌표를 읽어 인스턴스별 고유 `faceKey`를 부여하고, FreeType `FT_Set_Var_Design_Coordinates`로 정확한 디자인 축 좌표를 적용합니다.
- **합성 볼드(Synthetic Bold)**: 폰트 파일에 볼드 웨이트가 없고 Windows가 `FW_BOLD` 또는 `DWRITE_FONT_SIMULATIONS_BOLD`를 요청한 경우, macOS와 유사한 비율(`ppem / 24.0` 픽셀 수준)의 `FT_Outline_EmboldenXY`를 적용합니다.
- **합성 이탤릭(Synthetic Oblique)**: `lfItalic` 또는 `DWRITE_FONT_SIMULATIONS_OBLIQUE` 요청 시 macOS CoreText의 기울기 행렬(`shear = 0.212556`, 약 12도)을 `FT_Outline_Transform`으로 적용합니다.

### 단계 3: macOS 광학 스템 다크닝 (Optical Stem Darkening / Font Smoothing)
macOS의 `AppleFontSmoothing` 설정(0: 끔, 1: Light, 2: Medium(기본값), 3: Strong)을 FreeType의 26.6 고정소수점 윤곽선 팽창(`FT_Outline_EmboldenXY`)으로 구현합니다.

macOS는 **작은 폰트 크기(8~18 ppem)**에서는 스템이 흐려지지 않도록 상대적으로 강한 팽창을 주고, **큰 제목 크기(32+ ppem)**에서는 원래의 날렵한 서체 디자인을 유지하도록 팽창량을 점진적으로 줄이는 **크기 의존적 감쇠 함수**를 사용합니다.

saeot의 스템 다크닝 공식 (`strength` ∈ `[0.0, 1.5]`, 기본값 `0.55` = macOS Medium):
$$\text{scale}(p) = \text{clamp}\left(\frac{16.0}{\max(p, 8.0)},\; 0.20,\; 1.15\right)$$
$$\Delta x = \text{round}\left(64 \cdot 0.34 \cdot \text{strength} \cdot \text{scale}(p)\right) \quad (\text{26.6 fixed-point})$$
$$\Delta y = \text{round}\left(64 \cdot 0.20 \cdot \text{strength} \cdot \text{scale}(p)\right) \quad (\text{26.6 fixed-point})$$

- 가로($\Delta x$)가 세로($\Delta y$)보다 약간 더 강하게 팽창되어, macOS 특유의 탄탄한 세로 획과 깔끔한 한글 가로 획(맑은 고딕, Pretendard, Apple SD Gothic Neo 등)을 동시에 구현합니다.
- 윤곽선 팽창 후 중심 이동을 보정(`FT_Outline_Translate(-dx/2, -dy/2)`)하여 글자 위치가 우상단으로 밀리는 현상을 방지합니다.

### 단계 4: 적응형 분수 서브픽셀 위치 보정 (Adaptive Subpixel Positioning)
- 사용자가 선택한 정밀도(`1`, `2`, `4`[기본], `8`단계)에 따라 부동소수점 X 좌표를 양자화합니다(대형 제목 `> 24ppem`은 최대 2단계, `> 48ppem` 및 `Aliased 1-bit`는 1단계로 자동 최적화).
- **DPI 분수 자리올림 보정**: 125%·150%·175% DPI에서 자주 발생하는 `frac >= (1 - 0.5 / phases)` 좌표(예: `10.90px`)를 `% phases`로 래핑하지 않고 `phase = phases` (`+64`, 즉 `+1px` 윤곽선 이동)로 처리하여 `bitmap_left`가 자동으로 `+1px` 전진하도록 합니다. 이로써 고DPI/소수 배율 전환 시 글자가 1px 뒤로 튀어 자간이 틀어지는 현상을 원천 차단합니다.

### 단계 5: 필수 픽셀 렌더링 모드 (Grayscale / LCD RGB / LCD BGR / Aliased)
- **그레이스케일 (`kRenderModeMacOSGrayscale`, 기본/권장)**: `FT_RENDER_MODE_NORMAL` — 256단계 순수 그레이스케일 커버리지. 색 번짐 0%로 OLED(WOLED/QD-OLED), HiDPI, 회전 모니터 모두에 최적입니다.
- **서브픽셀 LCD RGB (`kRenderModeMacOSClassicLCD`)**: `FT_RENDER_MODE_LCD` — RGB 스트라이프 모니터용 서브픽셀 렌더링 (`DWRITE_PIXEL_GEOMETRY_RGB`).
- **서브픽셀 LCD BGR (`kRenderModeMacOSClassicLCDBGR`)**: `FT_RENDER_MODE_LCD` + R↔B 서브픽셀 채널 미러링 — BGR 패널 모니터용 (`DWRITE_PIXEL_GEOMETRY_BGR`).
- **픽셀 선명 (`kRenderModeAliasedMono`)**: `FT_RENDER_MODE_MONO` — 1-bit 이진(`0`/`255`) 무안티앨리어싱 픽셀 렌더링 (`DWRITE_RENDERING_MODE_ALIASED`).
- **LCD 필터 (`lcdFilterMode`)**: LCD RGB/BGR 모드에서 `Light` (`FT_LCD_FILTER_LIGHT`, 권장) / `Default` (`FT_LCD_FILTER_DEFAULT`) / `None` (`FT_LCD_FILTER_NONE`) 선택 가능.

### 단계 6: macOS 전경-배경 감마 인식 알파 블렌딩 (Gamma-Aware Blending)
일반적인 단순 선형 알파 블렌딩 $C_{out} = \alpha C_{fg} + (1-\alpha) C_{bg}$를 sRGB 공간에서 그대로 수행하면:
- 흰 배경 위 검은 글자는 실제보다 **지나치게 가늘고 희미하게** 보입니다.
- 검은 배경(다크 모드) 위 흰 글자는 **지나치게 두껍고 번져** 보입니다.

macOS CoreGraphics는 이를 해결하기 위해:
1. 커버리지 알파($\alpha \in [0, 1]$)에 **전경 휘도($L_{fg}$) 의존적 대비/감마 곡선**을 적용합니다:
   - 어두운 텍스트($L_{fg} < 0.5$): $\alpha' = \alpha^{1/\gamma_{dark}}$ (기본 $\gamma_{dark} = 1.45$, 어두운 획의 코어를 선명하게 강화)
   - 밝은 텍스트($L_{fg} \ge 0.5$, 다크 모드): $\alpha' = \alpha^{\gamma_{light}}$ (기본 $\gamma_{light} = 1.12$, 흰 글자 번짐 억제)
2. 이어서 **물리 광량(Gamma 1.8 ~ 2.0) 공간**에서 전경과 배경을 혼합한 뒤 sRGB로 역변환합니다:
   $$C_{out} = \left( \alpha' \cdot C_{fg}^{\gamma} + (1 - \alpha') \cdot C_{bg}^{\gamma} \right)^{1/\gamma}$$
3. DirectWrite (`IDWriteGlyphRunAnalysis::CreateAlphaTexture`) 경로에서는 Direct2D/Skia가 자체 블렌더를 사용하므로, 텍스처 출력 단계에서 macOS 대비 보정 LUT를 커버리지 마스크에 적용하고 `GetAlphaBlendParams` 및 `CreateRenderingParams`/`CreateMonitorRenderingParams`에서 macOS에 최적화된 감마(`1.8f`)와 `clearTypeLevel = 0.0f`를 반환합니다.
4. **투명 32비트 ARGB 표면(UxTheme `BeginBufferedPaint` / DWM 레이어드 타이틀바 오버레이)**: `BlendGrayscalePremulBGRAWithLuma`로 프리멀티플라이드 알파(`RGB * A, A`)를 유지하고, 문자열당 휘도 `luma`를 1회 선계산하여 픽셀 블렌딩 루프를 3~5배 가속합니다.

---

## 3. 프리셋 구성

| 프리셋 이름 | 모드 | 스템 다크닝 | 감마 | 설명 |
|---|---|---|---|---|
| **macOS Sequoia (기본값)** | Grayscale | `0.55` (Medium) | `1.80` | 최신 macOS의 기본 폰트 스무딩과 가장 일치하는 밸런스. 일반/HiDPI/OLED 모니터 모두 권장 |
| **macOS Light (Sharp)** | Grayscale | `0.30` (Light) | `1.65` | Retina / 4K 고DPI(150%~200%) 모니터에서 깔끔하고 선명한 획 선호 시 |
| **macOS Bold (Strong)** | Grayscale | `0.85` (Strong) | `1.95` | 1080p 100% 배율에서 진하고 묵직한 macOS 느낌 선호 시 |
| **macOS Classic LCD** | FreeType Light LCD | `0.45` | `1.80` | macOS High Sierra 시절의 부드러운 서브픽셀 스무딩 (ClearType 미사용) |
| **Windows Native (비활성)** | Passthrough | - | - | 모든 후킹 즉시 우회, 100% Windows 순정 렌더링 |
