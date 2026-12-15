# macOS 폰트 렌더링 명세 및 FreeType 구현 원리

## 1. Windows ClearType vs macOS CoreGraphics/CoreText

| 비교 항목 | Windows ClearType (기본) | macOS CoreGraphics / CoreText (`saeot`) |
|---|---|---|
| **힌팅 (Grid-Fitting)** | 강한 바이트코드/ClearType 힌팅으로 픽셀 격자 강제 맞춤 | **무힌팅 (`kHintingNone`) 기본** — 원형 베지어 곡선과 자간 100% 보존 |
| **안티앨리어싱** | 수평 3배 RGB 서브픽셀 (OLED·회전 모니터 색 번짐) | **순수 그레이스케일 (색 번짐 0%)** + 선택적 LCD RGB/BGR · Aliased |
| **획 두께 보정** | 없음 (힌팅으로 1px 강제) | **광학 스템 다크닝 (Stem Darkening)** — 크기별 감쇠 윤곽선 팽창 |
| **수평 배치** | 정수 픽셀 스냅(GDI) 또는 제한적 서브픽셀 | **1/4px 분수 서브픽셀 위치 보정** + DPI 자리올림 보정 |
| **알파 블렌딩** | ClearType RGB 대비 보정 | **전경 휘도 인식 감마 블렌딩** (라이트/다크 모드 균일 무게) |

---

## 2. 6단계 macOS 렌더링 파이프라인

```mermaid
flowchart LR
    S1["1. 윤곽선 로드\nFT_LOAD_NO_HINTING\nEBDT 무시 선택"] -->
    S2["2. 가변축 & 합성\nVariable wght/wdth/opsz\n합성 볼드 · 이탤릭(12°)"] -->
    S3["3. 광학 스템 다크닝\nFT_Outline_EmboldenXY\n중심 이동 보정"] -->
    S4["4. 분수 서브픽셀\n1/2/4/8단계 위상 양자화\nDPI +1px 자리올림"] -->
    S5["5. 픽셀 래스터화\nGrayscale / LCD RGB·BGR\nAliased 1-bit"] -->
    S6["6. 감마 인식 블렌딩\n전경 휘도 L_fg 판별\nGamma 1.8 공간 합성"]
```

### 핵심 수식 (광학 스템 다크닝 & 감마 블렌딩)

- **스템 다크닝** (`strength` ∈ `[0.0, 1.5]`, 기본 `0.45` = macOS Classic Grayscale):
  $$\text{scale}(p) = \text{clamp}\left(\frac{16.0}{\max(p, 8.0)},\; 0.20,\; 1.15\right)$$
  $$\Delta x = \text{round}(64 \cdot 0.34 \cdot \text{strength} \cdot \text{scale}(p)), \quad \Delta y = \text{round}(64 \cdot 0.20 \cdot \text{strength} \cdot \text{scale}(p))$$
- **전경 휘도 인식 감마 블렌딩**:
  - 어두운 글자 ($L_{fg} < 0.5$): $\alpha' = \alpha^{1/\gamma_{dark}}$ (기본 `1.38`)
  - 밝은 글자 ($L_{fg} \ge 0.5$, 다크 모드): $\alpha' = \alpha^{\gamma_{light}}$ (기본 `1.10`)
  - 물리 광량 혼합: $C_{out} = \left( \alpha' \cdot C_{fg}^{\gamma} + (1 - \alpha') \cdot C_{bg}^{\gamma} \right)^{1/\gamma}$

---

## 3. 심볼 · 이모지 · 다국어 글리프 해석 흐름 (`v1.4.14`)

```mermaid
flowchart TD
    IN["문자 입력 (codepoint / charsetHint)"] --> SYM{"SYMBOL_CHARSET?"}
    SYM -->|"Yes (Webdings/Wingdings/Marlett)"| MSSYM["FT_ENCODING_MS_SYMBOL\n0x0000..0x00FF -> 0xF000+cp"]
    MSSYM -->|"미매핑 시"| GDIGID["GetGlyphIndicesW 폴백\n(CP1252 확장 등 100% 일치)"]
    SYM -->|"No"| EMO{"컬러 이모지 대상?"}
    EMO -->|"Yes"| EMOFACE["Apple Color Emoji ->\nSegoe UI Emoji -> Noto"]
    EMO -->|"No"| PRI["주 폰트 FT_Get_Char_Index"]
    PRI -->|"gidx != 0"| RAST["FreeType macOS 래스터화"]
    PRI -->|"gidx == 0 & cp >= 0x80"| FB["ResolveSystemFallbackGlyph\n(문자셋 기반 8슬롯 제로카피 캐스케이드)"]
    FB -->|"찾음"| RAST
    FB -->|"미설치 스크립트"| NAT["네이티브 GDI FontLink 폴백\n(.notdef 두부 차단)"]
    GDIGID --> RAST
    EMOFACE --> RAST
```

### 문자셋(`charsetHint`)별 제로카피 시스템 폴백 우선순위

| GDI 문자셋 (`lfCharSet` / `tmCharSet`) | 1순위 폴백 | 후속 폴백 체인 |
|---|---|---|
| `GB2312_CHARSET` (중국어 간체) | `msyh.ttc` (Microsoft YaHei) | `simsun.ttc` → `msjh.ttc` → `malgun.ttf` → `YuGothR.ttc` → `segoeui.ttf` |
| `CHINESEBIG5_CHARSET` (중국어 번체) | `msjh.ttc` (Microsoft JhengHei) | `msyh.ttc` → `simsun.ttc` → `malgun.ttf` → `YuGothR.ttc` → `segoeui.ttf` |
| `SHIFTJIS_CHARSET` (일본어) | `YuGothR.ttc` / `meiryo.ttc` | `malgun.ttf` → `msyh.ttc` → `msjh.ttc` → `simsun.ttc` → `segoeui.ttf` |
| `THAI_CHARSET` (태국어) | `LeelawUI.ttf` | `segoeui.ttf` → `Nirmala.ttf` |
| `ARABIC`/`HEBREW`/`GREEK`/`RUSSIAN`/`VIETNAMESE` 등 | `segoeui.ttf` | `Nirmala.ttf` → `malgun.ttf` → `msyh.ttc` |
| `HANGEUL_CHARSET` / `DEFAULT_CHARSET` (기본) | `malgun.ttf` (Malgun Gothic) | `msyh.ttc` → `msjh.ttc` → `YuGothR.ttc` → `simsun.ttc` → `segoeui.ttf` → `Nirmala.ttf` → `LeelawUI.ttf` |

---

## 4. 픽셀 · 힌팅 옵션 및 프리셋 표

### 픽셀 & 힌팅 옵션

| 옵션 | 선택값 | 동작 설명 |
|---|---|---|
| **픽셀 모드** | `Grayscale` (권장) / `LCD RGB` / `LCD BGR` / `Aliased 1-bit` | `FT_RENDER_MODE_NORMAL` / `LCD` / `LCD`(R↔B) / `MONO` |
| **힌팅 모드** | `None` (권장) / `Light` / `Normal` | 무힌팅(`NO_HINTING`) / 수직 약한 힌팅(`TARGET_LIGHT`) / 격자 맞춤(`TARGET_NORMAL`) |
| **LCD 필터** | `Light` (권장) / `Default` / `None` | LCD 모드 색 번짐 억제 강도 (`FT_LCD_FILTER_*`) |
| **서브픽셀 단계** | `1` / `2` / `4` (기본) / `8` | 소수 X 위상 캐시 단계 (`>24ppem` 최대 2, `>48ppem`·`Aliased`는 1 자동 최적화) |
| **EBDT 무시** | `1` (기본) / `0` | 굴림·바탕·SimSun·Calibri 등의 1비트 내장 비트맵 무시(컬러 이모지 `CBDT`는 보존) |

### 기본 프리셋

| 프리셋 | 모드 | 스템 다크닝 | 감마 | 라이트/다크 대비 | 권장 환경 |
|---|---|---|---|---|---|
| **macOS Classic Grayscale (기본)** | Grayscale | `0.45` | `1.80` | `1.38` / `1.10` | **기본값** — Classic(Light LCD) 튜닝 + 색 번짐 0% 순수 그레이스케일 |
| **macOS Sequoia** | Grayscale | `0.55` | `1.80` | `1.45` / `1.12` | 일반 · HiDPI · OLED 균형 |
| **macOS Light (Sharp)** | Grayscale | `0.30` | `1.65` | `1.25` / `1.05` | 4K · Retina 고DPI(150%~200%) |
| **macOS Strong (Bold)** | Grayscale | `0.85` | `1.95` | `1.65` / `1.18` | 1080p 100% 배율 진한 가독성 |
| **macOS Classic (Light LCD)** | LCD RGB (Light) | `0.45` | `1.80` | `1.38` / `1.10` | 구형 macOS 스타일 RGB LCD 패널 |
| **Windows Native** | Passthrough | - | - | - | 즉시 순정 Windows 우회 |
