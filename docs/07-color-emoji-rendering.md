# 컬러 이모지 · 콘솔 · 레거시 타이틀바 명세

## 1. 컬러 이모지 4대 포맷

| 포맷 | 대표 폰트 | 구현 |
|---|---|---|
| **COLRv1** | Windows 11 `seguiemj.ttf`, Noto COLRv1 | FreeType 2.13.3 Paint Tree 평가(그라디언트, 2D 아핀, 클립, 합성 → 32비트 Premultiplied BGRA) |
| **COLRv0** | 구형 Segoe UI Emoji, Twemoji COLR | `FT_Get_Color_Glyph_Layer` + `FT_Palette_Select` 무힌팅 래스터화, CPAL `SRC_OVER` 합성 |
| **sbix** | `Apple Color Emoji.ttc` / `.ttf` | SFNT `sbix` 스트라이크(20~160px) 파싱 → WIC 디코딩 → 바이큐빅 리샘플링 |
| **CBDT / CBLC** | `NotoColorEmoji.ttf` | `FT_LOAD_COLOR` (`FT_PIXEL_MODE_BGRA`) + 스트라이크 선택·바이큐빅 리샘플링 |

---

## 2. 통합 렌더링 흐름

```mermaid
flowchart TD
    IN["텍스트 출력\n(GDI · Uniscribe · GDI+ · 콘솔 · 타이틀바)"] --> KIND{"소스 유형"}

    KIND -->|"GDI / ScriptTextOut"| SYM{"SYMBOL_CHARSET?"}
    SYM -->|"Yes"| KEEP_SYM["심볼 폰트 유지\n(이모지 치환 차단)"]
    SYM -->|"No"| REV["이모지 감지 또는\n단색 글리프 역매핑 + HasColorGlyph"]

    KIND -->|"conhost.exe (cmd/pwsh)"| VIS{"가시 ConsoleWindowClass?"}
    VIS -->|"No (ConPTY)"| SKIP_CON["미주입 (HEADLESS)"]
    VIS -->|"Yes"| FIT["seguiemj.ttf 제로카피 매핑\nlpDx 셀 맞춤 축소·중앙 정렬\n터미널 기호(─ ❯) 보존"]

    KIND -->|"레거시 Win32 타이틀바"| DWM["dwm.exe 무접촉 · DWMWA_ALLOW_NCPAINT 미사용\nWTNCA_NODRAWCAPTION (테두리·다크 배경 보존)"]
    DWM --> OVL["Smart 1:1 Lockstep (WH_CALLWNDPROC 0px 추적)\n+ Targeted DWM Handoff (Snap Bar · 최대화 · 회전 · Win+Tab)"]

    REV --> CASCADE["이모지 폰트 탐색\n1. Apple Color Emoji\n2. seguiemj.ttf\n3. Noto / Twemoji"]
    FIT --> CASCADE
    OVL --> CASCADE
    CASCADE --> BLEND["스템 다크닝 자동 차단\n32비트 Premultiplied BGRA 합성"]
```

---

## 3. 영역별 메커니즘

### 3.1 레거시 Win32 UI (`DrawTextW` · `DrawThemeTextEx` · GDI+)

| 과제 | 해결 |
|---|---|
| **Windows 11 이중 경로** | `gdi32.dll` + `gdi32full.dll`의 `ExtTextOut`/`TextOut`/`PolyTextOut` 및 `ScriptTextOut` 동시 후킹 |
| **단색 이모지 폴백** | `LookupEmojiCodepointForGlyph()` + `HasColorGlyph()` 검증 후 단색 이모지만 풀컬러 승격 |
| **32비트 ARGB DIB** | `BlendPremultipliedBGRA` (`outA = srcA + dstA*(1-srcA)`)로 투명 표면 검은 테두리 차단 |
| **컬러 외곽 번짐** | `FT_HAS_COLOR` 감지 시 스템 다크닝 자동 비활성화 |

### 3.2 Windows 콘솔 (`conhost.exe`)

| 항목 | 구현 |
|---|---|
| **가시 창 선별** | `TH32CS_SNAPTHREAD` + `EnumThreadWindows`로 가시 `ConsoleWindowClass` 소유 `conhost.exe`만 주입 |
| **메모리 최적화** | `seguiemj.ttf` 제로카피 매핑 + 54바이트 `'head'` 2차 캐시 |
| **ZWJ · 스킨톤 · 가변 폰트** | Uniscribe GSUB 보존(`👩‍💻`, `👍🏽`), `Cascadia Mono` `wght` 축 반영, `lpDx` 셀 맞춤·캐럿 정렬 |
| **하이브리드 `Raster Fonts`** | 7-bit ASCII는 원본 `Terminal` 비트맵 유지, 비ASCII·박스 드로잉·컬러 이모지만 FreeType 폴백 합성 후 원자적 `BitBlt` |

### 3.3 레거시 Win32 타이틀바 (`titlebar_hook.cpp`)

```mermaid
flowchart LR
    EVT["창 이동 / 크기 / 전환"] --> KIND{"변환 유형"}
    KIND -->|"일반 드래그 · 테두리 리사이즈"| LOCK["Smart 1:1 Lockstep\nWH_CALLWNDPROC(WM_WINDOWPOSCHANGING)\n오버레이 0px 동기 추적"]
    KIND -->|"Snap Bar (<=24dp) · 가장자리 스냅\n최대화 · 최소화 · 회전 · Win+Tab"| HAND["Targeted Native DWM Handoff\nSW_HIDE + WTNCA_NODRAWCAPTION=0\n(DWM 네이티브 애니메이션)"]
    HAND -->|"OS 애니메이션 ON"| WAIT["330ms 대기 후 0px 정렬 복원"]
    HAND -->|"OS 애니메이션 OFF 또는\nSnap Bar 복귀"| INSTANT["0ms 즉시 0px 정렬 복원"]
```

- **감시 경로**: `DefWindowProcW/A`, `DefDlgProcW`, `ShowWindow`, `SetWindowTextW/A`와 `WH_CALLWNDPROC`/`WH_CALLWNDPROCRET`/`WH_GETMESSAGE` 결합.
- **크롬 보존**: `WTNCA_NODRAWCAPTION`만 사용해 Windows 11 둥근 테두리·강조색·`conhost.exe` 다크 배경 유지.
- **애니메이션 연동**: `SPI_GETANIMATION`·`SPI_GETCLIENTAREAANIMATION` 조회로 ON 시 330ms 대기, OFF 시 0ms 복원.
- **HiDPI · 8K 정렬**: 최대 `16384×384` · `600% DPI`, `SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS)` 기반 수직·11종 스타일 수평 **0px 정렬**.

---

*Copyright © 2026-2027 sky923 (새옷 · saeot) · MIT License*
