# macOS 스타일 컬러 이모지 · 콘솔 · 레거시 타이틀바 명세

## 1. 컬러 이모지 4대 포맷 지원 표

| 포맷 | 대표 폰트 | `saeot` 구현 방식 |
|---|---|---|
| **COLRv1** | Windows 11 `seguiemj.ttf` (Fluent 3D), Noto COLRv1 | FreeType 2.13.3 Paint Tree 직접 평가 (선형/방사형/스윕 그라디언트, 2D 아핀 변환, 클립 마스크, Porter-Duff/CSS 합성 → 32비트 Premultiplied BGRA) |
| **COLRv0** | 구형 Segoe UI Emoji, Twemoji COLR | `FT_Get_Color_Glyph_Layer` + `FT_Palette_Select` 무힌팅 래스터화 후 CPAL 팔레트 `SRC_OVER` 합성 |
| **sbix** | `Apple Color Emoji.ttc` / `.ttf` | SFNT `sbix` 스트라이크(20~160px) 직접 파싱 → Windows WIC 디코딩 → Mitchell-Netravali 바이큐빅 리샘플링 |
| **CBDT / CBLC** | 클래식 `NotoColorEmoji.ttf` | `FT_LOAD_COLOR` (`FT_PIXEL_MODE_BGRA`) + 스트라이크 선택 & 바이큐빅 리샘플링 |

---

## 2. 컬러 이모지 · `conhost.exe` · 레거시 타이틀바 통합 흐름

```mermaid
flowchart TD
    IN["텍스트 출력\n(GDI · Uniscribe · GDI+ · 콘솔 · 타이틀바)"] --> KIND{"소스 유형"}

    KIND -->|"일반 GDI / ScriptTextOut"| SYM{"SYMBOL_CHARSET?"}
    SYM -->|"Yes"| KEEP_SYM["심볼 폰트 그대로 유지\n(이모지 치환 차단)"]
    SYM -->|"No"| REV["이모지 코드포인트 감지 또는\n단색 글리프 역매핑 + HasColorGlyph 검증"]

    KIND -->|"conhost.exe (cmd/pwsh)"| VIS{"가시 ConsoleWindowClass?"}
    VIS -->|"No (ConPTY)"| SKIP_CON["미주입 (HEADLESS 유지)"]
    VIS -->|"Yes"| FIT["seguiemj.ttf 제로카피 매핑\n고정폭 lpDx 셀 비율 맞춤 축소·중앙 정렬\n터미널 기호(─ ❯) 보존"]

    KIND -->|"레거시 Win32 타이틀바"| DWM["dwm.exe 무접촉\nWTNCA_NODRAWCAPTION 단색 제목 숨김"]
    DWM --> OVL["클릭-투과 ARGB 레이어드 오버레이\nDWM 애니메이션 260ms 동기화\nWH_CALLWNDPROCRET 드래그 0px 추적"]

    REV --> CASCADE["이모지 폰트 자동 탐색\n1. Apple Color Emoji\n2. Windows 11 seguiemj.ttf\n3. Noto / Twemoji"]
    FIT --> CASCADE
    OVL --> CASCADE
    CASCADE --> BLEND["스템 다크닝 자동 차단\n32비트 Premultiplied BGRA 정밀 합성"]
```

---

## 3. 영역별 핵심 메커니즘 요약

### 3.1 레거시 Win32 UI (`DrawTextW` · `DrawThemeTextEx` · GDI+)

| 과제 | `saeot` 해결 방식 |
|---|---|
| **Windows 11 내부 우회 경로** | `gdi32.dll` + `gdi32full.dll`의 `ExtTextOut`/`TextOut`/`PolyTextOut` 및 `ScriptTextOut` 동시 후킹 |
| **단색 심볼 이모지 폴백** | `LookupEmojiCodepointForGlyph()` 역매핑 + `HasColorGlyph()` 검증으로 단색 이모지만 풀컬러로 승격 |
| **투명 32비트 ARGB DIB** | `BlendPremultipliedBGRA` (`outA = srcA + dstA*(1-srcA)`)로 UxTheme 투명 표면에서도 검은 테두리 0 |
| **컬러 경계 아티팩트** | 컬러 폰트(`FT_HAS_COLOR`) 감지 시 스템 다크닝 자동 비활성화 |

### 3.2 Windows 기본 콘솔 (`conhost.exe` · `cmd` / `pwsh`)

| 항목 | 구현 상세 |
|---|---|
| **PID 스푸핑 우회** | `TH32CS_SNAPTHREAD` + `EnumThreadWindows`로 가시 `ConsoleWindowClass` 소유 `conhost.exe`만 선별 주입 |
| **메모리·성능 최적화** | `seguiemj.ttf` 제로카피 매핑 + 54바이트 `'head'` 2차 캐시 (매 줄 12.9MB 복사 제거) |
| **ZWJ·스킨톤·가변 폰트** | Uniscribe GSUB 셰이핑 보존(`👩‍💻`, `👍🏽`), `Cascadia Mono Light/Bold` `wght` 축 자동 반영, `lpDx` 셀 맞춤 축소 |

### 3.3 레거시 Win32 타이틀바 오버레이 (`titlebar_hook.cpp`)

| 단계 | 구현 상세 |
|---|---|
| **초경량 필터** | `DefWindowProcW/A`, `DefDlgProcW`(x86은 `RealDefWindowProc*` 간접 점프 추적), `ShowWindow`, `SetWindowTextW/A` + 소유 스레드 `WH_CALLWNDPROCRET` (`conhost.exe` 드래그 추적) |
| **대상 판별** | `DWMWA_EXTENDED_FRAME_BOUNDS` 기하학 검증으로 모던 커스텀 크롬 앱(`Chrome_WidgetWin_*`, `CabinetWClass`, `ApplicationFrameWindow`, `MozillaWindowClass`) 제외 |
| **네이티브 크롬 보존** | `SetWindowThemeAttribute(WTNCA_NODRAWCAPTION)` 동적 호출 — 둥근 모서리·그림자·버튼·Snap Layout·강조색 100% 유지 |
| **오버레이 합성** | `WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW` + `RenderStringToPremulBGRA`(다국어 8슬롯 폴백 + 풀컬러 이모지 + 말줄임 `…`) + DWM 260ms 애니메이션 숨김·페이드인 |
| **즉시 복구** | 비활성화/언로드 시 오버레이 파괴 및 `WTNCA_NODRAWCAPTION = 0` 즉시 복원 (`EnableTitlebarEmoji=1` 개별 토글 가능) |
