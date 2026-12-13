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

    KIND -->|"레거시 Win32 타이틀바"| DWM["dwm.exe 무접촉 · DWMWA_ALLOW_NCPAINT 미사용\nWTNCA_NODRAWCAPTION (1px 테두리·다크 배경 100% 보존)"]
    DWM --> OVL["Smart 1:1 Lockstep (WH_CALLWNDPROC 0px 동기 추적)\n+ Targeted DWM Handoff (상단 Snap Bar · 최대화 · 회전 · Win+Tab)"]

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
| **Raster Fonts (`Terminal`) 하이브리드 폴백** | `conhost.exe`의 `Raster Fonts`(`6×8 ~ 12×16`)에서 순수 ASCII는 원본 비트맵을 0 오버헤드로 유지하고, 한글·CJK·키릴·그리스·확장 라틴(`é`)·박스 드로잉(`┌─█`)·컬러 이모지(`>= 0x80`)만 FreeType 다국어/COLRv1 폴백으로 동일 `dibScratch`에 합성 후 원자적 `BitBlt` + `lpDx` 셀 맞춤 중앙 정렬 (`PolyTextOutW` 항목별 개별 폴백 포함) |

### 3.3 레거시 Win32 타이틀바 Smart 1:1 Lockstep + Targeted DWM Handoff (`titlebar_hook.cpp`)

```mermaid
flowchart LR
    EVT["창 이동 / 크기 / 전환 이벤트"] --> KIND{"변환 유형 판별"}
    KIND -->|"일반 1:1 드래그 · 테두리 리사이즈"| LOCK["Smart 1:1 Lockstep\nWH_CALLWNDPROC(WM_WINDOWPOSCHANGING)\n오버레이 0px 동기 이동 (컬러 이모지 유지)"]
    KIND -->|"상단 Snap Bar (<=24dp) · 가장자리 스냅\n최대화 · 최소화 · 화면 회전 · Win+Tab"| HAND["Targeted Native DWM Handoff\n즉시 SW_HIDE + WTNCA_NODRAWCAPTION=0\n(DWM 스케일·회전·축소판 100% 네이티브)"]
    HAND -->|"OS 애니메이션 ON (최대화·복원·스냅)"| WAIT["애니메이션 재생 시간(330ms) 대기 후\n무깜빡임 0px 원본 정렬 복원"]
    HAND -->|"OS 애니메이션 OFF 또는\nSnap Bar 200dp 하향 복귀"| INSTANT["0ms 즉시 동기 전환\n(오버레이 0px 원본 정렬 복원)"]
```

| 단계 | 구현 상세 |
|---|---|
| **초경량 필터 & 스레드 훅** | `DefWindowProcW/A`, `DefDlgProcW`, `ShowWindow`, `SetWindowTextW/A` + 소유 스레드 `WH_CALLWNDPROC` · `WH_CALLWNDPROCRET` · `WH_GETMESSAGE`(모달 드래그 `WM_MOUSEMOVE` 0지연 선제 감시, `conhost.exe` 포함) |
| **네이티브 크롬 100% 보존** | `DWMWA_ALLOW_NCPAINT`를 사용하지 않고 `SetWindowThemeAttribute(WTNCA_NODRAWCAPTION)`만 적용 — Windows 11 1px 둥근 테두리·강조색·`conhost.exe` 어두운 GDI 영역 100% 보존 |
| **Smart 1:1 Lockstep (이동 · 리사이즈)** | `WM_WINDOWPOSCHANGING` 시점에 일반 드래그뿐 아니라 좌측/상단 테두리 리사이즈에서도 `overlayHwnd`를 동기 이동하고, 확장 리사이즈 중 불필요한 재래스터화를 생략해 WMP Legacy 등 무거운 창에서도 지연 최소화 |
| **Targeted Native DWM Handoff & 애니메이션 연동 전환** | 고속 상향 플릭 예측(`dy <= -12dp`, 상단 `120dp` → `16dp` 투영), 직접 상단 진입 `14dp`, 비클로킹 확장 Snap Bar 창 감지(미확장 시 `48dp` 이탈 즉시 복귀), 멀티모니터 혼합 DPI 커서 모니터 DPI 조회(`ResolveCursorMonitorEffectiveDpi`), 화면 가장자리 스냅, 최대화/최소화, `WM_DPICHANGED`/`WM_DISPLAYCHANGE`(1프레임 `16ms`), `DWMWA_CLOAKED`, `Win+Tab`/`Alt+Tab`에서만 네이티브 DWM 캡션으로 인계. 일반 공간 드롭 시 불필요한 330ms 대기 없이 0ms 즉시 복원하며, 최대화·복원·스냅은 `SPI_GETANIMATION`·`SPI_GETCLIENTAREAANIMATION`을 실시간 조회해 **OS 애니메이션 활성 시 330ms 대기 후 무깜빡임 전환**, **비활성 시 0ms 즉시 전환** |
| **전 DPI(100%~600%) · 전 창 스타일 · 6K/8K 0px 정렬 & 무깜빡임 전환** | `16384×384` · `600% DPI`(`ppem <= 128`, 접근성 텍스트 확대 포함) 지원 및 제목 폭 기반 경량 DIB 할당(렌더링 실패 시 원본 DWM 캡션 숨김 자동 차단). `SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS)` + `GetTextMetricsW` 캐싱 기반 `((h - tmHeight) / 2) + tmAscent` 수직 0px 정렬(100%~400% 전 구간 30/30 오차 0px) 및 `extOff + 2*borderPx + SM_CXSMICON + 5dp` 기반 11종 창 스타일(`Sizable`, `FixedSingle`, `FixedDialog`, `Fixed3D`, `ToolWindow`, `Maximized`) 0px 수평 정렬, `capBtnRc.right > winW + 16` 가드, `ShowWindow(SW_SHOWNOACTIVATE)` → `SetNativeCaptionHidden(true)` 무깜빡임 전환 |
