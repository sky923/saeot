# saeot 개발 작업 로그 및 검증 보고서 (Changelog & Worklog)

**최신 버전**: `v2.7.1` · **검증 환경**: Windows 11 Pro (`26300`), MSVC 19.52 (VS 18 Community), Windows SDK `10.0.26100.0`, CMake + Ninja  

> [!TIP]
> 본 문서는 v1.0 초기 구축부터 최신 릴리스까지 시간순으로 누적 기록되어 있습니다. 최신 변경 사항은 아래 빠른 목차로 바로 이동하세요.

### 최신 릴리스 빠른 이동 (Latest Releases)

| 버전 | 주요 변경 요약 | 바로가기 |
|---|---|---|
| **v2.7.1** | GDI+ 이미지 기반 `0x000D0B0C` 검은/남색 테두리 버그 수정(`Samsung Settings`·`Microsoft Excel`), 인터랙티브 MSI(`msiexec.exe`) 선택적 후킹(EBDT 억제), DirectWrite `BitmapRenderTarget` 알파 보존·Direct2D `ALIASED` `EndDraw` 수정, 바로가기 `숨기기` 검은 사각형 수정, 폰트 교체 현재 위치 스크롤 및 앱 내부 복사·붙여넣기 버튼 추가 | [109. v2.7.1 ↓](#v2-7-1) |
| **v2.7.0** | 크로미움 50% 뷰포트 DPI 버그 수정, Firefox/Chrome UI 폰트 크기 상속·전파, 즉시 적용·각주 정비, `시스템 설정` 탭(바로가기 화살표·UAC 방패 크기별 교체), 폰트 크기 배지 생략 방지, 문서·io 가독성 개편 | [108. v2.7.0 ↓](#v2-7-0) |
| **v2.6.0** | 모던 Windows 11 UI(WinUI 3/XAML) 폰트·크기 교체, 사실적 미리보기, 개발 정보 카드, 사이드바 버전 위치 교정 | [107. v2.6.0 ↓](#v2-6-0) |
| **v2.5.1** | 설정 창 타이틀바 iOS/Android 토글 리디자인, 전 페이지 유동 반응형 레이아웃, 단일 `VERSION` 통합 | [106. v2.5.1 ↓](#v2-5-1) |
| **v2.5.0** | 윈도우 UI 시스템 폰트 크기 지정·실시간 표기, 콤보박스 스크롤/창 밖 노출 버그 수정 | [105. v2.5.0 ↓](#v2-5-0) |
| **v2.4.1** | 대만 번체 중국어(`zh-tw`) 앱·공식 웹페이지 5개 언어 확장 | [104. v2.4.1 ↓](#v2-4-1) |
| **v2.4.0** | 일본어(`ja`)·중국어 간체(`zh-cn`) 앱·공식 웹페이지 다국어 확장 | [103. v2.4.0 ↓](#v2-4-0) |
| **v2.3.x** | 앱/트레이 아이콘 전면 리디자인, ZWJ/스킨톤 이모지, `conhost` 복합 이모지 캐럿/선택, GDI Scaling & 가로 스케일 보호 | [93. v2.3.0 ↓](#v2-3-0) |

---

## 1. 작업 단계별 구현 요약

### 단계 1: 프로젝트 구조 수립 및 아키텍처 문서화
- `C:\Projects\saeot` 디렉터리 계층 구성 (`src/common`, `src/engine`, `src/hook`, `src/service`, `src/tray`, `src/cli`, `tests`, `scripts`, `docs`, `third_party`)
- 시스템 아키텍처, macOS 렌더링 명세, Windows 11 API 후킹 전략, 7단계 안전 장치 문서 작성:
  - `README.md`
  - `docs/01-architecture.md`
  - `docs/02-macos-rendering-spec.md`
  - `docs/03-windows-font-apis.md`
  - `docs/04-safety-and-recovery.md`
  - `docs/05-build-and-deployment.md`

### 단계 2: 서드파티 의존성 확보 (정적 링크 구성)
- `third_party/freetype` (`VER-2-13-3`, 공식 FreeType 저장소)
- `third_party/minhook` (`v1.3.4`, 공식 MinHook 저장소)
- 외부 런타임 DLL 의존성을 완전히 없애기 위해 `FT_DISABLE_ZLIB/BZIP2/PNG/HARFBUZZ/BROTLI=ON`, `BUILD_SHARED_LIBS=OFF`, MSVC 정적 CRT(`/MT`)로 통합 구성.

### 단계 3: FreeType 기반 macOS 렌더링 엔진 구현 (`src/engine/`)
- `macos_blending.h/.cpp` (`MacOSGammaBlender`):
  - macOS 표준 감마(기본 `1.80`) 기반 `sRGB <-> Linear` 룩업 테이블 구축
  - 전경 휘도(Rec.709 Luma) 기반 대비 보정 곡선 적용:
    - 라이트 모드 어두운 텍스트: `darkTextContrast = 1.45`로 획 코어 밀도 강화
    - 다크 모드 밝은 텍스트: `lightTextContrast = 1.12`로 흰 글자 번짐 억제
  - DirectWrite 텍스처 전용 광학 커브(`ShapeDirectWriteAlpha`) 제공
- `macos_freetype_engine.h/.cpp` (`MacOSFreeTypeEngine`):
  - `FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP | FT_LOAD_NO_AUTOHINT`로 Windows ClearType 힌팅 완전 배제
  - 크기 적응형 광학 스템 다크닝(`FT_Outline_EmboldenXY` + 중심 이동 보정 `FT_Outline_Translate`) 구현
  - 4위상 분수 서브픽셀 위치 보정(`subpixelPhases = 4`) 및 4,096 엔트리 LRU 글리프 캐시 구현
  - 합성 볼드 / macOS 12도 합성 이탤릭(`shear = 0.212556`) 및 `.ttc` 폰트 컬렉션 자동 인덱스 매칭 지원
  - 기본 **macOS Sequoia 순수 그레이스케일** 모드 + 선택적 **macOS Classic FreeType Light LCD** 모드

### 단계 4: 공유 메모리 IPC 및 7단계 안전 복구 시스템 (`src/common/`)
- `saeot_shared.h/.cpp`:
  - x64 / x86 간 ABI 바이트 오프셋이 완전히 일치(`#pragma pack(push, 8)` + `static_assert`)하는 `Global\saeotSharedControl_v1` 공유 메모리 블록 구현
  - Windows 11 AppContainer(`S-1-15-2-1`) 접근 가능 SDDL 보안 서술자 적용
  - 원자적 `enabled` / `emergencyKill` / `generation` 플래그로 O(1) 즉시 순정 패스스루 및 무중단 설정 핫 리로드 구현
- `saeot_config.h/.cpp`:
  - `%ProgramData%\saeot\saeot.ini` 저장/로드 및 30종 필수 시스템/PPL/안티치트 프로세스 원천 제외 목록
- `saeot_safety.h/.cpp`:
  - `IsWindowsSafeMode()` (`SM_CLEANBOOT`), `IsBootBypassKeyHeld()` (`Left Ctrl + Left Shift`)
  - `StartupWatchdog` (60초 내 3회 이상 비정상 종료 시 자동 안전 우회 모드 진입)
  - `NativeRegistryGuard` (Windows 순정 ClearType 설정 최초 1회 백업 및 원복)
  - `GrantAppContainerReadExecuteAcl()` (UWP/WinUI3 AppContainer용 DLL ACL 자동 부여)
  - `BroadcastSystemFontRefresh()` (시스템 전역 즉시 리페인트)

### 단계 5: 전 계층 Windows 11 API 후킹 DLL (`src/hook/`)
- `gdi_hook.h/.cpp`:
  - `gdi32.dll`과 `gdi32full.dll`의 `ExtTextOutW` / `ExtTextOutA` 이중 진입점 모두 후킹 (재진입 가드로 중복 렌더링 방지)
  - `ETO_GLYPH_INDEX`(Uniscribe 한글/복합 스크립트), `ETO_OPAQUE`, `ETO_CLIPPED`, `ETO_PDY`, `lpDx`, 정렬(`TA_*`), 클리핑 영역, 밑줄/취소선 완벽 지원
  - 스레드 로컬 재사용 32비트 DIBSection 스크래치 버퍼 및 SEH(`__try / __except`) 예외 서킷 브레이커 적용
- `dwrite_hook.h/.cpp`:
  - `DWriteCreateFactory` 후킹 + 기존 실행 중인 앱에도 즉시 적용되는 Isolated Factory VTable 프로빙 기법 적용
  - Windows 11 SDK `10.0.26100.0` 기준으로 검증된 정확한 VTable 슬롯 후킹:
    - `IDWriteFactory::CreateCustomRenderingParams` (slot 12)
    - `IDWriteFactory::CreateGlyphRunAnalysis` (slot 23)
    - `IDWriteFactory2::CreateGlyphRunAnalysis` (slot 30)
    - `IDWriteFactory3::CreateGlyphRunAnalysis` (slot 31)
  - 커스텀 `saeotGlyphRunAnalysis` COM 객체 구현: `IDWriteFontFace`에서 원본 폰트 바이너리를 직접 추출해 FreeType으로 래스터화하고, `DWRITE_TEXTURE_CLEARTYPE_3x1` 요청에도 색 번짐 없는 순수 macOS 그레이스케일 `(A, A, A)` 및 `clearTypeLevel = 0.0f`, `gamma = 1.80f` 공급
  - `enabled == 0` 시 이미 생성된 COM 인스턴스까지 즉시 원본 DirectWrite로 위임
- `d2d_gdiplus_hook.h/.cpp`:
  - `D2D1CreateFactory` 및 `GdipSetTextRenderingHint` 후킹으로 Direct2D/GDI+의 ClearType 강제 지정 차단
- `dllmain.cpp`:
  - 로더 락 외부 지연 초기화 스레드 + `LoadLibraryExW` 지연 로드 DLL 감시 + `WH_CBT` 콜백(`saeotCbtHookProc`) Export

### 단계 6: 항시 활성 서비스, 트레이 GUI, CLI, 복구 스크립트
- `src/service/main.cpp`, `injector.cpp`, `helper32_main.cpp`:
  - x64 `saeot_svc.exe` + x86(WoW64) `saeot_helper32.exe` 이중 아키텍처 인젝션 및 `WH_CBT` 데스크톱 후킹
- `src/tray/main.cpp`:
  - Windows 11 트레이 컨트롤러, 실시간 라이트/다크 모드 비교 프리뷰 & 슬라이더 튜닝 창, 글로벌 긴급 해제 단축키 **`Ctrl + Alt + Shift + F12`**
- `src/cli/main.cpp`:
  - `status`, `enable`, `disable`, `preset`, `install`, `uninstall`, `start`, `preview`, `emergency-stop`
- `scripts/build.ps1`, `install.ps1`, `uninstall.ps1`, `restore-native.ps1`

---

## 2. 개발 중 발견 및 해결한 주요 기술 이슈

1. **Windows 11 26H2 `gdi32.dll` vs `gdi32full.dll` 이중 진입점 발견**:
   - 최초 빌드 테스트 시 `gdi32full.dll!ExtTextOutW`만 후킹했으나, Windows 11 26H2에서 `gdi32.dll!ExtTextOutW`(`0x7FFC8E0D4470`)와 `gdi32full.dll!ExtTextOutW`(`0x7FFC8C1E7460`)가 서로 다른 함수 주소를 가지며, 일반 GDI 클라이언트는 `gdi32.dll!ExtTextOutW` → 내부 미공개 `ExtTextOutWImpl` 경로를 탐.
   - **해결**: `InstallGdiHooks()`가 두 모듈의 주소가 다를 때 양쪽 모두 후킹하고 `ReentrancyGuard`로 중복 진입을 차단하도록 수정 → GDI `ExtTextOutW` 100% 인터셉트 및 ClearType 색 번짐 0픽셀 검증 통과.
2. **MSVC `mspdbsrv.exe` C1902 충돌 방지**:
   - CMake `CMP0141` (`CMAKE_MSVC_DEBUG_INFORMATION_FORMAT=Embedded`, `/Z7`)을 적용하여 병렬 Ninja 빌드 안정성 및 속도 확보.
3. **CLI 파이프 출력 인코딩 정리**:
   - `_O_U16TEXT` 대신 `SetConsoleOutputCP(CP_UTF8)`로 전환하여 PowerShell 파이프 및 일반 터미널 모두에서 깨짐 없는 출력 확인.

---

## 3. 최종 검증 결과

### 3.1 빌드 및 바이너리 의존성 감사 (`dumpbin /dependents`)
- **x64 릴리스 빌드**: 71/71 타겟 성공 (`saeot_hook64.dll`, `saeot_svc.exe`, `saeot_tray.exe`, `saeot_cli.exe`, `saeot_tests.exe`)
- **x86 릴리스 빌드**: 65/65 타겟 성공 (`saeot_hook32.dll`, `saeot_helper32.exe`)
- **후킹 DLL 의존성 검증**: `saeot_hook64.dll`과 `saeot_hook32.dll` 모두 오직 Windows 기본 시스템 DLL 4개(`GDI32.dll`, `USER32.dll`, `SHELL32.dll`, `KERNEL32.dll`)에만 의존 — **외부 런타임/서드파티 DLL 의존성 0개**.

### 3.2 자동화 테스트 스위트 (`dist\saeot_tests.exe`)
- **총 44개 검증 항목 중 44개 PASS, 0개 FAIL**:
  - 공유 메모리 IPC / 긴급 킬 스위치 / 안전 모드 감지 / 필수 제외 프로세스 검증: **12/12 PASS**
  - FreeType 2.13.3 macOS 엔진 (무힌팅, 스템 다크닝 +28.2% 획 밀도 증가, 4위상 서브픽셀, 라이트/다크 감마 블렌딩, R==G==B 0% 색 번짐): **12/12 PASS**
  - 라이브 GDI `ExtTextOutW` 후킹 (`CLEARTYPE_QUALITY` 요청에도 0개 색 번짐 픽셀, `enabled=0` 즉시 순정 우회): **9/9 PASS**
  - 라이브 DirectWrite `IDWriteGlyphRunAnalysis` COM 대체 (`gamma=1.80`, `clearTypeLevel=0.0`, `DWRITE_TEXTURE_CLEARTYPE_3x1` 내 100% 순수 그레이스케일, `enabled=0` 즉시 순정 위임, SEH 서킷 브레이커 0 fault): **10/10 PASS**
  - 시각적 비교 비트맵 생성 (`dist\comparison_macos_vs_native.bmp` / `.png`): **1/1 PASS**


---

## 4. v1.1 추가 구현: macOS 스타일 컬러 이모지 렌더링 (`2026-12-09`)

- **신규 모듈**: `src/engine/macos_color_emoji.h/.cpp`, 문서 `docs/07-color-emoji-rendering.md`
- **지원 포맷**:
  - OpenType **COLRv1** (FreeType 2.13.3 페인트 트리 전체 평가: Linear/Radial 2-Circle/Sweep 그라디언트, 2D 아핀 변환 스택, 글리프 클립 마스크, Porter-Duff 및 CSS 합성 모드)
  - OpenType **COLRv0** (레이어드 벡터 컬러 합성)
  - Apple **`sbix`** (`Apple Color Emoji.ttc/.ttf` PNG 스트라이크 직접 파싱 + `windowscodecs.dll` 동적 로드 WIC 디코딩 + Mitchell-Netravali 바이큐빅 스케일링 → 외부 DLL 의존성 여전히 0개 유지)
  - Google **`CBDT/CBLC`** (`FT_PIXEL_MODE_BGRA` 비트맵 스트라이크 + 바이큐빅 스케일링)
- **통합 개선**:
  - `MacOSGammaBlender::BlendPremultipliedBGRA` 추가
  - `MacOSFreeTypeEngine` 자동 컬러 이모지 폴백 캐스케이드 (Apple Color Emoji 우선 → Windows 11 `seguiemj.ttf` → Noto Color Emoji) 및 Variation Selector `U+FE0F` 처리
  - GDI `ExtTextOutW` 후크에서 풀컬러 BGRA 이모지 합성 및 자동 폴백 지원
  - DirectWrite 후크에서 컬러 폰트 레이어 스템 다크닝 차단 및 비트맵 전용(`sbix`/`CBDT`) 이모지 안전 보호
  - `scripts/build.ps1` 핫스왑 패키징 지원 (실행 중인 프로세스에 로드된 `saeot_hook64.dll`이 있어도 안전하게 이름 변경 후 최신 바이너리 교체)
- **v1.1 자동화 테스트 검증 결과 (`saeot_tests.exe`)**: **54 PASSED, 0 FAILED**
  - `seguiemj.ttf` COLRv1 그라디언트 `U+1F600` @48px: `48x48 BGRA, vibrantPx=1449, smoothEdgePx=144`
  - GDI 후크 일반 폰트 선택 상태에서도 자동 이모지 폴백으로 풀컬러 이모지 렌더링 검증 통과
  - `comparison_macos_vs_native.png`에서 라이트/다크 모드 텍스트 + 10종 풀컬러 이모지(`😀 😍 🚀 🍎 🔥 ❤️ 🎉 ✨ 🌈 💻`) 육안 검증 완료
  - `dumpbin /dependents`: `saeot_hook64.dll` / `saeot_hook32.dll` 모두 여전히 4개 Windows 기본 DLL(`GDI32`, `USER32`, `SHELL32`, `KERNEL32`)만 의존


---

## 5. v1.2 추가 구현: 레거시 Win32 순정 UI 풀컬러 이모지 전면 지원 (`2026-12-09`)

- **발견한 Windows 11 26H2 레거시 우회 경로**:
  - `gdi32.dll`/`gdi32full.dll`의 `TextOutW`와 `gdi32full.dll`/`usp10.dll`의 `ScriptTextOut`(`DrawTextW`, `DrawTextExW`, `DrawThemeTextEx`, Win32 `STATIC`/`BUTTON`/`EDIT`/`MENU`/`LISTVIEW` 컨트롤의 내부 출력 경로)이 공개 `ExtTextOutW`를 거치지 않고 내부 `ExtTextOutWImpl`을 직접 호출함을 확인.
  - Uniscribe가 `❤️`, `✨` 등 일부 이모지를 단색 `Segoe UI Symbol` 글리프 인덱스로 매핑하는 문제 확인.
- **구현 내역**:
  - `src/hook/gdi_hook.cpp`: `TextOutW/A`, `PolyTextOutW` (양쪽 `gdi32`/`gdi32full`) 및 `ScriptTextOut` (Uniscribe `pwGlyphs`/`piAdvance`/`piJustify`/`pGoffset` 완벽 지원) 후킹 추가
  - `src/engine/macos_freetype_engine.cpp`: `LookupEmojiCodepointForGlyph()` 역방향 이모지 CMAP 구축 → 단색 심볼 폰트로 전달된 글리프 인덱스도 풀컬러 이모지로 자동 승격
  - `src/engine/macos_blending.cpp`: UxTheme 32비트 ARGB DIB 호환을 위해 `BlendPremultipliedBGRA`의 알파 채널을 정확한 Porter-Duff `SRC_OVER`(`outA = srcA + dstA * (1 - srcA)`)로 개선
  - `src/hook/d2d_gdiplus_hook.cpp`: `GdipDrawString` 후킹 추가로 .NET WinForms / GDI+ 레거시 UI에서도 이모지 포함 문자열을 풀컬러로 렌더링
- **v1.2 자동화 테스트 및 시각적 검증 결과**: **57 PASSED, 0 FAILED**
  - `TextOutW`, `ExtTextOutW`, `DrawTextW` (`DrawTextW colorful emoji pixels = 1710`), `DrawTextExW` 모두 풀컬러 이모지 출력 검증 통과
  - 시각적 비교 이미지 생성 및 육안 확인 완료: `dist\legacy_win32_emoji_proof.png`


---

## 6. v1.3 대규모 개선: 전 UI 커버리지 완성, 레거시 타이틀바 컬러 이모지, UX/명령어/권한 개편 및 초경량 성능 최적화 (`2026-12-09`)

### 6.1 모든 UI 미적용 구간 해결
- **읽기 전용 공유 메모리 보호 (`saeot_shared.h/.cpp`, `hook_state.cpp`, `dllmain.cpp`)**:
  - AppContainer/샌드박스 프로세스가 `FILE_MAP_READ`로 매핑된 뒤 `InterlockedIncrement` 쓰기를 시도해 `0xC0000005`로 서킷 브레이커가 즉시 작동하던 치명적 버그 수정 (`IsReadOnly()` 추적 및 쓰기 차단).
- **DirectWrite RenderingParams 전 경로 오버라이드 (`dwrite_hook.cpp`)**:
  - Windows 11 SDK `10.0.26100.0` VTable 검증 후 `CreateRenderingParams`(slot 10), `CreateMonitorRenderingParams`(slot 11), `Factory1/2/3::CreateCustomRenderingParams`(slots 25, 29, 32) 추가 후킹으로 ClearType 누수 차단.
- **Direct2D 1.1+ 전면 지원 (`d2d_gdiplus_hook.cpp`)**:
  - `ID2D1Factory1::CreateDevice`(slot 17), `ID2D1Device::CreateDeviceContext`(slot 4), `D2D1CreateDevice`, `D2D1CreateDeviceContext`, `CreateDxgiSurfaceRenderTarget`(slot 15), `ID2D1RenderTarget::SetTextAntialiasMode`(slot 34, 다중 VTable 슬롯) 및 기동 직후 즉시 팩토리 프로빙 구현.
- **GDI / GDI+ 완성도 보강 (`gdi_hook.cpp`, `d2d_gdiplus_hook.cpp`)**:
  - `HFONT` 핸들 재사용 시 잘못된 캐시 히트 버그 수정(`lfFaceName` 해시 + `lfWeight` + `lfItalic` 검증), 자동 CJK FontLink 폴백(`EnsureSystemCjkFallbackFace`), 32비트 ARGB UxTheme 투명 표면 프리멀티플라이드 알파 보존, `GdipDrawString` 일반 단일행 텍스트 라우팅 확장.
- **UWP / 멀티프로세스 브라우저 커버 (`injector.cpp`)**:
  - `ApplicationFrameWindow` 하위 UWP `CoreWindow` PID 및 Edge/Chrome/VS Code/Electron 렌더러 자식 프로세스 자동 발견·인젝션.

### 6.2 레거시 Win32 타이틀바 컬러 이모지 지원 및 불필요 픽셀 제거 (`src/hook/titlebar_hook.h/.cpp`, `macos_color_emoji.cpp`, `macos_blending.cpp`)
- Windows 11 26H2 실측 검증(`WTNCA_NODRAWCAPTION` 적용 시 DWM 단색 제목 픽셀 275→28[아이콘만 잔존])을 바탕으로, `DefWindowProcW/A`·`DefDlgProcW`·`ShowWindow`·`SetWindowTextW/A` 후킹 + 동일 프로세스 소유 클릭-투과(`WS_EX_LAYERED | WS_EX_TRANSPARENT`) 프리멀티플라이드 ARGB 오버레이 구현.
- 커스텀 크롬/탭 창 기하학적 제외, 다크/라이트/강조색(`ColorPrevalence`·`AccentColorInactive`·`DwmGetColorizationColor` 폴백) 자동 감지, 이동 시 재래스터화 0%, 비활성화 시 즉시 순정 복원.
- **불필요 픽셀 완전 제거 (v1.3.1)**:
  - `IsIgnorableNonSpacingCodepoint` 및 `.notdef`(`gidx == 0`) 스킵으로 유니코드 방향/제어 문자(`U+200B..200F`, `U+202A..202E`, `U+2060..206F`, `U+FEFF`, `U+E0020..E007F`), 단독 피부톤 수식자(`U+1F3FB..1F3FF`), 키캡 결합 문자(`U+20E3`)로 인한 사각형/점 픽셀 차단 및 `U+FE0E` 텍스트 표현 선택자 존중.
  - `DefWindowProc` 호출 직전 `PreHideNativeCaptionIfTracked` + 테마/스타일 변경 시 `WTNCA_NODRAWCAPTION` 재보장, 오버레이 `DWMNCRP_DISABLED` / `DWMWCP_DONOTROUND` 적용, DPI 가상화 좌표 보정 및 아이콘 유무 기반 여백(`34px @96DPI`)으로 잔상·테두리 픽셀 제거.
  - `FloatSurfaceToCachedGlyph` / `BlendPremultipliedBGRA`에서 프리멀티플라이드 불변식(`B, G, R <= A`) 강제, COLRv1 `ClipBox` 엄격 클리핑, UxTheme 32비트 ARGB 표면 4모서리 감지 적용.

### 6.3 시스템 무거움 원인 제거 & 초경량 최적화
- **제로 카피 OS 파일 매핑 (`macos_freetype_engine.cpp`, `dwrite_hook.cpp`)**: `RegisterOrGetFaceFromFile` 및 `IDWriteLocalFontFileLoader`로 시스템 폰트를 전 프로세스 간 `PAGE_READONLY` 단일 물리 메모리로 공유(**프로세스당 사설 RAM 90% 이상 절감**).
- **이벤트 기반 서비스 전환 (`service/main.cpp`, `injector.cpp`, `saeot_config.cpp`)**: 글로벌 `WH_CBT` 훅·상시 `helper32` 폴링·2초 전체 프로세스 스냅샷 제거 → `SetWinEventHook(WINEVENT_OUTOFCONTEXT)` + `MsgWaitForMultipleObjects`로 **유휴 CPU 0.00%**, 헤드리스 CLI/컴파일러/인덱서/백그라운드 워커 30여 종 원천 제외.
- **핫패스 경량화**: 락-프리 설정 버전 동기화, 불투명 GDI 그리기 시 GPU 리드백 `BitBlt` 생략, 문자열당 휘도 1회 선계산, 텔레메트리 32회 배치 플러시(코어 간 캐시라인 경합 제거), 이모지 역매핑 CJK 구간 건너뛰기(~100배 고속화), 비동기 `BroadcastSystemFontRefresh` (`RDW_UPDATENOW` 제거), 트레이 프리뷰 DIB 캐싱.

### 6.4 직관적 트레이/창 UI, 간결한 CLI 및 명확한 권한 안내
- **트레이 & 제어 창 (`src/tray/main.cpp`)**: 32×32 안티앨리어싱 동적 배지 아이콘(**초록=활성 / 회색=비활성 / 주황=중지됨**), 상단 상태 배너(활성 상태·스타일·관리자/일반 권한·적용 앱 수), 직관적 메뉴 및 레거시 타이틀바 이모지 토글 추가.
- **CLI 및 권한 가이드 (`src/cli/main.cpp`, `scripts/*.ps1`, `README.md`)**: `on`/`off`/`status`/`style`/`gui`/`stop`/`install`/`uninstall` 간결화(기존 별칭 호환), `WriteConsoleW`/UTF-8 출력 수정으로 한글 잘림 완전 해결, 모든 명령어·스크립트에 `[일반 권한]` vs `[★ 관리자 권한 권장]` 자동 진단 및 안내 추가.

### 6.5 v1.3 최종 검증 결과
- **빌드**: x64 + x86 Release 0 경고 0 에러 빌드 성공
- **자동화 테스트 (`dist\saeot_tests.exe`)**: **72 PASSED, 0 FAILED** (읽기 전용 IPC 안전성, 제로 카피 파일 매핑, `RenderStringToPremulBGRA` + `RGB <= A` 위반 0픽셀 검증, `seguiemj.ttf` 1,379종 이모지 전수 검사 0결함, DirectWrite `CreateRenderingParams` 오버라이드, 라이브 레거시 Win32 타이틀바 컬러 이모지 오버레이 부착 및 비활성화 즉시 복원 포함)
- **의존성 감사 (`dumpbin /dependents`)**: `saeot_hook64.dll` / `saeot_hook32.dll` 모두 Windows 코어 시스템 DLL(`GDI32`, `USER32`, `ADVAPI32`, `SHELL32`, `KERNEL32`)만 의존 — **외부 런타임 DLL 의존성 0개 유지**.


---

## 7. v1.3.2 버그 수정: 파이어폭스 등 동적 웹폰트 앱의 잘못된 문자 출력 해결 (`2026-12-09`)

### 7.1 원인 분석
- **`IDWriteFontFace*` 힙 포인터 재사용 충돌 (핵심 원인)**: 파이어폭스 등 브라우저는 페이지 이동·스크롤 시 `@font-face` 웹폰트 서브셋(`woff2` → 커스텀 `IDWriteFontFileLoader`)을 빈번하게 생성·해제합니다. 기존 `g_dwFaceKeyCache`가 포인터 주소만 키로 캐싱하고 폰트 동일성을 검증하지 않아, 해제된 주소에 새 웹폰트가 재할당될 때 새 글리프 인덱스를 이전 웹폰트로 래스터화해 전혀 다른 문자가 출력되는 현상이 발생했습니다.
- **대용량 웹폰트 서브셋 해시 충돌 및 캐시 축출**: `ComputeFontKeyHash()`가 64KB 초과 폰트에서 24KB만 샘플링했고, `kMaxCachedFaces = 48` 제한과 비-LRU(`m_faces.begin()`) 축출로 CJK 웹폰트 서브셋이 많은 페이지에서 활성 페이스가 밀려날 수 있었습니다.
- **TTC 서브페이스 인덱스 0 자동 폴백 및 한글 TTC 이름 불일치**: 명시적 `faceIndex > 0` 로드 실패 시 인덱스 `0`으로 폴백하던 경로와 GDI의 비-ASCII 한글 패밀리명(`돋움`/`궁서` 등) 매칭 누락으로 다른 서브페이스의 글리프 인덱스가 참조될 수 있었습니다.
- **OpenType Variable Font (`IDWriteFontFace5`) 축 구분 누락**: 동일 가변 폰트 파일의 서로 다른 `wght`/`wdth`/`opsz` 인스턴스가 같은 `faceKey`를 공유해 가변 축 좌표가 반영되지 않았습니다.

### 7.2 수정 내역
- **`src/hook/dwrite_hook.cpp`**:
  - 고속 제로할당 `ComputeFontFaceFingerprint()` 추가: `GetType()`, `GetIndex()`, `GetGlyphCount()`, `GetMetrics()`, 제로카피 SFNT 테이블(`head`/`cmap`/`glyf`/`CFF `/`CFF2`/`name`) 샘플 및 `IDWriteFontFace5` 가변 축 값을 해싱합니다.
  - `g_dwFaceKeyCache` 조회 시 `fingerprint`, `engine.HasFace(faceKey)`, `GetFaceGlyphCount(faceKey) == expectedGlyphCount`를 매번 검증하여 포인터 재사용 시 즉시 무효화·재등록하고, 불일치 시 안전하게 네이티브 DirectWrite로 폴백합니다.
  - 로컬/스트림 폰트 `faceKey`에 가변 축 해시·지문을 솔트하고 `ApplyVariableFontAxes()`로 FreeType 가변 축 좌표를 적용합니다.
- **`src/engine/macos_freetype_engine.h/.cpp`**:
  - `ComputeFontKeyHash()`를 256KB 이하 전체 바이트 해싱 / 256KB 초과 8개 균등 구간 × 8KB + 정확 크기 해싱으로 강화했습니다.
  - `kMaxCachedFaces`를 48 → 256으로 확대하고 진정한 LRU(`lastUseSerial`) 축출 및 축출된 페이스의 글리프만 선택적으로 정리하도록 개선했습니다.
  - 명시적 `faceIndex >= 0` 로드 실패 시 인덱스 `0` 폴백을 제거하고, SFNT `head` 테이블(54바이트) 정확 일치 및 UTF-16BE `name` 테이블 매칭, `GetFaceGlyphCount()`, `ApplyVariableFontAxes()`(`FT_Set_Var_Design_Coordinates`)를 추가했습니다.
- **`src/hook/gdi_hook.cpp`**:
  - `GetFontData(hdc, 'head', ...)` 54바이트를 읽어 `faceKey` 솔트 및 정확한 TTC 서브페이스 매칭에 전달합니다.
- **`tests/saeot_tests.cpp`**:
  - 글리프 개수 검증, 잘못된 명시적 TTC 인덱스 거부, Variable Font `wght`(300 vs 800) 잉크 질량 구분, 5종 폰트 연속 `IDWriteFontFace` 생성·해제 포인터 재사용 회귀 테스트를 추가하고, 라이브 데스크톱 실행 중 타이틀바 오버레이 테스트가 타 프로세스 창과 간섭하지 않도록 소유 창(`GW_OWNER`) 기준으로 격리했습니다.

### 7.3 v1.3.2 최종 검증 결과
- **빌드**: x64 + x86 Release 빌드 성공 (`dist\saeot_hook64.dll`, `dist\saeot_hook32.dll` 핫스왑 패키징 완료)
- **자동화 테스트 (`dist\saeot_tests.exe`)**: **78 PASSED, 0 FAILED** (SEH 서킷 브레이커 0 fault)
- **의존성 감사 (`dumpbin /dependents`)**: `saeot_hook64.dll` / `saeot_hook32.dll` 모두 시스템 코어 DLL 5개(`GDI32`, `USER32`, `ADVAPI32`, `SHELL32`, `KERNEL32`)만 의존 — **외부 런타임 DLL 의존성 0개 유지**.


---

## 8. v1.3.3 개선: 해상도·DPI 전환 렌더링 정렬 수정 및 필수 픽셀 옵션 추가 (`2026-12-09`)

### 8.1 해상도·DPI 변경 시 폰트 렌더링 틀어짐 해결
- **DirectWrite `transform(dx, dy) * pixelsPerDip` 정밀 보정 (`src/hook/dwrite_hook.cpp`)**:
  - Windows 11 `dwrite.dll` 실측을 통해 DirectWrite의 정확한 기준 좌표식이 `(baselineOrigin * m + d) * pixelsPerDip`임을 확인하고, `dx`/`dy`에 `pixelsPerDip`을 누락해 125%·150%·200% DPI에서 글자가 어긋나던 버그를 수정했습니다.
  - 반전/퇴화 변환(`m11 <= 0 || m22 <= 0`) 안전 폴백, `m_original->GetAlphaTextureBounds()` 기반 `1x1`/`3x1` 슬롯 자동 일치, `CreateMonitorRenderingParams` 호출 시 `IDWriteFactory3::CreateCustomRenderingParams` 우선 적용(`gridFitMode` 보존)을 추가했습니다.
- **분수 서브픽셀 `+1px` 자리올림 보정 (`src/engine/macos_freetype_engine.cpp`)**:
  - 125%·150%·175% DPI에서 빈번한 `frac >= (1 - 0.5 / phases)` 좌표가 `% phases`로 `0`에 래핑되며 글자가 1px 뒤로 튀던 문제를 `+64`(+1px) 윤곽선 시프트로 수정해 자간 틀어짐을 제거했습니다.
- **GDI / GDI+ / 타이틀바 / 트레이 DPI 전환 대응**:
  - `gdi_hook.cpp`: `TA_CENTER`/`TA_RIGHT` 소수 X 위상 재정렬, `lfWidth != 0` 종횡비 변형 폰트 안전 폴백 및 `lfWidth` 캐시 검증 추가.
  - `d2d_gdiplus_hook.cpp`: `GdipGetPageUnit`·`GdipIsMatrixIdentity` 검증으로 DPI 스케일링된 GDI+ 표면의 좌표 어긋남 차단.
  - `titlebar_hook.cpp`: `WM_DISPLAYCHANGE` 추적 및 `PhysicalToLogicalPointForPerMonitorDPI` 변환 적용으로 DPI 상승·하강·멀티모니터 전환 모두 대응.
  - `saeot_shared.h`, `hook_state.cpp`, `tray/main.cpp`: 공유 메모리 `displayEpoch` 추가 및 `WM_DISPLAYCHANGE` 시 전 프로세스 글리프 캐시 무효화, 트레이 제어 창 Per-Monitor DPI v2 동적 폰트·컨트롤·미리보기 스케일링 구현.

### 8.2 필수 픽셀 렌더링 옵션 추가 (ABI 80바이트 100% 호환 유지)
- **픽셀 모드 (`renderMode`)**: `그레이스케일 (Grayscale · 권장)`, `서브픽셀 LCD (RGB)`, `서브픽셀 LCD (BGR, R↔B 미러링)`, `픽셀 선명 (Aliased 1-bit Mono)`
- **힌팅 (`hintingMode`)**: `없음 (macOS 무힌팅 · 권장)`, `약하게 (Light · 수직 정렬)`, `표준 (Normal · 픽셀 맞춤)`
- **서브픽셀 위치 (`subpixelPhases`)**: `1px` / `1/2px` / `1/4px (권장)` / `1/8px`
- **LCD 필터 (`lcdFilterMode`)**: `약하게 (Light · 권장)` / `표준 (Default)` / `없음 (None)`
- **UI & CLI**: 트레이 우클릭 메뉴에 `픽셀 모드` 서브메뉴 추가, 설정 창에 픽셀 옵션 4종 + 컬러 이모지 토글 + 다크 대비 슬라이더 배치, CLI에 `pixel` / `hinting` / `subpixel` / `lcdfilter` 명령어 추가.

### 8.3 v1.3.3 최종 검증 결과
- **빌드**: x64 + x86 Release 0 경고 0 에러 빌드 성공 (`saeot_hook64.dll` 핫스왑 패키징 완료)
- **자동화 테스트 (`dist\saeot_tests.exe`)**: **84 PASSED, 0 FAILED** (150% DPI `transform(dx,dy)` 정렬, `10.90px → 11.00px` 분수 자리올림, LCD RGB/BGR 채널 미러링, 1-bit Aliased 이진 픽셀, Light/Normal 힌팅, `displayEpoch` 증분 검증 포함, SEH 폴트 0건)
- **의존성 감사 (`dumpbin /dependents`)**: `saeot_hook64.dll` / `saeot_hook32.dll` 모두 시스템 코어 DLL 5개(`GDI32`, `USER32`, `ADVAPI32`, `SHELL32`, `KERNEL32`)만 의존 — **외부 런타임 DLL 의존성 0개 유지**.


---

## 9. v1.4.0 대규모 마일스톤: `새옷 (saeot)` 리브랜딩, 설정 영구 저장/기본값 복원, 확장형 다국어(i18n), x86/x64/ARM64 통합 빌드 & GitHub Pages 배포 (`2026-12-09`)

### 9.1 `새옷 (saeot)` 전면 리네이밍
- 프로젝트 공식 명칭을 한국어 **`새옷`**, 영어 **`saeot`**으로 확정하고, CMake 타겟(`saeot_hook64.dll`, `saeot_hook32.dll`, `saeot_hookarm64.dll`, `saeot_svc.exe`, `saeot_helper32.exe`, `saeot_tray.exe`, `saeot_cli.exe`, `saeot_tests.exe`), 파일명(`saeot_shared/config/safety/i18n`), 네임스페이스(`namespace saeot`), IPC(`Global\SaeotSharedControl_v1`, `SAEO`), 예약 작업(`saeot\SaeotService`, `saeot\SaeotTray`), 설정 경로(`%LOCALAPPDATA%\saeot\saeot.ini` / `%ProgramData%\saeot\saeot.ini`), 스크립트 및 문서를 일관 리네이밍했습니다.

### 9.2 설정 영구 저장 및 기본값 복원
- **이중 위치 설정 저장 (`saeot_config.cpp`)**: 일반 권한에서도 항상 쓰기 가능한 `%LOCALAPPDATA%\saeot\saeot.ini`와 시스템 공유 `%ProgramData%\saeot\saeot.ini`에 렌더링·픽셀·`Enabled`·`Language` 설정을 동기 저장해 재실행·재부팅 후에도 사용자 설정을 100% 유지합니다.
- **기본값 복원 (`ResetConfigToDefaults`)**: 트레이 설정 창(`기본값 복원` 버튼), 트레이 우클릭 메뉴, CLI(`saeot_cli reset`) 어디서나 모든 폰트·픽셀 설정을 기본값(`macOS Sequoia · 그레이스케일`)으로 원클릭 복원(언어 설정은 보존)할 수 있습니다.

### 9.3 확장형 다국어 (i18n) 시스템 (`src/common/saeot_i18n.h/.cpp`, `lang/*.lang`)
- 한국어(`ko`)와 영어(`en`)를 기본 내장하고, 실행 폴더·사용자 폴더의 `lang\*.lang` UTF-8 파일을 런타임 자동 스캔해 재컴파일 없이 새 언어를 추가할 수 있습니다.
- `Language=auto` 시 Windows UI 언어를 자동 감지하며, 설정 창의 `언어 (Language)` 드롭다운 및 `saeot_cli lang <auto|ko|en|...>`로 실시간 전환됩니다.

### 9.4 x86 · x64 · ARM64 통합 빌드 환경 & 배포 파이프라인
- **네이티브 ARM64 훅 엔진 (`src/hook/saeot_hook_api.h`, `src/hook/arm64_hook.cpp`)**: MinHook이 지원하지 않는 Windows 11 ARM64를 위해 외부 의존성 0개의 AArch64 인라인 트램펄린 훅 백엔드를 구현했습니다.
- **원클릭 PowerShell 스크립트**: `scripts/setup-build-env.ps1` (빌드 환경 점검/자동 구성), `scripts/build.ps1 -Arch all -Package` (x64/x86/ARM64 빌드 및 `dist\releases\*.zip` + `SHA256SUMS.txt` 패키징), GitHub Actions(`.github/workflows/build-release.yml`, `.github/workflows/pages.yml`).
- **GitHub Pages 배포 사이트 (`docs-site/`)**: 한국어/영어 전환, 라이트/다크 테마, GitHub Releases API 연동 미리 릴리스(x64/ARM64/x86) 다운로드 카드, 실시간 **GitHub Star History** 추이 차트 구현.

### 9.5 v1.4.0 최종 검증 결과
- **자동화 테스트 (`dist\saeot_tests.exe`)**: **92 PASSED, 0 FAILED** (설정 저장/재로드, 기본값 복원, `ko`/`en` 내장 번역, 외부 `.lang` 런타임 로드 및 영어 폴백, 150% DPI 정렬, 픽셀 모드 전수 검사, SEH 폴트 0건)
- **의존성 감사 (`dumpbin /dependents`)**: `saeot_hook64.dll` / `saeot_hook32.dll` 모두 시스템 코어 DLL 5개(`GDI32`, `USER32`, `ADVAPI32`, `SHELL32`, `KERNEL32`)만 의존 — **외부 런타임 DLL 의존성 0개 유지**.


---

## 10. v1.4.1 개선: Google Chrome · Microsoft Edge · WebView2 (Skia + CIG 렌더러) 폰트 렌더링 전면 지원 (`2026-12-09`)

### 10.1 원인 분석
1. **Chrome CIG(`RendererCodeIntegrity`) + `Avalon.Graphics` 미동기화**: Chrome 118+ 렌더러는 `MicrosoftSignedOnly` CIG 정책으로 비서명 DLL 로드를 차단합니다. 기존 `saeot`가 `FE_FONTSMOOTHINGSTANDARD`만 설정하고 `HKCU\Software\Microsoft\Avalon.Graphics\<DISPLAY*>`를 조정하지 않아, Chrome 132+ 웹 페이지가 낮은 기본 대비(`EnhancedContrastLevel=50`)·높은 감마(`2200`)의 얇고 흐릿한 회색 텍스트로 출력되었습니다.
2. **DirectWrite `RenderingParams` 저대비 버그 및 `SHARED` 팩토리·`GetRecommendedRenderingMode` 누락**:
   - `CreateSaeotRenderingParamsFromFactory0`가 `(darkTextContrast - 1.0) * 0.6 = 0.27f`(Windows 기본값 `0.50f`보다 낮음)를 반환했고, `CreateCustomRenderingParams0..3`는 `enhancedContrast`/`grayscaleEnhancedContrast`를 보정하지 않아 Chrome 브라우저→렌더러 IPC 대비가 크게 약화되었습니다.
   - `InstallDirectWriteHooks()`가 `DWRITE_FACTORY_TYPE_ISOLATED`만 프로빙하고 `IDWriteFontFace*::GetRecommendedRenderingMode`를 후킹하지 않아 소형·한글 폰트가 `GDI_CLASSIC`/`ALIASED`로 강등될 수 있었고, 125%/150% DPI 분수 Y 서브픽셀 이동이 반올림 점프를 일으킬 수 있었습니다.

### 10.2 구현 내역
- **`src/common/saeot_shared.h`**: `ComputeDirectWriteEnhancedContrast()`, `ComputeDirectWriteGrayscaleContrast()`, `ComputeDirectWriteClearTypeLevel()` 통합 보정 공식 추가 (ABI 80바이트 100% 유지).
- **`src/engine/macos_freetype_engine.h/.cpp`**: `RasterizeGlyph()`에 1/4px 분수 수직 서브픽셀 위치 보정(`fractionalY`, `+1px` 자리올림 포함) 및 `GlyphCacheKey::subpixelPhaseY` 추가.
- **`src/hook/dwrite_hook.cpp`**:
  - `DWRITE_FACTORY_TYPE_SHARED` + `ISOLATED` 동시 프로빙 및 스레드 안전 멀티 VTable 후킹.
  - Windows 11 SDK `10.0.26100.0` 검증 슬롯 기반 `IDWriteFontFace{,1,2,3}::GetRecommendedRenderingMode`(슬롯 `15`, `27`, `34`, `44`) 후킹 추가로 소형/한글 폰트를 항상 `NATURAL_SYMMETRIC` + `GridFitMode`로 일관 유지.
  - `CreateRenderingParams`, `CreateMonitorRenderingParams`, `CreateCustomRenderingParams0..3`, `GetAlphaBlendParams`에 macOS 보정 대비·감마·ClearType 레벨 전면 적용 및 `SaeotGlyphRunAnalysis` 분수 Y 서브픽셀 적용.
- **`src/common/saeot_safety.h/.cpp`, `src/service/main.cpp`, `src/tray/main.cpp`, `src/cli/main.cpp`, `scripts/restore-native.ps1`**:
  - 모든 활성 모니터(`EnumDisplayDevicesW`)의 `HKCU\Software\Microsoft\Avalon.Graphics\<DISPLAY*>`(`GammaLevel`, `EnhancedContrastLevel`, `GrayscaleEnhancedContrastLevel`, `ClearTypeLevel`, `PixelStructure`, `TextContrastLevel`) 및 `SPI_SETFONTSMOOTHING*` 실시간 동기화 + 원본 무손실 백업/복원 구현.
- **`src/service/injector.cpp`**: `GetProcessMitigationPolicy(ProcessSignaturePolicy)`로 CIG(`MicrosoftSignedOnly`/`StoreSignedOnly`) 프로세스를 사전 판별·건너뛰어 Chrome/Edge 탭 크래시(`STATUS_INVALID_IMAGE_HASH`)를 원천 차단하고, 최상위 창 없이 실행되는 **Edge Startup Boost(`msedge.exe`)**·임베디드 **Edge WebView2(`msedgewebview2.exe`)**·PWA 프록시(`msedge_proxy.exe`/`chrome_proxy.exe`)·`whale.exe`/`arc.exe`까지 능동 탐지(`IsProactiveChromiumHost`)하도록 확장.
- **`src/common/saeot_safety.cpp`**: `BroadcastSystemFontRefresh()`에서 `SPI_SETFONTSMOOTHINGTYPE`·`SPI_SETFONTSMOOTHINGCONTRAST` 브로드캐스트를 추가해 슬라이더 조정만으로도 Edge/Chrome이 `Avalon.Graphics` 변경을 즉시 감지하도록 개선.

### 10.3 검증 결과
- **빌드**: x64 + x86 Release 0 경고 0 에러 빌드 성공 (`saeot_hook64.dll` 핫스왑 반영)
- **자동화 테스트 (`dist\saeot_tests.exe`)**: **102 PASSED, 0 FAILED** (Chrome `SHARED` 팩토리 `CreateMonitorRenderingParams`·`CreateCustomRenderingParams3` 대비/감마 검증, `IDWriteFontFace2/3::GetRecommendedRenderingMode` 12px `NATURAL_SYMMETRIC` 승격, `SkScalerContext_DW` 125% DPI 분수 `(dx,dy)` 단일 글리프 호출 패턴, 분수 Y 서브픽셀 자리올림, `Avalon.Graphics` 프리셋/픽셀모드 매핑 검증 포함, SEH 폴트 0건)
- **의존성 감사 (`dumpbin /dependents`)**: `saeot_hook64.dll` / `saeot_hook32.dll` 모두 시스템 코어 DLL 5개(`GDI32`, `USER32`, `ADVAPI32`, `SHELL32`, `KERNEL32`)만 의존 — **외부 런타임 DLL 의존성 0개 유지**.


---

## 11. v1.4.2 심층 해결: 크로미움 계열 브라우저(Chrome·Edge·Brave·Vivaldi·Opera·Whale·Arc·Electron·WebView2) 렌더링 근본 수정 (`2026-12-09`)

### 11.1 근본 원인 분석
1. **`Avalon.Graphics` 감마 방향 반전 및 대비 상한 클램프 (CIG 보호 렌더러 핵심 원인)**:
   - Windows DirectWrite / Skia에서 `GammaLevel`은 **낮을수록** 어두운 텍스트 획이 진해지고 **높을수록** 얇아집니다. 기존 `Avalon.Graphics` 동기화가 `cfg.gamma * 1000`을 그대로 기록해 `Sequoia(1800)`·`Strong(1950)`에서 오히려 Windows 기본(`1200`)보다 얇고 흐릿해지는 역전 현상이 발생했고, `EnhancedContrastLevel`도 `1.0(100)`으로 상한이 묶여 `Light`/`Sequoia`/`Strong` 프리셋 차이가 거의 나지 않았습니다.
2. **Chromium LPAC 샌드박스(`S-1-15-2-2`) 및 Mandatory Integrity Label 누락**:
   - Chrome/Edge/WebView2의 샌드박스 프로세스는 `ALL APPLICATION PACKAGES(S-1-15-2-1)` 대신 **LPAC(`ALL RESTRICTED APPLICATION PACKAGES`, `S-1-15-2-2`)** 및 Low/Untrusted 무결성 레벨로 실행됩니다. `saeot_hook*.dll` ACL과 `Global\SaeotSharedControl_v1` SDDL에 `S-1-15-2-2` 및 `S:(ML;;NW;;;S-1-16-0)`가 누락되어 LPAC 프로세스 로드·IPC 읽기가 차단될 수 있었습니다.
3. **DirectWrite 단일 슬롯 VTable 훅·합성 이탤릭(`m21 != 0`) 탈락·Skia 이중 대비 증폭·스트림 단일 읽기 한계**:
   - `dwrite_hook.cpp`가 메서드당 1개 VTable만 후킹해 `SHARED`/`ISOLATED` 또는 `@font-face` 커스텀 `IDWriteFontFace` 구현을 놓칠 수 있었고, Skia가 한글/웹폰트 `font-style: italic/oblique`에 사용하는 수평 전단 행렬(`DWRITE_MATRIX::m21 != 0`)을 네이티브로 되돌렸으며, Skia 자체 감마 프리블렌드 위에 `ShapeDirectWriteAlpha`가 중복 적용되었습니다.
4. **신규 탭 자식 렌더러 10초 지연 주입 및 일시 실패 영구 캐시**:
   - 크로미움/Electron에서 새 탭이 열릴 때 10초 주기까지 대기하여 Skia `SkStrikeCache`가 이미 네이티브 글리프로 채워진 뒤에야 훅이 붙었고, 일시적 초기화 실패 PID를 재시도 없이 영구 제외했으며, 지연 부착 시 `HWND_MESSAGE`(`gfx::SingletonHwnd`) 캐시 무효화를 보내지 않았습니다.

### 11.2 구현 내역
- **`src/common/saeot_shared.h/.cpp`**:
  - `CreateAppContainerReadableSD`에 `S-1-15-2-2`(LPAC 읽기) 및 `S:(ML;;NW;;;S-1-16-0)`/`LW` Mandatory Label(No-Write-Up)과 단계적 폴백 추가.
  - `ComputeAvalonGammaForConfig()`, `ComputeAvalonEnhancedContrastForConfig()`, `ComputeAvalonGrayscaleContrastForConfig()` 추가 및 `SaeotSharedControl::cigProtectedProcesses` 실시간 CIG 텔레메트리 필드 추가.
- **`src/common/saeot_safety.h/.cpp`, `scripts/install.ps1`**:
  - `GrantAppContainerReadExecuteAcl()` 및 `install.ps1`에서 `S-1-15-2-1` + `S-1-15-2-2` 이중 부여.
  - `ComputeAvalonParamsForConfig()`를 `Light(1562) > Classic(1494) > Sequoia(1421) > Strong(1256)` 단조 감마 + `EnhancedContrastLevel(0..400)`/`GrayscaleEnhancedContrastLevel(0..400)` 전 범위 보정 + `Aliased 1-bit` 시 `SPI_SETFONTSMOOTHING = FALSE`로 수정.
  - `EnumerateTargetAvalonDisplays()`가 항상 `DISPLAY1`을 포함하도록 보장하고 `BroadcastSystemFontRefresh()`에 `SPI_SETFONTSMOOTHINGORIENTATION` 및 빈 `WM_SETTINGCHANGE` 브로드캐스트 추가.
- **`src/engine/macos_freetype_engine.h/.cpp`, `src/hook/dwrite_hook.cpp`, `src/hook/dllmain.cpp`**:
  - `VTableSlotTable`(메서드당 최대 4개 VTable 동시 훅) + 락-프리 `IDWriteFontFace` VTable 자동 감지 도입.
  - `DWRITE_MATRIX::m21` 수평 전단(`skewX`, `GlyphCacheKey::skewQuant`) 지원으로 크로미움/Skia 합성 이탤릭/기울임도 FreeType으로 일관 렌더링.
  - 커스텀 `IDWriteFontFileStream` 256KB 청크 폴백 리더 추가, 크로미움/Electron 프로세스(`IsSkiaChromiumProcess()`)의 `ShapeDirectWriteAlpha` 이중 증폭 제거, 지연 부착 시 `EnumWindows` + `HWND_MESSAGE`(`SingletonHwnd`) 즉시 `WM_SETTINGCHANGE` 캐시 플러시 구현.
- **`src/service/injector.h/.cpp`, `src/service/main.cpp`, `src/cli/main.cpp`, `src/common/saeot_i18n.cpp`**:
  - 전 크로미움/Electron 호스트(`chrome`, `msedge`, `msedgewebview2`, `brave`, `opera`, `vivaldi`, `whale`, `arc`, `chromium`, `thorium`, `comet`, `dia`, `electron`, `code`, `cursor`, `discord`, `slack`, `notion`, `obsidian`, `teams`, `spotify`) 능동 탐지, 일시 실패 2회 재시도, `EVENT_OBJECT_NAMECHANGE` 탭 전환 즉시 감지 + 2초 경량 크로미움 동기화 및 `saeot_cli status` CIG 보호 렌더러 상태 출력 추가.

### 11.3 검증 결과
- **빌드**: x64 + x86 Release 0 경고 0 에러 빌드 성공 (`saeot_hook64.dll` 핫스왑 반영)
- **자동화 테스트 (`dist\saeot_tests.exe`)**: **108 PASSED, 0 FAILED** (Avalon Light→Sequoia→Strong 단조 가중치·Aliased 스무딩 해제, `cigProtectedProcesses` IPC 전파, Chromium/Skia 합성 이탤릭 `m21=-0.25` FreeType 인터셉트 및 `GetRecommendedRenderingMode` 승격, `IDWriteInMemoryFontFileLoader` `@font-face` 웹폰트 렌더링 검증 포함, SEH 폴트 0건)
- **의존성 감사 (`dumpbin /dependents`)**: `saeot_hook64.dll` / `saeot_hook32.dll` 모두 시스템 코어 DLL 5개(`GDI32`, `USER32`, `ADVAPI32`, `SHELL32`, `KERNEL32`)만 의존 — **외부 런타임 DLL 의존성 0개 유지**.


---

## 12. v1.4.3 개선: P4V(Qt 5/6 · QtWebEngine) 및 유사 데스크톱 앱 전면 지원 (`2026-12-09`)

### 12.1 근본 원인 분석
1. **GDI `GetGlyphOutlineW/A` 미후킹 (Qt GDI, OpenGL/D3D/CAD, 레거시 Java/AWT 핵심 원인)**:
   - `saeot`가 그레이스케일 모드에서 `FE_FONTSMOOTHINGSTANDARD`를 설정하면, Qt GDI 폰트 엔진(`QWindowsFontEngine::alphaMapForGlyph`)은 `ExtTextOutW` 대신 `GetGlyphOutlineW(..., GGO_GRAY8_BITMAP | GGO_GLYPH_INDEX, ...)`로 글리프 알파맵을 추출해 자체 캐시합니다. 이 API가 후킹되지 않아 P4V·OBS·Wireshark·VirtualBox·VLC·Qt Creator 등의 텍스트가 네이티브 GDI로 우회되었습니다.
2. **GDI `GM_ADVANCED` 변환 행렬(`XFORM`) 및 `lfWidth != 0` 거부**:
   - Qt `drawGDIGlyph` 등이 High-DPI(125%/150%/200%) 스케일링·합성 이탤릭·서브픽셀 위치 보정에 `GM_ADVANCED` `SetWorldTransform`을 사용하지만 기존 `gdi_hook.cpp`는 단위 행렬이 아닌 `XFORM`과 `lfWidth != 0` 폰트를 모두 네이티브로 폴백했습니다.
3. **전이적(Transitive) DLL 지연 로드 누락 (`qwindows.dll` / `wpfgfx` → `dwrite.dll`)**:
   - `Hook_LoadLibraryExW`가 직접 로드된 DLL 경로 문자열에만 `"dwrite"`/`"d2d1"`/`"gdiplus"`를 검사해, Qt(`platforms\qwindows.dll`·`Qt6Gui.dll`), WPF(`wpfgfx_*.dll`), WinForms(`System.Drawing`)가 전이적으로 로드하는 `dwrite.dll`·`d2d1.dll`·`gdiplus.dll`·`usp10.dll`에 훅이 설치되지 않을 수 있었습니다.
4. **대형 DLL 로더 락 인젝션 레이스 및 헤드리스 자식 렌더러(`QtWebEngineProcess.exe` 등) 미탐지**:
   - `p4v.exe`가 초기 구동 시 `Qt6WebEngineCore.dll` 등 대형 DLL을 로드해 로더 락이 1.5초 이상 점유될 때 `InjectDllSameArch`가 타임아웃 직후 `VirtualFreeEx`로 경로 메모리를 해제하고 성공 마킹해 영구 미적용될 수 있었습니다.
   - `QtWebEngineProcess.exe`, `jcef_helper.exe`, `obs-browser-page.exe`, `steamwebhelper.exe`, CEF 등 별도 실행 파일명의 헤드리스 자식 렌더러가 주입 대상에서 누락되었습니다.
5. **DirectWrite GDI-Interop `IDWriteBitmapRenderTarget::DrawGlyphRun` 미후킹 및 캐시 무효화 부족**:
   - RichEdit·Office/Outlook·Scintilla DirectWrite 등 `IDWriteGdiInterop::CreateBitmapRenderTarget` 기반 32비트 DIB 출력 경로가 `IDWriteFactory::CreateGlyphRunAnalysis` 공개 vtable을 우회할 수 있었고, 지연 부착 시 `WM_FONTCHANGE`가 전송되지 않았습니다.

### 12.2 구현 내역
- **`src/hook/gdi_hook.h/.cpp`, `src/engine/macos_freetype_engine.h/.cpp`**:
  - `gdi32full.dll` + `gdi32.dll` 양쪽의 `GetGlyphOutlineW/A` 후킹 추가 (`GGO_GRAY8/4/2_BITMAP`·`GGO_BITMAP`·`GGO_GLYPH_INDEX`·`MAT2`+`XFORM` 스케일/기울임·4바이트 정렬 stride·원본 `GGO_METRICS` `gmCellIncX/Y` 보존, `GGO_NATIVE`/`GGO_BEZIER` 안전 패스스루).
  - `RenderGdiTextCore_Impl`에서 `GM_ADVANCED` `XFORM`(스케일·기울임·서브픽셀 이동, RAII `WorldTransform` 복원) 및 `lfWidth != 0`(OS/2 `xAvgCharWidth` 기반 합리적 종횡비 `0.4~2.5`) 전면 지원.
- **`src/hook/dwrite_hook.h/.cpp`**:
  - `IDWriteBitmapRenderTarget::DrawGlyphRun`(slot 3) 및 `IDWriteBitmapRenderTarget1::SetTextAntialiasMode`(slot 12) 프로빙·후킹으로 32비트 DIB 직접 macOS FreeType 합성 및 `blackBoxRect` 출력 구현.
  - `DetectSkiaChromiumProcess()`에 `qtwebengineprocess.exe`, `jcef_helper.exe`, `obs-browser-page.exe`, `steamwebhelper.exe`, `cefclient.exe`, `cefsimple.exe`, `nw.exe`, `webviewhost.exe` 추가.
- **`src/hook/dllmain.cpp`, `src/hook/d2d_gdiplus_hook.h/.cpp`**:
  - `Hook_LoadLibraryExW`에서 전이적 DLL 로드 후 `dwrite.dll`·`d2d1.dll`·`gdiplus.dll`·`usp10.dll`의 미설치 훅을 자동 감지·설치(스레드 로컬 재진입 방지 가드 포함).
  - `RefreshCurrentProcessFontCachesIfNeeded()`에서 `WM_SETTINGCHANGE(SPI_SETFONTSMOOTHING / SPI_SETFONTSMOOTHINGTYPE)` + `WM_FONTCHANGE` 전송으로 Qt/WPF/Chromium 캐시 즉시 무효화.
- **`src/service/injector.h/.cpp`, `src/service/main.cpp`, `src/common/saeot_config.cpp`**:
  - `InjectDllSameArch` 대기 3500ms 연장, `WAIT_OBJECT_0` 완료 시에만 `VirtualFreeEx` 수행 및 실제 모듈 로드 검증, 타임아웃 시 재시도 허용(`kMaxRetryAttempts = 4`).
  - `EVENT_OBJECT_CREATE` 조기 WinEvent 훅 추가(`IsPidSettled()` 고속 필터링), `QtWebEngineProcess`/JCEF/CEF 목록 확대 및 활성 GUI 프로세스의 자식 중 GUI/폰트 DLL 로드 프로세스 자동 탐지(`HasGuiOrFontRenderingModuleLoaded`), `p4.exe`/`svn.exe`/`hg.exe` 순수 CLI 제외 추가.

### 12.3 검증 결과
- **빌드**: x64 + x86 Release 0 경고 0 에러 빌드 성공 (`saeot_hook64.dll` 핫스왑 반영)
- **자동화 테스트 (`dist\saeot_tests.exe` x64 & `dist\x86\saeot_tests.exe` x86)**: **119 PASSED, 0 FAILED** *(Session 0 비대화형 환경에서 DWM 타이틀바 가시성 1건 자동 스킵, 대화형 데스크톱 세션 기준 120/120 검증; `GetGlyphOutlineW/A`·150% `MAT2`·`GGO_BITMAP`·`GGO_NATIVE` 패스스루, `GM_ADVANCED` `XFORM` 보존, `lfWidth != 0`, `IDWriteBitmapRenderTarget::DrawGlyphRun`, `p4.exe`/`p4v.exe`/`qtwebengineprocess.exe` 제외 정책 검증 포함, SEH 폴트 0건)*

---

## 13. v1.4.4 개선: 시스템 설치 폰트 EBDT 내장 비트맵 무시 렌더링 옵션 추가 (`2026-12-09`)

### 13.1 배경 및 설계 원칙
- Windows 시스템에 설치된 `calibri.ttf`, `cambria.ttc`, `cour.ttf`, `lucon.ttf`, `gulim.ttc`, `batang.ttc`, `msgothic.ttc`, `simsun.ttc`, `simsunb.ttf` 등에는 저해상도용 단색/그레이 내장 비트맵(`EBDT`/`EBLC`/`EBSC`/`bdat`/`bloc`)이 포함되어 있어, 작은 크기에서 거친 비트맵으로 강등되거나 앱(GDI/DirectWrite/Skia)이 `EBDT` 테이블을 감지해 앨리어싱 모드로 전환하는 문제가 있습니다.
- `saeot`의 **Zero System File Modification** 원칙을 지켜 `C:\Windows\Fonts` 원본 파일을 전혀 건드리지 않고, 공유 메모리·INI·엔진·GDI·DirectWrite 전 계층에서 런타임으로 `EBDT`를 무시하거나 다시 사용할 수 있도록 구현했습니다(컬러 이모지 테이블 `CBDT`/`CBLC`/`COLR`/`sbix`는 항상 보존).

### 13.2 구현 내역
- **공유 ABI & INI 설정 & 시스템 EBDT 스캐너 (`src/common/saeot_shared.h`, `src/common/saeot_config.h/.cpp`)**:
  - `SaeotConfig`의 기존 `reserved[1]` 슬롯을 `uint32_t ignoreEmbeddedBitmaps`로 할당해 `sizeof(SaeotConfig) == 80` ABI 100% 유지(기본값 `1` = EBDT 무시, 부드러운 벡터 아웃라인 렌더링).
  - `saeot.ini` `[Rendering]` 섹션에 `IgnoreEmbeddedBitmaps` 영구 저장/로드 추가.
  - SFNT/TTC 테이블 디렉터리 고속 헤더 파서 `InspectFontFileForEbdt()` 및 `%WINDIR%\Fonts`·`%LOCALAPPDATA%\Microsoft\Windows\Fonts` 스캐너 `EnumerateSystemEbdtFonts()` 구현(`CBDT`/`COLR`/`sbix` 컬러 폰트 자동 제외).
- **FreeType 엔진 (`src/engine/macos_freetype_engine.h/.cpp`)**:
  - 페이스 등록 시 비컬러 폰트의 `EBDT`/`EBLC`/`bdat`/`bloc` 보유 여부를 감지(`FaceHasEbdtTables`), `GlyphCacheKey::ignoreEbdt` 추가 및 옵션 전환 시 글리프 캐시 즉시 플러시.
  - `ignoreEmbeddedBitmaps == 1`: `FT_LOAD_NO_BITMAP`으로 내장 비트맵을 무시하고 macOS 무힌팅 + 스템 다크닝 벡터 아웃라인 렌더링.
  - `ignoreEmbeddedBitmaps == 0`: 비컬러 EBDT 폰트의 일치 ppem(`±0.75px`) 스트라이크를 `FT_Select_Size`로 선택해 `MONO`/`GRAY2`/`GRAY4`/`GRAY` 비트맵 언패킹(`CachedGlyph::isEmbeddedBitmap = true`), 광학 커브 변형 건너뛰기.
- **DirectWrite & GDI 런타임 마스킹 (`src/hook/dwrite_hook.cpp`, `src/hook/gdi_hook.cpp`)**:
  - DirectWrite: `IDWriteFontFace::TryGetFontTable`(vtable slot 12) 후킹으로 `ignoreEmbeddedBitmaps == 1` 시 `EBDT`/`EBLC`/`EBSC`/`bdat`/`bloc` 테이블을 `*exists = FALSE`로 숨기고, `GetRecommendedRenderingMode`·`CreateGlyphRunAnalysis`에서 `ALIASED`/`GDI_CLASSIC`/`GDI_NATURAL`을 `NATURAL_SYMMETRIC`으로 승격.
  - GDI: `gdi32full.dll` + `gdi32.dll` 양쪽의 `GetFontData`를 후킹해 `ignoreEmbeddedBitmaps == 1` 시 `'EBDT'`/`'EBLC'`/`'EBSC'`/`'bdat'`/`'bloc'` 태그 조회에 `GDI_ERROR` 반환.
- **GUI · CLI · 다국어 (`src/tray/main.cpp`, `src/cli/main.cpp`, `src/common/saeot_i18n.cpp`, `lang/ko.lang`, `lang/en.lang`)**:
  - 설정 창 Row 4에 `EBDT 내장 비트맵 무시 (부드러운 벡터 렌더링)` 체크박스(`kCtrlIgnoreEbdtChk`) 추가, 프리셋 변경 시 사용자 EBDT 설정 보존.
  - CLI `saeot_cli ebdt [on|off|list]` 명령 및 `saeot_cli status` EBDT 상태 라인 추가.

### 13.3 검증 결과
- **빌드**: x64 + x86 Release 0 경고 0 에러 빌드 성공 (`saeot_hook64.dll` 핫스왑 반영)
- **자동화 테스트 (`dist\saeot_tests.exe` x64 & `dist\x86\saeot_tests.exe` x86)**: **128 PASSED, 0 FAILED** *(Session 0 비대화형 DWM 타이틀바 가시성 1건 스킵, 대화형 데스크톱 세션 기준 129/129; `InspectFontFileForEbdt` 정상/컬러폰트 배제, 실제 Windows 설치 EBDT 폰트 FreeType ON/OFF 대조, GDI `GetFontData('EBDT')` 마스킹 ON/OFF, DirectWrite `IDWriteFontFace::TryGetFontTable('EBDT')` 마스킹 ON/OFF, INI 영구 저장 및 `ResetConfigToDefaults` 검증 포함, SEH 폴트 0건)*
- **CLI 스캔 확인 (`saeot_cli ebdt list`)**: 현재 Windows 11 시스템에서 `calibri.ttf` 계열 4종, `cambria.ttc`/`cambriab.ttf`, `cour.ttf`, `lucon.ttf`, `simsunb.ttf` 등 **9개 EBDT/EBLC 폰트** 정확 탐지 확인.

---

## 14. v1.4.5 버그 수정: Edge · Chrome · Chromium 계열 EBDT 내장 비트맵 무시 미동작 근본 해결 (`2026-12-09`)

### 14.1 원인 분석
1. **CIG(`RendererCodeIntegrity`) 보호 렌더러가 `C:\Windows\Fonts` 원본 EBDT 폰트를 직접 로드**:
   - Chrome/Edge/WebView2 렌더러 프로세스(`--type=renderer`)는 `MicrosoftSignedOnly` CIG 정책으로 비서명 훅 DLL을 로드할 수 없어, 렌더러 내부의 `IDWriteFontFace::TryGetFontTable` / `GetRecommendedRenderingMode` 후킹이 도달하지 못합니다.
   - 크로미움 브라우저 프로세스(`DWriteFontProxyImpl::AddFilesForFont` / `FontDataServiceImpl`)가 `IDWriteLocalFontFileLoader::GetFilePathFromKey`로 `C:\Windows\Fonts\*.ttf/.ttc` 경로를 조회하면, 시스템 폰트 디렉터리 경로를 렌더러에 그대로 전달하고 렌더러가 원본 파일의 `EBDT`/`EBLC` 및 `gasp`(비-`GASP_DOGRAY`) 테이블을 직접 읽어 1비트 내장 비트맵/앨리어싱으로 렌더링했습니다.
2. **후킹된 Chromium/Electron/WebView2의 지연 VTable 후킹 및 `ALIASED` 누락**:
   - 기존 `HookFontFaceVTableIfNew()`가 `CreateGlyphRunAnalysis()` 이후에만 호출되어, 커스텀 로더(`DWriteFontCollectionProxy` / `@font-face`)로 생성된 `IDWriteFontFace`에서 Skia `SkScalerContext_DW`가 먼저 호출하는 `TryGetFontTable('EBLC'/'EBDT')` 및 `GetRecommendedRenderingMode`를 놓칠 수 있었습니다.
   - `CreateGlyphRunAnalysis2/3` 후크가 `GDI_CLASSIC`/`GDI_NATURAL`만 승격하고 EBDT 1비트 스트라이크에서 요청되는 `DWRITE_RENDERING_MODE_ALIASED`를 처리하지 않았습니다.

### 14.2 구현 내역
- **Zero System File Modification SFNT/TTC EBDT 제거 미러 캐시 & 무결성 검증 (`src/common/saeot_config.h/.cpp`)**:
  - `StripEbdtFromSfntBuffer()`: `C:\Windows\Fonts` 원본을 전혀 수정하지 않고 단일 TTF/OTF 및 멀티페이스 TTC의 `EBDT`/`EBLC`/`EBSC`/`bdat`/`bloc`(및 무효화된 `DSIG`) 테이블 디렉터리만 인플레이스 제거하고, `gasp` 테이블에 `GASP_DOGRAY | GASP_SYMMETRIC_SMOOTHING`을 정규화하며 테이블/`head.checkSumAdjustment` 체크섬을 재계산합니다(컬러 이모지 `CBDT`/`CBLC`/`COLR`/`sbix`/`SVG ` 및 비트맵 전용 폰트는 자동 보호).
  - `EnsureEbdtStrippedFontCopy()` / `VerifyStrippedEbdtMirrorFile()` / `InspectSystemEbdtMirrorStatus()` / `RebuildSystemEbdtCache()`: `%ProgramData%\saeot\ebdt_cache\`(폴백 `%LOCALAPPDATA%\saeot\ebdt_cache\`)에 설치된 모든 시스템/사용자 EBDT 폰트 미러를 원자적으로 캐싱·검증하고 AppContainer(`S-1-15-2-1`) + LPAC(`S-1-15-2-2`) 읽기 ACL을 부여하며, 갱신 시 오래된 고아 캐시 파일 자동 정리 및 전체 미러 재생성을 수행합니다.
- **Chromium/Edge `DWriteFontProxyImpl` · `FontDataServiceImpl` 인터셉션 및 텔레메트리 (`src/common/saeot_shared.h`, `src/hook/hook_state.h/.cpp`, `src/hook/dwrite_hook.cpp`)**:
  - `IDWriteLocalFontFileLoader::CreateStreamFromKey`(slot 3), `GetFilePathLengthFromKey`(slot 4), `GetFilePathFromKey`(slot 5) 후킹 추가: 크로미움 계열 브라우저 프로세스에서 `ignoreEmbeddedBitmaps == 1`일 때 EBDT 폰트를 `C:\Windows\Fonts` 외부의 `ebdt_cache` 미러 경로/스트림으로 리다이렉트해, `DWriteFontProxyImpl`이 자동으로 `custom_font_path_set` → `base::File` 핸들 Mojo IPC 경로를 통해 **CIG 보호 렌더러에도 EBDT 없는 폰트를 안전하게 공급**합니다(`ignoreEmbeddedBitmaps == 0` 시 즉시 원본 경로 반환, `generation` 변경 시 리다이렉션 캐시 자동 무효화).
  - `SaeotSharedControl`에 `ebdtTotalFonts`, `ebdtCachedMirrors`, `totalEbdtMirrorRedirects` 실시간 텔레메트리 추가(기존 `SaeotConfig` 80바이트 ABI 유지).
  - `IDWriteFactory::CreateFontFace`(slot 9) 후킹으로 커스텀 로더/웹폰트 `IDWriteFontFace` 생성 직후 즉시 `TryGetFontTable`·`GetRecommendedRenderingMode`를 후킹하고, `CreateGlyphRunAnalysis2/3`에서 `ALIASED` 요청 시 `1x1` 텍스처 계약을 유지하면서 `NATURAL_SYMMETRIC` + `GRAYSCALE`로 승격합니다.
- **실시간 폰트별 EBDT 미러 상태 인디케이터 · 미러 갱신 버튼 · 선제 캐싱 (`src/service/main.cpp`, `src/tray/main.cpp`, `src/cli/main.cpp`, `src/common/saeot_i18n.cpp`, `lang/*.lang`)**:
  - 서비스 기동·`saeot_cli install` 시 EBDT 옵션 ON/OFF와 무관하게 설치된 모든 EBDT 폰트를 선제 캐싱·검증해 공유 메모리에 게시합니다.
  - 트레이 설정 창에 **실시간 컬러 상태 인디케이터 바**(초록 `● 유효·활성` + Edge/Chrome 선택 횟수 / 주황 `● 점검 필요` / 회색 `● 대기`), **`미러 갱신`** 버튼(고아 캐시 정리 + 전체 재생성 + 브라우저 캐시 무효화), **`폰트별 미러 확인...`** 상세 창을 추가했습니다.
  - CLI `saeot_cli status`에 `EBDT 미러` 상태 라인을, `saeot_cli ebdt list|cache|refresh`에 폰트별 미러 유효/선택 배지·매핑 파일명·전체 갱신 명령을 추가했습니다.

### 14.3 검증 결과
- **빌드**: x64 + x86 Release 0 경고 0 에러 빌드 및 `v1.4.5-preview` 배포 ZIP + `SHA256SUMS.txt` 패키징 성공
- **자동화 테스트 (`dist\saeot_tests.exe` x64 & `dist\x86\saeot_tests.exe` x86)**: **146 PASSED, 0 FAILED** *(Session 0 DWM 타이틀바 1건 스킵; `IDWriteLocalFontFileLoader` `GetFilePathFromKey`/`CreateStreamFromKey` ON/OFF 리다이렉션 및 `totalEbdtMirrorRedirects` 텔레메트리 증가, `CreateGlyphRunAnalysis3(ALIASED)` 1x1 부드러운 그레이스케일, `InspectSystemEbdtMirrorStatus`·`RebuildSystemEbdtCache` 고아 파일 정리 및 100% 유효성 검증, 훅 해제 후 비후킹 CIG DirectWrite에서 EBDT 제거 TTF·멀티페이스 TTC 로드/글리프 수 일치/부드러운 아웃라인 렌더링 검증 포함, SEH 폴트 0건)*
- **의존성 감사**: `saeot_hook64.dll` / `saeot_hook32.dll` 모두 시스템 코어 DLL 5개(`GDI32`, `USER32`, `ADVAPI32`, `SHELL32`, `KERNEL32`)만 의존 — **외부 런타임 DLL 의존성 0개 유지**.

---

## 15. v1.4.6 개선: 일반화된 GUI/폰트 엔진 자동 탐지, `CreateProcess` 조기 주입(`QueueUserAPC`), 일괄 훅 고속화 및 프로세스 진단 CLI (`2026-12-09`)

### 15.1 원인 분석 (`p4v` 정상 적용 vs `p4merge` 등 고속 기동·자식 앱 미적용)
1. **비동기 지연 주입 레이스 + 58회 개별 스레드 정지**:
   - 기존 `saeot_svc.exe`는 창 생성 이벤트(`EVENT_OBJECT_CREATE`)를 비동기(`WINEVENT_OUTOFCONTEXT`)로 수신한 뒤 주입했고, `DeferredInitThread`가 약 58개의 훅을 개별 `MH_EnableHook()` 호출(매회 전체 스레드 스냅샷 + 일시 정지)로 설치해 30~150ms가 소요됐습니다.
   - `p4v.exe`는 로그인·WebEngine 초기화에 수 초가 걸려 훅이 먼저 부착되지만, `p4merge.exe`처럼 수십 ms 안에 Diff 화면을 그려 Qt `QTextureGlyphCache`를 채우는 경량 GUI 앱은 훅 설치 전에 이미 네이티브 글리프가 캐싱되어 유지되는 레이스가 발생했습니다.
2. **하드코딩 앱 목록 의존 · 재시도 조기 소진 · 32비트 헬퍼 타임아웃 불일치**:
   - `injector.cpp`와 `dwrite_hook.cpp`가 33종의 하드코딩 `.exe` 목록에 의존해 신규/타사 멀티프로세스·자식 앱을 놓칠 수 있었고, 초기 창 생성 시 연속 `EVENT_OBJECT_CREATE`가 들어오면 백오프 없이 재시도 4회를 수 ms 만에 소진해 영구 포기하거나, `InvokeHelper32Inject`(`2500ms`)가 `InjectDllSameArch`(`3500ms`)보다 짧아 32비트 앱 주입이 조기 실패할 수 있었습니다.
3. **누락된 지연 로드 및 폰트 API 경로**:
   - `LdrLoadDll`/delay-load 경로, Windows App SDK `DWriteCore.dll`, Qt `QWindowsFontEngineDirectWrite`가 사용하는 `IDWriteGdiInterop::CreateFontFaceFromHdc`, `IDWriteFactory::CreateGlyphRunAnalysis(ALIASED)` EBDT 승격, GDI 논리 폰트 치환(`MS Shell Dlg 2` → `GetTextFaceW`), `StringFormat` 포함 GDI+ 단일행 `GdipDrawString` 경로가 보강 대상이었습니다.

### 15.2 구현 내역 (앱 이름 하드코딩 없는 일반화 아키텍처)
- **공통 PE 서브시스템 & 렌더링 모듈 분류기 (`src/common/saeot_process_probe.h/.cpp`)**:
  - `QueryExecutablePeInfo()`: DOS/PE 헤더를 경로 캐시 기반으로 고속 판독해 `IMAGE_SUBSYSTEM_WINDOWS_GUI` vs `CUI` 및 아키텍처(`x64`/`x86`/`ARM64`)를 앱 이름 없이 판별합니다.
  - `ClassifyProcessRenderingModules()`: GDI, DirectWrite/DWriteCore, Direct2D, GDI+, Qt 5/6(`qt*gui`/`qwindows`/`qt*webengine`), Chromium/Skia/CEF/WebView2, WPF, Java/AWT, 외부 FreeType, GTK/Flutter/SDL 모듈을 패턴으로 일반화 분류합니다.
  - `IsCurrentProcessSkiaChromiumRuntime()`: `dwrite_hook.cpp`의 33종 Chromium `.exe` 하드코딩 목록을 완전히 제거하고 로드된 모듈 및 메인 실행 파일 export(`GetHandleVerifier`/`IsSandboxedProcess`)로 런타임 자동 식별합니다.
- **GUI 자식 프로세스 선행 주입 (`src/hook/process_hook.h/.cpp`)**:
  - 이미 후킹된 부모 프로세스(`explorer.exe`, `p4v.exe`, IDE 등)의 `CreateProcessW/A`를 후킹해, 동일 아키텍처의 비제외 `IMAGE_SUBSYSTEM_WINDOWS_GUI` 자식 프로세스를 `CREATE_SUSPENDED`로 생성하고 `WinMain`/`QApplication` 실행 **이전**(`ntdll!LdrpInitializeProcess -> NtTestAlert`)에 `QueueUserAPC(LoadLibraryW)`로 `saeot_hook*.dll`을 선행 로드합니다(콘솔 CUI·제외·CIG·샌드박스 부모는 즉시 우회).
- **일괄 훅 고속화 · `LdrRegisterDllNotification` · 폰트 API 보강 (`src/hook/dllmain.cpp`, `saeot_hook_api.h`, `arm64_hook.cpp`, `dwrite_hook.h/.cpp`, `gdi_hook.cpp`, `d2d_gdiplus_hook.cpp`, `titlebar_hook.cpp`)**:
  - x86/x64(MinHook) 및 ARM64(`arm64_hook.cpp`) 모두에 `MH_QueueEnableHook`/`MH_ApplyQueued`를 통합해 초기 58여 개 훅을 단일 스레드 정지(~1~2ms)로 일괄 활성화하고, `DeferredInitThread`에 `THREAD_PRIORITY_HIGHEST`를 적용했습니다.
  - `ntdll!LdrRegisterDllNotification` 콜백을 추가해 로더 락 외부 워커(`QueueUserWorkItem`)로 지연 로드된 `dwrite.dll`/`DWriteCore.dll`/`d2d1.dll`/`gdiplus.dll`/`usp10.dll` 및 Chromium/Skia 모듈을 즉시 감지·후킹합니다.
  - `DWriteCore.dll`(`DWriteCoreCreateFactory`) 후킹, `CreateFontFaceFromHdc` vtable 선행 프로빙, `IDWriteFactory::CreateGlyphRunAnalysis(ALIASED)` EBDT 승격, GDI `GetTextFaceW` 논리 폰트(`MS Shell Dlg 2` 등) 물리명 해소, `StringFormat` 포함 단일행 `GdipDrawString` 지원을 추가했습니다.
- **서비스 일반화 탐색 · 지수 백오프 · 프로세스 진단 CLI (`src/service/injector.h/.cpp`, `src/service/main.cpp`, `src/common/saeot_config.cpp`, `src/cli/main.cpp`, `src/common/saeot_i18n.cpp`)**:
  - 33종 하드코딩 호스트 목록을 제거하고, 신규 GUI 프로세스 500ms 델타 스윕·손자 포함 프로세스 트리(BFS) 탐색·지수 백오프(`250ms → 750ms → 2s → 5s`) 및 로더 락 중복 주입 방지·`helper32` 타임아웃 연장(`5000ms`)·잠금화면/GPU 드라이버 호스트(`lockapp.exe`, `taskhostw.exe`, `nvdisplay.container.exe`, `atieclxx.exe`) 제외를 적용했습니다.
  - `saeot_cli diagnose [필터]` 명령을 추가해 실행 중인 앱별 아키텍처·PE 서브시스템·CIG 상태·감지된 폰트/UI 엔진·훅 상태를 표로 즉시 진단할 수 있습니다.

### 15.3 검증 결과
- **빌드 & 패키징**: x64 + x86 Release 0 경고 0 에러 빌드 및 `v1.4.6-preview` 배포 ZIP + `SHA256SUMS.txt` 패키징 성공
- **자동화 테스트 (`dist\saeot_tests.exe` x64 & `dist\x86\saeot_tests.exe` x86)**: **156 PASSED, 0 FAILED** *(PE `GUI`/`CUI` 분류, Qt/DWriteCore/Chromium/WPF/Java/FreeType/Flutter 모듈 일반화 분류, `cmd.exe` CUI 무간섭, `CreateProcessW` `QueueUserAPC`로 고속 기동 GUI 자식 프로세스의 `main()` 실행 전 `saeot_hook*.dll` 선행 로드 검증 포함, SEH 폴트 0건)*
- **의존성 감사 (`dumpbin /dependents`)**: `saeot_hook64.dll` / `saeot_hook32.dll` 모두 시스템 코어 DLL 5개(`GDI32`, `USER32`, `ADVAPI32`, `SHELL32`, `KERNEL32`)만 의존 — **외부 런타임 DLL 의존성 0개 유지**.
- **실시간 서비스 검증**: 업그레이드 후 동일 데스크톱 세션에서 자동 적용 프로세스 **31개 → 66개** 확대, 안전 폴백 0회 확인.

---

## 16. v1.4.7 긴급 수정: Firefox 등 DirectWrite Factory0 `ALIASED` 및 샌드박스 EBDT 미러 오탐지로 인한 문자 누락 해결 (`2026-12-09`)

### 16.1 원인 분석
1. **DirectWrite Factory0 `CreateGlyphRunAnalysis(ALIASED)` `1x1` 텍스처 계약 파손 (`src/hook/dwrite_hook.cpp`)**:
   - `IDWriteFactory::CreateGlyphRunAnalysis`(Factory0)에는 `DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE` 파라미터가 없으므로, v1.4.6에서 `DWRITE_RENDERING_MODE_ALIASED`를 `NATURAL_SYMMETRIC`으로 변환해 원본 `orig()`를 호출하면 원본 분석 객체가 `3x1` ClearType 슬롯으로 생성되고 `SaeotGlyphRunAnalysis` 생성자가 `m_prefer1x1 = false`로 덮어썼습니다. 그 결과 `DWRITE_TEXTURE_ALIASED_1x1`만 조회하는 호출자(Firefox 등)가 빈 `{0,0,0,0}` 바운드를 받아 해당 문자가 보이지 않았습니다.
2. **Firefox의 Chromium 샌드박스 export 오탐지 및 콘텐츠 샌드박스 내 EBDT 경로 리다이렉션 (`src/common/saeot_process_probe.cpp`, `src/hook/dwrite_hook.cpp`)**:
   - `firefox.exe`는 Chromium `sandbox/win`을 내장해 `GetHandleVerifier`·`IsSandboxedProcess`를 export합니다(`mozglue.dll` 동반 로드). 이로 인해 Firefox가 Chromium/Skia로 오인되어 샌드박스 콘텐츠 프로세스 내부에서 `IDWriteLocalFontFileLoader`가 `C:\Windows\Fonts` 외부(`ebdt_cache`) 경로로 리다이렉션되며 EBDT 폰트 로드가 차단되었습니다.

### 16.2 수정 내역
- **`src/hook/dwrite_hook.cpp`**:
  - Factory0 `TagCreateAnalysis0`에서 `DWRITE_RENDERING_MODE_ALIASED`를 원본 `orig()`에 그대로 유지해 `1x1` 슬롯 계약을 보존하면서 `SaeotGlyphRunAnalysis`가 부드러운 FreeType 그레이스케일 아웃라인을 렌더링하도록 수정했습니다.
  - `SaeotGlyphRunAnalysis` 생성자에서 명시적 `m_prefer1x1 = true` 계약이 `has3 && !has1`로 덮어씌워지지 않도록 보호했습니다.
- **`src/common/saeot_process_probe.h/.cpp`**:
  - `IsGeckoFirefoxRuntime()`(`mozglue.dll`/`xul.dll`)을 즉시 제외하고, 단일 바이너리 Electron 판별 시 Chromium 동반 런타임 모듈/리소스(`ffmpeg.dll`, `vk_swiftshader.dll`, `libGLESv2.dll`, `icudtl.dat` 등)를 함께 검증하도록 강화했습니다.
  - `IsCurrentProcessChromiumBrowserForEbdtRedirect()`를 분리해 샌드박스 프로세스(`IsCurrentProcessSandboxed()`) 및 Firefox에서는 `IDWriteLocalFontFileLoader` 경로 리다이렉션이 절대 실행되지 않도록 차단했습니다.
- **`src/hook/process_hook.cpp` & `src/hook/d2d_gdiplus_hook.cpp`**:
  - 호출자가 직접 `CREATE_SUSPENDED`를 지정한 `CreateProcess` 호출(브라우저 샌드박스 브로커)에는 `QueueUserAPC`를 개입시키지 않도록 안전 가드를 추가했습니다.
  - GDI+ `StringFormat`에 단축키 접두사(`HotkeyPrefix` + `&`)가 포함된 경우 네이티브 GDI+로 안전 폴백하도록 보강했습니다.
- **`tests/saeot_tests.cpp`**:
  - Factory0 `CreateGlyphRunAnalysis(DWRITE_RENDERING_MODE_ALIASED)` + `IgnoreEmbeddedBitmaps=1`에서 비어 있지 않은 `ALIASED_1x1` 바운드 및 부드러운 그레이스케일 출력을 검증하는 회귀 테스트를 추가했습니다.

### 16.3 검증 결과
- **빌드 & 패키징**: x64 + x86 + ARM64 Release 0 경고 0 에러 빌드 및 `v1.4.7-preview` 배포 ZIP + `SHA256SUMS.txt` 패키징 성공
- **자동화 테스트 (`dist\saeot_tests.exe` x64 & `dist\x86\saeot_tests.exe` x86)**: **157 PASSED, 0 FAILED** (SEH 폴트 0건)
- **의존성 감사**: `saeot_hook64.dll` / `saeot_hook32.dll` 모두 시스템 코어 DLL 5개만 의존 — 외부 런타임 DLL 0개 유지.

---

## 17. v1.4.8 긴급 수정: Sublime Text / Sublime Merge 등 `IDWriteBitmapRenderTarget::DrawGlyphRun` 글자 완전 미표시 해결 (`2026-12-09`)

### 17.1 원인 분석
1. **Win32 `GetObjectW(DIBSECTION)`의 `biHeight` 부호 정규화로 인한 상하 반전 + 오프스크린 렌더링 (`src/hook/dwrite_hook.cpp`)**:
   - Windows GDI의 `GetObjectW(hBmp, sizeof(DIBSECTION), &ds)`는 탑다운(`biHeight < 0`) DIBSection에 대해서도 `ds.dsBmih.biHeight`를 항상 **양수(`+H`)**로 반환합니다.
   - `IDWriteBitmapRenderTarget`은 내부적으로 항상 **32비트 탑다운 DIBSection**(행 0 = 상단)을 생성하지만, 기존 `TryDrawBitmapGlyphRun_Impl`이 `const bool topDown = (ds.dsBmih.biHeight < 0);`으로 판별하여 `topDown`이 항상 `false`가 되었고, `physY = bmpH - 1 - y`로 모든 글리프를 **상하 반전해 비트맵 하단**에 기록했습니다.
   - **Sublime Text / Sublime Merge**의 `direct_write_font::draw`는 `IDWriteBitmapRenderTarget`을 **2배 크기(`w*2 × h*2`)**로 생성한 뒤 상단 좌측(`0..h-1`)에 글리프를 그리고 `ds.dsBm.bmBits`의 `0..h-1` 행만 읽어 글리프 아틀라스에 복사합니다. 기존 코드가 모든 글리프를 하단 절반(`h..2h-1`)에 거꾸로 기록하면서 상단 절반이 전부 빈 검정(`0x00000000`)으로 남아 **모든 글자가 완전히 보이지 않는 문제**가 발생했습니다.
2. **GDI 배치 플러시 누락 및 검정 배경 `isTransparentArgb` 오탐지**:
   - Sublime Text는 `brt->DrawGlyphRun()` 직전에 GDI `FillRect(hdc, ..., blackBrush)`로 `0x00000000`을 채웁니다. CPU 직접 쓰기 전 `GdiFlush()`가 없으면 GDI 배치가 나중에 플러시될 위험이 있으며, 4모서리 `== 0u` 검사로 인해 검정 배경 `IDWriteBitmapRenderTarget`이 투명 ARGB로 오인되어 감마 인코딩(`GetGamma()`) 대신 선형 프리멀티플라이드 알파로 블렌딩되는 문제가 있었습니다.

### 17.2 수정 내역
- **`src/hook/dwrite_hook.cpp` (`TryDrawBitmapGlyphRun_Impl`)**:
  - `IDWriteBitmapRenderTarget`의 탑다운 DIB 계약에 맞춰 `rowPtrAt(y)`가 항상 `bits + y * stride`를 직접 참조하도록 수정했습니다.
  - `ds.dsBm.bmBits` 직접 접근 직전에 `GdiFlush()`를 호출해 선행 GDI `FillRect`/`BitBlt` 배치를 완료하도록 보장했습니다.
  - 불투명 32비트 XRGB DIB인 `IDWriteBitmapRenderTarget`에서 검정 배경 오탐지를 유발하던 `isTransparentArgb` 분기를 제거하고 항상 `BlendGrayscaleBGRAWithLuma`로 DirectWrite `GetGamma()` 계약에 일치하는 감마 블렌딩을 수행하도록 수정했습니다.
- **`tests/saeot_tests.cpp`**:
  - Sublime Text / Sublime Merge의 2배 크기 `IDWriteBitmapRenderTarget` + 검정 `FillRect` + 흰색 `'T'` 글리프 렌더링을 재현하는 회귀 테스트를 추가해, 상단 절반(`y=0..31`)에만 제로 프린지 픽셀이 기록되고 하단 절반(`y=32..63`)은 0픽셀이며 `'T'`의 상단 가로획이 하단 기둥보다 넓어 **정방향(상하 정상)**임을 자동 검증하도록 보강했습니다.

### 17.3 검증 결과
- **빌드**: x64 + x86 Release 0 경고 0 에러 빌드 완료 및 `dist\saeot_hook64.dll` / `dist\saeot_hook32.dll` 핫스왑 반영.
- **회귀 테스트**: x64·x86 양쪽 모두 신규 `IDWriteBitmapRenderTarget::DrawGlyphRun writes upright top-down pixels in top half (Sublime Text 2x DIB regression)` PASS 확인.

---

## 18. Windows Terminal 미표시·로그온 트레이 미표시·Open-Shell 검은 박스·타이틀바 이모지 애니메이션 동기화 해결 (`2026-12-09`)

### 18.1 원인 분석
1. **Windows Terminal (`wt.exe` / `WindowsTerminal.exe`) 실행 후 창 미표시**:
   - **원인 A (`dxgi.dll+0x46A74` 0xC0000005 레이스 크래시)**: `WindowsTerminal.exe` 기동 중 `Windows.UI.Xaml.dll`이 `CreateDXGIFactory1`을 호출하는 순간, `saeot_hook64.dll`의 지연 로드 훅(`InstallDirect2DHooks`)이 백그라운드/로더 스레드에서 임시 `D2D1CreateFactory` + `CreateDCRenderTarget`을 선행 프로빙 후 즉시 해제하면서 DXGI 전역 팩토리 상태와 충돌해 XAML 초기화 스레드가 크래시·데드락(`MainWindowHandle == 0`)되는 문제가 발생했습니다.
   - **원인 B (`OpenConsole.exe` 크래시 & 암시적 PE `.tls` `gs:[0x58]` NULL 참조)**: Windows Terminal의 헤드리스 ConPTY 호스트인 `OpenConsole.exe`가 `conhost.exe`와 달리 필수 제외 목록에 빠져 있었고, `saeot_hook` 내부의 함수-지역 `static`(`/Zc:threadSafeInit`) 및 `thread_local` 변수가 정적 TLS 슬롯이 없는 조기 주입 스레드에서 `gs:[0x58]` NULL 역참조(`0xC0000005`)를 유발했습니다.
2. **작업 스케줄러 로그온 자동 실행 시 `saeot_tray` 트레이 아이콘 미표시**:
   - 로그온 시점에는 `explorer.exe` 작업 표시줄(`Shell_TrayWnd`)이 아직 준비되지 않은 상태에서 `saeot_tray.exe`가 먼저 실행됩니다. 기존 `src/tray/main.cpp`는 `Shell_NotifyIconW(NIM_ADD, ...)` 실패를 검사·재시도하지 않았고 `TaskbarCreated` 브로드캐스트 메시지도 처리하지 않아 프로세스는 살아 있으나 트레이 아이콘이 영구히 표시되지 않았습니다.
   - 또한 관리자 권한 서비스가 `Global\SaeotSharedControl_v1`을 생성한 뒤 일반 사용자 프로세스가 `CreateOrOpen` 호출 시 `OpenFileMappingW` 대신 `Local\`로 분기되던 IPC 불일치도 함께 수정했습니다.
3. **`Open-Shell Menu` 사용 시 Windows 설정 관련 아이콘 검은 박스 출력**:
   - **원인 A (32비트 GDI DIB 알파 채널 오염)**: `src/hook/gdi_hook.cpp`가 32비트 제로-알파 XRGB DIB(`0x00000000`)에 `BkMode=OPAQUE` 배경을 채울 때 `0xFF000000`(알파=255 불투명 검정 박스)을 기록하고, 반투명 ARGB 표면(`0 < A < 255`, Open-Shell Metro/Glass 스킨)에서도 `dstPx[3] = 255`를 덮어써 `ImageList`/`CreateIconIndirect`/`StartMenuDLL`이 아이콘을 불투명 검은 박스로 해석했습니다.
   - **원인 B (`SYMBOL_CHARSET` 기호 폰트 `.notdef` 박스)**: `Marlett`/`Wingdings`/`Webdings`/`Symbol` 등 `SYMBOL_CHARSET` 폰트에서 `FT_Select_Charmap(FT_ENCODING_UNICODE)`가 실패해 `.notdef` 사각형이 출력되었습니다.
4. **레거시 윈도우 타이틀바 컬러 이모지 창 크기 전환 애니메이션 조기 표시**:
   - 타이틀바 오버레이(`SaeotTitlebarEmojiOverlay_v1`)는 별도 `WS_POPUP | WS_EX_LAYERED` 창이므로, 최대화·복원·스냅 등 DWM 전환 애니메이션(~250ms) 동안 OS가 논리 `RECT`를 최종 위치로 즉시 변경할 때 오버레이가 창보다 먼저 목표 위치로 순간이동해 떠 보이는 어색함이 발생했습니다.

### 18.2 수정 내역
- **`src/hook/d2d_gdiplus_hook.cpp` & `src/common/saeot_config.cpp`**:
  - `InstallDirect2DHooks()` / `HookD2DFactoryOnce()`에서 DXGI 레이스를 유발하는 선행 `D2D1CreateFactory`/`CreateDCRenderTarget` 프로빙을 제거하고 3개 팩토리/디바이스/컨텍스트 생성 익스포트를 `MH_QueueEnableHook` 배치 방식으로 후킹하도록 전환했습니다.
  - `openconsole.exe`를 `kMandatoryExcludes`에 추가(`conhost.exe`와 동일 처리)했습니다.
  - `TryDrawGdiPlusTextViaMacOS`에서도 `SYMBOL_CHARSET` 폰트를 네이티브 패스스루하도록 보강했습니다.
- **`src/hook/hook_state.h/.cpp`, `src/hook/dllmain.cpp`, `src/hook/dwrite_hook.cpp`, `src/hook/gdi_hook.cpp`, `src/common/saeot_process_probe.cpp`, `src/engine/macos_freetype_engine.cpp`**:
  - 핫패스 싱글턴(`GetHookState()`, `GetGlobalEngine()`)과 훅 재진입/플래그를 파일 스코프 전역 및 Win32 `TlsAlloc`/`TlsGetValue`/`TlsSetValue` + 4슬롯 락프리 `DibScratchPool`로 전환해 `gs:[0x58]` NULL 역참조 위험을 근본 제거했습니다.
- **`src/tray/main.cpp` & `src/common/saeot_shared.cpp`**:
  - `RegisterWindowMessageW(L"TaskbarCreated")` 수신 + `ChangeWindowMessageFilterEx(..., MSGFLT_ALLOW)` 적용(고권한 실행 시에도 `explorer.exe` 브로드캐스트 수신 보장).
  - `EnsureTrayIconAdded()`에서 `Shell_NotifyIconW(NIM_ADD)` 실패 시 500ms 재시도 타이머(`kTrayRetryTimerId`)를 가동하고, `NIM_MODIFY` 실패 시 자동 재등록하며, 지연 기동된 `saeot_svc` 공유 메모리에 `trayPid`를 자동 재동기화하도록 수정했습니다.
  - `SharedControlHandle::CreateOrOpen`이 기존 `Global\SaeotSharedControl_v1`이 존재할 때 `OpenFileMappingW`로 먼저 연결하도록 보강했습니다.
- **`src/hook/gdi_hook.cpp` & `src/engine/macos_freetype_engine.cpp`**:
  - 32비트 `OBJ_MEMDC` DIBSection의 알파 계약(투명 `0x00000000` ARGB / 반투명 `0 < A < 255` ARGB / 제로-알파 GDI XRGB / 불투명 ARGB)을 정밀 판별해 제로-알파 GDI DIB에서는 `alpha=0`을 엄격히 보존하고 반투명 ARGB 표면에서는 프리멀티플라이드 `SRC_OVER` 블렌딩을 적용하도록 수정했습니다.
  - `ResolveGdiFont`에서 `SYMBOL_CHARSET` 폰트를 네이티브 GDI 패스스루로 처리하고, FreeType 엔진에도 `FT_ENCODING_MS_SYMBOL` 폴백 매핑을 추가했습니다.
- **`src/hook/titlebar_hook.cpp`**:
  - 오버레이 전용 `OverlayWndProc`을 추가하고 `WM_ENTERSIZEMOVE`/`WM_EXITSIZEMOVE`(직접 드래그 시 0ms 추적 유지)와 `WM_SYSCOMMAND`(`SC_MAXIMIZE`/`SC_RESTORE`/`SC_MINIMIZE`), `ShowWindow`, 비드래그 크기 점프(스냅/최대화/복원)를 감지해 DWM 애니메이션 구간(`260ms`, OS 애니메이션 비활성화 시 `0ms`) 동안 오버레이를 즉시 숨긴 뒤 완료 후 부드럽게 페이드인(3단계)하도록 구현했습니다.
  - 32비트(x86 WoW64) `ntdll!NtdllDefWindowProc_W`의 `FF 25 [ptr]` 간접 점프를 따라 실제 `user32!RealDefWindowProcW`를 후킹하도록 보강해 32비트 앱의 `SendMessageW(WM_SETTINGCHANGE)` 경로까지 100% 대응했습니다.
- **`tests/saeot_tests.cpp`**:
  - 32비트 제로-알파 GDI DIB(`BkMode=OPAQUE`), 반투명 ARGB DIB(`0x80202020`), `SYMBOL_CHARSET`(Marlett), `openconsole.exe` 제외, 타이틀바 최대화 DWM 애니메이션 억제·복귀 회귀 테스트를 추가했습니다.

### 18.3 검증 결과
- **빌드**: x64 + x86 Release 0 경고 0 에러 빌드 완료 (`dist\saeot_hook64.dll` / `saeot_hook32.dll` 등 최신 배포 반영).
- **자동화 테스트 (`dist\saeot_tests.exe` x64 & `dist\x86\saeot_tests.exe` x86)**: 양쪽 모두 **166 PASSED, 0 FAILED**.
- **실전 검증**: `saeot` 활성 상태에서 `wt.exe` 5회 연속 실행 **5/5 정상 창 표시**(크래시·행 이벤트 0건), 32비트 DIB 아이콘 프로브 `opaqueBlack=0` 및 `Marlett` 네이티브 일치 확인.

---

## 19. v1.4.9 신규 기능: `conhost.exe` (`cmd` / `pwsh`) macOS 폰트 렌더링 및 풀컬러 이모지 지원 (`2026-12-10`)

### 19.1 배경 및 원인 분석
1. **필수 제외 목록 차단**: 기존 `conhost.exe` / `openconsole.exe`가 `kMandatoryExcludes`에 포함되어 `conhost.exe`로 실행한 `cmd.exe`·`pwsh.exe` 창에 폰트 렌더링이 적용되지 않았습니다.
2. **Windows `ConsoleWindowClass` PID 스푸핑**: `win32k`(`NtUserConsoleControl`)가 `ConsoleWindowClass` 창의 `GetWindowThreadProcessId()` 결과를 실제 렌더러(`conhost.exe`)가 아닌 콘솔 클라이언트(`cmd.exe`/`pwsh.exe`) PID로 스푸핑하여 일반 `EnumWindows`/WinEvent 경로에서 `conhost.exe`를 식별할 수 없었습니다.
3. **헤드리스 ConPTY 보호 및 GDI/Uniscribe 콘솔 렌더링 특성**:
   - Windows Terminal·VS Code·백그라운드 도구가 생성하는 헤드리스 ConPTY `conhost.exe`도 PE 서브시스템이 `GUI`이므로 단순 PE 검사로 인젝션하면 불필요한 자원 점유가 발생합니다.
   - `conhost.exe`의 `GdiEngine::_FlushBufferLines`는 ASCII에 `ExtTextOutW(..., ETO_IGNORELANGUAGE, lpDx)`, 한글/이모지에 `ScriptStringAnalyse(SSA_GLYPHS | SSA_FALLBACK, piDx)` → `ScriptStringOut` → `ScriptTextOut`를 호출하며, 순정 GDI에서는 모든 이모지가 흑백 단색 선화로만 출력됩니다.

### 19.2 구현 내역
- **가시 콘솔 창 선별 탐지 (`src/common/saeot_config.h/.cpp`, `src/common/saeot_process_probe.h/.cpp`, `src/service/injector.cpp`, `src/service/main.cpp`, `src/hook/process_hook.cpp`, `src/cli/main.cpp`)**:
  - `conhost.exe`/`openconsole.exe`를 `kMandatoryExcludes`에서 분리해 `IsConsoleHostProcessName()` 기반 가시성 게이팅으로 전환했습니다(`cmd.exe`/`pwsh.exe`는 제외 유지).
  - `TH32CS_SNAPTHREAD` + `EnumThreadWindows`로 PID 스푸핑을 우회하는 `HasVisibleConsoleWindow()`, `ResolveConsoleHostPidForWindow()`, `CollectVisibleConsoleHostPids()`, `EnumOwnProcessTopWindows()`를 구현해 **실제 화면에 표시된 `ConsoleWindowClass` 호스트만 선별 인젝션**하고, 헤드리스 ConPTY 호스트는 미주입(`saeot_cli diagnose`에 `HEADLESS` 표시) 상태로 유지합니다.
- **GDI/Uniscribe 콘솔 폰트·컬러 이모지 최적화 (`src/hook/gdi_hook.cpp`)**:
  - 물리 폰트 메타 + 54바이트 SFNT `'head'` 기반 2차 캐시(`g_gdiFaceKeyByMeta`) 및 `Segoe UI Emoji` 제로카피 파일 매핑 경로를 추가해 Uniscribe 임시 폴백 `HFONT` 반복 생성 시 12.9MB/11MB 복사를 제거했습니다.
  - GDI OpenType Variable Font(`Cascadia Mono Light`/`Bold` 등)에 `outTm.tmWeight` 기반 `wght` 축을 자동 적용했습니다.
  - 고정폭 콘솔 셀(`lpDx`) 및 줄 높이(`tmHeight`)를 초과하는 컬러 이모지를 비율 유지 축소·중앙 정렬하고, 단색 승격 시 `HasColorGlyph` 검증으로 터미널 기호(`─`, `❯` 등)가 유지되도록 보강했습니다.
- **기실행 콘솔 창 즉시 리프레시 (`src/hook/dllmain.cpp`, `src/hook/titlebar_hook.cpp`)**:
  - `EnumOwnProcessTopWindows()`를 통해 이미 열려 있는 `conhost.exe`에 부착될 때도 `ConsoleWindowClass`와 타이틀바 오버레이가 즉시 갱신되도록 수정했습니다.
- **자동화 테스트 & 문서/배포 사이트 최신화 (`tests/saeot_tests.cpp`, `docs/*`, `docs-site/*`)**:
  - 콘솔 호스트 가시성 게이팅 및 `conhost.exe` `ExtTextOutW` + `ScriptStringAnalyse`/`ScriptStringOut` 풀컬러 이모지 검증 테스트 6항목을 추가(총 **172항목**)했습니다.

### 19.3 검증 결과
- **빌드 & 패키징**: x64 + x86 Release 0 경고 0 에러 빌드 완료 (`v1.4.9-preview`).
- **자동화 테스트**: x64 및 x86 모두 **172 PASSED, 0 FAILED** (SEH 폴트 0건).
- **실전 `conhost.exe` 검증**:
  - `saeot_cli diagnose conhost`: 백그라운드 ConPTY 5개 전부 `HEADLESS` 유지, 실제 실행한 `conhost.exe` 창만 `HOOKED` 확인.
  - `conhost.exe pwsh.exe` 및 `conhost.exe cmd.exe` 화면 캡처에서 ASCII, 한글, 일반/밀집/ZWJ·스킨톤 컬러 이모지(`😀 🚀 🔥 🎉 ❤️ ✨ ✅ ⚡ ⭐ 👩‍💻 👍🏽 🫠 🫡 🫶 🦀` 등)와 타이틀바 오버레이 정상 동작 확인(`colorfulPx: 0 → 2900`).

---

## 20. v1.4.10 버그 수정: Open-Shell 우클릭 Explorer 교착(로더 락 데드락) 및 `conhost.exe` 타이틀바 드래그 추적 수정 (`2026-12-10`)

### 20.1 근본 원인 분석
1. **Open-Shell 메뉴 우클릭 시 Explorer/Taskbar 종료 후 재시작 (`AppHangB1`)**:
   - Windows Error Reporting(`AppHangB1`) 분석 결과, 컨텍스트 메뉴 핸들러(`Windows Defender\shellext.dll`)가 정적 종속 `gdiplus.dll`을 로드하는 도중 OS 로더 락(`LdrpLoaderLock`)과 `saeot`의 `g_lazyHookMutex` 간 AB-BA 데드락이 발생했습니다.
   - `OnLdrDllNotification("gdiplus.dll")`이 즉시 스레드풀 워커(`LdrDeferredLazyHookWorker`)를 깨워 `g_lazyHookMutex`를 잡은 채 `GetProcAddress`/`MH_ApplyQueued()`에서 로더 락을 대기하는 동시에, 메인 스레드가 `shellext!DllMain` 내부에서 `LoadLibraryExW`를 재귀 호출해 `Hook_LoadLibraryExW` → `TryInstallLazyModuleHooks()`에서 `g_lazyHookMutex`를 대기하며 영구 교착되었습니다.
2. **`conhost.exe` 창 드래그 시 타이틀바 제목 텍스트 미추적**:
   - `conhost.exe`의 `ConsoleWindowProc`은 `WM_WINDOWPOSCHANGED`를 직접 처리하고 `DefWindowProcW`를 호출하지 않고 `0`을 반환합니다. 기존 `titlebar_hook.cpp`는 `DefWindowProcW/A` 경로에서만 `WM_WINDOWPOSCHANGED`를 감지했기 때문에 드래그·리사이즈 중 타이틀바 레이어드 오버레이 좌표가 갱신되지 않았습니다.

### 20.2 수정 내역
- **로더 락 ↔ `g_lazyHookMutex` 데드락 원천 차단 (`src/hook/hook_state.h/.cpp`, `src/hook/dllmain.cpp`)**:
  - Win32 TLS 슬롯에 스레드별 `LoadLibraryExW` 중첩 깊이(`GetLoadLibraryDepth`/`AdjustLoadLibraryDepth`)를 추가해 `DllMain` 내부의 중첩 `LoadLibraryExW`에서는 지연 훅 설치를 건너뛰고 최외곽 호출 종료(로더 락 해제) 후에만 실행하도록 수정했습니다(`GetLastError()` 보존 및 `try_lock` 비블로킹 위임 포함).
  - `OnLdrDllNotification`은 현재 스레드가 이미 `Hook_LoadLibraryExW` 내부이면 중복 워커를 생성하지 않도록 변경하고, `LdrDeferredLazyHookWorker`는 `g_lazyHookMutex` 획득 전 `ntdll!LdrLockLoaderLock`/`LdrUnlockLoaderLock`으로 진행 중인 `LdrLoadDll` 완료를 먼저 대기하도록 락 순서를 강제했습니다.
- **커스텀 `WM_WINDOWPOSCHANGED` 타이틀바 드래그 추적 (`src/hook/titlebar_hook.cpp`)**:
  - 타이틀바 오버레이가 실제로 부착된 UI 스레드에 한해 로컬 스레드 전용 `WH_CALLWNDPROCRET`(`TitlebarCallWndRetProc`)을 지연 설치해 `DefWindowProcW`를 우회하는 `conhost.exe` 등의 `WM_WINDOWPOSCHANGED`·`WM_ENTERSIZEMOVE`·`WM_EXITSIZEMOVE`·`WM_DESTROY`를 추적하도록 개선했습니다.
  - `WM_EXITSIZEMOVE` 완료 시 최종 좌표 동기화를 수행하고, `Hook_ShowWindow` / `Hook_SetWindowTextW/A`의 크로스-스레드 호출은 `kMsgOverlaySync` 메시지로 소유 UI 스레드에 안전하게 위임하도록 보강했습니다.
- **회귀 테스트 추가 (`tests/saeot_tests.cpp`)**:
  - Part I (`DefWindowProcW` 우회 `WM_WINDOWPOSCHANGED` 창 드래그·종료 추적 4항목) 및 Part J (`shellext.dll`/`gdiplus.dll` 전이 로드 데드락 회귀 1항목) 추가 — 총 **177항목**.

### 20.3 검증 결과
- **빌드 & 패키징**: x64 + x86 Release 0 경고 0 에러 빌드 및 `v1.4.10-preview` ZIP 패키징 완료.
- **자동화 테스트**: x64 및 x86 모두 **177 PASSED, 0 FAILED** (SEH 폴트 0건).
- **실환경 재현 검증**: `shellext.dll` 전이 로드 단독 재현 **10/10 즉시 통과**, 실제 Windows 11 `conhost.exe` 라이브 드래그 이동 테스트 오차 **0px (`LIVE_CONHOST_DRAG_PASS`)**.

---

## 21. v1.4.11 실험적 버전 전환·분리형 진단 로깅·고도화 검사 창·배포 페이지 리뉴얼 및 `SystemSettings.exe` 크래시 해결 (`2026-12-12`)

### 21.1 배경 및 `SystemSettings.exe` 크래시 근본 원인 분석
1. **호환성 개선을 위한 실험적 버전 체계 및 구조화 진단 필요성**:
   - 다양한 Windows 11 프로그램에서 발생하는 간헐적 실행 실패·렌더링 이상 원인을 신속히 추적·해결할 수 있도록, 프리 릴리스 표기를 **실험적 버전(Experimental Version)**으로 전환하고 암묵적 동의 기반 사용자 약관 및 AI·개발자 친화적 JSONL 진단 로깅/실시간 알림 체계를 구축했습니다.
2. **`SystemSettings.exe` 실행 시 `0x0000000000000000` 메모리 읽기 불가(`0xC0000005`) 크래시**:
   - Windows Error Reporting(`Report.wer`) 및 `SystemSettings.DataModel.dll` 디스어셈블리 분석 결과, 오류 위치는 `SystemSettings.DataModel.dll+0x10144`였습니다.
   - `settingsenvironmentdatabaseserver.cpp`는 먼저 `LoadLibraryExW(L"SettingsEnvironment.dll", nullptr, 0x4000)`을 호출한 뒤 `GetLastError()`가 `ERROR_MOD_NOT_FOUND(126)` (`HRESULT 0x8007007E`)인지 검사하고, 해당 에러일 때만 `shell32.dll` 서수 `0x394` 폴백을 호출해 `[rbx+0x58]` 포인터를 초기화합니다.
   - 그런데 `saeot_hook64.dll`의 `Hook_LoadLibraryExW` 종료부에서 호출한 `AdjustLoadLibraryDepth(-1)` → `ReadHookTlsBits()` 내부의 Win32 `TlsGetValue()`가 성공 시마다 호출 스레드의 `TEB->LastErrorValue`를 무조건 `0`(`ERROR_SUCCESS`)으로 덮어썼습니다. 그 결과 `LoadLibraryExW` 실패 후 `GetLastError()`가 `0`으로 변질되어 `shell32.dll` 폴백이 건너뛰어졌고, 직후 `[rbx+0x58]`의 `NULL` 포인터를 역참조하며 크래시가 발생했습니다.

### 21.2 수정 및 구현 내역
- **실험적 버전 용어 전환 및 사용자 약관 (`lang/ko.lang`, `lang/en.lang`, `src/common/saeot_i18n.cpp`, `src/cli/main.cpp`, `src/tray/main.cpp`, `scripts/install.ps1`, `.github/workflows/build-release.yml`, `README.md`)**:
  - 전 UI·CLI·설치 스크립트·릴리스 워크플로의 프리 릴리스 표기를 **실험적 버전 (`Experimental Version`)**으로 통일했습니다.
  - 필수 제외 대상을 제외한 모든 프로그램의 안정 동작 목표, 로컬 진단 로깅(외부 자동 전송 없음), 실험적 버전 사용 시 암묵적 동의를 명시한 사용자 약관을 작성해 `saeot_cli terms` 및 설정 창 **[사용자 약관...]**에 노출했습니다.
- **분리형 구조화 JSONL 진단 로깅 & 쉬운 오류 코드 해설 (`src/common/saeot_diag.h/.cpp`, `src/common/saeot_shared.h/.cpp`, `src/hook/*`, `src/service/*`, `src/cli/main.cpp`)**:
  - 전체 렌더링 시도 이벤트는 `%ProgramData%\saeot\logs\saeot_diag.jsonl`에, 경고·오류·예외(WARN/ERROR/FAULT)는 **별도 파일 `%ProgramData%\saeot\logs\saeot_errors.jsonl`**에 분리 기록하도록 구현했습니다(샌드박스/권한 제한 프로세스는 `%LOCALAPPDATA%\saeot\logs\` 자동 폴백, 핫패스 중복 제거 포함).
  - 공유 메모리 IPC를 `SaeotSharedControl` v2(`Global\SaeotSharedControl_v2`)로 확장해 진단 실패 발생 시 설정 창 배너와 트레이 알림이 실시간으로 감지·표시하도록 연동했습니다.
  - `ExplainDiagFailureForUser()`를 구현해 Win32 에러 코드(`5`, `8`, `87`, `126`, `299`, `1455` 등), DirectWrite/COM `HRESULT`(`0x80070005`, `0x88985000`~`0x8898500A` 등), SEH 예외(`0xC0000005`, `0xC00000FD` 등) 및 `saeot` 내부 이벤트를 한국어·영어 일반 사용자 친화적 문장으로 자동 해설하도록 추가했습니다(`saeot_cli logs [clear]` 지원).
- **설정 창 전용 EBDT 미러 상태 & 진단 로그 검사 창 고도화 (`src/tray/main.cpp`)**:
  - 기존 단순 `MessageBoxW` 팝업을 대체해 Windows 11 스타일의 전용 커스텀 Win32 모달 창 2종을 구현했습니다:
    1. **폰트별 EBDT 미러 상태 창 (`ShowEbdtMirrorStatusDialog`)**: 상단 KPI 요약 카드, `ListView`(`LVS_REPORT`) 폰트별 미러 상태·원본/미러 경로 테이블, 상태 필터(`전체`/`준비됨`/`문제 있음`), 원클릭 미러 갱신·캐시 폴더 열기·리포트 복사 기능 제공.
    2. **호환성 진단 로그 검사 창 (`ShowDiagLogDialog`)**: 상단 상태 배너·심각도 필터(`전체`/`치명적`/`오류`/`경고`), `ListView` 목록 + 하단 **오류 코드 쉬운 해설 카드**(오류 코드 의미·발생 원인·권장 조치·원본 JSON/기술 세부 정보), 로그 폴더 열기·초기화·복사 기능 제공.
- **배포 페이지(`docs-site/`) 간결화 및 에디토리얼 디자인 리뉴얼 (`docs-site/index.html`, `docs-site/styles.css`, `docs-site/app.js`)**:
  - 장황한 섹션과 과장된 AI 템플릿 스타일(네온 글로우·장식적 배지 남발)을 걷어내고, 오프화이트 페이퍼 톤·고대비 타이포그래피·정제된 표와 여백 중심의 문서형 에디토리얼 레이아웃으로 재설계했으며, 실험적 버전 안내·진단 로깅·사용자 약관 핵심 사항을 명확히 배치했습니다.
- **`SystemSettings.exe` 크래시 근본 해결 — 전역 `LastErrorGuard` (`src/hook/hook_state.h/.cpp`, `src/hook/dllmain.cpp`, `src/hook/titlebar_hook.cpp`, `src/hook/process_hook.cpp`)**:
  - `ReadHookTlsBits()`/`WriteHookTlsBits()` 내부 및 `Hook_LoadLibraryExW`, `OnLdrDllNotification`, `titlebar_hook`, `process_hook`에 RAII `LastErrorGuard`(`GetLastError()`/`SetLastError()`)를 적용해, `TlsGetValue()` 또는 훅 내부 보조 API 호출이 호출 스레드의 Win32 `LastError` 값을 절대 변조하지 않도록 원천 차단했습니다.
- **회귀 및 기능 자동화 테스트 확대 (`tests/saeot_tests.cpp`)**:
  - Part J에 `Hook_LoadLibraryExW`의 미존재 DLL(`SettingsEnvironment.dll` 시나리오) `ERROR_MOD_NOT_FOUND(126)` 보존 및 임의 `SetLastError()` 값 유지 회귀 테스트 2항목을 추가하고, `[Test 12]`에 분리형 `saeot_errors.jsonl` 로깅·중복 제거·실시간 IPC 알림·한/영 오류 코드 해설·실험적 버전 사용자 약관 검증 16항목을 추가 — 총 **195항목**.

### 21.3 검증 결과
- **빌드**: x64 + x86 Release 0 경고 0 에러 빌드 완료 (`v1.4.11-experimental`).
- **자동화 테스트 (`dist\saeot_tests.exe` & `dist\x86\saeot_tests.exe`)**: x64 및 x86 모두 **195 PASSED, 0 FAILED** (신규 `[Test 12]` 16/16 및 Part J `LastError` 회귀 2/2 포함 전 항목 통과, SEH 폴트 0건).

---

## 22. v1.4.12 진단 오류 로그(`saeot_errors.jsonl`) 25건 전량 해결: 커널 샌드박스 정책 감지·단명 CUI/종료 레이스 차단·핫스왑 ACL 유지 (`2026-12-12`)

### 22.1 실환경 `saeot_errors.jsonl` 근본 원인 분석
1. **단명 CUI 도구(`vswhere.exe`) 오주입 및 종료 레이스 (`17건`)**:
   - `OnDesktopWindowEvent`가 `EVENT_OBJECT_CREATE`를 수신할 때 비가시 COM/ole32 메시지 창(`OleMainThreadWndClass`)을 생성한 CUI CLI 도구(`vswhere.exe`)를 필터링하지 않고 `saeot_helper32.exe` 주입을 시도했습니다.
   - 10ms 내에 정상 종료된 프로세스에 `VirtualAllocEx`/`CreateRemoteThread`가 `ERROR_ACCESS_DENIED(5)`를 반환하고, `helper32` 종료 코드 `2`가 Win32 오류 코드(`ERROR_FILE_NOT_FOUND`)로 오기록되었습니다.
2. **Firefox 콘텐츠 프로세스 커널 샌드박스(`IL=0x0` Untrusted + `Win32kLockdown`) 미감지 (`5건`)**:
   - Firefox 콘텐츠 프로세스는 `ProcessSignaturePolicy == 0`(비-CIG)이지만 `USER_LOCKDOWN` 제한 토큰(`SECURITY_MANDATORY_UNTRUSTED_RID`, `NULL SID`)과 `DisallowWin32kSystemCalls = 1`이 적용되어 OS 커널이 디스크 DLL 로드 및 `user32/gdi32` 초기화를 원천 차단합니다(실제 렌더링은 이미 훅이 적용된 부모 브라우저 및 WebRender GPU 프로세스에서 수행).
3. **Chromium/Electron/Edge `LowerToken()` CIG 활성화 레이스 (`3건`)**:
   - `Antigravity.exe`/`msedge.exe` 렌더러가 `HasCodeIntegrityGuard` 사전 검사 직후 `LowerToken()`으로 `MicrosoftSignedOnly(Sig=0x5)`·`IL=0x0`을 활성화하면서 `LoadLibraryW`가 `NULL`을 반환했으나, 사후 재검사 없이 오류로 기록되었습니다.
4. **핫스왑 시 `saeot_hook64.dll` AppContainer ACL 유실 및 동일 밀리초 로그 정렬 버그**:
   - `scripts\build.ps1` 핫스왑 복사 시 새 `saeot_hook64.dll`에 `ALL APPLICATION PACKAGES`/`ALL RESTRICTED APPLICATION PACKAGES` RX 권한이 유지되지 않았고, `ReadRecentDiagFailures()`에서 동일 밀리초(`ts` 일치) 오류 2건이 최신순이 아닌 구순으로 유지되는 엣지 케이스가 있었습니다.

### 22.2 수정 내역
- **일반화 커널 샌드박스 정책 분류기 (`src/common/saeot_process_probe.h/.cpp`, `src/cli/main.cpp`)**:
  - `QueryProcessKernelSandboxBlock()`을 추가해 `CodeIntegrity`(`MicrosoftSignedOnly`/`StoreSignedOnly`), `Win32kLockdown`(`DisallowWin32kSystemCalls`), `UntrustedToken`(`SECURITY_MANDATORY_UNTRUSTED_RID`)을 앱 이름 하드코딩 없이 커널 수준에서 일괄 감지하도록 구현했습니다(일반 UWP AppContainer·Firefox WebRender GPU는 정상 허용).
  - `saeot_cli diagnose`에 `SANDBOX (Lock)` 상태를 구분 표시하도록 보강했습니다.
- **비가시 CUI 창 필터링·프로세스 종료 레이스 및 `LowerToken()` 사후 재검사 (`src/service/main.cpp`, `src/service/injector.h/.cpp`, `src/service/helper32_main.cpp`)**:
  - `OnDesktopWindowEvent`에서 비가시 `EVENT_OBJECT_CREATE`는 `ShouldInjectWindowEventPid()`로 GUI/폰트 프레임워크 프로세스만 통과시켜 단명 CUI CLI 도구 오주입을 원천 차단했습니다.
  - 구조화 결과 `InjectOutcome`(`Succeeded`/`Failed`/`TargetExited`/`SandboxProtected`/`LoaderLockTimeout`) 및 `saeot_helper32` 전용 종료 코드(`0`/`10`/`11`/`12`/`2`)를 도입하고, 인젝션 전후로 대상 종료(`STILL_ACTIVE`/`WAIT_OBJECT_0`) 및 커널 샌드박스 전환(`LowerToken()` 레이스)을 재검사해 정상 생명주기 이벤트를 오류로 오기록하지 않도록 개선했습니다.
- **핫스왑 ACL 자동 보존 및 동일 밀리초 진단 로그 최신순 보장 (`scripts/build.ps1`, `src/service/injector.cpp`, `src/common/saeot_diag.cpp`)**:
  - `scripts\build.ps1`의 `Copy-ArtifactSafe`가 `saeot_hook*.dll` 복사 직후 `*S-1-15-2-1:(RX)`·`*S-1-15-2-2:(RX)` ACL을 자동 부여하며, `InjectDllSameArch`에서도 `LoadLibraryW == NULL` 시 ACL 자가 복구를 수행합니다.
  - `ReadRecentDiagFailures()`에 역순 선행 정렬(`std::reverse` 후 `std::stable_sort`)을 적용해 동일 밀리초 내 오류도 항상 최신순으로 정렬되도록 수정했습니다.
- **자동화 테스트 확대 (`tests/saeot_tests.cpp`)**:
  - `QueryProcessKernelSandboxBlock()` 및 `KernelSandboxBlockReasonName()` 검증 2항목 추가 — 총 **197항목**.

### 22.3 검증 결과
- **빌드 & 테스트**: x64 + x86 Release 0 경고 0 에러 빌드, x64·x86 모두 **197 PASSED, 0 FAILED** (SEH 폴트 0건).
- **실환경 스모크 검증**: `saeot_hook64.dll` AppContainer/LPAC ACL 부여 확인, `saeot_cli diagnose firefox`에서 부모·GPU `HOOKED` / 콘텐츠 프로세스 `SANDBOX (Lock)` 정확 분류, 종료 PID 대상 `saeot_helper32.exe` 종료 코드 `10 (TargetExited)` 및 `saeot_errors.jsonl` 오류 0건 확인.

---

## 23. v1.4.13 `.NET AnyCPU` 조기 APC 아키텍처 불일치 해결·한국어 **`옷`** 아이콘 적용 및 멀티 페이지 배포 사이트 개편 (`2026-12-12`)

### 23.1 변경 및 수정 내역
- **`.NET AnyCPU` 교차 아키텍처 조기 APC 오류(`apc_queue_failed`, `win32: 6`) 해결 (`src/hook/process_hook.cpp`)**:
  - `Visual Studio Installer\setup.exe`처럼 디스크 PE32(`0x14C`) 헤더를 가진 `.NET AnyCPU` 바이너리는 실행 시 Windows 커널이 네이티브 64비트(`x64`)로 승격 생성합니다. 32비트 부모(`saeot_hook32.dll`)가 정적 PE 헤더만 보고 교차 `QueueUserAPC`를 시도해 `ERROR_INVALID_HANDLE(6)`이 발생하던 문제를 `IsSameRuntimeArchAsCurrentProcess()`(`IsWow64Process2` 런타임 대조, 암시적 TLS 미사용) 추가로 근본 해결하고, 교차 아키텍처 자식은 `saeot_svc`에 안전 위임(`INFO` `early_apc_skipped_arch_mismatch`)하도록 개선했습니다.
  - 조기 APC 사전 검사도 `QueryProcessKernelSandboxBlock()`으로 통일해 CIG뿐 아니라 `Win32kLockdown`·`UntrustedLockdown` 자식도 사전 제외하도록 보강했습니다.
- **새옷 브랜드 아이콘 문자 `A` → 한국어 `옷` 교체 (`src/tray/main.cpp`, `docs-site/*`, `docs/05-build-and-deployment.md`)**:
  - `CreateStatusBadgeIcon()`이 `Malgun Gothic Bold`의 안티앨리어싱 **`옷` (`U+C637`)** 글리프(`GGO_GRAY8_BITMAP` + 16×16 트레이 축소 광학 보정 및 정중앙 정렬, 기하학적 폴백 포함)를 렌더링하도록 개편했습니다.
  - `docs-site/` 전체 5개 페이지 상단 배지와 신규 SVG 파비콘(`docs-site/assets/favicon.svg`)을 모두 **`옷`** 에메랄드 배지로 통일했습니다.
- **GitHub Pages (`docs-site/`) 5페이지 멀티 페이지 및 트렌디 UI 개편 (`docs-site/index.html`, `features.html`, `download.html`, `diagnostics.html`, `terms.html`, `styles.css`, `app.js`)**:
  - 단일 장문 대신 **홈 · 기능/미리보기 · 다운로드/빌드 · 호환성/진단 · 사용자 약관** 5개 전용 페이지로 분리하고, 에메랄드 글래스모피즘 내비게이션·벤토 카드·1:1 라이트박스·원클릭 CLI 복사·`localStorage` 기반 다크/라이트 및 한/영 전 페이지 상태 유지를 구현했습니다.

### 23.2 검증 결과
- **빌드 & 테스트**: x64 + x86 Release 0 경고 0 에러 빌드, x64·x86 모두 **197 PASSED, 0 FAILED** (SEH 폴트 0건).
- **웹 UI 검증**: 5개 페이지 한/영 i18n 키 누락 0건, 내부 링크·이미지 누락 0건, `1280×860` 브라우저 라이트/다크·언어 전환·오버플로 0건·JS 콘솔 오류 0건 확인.

---

## 24. v1.4.14 `SQL Server Profiler` / `ChooseFont` 깨짐 해결 · `SYMBOL_CHARSET` 및 다국어(`GB2312` 등) 제로카피 폴백 구현 · 문서 전면 시각화 개편 (`2026-12-12`)

### 24.1 핵심 원인 및 수정 요약

| 대상 문제 | 근본 원인 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **`SQL Server Profiler` / `ChooseFont` 글자 깨짐 (`] _ ~ ¶ ® ¤`, `o ¤ «`)** | Windows Uniscribe `ScriptTextOut`이 `Batang`/`Dotum`/`Gulim` 및 `eScript==0` 구간에 `psa->fNoGlyphIndex = 1`과 **원본 UTF-16 코드포인트**를 전달했으나, `Hook_ScriptTextOut`이 무조건 `ETO_GLYPH_INDEX`를 강제함 | `psa->fNoGlyphIndex != 0` 시 `ETO_GLYPH_INDEX` 해제 + `ResolveGdiFont` `GetTextFaceW` 실제 물리 폰트명 반영 + `Dispatch_ExtTextOutA` DBCS `lpDx` 가드 (`src/hook/gdi_hook.cpp`) |
| **`Script: Symbol` (`Webdings`/`Wingdings`/`Symbol`/`Marlett`) 새옷 미적용** | 구 `.notdef` 이슈 방어용 `SYMBOL_CHARSET` 우회가 남아 있어 1비트 거친 네이티브 GDI로 렌더링됨 | GDI·GDI+ `SYMBOL_CHARSET` 우회 해제, `FT_ENCODING_MS_SYMBOL`(`0xF000+cp`) + `GetGlyphIndicesW` 폴백 적용, 심볼 구간 이모지/CJK 치환 차단 (`src/hook/gdi_hook.cpp`, `src/hook/d2d_gdiplus_hook.cpp`) |
| **`Script: Chinese GB2312` (`SimSun-ExtG` 등) 새옷 미적용** | `SimSun-ExtG`는 Plane 3 전용으로 BMP 간체(`微软中文软件`)가 없고, 단일 CJK 폴백(`malgun.ttf`)에도 `软`이 없어 네이티브 GDI로 폴백됨 | `ResolveSystemFallbackGlyph()` 8슬롯 지연 제로카피(`MapViewOfFile`) 폴백 캐스케이드 구현 — `GB2312`→`msyh.ttc`/`simsun.ttc`, `Big5`→`msjh.ttc`, `Shift-JIS`→`YuGothR.ttc`, `Thai`→`LeelawUI.ttf`, `Arabic/Hebrew/Greek/Cyrillic`→`segoeui.ttf`/`Nirmala.ttf` (`src/engine/macos_freetype_engine.h/.cpp`, `src/hook/gdi_hook.cpp`) |
| **문서 가독성 개편** | 장문 서술 위주 문서를 구조화 다이어그램 중심으로 개선 요청 | `README.md` 및 `docs/01`~`07` 전체를 테이블 + Mermaid 동작 흐름도(`flowchart`/`sequenceDiagram`) 중심으로 전면 개편 |

### 24.2 검증 결과 (`tests/saeot_tests.cpp`)

| 검증 항목 | 결과 |
|---|---|
| `Uniscribe ScriptTextOut(psa->fNoGlyphIndex=1)` (`Batang` `Regular` 픽셀 100% 일치) | **PASS** (x64 & x86) |
| `GDI SYMBOL_CHARSET (Marlett)` (실제 화살표 실루엣 검증, `.notdef` 0건) | **PASS** (x64 & x86) |
| `GDI SYMBOL_CHARSET (Webdings)` (부드러운 그레이스케일 · 색 번짐 0) | **PASS** (x64 & x86) |
| `GDI GB2312_CHARSET (SimSun-ExtG -> YaHei/SimSun 폴백)` (`微软中文软件` 부드러운 렌더링) | **PASS** (x64 & x86) |
| **전체 자동화 검증 스위트** | **x64 200/200 PASS · x86 200/200 PASS** (SEH 폴트 0건) |

---

## 25. v1.4.15 타이틀바 Smart 1:1 Lockstep + Targeted DWM Handoff · 제품형 트레이 알림 및 문구 정비 · 설정/트레이 자체 렌더링(`ApplyToTray`) · 테스트 스위트 경량화 (`2026-12-12`)

### 25.1 핵심 변경 요약

| 영역 | 문제 / 요구사항 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **레거시 타이틀바 Smart 1:1 Lockstep + Targeted DWM Handoff** | 화면 분할 도우미(Snap Layouts)·최대화·최소화·화면 회전·`conhost.exe`에서 타이틀바 오버레이 스케일/위치가 어긋나거나 일반 드래그 시 컬러 이모지가 사라짐 *(또한 `DWMWA_ALLOW_NCPAINT`는 Win11 8px 굵은 테두리·`conhost` 상단 색 번짐 유발)* | `WTNCA_NODRAWCAPTION` + 클릭-투과 오버레이 유지로 Win11 1px 테두리·`conhost` 보존. 일반 1:1 드래그는 `WH_CALLWNDPROC(WM_WINDOWPOSCHANGING)` 동기 이동으로 0px 지연·컬러 이모지 상시 유지, 실제 독립 DWM 변환(상단 Snap Bar `24dp`/`200dp` 히스테리시스·가장자리 스냅·최대화·회전·`Win+Tab`)에서만 즉시 네이티브 DWM으로 인계 후 정착 시 복원 (`src/hook/titlebar_hook.h/.cpp`) |
| **완성 제품형 트레이 아이덴티티 & 알림** | Windows 11 토스트 알림에 `saeot_tray.exe` 파일명과 기본 느낌표 아이콘이 노출됨 | 다중 해상도(`16~256px`) 에메랄드 `옷` 브랜드 아이콘(`src/tray/saeot.ico`), UTF-8 `VERSIONINFO`(`FileDescription="새옷 (saeot)"`) 리소스(`src/tray/saeot_tray.rc`, `src/service/saeot_svc.rc`), 명시적 `AppUserModelID("saeot.Desktop")` + `HKCU` 등록 및 48×48 브랜드 대형 알림 아이콘(`NIIF_USER \| NIIF_LARGE_ICON`) 적용 (`CMakeLists.txt`, `src/tray/main.cpp`) |
| **트레이 메뉴·알림 문구 부조화 전면 정비** | `새옷 완전히 끄기` 선택 시 `"긴급 복구 완료 · 트레이에서 언제든 다시 켤 수 있습니다"` 같은 모순 문구 노출 및 종료 시 유령 트레이 아이콘 잔류 | `TriggerInstantRevertToNative(kPause \| kEmergency \| kStopAll)` 3모드 분리 — 완전 종료 시 `완전 종료됨` 안내 + `DestroyWindow(hwnd)` 정상 정리, 트레이만 닫기 시 엔진 유지 안내, 활성화 시 `IsServiceRunning()` 실제 확인, 한/영 툴팁·메뉴·배너 전수 일치화 (`src/tray/main.cpp`, `src/common/saeot_i18n.cpp`) |
| **설정 창·트레이 자체 폰트 렌더링 옵션 (`ApplyToTray`)** | 새옷 환경설정 패널과 트레이 메뉴에도 새옷 폰트 렌더러를 적용할 수 있는 옵션 요청 | `[General] ApplyToTray=1`(기본 ON) 영구 설정 추가(공유 메모리 ABI 무변경), `saeot_hook`에 프로세스 로컬 실시간 토글 `SaeotSetProcessEnabled(BOOL)`(x86 undecorated alias 포함) 추가, `saeot_tray.exe`가 동일 아키텍처 훅 DLL을 직접 로드(`InstallProcessHooks` 스킵)해 설정 창 체크박스에서 재시작 없이 즉시 온/오프 (`src/common/saeot_config.h/.cpp`, `src/hook/hook_state.h/.cpp`, `src/hook/dllmain.cpp`, `src/hook/titlebar_hook.cpp`, `src/tray/main.cpp`) |
| **자동화 테스트 스위트 경량화** | 207개에 달하는 중복·과잉 체크와 불필요한 BMP 덤프 정리 요청 | 중복 체크·EBDT 루프 반복 출력·`comparison_macos_vs_native.bmp`/`legacy_win32_emoji_proof.bmp` 생성을 제거해 **2,844줄 → ~700줄(50개 핵심 기능·회귀 검증 항목)**으로 재구성 (`tests/saeot_tests.cpp`) |

### 25.2 검증 결과 (`tests/saeot_tests.cpp`)

| 항목 | 결과 |
|---|---|
| **Release 빌드 (`x64` · `x86` · `ARM64` CI)** | 0 경고 · 0 에러 (`/MT` 정적 링크, `sizeof(SaeotSharedControl)==752` ABI 유지) |
| **핵심 자동화 검증 스위트 (`saeot_tests.exe`)** | **x64 50~51/50~51 PASS · x86 50~51/50~51 PASS** (SEH 폴트 0건, 커서 스냅 경계 외 전 항목 통과) |
| **실시간 마우스 드래그 · Snap Bar · 트레이 알림 실측** | 일반 드래그 0px 지연 컬러 이모지 유지, 상단 Snap Bar 즉시 DWM 인계/복원, `새옷 (saeot)` 브랜드 토스트, 설정 창 실시간 `ApplyToTray` 토글 확인 |

---

## 26. v1.4.16 관리자 시스템 설치 패키지 (`saeot_setup.exe`) · 조용한 설치 약관 자동 동의 표시 · 설정 창 정상 설치 경로 검증 · 문서/웹사이트 실행 안내 정비 (`2026-12-12`)

### 26.1 핵심 변경 요약

| 영역 | 요구사항 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **관리자 시스템 설치 패키지 (`saeot_setup.exe`)** | 배포 과정에 관리자 권한 설치 패키징 추가, 기본 경로 + 사용자 지정 경로 및 조용한 설치 지원 | UAC `requireAdministrator` 매니페스트·Per-Monitor DPI v2·Windows 네이티브 `cabinet.dll` LZMS 자체 압축 해제 페이로드(`RCDATA #101`) 기반 네이티브 C++ 설치 프로그램 구현. 기본 설치 경로 `C:\Program Files\saeot` + 폴더 찾아보기/직접 입력(`/DIR="..."`), AppContainer/LPAC 및 `%ProgramData%\saeot` ACL, `HKLM\SOFTWARE\saeot`·`Uninstall\saeot`·`App Paths`·Machine `PATH`·시작 메뉴 등록 및 `saeot_cli install`/`uninstall` 연동 (`src/setup/main.cpp`, `src/setup/saeot_setup.rc`, `src/setup/saeot_setup.manifest`, `CMakeLists.txt`, `scripts/build.ps1`, `.github/workflows/build-release.yml`) |
| **실험적 버전 약관 동의 페이지 & 조용한 설치 표시** | 설치 시 실험적 버전 약관 동의 페이지 표시, 조용한 설치 시에도 자동 동의하되 약관 내용을 화면에 표시 | 대화형 마법사 1단계에 전문 스크롤 약관 및 필수 동의 체크박스 제공. 조용한 설치(`/S`·`/SILENT`·`--silent`) 시에는 클릭 없이 자동 진행하되 약관 전문과 `"자동 동의되었습니다"` 배지가 담긴 비차단 창(및 콘솔 출력)을 표시 (`src/setup/main.cpp`) |
| **환경설정 패널 정상 설치 경로 실행 여부 표시** | 정상 설치 경로로 실행된 상태인지 환경설정 패널에서 확인 가능하도록 구현 | `QuerySaeotInstallStatus()` 추가(`HKLM\SOFTWARE\saeot\InstallDir` vs 현재 트레이·서비스 실행 경로 정규화 비교) → 설정 창 상단 상태 배너 3번째 줄에 `✓ 정상 설치 경로 실행 중` / `⚠ 비설치 경로 실행 중` / `○ 미설치(포터블/빌드) 경로` 실시간 표시 (`src/common/saeot_safety.h/.cpp`, `src/tray/main.cpp`, `src/cli/main.cpp`, `src/common/saeot_i18n.cpp`) |
| **문서 & GitHub Pages (`docs-site/`) 정리** | 빌드 과정을 제외한 실행 방식을 제거하고 `saeot_cli` 설치/제거 및 설치 패키지 안내만 유지 | `README.md`, `docs/01`·`04`·`05`, `docs-site/download.html`·`app.js`·`terms.html`에서 `install.ps1`/`uninstall.ps1`/`restore-native.ps1` 및 기타 CLI 실행 목록을 제거하고 **설치 패키지(`*-setup.exe`) · `saeot_cli install`/`uninstall` · 소스 빌드 과정** 중심으로 정비 |

### 26.2 검증 결과

| 항목 | 결과 |
|---|---|
| **설치 패키지 LZMS 페이로드 · UAC 매니페스트 검증** | `x64-setup.exe` (2.82 MB, 14파일 / 8.15 MB 압축), `x86-setup.exe` (2.06 MB, 13파일 / 6.55 MB 압축) 모두 `requireAdministrator` 및 LZMS 무결성 100% PASS |
| **핵심 자동화 검증 스위트 (`saeot_tests.exe`)** | **x64 51/51 PASS · x86 51/51 PASS** (SEH 폴트 0건, 공식 설치 경로 검증 테스트 포함) |

---

## 27. v1.4.17 타이틀바 원본 0px 정렬 · 무지연 모드 전환 · 설정 창 버전 배지 · 전체 추적 로그 기본 비활성화 옵션 (`2026-12-12`)

### 27.1 핵심 변경 요약

| 영역 | 요구사항 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **레거시 타이틀바 원본 1:1 0px 정렬** | 컬러 이모지 렌더링 중 제목 텍스트가 앱 아이콘에서 멀어져 보이는 어색함 제거 | Windows 11 순정 DWM 타이틀바 좌표를 Normal/Maximized 및 Icon/NoIcon 4가지 조합별 실측 후 `ComputeCaptionTextRect()`에 `IsZoomed(hwnd)` 분기(Normal+Icon `extRc.left+30dp`, Maximized+Icon `extRc.left+23dp`) 및 수직 베이스라인 정밀 보정 반영 (`src/hook/titlebar_hook.cpp`) |
| **타이틀바 모드 전환 인위적 딜레이 제거** | 컬러 이모지 모드 ↔ 순정 DWM 모드 전환을 최대한 빠르게 수행 | 고정 `300ms` 안정화 대기 및 `150ms` 워치독을 `16ms`(1프레임) 폴링 / `50ms` 워치독으로 단축하고, 상단 Snap Bar에서 아래로 드래그 복귀 시 `kMsgOverlaySync` 즉시 포스트(`0ms` 인위적 지연) (`src/hook/titlebar_hook.cpp`) |
| **환경설정 패널 버전 배지 표시** | 환경설정 패널 한켠에 현재 새옷 버전이 보이도록 표시 | 설정 창 상단 상태 배너 우측 상단에 `v1.4.17 · 실험적 버전` 라운드 필 배지 렌더링 추가 (`src/tray/main.cpp`, `src/common/saeot_i18n.cpp`) |
| **전체 추적 로그 기본 OFF & 설정 옵션화** | 렌더링·주입 시도 전체 기록(`saeot_diag.jsonl`)을 기본 비활성화하고 오류 전용 로그(`saeot_errors.jsonl`)만 기본 활성화된 상태로 환경설정 옵션 제공 | `SaeotSharedControl::enableTraceLog`(오프셋 `752`, 기존 v2 오프셋 100% 보존) + `[General] EnableTraceLog=0`(기본 OFF) 영구 설정 + `LogDiagEvent()` 즉시 단락(Attempt/Info만 스킵, Warn/Error/Fault는 항상 `saeot_errors.jsonl` 기록) + 설정 창 실시간 체크박스(`kCtrlTraceLogChk`) 추가 (`src/common/saeot_shared.h`, `src/common/saeot_config.h/.cpp`, `src/common/saeot_diag.cpp`, `src/service/main.cpp`, `src/tray/main.cpp`, `src/common/saeot_i18n.cpp`) |

### 27.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 관리자 설치 패키지 (`x64` · `x86` · `ARM64` CI)** | 0 경고 · 0 에러 (`/MT` 정적 링크, `sizeof(SaeotSharedControl)==760` 전방 호환 유지) |
| **핵심 자동화 검증 스위트 (`saeot_tests.exe`)** | **x64 52/52 PASS · x86 52/52 PASS** (`EnableTraceLog` 기본 OFF / 오류 전용 항상 ON / 타이틀바 Normal·Max 0px 정렬 검증 포함) |

---

## 28. v1.4.18 커널 안티치트/EDR 핸들 권한 박탈(`ObRegisterCallbacks`)·PPL 일반 감지 & OS 애니메이션 연동 레거시 타이틀바 전환 (`2026-12-12`)

### 28.1 핵심 변경 요약

| 영역 | 요구사항 / 문제 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **커널 안티치트/EDR 핸들 보호 & PPL 사전 일반 감지** | Riot Vanguard(`vgm.exe`) 및 Vanguard 커널 드라이버(`vgk.sys` `ObRegisterCallbacks`) 보호 게임(`valorant.exe`, `valorant-win64-shipping.exe`, `epicwebhelper.exe`)에서 `VirtualAllocEx` `Win32 5` 및 5회 재시도 오류(`inject_retries_exhausted`) 반복 발생 | `HasHandleAccessRights()`(`NtQueryObject(ObjectBasicInformation)`)로 열린 핸들의 실제 `GrantedAccess`를 `VirtualAllocEx` 전에 사전 검사해 커널 핸들 권한 박탈 프로세스를 게임 이름 하드코딩 없이 일반 감지 + `NtQueryInformationProcess(ProcessProtectionInformation)` PPL 감지 추가 → 0회 재시도·`saeot_errors.jsonl` 미기록(`Info` 1회)으로 즉시 안전 정착. `vgm.exe`, `easyanticheat_eos.exe`, `start_protected_game.exe`, `beclient*`, `faceit*`, `gamemon*`, `xhunter1.exe`, `saeot_setup.exe` 필수 제외 추가 (`src/common/saeot_process_probe.h/.cpp`, `src/common/saeot_config.cpp`, `src/service/injector.cpp`, `src/hook/process_hook.cpp`) |
| **OS 창 애니메이션 연동 레거시 타이틀바 전환 타이밍** | 최대화·최소화 애니메이션이 켜진 경우에만 애니메이션 재생 시간만큼 원본 타이틀→컬러 이모지 전환을 늦추고, 애니메이션이 꺼져 있으면 즉시 전환 | `IsWindowMinMaxAnimationEnabled()`(`SPI_GETANIMATION::iMinAnimate` & `SPI_GETCLIENTAREAANIMATION` 실시간 조회) 및 `HandoffSettleMode`(`None` / `QuickFrame 16ms` / `MinMaxAnimation`) 도입: 애니메이션 ON 시 Windows 11 창 애니메이션 재생 시간(`270ms`) 대기 후 전환(이중 타이머 리셋 방지), 애니메이션 OFF 시 `0ms` 동기 즉시 전환 (`src/hook/titlebar_hook.cpp`) |

### 28.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 관리자 설치 패키지 (`x64` · `x86` · `ARM64` CI)** | 0 경고 · 0 에러 (`/MT` 정적 링크, `saeot_hook` 함수 로컬 정적 TLS 0건 유지) |
| **핵심 자동화 검증 스위트 (`saeot_tests.exe`)** | **x64 52/52 PASS · x86 52/52 PASS** (`HasHandleAccessRights` 권한 박탈 핸들 vs 정상 핸들 검증, OS 애니메이션 활성/비활성 타이틀바 전환 타이밍 검증 포함) |

---

## 29. v1.4.19 `EARLY_APC` 안티탬퍼/샌드박스 차단 시 `saeot_svc` 안전 위임 (`2026-12-12`)

| 항목 | 내용 |
|---|---|
| **문제** | `Riot Client.exe`(Electron/Chromium 기반) 내부 안티탬퍼·샌드박스 훅이 `VirtualAllocEx`를 가로채 `LastError = 0`으로 `NULL`을 반환할 때 최선 노력 최적화인 `EARLY_APC`가 `saeot_errors.jsonl`에 `ERROR`(`apc_virtual_alloc_failed`)를 오탐 기록 |
| **해결** | `QueueEarlyApcLoadLibrary_Impl()`에서 `VirtualAllocEx`·`WriteProcessMemory`·`QueueUserAPC`가 차단되면 `ERROR` 대신 `DiagLevel::Info` (`early_apc_deferred_to_svc`)로만 기록하고 자식 스레드를 정상 재개해 후속 주입을 `saeot_svc`에 위임 (`src/hook/process_hook.cpp`, 실제 SEH 예외 `apc_seh_exception`은 `Fault` 유지) |
| **검증** | `x64` · `x86` Release 빌드 및 자동화 테스트 **52/52 PASS** (SEH 폴트 0건) |

---

## 30. v1.4.20 내장 업데이트 확인 · 원클릭 업그레이드 · 업그레이드 후 재시작 필요 프로세스 목록 (`2026-12-12`)

### 30.1 핵심 변경 요약

| 영역 | 요구사항 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **공유 업데이터 & 재시작 프로세스 추적 (`saeot_updater`)** | `saeot_cli`, 환경설정 패널, 트레이에서 새 버전 확인·업그레이드 및 재시작 필요 프로세스 목록 제공 | Windows 네이티브 `winhttp.dll` + `bcrypt.dll` 기반 별도 정적 라이브러리 `saeot_updater` 구현(`saeot_hook*.dll` 미링크로 훅 의존성 0 유지): GitHub Releases 최신 버전 SemVer 비교, 아키텍처별 `*-setup.exe` 다운로드 및 `SHA256SUMS.txt` SHA-256 무결성 검증, 업그레이드 전 `saeot_hook*.dll` 로드 프로세스 스냅샷(`PID + 생성 시각 + 아키텍처 + 창 제목`) 및 업그레이드 후 생존 프로세스 정밀 필터링 (`src/common/saeot_updater.h/.cpp`, `CMakeLists.txt`) |
| **CLI 업데이트 · 업그레이드** | `saeot_cli`에서 새 버전 조회·업그레이드·재시작 필요 프로세스 목록 출력 | `saeot_cli update`(최신 릴리스 확인) 및 `saeot_cli upgrade [-y\|--check-only]`(진행률 다운로드 → SHA-256 검증 → UAC `/UPGRADE-CLI` 실행 → 완료 후 재시작 필요 프로세스 표 출력) 추가 (`src/cli/main.cpp`) |
| **환경설정 패널 · 간결한 트레이 메뉴 · 재시작 목록 창** | 환경설정 패널·트레이에서 업데이트 확인·업그레이드 지원, 트레이 메뉴 폭 과대 방지, 업그레이드 후 재시작 필요 프로세스 창 표시 | 트레이 메뉴 문구 경량화 + `업데이트 확인...`/`업데이트 (vX.Y.Z)...` 추가, 설정 창 Row 4.75에 `업데이트 확인...` 버튼 배치, 비동기 `ShowUpdateCheckDialog` + `saeot_setup.exe /UPGRADE-UI` 완료 후 새 버전 `saeot_tray.exe` 시작 시 `ShowPostUpgradeRestartDialog`(ListView + 복사 + 새로고침) 자동 표시 (`src/tray/main.cpp`, `src/setup/main.cpp`, `src/common/saeot_i18n.cpp`) |

### 30.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 설치 패키지 (`x64` · `x86` · `ARM64` CI)** | 0 경고 · 0 에러 (`saeot_hook*.dll` WinHTTP/BCrypt 의존성 0 유지) |
| **핵심 자동화 검증 스위트 (`saeot_tests.exe`)** | **x64 55/55 PASS · x86 55/55 PASS** (Test 9: SemVer/GitHub JSON 파싱, BCrypt SHA-256 검증, `PendingUpgradeReport` 1회 소비 및 PID+생성시각 필터 검증 포함) |
| **실시간 `saeot_cli update` E2E 검증** | GitHub Releases HTTPS 실시간 조회 정상 동작 확인 |

---

## 31. v1.4.21 고속 드래그 Top Snap Bar 선제 핸드오프 · 실행(`Win+R`) 창 아이콘 정렬 · WMP 리사이즈 동기화 · 테스트 로그 보존 (`2026-12-13`)

### 31.1 핵심 변경 요약

| 영역 | 문제 / 요구사항 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **고속 상향 드래그 Top Snap Bar 선제 핸드오프** | 화면 최상단 분할 도구로 매우 빠르게 드래그 시 간헐적으로 컬러 이모지 타이틀이 엉뚱한 위치에 남는 레이스 컨디션 | `WH_GETMESSAGE` (`TitlebarGetMsgProc`, 드래그 중일 때만 활성·유휴 시 원자적 로드 1회)로 `user32!xxxMoveSize` 모달 루프의 모든 `WM_MOUSEMOVE`를 0지연 감시 + 상향 플릭 3프레임 선제 예측(`dy <= -12dp`), `36dp` 상단 존, `wp->y` 상단 접촉, 비클로킹 확장 `XamlExplorerHostIslandWindow` 직접 감지, Snap Bar 이탈(`260dp` + `220ms`/`48ms` 축소 해제 대기) 및 비동기 스냅 드롭 정착(`SnapDropAsync`) 적용 (`src/hook/titlebar_hook.cpp`) |
| **실행(`Win+R`) 창 아이콘·텍스트 겹침 해결** | `#32770` + `WS_EX_DLGMODALFRAME` 대화상자에서 인스턴스 아이콘(`WM_SETICON`) 위에 타이틀 텍스트가 겹침 | `ComputeCaptionTextRect()`에 `WM_GETICON(ICON_SMALL/ICON_BIG)` 검사 추가(`ICON_SMALL2` 제외) 및 `WM_SETICON` 메시지 추적 추가로 아이콘 존재 시 `30dp` 정렬 보장 (`src/hook/titlebar_hook.cpp`) |
| **Windows Media Player Legacy 리사이즈 동기화** | WMP Legacy 창 크기 변경 시 다른 창보다 타이틀바 텍스트가 유독 늦게 따라옴 | `HandleInteractiveDragStep()`(`WM_WINDOWPOSCHANGING`)에서 순수 이동뿐 아니라 좌측/상단 테두리 리사이즈 중에도 `overlayHwnd`를 즉시 동기 이동하고, 확장 리사이즈 중 여유 너비 시 불필요한 FreeType 재래스터화를 생략 (`src/hook/titlebar_hook.cpp`) |
| **테스트 실행 시 사용자 진단 로그 보존** | `saeot_tests.exe` Test 8의 `ClearDiagLogs()`가 실제 `saeot_errors.jsonl`을 삭제하던 문제 | `TestDiagnosticLogging()` 실행 전후로 기존 로그 파일과 IPC 알림 상태를 백업·복원하도록 수정 (`tests/saeot_tests.cpp`) |

### 31.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 설치 패키지 (`x64` · `x86` · `ARM64` CI)** | 0 경고 · 0 에러 |
| **핵심 자동화 검증 스위트 (`saeot_tests.exe`)** | **x64 56/56 PASS · x86 56/56 PASS** (`WS_EX_DLGMODALFRAME + WM_SETICON` `+21dp` 시프트 회귀 검증 포함) |

---

## 32. v1.4.22 레거시 타이틀바 단순 최대화 꿀렁임·깜빡임·1px 베이스라인 오차 완전 해결 (`2026-12-13`)

### 32.1 핵심 변경 요약

| 영역 | 문제 / 원인 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **DWM 최대화/복원 애니메이션 타이밍 정밀화** | Windows 11 실제 최대화/복원 DWM 애니메이션(`~303~312ms`, 안정화 `~325ms`)이 끝나기 전 `270ms`에 오버레이가 먼저 고정 좌표에 나타나 텍스트가 꿀렁이는 현상 | `kMinMaxAnimSettleMs`를 `330ms`로 보정(애니메이션 OFF 시 `0ms` 즉시 전환 유지)하고, `UpdateTitlebarForWindow()`의 실제 `isZoomOrRestore` 커밋 시점에 `forceResetTimer`로 타이머 기점을 정밀 동기화 (`src/hook/titlebar_hook.cpp`) |
| **전환 양끝 빈 타이틀바 깜빡임 제거** | 시작 시 `HideOverlayWindowNow` → `SetNativeCaptionHidden(false)`, 복귀 시 `SetNativeCaptionHidden(true)` → `ShowWindow` 순서로 인해 동기 `WM_NCPAINT` 구간에 1~2프레임 빈 타이틀바가 노출 | 진입 시 `SetNativeCaptionHidden(false)` → `HideOverlayWindowNow`, 복귀 시 `RenderOverlayBitmap` → `ShowWindow(SW_SHOWNOACTIVATE)` → `SetNativeCaptionHidden(true)` 순서로 전환해 빈 프레임 0건 달성 (`src/hook/titlebar_hook.cpp`) |
| **원본 DWM 수직 0px 베이스라인 일치 & `WM_GETICON` 단축** | `std::floor` 내림으로 Normal/Maximized 모두 원본보다 1px 위로 튀던 현상 및 일반 창에서 불필요한 `WM_GETICON` 동기 전송 | `baselineY`에 `std::round` 적용(원본 DWM과 수평 0px · 수직 0px 일치) 및 `WM_GETICON` 조회를 `WS_EX_DLGMODALFRAME` 창에 한정 (`src/hook/titlebar_hook.cpp`) |

### 32.2 검증 결과

| 항목 | 결과 |
|---|---|
| **프레임별 실측 검증 (`x64`/`x86`)** | 최대화·복원 전환 구간 빈 프레임 **0건**, 최대화 원본 DWM vs 새옷 오버레이 바운딩 박스 `(24, 6)-(93, 17)` **0px 오차** 확인 |
| **Release 빌드 & 핵심 자동화 스위트 (`saeot_tests.exe`)** | **x64 56/56 PASS · x86 56/56 PASS** (`GetTickCount64()` 기반 `200ms` 애니메이션 중 유지 / `480ms` 복귀 회귀 검증 포함) |

---

## 33. v1.4.23 환경설정 패널 · 서브 창 · 트레이 메뉴 Windows 11 시스템 다크모드 및 CLI/GUI 테마 옵션 (`2026-12-13`)

### 33.1 핵심 변경 요약

| 영역 | 요구사항 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **UI 테마 영속화 & Windows 11 시스템 다크모드 감지** | `시스템 설정에 따르기` / `light` / `dark` 옵션 저장 및 실시간 OS 테마 감지 | `SaeotGeneralSettings::uiTheme` (`[General] UiTheme=auto\|light\|dark`, 기본 `auto`), `NormalizeUiThemePreference()`, `IsSystemAppsDarkTheme()`(`AppsUseLightTheme`), `IsSystemTaskbarDarkTheme()`(`SystemUsesLightTheme`), `ResolveEffectiveUiDarkMode()` 추가 (`src/common/saeot_config.h/.cpp`) |
| **환경설정 패널 · 서브 창 · 트레이 메뉴 네이티브 다크모드** | 환경설정 패널과 트레이 메뉴가 시스템 다크모드에 대응하고 설정 창에서 즉시 전환 | `uxtheme.dll` `SetPreferredAppMode`(#135)·`FlushMenuThemes`(#136)·`AllowDarkModeForWindow`(#133)로 `TrackPopupMenu` 네이티브 다크/라이트 메뉴 지원, `DWMWA_USE_IMMERSIVE_DARK_MODE` + 다크/라이트 팔레트·시맨틱 배너 카드 + `DarkMode_CFD`/`DarkMode_Explorer`/`DarkMode_ItemsView` + `NM_CUSTOMDRAW` 체크박스·리스트뷰 헤더 텍스트 처리, `WM_SETTINGCHANGE(ImmersiveColorSet)` & `WM_SYNC_UI_THEME` 실시간 반영, 설정 창 **UI 테마** 콤보박스 추가 (`src/tray/main.cpp`) |
| **CLI `theme` 명령어 · `status` 출력 & 다국어** | CLI에서도 UI 테마(`auto`/`system`, `light`, `dark`) 설정·조회 가능 | `saeot_cli theme [auto\|system\|light\|dark]` 추가(INI 저장 + 실행 중인 `saeot_tray` 즉시 동기화) 및 `saeot_cli status`에 `UI 테마` 표시, 한국어/영어 i18n 키 추가 (`src/cli/main.cpp`, `src/common/saeot_i18n.cpp`) |

### 33.2 검증 결과

| 항목 | 결과 |
|---|---|
| **CLI & 시각 검증** | `saeot_cli theme` / `dark` / `light` / `auto` / 잘못된 인자 처리 검증 + Windows 11 다크 컨트롤(콤보박스·체크박스·슬라이더·리스트뷰 헤더·버튼) 화면 캡처 가독성 검증 완료 |
| **Release 빌드 & 핵심 자동화 스위트 (`saeot_tests.exe`)** | **x64 56/56 PASS · x86 56/56 PASS** (`UiTheme` INI 왕복, `NormalizeUiThemePreference`, `ResolveEffectiveUiDarkMode` 검증 포함) |

---

## 34. v1.4.24 6K(6144×3456)·175% 스케일 레거시 타이틀바 최대화 소실·상단 드래그·비-DPI-인식 창 보정 (`2026-12-13`)

### 34.1 핵심 변경 요약

| 영역 | 문제 / 원인 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **6K/8K 최대화 타이틀 텍스트 소실 해결** | `RenderOverlayBitmap()`의 4K(`w > 3840`) 상한 초과(`6K` 최대화 시 `w = 5746px`)로 조기 반환하면서 원본 DWM 캡션만 숨겨 타이틀 텍스트가 사라지던 문제 | 허용 상한을 `16384 × 256`(`ppem <= 64`, 8K/16K·500% DPI 대응)으로 확장하고 제목 폭 기반 경량 DIB 할당 적용, `RenderOverlayBitmap()`이 `bool`을 반환해 렌더링 실패 시 원본 캡션을 절대 숨기지 않도록 안전 가드 추가 (`src/hook/titlebar_hook.cpp`) |
| **175% HiDPI 상단 드래그 컬러 이모지 미출력 해결** | 175%(`168 DPI`)에서 `topEdgeZone = 36dp (63px)`, `releaseZone = 260dp (455px)` 및 느린 상단 접촉 시 `snapBarEngaged`가 과도하게 걸려 상단 이동 중 컬러 이모지가 사라지던 문제 | 고속 상향 플릭 3프레임 선제 예측(`36dp` 투영)은 유지하되 직접 진입을 `14dp`로 정밀화하고, Snap Bar 미확장 시 `48dp` 이탈 즉시 컬러 이모지로 복귀하며 드래그 중 최신 `GetDpiForWindow(hwnd)` 실시간 조회 (`src/hook/titlebar_hook.cpp`) |
| **175%+ 비-DPI-인식 창 `capBtnRc` 이중 축소 수정** | Windows 11이 비-DPI-인식 창에서 `DWMWA_CAPTION_BUTTON_BOUNDS` X좌표를 이미 논리 좌표로 반환하는데 `convW/extW`로 한 번 더 축소해 오버레이 너비가 절반 이하로 잘리던 문제 | `capBtnRc.right > winW + 16`일 때만 X좌표를 변환하고 높이(`bottom - top > 44dp`)만 별도 스케일링하도록 보정 (`src/hook/titlebar_hook.cpp`) |

### 34.2 검증 결과

| 항목 | 결과 |
|---|---|
| **실제 6K(`6144×3456`) 175% 화면 실측 검증** | PMv2 최대화(`ovRc = (40,0,1496,40)`), 상단(`y=0`) 이동, 비-DPI-인식 창(`w=257 → 483`) 모두 컬러 이모지·텍스트 0px 정상 출력 확인 |
| **Release 빌드 & 핵심 자동화 스위트 (`saeot_tests.exe`)** | **x64 56/56 PASS · x86 56/56 PASS** (최대화 후 `ovMaxRc.top <= 8` 좌표·크기 회귀 검증 추가) |

---

## 35. v1.4.25 전 DPI(100%~600%) · 전 창 스타일 0px 타이틀바 정렬, 8K GDI 와이드 행 및 저해상도/고배율 UI 자동 피팅 (`2026-12-13`)

### 35.1 핵심 변경 요약

| 영역 | 문제 / 원인 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **전 DPI 타이틀바 0px 수직·수평 정렬 & 11종 창 스타일 통합** | 175%(`168 DPI`)에서 근사 `baselineY`(`ppem*0.71`)와 일괄 `MulDiv(30/23/9/2)`로 인해 네이티브 DWM 대비 `Δx=+2px, Δy=-2px` 어긋남이 발생하고, `FixedSingle`/`FixedDialog`/`Fixed3D`/`FixedToolWindow` 등 고정 테두리 창에서는 `+9px`까지 밀리던 문제 | `SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS)` + `GetTextMetricsW` DPI별 캐싱으로 Windows 11 DWM `DT_VCENTER`와 동일한 `((h - tmHeight) / 2) + tmAscent` 베이스라인 적용; `extOff + 2*borderPx` + `GetSystemMetricsForDpi(SM_CXSMICON)` + `5dp` 공식으로 11종 창 스타일 전체 0px 정렬 (`src/hook/titlebar_hook.cpp`) |
| **화면 상단 일반 드롭 전환 지연 제거 · 멀티모니터 혼합 DPI & 초고배율 확장** | 화면 상단 부근 일반 공간 드롭 시 오탐된 `snapBarEngaged`로 330ms 네이티브 대기 후 전환되던 문제, 멀티모니터 혼합 DPI 드래그 시 이전 모니터 DPI 사용, 초고배율+접근성 텍스트 확대 시 상한 부족 | 상단 일반 드롭(`!snapBarOpenNow && !atEdge && !zoomChanged`) 즉시 0ms 복귀, `ResolveCursorMonitorEffectiveDpi()`로 `Per-Monitor Aware` 드래그 시 커서 모니터 DPI 실시간 조회, 보조 모니터 폴백 원점 보정, 상한을 `600% DPI(576)` · `ppem <= 128` · `16384×384`로 확장 (`src/hook/titlebar_hook.cpp`) |
| **5K/6K/8K GDI 전체 폭 텍스트 행(`boxW > 4096`) 지원** | `ThreadDibScratch` 및 `RenderGdiTextCore_Impl()`의 `4096×1024` 상한으로 5K/6K/8K 최대화 레거시 GDI 앱(`cmd.exe`, `메모장`, `ListView` 등)의 긴 행이 ClearType으로 폴백될 수 있던 문제 | 허용 상한을 `16384×2048`(16M 픽셀 가드 + `> 8 MB` 일시 버퍼 자동 해제)로 확장 (`src/hook/gdi_hook.cpp`) |
| **저해상도·고배율 환경설정창 & 설치 마법사 작업영역 자동 피팅** | `1920×1080@150%`, `1366×768@100%`, `2560×1440@200%`, `4K@300%` 등에서 `900×744dp` 환경설정창 하단 버튼이 잘릴 수 있고 설치창에 `WM_DPICHANGED` 대응이 없던 문제 | `ComputeEffectivePanelDpi()`로 모니터 `mi.rcWork` 내 자동 피팅·중앙 배치(`WM_CREATE`/`WM_DPICHANGED`/`WM_DISPLAYCHANGE`) 적용 및 `saeot_setup` `WM_DPICHANGED`·작업영역 피팅 추가 (`src/tray/main.cpp`, `src/setup/main.cpp`) |

### 35.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Windows 11 `uxtheme!DrawThemeTextEx` 전 배율(`100%~400%`) 실측** | 10개 DPI(`96..384`) × `Normal / Fixed / Maximized` = **30/30 케이스 수직 베이스라인 오차 `0px`** |
| **6K 175% (`168 DPI`) 11종 창 스타일 실측** | `Sizable`, `Maximized`, `FixedSingle`, `FixedDialog`, `Fixed3D`, `SizableTool`, `FixedTool`(아이콘 유/무) **11/11 전부 `dX = 0px, dY = 0px`** |
| **Release 빌드 & 핵심 자동화 스위트 (`saeot_tests.exe`)** | **x64 56/56 PASS · x86 56/56 PASS** (8K `7680px` GDI 와이드 행 렌더링 및 DirectWrite `100%~400%` 멀티 DPI 제로-프린지 베이스라인 회귀 검증 추가) |

---

## 36. v1.4.26 `Raster Fonts` (`Terminal`) 하이브리드 비영어권 · 컬러 이모지 렌더링 지원 (`2026-12-13`)

### 36.1 핵심 변경 요약

| 영역 | 문제 / 원인 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **래스터 폰트(`Terminal` 등 `.FON`) 비영어권·이모지 출력 깨짐 해결** | `conhost.exe`에서 `Raster Fonts`(`Terminal` `6×8 ~ 12×16`, `OEM_CHARSET`, `TMPF_TRUETYPE=0`) 선택 시 Windows GDI가 `.FON` 비트맵 폰트에 FontLink를 적용하지 않아 한글·CJK·키릴·그리스·박스 드로잉·이모지가 기본 기호(`` ` ``/`▼`/공백)로 깨지고 확장 라틴(`é`)이 `Ú`로 오출력되던 문제 | `ResolveGdiFont()`에 `isRasterFont` 플래그 추가: 순수 7-bit ASCII(`cp < 0x80`)는 0 오버헤드로 원본 GDI 래스터 비트맵을 유지하고, 비영어권/이모지(`cp >= 0x80`)가 포함된 줄만 ASCII 구간을 `dibScratch.memDC`에 원본 `Terminal`로 그린 뒤 `GdiFlush()` 후 비영어권·COLRv1 이모지를 FreeType 다국어 폴백으로 동일 `dibScratch`에 합성(`lpDx` 콘솔 셀 비율 축소 + 수평 중앙 정렬 + 단일 원자적 `BitBlt`) (`src/hook/gdi_hook.cpp`) |
| **`PolyTextOutW` 항목별 개별 폴백 보강** | 한 번의 `PolyTextOutW` 호출에 비영어권 항목과 순수 ASCII 항목이 혼재할 때 순수 ASCII 패스스루로 인해 전체가 `origFn`으로 재호출되어 비영어권 글리프를 덮어쓸 수 있던 문제 | 항목 단위로 `SafeInvokeGdiRender` 실패/패스스루 시 해당 항목만 `origFn(hdc, &ppt[i], 1)`로 개별 실행하도록 개선 (`src/hook/gdi_hook.cpp`) |

### 36.2 검증 결과

| 항목 | 결과 |
|---|---|
| **`Terminal` 전 크기(`6×8 ~ 12×16`) 시각 실측** | `12×16`, `8×12`, `7×12`, `16×12`, `8×8`, `6×8`, `16×8` (`lpDx` 유/무)에서 한글·일본어·중국어·`café`·키릴·그리스·박스 드로잉·컬러 이모지 모두 깨짐 없이 정상 출력 확인 |
| **Release 빌드 & 핵심 자동화 스위트 (`saeot_tests.exe`)** | **x64 57/57 PASS · x86 57/57 PASS** (`Raster Fonts` 순수 ASCII 패스스루 + 혼합 `A 한글 😍` 하이브리드 렌더링 회귀 테스트 추가) |

---

## 37. v1.4.27 BattlEye/안티치트 3중 격리 및 일시 정지·로더 락 주입 오류 해결 (`2026-12-13`)

### 37.1 핵심 변경 요약

| 영역 | 문제 / 원인 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **BattlEye Launcher(`*_be.exe`) 및 안티치트 보호 게임 3중 격리** | 기존 필수 제외 목록에 `beservice.exe`/`beclient*.exe`만 포함되어 있어 `TslGame_BE.exe`(BattlEye Launcher) 등 `*_be.exe` 런처와 게임 프로세스가 `Steam.exe` 조기 APC 훅(`Hook_CreateProcessW`) 및 `saeot_svc` BFS에 의해 주입되던 문제 | `IsAntiCheatProcessName()`(`*_be.exe`/`*_be_x64.exe`/`*_eac.exe`/`*_zk.exe`/`*_uc.exe`, BattlEye·PUBG·EAC·Vanguard·EA AntiCheat·ACE·GameGuard·XIGNCODE 패턴) + `IsAntiCheatProtectedImagePath()`(게임 폴더·상위 2단계 내 `BattlEye\`/`EasyAntiCheat\`/`BEClient_x64.dll`/형제 `*_BE.exe` 마커 캐시 감지) + 부모 계보(`GetParentProcessId`) 검사 구현 및 `process_hook.cpp` · `injector.cpp` · `dllmain.cpp` 3중 차단 (`src/common/saeot_config.cpp`, `src/hook/process_hook.cpp`, `src/service/injector.cpp`, `src/hook/dllmain.cpp`) |
| **일시 정지/로더 미초기화(`dotnetfx35.exe`) 타임아웃 & 중복 원격 스레드 제거** | AppCompat/Fondue에 의해 일시 정지되거나 로더 미초기화(`modules=""`) 상태인 32비트 부트스트래퍼(`dotnetfx35.exe`)에 즉시 원격 `LoadLibraryW`를 시도하고, `wasPendingLoaderLock` 초기화 버그로 중복 원격 스레드를 3회 생성해 `saeot_errors.jsonl`에 `loader_lock_timeout` ×3 + `inject_retries_exhausted` 오류가 기록되던 문제 | `IsProcessSuspendedOrUninitialized()`(`NtQuerySystemInformation(SystemProcessInformation)` 전 스레드 `Suspended` 감지 + `kernel32.dll` 매핑 확인)로 `InjectOutcome::Deferred`(`kHelper32ExitDeferred = 13`) 무오류 보류, 로더 락 대기 시 `remoteLoadQueued = true` 영구 유지(중복 `CreateRemoteThread` 0회 · 모듈 로드 폴링 전용) 및 GUI/폰트 모듈 없는 정지 부트스트래퍼 `Info` 조용한 정착 처리 (`src/common/saeot_process_probe.cpp`, `src/service/injector.cpp`, `src/service/helper32_main.cpp`) |

### 37.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 핵심 자동화 스위트 (`saeot_tests.exe`)** | **x64 59/59 PASS · x86 59/59 PASS** (BattlEye `*_be.exe`/PUBG/EAC/폴더 마커 제외 및 실제 `CREATE_SUSPENDED` 자식 프로세스 감지 회귀 테스트 2건 추가) |

---

## 38. v1.4.28 Java/JetBrains IDE `KEY_TEXT_LCD_CONTRAST` (`0`) 시작 크래시 해결 (`2026-12-14`)

### 38.1 핵심 변경 요약

| 영역 | 문제 / 원인 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **`FontSmoothingGamma = 0` 백업·복원 차단 및 자가 치유** | `cttune.exe`를 실행하지 않은 Windows 11에서 `HKCU\Control Panel\Desktop\FontSmoothingGamma`가 `0`일 때 `BackupNativeSettingsIfNeeded()`가 `0`을 백업하고 `RestoreNativeWindowsSettings()` / `restore-native.ps1`가 `ClearType(2) + FontSmoothingGamma=0`으로 복원해, JetBrains IDE(IntelliJ/Rider/Android Studio) 및 Java Swing 앱의 `WDesktopProperties.getDesktopAAHints()`(`contrast / 10 ∈ [100, 250]`)에서 `IllegalArgumentException: 0 incompatible with Text-specific LCD contrast key` 크래시가 발생하던 문제 | `SanitizeFontSmoothingContrast()`(`[1000, 2200]` → Java `[100, 220]`, 범위 외 `1200` 치환) · `SanitizeFontSmoothingType()` · `SanitizeFontSmoothingOrientation()` 추가, 백업 시 `REG_DWORD` 타입 검증 + `SPI_GETFONTSMOOTHINGCONTRAST` 폴백 및 기존 `FontSmoothingGamma=0` 백업 파일 자동 치유, `RepairInvalidSystemContrastIfNeeded()`로 서비스(`saeot_svc`) · 대화형 트레이(`saeot_tray`) 시작 시 손상된 OS 대비값 자동 복구 (`src/common/saeot_safety.h`, `src/common/saeot_safety.cpp`, `src/service/main.cpp`, `src/tray/main.cpp`, `scripts/restore-native.ps1`) |
| **원자적 `SystemParametersInfoW` 적용 순서** | `SPI_SETFONTSMOOTHINGTYPE`을 `SPI_SETFONTSMOOTHINGCONTRAST`보다 먼저 `SPIF_SENDCHANGE`로 호출해 실행 중인 Java/JetBrains 앱이 `(ClearType=2, contrast=0)` 중간 상태를 관측할 수 있던 문제 | `ApplyDesktopFontSmoothingAtomically()`에서 `CONTRAST` → `ORIENTATION` → `TYPE`을 `SPIF_UPDATEINIFILE`로 먼저 맞춘 뒤 마지막 `SPI_SETFONTSMOOTHING`에서만 단일 `SPIF_SENDCHANGE` 브로드캐스트 (`src/common/saeot_safety.cpp`, `scripts/restore-native.ps1`) |

### 38.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 핵심 자동화 스위트 (`saeot_tests.exe`)** | **x64 60/60 PASS · x86 60/60 PASS** (`FontSmoothingGamma` / LCD contrast `[1000, 2200]` 범위 강제, `0` 거부 및 라이브 `SPI_GETFONTSMOOTHINGCONTRAST` 검증 회귀 테스트 추가) |

---

## 39. v1.4.29 Chrome/Edge CIG 렌더러 `gasp` 무힌팅 미러(`unhint_cache`) & `Avalon.Graphics` 라이트/다크 재보정 (`2026-12-14`)

### 39.1 핵심 변경 요약

| 영역 | 문제 / 원인 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **온디맨드 `gasp` 무힌팅 TrueType 미러 (`unhint_cache`)** | CIG(`MicrosoftSignedOnly`)로 보호된 Chrome/Edge 웹 렌더러는 비후킹 DirectWrite가 TrueType `gasp` 테이블의 `GASP_GRIDFIT(0x0001)` · `GASP_SYMMETRIC_GRIDFIT(0x0004)` 플래그에 따라 스트로크를 강하게 격자 스냅해 FreeType 무힌팅 곡선과 크게 달라 보였고, 기존 `ebdt_cache`도 `beh \|= 0x000A`로 격자 스냅 비트를 지우지 않던 문제 | `StripEbdtFromSfntBuffer`에서 `gasp` 동작을 `0x000A`(`GASP_DOGRAY \| GASP_SYMMETRIC_SMOOTHING`, 격자 스냅 비트 해제)로 교정하고 해시 솔트를 v2로 갱신. 추가로 `StripGaspGridfitFromSfntBuffer` · `VerifyUnhintedGaspMirrorFile` · `EnsureUnhintedGaspFontCopy`를 구현해 `malgun.ttf`/`segoeui.ttf`/`arial.ttf`/`consola.ttf` 등 힌팅된 비컬러 TrueType 폰트만 온디맨드로 `%ProgramData%\saeot\unhint_cache\`(AppContainer/LPAC ACL 적용, `C:\Windows\Fonts`·컬러 이모지·OTF/CFF 무변경)에 미러링하고, 크로미움 브라우저 프로세스 `IDWriteLocalFontFileLoader`에서 `HintingMode == None && RenderMode != AliasedMono`일 때 자동 공급(`Light`/`Normal`/`Aliased` 전환 시 즉시 해제). `saeot_cli uninstall` 및 `RebuildSystemEbdtCache`에 캐시 정리 연동 (`src/common/saeot_config.h`, `src/common/saeot_config.cpp`, `src/hook/dwrite_hook.cpp`, `src/cli/main.cpp`) |
| **`Avalon.Graphics` 라이트/다크 균형 감마·대비 재보정** | 기존 `Avalon.Graphics` 공식(Sequoia `GammaLevel=1421`, `GrayscaleEnhancedContrastLevel=230`)은 다크모드 흰 글자를 어둡고 거칠게 만들고 라이트모드 가장자리를 과도하게 뭉개던 문제 | Windows 11 실픽셀 1:1 비교 검증을 바탕으로 `ComputeAvalonGammaForConfig`(`[1.45, 2.20]`, Sequoia `1738` / Light `1807` / Strong `1659`), `ComputeAvalonEnhancedContrastForConfig`(`[0, 2.0]`, Sequoia `112`), `ComputeAvalonGrayscaleContrastForConfig`(`[0, 2.5]`, Sequoia `165`), `TextContrastLevel`(`0..4`, Sequoia `2`)로 재보정. 단조성(`Light > Sequoia > Strong`) 및 Java Swing LCD contrast `[1000, 2200]` 안전 범위 유지 (`src/common/saeot_shared.h`, `src/common/saeot_safety.cpp`) |

### 39.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 핵심 자동화 스위트 (`saeot_tests.exe`)** | **x64 62/62 PASS · x86 62/62 PASS** (`Avalon.Graphics` 재보정 단조성 검증, `IDWriteLocalFontFileLoader` `HintingMode` None↔Normal 라이브 토글, 비후킹 CIG DirectWrite `unhint_cache` `gasp 0x000A` 실픽셀 변화 및 `seguiemj.ttf` 무변경 회귀 테스트 추가) |

---

## 40. v1.4.30 혼합 와인딩 글리프 컨투어 정규화 (`Dotum`/`Gulim`/`Batang`/`SimSun` 획 침식·소실 해결) (`2026-12-15`)

### 40.1 핵심 변경 요약

| 영역 | 문제 / 원인 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **혼합 컨투어 와인딩 글리프의 `FT_Outline_EmboldenXY` 역팽창(획 침식·소실) 해결** | Windows 11 기본 `gulim.ttc`(`Dotum`/`DotumChe`/`Gulim`/`GulimChe` 535글리프), `batang.ttc`(`Batang`/`Gungsuh` 1,300글리프), `simsun.ttc`, `NotoSansKR-VF` 등의 일부 글리프가 한 글자 안에서 컴포넌트별로 반대 와인딩 방향을 혼용함(예: Firefox `dict.naver.com` 상단 내비게이션 `font-family: ..., dotum, sans-serif; font-size: 12px; font-weight: bold`의 **`영`(`U+C601`)**은 초성 `ㅇ`·중성 `ㅕ`가 CCW 외곽/CW 구멍인 반면 종성 받침 `ㅇ`은 CW 외곽/CCW 구멍). FreeType `FT_Outline_EmboldenXY`는 글리프 전체에 단일 전역 `FT_Outline_Get_Orientation()`만 사용하므로 합성 볼드(`kSynthBold`)와 macOS 광학 스템 다크닝 실행 시 반대 와인딩 컴포넌트(받침 `ㅇ`, `용`의 `ㅛ`, `%`의 빗금, 한자 부수 등)가 바깥이 아닌 **안쪽으로 수축·침식**되어 얇은 점선/파편으로 무너지던 문제 | `NormalizeOutlineWindingForEmbolden()` 구현 및 `MacOSFreeTypeEngine::RasterizeGlyph()`에서 합성 볼드 / 광학 스템 다크닝 실행 직전 호출: 2차(TrueType)/3차(CFF) 베지어 곡선 평탄화 → 최소 면적 포함 부모 트리 구축(중첩 구멍/내부 섬 `◎` 및 겹치는 동방향 획 `+` 정확 보존) → 비제로 와인딩 규칙 하에서 지배적 최상위 방향과 반대인 독립 컴포넌트 트리 전체를 원자적으로 반전(`points`/`tags` 병렬 반전; `FT_OUTLINE_EVEN_ODD_FILL`은 깊이 패리티 교대). 단일 방향 글리프 및 정상 폰트는 0-할당 패스트패스로 즉시 우회 (`src/engine/macos_freetype_engine.h`, `src/engine/macos_freetype_engine.cpp`) |

```mermaid
flowchart LR
    A["FT_Load_Glyph<br/>(Outline)"] --> B{"Embolden /<br/>Stem Darkening?"}
    B -- No --> F["FT_Render_Glyph"]
    B -- Yes --> C["NormalizeOutlineWindingForEmbolden<br/>(0-alloc fast path if uniform sign)"]
    C --> D["Flatten Beziers & Build<br/>Immediate-Enclosure Tree"]
    D --> E["Flip Opposite-Wound<br/>Root Component Trees"]
    E --> G["FT_Outline_EmboldenXY<br/>(All strokes expand outward!)"]
    G --> F
```

### 40.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Windows 11 기본 CJK/한글·가변 폰트 전수 스캔** | `gulim.ttc`(4페이스 × 35,762 글리프 중 535건 교정), `batang.ttc`(4페이스 × 34,844 글리프 중 1,300건 교정), `simsun.ttc`(9건), `NotoSansKR-VF`(7건) 모두 `FT_Outline_EmboldenXY` 시 침식·소실 없이 균일 팽창 확인; `MS Gothic` / `Yu Gothic` / `Segoe UI Variable` / `Webdings` / `Wingdings` 무변경(0건 오탐) |
| **`Dotum` 12px/16px (`2560×1440 100%`) 시각 실측** | `영`(`U+C601`), `어`(`U+C5B4`), `용`(`U+C6A9`), `%`가 Sequoia 기본 및 Strong + `kSynthBold` 조건에서 받침 `ㅇ`·중성 `ㅛ` 획이 완전히 정상 복원됨 확인 |
| **Release 빌드 & 핵심 자동화 스위트 (`saeot_tests.exe`)** | **x64 62/62 PASS · x86 62/62 PASS** (합성 혼합 와인딩 이중 고리 `FT_Outline_EmboldenXY` 팽창 검증, 중첩 섬 `◎` 및 겹침 획 `+` 무변경 검증, `gulim.ttc` `Dotum` `'영'` 하단 잉크 밀도 회귀 테스트 추가) |

---

## 41. v1.4.31 Chromium CIG 브라우저 `CreateRenderingParams` 감마 덮어쓰기 버그 수정 & Firefox 일체감 기본값 재보정 (`2026-12-15`)

### 41.1 핵심 변경 요약

| 영역 | 문제 / 원인 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **Chromium CIG 브라우저 프로세스 `CreateRenderingParams()` 감마 역행 버그 수정** | Chromium 계열 브라우저(`chrome.exe`, `msedge.exe`, Brave, Vivaldi, Opera, Whale, WebView2)의 브라우저 프로세스(`ui/gfx/font_util_win.cc`)는 `Avalon.Graphics\<DISPLAY>` 존재 확인 후 `IDWriteFactory::CreateRenderingParams()`를 호출해 `gamma`·`contrast`(Skia `[0, 1]` 클램프)를 읽어 CIG 비후킹 렌더러(`SkSurfaceProps` → `SkMaskGamma`)로 전달함. 기존 `dwrite_hook.cpp`의 `CreateSaeotRenderingParamsFromFactory0`가 이 호출을 가로채 FreeType 전용 `cfg.gamma`(`Sequoia 1.80`, `Strong 1.95`)를 반환해 `Avalon.Graphics` 보정값을 무시했을 뿐 아니라, `Strong` 프리셋일수록 오히려 `gamma`가 높아져(`1.95`) Chromium 웹페이지(`yahoo.co.jp`의 `MS PGothic`/`Yu Gothic` 등)가 Firefox 대비 `75.6~82.1%` 잉크 밀도로 엷고 뿌옇게 출력되던 문제 | `IsCurrentProcessCigChromiumBrowser()`(`chrome.dll`/`chrome_elf.dll`/`msedge.dll`/`msedge_elf.dll`/`embeddedbrowserwebview.dll` 동적 감지, Firefox/Electron 제외) 및 `ComputeDirectWriteCalibrationForProcess()` 도입: CIG Chromium 브라우저의 `CreateRenderingParams` / `CreateMonitorRenderingParams` / `CreateCustomRenderingParams*`가 `Avalon.Graphics`와 동일한 보정 감마·대비를 반환하도록 동기화 (`src/common/saeot_process_probe.h`, `src/common/saeot_process_probe.cpp`, `src/common/saeot_shared.h`, `src/hook/dwrite_hook.cpp`) |
| **Firefox FreeType 일체감을 위한 `Avalon.Graphics` 기본값 재보정** | 비후킹 CIG Chromium은 FreeType 광학 스템 다크닝(`FT_Outline_EmboldenXY`)이 없으므로 `v1.4.29`의 `GammaLevel=1738` 설정으로는 `yahoo.co.jp`(`MS PGothic 14px/12px`, `Yu Gothic 14px`) 및 `맑은 고딕`/`Segoe UI` 라이트 모드 획이 Firefox 대비 현저히 엷게 보이던 문제 | Skia `SkMaskGamma` 수식(라이트 `1 - (1 - srca)^(1/g)` · 다크 `raw^(1/g)` + `adjustedContrast=0` 무번짐)과 `MacOSFreeTypeEngine` 1:1 픽셀 실측에 맞춰 `ComputeAvalonGammaForConfig`·`ComputeAvalonEnhancedContrastForConfig`·`ComputeAvalonGrayscaleContrastForConfig` 및 `TextContrastLevel` 재보정 — **Sequoia(기본)** `GammaLevel=1257, EC=122(Skia 1.00), GEC=228, TC=3`, **Strong** `GammaLevel=1044, EC=158(Skia 1.00), GEC=284, TC=4`, **Light** `GammaLevel=1442, EC=90, GEC=177, TC=2`, **Classic** `GammaLevel=1334, EC=110, GEC=209, TC=3` (Java/JetBrains `[1000, 2200]` 안전 범위 및 단조성 유지) (`src/common/saeot_shared.h`, `src/common/saeot_safety.cpp`) |

```mermaid
flowchart LR
    A["saeot Config<br/>(Sequoia / Strong / Light)"] --> B["Avalon.Graphics\\DISPLAY*<br/>Gamma 1257 / 1044 / 1442"]
    A --> C{"Process Type?"}
    C -- "CIG Chromium Browser<br/>(Chrome/Edge/Brave/Vivaldi)" --> D["CreateRenderingParams() Hook<br/>returns Avalon Gamma + EC≥1.0"]
    D --> E["IPC → Unhooked CIG Renderer<br/>SkMaskGamma + unhint_cache"]
    C -- "Hooked App<br/>(Firefox / Electron / Win32)" --> F["FreeType Stem Darkening<br/>+ cfg.gamma (1.80 / 1.95)"]
    E -. "92~96% Ink Parity" .-> F
```

### 41.2 검증 결과

| 항목 | 결과 |
|---|---|
| **`yahoo.co.jp` (`MS PGothic 14px/12px`, `Yu Gothic 14px`, `맑은 고딕`, `Segoe UI`) 1:1 실측** | Chromium 라이트 모드 잉크 밀도(Firefox 대비): **Sequoia** `82.1% → 92.3%`, **Strong** `75.6% → 91.5%`(Firefox Sequoia 대비 `96.5%`)로 일체감 대폭 개선, 다크 모드 번짐 0% 유지 |
| **Release 빌드 & 핵심 자동화 스위트 (`saeot_tests.exe`)** | **x64 62/62 PASS · x86 62/62 PASS** (`Avalon.Graphics` 재보정 범위/단조성 및 `ComputeDirectWriteCalibrationForProcess` CIG Chromium vs Firefox 분기 회귀 테스트 보강) |

---

## 42. v1.4.32 Chromium 한자(CJK Ideograph) 전용 `glyf` 광학 획 보강 & 환경설정/CLI 옵션화 (`2026-12-15`)

### 42.1 핵심 변경 요약

| 영역 | 요구사항 / 문제 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **중국어·일본어 한자 전용 `glyf` 광학 획 보강 (`ApplyHanjaGlyfBoostToSfntBuffer`)** | `v1.4.31`의 전역 `Avalon.Graphics` 감마 하향은 모든 문자(한글·라틴·가나 포함)를 일괄 진하게 만들어 비교적 단순한 한글·영문까지 과도하게 두꺼워지던 문제; 반면 중국어/일본어 한자(`msgothic.ttc`, `YuGothR.ttc`, `malgun.ttf`, `simsun.ttc`, `meiryo.ttc`, `msyh.ttc`, `mingliub.ttc`, `gulim.ttc`, `batang.ttc`)는 100% TrueType 단순 `glyf` 윤곽선으로 저장됨 | `ApplyHanjaGlyfBoostToSfntBuffer()` 구현: 유니코드 `cmap`(Format 4/12)에서 **순수 한자 코드포인트(`U+3400..4DBF`, `U+4E00..9FFF`, `U+F900..FAFF`, `U+20000..2FA1F`, 비한자 공용 GID 제외)**의 단순 `glyf` 글리프에만 FreeType `FT_Outline_EmboldenXY` 기하와 동일한 외곽 광학 획 보강(다중 중점 포함 깊이 패리티 + 개별 와인딩 검사로 `SimSun`/`Gulim`/`Batang` 혼합 와인딩 및 중첩 섬 `回`/`國` 무침식 보장)을 미러 캐시(`ebdt_cache`/`unhint_cache`)에 적용. 한글·가나·라틴·숫자·Bold(`usWeightClass >= 600` / `macStyle & 1`)·컬러 이모지·OTF/CFF 및 원본 `C:\Windows\Fonts`는 100% 무변경, 프리셋별 3단계 티어(`Light 0.95%/0.60%` · `Sequoia 1.35%/0.85%` · `Strong 1.75%/1.10%`)로 캐시 폭증 방지 (`src/common/saeot_config.h`, `src/common/saeot_config.cpp`, `src/hook/dwrite_hook.cpp`) |
| **3단계 `ChromiumBoostMode` (`hanja` / `all` / `off`) IPC·영속화·UI·CLI 옵션화** | 한자 전용 보강(기본값)과 전역 보강(`v1.4.31`) 및 기본 균형(`off`)을 환경설정 패널과 CLI에서 자유롭게 선택 가능하도록 옵션화 | `SaeotChromiumBoostMode` (`kChromiumBoostHanjaOnly=0` 기본 · `kChromiumBoostAll=1` · `kChromiumBoostOff=2`) 추가. 기존 `SaeotSharedControl::reservedDiagPad`(오프셋 `756`) 슬롯 재활용으로 `sizeof==760` ABI 100% 무중단 호환, `[Rendering] ChromiumBoostMode=hanja\|all\|off` INI 저장, `hanja`/`off` 모드 시 `Avalon.Graphics`는 라이트/다크 균형(`Sequoia Gamma=1734`) 유지·`all` 모드 시 전역 보강(`1257`) 전환. 설정 창 Row 4 우측 **`크로미움 보강`** 콤보박스(`900×768dp`) 및 **`saeot_cli chromium-boost <hanja\|all\|off>`** (`status` 출력 포함)·한국어/영어 다국어 추가 (`src/common/saeot_shared.h`, `src/common/saeot_safety.h/.cpp`, `src/common/saeot_config.h/.cpp`, `src/common/saeot_i18n.cpp`, `src/service/main.cpp`, `src/tray/main.cpp`, `src/cli/main.cpp`) |

```mermaid
flowchart TD
    OPT{"ChromiumBoostMode<br/>(Settings UI / saeot_cli chromium-boost)"}
    OPT -- "hanja (기본·권장)" --> B1["Avalon.Graphics: 라이트/다크 균형 (Gamma 1.73)<br/>한글 · 가나 · 영문 · 다크모드 100% 순정 균형"]
    OPT -- "hanja (기본·권장)" --> B2["ebdt_cache / unhint_cache SFNT 미러<br/>한자(CJK Ideograph) glyf만 광학 획 보강 (Tier 1~3)<br/>한글·영문·Bold 글리프 바이트 무변경"]
    OPT -- "all" --> A1["Avalon.Graphics & CreateRenderingParams<br/>전역 감마/대비 보강 (Sequoia 1.26 / Strong 1.04)"]
    OPT -- "off" --> O1["Avalon.Graphics: 균형 (1.73)<br/>순수 무힌팅 gasp(0x000A) 미러만 공급"]
    B1 --> CIG["CIG Chromium/Edge 렌더러<br/>(CIG 비우회 · Windows\\Fonts 무수정)"]
    B2 --> CIG
    A1 --> CIG
    O1 --> CIG
```

### 42.2 검증 결과

| 항목 | 결과 |
|---|---|
| **1:1 픽셀 및 미러 생성 속도 실측 (`msgothic.ttc` · `YuGothR.ttc` · `malgun.ttf`)** | 1회 캐시 생성 `78~172ms`(이후 `<0.1ms` 캐시 적중). `hanja` 모드에서 한자(`東`·`漢`·`主要`·`東京`·`鬱`)만 라이트/다크 양쪽에서 선명하게 보강되고, **한글(`한`)·영문(`A`)·Bold(`malgunbd.ttf`)는 0픽셀 차이(비트 단위 완전 동일)** 확인 |
| **Release 빌드 & 핵심 자동화 스위트 (`saeot_tests.exe`)** | **x64 63/63 PASS · x86 63/63 PASS** (`ChromiumBoostMode` IPC·INI 왕복·`ComputeHanjaBoostTier`·균형 vs 전역 `Avalon.Graphics` 분기, 비후킹 DirectWrite 한자(`東`) 잉크 증가 vs 한글(`한`)/영문(`A`) 비트 동일 및 Bold 미적용 회귀 테스트 추가) |

---

## 43. v1.5.0 업데이트 채널(`release`/`beta`), 스마트 업데이트 알림 & 크로미움 보강 기본값 개편 (`2026-12-15`)

### 43.1 핵심 변경 요약

| 영역 | 요구사항 / 변경 내용 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **크로미움 보강 기본값·문구 정비** | `한자(중/일)` 표현을 간결하게 `한자`로 통일하고 기본값을 `꺼짐 (기본 균형)`으로 전환 | `SaeotChromiumBoostMode` 열거형 재배치(`kChromiumBoostOff=0` 기본 · `kChromiumBoostHanjaOnly=1` · `kChromiumBoostAll=2`, IPC 제로 초기화 자동 일치 · `sizeof==760` 유지), `saeot_i18n.cpp` 문구 **`한자만 선명하게`**(`Hanja Only (Sharp Ideographs)`) 정비, `ResetConfigToDefaults`·설정 UI·CLI 기본값 `off` 전환 (`src/common/saeot_shared.h`, `src/common/saeot_config.h/.cpp`, `src/common/saeot_i18n.cpp`, `src/hook/dwrite_hook.cpp`, `src/tray/main.cpp`, `src/cli/main.cpp`) |
| **`master`(`release`) / `develop`(`beta`) 브랜치 배포 파이프라인** | `master` 배포는 안정 `release`, `develop` 배포는 불안정 `beta` 빌드로 자동 분류 | `CMakeLists.txt` `VERSION 1.5.0` 및 `SAEOT_FULL_VERSION`/`SAEOT_BUILD_CHANNEL` 자동 유도, `scripts/build.ps1` `-Channel auto\|release\|beta` + `.saeot_ver_stamp` 재구성 감지, `.github/workflows/build-release.yml` 브랜치/태그 기반 채널·`prerelease`·`make_latest` 자동 분기 (`CMakeLists.txt`, `scripts/build.ps1`, `.github/workflows/build-release.yml`, `src/*/*.rc`, `src/setup/saeot_setup.manifest`) |
| **채널별 SemVer 2.0 업데이터 & 로컬 캐시** | `release` 채널은 반드시 안정 `release`만, `beta` 채널은 `release`+`beta` 통합 최고 SemVer 리비전으로 업데이트 | `SaeotUpdateChannel` (`kUpdateChannelRelease=0` 기본 · `kUpdateChannelBeta=1`) 및 `[General] UpdateChannel=release\|beta` 영속화. `SaeotSemVer::preRelease` 점구분 SemVer 2.0.0 비교(`beta.2 < beta.10 < stable`), `ParseGitHubReleasesJson(..., channel)` 채널 필터링(`per_page=30`), 채널별 로컬 캐시(`%LOCALAPPDATA%\saeot\update_cache.ini`, `CheckForUpdateCachedOrQuick`) 구현 (`src/common/saeot_updater.h/.cpp`, `src/common/saeot_config.h/.cpp`) |
| **트레이 조건부 메뉴 · 설정/CLI 업데이트 배너** | 트레이 `업데이트 확인` 메뉴는 실제 업데이트 존재 시에만 표시; 설정 창 오픈·CLI 실행 시 현재 채널의 업데이트 자동 안내 | 트레이 컨텍스트 메뉴(`ShowContextMenu`)에서 `cachedUpdate.ok && cachedUpdate.updateAvailable`일 때만 `업데이트 (vX.Y.Z)...` 노출. 설정 패널(`900×792dp`) Row 5 **업데이트 채널** 콤보박스 + Bar 3 채널별 업데이트 상태 배너(`TriggerAsyncUpdateCheck` 시퀀스 취소·`WM_SYNC_UPDATE_CHANNEL` 실시간 동기화) 추가. CLI `saeot_cli channel <release\|beta>` 신설 및 전 명령 실행 시 `PrintCliUpdateBannerIfAvailable()` 자동 표시 (`src/tray/main.cpp`, `src/cli/main.cpp`, `src/common/saeot_i18n.cpp`) |

```mermaid
flowchart LR
    M["master 브랜치 배포"] -->|"v1.5.0 (prerelease=false, Latest)"| REL["GitHub Release\nRelease (안정)"]
    D["develop 브랜치 배포"] -->|"v1.5.x-beta.N (prerelease=true)"| BETA["GitHub Release\nBeta (불안정)"]

    REL --> RC{"사용자 채널 = release\n(기본값)"}
    REL --> BC{"사용자 채널 = beta"}
    BETA --> BC

    RC -->|"안정 버전만 비교"| UPD["업데이트 판정\n(SemVer 2.0.0)"]
    BC -->|"Release · Beta 통틀어\n최신 리비전 비교"| UPD

    UPD -->|"업데이트 존재 시에만"| TRAY["트레이 메뉴\n'업데이트 (vX.Y.Z)...' 노출"]
    UPD -->|"업데이트 존재/상태 표시"| UI["설정 창 오픈 배너\n& saeot_cli 실행 알림"]
```

### 43.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 핵심 자동화 스위트 (`saeot_tests.exe`)** | **x64 64/64 PASS · x86 64/64 PASS** (SemVer 2.0 프리릴리스 정렬, `release` 안정 전용 필터 vs `beta` 안정+베타 통합 최고 리비전 필터, 채널별 캐시 격리, `UpdateChannel` INI 왕복, `ChromiumBoostMode` `off` 기본값 및 `한자만 선명하게` 로컬라이징 검증) |

---

## 44. v1.5.1 Firefox 설정 적용 시 `DWrite.dll` NULL 역참조 크래시 및 GitHub Pages `master` 배포 해결 (`2026-12-15`)

### 44.1 원인 분석 및 핵심 변경 요약

| 영역 | 원인 분석 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **Firefox `설정 저장 및 적용` 시 `DWrite.dll` 크래시 (`0xC0000005` @ `0x0`)** | 설정 적용 시 브로드캐스트되는 `WM_FONTCHANGE`를 수신한 Firefox(`xul.dll` `gfxDWriteFont`)가 폰트 리스트를 재생성하며 **신규 `IDWriteFontFace`**에서 가장 먼저 `TryGetFontTable('EBLC', ...)`를 조회한 뒤 `exists==FALSE`여도 무조건 `ReleaseFontTable(ctx)`(`ctx==nullptr`)를 호출함. 기존 `TagTryGetFontTable`이 원본 `orig()`를 생략하고 조기 반환하면서 `DWrite.dll` 내부 지연 초기화 필드(`m_fontFileStream` @ `[this+0x100]`)가 `nullptr`로 남았고, `DWrite.dll!IDWriteFontFace::ReleaseFontTable`은 `tableContext`/`m_fontFileStream` NULL 검사를 하지 않아 즉시 `0x0` 역참조 크래시 발생 (`R8='EBLC'`, `RCX=0`, `RDX=0`) | **이중 방어 구현**: ① `IDWriteFontFace::ReleaseFontTable`(vtable slot 13)을 `TryGetFontTable`(slot 12)보다 먼저 후킹해 `tableContext == nullptr` 호출을 안전하게 no-op 반환(`TagReleaseFontTable`). ② `TagTryGetFontTable`이 EBDT/EBLC 테이블을 마스킹할 때도 네이티브 `orig()`를 선조회해 `m_fontFileStream`을 순정 DirectWrite와 동일하게 초기화한 뒤 획득된 컨텍스트를 즉시 해제하고 `exists=FALSE` 반환. ③ `CreateSaeotRenderingParamsFromFactory0` NULL 인자 가드 추가 (`src/hook/dwrite_hook.cpp`) |
| **GitHub Pages `master` 브랜치 배포 차단** | 저장소의 `github-pages` Environment 배포 브랜치 정책에 `develop`만 등록되어 있어 `master` 병합·푸시 시 `Deploy saeot GitHub Pages` 워크플로가 보호 규칙으로 거부됨 | GitHub Environment(`github-pages`) 배포 허용 브랜치 정책에 `master`를 정식 추가해 `develop`·`master` 모두 정상 배포되도록 해결 |

### 44.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 핵심 자동화 스위트 (`saeot_tests.exe`)** | **x64 65/65 PASS · x86 65/65 PASS** (신규 `ISOLATED` 팩토리의 미초기화 `IDWriteFontFace` 2종으로 `TryGetFontTable('EBLC') + ReleaseFontTable(ctx)` 및 직접 `ReleaseFontTable(nullptr)` 회귀 테스트 추가 검증) |

---

## 45. v1.5.2 `macOS Classic Grayscale` 프리셋 신설 및 기본값 전환 (`2026-12-15`)

### 45.1 핵심 변경 요약

| 영역 | 변경 내용 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **`macOS Classic Grayscale` 프리셋 신설 & 기본값 전환** | `macOS Classic (Light LCD)`(`stemDarkeningStrength=0.45`, `gamma=1.80`, `darkTextContrast=1.38`, `lightTextContrast=1.10`, `subpixelPhases=4`, `hintingMode=None`, `lcdFilterMode=Light`)와 모든 렌더링 스타일이 동일하되 픽셀 모드만 `Grayscale`인 프리셋을 신설하고 기본 프리셋으로 설정 | 기존 INI 호환성(`0..4`)을 보존하며 `kPresetMacOSClassicGrayscale = 5` 및 `kDefaultPreset = kPresetMacOSClassicGrayscale` 정의. 신규 실행·초기화(`ResetConfigToDefaults`)·공유 메모리·서비스·엔진·CLI·트레이 기본값을 모두 `kDefaultPreset`으로 통일 (`src/common/saeot_shared.h/.cpp`, `src/common/saeot_config.cpp`, `src/common/saeot_safety.cpp`, `src/engine/macos_freetype_engine.cpp`, `src/hook/dllmain.cpp`, `src/service/main.cpp`) |
| **환경설정 UI · 트레이 · CLI · 다국어 연동** | 설정 패널 스타일 콤보박스, 트레이 스타일 메뉴, CLI `style` 명령 및 다국어팩에 `macOS Classic Grayscale` 최상단 추가 | `PresetToComboIndex`/`ComboIndexToPreset` 명시 매핑 도입, 트레이 `kCmdPresetClassicGrayscale` 추가, `saeot_cli style classic-grayscale` 지원 및 `saeot_i18n.cpp` · `lang/ko.lang` · `lang/en.lang` 갱신 (`src/tray/main.cpp`, `src/cli/main.cpp`, `src/common/saeot_i18n.cpp`, `lang/ko.lang`, `lang/en.lang`) |

### 45.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 핵심 자동화 스위트 (`saeot_tests.exe`)** | **x64 65/65 PASS · x86 65/65 PASS** (`macOS Classic Grayscale` vs `macOS Classic (Light LCD)` 전체 파라미터 일치·픽셀 모드만 `Grayscale` 분기, `ResetConfigToDefaults` 기본값 및 KO/EN 로컬라이징 검증) |

---

## 46. v1.5.3 환경설정 패널 `업데이트 채널` 컨트롤 배치 개선 (`2026-12-15`)

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **업데이트 행 통합 배치 (`900×784dp`)** | 상단 설정 행에 분리되어 있던 **업데이트 채널** 콤보박스를 Bar 3의 **`[업데이트 확인...]`** 버튼 바로 왼쪽(`업데이트 상태 바 20..428` · `채널 라벨 434..530` · `채널 콤보 536..728` · `업데이트 버튼 734..862`)으로 이동해 업데이트 관련 UI를 한 행에 깔끔하게 통합하고 상태 바 문구를 좁아진 폭에 맞춰 간결화 | `src/tray/main.cpp`, `src/common/saeot_i18n.cpp` |
| **검증 결과** | **x64 65/65 PASS · x86 65/65 PASS** | `tests/saeot_tests.cpp` |

---

## 47. v1.5.4 혼합 DPI 팝업 타이틀바 드래그 어긋남 해결 · 정식/베타 약관 분리 · 트레이 메뉴 경량화 (`2026-12-15`)

### 47.1 근본 원인 및 변경 사항

| 영역 | 원인 / 변경 내용 | 수정 파일 |
|---|---|---|
| **혼합 DPI 타이틀바 오버레이 2배/배율 이탈 근본 해결 (`ScopedWindowDpiContext`)** | Per-Monitor V2 프로세스(`saeot_tray.exe` 등)에서 System-Aware/DPI-Unaware `#32770` `MessageBoxW` 팝업을 띄울 때 오버레이 워치독·타이머·드래그 훅이 스레드의 PMv2 좌표계로 `GetWindowRect`/`UpdateLayeredWindow`를 호출하면서 DWM 가상화가 좌표를 배율만큼 중복 곱해(예: 192/96 = 2×, `(3344,1952)→(6688,3904)`) 타이틀 텍스트가 엉뚱한 위치에 그려지던 문제 규명. `ScopedWindowDpiContext(hwnd)`로 모든 좌표 계산·오버레이 생성·`SetWindowPos`·`UpdateLayeredWindow`·워치독을 대상 창과 동일한 `DPI_AWARENESS_CONTEXT`에서 실행하고, `WS_EX_TOPMOST` Z-순서 동기화, DWM `extRc` 프레임 지연 방어 및 혼합 DPI `DWMWA_CAPTION_BUTTON_BOUNDS` 버튼 폭 보정 추가 | `src/hook/titlebar_hook.cpp` |
| **`사용자 약관` Per-Monitor V2 다크모드 전용 창 업그레이드** | 레거시 흰색 `MessageBoxW` 팝업을 다른 새옷 대화상자와 동일한 Per-Monitor V2 · 다크/라이트 테마 대응 전용 모달 창(`SaeotUserTermsDialogClass`, 채널 배지 헤더 + 스크롤 약관 본문 + 약관 복사/확인 버튼)으로 교체 | `src/tray/main.cpp` |
| **정식(Release) / 베타(Beta) 사용자 약관 분리 갱신** | 기존 '실험적 버전' 단일 문구를 `terms.release.*`(정식 버전: 안정화 배포·비파괴 동작·오류 전용 기본 로깅·안정 채널)와 `terms.beta.*`(베타 버전: `develop` 사전 배포·높은 호환성 위험 고지·테스트 피드백)로 분리하고 빌드 채널(`kAppIsBetaBuild`)에 따라 트레이·환경설정·CLI(`saeot_cli terms [release\|beta]`)·설치 마법사(`saeot_setup`)·웹사이트(`docs-site/terms.html`) 전반에 자동 반영 | `src/common/saeot_i18n.cpp`, `src/cli/main.cpp`, `src/setup/main.cpp`, `docs-site/terms.html`, `docs-site/app.js` |
| **시스템 트레이 컨텍스트 메뉴 경량화** | 시스템 트레이 우클릭 메뉴에서 `스타일`, `픽셀 모드`, `기본값 복원`, `트레이만 닫기 (엔진 유지)` 4개 항목 및 미사용 핸들러를 제거해 핵심 제어 항목만 간결하게 유지 | `src/tray/main.cpp` |
| **자동화 회귀 테스트 보강** | Test 2에 KO/EN 정식·베타 사용자 약관 및 채널 매핑 검증 추가, Test 6 Part C에 혼합 DPI 모달 팝업(PMv2 호스트 + Unaware 다이얼로그) 드래그·워치독 0px 이탈 회귀 테스트 추가 | `tests/saeot_tests.cpp` |

### 47.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 자동화 스위트 (`saeot_tests.exe`)** | **x64 66/66 PASS · x86 66/66 PASS** (혼합 DPI 모달 드래그·워치독 0px 정렬 및 KO/EN 정식·베타 약관 포함 전 항목 통과) |

---

## 48. v1.5.5 새옷 ON/OFF 토글 · Firefox 동시 실행 시 `DWrite.dll` `ReleaseFontTable` 크래시 및 초기화 경합 근본 강화 (`2026-12-15`)

### 48.1 원인 분석 및 핵심 변경 요약

| 영역 | 원인 분석 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **DirectWrite `TryGetFontTable` 비-SFNT 오류 전파 복원 (`TagTryGetFontTable`)** | Firefox 162(`xul.dll+0x30A2F90` `gfxDWriteFont::HasBitmapStrikeForSize`)는 `TryGetFontTable('EBLC')`가 `FAILED(hr)`를 반환하면 즉시 탈출하고, `SUCCEEDED(hr)` + `!exists`일 때만 `ReleaseFontTable(ctx)`를 무조건 호출함. `BITMAP`/`VECTOR`/`TYPE1`/`UNKNOWN`/`RAW_CFF` 폰트 페이스나 스트림 열기 실패 시 네이티브 `DWrite.dll`은 `DWRITE_E_FILEFORMAT`(`0x88985009`/`0x88985000`)을 반환하고 `m_fontFileStream`을 `NULL`로 두는데, 기존 `TagTryGetFontTable`이 `FAILED(probeHr)`를 삼키고 `S_OK` + `exists=FALSE`를 반환해 불필요한 `ReleaseFontTable` 호출을 유발할 수 있었음 | 출력 포인터를 먼저 초기화한 뒤 네이티브 `orig()`를 호출하고 **`FAILED(probeHr)`이면 원본 오류 `HRESULT`를 그대로 전파**하도록 수정. `MixSfntTableSample`에서도 `tableCtx != nullptr`일 때만 `ReleaseFontTable` 호출 (`src/hook/dwrite_hook.cpp`) |
| **`ReleaseFontTable` NULL/SEH 다중 방어 (`TagReleaseFontTable`)** | `DWrite.dll+0xAEF70` → `0xAF063`는 `tableContext`와 `[this+0x100]`(`m_fontFileStream`)의 NULL 여부를 검사하지 않아, 미초기화·손상 스트림이나 비-NULL 잔여 컨텍스트가 들어올 경우 즉시 `EXCEPTION_ACCESS_VIOLATION_READ @ 0x0` 발생 | `if (!self \|\| !tableContext \|\| !orig) return;` 가드에 더해 전용 SEH 래퍼(`SafeCallReleaseFontTableImpl`)로 `orig()`를 보호하여 어떤 경합 타이밍에서도 브라우저 크래시를 원천 차단하고, 진단 로그에 사용자 친화적 설명(`dwrite_release_font_table_seh`) 추가 (`src/hook/dwrite_hook.cpp`, `src/common/saeot_diag.cpp`) |
| **지연 vtable 후킹 원자적 배치 (`ScopedDWriteBatchApply`) & 쌍(Pair) 불변식** | `Hook_DWriteCreateFactory` · `TagCreateFontFace` · `TryWrapGlyphRunAnalysis` 경로에서 지연 후킹 시 `BatchDWriteHooks=false`여서 메서드별 개별 `MH_EnableHook`(최대 15회 연속 스레드 정지)이 발생했고, `ReleaseFontTable` 후킹 실패 여부를 확인하지 않고 `TryGetFontTable`을 후킹했으며, `g_seenFaceVtables[0]` 체크로 인해 `ISOLATED`/`DWriteCore` 팩토리 프로브가 생략됨 | ① `ScopedDWriteBatchApply` + `g_dwriteQueueEpoch`로 지연 vtable 후킹을 단일 `MH_ApplyQueued()` 트랜잭션으로 원자화하고 종료 시에도 일괄 비활성화 후 제거(`QueueDisableAllLocked` → `MH_ApplyQueued` → `RemoveAllLocked`). ② `ReleaseFontTable` 후킹 성공 시에만 `TryGetFontTable` 후킹(`if (releaseHookOk)`). ③ `g_seenFactoryVtables[8]` 락프리 캐시로 모든 팩토리(`SHARED`/`ISOLATED`/`DWriteCore`)의 콘크리트 vtable을 1회씩 원자 프로브 (`src/hook/dwrite_hook.cpp`) |
| **초기화 직후 `LdrRegisterDllNotification` 1~2ms 경합 창 차단 & 훅 DLL 버전 리소스** | `InitializeAllHooksInternal()`에서 `InstallDirectWriteHooks()`와 `LdrRegisterDllNotification` 등록 사이의 1~2ms 구간에 Firefox가 `dwrite.dll`을 로드하면 지연 후킹을 놓칠 수 있었고, `saeot_hook64.dll`/`saeot_hook32.dll`에 버전 리소스가 없어 업그레이드 후 구버전 훅 잔류 여부 식별이 어려웠음 | `LdrRegisterDllNotification` 등록 직후 `if (AnyLazyFontModuleNeedsHook()) TryInstallLazyModuleHooks(false);` 재검사로 경합 창 제거, `src/hook/saeot_hook.rc`(`VFT_DLL` `VS_VERSION_INFO`) 신설 및 `CMakeLists.txt` 연동 (`src/hook/dllmain.cpp`, `src/hook/saeot_hook.rc`, `CMakeLists.txt`) |

### 48.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 자동화 스위트 (`saeot_tests.exe`)** | **x64 67/67 PASS · x86 67/67 PASS** (비-SFNT 비트맵 폰트 `TryGetFontTable('EBLC')` 오류 전파, 미초기화 `IDWriteFontFace` NULL/비-NULL `ReleaseFontTable` SEH 방어, 200회 동시 ON/OFF 토글 + Firefox `EBLC`/`EBSC` 스트레스 회귀 테스트 포함 전 항목 통과) |

---

## 49. v1.5.6 설치 패키지 실행 파일 관리자 권한(UAC) 요구 및 자동 시작 승격 연동 (`2026-12-15`)

### 49.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **`saeot_tray.exe` · `saeot_svc.exe` 내장 UAC 매니페스트 (`requireAdministrator`)** | 설치 패키지로부터 설치된 새옷 실행 파일(`saeot_tray.exe`, `saeot_svc.exe`)을 시작 메뉴나 탐색기에서 직접 실행할 때 표준 사용자 권한(`elevated=0`)으로 떨어지지 않도록 `<requestedExecutionLevel level="requireAdministrator" uiAccess="false"/>` UAC 매니페스트를 내장하고 `/MANIFEST:NO`로 중복 매니페스트 방지 (`saeot_cli.exe`는 터미널 인라인 출력을 위해 `asInvoker` 유지) | `src/tray/saeot_tray.manifest`, `src/tray/saeot_tray.rc`, `src/service/saeot_svc.manifest`, `src/service/saeot_svc.rc`, `CMakeLists.txt` |
| **시작 메뉴 바로가기 `SLDF_RUNAS_USER` 설정** | 설치 마법사(`CreateStartMenuShortcut`)가 생성하는 시작 메뉴 `새옷 (saeot).lnk`에도 `IShellLinkDataList::SetFlags(SLDF_RUNAS_USER)`를 명시 설정 | `src/setup/main.cpp` |
| **작업 스케줄러 `/RL HIGHEST` 및 비승격 CLI 단일 UAC 연동** | 로그온 자동 시작 작업 `saeot\SaeotTray`에도 `/RL HIGHEST`를 추가해 Windows 로그온 시 UAC 팝업 없이 관리자 권한으로 자동 시작되도록 보강. 일반 터미널에서 `saeot_cli on`/`gui` 실행 시 `ERROR_ELEVATION_REQUIRED(740)` 실패 없이 `saeot_tray.exe --start-svc` 단일 UAC 승격으로 트레이·서비스를 함께 기동하고, 이미 실행 중인 트레이 창은 `WM_OPEN_PREVIEW_FROM_CLI`(UIPI 허용)로 추가 UAC 없이 즉시 포커스 | `src/cli/main.cpp`, `src/tray/main.cpp` |

### 49.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 자동화 스위트 (`saeot_tests.exe`)** | **x64 68/68 PASS · x86 68/68 PASS** (`saeot_tray.exe` · `saeot_svc.exe` 내장 `RT_MANIFEST` `requireAdministrator` 및 `saeot_cli.exe` `asInvoker` 검증 포함) |

---

## 50. v1.5.7 일상 실행 UAC / `Unknown publisher` 경고 제거 — Task Scheduler COM 관리자 브로커 아키텍처 (`2026-12-15`)

### 50.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **Windows Task Scheduler 2.0 COM 관리자 브로커 (`saeot_task_broker`)** | 최초 설치(`saeot_setup.exe`) 1회 관리자 승격 시 `\saeot\SaeotService`(`TASK_RUNLEVEL_HIGHEST`, 대화형 세션)와 `\saeot\SaeotTray`(`TASK_RUNLEVEL_LUA`)를 COM `ITaskService`로 등록. `\saeot\SaeotService` SDDL에 **설치 본인 계정 SID에 한해 읽기·실행 전용(`GRGX`, 수정 불가)** 권한만 부여해 일반 권한(Medium-IL) `saeot_tray.exe` · `saeot_cli.exe`가 `IRegisteredTask::Run()`으로 관리자 엔진(`elevated=1`)을 **UAC 팝업 0회**로 즉시 기동(경로·`RunLevel` 엄격 검증 포함). 기존 `schtasks`의 배터리 제한·72시간 강제 종료 기본값도 `DisallowStartIfOnBatteries=false`, `StopIfGoingOnBatteries=false`, `ExecutionTimeLimit=PT0S`로 함께 해소 | `src/common/saeot_task_broker.h`, `src/common/saeot_task_broker.cpp`, `CMakeLists.txt` |
| **트레이·시작 메뉴 `asInvoker` 복귀 & UIPI 안전 연동** | `saeot_tray.exe` 매니페스트를 `asInvoker`로 복귀하고 시작 메뉴 바로가기에서 `SLDF_RUNAS_USER`를 제거하여 시작 메뉴·탐색기 실행 시 UAC/`Unknown publisher` 경고가 전혀 뜨지 않도록 개선(`saeot_svc.exe`는 미등록/포터블 실행 보호를 위해 `requireAdministrator` 유지). 단일 인스턴스 `--preview` 포커스도 UIPI 안전 메시지(`WM_OPEN_PREVIEW_FROM_CLI`)로 통일 | `src/tray/saeot_tray.manifest`, `src/tray/main.cpp`, `src/setup/main.cpp`, `src/cli/main.cpp` |
| **Medium-IL 안전 종료 이벤트 SDDL (`Local\SaeotDaemonStopEvent`)** | `saeot_svc.exe`가 생성하는 종료 이벤트에 `D:(A;;GA;;;SY)(A;;GA;;;BA)(A;;0x00100002;;;AU)S:(ML;;NW;;;ME)`를 적용해 일반 권한 `saeot_tray.exe`(`새옷 완전히 끄기`)와 `saeot_cli stop`이 관리자 권한 `saeot_svc.exe`를 `ACCESS_DENIED` 없이 깔끔하게 중지(AppContainer/Low 샌드박스는 차단 유지) | `src/service/main.cpp` |

### 50.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 자동화 스위트 (`saeot_tests.exe`)** | **x64 69/69 PASS · x86 69/69 PASS** (`saeot_tray.exe`/`saeot_cli.exe` `asInvoker` + `saeot_svc.exe` `requireAdministrator` 매니페스트, 최소 권한 사용자별 `GRGX` SDDL 파싱 및 불일치 실행 경로 거부 검증 포함) |

---

## 51. v1.5.8 GUI/CLI 동시성·연타 방어 강화 및 Qt/Perforce 96 DPI (100% 스케일) GDI 글리프 클리핑 해결 (`2026-12-16`)

### 51.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **Qt / Perforce 96 DPI (100% 스케일) GDI 글리프 외곽 클리핑 해결** | `devicePixelRatio == 1.0` 환경(예: 2560×1440 @ 100% 스케일)에서 Qt(`QWindowsFontEngine`)가 `GetGlyphOutlineW(GGO_METRICS \| GGO_GLYPH_INDEX)`로 글리프 아틀라스 셀과 `drawGDIGlyph(margin=0)` DIB 크기를 산정할 때 미후킹된 GDI 힌팅/EBDT 박스가 반환되어 FreeType 스템 다크닝 글리프의 상·하·좌·우 외곽이 잘리던 문제 근본 해결. `GGO_METRICS`에서도 FreeType 실제 외접 박스(`gmBlackBoxX/Y`, `gmptGlyphOrigin`)를 반환하면서 원본 자간(`gmCellIncX/Y`)은 100% 보존하고, 단일 글리프 흑백 알파 마스크 DIB 내부의 컬러 이모지 폰트 치환 방지 | `src/hook/gdi_hook.cpp` |
| **GUI 연타·재진입 및 다중 CLI 동시 호출 동시성 하드닝** | `ScopedNamedMutex` 기반 크로스-프로세스 상호 배제(`ConfigIni`, `EbdtCache`, `Control`, `UpgradeOp`, `Svc`/`Tray`/`Setup` 단일 인스턴스)와 원자적 임시파일 교체(`MoveFileExW` + INI 캐시 플러시), `BroadcastSystemFontRefresh` 직렬화·상태 시그니처 병합 적용. 환경설정 패널·업데이트 창·설치 마법사 모든 액션 버튼에 `BN_CLICKED` 필터, `ScopedPanelActionGuard`, 대기 클릭 드레인(`DrainQueuedButtonClicks`), 단일 모달 가드, 비동기 시퀀스 번호(`opSeq`)·쿨다운 적용 | `src/common/saeot_safety.h`, `src/common/saeot_safety.cpp`, `src/common/saeot_config.cpp`, `src/common/saeot_updater.cpp`, `src/common/saeot_i18n.cpp`, `src/tray/main.cpp`, `src/cli/main.cpp`, `src/service/main.cpp`, `src/setup/main.cpp` |

### 51.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 자동화 스위트 (`saeot_tests.exe`)** | **x64 74/74 PASS · x86 74/74 PASS** (Qt/Perforce 96 DPI 100% 스케일 `margin=0` `GGO_METRICS`↔`ExtTextOutW` 0px 클리핑 회귀 테스트, `GM_ADVANCED` 변환 검증, `[Test 10]` 멀티스레드 INI/EBDT/업데이트 캐시/뮤텍스 동시성 테스트 포함) |

---

## 52. v1.5.9 업데이트 확인 창 버튼 가시성·중복 요청 차단 및 WinUI 지원 안내 정비 (`2026-12-16`)

### 52.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **업데이트 확인 창 초기 조회 데드락 해소 및 최신 버전 시 `지금 업그레이드` 버튼 제거** | `UpdateDialogState::phase` 초기값을 `UpdateDialogPhase::Idle`로 분리해 창 오픈 시 초기 GitHub Releases 조회가 정상 기동되도록 수정. `지금 업그레이드` 버튼은 기본 숨김·비활성 상태로 생성하고 실제 다운로드 가능한 상위 릴리스가 확인된 경우에만 노출하며, 최신 버전·확인 중·오류·패키지 미존재 상태에서는 완전히 숨기고 남은 3개 버튼(`다시 확인`, `릴리스 페이지 열기`, `닫기`)을 균형 있게 재배치 | `src/common/saeot_updater.h`, `src/tray/main.cpp` |
| **`지금 업그레이드` · `다시 확인` 다중 중복 요청 방지** | 단일 진실 공급원 정책(`EvaluateUpdateDialogPolicy`)을 도입해 조회·다운로드·설치기 기동 중 버튼 비활성화, `다시 확인` 3초 쿨다운 타이머(`kUpdateRecheckCooldownMs`), 업그레이드 실패/UAC 취소 후 2초 쿨다운(`kUpdateUpgradeCooldownMs`), 프로세스 내 원자적 슬롯(`g_app.upgradeOpInFlight`) + 설치기 기동 10초 유예(`g_app.upgradeLaunchedTick`) + 크로스-프로세스 뮤텍스(`kMutexUpgradeOpName`/`kMutexSetupInstanceName`)를 결합하고 `WM_COMMAND`에서 실제 가시·활성 상태 재검증 및 대기 클릭 소거 적용 | `src/common/saeot_updater.h`, `src/tray/main.cpp`, `tests/saeot_tests.cpp` |
| **WinUI 2 · WinUI 3 지원 범위 문서 및 io 페이지 보강** | WinUI 3, WinUI 2 / XAML Islands(파일 탐색기·메모장·Windows 터미널·설정), CIG/PPL 스토어 앱, WebView2, OS 핵심 보호 호스트별 적용 범위를 일반 사용자 눈높이 표와 FAQ로 정리해 레포 문서 및 GitHub Pages(한/영) 반영 | `docs/03-windows-font-apis.md`, `README.ko.md`, `README.md`, `FAQ.md`, `docs-site/features.html`, `docs-site/faq.html`, `docs-site/app.js` |

### 52.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 자동화 스위트 (`saeot_tests.exe`)** | **x64 75/75 PASS · x86 75/75 PASS** (`EvaluateUpdateDialogPolicy` 초기 `Idle` 조회, 최신 버전/확인 중/오류 시 `지금 업그레이드` 숨김, `지금 업그레이드`·`다시 확인` 쿨다운/진행 중/기동 유예 중복 요청 차단 회귀 테스트 포함) |

---

## 53. v1.6.0-beta.1 새옷 전체 UI 네이티브 C++/WinRT WinUI 3 (Self-Contained) 전면 개편 (`2026-12-17`)

### 53.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **네이티브 C++/WinRT WinUI 3 환경설정·미리보기 앱 전면 개편** | 기존 Win32 GDI `src/tray/main.cpp`를 Windows App SDK 1.7 기반 **Self-Contained C++/WinRT WinUI 3** (`/MT` 정적 CRT, `.NET`/외부 VC++ 런타임 0 의존성)으로 전면 재구현. `MicaBackdrop` + 확장 타이틀바(에메랄드 `옷` 배지·버전/상태 알약) + 좌측 `NavigationView` 5개 뷰(**렌더링·미리보기**, **EBDT 미러 캐시**, **진단·오류 로그**, **업데이트**, **일반·약관**)와 업그레이드 후 재시작 프로세스 `ContentDialog` 제공. `MacOSFreeTypeEngine` → `WriteableBitmap` 네이티브 DPI 1:1 라이트/다크 분할 실시간 미리보기 및 `EvaluateUpdateDialogPolicy` 최신 버전 버튼 숨김·중복 요청 차단 100% 반영 | `src/ui/SaeotWinUI.vcxproj`, `src/ui/App.xaml*`, `src/ui/MainWindow.*`, `src/ui/TrayBackend.*`, `src/ui/winmain.cpp`, `src/ui/SaeotWinUI.rc` |
| **WinUI 3 설치·업그레이드·제거 마법사 & 단일 부트스트래퍼** | 공유 설치 코어(`saeot_setup_core`)를 분리하고 `saeot_setup.exe`를 경량 UAC 부트스트래퍼로 전환. 내장 LZMS 페이로드(`RCDATA #101`)를 `%TEMP%`에 스테이징해 관리자 토큰을 상속한 WinUI 3 `SetupWindow`(`--setup-wizard`)를 실행함으로써 WinUI 3 런타임 중복 없이 대화형 3단계 설치·조용한 설치(`/S`, 약관 표시 + 자동 동의)·업그레이드·대화형 제거를 모두 WinUI 3로 통일 | `src/setup/setup_core.h`, `src/setup/setup_core.cpp`, `src/setup/main.cpp`, `src/ui/SetupWindow.*` |
| **통합 멀티-아키텍처 빌드·패키징 및 회귀 검증** | `scripts/build.ps1`에서 CMake(`/MT` 코어·훅·서비스·CLI·부트스트래퍼)와 MSBuild WinUI 3(`x64`/`x86`/`arm64`, VS 2022 `v143` · VS 2026 `v145` 자동 감지)를 일괄 빌드·패키징하도록 통합하고, `saeot_tray.exe` WinUI 3 `asInvoker`+`Microsoft.UI.Xaml` SxS 매니페스트 및 `setup_core` CLI 파서 검증 테스트 추가 | `CMakeLists.txt`, `scripts/build.ps1`, `.gitignore`, `tests/saeot_tests.cpp` |

### 53.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 자동화 스위트 (`saeot_tests.exe`)** | **x64 76/76 PASS · x86 76/76 PASS** (WinUI 3 `asInvoker` + `Microsoft.UI.Xaml` SxS 매니페스트 검증, `setup_core` CLI/경로 안전성 검증, `x64`/`x86` `MainWindow`·`SetupWindow` 실구동 및 Per-Monitor V2 DPI 스크린샷 검증 완료) |

---

## 54. v1.6.0 정식 릴리즈 — WinUI 3 반응형 UI·다국어 버튼 줄바꿈·광학 미세 조정 가이드·트레이 메뉴 간소화 및 백그라운드 업데이트 알림 (`2026-12-17`)

### 54.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **다국어 버튼·텍스트 잘림 완전 해소 (`WrapPanel` + 자동 줄바꿈)** | 커스텀 WinUI 3 `SaeotWinUI.WrapPanel` 컨트롤(`MeasureOverride`/`ArrangeOverride`)을 도입하고 모든 설정창·설치 마법사·업그레이드 완료 대화상자의 버튼에 `TextWrapping="Wrap"` 래퍼(`SetButtonLabel`)와 토글 헤더 래퍼(`SetToggleHeader`)를 적용해 언어별 문장 길이 차이로 버튼 문자열이 잘리지 않도록 개선 | `src/ui/WrapPanel.idl`, `src/ui/WrapPanel.h`, `src/ui/WrapPanel.cpp`, `src/ui/MainWindow.xaml*`, `src/ui/SetupWindow.xaml*`, `src/ui/SaeotWinUI.vcxproj` |
| **반응형 설정창 리사이즈 대응 (`Auto` 네비게이션 + 3단계 그리드 리플로우)** | `NavigationView`를 `PaneDisplayMode="Auto"`(`Expanded` ≥ 820dp / `Compact` 아이콘 레일 460~819dp)로 전환하고 창 너비에 따라 2열 ↔ 1열 자동 전환, `EBDT`·`진단` 테이블 가로 스크롤 보호, `진단` 툴바·추적 로그 토글 행 분리 및 최소 창 크기(`PreferredMinimumWidth/Height`) 적용 | `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.h`, `src/ui/MainWindow.xaml.cpp` |
| **광학 미세 조정 알기 쉬운 항목명 및 상세 부연설명 카드화** | 기존 키 누락(`gui.lbl.stem` 등)을 해소하고 4개 광학 항목(**획 굵기 보강**, **감마 곡선**, **라이트 모드 글자 대비**, **다크 모드 글자 대비**)을 각각 알기 쉬운 제목·실시간 수치 배지·슬라이더·상세 동작 설명이 포함된 카드로 구성(한/영 `saeot_i18n.cpp` 및 `lang/*.lang` 완비) | `src/common/saeot_i18n.cpp`, `lang/ko.lang`, `lang/en.lang`, `src/ui/MainWindow.xaml*` |
| **트레이 메뉴 간소화 및 설정창 오픈 시 백그라운드 업데이트 탭 알림** | 시스템 트레이 메뉴의 `설정 및 미리보기...`를 `설정`으로 변경하고 진단·약관·긴급복구·일시중지 메뉴를 제거(상태 헤더 · `설정` · 업데이트 시 `업데이트(vX.Y.Z)...` · `새옷 완전히 끄기`로 정돈, `Ctrl+Alt+Shift+F12` 단축키 유지). 설정창 오픈 시 비차단 백그라운드 업데이트 체크를 자동 수행하고 새 버전 존재 시 좌측 **업데이트** 탭에 `AttentionValueInfoBadgeStyle` 배지와 툴팁을 즉시 표시하며 탭 진입 시 대기 없이 바로 결과 반영 | `src/ui/TrayBackend.cpp`, `src/ui/MainWindow.xaml*`, `src/common/saeot_i18n.cpp` |
| **WinUI 3 정식 릴리즈 (`v1.6.0`) 통합 배포 및 i18n 회귀 검증** | `v1.6.0-beta.1` WinUI 3 전면 개편과 반응형·사용성 개선을 `master` 정식 릴리즈(`v1.6.0`)로 승격하고, WinUI 3 UI 전체 `i18n` 키 누락을 원천 차단하는 자동화 테스트(77개) 및 README·보안·GitHub Pages 안정판 링크 갱신 | `CMakeLists.txt`, `src/common/saeot_shared.h`, `scripts/build.ps1`, `tests/saeot_tests.cpp`, `README*.md`, `SECURITY.md`, `docs-site/*` |

### 54.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 자동화 스위트 (`saeot_tests.exe`)** | **x64 77/77 PASS · x86 77/77 PASS** (WinUI 3 UI `i18n` 키 351개 0건 누락 자동 검증, 광학 미세 조정 카드·반응형 리사이즈(`1060dp`/`580dp`/`480dp`) 라이브 캡처 검증 완료) |

---

## 55. v1.6.1 설정 창 업데이트 탭 및 스크롤 뷰 반응형 레이아웃 정렬 수정 (`2026-12-17`)

### 55.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **WinUI 3 `ScrollViewer` 우측 밀림·잘림 버그 수정** | `ScrollViewer`에 직접 `Padding`과 내부 `StackPanel MaxWidth`를 함께 지정할 때 발생하는 `ScrollContentPresenter` 가로 오프셋 밀림 현상을 해소하기 위해 `ScrollViewer` 내부에 좌측 정렬 반응형 `Grid`(`ColumnDefinition Width="*" MaxWidth="980"` + `Auto`) 컨테이너를 도입(**업데이트 · 렌더링 · 일반 · 하단 액션 바** 전체 통일) | `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.cpp` |
| **업데이트 탭 Windows 11 설정 스타일 재구성** | 중앙에 떠 있던 `ComboUpdateChannel`을 반응형 2열→1열 설정 카드(`GridUpdChannelRow`)로 재배치하고, 상태별 아이콘 배지·진행률·액션 버튼(`지금 업그레이드`·`다시 확인`·`릴리스 페이지 열기`)을 상단 상태 히어로 카드에 통합. 중복 오류 문구와 원시 URL 노출을 정리하고 채널 안내 설명(`gui.upd.channel_desc`) 추가 | `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.cpp`, `src/common/saeot_i18n.cpp`, `lang/ko.lang`, `lang/en.lang`, `tests/saeot_tests.cpp` |

### 55.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 자동화 스위트 (`saeot_tests.exe`)** | **x64 77/77 PASS · x86 77/77 PASS** (`1060×840`, `1420×860`, `680×720`, `480×640` 4개 창 크기 라이브 스크린샷 교차 검증 완료) |

---

## 56. v1.6.2 내장 플랫폼 심볼 폰트("Saeot Symbols") — 애플 로고 · 애플 키보드 · 닌텐도 버튼 · 리눅스 턱스 펭귄 (`2026-12-17`)

### 56.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **자체 생성 벡터 TrueType 폰트 (`saeot_symbols.ttf`)** | 외부 저작권 폰트 없이 C++로 표준 TrueType SFNT(`OS/2`, `cmap` Format 4+12, `gasp=0x000A`, `glyf` 2차 베지어 외곽선 + CW/CCW 자동 와인딩 정규화)를 생성해 `%ProgramData%\saeot\fonts\saeot_symbols.ttf`(비관리자 폴백 `%LOCALAPPDATA%\saeot\fonts`)에 AppContainer/LPAC RX ACL로 배치(`C:\Windows\Fonts` 무수정). 지원 기호: **애플 로고**(`U+F8FF`/`U+F302`/`U+F179`), **애플 키보드 28종**(`⌘ ⌥ ⌃ ⇧ ⇪ ⌫ ⌦ ⎋ ⏎ ↩ ⌅ ⌤ ⇥ ⇤ ⇞ ⇟ ↖ ↘ ⌧ ⏏ ⏻ ⏼ ⏽ ⏾ ⭘ ␣ ⎈ ⌨`), **닌텐도 Switch 채움/외곽선 & DS/3DS 66종**(`A/B/X/Y/L/R/ZL/ZR/SL/SR/D-Pad/+/-/Home/Capture/Stick/L3/R3/Circle Pad/Joy-Con/Pro`), **리눅스 턱스 펭귄 4종**(`U+F17C`/`U+F31A`/`U+E712`/`U+F033D`) | `src/common/saeot_symbols_font.h`, `src/common/saeot_symbols_font.cpp`, `CMakeLists.txt` |
| **전 계층 폴백 연동 (DirectWrite · DWriteCore · FreeType · GDI)** | ① `dwrite.dll` & `DWriteCore.dll`의 `IDWriteFontFallback::MapCharacters`/`IDWriteFontFallback1::MapCharacters` 훅으로 Chrome/Edge(브라우저 프록시 → CIG 렌더러)·Firefox·Skia·Qt 지원 ② `IDWriteFontFallbackBuilder` + `CreateTextFormat`/`CreateTextLayout`/`CreateGdiCompatibleTextLayout`/`IDWriteFactory6::CreateTextFormat` 연동으로 Notepad·WinUI 3·Windows Terminal·Office·D2D 완벽 지원(기본 아이콘 폰트 `Segoe Fluent Icons`/`Segoe UI Symbol` 원본 100% 보존) ③ `MacOSFreeTypeEngine` `kFbSaeotSymbols` 슬롯 및 GDI `ExtTextOutW`/타이틀바/실시간 미리보기 통합 | `src/hook/dwrite_hook.cpp`, `src/hook/hook_state.h`, `src/hook/gdi_hook.cpp`, `src/engine/macos_freetype_engine.h`, `src/engine/macos_freetype_engine.cpp`, `src/ui/TrayBackend.cpp` |
| **활성화 연동 생명주기 & 완전 원복** | 새옷 활성화(`ApplyMacOSFriendlyDesktopSmoothing` / `saeot_svc` 시작·재개) 시에만 등록·활성화되며, 일시 중지·긴급 복구·종료·제거(`RestoreNativeWindowsSettings` / `scripts/restore-native.ps1`) 시 레지스트리(`Fonts` 및 `FontLink\SystemLink`)·GDI 폰트 리소스·DirectWrite 폴백 훅이 즉시 순정으로 원복 | `src/common/saeot_safety.cpp`, `src/service/main.cpp`, `scripts/restore-native.ps1` |

### 56.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 자동화 스위트 (`saeot_tests.exe`)** | **x64 82/82 PASS · x86 82/82 PASS** (전체 101개 코드포인트 FreeType 16px/48px 래스터·시각 컨택트 시트 검수 + DirectWrite `MapCharacters`/`IDWriteFontFallback1`/`IDWriteTextLayout` ON/OFF 및 기본 아이콘 폰트 보존 실증) |

---

## 57. v1.6.3 애플 로고(`U+F8FF` ``) 렌더링 근본 해결 — 읽기 전용 SFNT 심볼 보강 미러 · `CreateFontFace` 훅 · FontCache ACL (`2026-12-17`)

### 57.1 원인 분석
- **PUA(`U+F8FF` ``) 크로스-폰트 폴백 차단**: Chromium/Edge/Electron(CIG 샌드박스 렌더러) 및 DirectWrite 기본 폴백 경로는 `U+E000–F8FF` 사설 영역(PUA) 코드포인트에 대해 일반 폰트(`Segoe UI`, `Malgun Gothic`, `Arial`, `Jetendard` 등)에서 별도 폰트로 자동 폴백하지 않아, Windows 내 어떤 기본 폰트에도 매핑되지 않은 애플 로고 `U+F8FF`(``)가 두부(`□`)로 표시되던 문제.
- **Windows `FontCache` 서비스 권한 및 세션 등록 누락**: `saeot_symbols.ttf` 및 상위 데이터 폴더에 `NT AUTHORITY\LOCAL SERVICE`(`S-1-5-19`)와 `Everyone`(`S-1-1-0`) 읽기 권한이 빠져 있었고, 관리자 활성화 시 `HKCU\...\Fonts` 키를 삭제해 재로그인 없이 현재 세션의 Windows 11 `FontCache`가 `"Saeot Symbols"`를 즉시 인덱싱하지 못하던 문제.

### 57.2 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **Windows `FontCache` · 샌드박스 ACL & 이중 등록** | `GrantAppContainerReadExecuteAcl()`에 `S-1-5-19`(`LOCAL SERVICE`) 및 `S-1-1-0`(`Everyone`) 읽기/실행 권한 추가, 상위 데이터 디렉터리까지 일관 적용. `ActivateSaeotSymbolsFont()`에서 `HKLM`+`HKCU` 이중 등록 유지 및 트레이 초기화 시 사용자 세션 폰트 리소스 동기화 | `src/common/saeot_safety.cpp`, `src/common/saeot_symbols_font.cpp`, `src/ui/TrayBackend.cpp` |
| **읽기 전용 SFNT 심볼 보강 미러 (`AugmentTrueTypeBufferWithSaeotSymbols`)** | `C:\Windows\Fonts`를 전혀 수정하지 않고 `%ProgramData%\saeot\ebdt_cache\`·`unhint_cache\`에 생성하는 읽기 전용 단일 TrueType 미러에 **호스트 폰트에 누락된 Saeot Symbols 글리프만** 업엠(UPEM) 스케일 정규화하여 안전하게 추가(`BuildCmapFormat4Compact()`로 28K+ 글리프 CJK 폰트 `malgun.ttf`도 Format 4 64KB 한도 준수, 기존 글리프·`cmap` Format 14 UVS·`vmtx`/`vhea` 100% 보존, 아이콘/이모지/가변/심볼 폰트 자동 제외). 애플 로고 코드포인트 `U+E711`/`U+F0035` 추가 지원 | `src/common/saeot_symbols_font.h`, `src/common/saeot_symbols_font.cpp`, `src/common/saeot_config.cpp`, `src/service/main.cpp` |
| **DirectWrite `CreateFontFace` & Chromium 미러 리다이렉트** | `IDWriteFont::CreateFontFace`, `IDWriteFontFaceReference::CreateFontFace`/`CreateFontFaceWithSimulations` 훅 연동으로 데스크톱 DirectWrite·WinUI·Firefox UI에서 즉시 `U+F8FF`(``) 표시 및 비활성 시 즉각 원복. Chromium/Edge/Electron 브라우저 프록시(`IDWriteLocalFontFileLoader`)가 `EnsureSymbolAugmentedFontCopy()` 미러를 CIG 렌더러에 안전하게 전달하도록 확장 | `src/hook/dwrite_hook.cpp` |
| **자동화 테스트 & 브라우저 실증 강화** | `Test 11`에 `segoeui.ttf` + `malgun.ttf`(28K+ CJK) SFNT 보강 FreeType/DirectWrite 교차 검증, `IDWriteFont::CreateFontFace` ON(`gid!=0`)/OFF(`gid==0`) 원복, `U+E711`/`U+F0035` 및 아이콘 폰트 보호 검증 추가 | `tests/saeot_tests.cpp` |

### 57.3 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 자동화 스위트 (`saeot_tests.exe`)** | **x64 83/83 PASS · x86 83/83 PASS** (실제 `segoeui.ttf`/`malgun.ttf` SFNT 보강 OTS·FreeType·DirectWrite 교차 검증 통과) |
| **실제 브라우저(CIG 샌드박스 Chrome) 렌더링 실증** | `"Segoe UI", "Malgun Gothic", sans-serif` 및 `"Jetendard", "Segoe UI", sans-serif` 환경에서 별도 `"Saeot Symbols"` CSS 지정 없이 ``(U+F8FF/U+F302/U+F179/U+E711/U+F0035), `⌘⌥⌃⇧⎋`, `ⒶⒷⓍⓎ🏠📷`, `🐧` 정상 렌더링 시각 검증 완료 (Firefox Level-9 콘텐츠 샌드박스는 OS Win32k Lockdown 정책을 존중하며 UI/주소창 및 CSS `"Saeot Symbols"`·비-PUA 기호 자동 폴백 지원) |

---

## 58. v1.6.4 업데이트 페이지 `지금 업그레이드` 버튼 미표시(`WrapPanel` 레이아웃 무효화 버그) 해결 및 상태 전환 보강 (`2026-12-17`)

### 58.1 원인 분석
- **WinUI 3 커스텀 `WrapPanel`의 `Collapsed` 자식 `Measure()` 생략 버그**: `WrapPanel::MeasureOverride()`가 `Visibility::Collapsed`인 자식(`BtnUpgradeNow`)에 대해 `child.Measure()` 호출을 건너뛰면서 XAML 내부 `IsMeasureDirty` 플래그가 최초 레이아웃 이후에도 계속 `true`로 남아 있었습니다. 이후 업데이트 페이지가 열린 상태에서 비동기 업데이트 조회가 완료되어 `BtnUpgradeNow`가 `Collapsed → Visible`로 전환될 때, WinUI 3 `CUIElement::InvalidateMeasure()`가 이미 `IsMeasureDirty == true`인 자식을 보고 부모 `WrapPanel`로 무효화를 전파하지 않고 조기 반환해 버튼이 화면 밖 `(∞, ∞)` 상태로 사라지는 문제가 발생했습니다.

### 58.2 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **`WrapPanel::MeasureOverride` 레이아웃 불변식 수정** | 모든 자식에 대해 항상 `child.Measure(childConstraint)`를 먼저 호출한 뒤 `Collapsed` 여부를 분기하도록 수정하여 `IsMeasureDirty` 체인이 끊어지지 않도록 근본 해결(전체 설정 창·설치 마법사의 모든 `WrapPanel`에 일괄 적용) | `src/ui/WrapPanel.cpp` |
| **업데이트 페이지 액션 바 & 상태 복구 보강** | ① `UpdActionWrap` 명명 및 `BtnUpgradeNow` 가시성 전환 시 방어적 `InvalidateMeasure()`/`InvalidateArrange()` 연동 ② 다운로드 실패 시 `지금 업그레이드` 버튼을 유지해 2초 쿨다운 후 즉시 재시도 가능하도록 개선 ③ 설치기 실행 후 사용자가 취소·종료하면 `Launching` 상태에서 자동으로 `Available` 상태로 복구되도록 타이머 감시 추가 ④ 비캐시 상태로 업데이트 페이지 직행 시 중복 GitHub API 요청 방지 및 외부 채널 변경 동기화 보강 | `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.cpp` |

### 58.3 검증 결과

| 항목 | 결과 |
|---|---|
| **비캐시 `Checking → Available` 라이브 UIA·스크린샷 실증** | 재현 조건(비캐시 Beta & Release 채널에서 `PageUpdates` 최초 `Collapsed → Visible` 전환)에서 수정 전 `BtnUpgradeNow Rect=(∞,∞,-∞x-∞)` → 수정 후 `Rect=(1509,692,201x52) Off=False En=True`로 정상 표시 시각 검증 완료 |
| **Release 빌드 & 전체 자동화 스위트 (`saeot_tests.exe`)** | **x64 83/83 PASS · x86 83/83 PASS** |

---

## 59. v1.6.5 전 환경 플랫폼 기호 일관 렌더링 근본 해결 — OpenType 가변 폰트(`gvar`/`HVAR`) · `.ttc` 컬렉션 · HKCU 섀도우 미러 · FontCache 동기 플러시 (`2026-12-17`)

### 59.1 원인 분석
- **개발 PC vs 클린 Windows 11 PC 환경 불일치**: 개발 환경에 설치된 Nerd Font(`Jetendard` 등)가 일부 기호를 우연히 커버했던 반면, 일반 클린 Windows 11 PC에서는 다음 5가지 구조적 공백으로 인해 브라우저(Firefox·Chrome·Edge) 및 시스템 전반에서 `v1.6.2`~`v1.6.3` 플랫폼 기호가 두부(`□`)로 표시되었습니다:
  1. **OpenType 가변 폰트(`SegUIVar.ttf`, `CascadiaMono.ttf`, `CascadiaCode.ttf`) 및 TrueType 컬렉션(`.ttc`: `gulim.ttc`, `YuGothR.ttc`, `meiryo.ttc`, `msyh.ttc`, `cambria.ttc` 등) 미보강**: 기존 `AugmentTrueTypeBufferWithSaeotSymbols()`가 단일 정적 `.ttf`만 지원하여 Windows 11 기본 UI/CJK/터미널 핵심 폰트가 통째로 제외되었습니다.
  2. **언훅 브라우저 샌드박스(Firefox Win32k Lockdown Level 9 / Chromium·Edge CIG) 접근 공백**: 기존 `ebdt_cache`/`unhint_cache` 경로 리다이렉트는 훅이 적용된 프로세스에만 작동하여, 언훅 상태의 Firefox 콘텐츠 프로세스 및 사전 기동된 Chromium/Edge 렌더러는 원본 `C:\Windows\Fonts\*`만 읽었습니다.
  3. **커스텀 `IDWriteFontFallbackBuilder` 및 GDI `DrawTextW`/Uniscribe 키보드 업그레이드 누락**: WinUI 3/XAML/RichEdit/Windows Terminal의 커스텀 폴백 객체와 GDI `DrawTextW`(`ETO_GLYPH_INDEX`)가 `Segoe UI Symbol`의 구형 단색 키보드 기호를 그대로 출력했습니다.
  4. **Windows 11 `FontCache` 교차 프로세스 동기 플러시 및 비관리자 디렉터리 ACL 미비**: `HKCU\...\Fonts` 변경 후 `FontCache` 공유 섹션(`checkForUpdates=FALSE`)이 즉시 갱신되지 않거나, 비관리자 `saeot_tray.exe`가 `%ProgramData%\saeot\sym_fonts`에 미러를 생성하지 못했습니다.

### 59.2 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **전 포맷 SFNT 심볼 보강 (`TTF` + 가변 폰트 `gvar`/`HVAR` + `.ttc` 컬렉션)** | `RebuildGvarForAppendedGlyphs()`(32-bit 오프셋 안전 업그레이드 + 추가 정적 심볼 0-델타 패딩), `RebuildHvarForAppendedGlyphs()`(암시적 1:1 및 명시적 `DeltaSetIndexMap` 모두 지원), `AugmentTrueTypeCollectionWithSaeotSymbols()`(공유 `glyf`/`loca` 테이블 중복 제거 포함)를 구현하여 `SegUIVar`, `CascadiaMono/Code`, `gulim/batang/YuGoth*/meiryo/msyh/msjh/simsun/cambria.ttc` 등 Windows 11 핵심 전 포맷을 축·기존 글리프 100% 보존 상태로 안전 보강 | `src/common/saeot_symbols_font.h`, `src/common/saeot_symbols_font.cpp`, `src/common/saeot_config.cpp` |
| **읽기 전용 `%ProgramData%\saeot\sym_fonts\` HKCU 섀도우 미러 & 동적 CJK 감지** | `C:\Windows\Fonts`를 전혀 수정하지 않고 Windows 11 핵심 48종 폰트 및 `HKLM\...\Fonts`에 등록된 대체 CJK/웹 폰트(`Gulim/Batang/Dotum`, `Noto Serif KR`, `NanumGothic`, `Pretendard` 등)의 읽기 전용 심볼 보강 미러를 `HKCU\...\Fonts`에 `(saeot)` 라벨로 등록·관리(매니페스트 기반 원본 경로 역추적 `ResolveOriginalPathForSymbolMirror()`로 Chromium/Edge `unhint_cache`/`ebdt_cache` 파이프라인과 완전 호환) | `src/common/saeot_symbols_font.cpp`, `src/hook/dwrite_hook.cpp` |
| **Windows 11 `FontCache` 교차 프로세스 동기 플러시 & 전원/재부팅 상태 보존** | `ActivateSaeotSymbolsFont()`/`DeactivateSaeotSymbolsFont()`에서 `AddFontResourceW`/`RemoveFontResourceW` win32k 세대 펄스 + 실제 `\saeot\sym_fonts\` 경로 기반 `FontCache` 교차 프로세스 검증으로 ON 즉시 반영·OFF 즉시 100% 순정 원복 보장. `saeot_svc`(`SERVICE_CONTROL_SHUTDOWN` + `WM_QUERYENDSESSION`/`WM_ENDSESSION`) 및 `TrayBackend`에서 OS 정상 재부팅/로그오프 시 활성 상태 유지(명시적 끄기/중지/제거 시에는 무조건 완전 원복). `EnsureSaeotDataDirectoryAcls()`로 `(OI)(CI)` 상속 ACL 일괄 적용 및 `scripts/restore-native.ps1`의 `.NET RegistryKey.DeleteValue` 전환 | `src/common/saeot_safety.h`, `src/common/saeot_safety.cpp`, `src/common/saeot_symbols_font.cpp`, `src/service/main.cpp`, `src/ui/TrayBackend.h`, `src/ui/TrayBackend.cpp`, `src/setup/setup_core.cpp`, `scripts/restore-native.ps1` |
| **DirectWrite 커스텀 폴백 · `.ttc` 대체 페이스 · GDI `DrawTextW` 키보드 업그레이드** | `IDWriteFontFallbackBuilder::CreateFontFallback` 훅 추가로 WinUI 3/XAML/RichEdit/Terminal 커버, `CreateSymbolAugmentedReplacementFace()` `.ttc` 컬렉션 인덱스 지원, `Segoe UI Symbol`/`Yu Gothic`/`MS Gothic`/`Cambria Math`의 구형 애플 키보드 기호를 DirectWrite 및 GDI `DrawTextW`(`LookupSaeotKeyboardCodepointForGlyph`) 모두에서 깔끔한 `Saeot Symbols` 벡터로 자동 업그레이드 | `src/hook/dwrite_hook.cpp`, `src/hook/gdi_hook.cpp`, `src/engine/macos_freetype_engine.h`, `src/engine/macos_freetype_engine.cpp` |

### 59.3 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 자동화 스위트 (`saeot_tests.exe`)** | **x64 86/86 PASS (3회 연속 확정) · x86 86/86 PASS** — Static TTF + Variable Font(`SegUIVar`/`CascadiaMono` 가변 축 보존) + `.ttc`(`gulim`/`YuGothR`/`cambria` 전 서브페이스) + `IDWriteFontFallbackBuilder` + 언훅 `FontCache` ON & 외부 자식 프로세스(`--check-fontcache-clean`) OFF 교차 검증 100% 통과 |
| **실제 멀티 브라우저 · 네이티브 · OFF 원복 시각 실증** | **Chrome 159 (CIG)** 16/16 행 100% 완벽(`@font-face`, 기본 폰트, `Segoe UI Variable`, CJK `.ttc`, 순수 폴백 포함) · **Edge 159 (CIG)** 16/16 행 100% 완벽 · **언훅 Firefox 162 (Win32k Lockdown Lv.9)** 명시적/`system-ui` 전 스택 100% 완벽 · **GDI `ExtTextOutW`/`DrawTextW` + DirectWrite OS + WinUI 3 `DWriteCore.dll`** 전 행 정상 출력 · **OFF 즉시 원복**(언훅 Firefox hexbox 복귀, `HKCU` 잔여 0개, 외부 `checkForUpdates=FALSE` `withF8FF=0`, `C:\Windows\Fonts` 무수정) 시각 확인 완료 |

---

## 60. v1.6.6 WPF(`RaiDrive`) 글꼴 처리 충돌 및 `NVIDIA App` / GPU 오버레이 호환성 근본 해결 (`2026-12-17`)

### 60.1 원인 분석
1. **WPF(`RaiDrive`) 첫 텍스트 렌더링 직후 강제 종료 (4중 원인 규명)**:
   - **`HKLM\...\Fonts` 및 `HKLM\...\FontLink\SystemLink` 절대 경로 오염**: `v1.6.2`~`v1.6.5`의 관리자 `saeot_svc.exe`가 `HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Fonts`와 `HKLM\...\FontLink\SystemLink` 17개 기본 폰트 항목에 절대 경로(`C:\ProgramData\saeot\fonts\saeot_symbols.ttf`)를 기록했습니다. Windows 순정 `HKLM` 글꼴/FontLink 키는 상대 파일명만 허용하며, WPF(`PresentationCore` / `MS.Internal.FontCache`)는 `HKLM` 절대 경로를 만나는 순간 첫 글자 렌더링 시점에 `ArgumentException` / 치명적 예외로 즉시 종료될 수 있습니다.
   - **WPF `IDWriteFontFace` 무단 교체(`TagFontCreateFontFace`)**: `dwrite_hook.cpp`가 WPF의 `IDWriteFont::CreateFontFace` 반환값까지 `DWRITE_FACTORY_TYPE_SHARED` 기반 `sym_fonts\` 페이스로 바꿔치기하여, WPF의 `IDWriteFont` ↔ `IDWriteFontFace`(`FontUri`/`GlyphCount`) 불변식과 `ISOLATED` 커스텀 글꼴 컬렉션(`MahApps.Metro`/앱 번들 아이콘 폰트)을 깨뜨리고 앱 전용 `.ttf` 파일까지 런타임 재작성했습니다.
   - **WPF + WebView2 호스트 오분류(`EmbeddedBrowserWebView.dll`)**: `RaiDrive`처럼 WebView2를 임베딩한 WPF 앱이 로드하는 COM 호스트 DLL(`EmbeddedBrowserWebView.dll`)이 `HasChromiumCoreModuleLoaded()` / `IsCurrentProcessCigChromiumBrowser()`에 포함되어 있어, WPF 호스트 프로세스가 CIG Chromium 브라우저로 오인되고 `IDWriteLocalFontFileLoader` 스트림/경로 리다이렉트가 WPF 내부에서 작동했습니다(실제 WebView2 Chromium 프로세스는 `msedgewebview2.exe`).
   - **SFNT 미러 구조·검증·`Zone.Identifier` 방어 보강**: 대용량 CJK 폰트에서 Format 4 `cmap` 생략 가능성, `glyf` 4바이트 정렬·`hhea` `minLSB`/`minRSB`/`xMaxExtent` 미갱신, DirectWrite 실파서 사전 검증 부재, NTFS `:Zone.Identifier`(Mark-of-the-Web) ADS 정리 미비를 모두 보완했습니다.
2. **`NVIDIA App` / GPU 오버레이 충돌**:
   - 필수 제외 목록이 구형 `nvdisplay.container.exe`/`atieclxx.exe`만 포함하여, CEF + DXGI/Vulkan 오버레이를 사용하는 `NVIDIA App.exe`, `NVIDIA Overlay.exe`, `NVIDIA Share.exe`, `NVIDIA Web Helper.exe`, `nvcontainer.exe`, `nvcplui.exe`, `NVIDIA Broadcast.exe`, `AMD Adrenalin`, `Intel Arc Control`, `RTSS`/`MSI Afterburner` 및 하위 프로세스에 훅 DLL이 주입되어 충돌이 발생했습니다.

### 60.2 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **`HKLM` 순정 보존 & 업그레이드 자동 치유** | `ActivateSaeotSymbolsFont()`에서 `HKLM\...\Fonts` 및 `HKLM\...\FontLink\SystemLink` 절대 경로 기록을 완전히 제거하고 기존 `v1.6.2`~`v1.6.5` 잔여 항목을 자동 삭제. 플랫폼 기호 등록·섀도우는 Windows 10/11 공식 절대경로 키인 `HKCU\...\Fonts`로 일원화하고 구버전 잔여 `(saeot)` 항목 자동 정리 | `src/common/saeot_symbols_font.h`, `src/common/saeot_symbols_font.cpp` |
| **WPF 런타임 감지 & WebView2 호스트 분리** | `IsCurrentProcessWpfRuntime()`(`wpfgfx_*`/`PresentationNative_*`/`DirectWriteForwarder.dll`) 추가 및 `LdrRegisterDllNotification` 무효화 연동. `EmbeddedBrowserWebView.dll`을 Chromium/CIG 브라우저 판별에서 제거하고 WPF 프로세스에서는 `IDWriteLocalFontFileLoader` 리다이렉트 및 `TrySubstituteSymbolAugmentedFontFace` 페이스 교체를 완전 우회. 비-WPF 페이스 대체도 시스템/사용자 폰트 디렉터리(`\windows\fonts\`, `\microsoft\windows\fonts\`)로 엄격 제한 | `src/common/saeot_process_probe.h`, `src/common/saeot_process_probe.cpp`, `src/hook/dwrite_hook.cpp`, `src/hook/dllmain.cpp` |
| **SFNT 강화 · DirectWrite 사전 검증 게이트 · `Zone.Identifier` 제거** | `ValidateSfntBufferWithDirectWrite()`(`DWRITE_FACTORY_TYPE_ISOLATED` + `IDWriteInMemoryFontFileLoader` 전 페이스 `Analyze`+`CreateFontFace`+`GetGlyphCount>0` 검증) 추가 및 `sym_fonts`/`ebdt_cache`/`unhint_cache` 저장 전 게이트 적용. `sym_fonts` 캐시 솔트 v3 상향, `glyf` 4바이트 패딩, `hhea` 메트릭 갱신, 단계적 갭 압축 Format 4 `cmap` 필수화, 서드파티 아이콘 팩(`FontAwesome`/`MaterialDesign`/`FluentIcons`/`MahApps`/`Nerd` 등) 제외, `:Zone.Identifier` ADS 자동 제거. `CreateSaeotRenderingParamsFromFactory0`의 `OrigForTarget` 매칭 및 `glyphIndices` 널 가드 보강 | `src/common/saeot_symbols_font.cpp`, `src/common/saeot_config.cpp`, `src/hook/dwrite_hook.cpp` |
| **`NVIDIA App` / GPU 오버레이 전 경계 원천 차단** | `IsGpuOverlayProcessName()`(NVIDIA App/Overlay/Share/Web Helper/Broadcast/Control Panel/Container, AMD Adrenalin, Intel Arc, RTSS/Afterburner 38종) 및 `IsGpuOverlayProtectedImagePath()`(설치 경로 세그먼트 14종) 추가. `IsMandatoryExcludedProcess`, `injector.cpp`(단일 주입·BFS·전체 스캔·부모 트리 `IsDescendantOfGpuOverlayProcess`), `process_hook.cpp`(조기 APC), `dllmain.cpp`(`DllMain`·초기화) 전 구간에 일괄 적용 | `src/common/saeot_config.h`, `src/common/saeot_config.cpp`, `src/service/injector.cpp`, `src/hook/process_hook.cpp`, `src/hook/dllmain.cpp` |

### 60.3 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 자동화 스위트 (`saeot_tests.exe`)** | **x64 89/89 PASS · x86 89/89 PASS** — `NVIDIA App`/GPU 오버레이 프로세스·경로 제외, `ValidateSfntBufferWithDirectWrite` 유효/손상 게이트, 서드파티 아이콘 폰트 필터, `ActivateSaeotSymbolsFont` 후 `HKLM` 100% 순정 유지 및 `HKCU` 언훅 `FontCache` ON/OFF 교차 검증 모두 통과 |
| **실제 WPF (.NET 4.8 & .NET 8.0 + `pack://` + `EmbeddedBrowserWebView.dll`) 라이브 실증** | 신규 `saeot_hook64.dll` 주입 상태에서 `.NET 4.8`(dwrite-first & hook-first) 및 `.NET 8.0` WPF 창 렌더링과 `EmbeddedBrowserWebView.dll` 동시 로드 테스트 모두 `GlyphTypeface.FontUri` 무변조(`C:/WINDOWS/FONTS/...`), `EXIT=0`, `saeot_errors.jsonl` 오류 0건 확인 |

---

## 61. v1.7.0 전 Windows 11 시스템 UI 타 OS 전용 기호 완전 지원 및 `RaiDrive`/`NVIDIA App`/GPU 오버레이 활성 렌더링(Safe Font-Only Mode) (`2026-12-18`)

### 61.1 원인 분석
1. **불특정 Windows 11 시스템 UI에서 타 OS 전용 기호(``·`⌘⌥⌃⇧`·닌텐도 버튼·리눅스 펭귄) 누락 (5중 원인 규명)**:
   - **Win32 GDI / Uniscribe `ScriptShape` 101~103개 `.notdef`(GID=0) 손실**: 탐색기·메뉴·대화상자·ListView·TreeView·ComCtl32·RichEdit·WinForms(`DrawTextW`/`DrawThemeTextEx`)는 GDI `C:\Windows\Fonts`를 직접 조회하는 Uniscribe `ScriptShape`/`ScriptShapeOpenType` 단계에서 누락된 103개 기호를 즉시 `GID=0`(네모 박스)으로 변환하여, `ScriptTextOut`/`ExtTextOutW` 훅에 도달하기 전에 코드포인트 정보가 소실되었습니다. 또한 Windows 기본 `FontLink` 대상인 `Segoe UI Symbol`(`seguisym.ttf`)은 103개 중 88개(애플 키보드 28 + 닌텐도 PUA 60)와 코드포인트가 겹쳐 닌텐도 버튼 자리에 엉뚱한 Metro 아이콘을 출력했습니다.
   - **WinUI 3 / `DWriteCore.dll` 커스텀 `IDWriteFontFallback` 비가상 내부 디스패치**: WinUI 3 XAML·메모장·터미널 등이 `IDWriteFontFallbackBuilder::CreateFontFallback()`으로 생성한 커스텀 폴백은 `DWriteCore.dll` 내부에서 공용 COM `MapCharacters` 가상 테이블을 거치지 않고 직접 호출되어 75개 PUA 기호가 네모 박스로 남았습니다.
   - **가변 폰트(`SegUIVar.ttf`, `Bahnschrift`, `CascadiaMono/Code`) 실시간 치환 누락**: `CreateSymbolAugmentedReplacementFace()`가 `HasVariations() == TRUE`인 폰트를 무조건 우회하여, 로그인 시점부터 실행 중이던 셸 UI 프로세스가 `SegUIVar.ttf` 원본을 유지하는 경우 기호가 누락되었습니다.
   - **시스템 UI 기본 폰트 섀도우 목록 미포함**: `Microsoft Sans Serif`(`micross.ttf`), `Bahnschrift`(`bahnschrift.ttf`), `SansSerifCollection.ttf`, `SitkaVF`, `Segoe UI` 전체 웨이트(`Black`/`Light Italic`/`Semilight Italic`/`Semibold Italic`) 등 주요 시스템 UI 폰트가 `kCoreShadowSpecs`에서 빠져 언훅 시스템 UI(`SystemSettings`, `Taskmgr`, Store 앱 등)에서 75개 PUA가 누락되었습니다.
   - **모노크롬 폴백 패밀리 보정 범위 부족**: `Segoe UI Emoji`(비-`FE0F` 텍스트 시퀀스) 및 `Malgun Gothic` 폴백(비-기본 패밀리 시) 화살표/키보드 기호(`↖↘⌨⏏`)가 업그레이드되지 않았습니다.
2. **`RaiDrive`, `NVIDIA App`, GPU 오버레이에서 새옷 폰트 렌더링을 끄지 않고 안정화**:
   - 기존 `v1.6.6`에서는 충돌 방지를 위해 `NVIDIA App`/`NVIDIA Overlay`/`AMD Adrenalin`/`Intel Arc`/`RTSS`/`MSI Afterburner` 전체를 주입 제외했으나, 실제 충돌 원인은 폰트 렌더링(GDI/DirectWrite) 자체가 아니라 (a) 비렌더링 Chromium/CEF 서브프로세스(`--type=gpu-process`, `--type=utility`, `--type=crashpad-handler`) 주입, (b) DXGI/Vulkan 프레젠트 중 `d2d1.dll` 훅 충돌, (c) `CreateProcessW` 조기 APC가 CEF 샌드박스 브로커/게임 런처를 간섭, (d) 투명/프레임리스 오버레이 창(`WS_EX_LAYERED`/`WS_EX_TRANSPARENT`) 타이틀바 훅 간섭, (e) 비-CIG CEF(`libcef.dll`) 내부의 불필요한 `IDWriteLocalFontFileLoader` 경로 리다이렉트 및 샌드박스 렌더러 내 win32k/GDI 프로브였습니다.

### 61.2 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **GPU/오버레이/CEF/WPF 활성 렌더링 (Safe Font-Only Mode)** | `NVIDIA App`/`NVIDIA Overlay`/`NVIDIA Share`/`NVIDIA Web Helper`/`NVIDIA Broadcast`/`nvcplui.exe`/`AMD Adrenalin`/`Intel Arc Control`/`RTSS`/`MSI Afterburner`를 필수 제외 목록에서 **제거**하고, UI 텍스트가 전혀 없는 순수 드라이버 데몬(`IsHeadlessGpuDriverDaemonName`)만 제외. `IsCurrentProcessSafeFontOnlyUi()`를 도입해 GPU/오버레이/CEF(`libcef.dll`, `nvspcap*`, `rtsshooks*`, `gameoverlayrenderer*`)에서는 **GDI + DirectWrite + GDI+ macOS FreeType 폰트 렌더링을 100% 활성 유지**하고 충돌 원인인 D2D/CreateProcess/Titlebar 훅만 선택적으로 생략. `IsNonRenderingChromiumSubprocessCommandLine`/`Pid`로 `--type=gpu-process`/`utility`/`crashpad-handler`만 제외하고 `--type=renderer`와 메인 UI는 정상 렌더링. `IsCurrentProcessChromiumBrowserForEbdtRedirect()`를 CIG 브라우저(`chrome.dll`/`msedge.dll`)로 엄격 한정하고, 샌드박스 렌더러 내 GDI/디스크 프로브를 생략하며 `titlebar_hook.cpp`에서 `WS_EX_LAYERED`/`WS_EX_TRANSPARENT` 창을 제외 | `src/common/saeot_config.h`, `src/common/saeot_config.cpp`, `src/common/saeot_process_probe.h`, `src/common/saeot_process_probe.cpp`, `src/service/injector.cpp`, `src/hook/process_hook.cpp`, `src/hook/dllmain.cpp`, `src/hook/d2d_gdiplus_hook.cpp`, `src/hook/titlebar_hook.cpp` |
| **GDI / Uniscribe 전 시스템 UI 센티널 파이프라인** | `gdi32full.dll`/`usp10.dll`의 `ScriptShape`, `ScriptShapeOpenType`, `ScriptPlace`, `ScriptPlaceOpenType`, `ScriptFreeCache` 훅 추가. 누락된 103개 타 OS 기호 및 `Segoe UI Symbol` 폴백(닌텐도 PUA 60 + 애플 키보드 28)을 센티널 글리프(`0xFD00..0xFDFD`, 서로게이트 꼬리 `0xFDFE`)로 전달해 `ScriptPlace*`에서 정확한 `Saeot Symbols` 폭과 `pABC`를 계산하고 `ScriptTextOut`/`ExtTextOutW`에서 macOS FreeType 벡터로 렌더링(OFF 전환·폴백 시 자동 `0` 정화). `MacOSFreeTypeEngine::LookupSaeotSymbolCodepointForGlyph()` 추가 | `src/hook/gdi_hook.cpp`, `src/engine/macos_freetype_engine.h`, `src/engine/macos_freetype_engine.cpp` |
| **`DWriteCore.dll`/WinUI 3 커스텀 폴백 3단계 체이닝 & 가변 폰트 실시간 치환** | `TagFallbackBuilderCreate`에서 모든 앱 커스텀 `IDWriteFontFallback`을 `[28 애플 키보드 → Saeot Symbols] → [원본 커스텀 폴백(Segoe Fluent Icons 등 보존)] → [75 PUA → Saeot Symbols]` 3단계로 체이닝하고 `DWriteCore.dll` `ISOLATED` 팩터리 프로브 추가. `CreateSymbolAugmentedReplacementFace()` 및 신규 `IDWriteFontResource::CreateFontFace`(슬롯 13) 훅으로 `SegUIVar.ttf`/`Bahnschrift`/`CascadiaMono` 등 가변 폰트의 실시간 `wght`/`opsz` 축 값을 100% 보존하며 심볼 치환 | `src/hook/dwrite_hook.cpp` |
| **Windows 11 시스템 UI 섀도우 대폭 확장 (`kCoreShadowSpecs`)** | `Segoe UI` 전 웨이트(Black/Italic/Light/Semilight/Semibold), `SansSerifCollection.ttf`, `Microsoft Sans Serif`(`micross.ttf`), `Bahnschrift`, `SitkaVF`, `Lucida Console`, `Lucida Sans Unicode`, `Cascadia*Italic`, `Consolas` 전 웨이트, CJK Light/ExtB 및 Office/Win32 UI 폰트(총 90여 종)를 `HKCU` 안전 섀도우에 포함(모두 `ValidateSfntBufferWithDirectWrite` 사전 검증, `HKLM` 100% 순정 유지) | `src/common/saeot_symbols_font.cpp` |

### 61.3 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 자동화 스위트 (`saeot_tests.exe`)** | **x64 92/92 PASS · x86 92/92 PASS** — GPU/오버레이/`NVIDIA App`/`RaiDrive` 활성 렌더링(Safe Font-Only Mode) 및 `--type=gpu-process`/`utility`/`crashpad` 필터, 가변 폰트 실시간 `wght=700` 축 보존 치환, 커스텀 `IDWriteFontFallbackBuilder` 3단계 체이닝(Fluent Icons PUA 보존 + 0 TOFU), GDI Uniscribe `ScriptShape`/`ScriptPlace`/`DrawTextW` 0 TOFU 및 OFF 정화, `HKCU` 언훅 `FontCache` ON/OFF 검증 모두 통과 |
| **실시간 시스템 UI 103기호 전수 감사 (`sysui_symbol_audit.exe`)** | **`DWrite.dll`(훅/언훅)·`DWriteCore.dll`(훅/언훅, 기본 & WinUI 커스텀 폴백)·GDI/Uniscribe `ScriptShape`** 전 파이프라인(16개 Windows 11 시스템 UI 폰트 × 103기호) **TOFU 0개(100% 출력)** 실증 |
| **WPF(`RaiDrive`) · WebView2 호환성 재검증** | 신규 `saeot_hook64.dll` 주입 상태에서 `.NET 4.8`, `.NET 8.0`, `pack://` + `EmbeddedBrowserWebView.dll` 동시 로드 모두 `CONTENT_RENDERED_OK` · `EXIT=0` · `HKCU` 잔여 0개 확인 |

---

## 62. v1.7.1 임의 설치 폰트·Google 가변 폰트·Qt/사전캐시·래스터 폰트 전면 타 OS 전용 기호 지원 및 바이너리 아이콘 팩 호환성 방패 (`2026-12-18`)

### 62.1 배경 및 원인 분석
- `C:\Windows\Fonts` 전체 179개 `.ttf`/`.ttc` 파일을 전수 감사한 결과 다음 5가지 사각지대가 확인되었습니다:
  1. **Google Fonts / fonttools 가변 폰트(`NotoSansKR-VF.ttf`, `Inter VF`, `Roboto VF`, `Pretendard VF` 등) `HVAR` 확장 거부**: `RebuildHvarForAppendedGlyphs()`가 `advanceWidthMappingOffset == 0`인 암묵적 1:1 매핑에서 `rowBytes > 0`인 `ItemVariationData`를 거부하고 `lsbMappingOffset`/`rsbMappingOffset`을 미지원하여 `NotoSansKR-VF.ttf` 등 현대적 가변 폰트가 증강 대상에서 누락되었습니다.
  2. **사용자 개별 설치 폰트(`HKCU\...\Fonts`) 및 비핵심 `HKLM` 폰트 미포함**: 기존 `CollectOrBuildCoreShadowMirrors()`는 `kCoreShadowSpecs` + 일부 접두어 24개만 섀도우하여 `Intel One Mono`, `Comic Sans MS`, `Impact`, `Nirmala UI`, `Gadugi`, `Palatino Linotype`, `Noto Sans/Serif KR` 및 `%LOCALAPPDATA%\Microsoft\Windows\Fonts`에 설치된 사용자 전용 폰트가 언훅 브라우저(Firefox Win32k Lockdown / Chrome·Edge CIG)에서 누락되었습니다.
  3. **이름 없는 아이콘/바코드/악보/Nerd 폰트 바이너리 보호 필요**: 전체 설치 폰트로 섀도우를 확장할 때 파일명 필터만으로는 비정형 파일명의 사설 아이콘 팩이나 바코드·악보·Nerd 폰트가 앱 UI 아이콘과 충돌할 위험을 100% 막을 수 없었습니다.
  4. **Qt GDI(`P4V`/`P4Merge`/`OBS`/`VLC`) `GetGlyphOutlineW`, 실행 중 Win32 앱의 사전 예열 `SCRIPT_CACHE`(`hdc == NULL`), 레거시 `Raster Fonts`(`Terminal`/`MS Sans Serif`), `Lucida Sans Unicode`·`Segoe UI Symbol` 폴백 누락**: `GetGlyphOutlineW`가 Uniscribe 센티널 글리프(`0xFD00..0xFDFE`)와 `Saeot Symbols` 폭 계산을 미지원했고, `PatchScriptShapeForSaeotSymbols_Impl`이 `hdc == NULL` 사전 예열 캐시를 조기 반환했으며, `Raster Fonts` 경로가 `IsEmojiCodepoint`를 `IsSaeotSymbolCodepoint`보다 먼저 검사했습니다.
  5. **구버전 `sym_fonts\` 캐시 누적**: 과거 버전(v1/v2 솔트)에서 생성된 고아 미러 파일이 정리되지 않아 디스크를 중복 점유했습니다.

### 62.2 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **Google/fonttools 가변 폰트 `HVAR` 완전 지원** | `RebuildHvarForAppendedGlyphs()`의 Branch A(`awOff == 0`)에서 `rowBytes > 0`인 `ItemVariationData`에 제로 델타 행을 제자리(테이블 끝) 또는 안전한 끝단 재배치(`itemVariationDataOffsets[0]` 갱신)로 확장하고, 선택적 `lsbMappingOffset`/`rsbMappingOffset` `DeltaSetIndexMap`도 공통 헬퍼로 0-델타 클램핑 지원. 모든 결과 버퍼는 `ValidateSfntBufferWithDirectWrite()`로 사전 검증 | `src/common/saeot_symbols_font.cpp` |
| **바이너리 `cmap` 아이콘 팩 호환성 방패** | `AugmentTrueTypeBufferWithSaeotSymbols()`에 바이너리 수준 2중 가드 추가: (1) ASCII 대/소문자 또는 주요 문자(한글·한자·가나·키릴·그리스·아랍·히브리·데바나가리)가 20자 미만인 이름 없는 아이콘/바코드/악보/장식 폰트 자동 거부, (2) `U+E000..U+F8FF` PUA가 500개 이상이면서 Saeot PUA와 40개 이상 충돌하는 이름 없는 대형 Nerd/아이콘 팩 자동 거부. 파일명 차단 목록에도 `barcode`/`qrcode`/`powerline`/`braille`/`bravura`/`petaluma`/`mscore`/`symbola`/`glyphicons`/`webicon` 추가 | `src/common/saeot_symbols_font.cpp` |
| **전 설치 폰트 3단계 안전 `HKCU` 섀도우 & 고아 캐시 자동 정리** | `CollectOrBuildCoreShadowMirrors()`를 **Tier 1(Windows 11 핵심 90여 종) → Tier 2(`HKCU\...\Fonts` 사용자 설치 폰트 전체, 원본 레지스트리 값 무수정·비활성화 시 완벽 보존) → Tier 3(`HKLM\...\Fonts` 나머지 적격 폰트 전체, 용량 오름차순 최대 300개 / 40MB 상한)**로 확장. `PruneStaleSymbolMirrors()`를 추가해 60초 이상 경과한 구버전/고아 `*_sym_*.ttf/ttc` 및 `.tmp.*` 파일을 자동 정리(`C:\Windows\Fonts`·`HKLM\...\Fonts`·`HKLM\...\FontLink\SystemLink` 100% 무수정 유지) | `src/common/saeot_symbols_font.cpp` |
| **GDI `GetGlyphOutlineW` · 사전 예열 `ScriptShape(NULL)` · 래스터 폰트 · 폴백 정교화** | `RenderGdiGlyphOutline_Impl`에서 `kSaeotSentinelZero`·`DecodeSaeotSentinelGlyph` 및 직접 BMP 심볼 폴백(`U+F8FF`/`U+E0E0`/`U+2318`/`U+F17C`)과 FreeType `gmCellIncX` 계산을 지원하고, OFF 폴스루 시 센티널을 `0`으로 정화. `PatchScriptShapeForSaeotSymbols_Impl`에서 `hdc == NULL` 사전 예열 `SCRIPT_CACHE`의 확정 `.notdef(GID=0)` 심볼을 안전하게 센티널로 치환. `Raster Fonts` 경로에 `preferSaeotSymbol` 우선순위 적용. `Lucida Sans Unicode`를 GDI/DirectWrite 키보드 폴백 업그레이드 대상에 추가하고, DirectWrite `TagFallbackMapChars0/1`에서 `Segoe UI Symbol` 폴백 히트 시 닌텐도 PUA 포함 전체 Saeot 심볼 업그레이드(명시적 기본 폰트 지정 시 보존) | `src/hook/gdi_hook.cpp`, `src/hook/dwrite_hook.cpp` |

### 62.3 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 자동화 스위트 (`saeot_tests.exe`)** | **x64 96/96 PASS · x86 96/96 PASS** — `NotoSansKR-VF.ttf` 가변 `HVAR` 증강·축 보존, 바이너리 아이콘 팩 가드(`SegoeIcons`/`segmdl2`/`marlett`/`SaeotSymbols`), `GetGlyphOutlineW`(직접 BMP + 센티널 GID) 및 사전 예열 `ScriptShape(NULL)`, 사용자 `HKCU` 폰트 섀도우 및 비활성화 시 원본 완벽 보존 포함 전 항목 통과 |
| **시스템 전체 179개 `.ttf`/`.ttc` 전수 감사 (`audit_all_fonts.exe`)** | **적격 171/171 (100.0%) 증강 성공 · DirectWrite 검증 통과 (`augFail=0`, `dwFail=0`, 1.12초)**, 고아 캐시 정리로 `sym_fonts\` 897.6MB(338개) → 459.5MB(172개) 경량화 |
| **언훅 비핵심 13개 폰트 & 시스템 UI · WPF(`RaiDrive`) 라이브 검증** | `Noto Sans KR`·`Noto Serif KR`·`Intel One Mono`·`Comic Sans MS`·`Impact`·`Nirmala UI`·`Gadugi`·`Palatino Linotype`·`Gabriola`·`Segoe Print`·`Jetendard`·`Leelawadee UI`·`Ebrima` **언훅 DirectWrite 103/103 매핑(TOFU 0)**, `sysui_symbol_audit.exe` 0 TOFU, 172개 섀도우 활성 상태에서 **WPF `.NET 4.8` / `.NET 8.0` / Pack-URI + WebView2 모두 `EXIT=0`** |

---

## 63. v1.7.2 Firefox `@font-face` 웹폰트(`meeco.kr` `Pretendard, sans-serif` 등) Apple 로고·PUA 기호 미출력 해결 및 `SharedFontList` `cmap` 오염 수정 (`2026-12-18`)

### 63.1 원인 분석
Firefox에서 `https://meeco.kr`(본문 및 상단 검색창 `.in_global_search`)에 Apple 로고(``, `U+F8FF`)·리눅스 펭귄(`U+F17C`)이 Chrome과 달리 `[F8FF]` 네모 박스로 표시되던 원인이 **2중 구조**임을 Gecko 소스 코드(`gfxTextRun.cpp`, `gfxDWriteFontList.cpp`, `SharedFontList.cpp`) 분석 및 실제 Firefox 162 캡처로 규명했습니다:
1. **Firefox `SharedFontList` 교차 프로세스 `cmap` 오염 (`dwrite_hook.cpp`)**: Firefox 메인 프로세스(`firefox.exe`, `saeot_hook64.dll` 주입됨)가 언훅 `-win32kLockedDown` 탭 프로세스와 공유하는 `SharedFontList`를 생성할 때 `IDWriteFont::CreateFontFace()`를 호출합니다. 기존 `TrySubstituteSymbolAugmentedFontFace*`가 메인 프로세스에서 원본 `C:\Windows\Fonts\malgun.ttf`(`mIndex=2`)를 `malgun_sym`으로 치환해 버려, `mIndex=2`의 공유 `mCharacterMap`에 `U+F8FF=true`가 기록되었습니다. 그 결과 언훅 탭 프로세스가 `mIndex=3`(`malgun_sym`)로 넘어가지 않고 원본 `mIndex=2`(`malgun.ttf`, `GID=0`)를 열어 TOFU가 발생했습니다.
2. **Firefox Gecko의 W3C CSS Fonts Level 4 제네릭 패밀리 PUA 차단 (`gfxTextRun.cpp:3419` · `gfxPlatformFontList.cpp:885`)**: `meeco.kr`처럼 `font: 13px 'Pretendard', sans-serif;`와 같이 **원격 `@font-face` 웹폰트 뒤에 `sans-serif` 등 제네릭 패밀리만 지정된 경우**, Firefox는 `if (t.generic != StyleGenericFontFamily::None && IsPUA(aCh)) return false;` 및 `SkipFontFallbackForChar(PUA)`로 인해 `Malgun Gothic`/`Arial` 섀도우에 `U+F8FF`가 존재하더라도 의도적으로 건너뛰어 `[F8FF]`를 출력합니다(Chrome Blink는 `sans-serif` 및 DirectWrite `MapCharacters` 폴백을 허용).

### 63.2 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **Firefox `SharedFontList` `cmap` 오염 방지** | `IsCurrentProcessGeckoBrowser()`(`mozglue.dll`/`xul.dll` 및 `firefox`/`waterfox`/`librewolf`/`floorp`/`zen`/`thunderbird`)를 공개하고 `TrySubstituteSymbolAugmentedFontFace` / `3` / `5`에서 Gecko 런타임을 제외. 메인·언훅 탭 프로세스 모두 원본 `mIndex=2`의 정직한 `cmap`을 보고 자연스럽게 `HKCU` 섀도우 `mIndex=3`으로 진행 | `src/common/saeot_process_probe.h`, `src/common/saeot_process_probe.cpp`, `src/hook/dwrite_hook.cpp` |
| **비파괴 Gecko `@font-face` PUA 브리지 (`userContent.css` + `user.js`)** | `ActivateSaeotSymbolsFont()` / `DeactivateSaeotSymbolsFont()`에서 활성 Gecko 프로필(`prefs.js` 존재 프로필만 대상)의 `chrome/userContent.css` 및 `user.js`에 마커(`SAEOT-SYMBOLS-BEGIN..END`)로 구분된 사용자 원본 `@font-face` PUA 75종(`local('Saeot Symbols')`, `font-weight: 100 900`, `normal`/`italic`) 규칙을 원자적 동기화·완전 제거. **DirectWrite에 로컬 설치된 패밀리는 자동 제외**해 로컬 폰트 가림(shadowing)을 원천 차단하고, 사용자 원본 우선순위 덕에 웹폰트 자체 글리프(`Pretendard`의 `U+E0E0` 등) 및 아이콘 폰트는 100% 보존 | `src/common/saeot_symbols_font.h`, `src/common/saeot_symbols_font.cpp` |
| **자동화 테스트 보강** | `tests/saeot_tests.cpp`에 Gecko PUA 브리지(기존 사용자 CSS/`user.js` 바이트 단위 보존·로컬 설치 폰트 자동 제외·멱등성·비활성화 시 빈 파일/`chrome\` 정리) 검증 추가 및 Snap 구역 커서 위치에 독립적인 Mixed-DPI 대기 루프 보강 | `tests/saeot_tests.cpp` |

### 63.3 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 자동화 스위트 (`saeot_tests.exe`)** | **x64 96/96 PASS · x86 96/96 PASS** (Gecko PUA 브리지 보존/제외/정리 및 `SharedFontList` 포함 전 항목 통과) |
| **실제 Firefox 162 `https://meeco.kr` 상단 검색창(`.in_global_search`) 전/후 비교** | 수정 전 `Apple [F8FF] Mac ⌘ Linux [F17C]` → 수정 후 **`Apple  Mac ⌘ Linux 🐧`** 정상 출력(`Pretendard` 본문 및 `XEIcon` 아이콘 100% 보존, 게시글 작성/제출 없이 읽기 전용 검증) |

---

## 64. v1.7.3 크로미움 계열 브라우저 주소표시줄(Omnibox) · 탭 제목 · Views UI 타 OS PUA 기호(``·닌텐도·리눅스 펭귄) 렌더링 해결 (`2026-12-18`)

### 64.1 원인 분석
Chrome 159·Edge 159 등 크로미움 계열 브라우저의 웹 본문에서는 ``(`U+F8FF`)·닌텐도 버튼(`U+E000..E124`)·리눅스 펭귄(`U+F17C`, `U+F033D`)이 정상 출력되지만, **주소 입력 표시줄(Omnibox)·탭 제목·북마크 바 등 Chromium Views UI**에서는 표준 유니코드 키보드 기호(`⌘⌥⌃⇧`)만 정상 출력되고 PUA 기호 전부가 깨진 물음표 다이아몬드(`◆?`, `U+FFFD` Replacement Character)로 표시되는 현상을 Chromium 소스(`ui/gfx/render_text.cc`) 및 실제 바이너리 분석으로 규명했습니다:
- **Chromium `ui/gfx/render_text.cc::ReplaceControlCharacter()`의 Windows PUA 일괄 `U+FFFD` 치환**: Chromium Views의 모든 텍스트 렌더링 경로(`RenderText::UpdateLayoutText()`)는 텍스트가 HarfBuzz·Skia·DirectWrite에 도달하기 **이전** 단계에서 각 코드포인트에 대해 `ReplaceControlCharacter()`를 실행합니다. macOS 빌드(`#if BUILDFLAG(IS_MAC)`)에서는 `0xF8FF`(Apple 로고)를 명시 예외로 통과시키지만, Windows 빌드(`#if BUILDFLAG(IS_WIN)`)에서는 Xbox 컨트롤러 PUA 13개(`0xF093..0xF096`, `0xF108..0xF10E`, `0xEECA`, `0xEDE3`)만 예외로 통과시키고, 나머지 `u_charType(cp) == U_PRIVATE_USE_CHAR(17)` 전부를 `0xFFFD`로 강제 치환해 버렸습니다.
- **현대 Skia `SkFontMgr_DirectWrite::onMatch()` 경로(`IDWriteFontSet1::CreateFontFace`) 보강**: 최신 Skia는 `IDWriteFontSet4::GetMatchingFonts()` → `IDWriteFontSet1::CreateFontFace()`(슬롯 24)로 기본 UI 폰트를 인스턴스화하므로 해당 슬롯에도 심볼 증강 페이스 치환을 연결해야 합니다.

### 64.2 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **Chromium `RenderText::ReplaceControlCharacter` 전용 호출지점 훅 (`chromium_pua_hook`)** | ICU `u_charType`를 전역 수정하지 않고, 비샌드박스 크로미움 브라우저 코어 모듈(`chrome.dll`·`msedge.dll`·`vivaldi.dll`·`opera_browser.dll`·`whale.dll`·`brave.dll`·`chromium.dll`) 내 `ReplaceControlCharacter()`의 단일 `call u_charType` 호출 지점만 구조적 바이트코드 스캔(유일성 `matchCount==1` 게이트) + 11개 유니코드 상수 SEH 수학적 자가검증 후 W^X(`PAGE_EXECUTE_READ`) 근거리 트램펄린으로 안전 패치. `codepoint < 0xE000`은 2명령어 직행 패스트패스, `>= 0xE000`은 새옷 활성 중 명시적 Saeot PUA 기호 75종에 한해 `U_OTHER_SYMBOL(27)`을 반환하고 모든 제어 문자·비-Saeot PUA는 100% 순정 `u_charType`에 위임. `HKCU\Software\saeot\ChromiumRvaCache`에 빌드별 RVA를 캐시해 재실행 시 `<0.1ms`(2페이지 접근), 최초 신버전 실행 시에도 1MB 순차 파일 스캔 백그라운드 워커로 브라우저 워킹셋 오염 0. 새옷 OFF 시 즉시 순정 복귀 및 언로드/제거 시 원본 4바이트 `rel32` 원자적 복원·캐시 정리 | `src/hook/chromium_pua_hook.h`, `src/hook/chromium_pua_hook.cpp`, `src/hook/dllmain.cpp`, `src/common/saeot_process_probe.cpp`, `src/setup/setup_core.cpp`, `CMakeLists.txt` |
| **`IDWriteFontSet1::CreateFontFace` 훅 추가** | `HookFactoryVTableOnce`에 `IDWriteFontSet1::CreateFontFace`(슬롯 24) 후킹을 추가해 Skia `onMatch()` 경로에서도 기본 UI/Omnibox 폰트가 심볼 보강 미러를 즉시 사용하도록 보강(WPF/Gecko/샌드박스 안전 제외 유지) | `src/hook/dwrite_hook.cpp` |
| **자동화 회귀 테스트 추가** | `tests/saeot_tests.cpp`에 구조적 스캐너(유일 매칭·중복 거부·손상 거부) 및 실시간 호출 지점 패치/패스트패스/슬로우패스/비-Saeot PUA·제어문자 보존/ON·OFF 전환/바이트 단위 언패치 복원 테스트 추가 | `tests/saeot_tests.cpp` |

### 64.3 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 자동화 스위트 (`saeot_tests.exe`)** | **x64 98/98 PASS · x86 98/98 PASS** — Chromium `RenderText` PUA 호출지점 스캐너·패치·ON/OFF·언패치 포함 전 항목 100% 통과 |
| **실제 Chrome 159 & Edge 159 주소표시줄(Omnibox) · 탭 제목 시각 실증** | Chrome 159(`chrome.dll` 63ms 최초 스캔 → `HKCU` 캐시 히트) & Edge 159(`msedge.dll` 40ms) **모두** 탭 제목(`Apple  Mac ⌘ Nin Ⓐ Tux 🐧`) 및 주소표시줄(`Apple  Mac ⌘⌥⌃⇧ Nin ⒶⒷⓍⓎ Tux 🐧 🐧 NonSaeot:◆?`)에서 Saeot 기호 전종 선명 출력 + 비-Saeot PUA(`U+E999`) 순정 `◆?` 유지 실증 |
| **WPF(`RaiDrive`) 호환성 재검증** | 신규 `saeot_hook64.dll` 주입 상태에서 `.NET 4.8` & `.NET 8.0` WPF `FontUri` 순정 유지 · `EXIT=0` 재확인 |


---

## 65. v1.7.4 Windows 11 ARM64 실행 오류(`KakaoTalk` x64 Prism · `AIXHost` ACG · `GameInputRawInputProxy` · `MixedRealityPairingHelper`) 근본 해결 및 ARM64 훅 엔진 W^X 하드닝 (`2026-12-18`)

### 65.1 원인 분석
Windows 11 ARM64 환경에서 제보된 `saeot_errors.jsonl` 7건(4개 프로세스)의 근본 원인을 분석한 결과 다음 4가지 구조적 원인을 규명했습니다:
1. **`kakaotalk.exe` (`load_library_returned_null` → `inject_retries_exhausted`) — Windows 11 ARM64 `IsWow64Process2` 64-on-64 에뮬레이션 오판**: Windows 11 ARM64에서 `IsWow64Process2()`는 32비트 WoW64가 아닌 x64 Prism 에뮬레이션 및 ARM64EC 프로세스에도 `procMachine = IMAGE_FILE_MACHINE_UNKNOWN(0)`을 반환합니다. 그 결과 ARM64 `saeot_svc.exe`가 x64 Prism으로 실행 중인 `KakaoTalk.exe`를 네이티브 `"arm64"`로 오분류해 `saeot_hookarm64.dll`을 주입 시도하면서 `LoadLibraryW`가 `NULL`을 반환하고 5회 재시도 오류를 기록했습니다.
2. **`AIXHost.exe` (`dwrite_hook_install_failed`, `MH_CreateHook(DWriteCreateFactory) status 9` = `MH_ERROR_MEMORY_ALLOC`) — ACG(`ProcessDynamicCodePolicy::ProhibitDynamicCode`) 미감지**: Windows 11 Copilot+ / ARM64의 `AIXHost.exe` 등은 커널 **임의 코드 가드(ACG, `ProhibitDynamicCode = 1`)**를 활성화해 동적 실행 페이지(`VirtualAlloc(..., PAGE_EXECUTE_*)` / `VirtualProtect(..., PAGE_EXECUTE_*)`)를 `ERROR_DYNAMIC_CODE_BLOCKED`로 차단합니다. 기존 `QueryProcessKernelSandboxBlock()`은 CIG·Win32kLockdown·Untrusted·PPL만 검사하고 ACG를 검사하지 않았으며, `arm64_hook.cpp`는 훅마다 `PAGE_EXECUTE_READWRITE` 페이지를 할당했습니다.
3. **`GameInputRawInputProxy.exe` · `MixedRealityPairingHelper.exe` (`modules: ""`, `load_library_returned_null` → `inject_retries_exhausted`) — 비가시 헤드리스 프록시 · `MitigationOptIn` · LPAC 폴더 탐색 ACL**: 두 프로세스는 가시 창과 폰트 프레임워크(`dwrite`/`d2d`/`gdi+`/`qt`/`chromium`/`wpf`)가 전혀 없는 헤드리스 입력/페어링 브로커였으나, `IsGeneralizedGuiOrFontProcess()`의 느슨한 `kFontModShellUi` 분기와 `postMods == kFontModNone` 검사(전이 로드된 `gdi32.dll` 때문에 거짓)로 인해 주입·5회 재시도가 발생했고, 설치 폴더(`installDir`) 자체의 `S-1-15-2-1`/`S-1-15-2-2`(LPAC) ACL 및 `ProcessSignaturePolicy::MitigationOptIn` 검사가 빠져 있었습니다.
4. **ARM64 네이티브 훅 엔진(`arm64_hook.cpp`) 안정성 보강 필요**: `PAGE_EXECUTE_READWRITE` 페이지 제거(W^X), 4B `B` / 12B `ADRP+LDR+BR` IAT 스텁 추적, 프롤로그 내부 분기 재매핑, `LDRSW`/SIMD 리터럴 재배치 및 형제 스레드 일시 정지(`CONTEXT::Pc` 보정) 필요.

### 65.2 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **Windows 11 정확한 런타임 머신 판별 & 교차 아키텍처 전략** | `GetProcessInformation(ProcessMachineTypeInfo)` 우선 조회 + `IsWow64Process2`/PE 헤더 폴백 기반 `QueryProcessRuntimeMachine()` 및 `ClassifyTargetHookStrategy()` 도입. ARM64 호스트에서 네이티브 ARM64(`0xAA64`)·x86 WoW64(`0x014C`)·x64 Prism/ARM64EC(`0x8664`)을 정확히 구분하고, x64/ARM64EC 에뮬레이션 프로세스는 호환되지 않는 `saeot_hookarm64.dll` 주입이나 ARM64X COM vtable 크래시 없이 `Info` 로그(`inject_skipped_cross_arch`)로 즉시 정착(시스템 `Avalon.Graphics` 보정 유지). `process_hook.cpp` 조기 APC 및 `saeot_cli diagnose`에도 동일 적용 | `src/common/saeot_process_probe.h`, `src/common/saeot_process_probe.cpp`, `src/service/injector.cpp`, `src/hook/process_hook.cpp`, `src/cli/main.cpp` |
| **커널 ACG(`ProhibitDynamicCode`) & `MitigationOptIn` 감지** | `HasDynamicCodeProhibition()` 및 `KernelSandboxBlockReason::DynamicCodeProhibited`(`ACG/ProhibitDynamicCode`) 추가, `HasCodeIntegrityGuard()`에 `sig.MitigationOptIn` 포함. 주입 전(`saeot_svc`)·훅 초기화 직전(`dllmain.cpp`)·`dwrite_hook.cpp` 3단계에서 ACG 프로세스(`AIXHost.exe` 등)를 오류 없이 깔끔하게 건너뛰고 `saeot_cli diagnose`에 `ACG (Avalon)` 표시 | `src/common/saeot_process_probe.h`, `src/common/saeot_process_probe.cpp`, `src/hook/dllmain.cpp`, `src/hook/dwrite_hook.cpp`, `src/cli/main.cpp` |
| **LPAC/AppContainer 디렉터리 ACL & 헤드리스 프록시 정제** | `saeot_setup`·`saeot_svc`·자가 복구 경로에서 훅 DLL뿐 아니라 상위 설치 디렉터리에도 `S-1-15-2-1`/`S-1-15-2-2`(LPAC) RX ACL 부여. `IsGeneralizedGuiOrFontProcess()`에서 비가시 헤드리스 `kFontModShellUi` 오탐 분기를 제거하고, `gameinputrawinputproxy.exe`/`gameinputredistservice.exe`/`gameinputsvc.exe`/`mixedrealitypairinghelper.exe`를 헤드리스 브로커 제외 목록에 추가. `LoadLibraryW == NULL` 시 LPAC 토큰·무가시창/무폰트프레임워크 프로세스를 `Info`로 정착하고, 예기치 않은 오류에는 `FormatProcessMitigationDiagSummary()` 상세 메타데이터 기록 | `src/service/injector.cpp`, `src/service/main.cpp`, `src/setup/setup_core.cpp`, `src/common/saeot_config.cpp`, `src/common/saeot_process_probe.cpp` |
| **네이티브 ARM64 훅 엔진 W^X 및 안전 패치 전면 보강 (`arm64_reloc.h` · `arm64_hook.cpp`)** | 크로스플랫폼 테스트 가능한 `arm64_reloc.h` 분리(`ADRP`/`ADR`/`B`/`BL`/`CBZ`/`B.cond`/`B.AL`/`TBZ`/`LDR`/`LDRSW`/`LDR SIMD S·D·Q`/`PRFM` 재배치, 2패스 프롤로그 내부 분기 재매핑, 4B `B` 및 12B `ADRP+LDR+BR` IAT 스텁 추적). `arm64_hook.cpp`에 엄격한 W^X 트램펄린(`PAGE_READWRITE` → 1회 `PAGE_EXECUTE_READ` 봉인, 영구 RWX 0) 및 힙 할당 없는 형제 스레드 일시 정지 + `CONTEXT::Pc` 보정 적용 | `src/hook/arm64_reloc.h`, `src/hook/arm64_hook.cpp`, `CMakeLists.txt` |

### 65.3 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 자동화 스위트 (`saeot_tests.exe`)** | **x64 103/103 PASS · x86 103/103 PASS** — `[Test 12]` ARM64/x64 Prism/ARM64EC/x86 교차 아키텍처 매트릭스, 실제 OS 커널 ACG(`SetProcessMitigationPolicy(ProcessDynamicCodePolicy)`) 자식 프로세스 실증, 헤드리스 브로커 필터, 디렉터리+DLL `S-1-15-2-1`/`S-1-15-2-2` DACL 실검증, AArch64 스텁 추적 및 전체 명령어 재배치 검증 통과 |
| **GitHub Actions CI 3아키텍처(`x64`/`x86`/`arm64`) 엄격 빌드 (`-StrictArch`)** | ARM64 네이티브 컴파일(`saeot_hookarm64.dll`·`saeot_svc.exe`·`saeot_tray.exe`·`saeot_cli.exe`·`saeot_setup.exe`) 포함 3아키텍처 100% 성공 및 7개 릴리즈 아티팩트 배포 확인 |

---

## 66. v1.7.5 P4V·P4Merge·Qt 5/6 앱 타 OS 전용 기호(Apple 로고·Apple 키보드·Nintendo·Linux Tux) 완전 지원 (`2026-12-18`)

### 66.1 원인 분석
P4V·P4Merge 등 Qt 5/6 기반 Windows 애플리케이션(특히 96 DPI / 100% 배율 및 GDI/DirectWrite 혼용 경로)에서 애플 로고(`` `U+F8FF`/`U+F302`/`U+F179`/`U+E711`/`U+F0035`)·애플 키보드(`⌘⌥⌃⇧⎋` 등)·닌텐도 버튼(`ⒶⒷⓍⓎ` 등)·리눅스 펭귄(`🐧` `U+F17C`/`U+F31A`/`U+E712`/`U+F033D`)이 출력되지 않거나 `Segoe UI Symbol`의 잘못된 아이콘(`🗑 × < >`)으로 치환되던 근본 원인을 규명했습니다:
1. **Qt GDI(`QWindowsFontEngine`)의 `GetFontData` 직접 SFNT 파싱**: `Qt6Gui.dll` / `Qt5Gui.dll`은 Uniscribe(`usp10.dll`)를 사용하지 않고 GDI `GetFontData()`로 `'cmap'`·`'maxp'`·`'hhea'`·`'hmtx'`·`'head'`·`'loca'`·`'glyf'` 테이블을 직접 읽어 내장 HarfBuzz로 셰이핑합니다. Windows GDI `CreateFontW`는 `HKCU` 섀도우가 아닌 순정 `C:\Windows\Fonts\*.ttf`를 열므로 기본 폰트(`Segoe UI`·`Consolas`·`Malgun Gothic` 등) `'cmap'`에 Saeot 기호가 0개였고, 그 결과 Qt 5/96 DPI에서는 PUA가 토부(`□`)로 빠지거나 `Segoe UI Symbol` 폴백(`🗑 × < >`)으로 왜곡되었습니다.
2. **DirectWrite `IDWriteGdiInterop::CreateFontFaceFromHdc` 미후킹**: Qt의 `QWindowsFontEngineDirectWrite` / `QWindowsFontDatabase`가 `HDC`로부터 DirectWrite `IDWriteFontFace`를 생성할 때 호출하는 `IDWriteGdiInterop::CreateFontFaceFromHdc`(vtable 슬롯 6)가 기호 보강 치환 대상에서 빠져 있어 순정 시스템 폰트 페이스가 그대로 반환되었습니다.
3. **추가 GID 메트릭/윤곽 API 미대응**: `'cmap'`에 추가된 글리프 인덱스(`origGlyphCount <= gid < augGlyphCount`)를 Qt가 `GetCharWidthI`·`GetCharABCWidthsI`·`GetGlyphOutlineW(GGO_METRICS|GGO_GLYPH_INDEX)`로 조회할 때 순정 GDI는 범위 초과로 `GDI_ERROR`를 반환하므로 일관된 FreeType 메트릭 공급 및 OFF 전환 시 안전 정화가 필요했습니다.

### 66.2 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **DirectWrite `IDWriteGdiInterop::CreateFontFaceFromHdc` 후킹** | `IDWriteGdiInterop` vtable 슬롯 6(`CreateFontFaceFromHdc`)에 `TblGdiInteropCreateFaceFromHdc` 훅을 설치해 반환 페이스에 `HookFontFaceVTableIfNew` 및 `TrySubstituteSymbolAugmentedFontFace` 적용. `CreateFontFromLOGFONT`도 1회 프로빙해 `IDWriteFont::CreateFontFace` vtable을 확실히 후킹(`UninstallDirectWriteHooks` 대칭 해제 포함) | `src/hook/dwrite_hook.cpp` |
| **GDI 인메모리 SFNT 기호 보강 파이프라인 (`GetFontData` ↔ `ResolveGdiFont` 공유)** | `C:\Windows\Fonts`·`HKLM` 수정 없이(WPF/`RaiDrive`·Gecko·샌드박스·아이콘/심볼/래스터 폰트 완전 제외) 단일 TTF·Variable Font(`gvar`/`HVAR`)·TTC(`Yu Gothic`/`Gulim` 등 원본 54바이트 `'head'`+`'name'` 서브페이스 선매칭)를 최대 16개/48 MB LRU 캐시로 1회 보강해 `GetFontData`(`'ttcf'`·`0`·개별 테이블)와 `ResolveGdiFont`가 동일한 GID 체계 공유 | `src/hook/gdi_hook.cpp` |
| **GDI 글리프 메트릭·조회·윤곽·OFF 정화 일체화** | `GetCharWidthI`·`GetCharABCWidthsI`·`GetGlyphIndicesW`(`gdi32full.dll` + `gdi32.dll`) 훅 추가 및 `RenderGdiGlyphOutline_Impl`에서 추가 GID(`origGlyphCount..augGlyphCount`)의 FreeType 정확한 `gmBlackBox`/`gmptGlyphOrigin`/`gmCellIncX` 직접 산출. 단일 글리프 알파 마스크(`drawGDIGlyph`)에서도 모노크롬 Saeot 기호 업그레이드 일치화 및 Saeot OFF 시 추가 GID→`0` 안전 정화 적용 | `src/hook/gdi_hook.cpp` |
| **자동화 회귀 테스트 추가 (`[Test 11]`)** | `IDWriteGdiInterop::CreateFontFaceFromHdc` ON/OFF, GDI `GetFontData`(단일 TTF `Consolas` + TTC `Yu Gothic` + `Marlett`/`Segoe MDL2 Assets` 무변경), Qt GDI 전체 파이프라인(`GetGlyphIndicesW` → `GetCharWidthI`/`GetCharABCWidthsI` → `GetGlyphOutlineW` → `ExtTextOutW(ETO_GLYPH_INDEX)` + OFF 정화) 3종 회귀 테스트 추가 | `tests/saeot_tests.cpp` |

### 66.3 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 자동화 스위트 (`saeot_tests.exe`)** | **x64 106/106 PASS · x86 106/106 PASS** — `IDWriteGdiInterop::CreateFontFaceFromHdc`, GDI `GetFontData` TTF/TTC 보강 및 아이콘 폰트 보호, Qt GDI 메트릭·드로우·OFF 정화 포함 전 항목 100% 통과 |
| **실제 Perforce `p4merge.exe` (Qt 6.8.6) 실시간 시각 검증** | `windows:fontengine=gdi`(Qt 5/6 96 DPI 기본 경로), `windows:fontengine=directwrite`, 기본 96 DPI(`QT_ENABLE_HIGHDPI_SCALING=0`) 모두 파일 경로바(`Segoe UI`)와 에디터(`Consolas`)에서 Apple 로고 5종(`U+F8FF`/`U+F302`/`U+F179`/`U+E711`/`U+F0035`)·Apple 키보드 18종(`⌘⌥⌃⇧⎋` 등)·Nintendo 버튼(`ⒶⒷⓍⓎ` 등, `🗑 × < >` 완전 제거)·Linux Tux 4종(`U+F17C`/`U+F31A`/`U+E712`/`U+F033D`)·한글 선명 출력 및 `saeot_errors.jsonl` 오류 0건 실증 |
| **WPF(`RaiDrive`) 호환성 재검증** | 신규 `saeot_hook64.dll` 로드 상태에서 `.NET 4.8` WPF `PresentationFramework` 창 렌더링 및 종료 `EXIT=0` 재확인 |

---

## 67. v1.8.0-beta.1 시스템 전역 폰트 교체(Font Substitution) 기능 추가 — WinUI 3 `'폰트 교체'` 탭 · CLI · GDI/DirectWrite/GDI+ 훅 (`2026-12-19`)

### 67.1 기능 요약
`develop`에서 파생한 기능 브랜치 `feature/font-substitution`에서 시스템 전반의 폰트를 비파괴 런타임 방식으로 교체할 수 있는 **폰트 교체(Font Substitution)** 기능을 구현하고 `develop` 병합 후 `beta` 채널로 배포했습니다:
1. **공통 스타일 대표 폰트 설정 (`Sans-serif` · `Serif` · `Fixed-width`)**:
   - 웹브라우저 글꼴 설정처럼 `Sans-serif`, `Serif`, `Fixed-width` 대표 폰트를 지정하면 시스템 전반의 일치 폰트군에 자동 적용되며, 미지정 또는 미설치 폰트일 경우 시스템 기본 설정을 따릅니다.
   - 각 대표 폰트 바로 아래에 실시간 미리보기 텍스트 블록을 제공하고, 별도의 **공통 스타일 폰트 교체 활성화** 체크박스로 독립 제어합니다.
2. **특정 폰트 대체 규칙 리스트 뷰 (N:1 매핑 · 인라인 자동완성 칩 UX)**:
   - 리스트 뷰 상단 우측의 **`+ 규칙 추가`** 버튼으로 규칙 행을 추가하며, 각 행은 **다수의 원본 폰트군 → 단일 대체 대상 폰트**로 매핑됩니다.
   - 폰트군 끝의 작은 **`+`** 버튼 클릭 시 인라인 자동완성 입력(`AutoSuggestBox`)이 열려 시스템 설치 폰트를 한글/영문 부분 일치로 제안하며, 미설치 폰트도 직접 입력할 수 있습니다(`Enter` 또는 포커스 이탈로 확정, `Esc` 취소).
   - 확정된 폰트 칩 클릭 또는 포커스 상태에서 `Enter`로 즉시 재편집하고, 칩 우측 상단 작은 **`×`** 버튼 클릭 또는 포커스 상태에서 `Delete` 키로 제거합니다. 대체 대상 폰트도 동일한 UX로 최대 1개까지 지정할 수 있습니다.
   - 원본 폰트가 2개 이상이면 칩 앞에 배열 인덱스(`[0]`, `[1]`, ...)를 표시하고 아래 미리보기 문장을 동일 인덱스와 함께 세로로 나열합니다. 시스템에 없는 폰트는 미리보기 자리에 미설치 안내 문구를 명시합니다.
   - 최하단 고정 바에 **폰트 대체 기능 활성화** 체크박스와 **`저장 및 적용`** 버튼을 배치했으며, 활성화 상태일 때만 동작하고 대체 대상 폰트가 비어 있거나 미설치 상태인 경우 해당 원본 폰트군은 시스템 기본값을 유지합니다.
3. **시스템 전역 비파괴 런타임 훅 & CLI 제어**:
   - `C:\Windows\Fonts`나 레지스트리를 수정하지 않고 UTF-8 설정 파일(`%ProgramData%\saeot\font_sub.ini` / `%LOCALAPPDATA%\saeot\font_sub.ini`)과 공유 메모리 세대(`generation`) 기반 핫 리로드로 **GDI**(`CreateFontW/A`, `CreateFontIndirectW/A/ExW`), **DirectWrite**(`IDWriteFontCollection::FindFamilyName`, `IDWriteFactory/6::CreateTextFormat`, `IDWriteFontSet::GetMatchingFonts`(slot 11), `IDWriteFontSet1::GetMatchingFonts`(slot 13), `IDWriteGdiInterop::CreateFontFromLOGFONT`), **GDI+**(`GdipCreateFontFamilyFromName`) 전 계층에서 교체합니다.
   - 아이콘/이모지/심볼 폰트(`Segoe UI Emoji`, `Segoe MDL2 Assets`, `Marlett`, `Saeot Symbols` 등), WPF 앱, 그리고 설정 UI 자체(`saeot_tray.exe`, 미리보기 왜곡 방지)는 자동 우회 보호합니다.
   - `saeot_cli fontsub [status|on|off|common|add|edit|add-source|remove-source|set-target|remove|clear|installed]` 명령으로 CLI에서도 전체 조회 및 편집·즉시 적용이 가능합니다.

### 67.2 핵심 변경 파일

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **공통 엔진 & UTF-8 영속화** | `FontSubstitutionSettings`·`FontSubstitutionRule` 모델, 원자적 UTF-8 듀얼 경로 `font_sub.ini` I/O(AppContainer/LPAC ACL), 시스템 설치 폰트 카탈로그/한영 별칭 검색, 아이콘·심볼 제외 보호막, 공통 스타일 분류기, 규칙 우선·빈/미설치 대상 시스템 기본값 보장 리졸버 | `src/common/saeot_font_sub.h`, `src/common/saeot_font_sub.cpp`, `CMakeLists.txt` |
| **GDI · DirectWrite · GDI+ 훅** | HFONT 생성 시점 치환(ANSI→Unicode 승격 포함), DirectWrite `FindFamilyName`/`CreateTextFormat`/`FontSet`/`FontSet1`/`CreateFontFromLOGFONT` 후킹 및 대칭 언훅, GDI+ `GdipCreateFontFamilyFromName` 후킹, 테스트/핫 리로드 익스포트 추가 | `src/hook/gdi_hook.cpp`, `src/hook/dwrite_hook.cpp`, `src/hook/d2d_gdiplus_hook.cpp`, `src/hook/dllmain.cpp`, `src/hook/hook_state.h`, `src/hook/hook_state.cpp` |
| **WinUI 3 `'폰트 교체'` 탭 & 백엔드** | `NavItemFontSub` · `PageFontSub`(공통 스타일 대표 폰트 + 실시간 미리보기 + 특정 폰트 대체 리스트 뷰 + 인라인 자동완성 칩/키보드 편집·삭제 + 고정 하단 바), `TrayBackend` 저장·핫 리로드·`WM_FONTCHANGE` 동기화, `--page=fontsub` 진입 지원 | `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.h`, `src/ui/MainWindow.xaml.cpp`, `src/ui/TrayBackend.h`, `src/ui/TrayBackend.cpp`, `src/ui/App.xaml.h`, `src/ui/App.xaml.cpp`, `src/ui/winmain.cpp`, `src/ui/pch.h` |
| **CLI & 다국어(KO/EN)** | `saeot_cli fontsub` 전체 서브커맨드 + `saeot_cli status` 폰트 교체 요약 출력, 한국어/영어 i18n 키 추가 | `src/cli/main.cpp`, `src/common/saeot_i18n.cpp`, `lang/ko.lang`, `lang/en.lang` |
| **자동화 테스트 (`[Test 13]`)** | UTF-8 영속화 왕복, 설치 폰트 카탈로그/검색/제외 보호막, 마스터·공통 토글/우선순위/빈·미설치 대상 시스템 기본값 보장, 실제 `saeot_hook64/32.dll` GDI + DirectWrite 전 경로 치환 및 즉시 비활성화 복귀 검증 | `tests/saeot_tests.cpp` |

### 67.3 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 자동화 스위트 (`saeot_tests.exe`)** | **x64 112/112 PASS · x86 112/112 PASS** — `[Test 13]` Font Substitution 6개 통합 시나리오(실제 GDI + DirectWrite `FindFamilyName`/`CreateTextFormat`/`FontSet`/`FontSet1`/`GdiInterop` + 즉시 복귀) 포함 전 항목 통과 |
| **WinUI 3 `'폰트 교체'` 탭 실화면 시각 검증** | `--standalone-preview --page=fontsub` 실실행 캡처에서 공통 스타일 3종 실시간 미리보기, 다중 원본 인덱스(`[0]`/`[1]`/`[2]`) 칩·우측상단 `×`·`+`·세로 미리보기, 미설치 폰트 안내, 빈 대상 기본값 안내, 하단 고정 바 정상 표시 확인 |
| **CLI `fontsub` & WPF(`.NET 4.8`) 호환성 검증** | `saeot_cli fontsub` 전 명령 왕복 저장/조회 성공 및 신규 `saeot_hook64.dll` 로드 상태에서 `.NET 4.8` WPF 창 렌더링 `WPF_COMPAT_OK=1` 확인 |

---

## 68. v1.8.0-beta.2 `'폰트 교체'` 전체 시스템 폰트 드롭다운 · 각 폰트 서체 직접 미리보기 및 OEM 래스터 폰트 보호 (`2026-12-19`)

### 68.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **빈 입력 시 전체 시스템 폰트 표시** | `SearchInstalledSystemFonts(query, 0)`에서 `maxResults == 0`을 무제한으로 지원하고, `'폰트 교체'` 탭의 공통 스타일 입력창(3종) 및 특정 폰트 대체 규칙 인라인 입력창 모두 아무것도 입력하지 않은 상태(포커스·클릭·`+` 버튼·텍스트 전체 삭제)에서 시스템에 등록된 모든 폰트를 스크롤 가능한 드롭다운(`MaxSuggestionListHeight=320`)으로 즉시 제시 | `src/common/saeot_font_sub.cpp`, `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.h`, `src/ui/MainWindow.xaml.cpp` |
| **드롭다운 목록 각 항목에 해당 폰트 서체 적용** | WinRT `FontSuggestionItem`(`IStringable`, 지연 `FontFamily` 생성 + 캐시)과 컴파일된 `{x:Bind}` `DataTemplate`(`FontSuggestionItemTemplate`)을 도입해 UI 가상화를 유지하면서 드롭다운의 모든 폰트 이름을 해당 폰트 자체의 서체(`FontFamily`)로 렌더링. 인라인 칩 편집기에서 170+개 폰트 목록 스크롤바 드래그 중 조기 포커스 이탈 커밋이 발생하지 않도록 `IsSuggestionListOpen()` 보호 보강 | `src/ui/FontSuggestionItem.idl`, `src/ui/FontSuggestionItem.h`, `src/ui/FontSuggestionItem.cpp`, `src/ui/SaeotWinUI.vcxproj`, `src/ui/App.xaml.h`, `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.cpp` |
| **`OEM_CHARSET` 래스터 폰트 보호 & 테스트 격리** | 공통 스타일 `Fixed-width` 활성 상태에서도 `conhost.exe`의 비트맵 래스터 폰트(`Terminal`/`Fixedsys`, `OEM_CHARSET`)가 의도치 않게 치환되지 않도록 `gdi_hook.cpp` 및 분류기 보호 추가. `[Test 6]`/`[Test 11]`이 호스트의 활성 `font_sub.ini`에 영향받지 않도록 격리하고 `[Test 13]`에 빈 쿼리 전체 카탈로그·`OEM_CHARSET` 회귀 검증 추가 | `src/hook/gdi_hook.cpp`, `src/common/saeot_font_sub.cpp`, `tests/saeot_tests.cpp` |

### 68.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 자동화 스위트 (`saeot_tests.exe`)** | **x64 112/112 PASS · x86 112/112 PASS** (실제 호스트에 `Fixed-width = Cascadia Code` 활성 상태 포함 전 항목 통과) |
| **WinUI 3 `'폰트 교체'` 드롭다운 실화면 검증** | 빈 입력창 클릭 시 전체 등록 폰트(173종, `Arial Black`, `Bahnschrift` 웨이트별, `Jetendard`, `Lucida Console`, `Malgun Gothic` 등)가 각 항목 자체 서체로 즉시 렌더링·스크롤됨을 실화면 캡처로 확인 |

---

## 69. v1.8.0-beta.3 시스템 폰트 설치 프로그레스 창(`dllhost.exe` 선별 COM Surrogate) 지원 (`2026-12-19`)

### 69.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **선별적 COM Surrogate(`dllhost.exe`) 분류** | `dllhost.exe`를 일괄 제외(`kMandatoryExcludes`)에서 분리하고 `IsComSurrogateProcessName()`, `QueryProcessCommandLineW()`, `IsInteractiveUiComSurrogateCommandLine()`, `HasVisibleTopLevelWindowForPid()`를 도입. 폰트 설치(`{642ef9d6-48a5-476b-919a-a507cfd02c0f}` · `{50d69d24-961d-4828-9d1c-5f4717f226d1}`), 관리자 파일 작업(`{3ad05575-8857-4850-9277-11b85bdb8e09}`), 보안/속성/사진 뷰어 등 가시 UI COM Surrogate와 실제 가시 창 호스트만 선별 허용하고 백그라운드 헤드리스 `dllhost.exe`는 미주입(`HEADLESS`) 유지 | `src/common/saeot_config.h`, `src/common/saeot_config.cpp`, `src/common/saeot_process_probe.h`, `src/common/saeot_process_probe.cpp`, `src/cli/main.cpp` |
| **첫 페인트 전 즉시 주입 & 형제 격리 · 즉시 재그리기** | `OnDesktopWindowEvent`에서 `#32770`·`OperationStatusWindow` 다이얼로그 생성 시점(`EVENT_OBJECT_CREATE`) 및 인터랙티브 COM Surrogate 감지 시 첫 페인트 전에 즉시 주입. 형제 `dllhost.exe` 팬아웃 차단 및 500ms 스윕 무백오프 유지, `NotifyOwnProcessWindowFontRefresh`에 `RDW_ERASE` 추가로 잔여 ClearType 픽셀 제거 | `src/service/main.cpp`, `src/service/injector.cpp`, `src/hook/process_hook.cpp`, `src/hook/dllmain.cpp` |
| **실제 `fontext.dll` 다이얼로그 `#1004` 회귀 검증 & 문서화** | `[Test 1]`에 COM Surrogate 분류 검증, `[Test 6]`에 실제 Windows `C:\Windows\System32\fontext.dll` 다이얼로그 `#1004`(*"Installing Fonts"*) 무색번짐 FreeType 본문·타이틀바 오버레이 통합 검증 추가 및 `docs/04-safety-and-recovery.md` 제외 정책 표 갱신 | `tests/saeot_tests.cpp`, `docs/04-safety-and-recovery.md` |

### 69.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 자동화 스위트 (`saeot_tests.exe`)** | **x64 113/113 PASS · x86 113/113 PASS** (실제 Windows `fontext.dll` 다이얼로그 `#1004` 렌더링·타이틀바 오버레이·SEH 오류 0건 포함) |
| **헤드리스 `dllhost.exe` 무간섭 확인** | `saeot_cli diagnose dllhost`에서 실행 중인 백그라운드 4개 인스턴스 모두 `HEADLESS` / `0 hooked` 유지 확인 |

---

## 70. v1.8.0 정식 릴리스 — 앱 재시작/재부팅 안내 · 폰트 교체 등록/미등록 색상 표시 · 타이틀바 토글 배치 및 `master` 안정 승격 (`2026-12-20`)

### 70.1 핵심 변경 요약
`v1.8.0-beta.1~beta.3`에서 검증된 **시스템 전역 폰트 교체(Font Substitution)** · **전체 시스템 폰트 서체 직접 미리보기 드롭다운** · **시스템 폰트 설치 프로그레스 창(`dllhost.exe` 선별 지원)** · **언인스톨러 없는 7단계 수동 제거 가이드**에 더해 아래 3가지 WinUI 3 UX 개선을 반영하고 `master` 브랜치 정식 릴리스(`v1.8.0`)로 승격했습니다:

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **재시작·재부팅 필요 안내 명시** | **렌더링 설정** 탭의 렌더링 프로파일 카드 하단과 **폰트 교체** 탭 상단에 라이트/다크 테마 대응 인포 배너를 추가하고, 설정 저장·폰트 교체 저장 트레이 알림에도 *"이미 실행 중인 일부 앱(브라우저·WinUI·탐색기 등)은 변경 효과를 완전히 반영하기 위해 앱을 다시 시작하거나 시스템 재부팅이 필요할 수 있습니다"* 안내를 명시 (`KO`/`EN` 동시 지원) | `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.cpp`, `src/common/saeot_i18n.cpp`, `lang/ko.lang`, `lang/en.lang`, `tests/saeot_tests.cpp` |
| **폰트 교체 등록(초록) / 미등록(붉은색) 색상 구분** | 공통 스타일 대표 폰트 카드·미리보기 박스, 특정 폰트 대체 규칙의 원본/대상 폰트 칩 및 각 미리보기 행 모두 시스템 설치 여부를 실시간 판정해 등록된 폰트는 **초록색 계열(`Emerald`) 배경·테두리**, 미등록 폰트는 **붉은색 계열(`Red`) 배경·테두리**로 즉각 구분(비어 있을 때는 중립 배경 유지) | `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.h`, `src/ui/MainWindow.xaml.cpp` |
| **`새옷 끄기` 버튼을 `동작 중` 배지 옆 타이틀바로 이동** | 하단 액션 바에 있던 `BtnToggleActive`(`새옷 끄기` / `엔진 시작 및 새옷 켜기`)를 상단 타이틀바 `TitleStatusPill`(`● 동작 중`) 바로 오른쪽으로 이동해 언제든 한눈에 상태 확인과 즉각 전환이 가능하도록 개편. `AppWindow().TitleBar().ExtendsContentIntoTitleBar(true)` + `SetDragRectangles`로 버튼 영역은 100% 클릭 가능(`HTCLIENT`)하면서 좌우 타이틀바는 정상 드래그(`HTCAPTION`) 유지, 초기 포커스 링 제거(`TabIndex="99"`) 및 하단 `설정 저장 및 적용` 버튼을 Accent 스타일로 승격 | `src/ui/pch.h`, `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.h`, `src/ui/MainWindow.xaml.cpp` |
| **정식 `v1.8.0` 버전 승격 및 문서·웹페이지 갱신** | `SAEOT_FULL_VERSION_W`/`SaeotWinUI.vcxproj`/`build.ps1`을 안정 채널 `1.8.0`(`release`)으로 승격하고 `README.md`, `README.ko.md`, `docs/05-build-and-deployment.md`, `docs-site/` 전체 폴백 버전 표기 갱신 | `src/common/saeot_shared.h`, `src/ui/SaeotWinUI.vcxproj`, `scripts/build.ps1`, `README.md`, `README.ko.md`, `docs/05-build-and-deployment.md`, `docs-site/*` |

### 70.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 자동화 스위트 (`saeot_tests.exe`)** | **x64 113/113 PASS · x86 113/113 PASS** (`[Test 10]` 신규 재시작 안내 i18n 키 검증 포함 전 항목 0 실패) |
| **타이틀바 `WM_NCHITTEST` & 실화면 시각 검증** | `DPI=144` 실창 스캔에서 타이틀바 좌측(`40..320dp`)·우측(`520..760dp`)은 `HTCAPTION(2)`, `BtnToggleActive`(`360..480dp`)는 `HTCLIENT(1)` 확인. 렌더링 탭·폰트 교체 탭 실화면 캡처로 인포 배너·초록/붉은색 폰트 구분·타이틀바 버튼 정렬 및 포커스 링 부재 최종 확인 |

---

## 71. v1.8.1 릴리스/베타 채널 전환 업그레이드 정책 강화 · 라이트 모드 배너/캡션 보정 · 공식 `.io` 페이지 WinUI 3 스크린샷 전면 최신화 (`2026-12-20`)

### 71.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **릴리스/베타 채널 업데이터 정책 완성** | `ParseGitHubReleasesJson`을 개선해 **Release 채널**에서는 현재 베타 빌드가 설치되어 있더라도(최신 정식 릴리스보다 숫자가 높은 베타 포함, `isChannelSwitch=true`) 항상 릴리스 채널의 가장 최신 정식 버전으로 설치·전환할 수 있게 하고, **Beta 채널**에서는 릴리스·베타 채널 통틀어 가장 높은 SemVer 버전으로 설치하도록 보장. GitHub API 조회 상한도 `per_page=100`으로 확대하고 `update_cache.ini`에 `IsChannelSwitch`를 영속화 | `src/common/saeot_updater.h`, `src/common/saeot_updater.cpp`, `src/ui/MainWindow.xaml.cpp`, `src/ui/TrayBackend.cpp`, `src/cli/main.cpp`, `src/common/saeot_i18n.cpp`, `lang/ko.lang`, `lang/en.lang` |
| **WinUI 3 라이트 모드 테마 동기화 수정** | 초기화 직후 지연 실행된 `onThemeChanged` 콜백이 라이트 모드 전환 후 인포 배너와 타이틀바 캡션 버튼 색상을 다크 값으로 덮어쓰던 경쟁 상태를 제거(`Backend().uiDarkMode` 실시간 참조 + `ApplyTheme` 강제 동기화) | `src/ui/App.xaml.cpp`, `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.cpp` |
| **공식 GitHub Pages(`.io`) 스크린샷 전면 최신화** | 기존 레거시 Win32 설정 창 스크린샷을 최신 **v1.8.1 WinUI 3 설정 창(`렌더링 · 미리보기` + `폰트 교체`, 한국어/English × 라이트/다크 8종)**으로 전면 교체. `features.html`에 4방향 탭(`렌더링`/`폰트 교체` × `한국어`/`English`)과 사이트 다크/라이트 테마 자동 연동을 추가하고 `index.html` 2×2 쇼케이스에도 반영 | `docs-site/assets/*.png`, `docs-site/app.js`, `docs-site/features.html`, `docs-site/index.html`, `docs-site/styles.css`, `docs-site/*.html` |

### 71.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 자동화 스위트 (`saeot_tests.exe`)** | **x64 113/113 PASS · x86 113/113 PASS** (`[Test 9]` Release 채널 베타→정식 전환·Beta 채널 전 채널 최고 버전 선정·`IsChannelSwitch` 캐시 왕복 및 `[Test 10]` 신규 i18n 키 검증 포함 전 항목 통과) |
| **`.io` 페이지 스크린샷 & i18n 키 정합성 검증** | 라이트/다크 × KO/EN 8종 WinUI 3 캡처 전수 시각 검수 및 `docs-site/app.js` KO/EN I18N 키 100% 일치 검증 통과 |

---

## 72. v1.8.2 언인스톨러 잔여물 완전 제거 · 사용자 설정 삭제 선택/질문 생략 파라미터 · Windows 10 (1809+/22H2) 공식 호환성 수정 (`2026-12-20`)

### 72.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **언인스톨러 잔여물 0% 완전 정리** | ① 부모 `saeot_setup.exe` 실행 중 자식이 `ping -n 4 & rmdir`을 조기 실행해 `saeot_setup.exe`와 `C:\Program Files\saeot`가 영구 잔류하던 경쟁 상태 제거 → 부모 종료 직전 `CWD=%TEMP%` 분리 워커(`SchedulePostExitUninstallCleanup`)로 `saeot_setup.exe` 및 빈 설치 폴더 즉시 삭제 + 잠긴 파일/폴더 FIFO `MOVEFILE_DELAY_UNTIL_REBOOT` 안전망 등록. ② `RestoreNativeWindowsSettings()` 실행 직후 `CleanupSaeotUserDataDirectories()`로 `%ProgramData%\saeot`, `%LOCALAPPDATA%\saeot`, `%TEMP%\saeot-upgrade`까지 누락 없이 정리. ③ `HKCU\Software\Classes\AppUserModelId\saeot.Desktop` 및 `WOW6432Node`(32비트 뷰) 레지스트리·사용자 시작 메뉴 바로가기까지 완전 삭제 | `src/setup/setup_core.h`, `src/setup/setup_core.cpp`, `src/setup/main.cpp`, `src/cli/main.cpp`, `CMakeLists.txt` |
| **사용자 설정 삭제 여부 확인 & 질문 생략 파라미터** | 대화형 제거(`SetupWindow` `PanelUninstallConfirm` 및 `saeot_cli uninstall`)에 **사용자 설정·로그(`saeot.ini`, `font_sub.ini`, `logs`) 동시 삭제 여부** 선택 단계를 추가(기본 삭제; 체크 해제 시 `.ini` 설정 파일만 보존하고 캐시·로그·빈 폴더 정리). `saeot_setup.exe /UNINSTALL` 및 `saeot_cli uninstall`에 `/DELETE-SETTINGS`(`--delete-settings`·`/PURGE`) / `/KEEP-SETTINGS`(`--keep-settings`·`/KEEP-DATA`) 파라미터를 추가해 전달 시 확인 질문 화면/프롬프트를 생략하고 즉시 결정·실행(`scripts/uninstall.ps1`도 `-DeleteSettings`/`-KeepSettings` 지원) | `src/setup/setup_core.h`, `src/setup/setup_core.cpp`, `src/setup/main.cpp`, `src/ui/SetupWindow.xaml`, `src/ui/SetupWindow.xaml.cpp`, `src/cli/main.cpp`, `src/common/saeot_i18n.cpp`, `scripts/uninstall.ps1` |
| **Windows 10 (1809+ / 22H2) 공식 호환성 수정** | ① `SaeotWinUI.vcxproj`의 `WindowsTargetPlatformMinVersion`을 `10.0.22000.0`에서 `10.0.17763.0`(Windows 10 1809+)으로 하향. ② `MainWindow`·`SetupWindow`에서 `AppWindowTitleBar::IsCustomizationSupported() == false`(Windows 10)일 때 깨진 확장 타이틀바를 호출하지 않고 네이티브 Windows 10 타이틀바 + 전폭 헤더/콘텐츠 레이아웃으로 자동 폴백. ③ `titlebar_hook.cpp`에 `RtlGetVersion` 기반 `IsWindows11OrNewer()` 가드를 추가해 Windows 10에서 Windows 11 전용 Top Snap Bar 핸드오프 및 `DWMWA_WINDOW_CORNER_PREFERENCE` 호출 방지. ④ `setup-build-env.ps1` 빌드 버전 기준을 Build 17763+로 완화 | `src/ui/SaeotWinUI.vcxproj`, `src/ui/MainWindow.xaml.cpp`, `src/ui/SetupWindow.xaml`, `src/ui/SetupWindow.xaml.cpp`, `src/hook/titlebar_hook.cpp`, `scripts/setup-build-env.ps1` |
| **문서 · 수동 제거 가이드 · `.io` 사이트 갱신** | 설치 패키지 및 직접 소스 빌드 환경의 **언인스톨러 없는 100% 수동 완전 제거 가이드**(태스크 스케줄러·`native_registry_backup.ini` 원본 복원·레지스트리·설치/빌드/소스 삭제), 신규 `/DELETE-SETTINGS`·`/KEEP-SETTINGS` 플래그, Windows 10/11 지원 사양을 문서와 공식 `.io` 페이지에 반영 | `README.md`, `README.ko.md`, `FAQ.md`, `docs/04-safety-and-recovery.md`, `docs/05-build-and-deployment.md`, `docs-site/*` |

### 72.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 자동화 스위트 (`saeot_tests.exe`)** | **x64 116/116 PASS · x86 116/116 PASS** (`[Test 10]` `/DELETE-SETTINGS`·`/PURGE`·`/KEEP-SETTINGS`·`/S` 질문 생략 정책 + 격리 `%TEMP%` `CleanupSaeotUserDataDirectories` 삭제/보존 무결성 검증 포함 전 항목 0 실패) |
| **`.io` 페이지 I18N · 스크립트 구문 검증** | `docs-site/app.js` KO/EN 키 100% 일치 및 수동 제거 PowerShell 스크립트 구문 오류 0건 검증 |

---

## 73. v1.9.0 윈도우 UI 시스템 폰트 교체 · 2탭 폰트 교체 UI · 3단계 우선순위 엔진 및 실시간 컴포넌트 미리보기 (`2026-12-20`)

### 73.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **3단계 우선순위 엔진 & 충돌 분석기** | 폰트 교체 우선순위를 **1순위(최우선) 특정 폰트군별 교체 > 2순위 윈도우 UI 시스템 폰트 교체 > 3순위 공통 스타일별 폰트 교체**로 체계화하고, 2·3순위에 지정한 폰트가 1순위 규칙의 원본에 해당하면 연쇄 재지정해 1순위를 따르도록 구현. `AnalyzeFontSubstitutionPriorities()`로 항목별 충돌/조정 사유(재지정·기본값 복원·OS 원본 직접 덮어쓰기·윈도우 UI 우선 적용)를 구조화 산출하고 `[WindowsUI]` UTF-8 INI 영구 저장 추가 | `src/common/saeot_font_sub.h`, `src/common/saeot_font_sub.cpp` |
| **Windows UI 7개 공식 컴포넌트 런타임 훅** | Microsoft Windows UI 설계 기준 7개 컴포넌트(`SystemUi` · `Caption` · `SmallCaption` · `Menu` · `Message` · `Status` · `Icon`)에 대해 `user32!SystemParametersInfoW/A/ForDpi`(`SPI_GETNONCLIENTMETRICS`, `SPI_GETICONTITLELOGFONT`), `uxtheme!GetThemeSysFont`(`TMT_CAPTIONFONT`~`TMT_ICONTITLEFONT`, `uxtheme.dll` 지연 로드 포함), 레거시 타이틀바/도구 창 FreeType 오버레이 커스텀 캡션 폰트 로더까지 일관 적용 | `src/hook/gdi_hook.h`, `src/hook/gdi_hook.cpp`, `src/hook/dllmain.cpp`, `src/hook/titlebar_hook.cpp` |
| **WinUI 3 2탭 `폰트 교체` UI & 실시간 컴포넌트 미리보기** | `폰트 교체` 페이지를 **`윈도우 UI 시스템 폰트 교체`** 탭과 **`그밖의 폰트 교체`** 탭(공통 스타일 + 특정 폰트군별 대체 규칙)으로 분리하고 상단에 3단계 우선순위 안내 배너를 배치. `윈도우 UI 시스템 폰트 교체` 탭 상단에 창 타이틀바·도구 창·메뉴·시스템 기본 UI·메시지 박스·상태 표시줄/툴팁·바탕 화면 아이콘 **실시간 컴포넌트 미리보기**를 제공하고, 각 컴포넌트 및 공통 스타일 카드 바로 아래에 **호박색 우선순위 조정 사유 박스**와 등록(초록)/미등록(붉은색 + 미등록 안내) 상태를 실시간 표시 | `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.h`, `src/ui/MainWindow.xaml.cpp`, `src/ui/App.xaml.h`, `src/ui/App.xaml.cpp`, `src/ui/winmain.cpp`, `src/ui/TrayBackend.cpp` |
| **CLI · 다국어(KO/EN) · `.io` 사이트 갱신** | `saeot_cli fontsub winui on\|off` 및 `saeot_cli fontsub winui <system\|caption\|smcaption\|menu\|message\|status\|icon> <폰트\|clear>` 명령 추가, `fontsub status` 우선순위·조정 사유 출력, 내장 KO/EN 문자열 및 `lang/ko.lang`·`lang/en.lang` 동기화, 영문 `TrFmt` 포맷 순서 검증 테스트 추가 및 `.io` 폰트 교체 스크린샷 4종 최신화 | `src/cli/main.cpp`, `src/common/saeot_i18n.cpp`, `lang/ko.lang`, `lang/en.lang`, `tests/saeot_tests.cpp`, `docs-site/*` |

### 73.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 자동화 스위트 (`saeot_tests.exe`)** | **x64 120/120 PASS · x86 120/120 PASS** (`[Test 2]` KO/EN `TrFmt` 포맷 지정자 일치 검증 + `[Test 13]` `[WindowsUI]` INI 왕복·3단계 연쇄 우선순위·충돌 분석·라이브 `SystemParametersInfoW`/`GetThemeSysFont` 훅 적용 및 OFF 복원 포함 0 실패) |
| **WinUI 3 시각 검증 (`--standalone-preview`)** | 라이트/다크 × KO/EN 2탭 화면 및 스크롤 구간 9종 전수 캡처·검수 완료 (실시간 컴포넌트 목업 폰트 반영, `조정 → ...` / `미등록 (기본값)` 배지, 호박색 충돌 사유 박스, 텍스트 잘림 0건) |

---

## 74. v1.9.1 레거시 Windows UI 폰트 대체 완전 지원 · 가역적 OS 시스템 폰트 동기화 · 리부트 필수 시 저장·적용 안내 (`2026-12-20`)

### 74.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **로케일별 OS 기본 UI 폰트 인식 & 이중 치환 차단** | 한국어/CJK/레거시 Windows의 실제 기본 UI 폰트(`맑은 고딕`/`Malgun Gothic`, `굴림`/`Gulim`, `MS Shell Dlg`, `MS Shell Dlg 2`, `Tahoma`, `MS Sans Serif`, `Yu Gothic UI`, `Microsoft YaHei UI` 등) 자동 인식 및 `AreSameFontFamilyByAlias()` 자기 참조 치환 루프 방지 추가. 모든 `CreateFont*`·`GetStockObject`·`GdipCreateFont*` 훅에 `ReentrancyGuard`를 적용해 내부 GDI 연쇄 호출 시 이중 치환(1순위 규칙 결과가 3순위 스타일로 재치환되는 문제)을 원천 차단 | `src/common/saeot_font_sub.h`, `src/common/saeot_font_sub.cpp`, `src/hook/gdi_hook.cpp`, `src/hook/d2d_gdiplus_hook.cpp`, `src/hook/titlebar_hook.cpp` |
| **레거시 Win32 / UxTheme / GDI+ API 훅 확장** | `uxtheme!GetThemeFont`(탐색기·제어판·ComCtl32 v6 테마 폰트, `TMT_GLYPHFONT` 아이콘 안전 제외), `gdi32/gdi32full!GetStockObject`(`DEFAULT_GUI_FONT`, `ANSI_VAR_FONT`, `SYSTEM_FONT`, `ANSI_FIXED_FONT`, `SYSTEM_FIXED_FONT` — `OEM_FIXED_FONT` 제외), `CreateFontIndirectExA`, `gdiplus!GdipCreateFontFromLogfontW/A`(.NET WinForms/GDI+) 후킹 추가 | `src/hook/gdi_hook.cpp`, `src/hook/d2d_gdiplus_hook.cpp` |
| **OS 수준 가역적 `WindowMetrics` & `FontSubstitutes` 동기화** | `NativeRegistryGuard`에 최초 1회 유니코드 무손실(`\uXXXX`) `[WindowMetrics]` 및 `[FontSubstitutes]` 원본 백업, 3단계 우선순위 기반 동기화(`Local\SaeotConfigSyncEvent`로 관리자 `saeot_svc.exe` 즉시 기동하여 UAC 팝업 없이 `HKLM\FontSubstitutes` 적용, `HKLM\Fonts` 무수정), 그리고 비활성화·중지·긴급복구·언인스톨 및 `scripts/restore-native.ps1` 100% 원복 경로 구현 | `src/common/saeot_safety.h`, `src/common/saeot_safety.cpp`, `src/service/main.cpp`, `scripts/restore-native.ps1` |
| **리부트 필수 판별 및 저장·적용 시 명시적 안내** | `FontSubstitutes` / `WindowMetrics` 변경·복원 시에만 `rebootRequired = true`를 판별하고 `NtQuerySystemInformation(SystemTimeOfDayInformation)` 64비트 부팅 ID로 현재 부팅 세션의 리부트 대기 상태를 추적(재부팅 후 자동 해제). `저장 및 적용` 직후 라이트/다크 `RequestedTheme` 일치 WinUI 3 `ContentDialog`, 폰트 교체 상단 지속 경고 배너(`BannerFontSubReboot`), 하단 상태 표시줄, 트레이 경고 토스트(`NIIF_WARNING`), CLI 경고를 일관 제공 | `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.h`, `src/ui/MainWindow.xaml.cpp`, `src/ui/TrayBackend.h`, `src/ui/TrayBackend.cpp`, `src/cli/main.cpp`, `src/common/saeot_i18n.cpp`, `lang/*.lang` |

### 74.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 자동화 스위트 (`saeot_tests.exe`)** | **x64 122/122 PASS · x86 122/122 PASS** (라이브 `GetStockObject(DEFAULT_GUI_FONT)`·`UxTheme!GetThemeFont`·`CreateFontIndirectExA` 훅 적용/복원, 격리 `HKCU` 기반 `FontSubstitutes` 3단계 동기화·한국어(`굴림`) 원본 백업/복원·리부트 필수 판별, KO/EN `TrFmt` 일치 검증 포함 0 실패) |
| **WinUI 3 시각 검증 & 복구 스크립트 검증** | `--standalone-preview --demo-reboot` 라이트(KO)/다크(EN) `ContentDialog`·지속 경고 배너 시각 검수 완료, `scripts/restore-native.ps1` AST 구문 오류 0건 |

---

## 75. v1.9.2 레거시 타이틀바 드래그 중 폰트 풀림 해결 · 폰트 교체 우선순위 3탭 분리 · 광학 미세 조정 기본 잠금 (`2026-12-20`)

### 75.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **레거시 Win32 타이틀바 드래그 중 대체 폰트 풀림·떨림 해결** | `EnsureCustomCaptionFontFace()` / `GetNativeCaptionFontMetrics()`의 `ReentrancyGuard` 적용으로 이중 치환을 차단하고 Variable Font `wght` 축을 반영. 순수 이동(`Pure-Move`) 드래그 고속 경로, `ComputeCaptionTextRect` 좌우 대칭 지연 보정 및 `capBtnRc` 재고정, 상단 스냅바·언맥시마이즈 가드·워치독 동기화, `DefDlgProcA` 후킹, `UninstallTitlebarHooks()`의 `UnregisterClassW` 해제 안전성, `WindowMetrics` NUL 패딩 정규화를 적용해 드래그 전 과정에서 대체 폰트가 풀리거나 어긋나지 않도록 수정 | `src/hook/titlebar_hook.h`, `src/hook/titlebar_hook.cpp`, `src/hook/hook_state.cpp`, `src/hook/dllmain.cpp`, `src/common/saeot_safety.cpp` |
| **`폰트 교체` 적용 우선순위 순 3탭 분리 및 명칭 정리** | 기존 2탭 구조를 폰트 교체 적용 우선순위 순서대로 3개 독립 하위 탭과 페이지로 분리: **1순위 `폰트군 별 대체 규칙`**(기본 탭, 에메랄드) › **2순위 `윈도우 UI 시스템 폰트 교체`**(블루) › **3순위 `공통 스타일 대표 폰트 교체`**(앰버, 기존 `그밖의 폰트 교체`에서 개명). 항목별 우선순위 조정 안내(`gui.fontsub.adj.*`) 및 CLI 우선순위 표기도 새 탭 명칭에 맞춰 통일 | `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.h`, `src/ui/MainWindow.xaml.cpp`, `src/ui/App.xaml.h`, `src/ui/winmain.cpp`, `src/common/saeot_i18n.cpp`, `lang/ko.lang`, `lang/en.lang` |
| **`광학 미세 조정` 기본 편집 잠금 및 창 닫기 시 자동 재잠금** | `렌더링 · 미리보기` 탭의 `광학 미세 조정` 4개 슬라이더를 기본적으로 비활성화(`IsEnabled=false`, 카드 `Opacity=0.60`, `OnSliderValueChanged` 이중 방어)하고 카테고리 제목 바로 옆에 `편집`/`잠금` 토글 버튼(`BtnTuningEdit`)을 배치. 환경설정 창을 닫을 때(`AppWindow().Closing`)와 다시 열 때(`ShowAndNavigate()`) 자동으로 재잠금되도록 구현하고, 의도하지 않은 부적절한 값 설정을 방지하기 위한 절차임을 안내 배너(`BorderTuningLockNotice`)에 명시 | `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.h`, `src/ui/MainWindow.xaml.cpp`, `src/common/saeot_i18n.cpp`, `lang/ko.lang`, `lang/en.lang`, `tests/saeot_tests.cpp` |

### 75.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 자동화 스위트 (`saeot_tests.exe`)** | **x64 124/124 PASS · x86 124/124 PASS** (`WinUI` 신규 i18n 키 완성도 검증, `UnregisterClassW` 재로드 안정성 3회 연속 통과, 라이브 타이틀바 드래그 0px 드리프트 검증 포함) |
| **WinUI 3 시각 검증 (`--standalone-preview`)** | 3개 폰트 교체 우선순위 하위 탭(`rules`/`winui`/`common`) 및 `광학 미세 조정` 잠금/편집 해제 상태 전수 캡처·검수 완료 |

---

## 76. v1.9.3 `conhost`/DirectWrite 한글·이모지 입력 크래시(`0xc0000409`) 해결 · 드래그 중 타이틀바 크기/DPI 불일치 해결 · HWiNFO 등 배경 창 Z-순서 침투 해결 (`2026-12-20`)

### 76.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **`conhost.exe` 한글/이모지 입력 및 DirectWrite 앱 강제 종료(`0xc0000409 / FAST_FAIL_FATAL_APP_EXIT`) 근본 해결** | 크래시 덤프 10종(`conhost.exe` 5건, `ApplicationFrameHost.exe`, `EpicGamesLauncher.exe`, `RiotClientCrashHandler.exe`, `GeminiAppLauncher.exe` 등) 분석 결과, `noexcept` 함수 `HasActiveRuntimeFontSubstitution` 내부에서 `g_runtimeMutex`를 잡은 채 `CompileSettings()` → `EnsureCatalogLoadedLocked()` → `DWriteCreateFactory`/`GetSystemFontCollection`/`SystemParametersInfoW`가 훅을 재진입하여 `std::mutex` 동일 스레드 데드락 예외(`resource_deadlock_would_occur`) → `std::terminate()` → `__fastfail(7)`로 즉시 종료되던 결함을 발견. 디스크 I/O·GDI/DirectWrite 카탈로그 열거·규칙 컴파일을 모두 `g_runtimeMutex`·`g_catalogMutex` 밖에서 수행하도록 분리하고, 스레드 로컬 재진입 가드(`t_runtimeCompileDepth`, `t_catalogBuildDepth`), 모든 `noexcept` 함수 `try/catch(...)` 방어, `dwrite_hook`/`gdi_hook`/`titlebar_hook`의 가드 선행 적용으로 재발을 원천 차단 | `src/common/saeot_font_sub.cpp`, `src/hook/dwrite_hook.cpp`, `src/hook/gdi_hook.cpp`, `src/hook/titlebar_hook.cpp` |
| **레거시 윈도우 타이틀바 드래그 중 폰트 크기 변경·네이티브 전환 깜빡임 근본 해결** | Windows 11 24H2/26100+에서 드래그 시작과 동시에 항상 생성·표시되는 투명 `XamlExplorerHostIslandWindow`(3768×540) 때문에 화면 상단 260dp 드래그 및 모든 드래그 종료 시 오탐 핸드오프가 발생해 네이티브 DWM 폰트로 전환되던 `IsWin11TopSnapBarWindowExpanded` 오탐 휴리스틱을 제거하고 정밀 커서 기하 판정으로 교체. 또한 `ScopedOverlayDpiContext`로 DPI-Unaware/System-Aware 창의 오버레이도 항상 `PER_MONITOR_AWARE_V2` 물리 모니터 DPI(`shcore.dll` 동적 로드 포함)로 선명하게 렌더링하고, `WM_WINDOWPOSCHANGING` 논리→물리 앵커 보간·`WM_DPICHANGED` 드래그 상태 유지·양수 `LOGFONT.lfHeight` em 보정·우측 여백(3dp) 정렬을 적용 | `src/hook/titlebar_hook.cpp` |
| **HWiNFO64 등 배경/소유 창 타이틀바 오버레이 Z-순서 전면 노출 해결** | 배경 창 오버레이 표시 시 `HWND_TOP`으로 끌어올리던 `ShowWindow(SW_SHOWNOACTIVATE)` 및 `HWND_NOTOPMOST` 호출을 제거하고, `SyncOverlayZOrderImmediatelyAboveOwner()`로 `GetWindow(owner, GW_HWNDPREV)` 바로 뒤에 원자적으로 배치·표시(`SWP_SHOWWINDOW` + UIPI 재시도 폴백)하도록 교체. 순수 Z-순서 변경 `WM_WINDOWPOSCHANGED`를 생략하지 않고 즉시 재정렬하며, 50ms 워치독에서도 `IsOverlayZOrderAlignedWithOwner()`로 외래 창 침투를 상시 차단 | `src/hook/titlebar_hook.cpp` |

### 76.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 자동화 스위트 (`saeot_tests.exe`)** | **x64 127/127 PASS · x86 127/127 PASS** (신규 v1.9.3 회귀 테스트 3종 포함: 콜드 DirectWrite+GDI 한글/이모지 폰트 대체 재로드 무데드락, HWiNFO64 2단 소유 배경 창 Z-순서 가림 유지, DPI-Unaware 창 `PER_MONITOR_AWARE_V2` 물리 DPI 렌더링) |
| **라이브 데스크톱 실측 검증 (4K 150% / 144 DPI)** | UNAWARE·SYSTEM·PMV2 3종 모두 `REST`/`MID-DRAG`/`POST-DRAG` 전 구간 `ovDpi=144, ovAw=2, vis=True, drift=(0,0)px` 및 배경 HWiNFO 가림 스크린샷 0px 누출 확인 |

---

## 77. v1.10.0 다국어 누락 영역 보완 폰트 · 규칙별 시스템 기본 폴백 · 무한 순환 자동 경고/차단 · CLI 통합 `status` 리포트 (`2026-12-20`)

### 77.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **유니코드 15개 문자 영역 `cmap` 분석기 & DirectWrite/GDI/Uniscribe/Titlebar 다국어 폴백 수정** | 폰트 대체 시 다른 언어·확장 라틴 문자가 누락되는 근본 원인(① 대체 폰트의 유니코드 `cmap` 커버리지 격차, ② DirectWrite `MapCharacters` 내부 OS 폴백 조회가 `FindFamilyName` 훅에 재오염되던 문제, ③ 3순위 공통 스타일의 타 언어 전용 폰트 가로채기, ④ GDI/Uniscribe `ScriptShape` 누락 폴백 미처리)을 해결. 15개 문자 영역(`기본/확장 라틴`, `베트남어`, `그리스어`, `키릴`, `히브리어`, `아랍어`, `태국어`, `데바나가리`, `한글`, `일본어 가나`, `일본어 신자체·국자`, `중국어 간체`, `중국어 번체·정자`, `기호`)의 실측 `cmap` 커버리지 분석기, 규칙별 `fallbackToSystemDefault`(기본 `true`) 및 `regionFallbacks` INI 저장, 3순위 비라틴 스크립트 보호 가드, `IDWriteFontFallbackBuilder` + `FontFallbackTlsGuard` + GDI 256-슬롯 동적 폴백 센티널(`0xFE00..0xFEFF`) 구현 | `src/common/saeot_font_sub.h`, `src/common/saeot_font_sub.cpp`, `src/engine/macos_freetype_engine.h`, `src/engine/macos_freetype_engine.cpp`, `src/hook/dwrite_hook.cpp`, `src/hook/gdi_hook.cpp`, `src/hook/titlebar_hook.cpp` |
| **규칙별 누락 영역 보완 폰트 지정 UI (지원 폰트 전용 자동완성)** | `폰트군 별 대체 규칙` 각 행의 대체 대상 폰트 아래에 **`원본 폰트군에 없는 영역은 시스템 기본 폰트로 렌더링`** 체크박스(기본 켜짐)와 실시간 누락 영역 카드를 배치. 각 누락 영역의 대표 문자 배지(`ÀÉÜÑßçøł`, `込働駅桜広読`, `这说为们国发` 등)와 짝지어진 보완 폰트 칩/`+`/인라인 자동완성은 **해당 영역을 실제로 지원하는 설치 폰트만 필터링**해 자체 서체로 표시하며, 비어 있으면 옵션 1 상태에 따라 시스템 기본 폴백 또는 누락(`□`) 허용 안내를 동적 표시 | `src/ui/MainWindow.xaml.h`, `src/ui/MainWindow.xaml.cpp`, `src/ui/App.xaml.cpp`, `src/common/saeot_i18n.cpp`, `lang/ko.lang`, `lang/en.lang` |
| **폰트 교체 무한 순환(Circular Substitution) 감지 · 원인 경고 · 렌더링 시 자동 차단** | `AnalyzeFontSubstitutionCycles()`로 한/영 이중 별칭(`맑은 고딕`≡`Malgun Gothic`)까지 정규화한 방향 그래프 분석을 구현해 자기 참조(`A→A`), 교차 규칙 순환(`A→B→A`, 3단 이상 `A→B→C→A`), 순환 진입 규칙(`X→A→B→A`), 영역 보완 폰트 자기/교차 순환, 2·3순위 티어의 순환 규칙 충돌(`TargetBlockedByCycle`)을 모두 감지. WinUI 3 상단 붉은 경고 배너·규칙별 순환 경로 원인 박스·CLI 경고로 사유를 명확히 알리고, `CompileSettings()`에서 순환 대상·보완 값을 **실제 렌더링과 레거시 OS 레지스트리 동기화에서 완전히 제외**해 무한 순환을 원천 차단 (비순환 연쇄 규칙 `A→B→C`는 안내 메시지와 함께 안전 평탄화) | `src/common/saeot_font_sub.h`, `src/common/saeot_font_sub.cpp`, `src/ui/MainWindow.xaml.h`, `src/ui/MainWindow.xaml.cpp`, `src/ui/App.xaml.h`, `src/ui/App.xaml.cpp`, `src/ui/winmain.cpp`, `src/cli/main.cpp`, `src/common/saeot_i18n.cpp`, `lang/ko.lang`, `lang/en.lang` |
| **CLI 종합 폰트 렌더링 상태 명령어 `saeot_cli status` 강화 & 문서/IO 스크린샷 최신화** | `saeot_cli status`를 6개 섹션(① 엔진·서비스·권한·설치·채널, ② 렌더링 파이프라인·광학·Windows 평활화/`Avalon.Graphics`·레거시 리부트 대기, ③ EBDT/무힌팅 미러·플랫폼 심볼, ④ 3단계 폰트 교체·누락 영역·무한 순환 검사·우선순위 조정, ⑤ 후킹 프로세스·세션 앱 분포·글리프 통계, ⑥ 추적/오류 진단 로그) 통합 리포트로 전면 확장하고 `--brief` 요약 및 `--font "<폰트명>"` 개별 폰트 실시간 추적 추가. `fontsub fallback`/`region`/`regions` 지원 및 공식 `.io` 사이트 WinUI 3 스크린샷 8종(`v1.10.0` KO/EN × 라이트/다크)과 문서를 최신화 | `src/cli/main.cpp`, `CMakeLists.txt`, `src/**/*.rc`, `README.md`, `README.ko.md`, `docs/05-build-and-deployment.md`, `docs/06-changelog-and-worklog.md`, `docs-site/*` |

### 77.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 자동화 스위트 (`saeot_tests.exe`)** | **x64 136/136 PASS · x86 136/136 PASS** (`[Test 10]` 신규 한/영 i18n·`TrFmt` 정합성 + `[Test 13]` Part 8 유니코드 `cmap` 누락 분석·DirectWrite/GDI/Uniscribe 3종 폴백 정책 + Part 9 자기/2단/3단/진입/한영별칭/영역보완 순환 차단·비순환 연쇄·라이브 DirectWrite/GDI 훅 순환 무시 검증 포함 0 실패) |
| **CLI `status` 및 WinUI 3 시각 검증 (`--standalone-preview`)** | `saeot_cli status` · `--brief` · `--font "Noto Sans KR"` 6개 섹션 출력 확인 및 라이트/다크 × KO/EN 누락 영역 보완·무한 순환 경고 배너·`.io` 공식 스크린샷 8종(`v1.10.0`) 전수 육안 검수 완료 |

---

## 78. v1.11.0 윈도우 UI 시스템 폰트 & 공통 스타일 대표 폰트 주요 문자 영역(C/J/K…) 누락 분석 · 보완 폰트 지정 · 시스템 UI 기본 폴백 (`2026-12-20`)

### 78.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **Tier 2(윈도우 UI 7개) & Tier 3(공통 스타일 3개) 주요 문자 영역 분석 · INI 영속화 · 순환 차단** | 1순위 규칙에만 있던 누락 문자 영역 보완을 2순위(`윈도우 UI 시스템 폰트 교체` 7종) 및 3순위(`공통 스타일 대표 폰트 교체` `Sans-serif`/`Serif`/`Fixed-width`) 전체로 확장. `GetMajorFontUnicodeRegionsMask()`(기본/확장 라틴·한글·일본어 가나·일본어 신자체·중국어 간체·중국어 번체/한국 한자·기호)와 `ComputeMajorMissingRegionsForFont()`로 각 지정 폰트가 렌더링할 수 없는 주요 문자 영역을 실측 분석하고, 재사용 구조체 `FontSlotFallbackPolicy`(`fallbackToSystemDefault = true` 기본값 + `regionFallbacks`)를 `[WindowsUI]`/`[General]` INI 섹션에 하위 호환(레거시 설정은 기본 `true`) 직렬화. `AnalyzeFontSubstitutionCycles()` Pass 4에서 2·3순위 보완 폰트의 자기/교차 규칙 무한 순환을 감지·차단하며 `CompileSettings()`가 순환 차단 항목을 런타임에서 자동 제외 | `src/common/saeot_font_sub.h`, `src/common/saeot_font_sub.cpp` |
| **DirectWrite · GDI · Uniscribe · Titlebar 전 런타임 훅의 2·3순위 보완 폰트 정책 연동** | `fromCustomRule` 전용 가드를 해제하고 `CompiledRuntimeFontSub::slotTargetToPolicy`(1순위 > 2순위 > 3순위) 역방향 매핑을 추가해 OS `SystemParametersInfoW`/`FontSubstitutes`를 거쳐 이미 교체된 폰트 이름(`Segoe UI`→`Malgun Gothic`, `Courier New`→`Consolas` 등)으로 호출되더라도 DirectWrite(`CreateTextFormat`/`MapCharacters`/`IDWriteFontFallbackBuilder`), GDI(`CreateFont*` + Uniscribe `ScriptShape` 동적 256-슬롯 폴백), 레거시 타이틀바(`ResolveRuntimeWinUiComponentFontWithPolicy`)가 모두 지정된 보완 폰트·시스템 UI 기본 폴백(`true`)·누락 허용(`false`) 정책을 동일하게 강제 | `src/hook/dwrite_hook.cpp`, `src/hook/gdi_hook.cpp`, `src/hook/titlebar_hook.cpp` |
| **WinUI 3 2·3순위 카드 누락 영역 보완 UI & CLI 제어 확장** | 2순위 7개 윈도우 UI 카드와 3순위 3개 공통 스타일 카드 하단에 **`미지정·미지원 문자 영역은 시스템 UI 기본 폰트로 렌더링`** 체크박스(기본 켜짐)와 주요 문자 영역 누락 카드를 배치. 각 누락 영역의 대표 문자 배지와 짝지어진 보완 폰트 칩/`+`/인라인 자동완성(해당 영역 지원 설치 폰트만 필터링·라이브 미리보기·순환 차단 경고)을 1순위와 동일한 UX로 구현. CLI에 `fontsub winui fallback/region`, `fontsub common fallback/region` 및 `saeot_cli status` 2·3순위 누락 영역/보완 폰트 출력 추가 | `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.h`, `src/ui/MainWindow.xaml.cpp`, `src/ui/App.xaml.cpp`, `src/cli/main.cpp`, `src/common/saeot_i18n.cpp`, `lang/ko.lang`, `lang/en.lang` |
| **버전 업(`v1.11.0`) · 자동화 테스트 4종 추가 · 문서/IO 스크린샷 최신화** | 버전 `1.11.0` 반영, `tests/saeot_tests.cpp`에 `[Test 2]` 신규 한/영 `TrFmt` 검증 및 `[Test 13]` Part 10(주요 영역 누락 분석·2·3순위 INI 라운드트립/레거시 기본값 `true`·2·3순위 순환 차단·라이브 DirectWrite `MapCharacters` & GDI `ScriptShape` 2·3순위 정책 강제) 추가, 공식 `.io` 사이트 스크린샷 8종(`v1.11.0`) 및 문서 갱신 | `CMakeLists.txt`, `src/**/*.rc`, `tests/saeot_tests.cpp`, `README.md`, `README.ko.md`, `docs/05-build-and-deployment.md`, `docs/06-changelog-and-worklog.md`, `docs-site/*` |

### 78.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 자동화 스위트 (`saeot_tests.exe`)** | **x64 140/140 PASS · x86 140/140 PASS** (`[Test 13]` Part 10 Tier 2/3 주요 문자 영역 누락 분석·INI 하위호환 기본 `true`·순환 차단·라이브 DirectWrite/GDI 훅 강제 검증 4종 신규 추가, 0 실패) |
| **WinUI 3 시각 검증 (`--standalone-preview --demo-showcase`) & CLI 확인** | `--subtab=winui` · `--subtab=common` 라이트/다크 × KO/EN 누락 주요 영역 카드·보완 폰트 칩·시스템 UI 기본 폴백(기본 `true`) 육안 검수 완료, `saeot_cli fontsub help` 및 `status --font "Segoe UI"` 검증 완료 |

---

## 79. v1.11.1 폰트 교체 활성화 시 레거시 타이틀바·GDI/Uniscribe·DirectWrite 컬러 이모지 및 타 플랫폼 전용 심볼 렌더링 보장 (`2026-12-20`)

### 79.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **레거시 타이틀바 오버레이(`RenderStringToPremulBGRA`) · 미리보기(`RenderStringToBGRA`) 플랫폼 심볼 & 컬러 이모지 최우선 라우팅** | `Noto Sans KR`·`Jetendard`·`NanumSquare`·`Malgun Gothic` 등 교체된 캡션 폰트가 자체 `cmap`에 애플 키보드 기호(`⌘⌥⌃⇧⌫⏎…`)나 PUA(``·닌텐도·턱스)를 매핑해 `"Saeot Symbols"`로 넘어가지 않고 가느다란 와이어프레임/어긋난 글리프로 출력되던 문제를 해결. `preferSaeotSymbol`(`!nextIsEmojiVS && IsSaeotSymbolCodepoint`)을 `EnsureSaeotSymbolsFallbackFace()`로 최우선 라우팅하고, 컬러 이모지 전환 시 `HasColorGlyph` 확인 및 `Saeot Symbols`/컬러 폰트 합성 플래그(`kSynthNone`) 제거를 적용. `IsEmojiCodepoint`에 UTS #51 기본 이모지(`U+25FD..25FE` `◽◾`)를 추가하고 `LookupEmojiCodepointForGlyph`에서 `Saeot Symbols` 구간을 제외해 `⌨`/`⏏`(비 `U+FE0F`) 오분류를 차단 | `src/engine/macos_color_emoji.cpp`, `src/engine/macos_freetype_engine.cpp` |
| **엔진 폴백 코어(`ResolveSystemFallbackGlyph` · `ResolvePolicyFallbackGlyph`) 컬러 이모지 상시 보호** | `ResolveSystemFallbackGlyph()`가 `EnsureSystemEmojiFace()`를 포함하지 않아 누락 영역의 시스템 기본 폴백 경로에서 컬러 이모지가 단색 `Segoe UI Symbol`로 강등되거나 SMP 이모지가 누락되던 결함과, `ResolvePolicyFallbackGlyph()`가 단색 `SymbolsPunct` 보완 폰트나 `fallbackToSystemDefault = false` 설정 시 컬러 이모지를 가로채거나 `□`로 숨기던 결함을 수정. `IsSaeotSymbolCodepoint` 직후 `IsEmojiCodepoint`를 최우선으로 `EnsureSystemEmojiFace()`에 연결해 누락 영역 정책과 무관하게 컬러 이모지와 타 플랫폼 전용 문자가 반드시 정상 출력되도록 보장 | `src/engine/macos_freetype_engine.cpp` |
| **레거시 타이틀바 훅(`titlebar_hook.cpp`) 세대 캐시 무효화 & 동일 패밀리 정책 조회 보완** | 설정 세대(`gen`) 변경 시 `g_captionMetricsCache`/`g_customCaptionFaceCache`를 즉시 갱신(`g_lastCaptionCacheGen`)하고, OS 기본 캡션 패밀리와 동일한 폰트를 지정하면서 누락 영역 정책을 설정한 경우에도 `LookupRuntimeFontSubPolicyForBaseFamily()`로 정책이 누락 없이 전달되도록 보강 | `src/hook/titlebar_hook.cpp` |
| **GDI/Uniscribe(`gdi_hook.cpp`) & DirectWrite(`dwrite_hook.cpp`) 컬러 이모지/플랫폼 심볼 보호 (앱 호환성 유지)** | `PatchScriptShapeForSaeotSymbols_Impl`에서 누락된 컬러 이모지(명시적 `⌨️`/`⏏️` + `U+FE0F` 포함)를 `ResolvePolicyFallbackGlyph`보다 먼저 `EnsureSystemEmojiFace()` 동적 센티널로 구출하고 `PatchScriptPlaceForSaeotSymbols_Impl`에서 컬러 폰트(`allowColor=true`, `kSynthNone`) 폭을 정확히 측정(아이콘/심볼 폰트 `isIconFont`는 100% 보존). DirectWrite `BuildRuleChainedFallbackLocked()`에 **Stage 1B (`Segoe UI Emoji`)**를 `SymbolsPunct` 보완 폰트 및 `fallbackToSystemDefault` 분기 앞에 무조건 추가하고 `EvaluatePolicyForDWriteMapChars()`에서도 보호 이모지·플랫폼 심볼의 억제/가로채기를 차단하고 미매핑 이모지를 `Segoe UI Emoji`로 직접 구출 | `src/hook/gdi_hook.cpp`, `src/hook/dwrite_hook.cpp` |
| **버전 업(`v1.11.1`) · 자동화 회귀 테스트 4종 추가 · 문서/IO 최신화** | `CMakeLists.txt` 및 4종 `.rc` 버전 `1.11.1` 반영, `tests/saeot_tests.cpp` `[Test 13]` Part 11(엔진 `ResolveSystemFallbackGlyph`/`ResolvePolicyFallbackGlyph` · 레거시 타이틀바 `RenderStringToPremulBGRA` · 라이브 DirectWrite `MapCharacters`/규칙 `Stage 1B` · 라이브 GDI/Uniscribe `ScriptShape`+`ExtTextOutW` 32비트 DIB 컬러 픽셀 검증) 4종 추가 및 문서·`.io` 버전 갱신 | `CMakeLists.txt`, `src/**/*.rc`, `tests/saeot_tests.cpp`, `README.md`, `README.ko.md`, `docs/05-build-and-deployment.md`, `docs/06-changelog-and-worklog.md`, `docs-site/*` |

### 79.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 자동화 스위트 (`saeot_tests.exe`)** | **x64 144/144 PASS · x86 144/144 PASS** (`[Test 13]` Part 11 엔진/타이틀바/DirectWrite/GDI 4종 회귀 테스트 신규 통과, 0 실패) |
| **레거시 타이틀바 시각 검증 (`RenderStringToPremulBGRA`)** | `Segoe UI`, `Noto Sans KR Medium`(`Sys=1`/`Sys=0+SymbolsPunct`), `Jetendard`(`Sys=1`), `Consolas`(`Sys=0+SymbolsPunct`) 5종 조건에서 `🚀 😀 ✨ ❤️ ⚠️ ⌨️ ◽` 풀컬러 이모지 및 ` ⌘⌥⌃⇧⌫⏎ ⒶⒷ 🐧` 4종 플랫폼 심볼 균일 렌더링 육안 검증 완료 |

---

## 80. v1.11.2 폰트 교체 대상 폰트 입력란 `입력 취소` · `대체 폰트 지정 안함` 버튼 추가 및 편집 중단 시 연쇄 드롭다운·기존 값 유실 수정 (`2026-12-20`)

### 80.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **대체 대상 폰트 입력란 우측 `입력 취소` · `대체 폰트 지정 안함` 버튼 추가 (전체 3개 탭)** | `폰트군 별 대체 규칙`(1순위 대상 폰트·영역 보완 인라인 편집기), `윈도우 UI 시스템 폰트 교체`(2순위 7종 카드·영역 보완), `공통 스타일 대표 폰트 교체`(3순위 3종 카드·영역 보완)의 모든 대체 대상 폰트 입력란 우측 끝에 **`입력 취소` (`Cancel`)** 및 **`대체 폰트 지정 안함` (`No Replacement`)** 버튼을 배치. `입력 취소` 클릭 시 제안 목록을 접고 원래 적용되어 있던 값을 그대로 유지하며, `대체 폰트 지정 안함` 클릭 시 제안 목록을 접고 대체 폰트를 비워 시스템 기본값으로 복귀. 좁은 창(Compact Tier 0)에서는 버튼 쌍이 다음 줄로 깔끔하게 줄바꿈되어 잘림 0% 유지 | `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.h`, `src/ui/MainWindow.xaml.cpp`, `src/common/saeot_i18n.cpp`, `lang/ko.lang`, `lang/en.lang` |
| **편집 중단 시 다른 항목 드롭다운 연쇄 활성화 근본 해결 (`GotFocus` 자동 열림 제거 + 중립 포커스 파킹)** | 기존 `GotFocus` 핸들러가 `IsSuggestionListOpen(true)`를 호출해 인라인 편집기 닫기·버튼 숨김·칩 삭제 시 WinUI `FocusManager`가 인접 `AutoSuggestBox`로 포커스를 넘기며 다른 항목의 제안 목록이 자동 열리던 원인을 제거. 제안 목록은 사용자의 명시적 클릭(`PointerPressed`)·타이핑(`TextChanged(UserInput)`)·아래 화살표(`Down`)에서만 열도록 전환하고, `FontSubFocusSink` 중립 포커스 파킹 + `AllowFocusOnInteraction(false)` + 300ms 자동 열림 억제 가드(`m_suppressFontAutoOpenUntilTick`) 및 `IsElementOrDescendantFocused()`(내부 `TextBox` 포커스 판별)를 적용 | `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.h`, `src/ui/MainWindow.xaml.cpp` |
| **이미 입력된 항목 편집 중단 시 기존 값 보존 (`WirePersistentTargetFontPicker` · `BuildInlineFontEditorControl`)** | `TextChanged`·`SuggestionChosen`·`LostFocus`·칩/탭 전환 시 임시 입력값을 `m_fontSubDraft`에 덮어쓰던 경로를 제거하고 최종 확정을 `QuerySubmitted`(목록 선택 또는 `Enter`) 및 `대체 폰트 지정 안함` 버튼으로 단일화. `PreviewKeyDown`에서 `Escape`를 WinUI `AutoSuggestBox` 내부 텍스트 삭제보다 먼저 가로채 원래 값을 보존하며, 다른 항목 클릭·포커스 이탈·탭 전환 시에도 원래 입력되어 있던 값을 그대로 복원. 인라인 편집기는 `Loaded` 시점에 전체 후보 목록을 열어 기존 값이 있는 칩을 눌러도 바로 전체 목록을 탐색 가능 | `src/ui/MainWindow.xaml.cpp` |
| **버전 업(`v1.11.2`) · 다국어 검증 테스트 추가 · 문서/IO 최신화** | `CMakeLists.txt` 및 4종 `.rc` 버전 `1.11.2` 반영, `tests/saeot_tests.cpp`에 신규 4종 i18n 키(`gui.fontsub.btn.cancel_edit*`, `gui.fontsub.btn.no_replacement*`) 한/영 및 외부 `.lang` 팩 검증 추가, 문서·`.io` 버전 최신화 | `CMakeLists.txt`, `src/**/*.rc`, `tests/saeot_tests.cpp`, `README.md`, `README.ko.md`, `docs/05-build-and-deployment.md`, `docs/06-changelog-and-worklog.md`, `docs-site/*` |

### 80.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 자동화 스위트 (`saeot_tests.exe`)** | **x64 144/144 PASS · x86 144/144 PASS** (신규 KO/EN 및 `.lang` 4종 키 검증 포함, 0 실패) |
| **WinUI 3 인터랙티브 자동화 & 시각 검증 (`--standalone-preview --demo-showcase`)** | Common Style 탭(`입력 취소` 원복 · `Serif→Mono` 편집 중단 원복 · `Escape` 원복 · `대체 폰트 지정 안함` 비우기 · 연쇄 드롭다운 0건), Tab 1 인라인 대상 폰트 편집기(클릭 즉시 제안 목록 오픈 · `입력 취소` 원복 · 다른 칩 클릭 중단 시 원복 · `대체 폰트 지정 안함` 비우기 · 연쇄 드롭다운 0건), KO/EN × 라이트/다크 × 와이드/좁은 창(Tier 0) 및 WinUI 탭 레이아웃 전수 육안 확인 완료 |

---

## 81. v1.11.3 3단계 폰트 교체 누락 문자 영역의 대체 전 본래·시스템 기본 폰트 폴백 전면 수정 (`2026-12-20`)

### 81.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **3단계 정책 원폰트 추적 및 Win32 굵기 서브패밀리 매칭** | `RuntimeFontSubPolicy`에 `originalRequestedFont` 및 `HasAnyOriginalSource()`를 추가하고, 1티어(폰트군 별 규칙)·2티어(Windows UI 7종)·3티어(공통 스타일 3종) 모두 백업된 OS 원폰트와 실제 요청 폰트를 `originalInstalledSources` 맨 앞에 채우도록 개선. `"Jetendard Medium"`·`"Cascadia Code SemiBold"` 등 Win32 굵기/스타일 서브패밀리 이름도 접미사 정규화(`StripWeightStyleSuffixLower`)로 정책 조회가 누락되지 않도록 수정 | `src/common/saeot_font_sub.h`, `src/common/saeot_font_sub.cpp` |
| **DirectWrite 정책 게이트 제거, `sysCol`·`SetFontFamilyName`·`SetFontFallback` 후킹 및 브라우저 2단계 폴백 루프 차단** | 기본값(`fallbackToSystemDefault == true`, 영역별 보조 폰트 미지정)에서 규칙 폴백 부착이 건너뛰어지던 게이트를 제거하고, `CreateTextFormat(..., sysCol, ...)`(WinUI 3/메모장/탐색기/D2D) 지원, `IDWriteTextLayout::SetFontFamilyName`(slot 31)·`IDWriteTextFormat1::SetFontFallback`(slot 34)·`IDWriteTextLayout2::SetFontFallback`(slot 78) vtable 훅 추가. `BuildRuleChainedFallbackLocked` Stage 2C 및 `EvaluatePolicyForDWriteMapChars`에서 대체 전 본래 요청 폰트(로케일·스크립트 우선)를 일반 OS 추측보다 최우선 체이닝. 또한 Chromium/Edge/Electron/Skia/Firefox의 `MapCharacters → FindFamilyName / FontSet::GetMatchingFonts` 2단계 폴백이 다시 대상 폰트로 되돌아가지 않도록 단기 TLS + 크로스-스레드 브라우저 IPC 바이패스 가드를 구현 | `src/hook/dwrite_hook.cpp` |
| **GDI / Uniscribe / FreeType 엔진 / 타이틀바 폴백 수정** | `RecordSubHfontPolicy`의 2·3티어 누락 게이트를 제거하고 `GetStockObject(DEFAULT_GUI_FONT)`·`ExtTextOutW`·`GetGlyphOutlineW` 모두 정책 폴백(`ResolvePolicyFallbackGlyph`)을 적용. `ScriptShape*`가 `USP_E_SCRIPT_NOT_IN_FONT`를 반환할 때 Uniscribe의 즉시 OS 폴백 `CreateFontIndirectW`가 가로채지지 않도록 단기 바이패스를 추가. `MacOSFreeTypeEngine`의 원폰트 최우선 탐색, ASCII(`< 0x80`) 폴백 허용, `FindFamilyName` 리다이렉션 우회 및 Windows 11 `Nirmala.ttc` 경로 수정 | `src/hook/gdi_hook.cpp`, `src/engine/macos_freetype_engine.cpp` |
| **레지스트리 `FontSubstitutes` 스크립트 호환성 보호** | `ComputeDesiredFontSubstitutesPlan`에서 `맑은 고딕`/`Malgun Gothic` 등 지역 OS 폴백 키가 해당 스크립트를 포함하지 않는 폰트(예: `Consolas`, `Georgia`)로 덮어씌워져 Windows 커널 GDI `FontLink`가 손상되는 현상을 방지 | `src/common/saeot_safety.cpp` |
| **버전 업(`v1.11.3`) · 3단계 폴백 회귀 테스트 추가 · 문서/IO 최신화** | `CMakeLists.txt` 및 4종 `.rc` 버전 `1.11.3` 반영, `tests/saeot_tests.cpp`에 `[Test 13]` Part 12 4종 회귀 테스트(3티어 DirectWrite `null/sysCol/SetFontFamilyName/SetFontFallback`, 브라우저 2단계 루프 방지·서브패밀리, GDI/Uniscribe 아랍어·태국어/`GetGlyphOutlineW`/`GetStockObject`, FreeType 원폰트 우선·ASCII·`Nirmala.ttc`) 및 `FontSubstitutes` 한글 키 보호 검증 추가 | `CMakeLists.txt`, `src/**/*.rc`, `tests/saeot_tests.cpp`, `README.md`, `README.ko.md`, `docs/05-build-and-deployment.md`, `docs/06-changelog-and-worklog.md`, `docs-site/*` |

### 81.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 자동화 스위트 (`saeot_tests.exe`)** | **x64 148/148 PASS · x86 148/148 PASS** (`[Test 13]` Part 12 신규 4종 회귀 테스트 및 `FontSubstitutes` 한글 키 보호 검증 포함, 0 실패) |
| **실환경 폰트 프로브 검증 (`Jetendard` · `Cascadia Code` · `NanumSquare` · `Consolas` · `Arial`)** | 3개 티어 전체에서 DirectWrite(`null`/`sysCol`/`SetFontFamilyName`/`SetFontFallback`), 브라우저 2단계 `MapCharacters → FindFamilyName`, GDI(`ExtTextOutW`/`DrawTextW`/`GetGlyphOutlineW`/`ScriptStringAnalyse`) 누락 0건 확인 |

---

## 82. v1.11.4 폰트 교체 활성 시 `conhost.exe` 타이틀바·탐색기/파일 대화상자 주소/검색창·Direct2D 컬러 이모지 및 타 OS 심볼 전면 수정 (`2026-12-21`)

### 82.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **`conhost.exe` 등 `WS_EX_LAYERED` (`LWA_ALPHA`) 레거시 타이틀바 오버레이 지원 및 호환성 보존** | Windows 11 `conhost.exe`(`ConsoleWindowClass`)가 기본으로 `WS_EX_LAYERED` + `LWA_ALPHA=255`(`exStyle=0xC0110`)를 설정하고 win32k가 `GetWindowThreadProcessId`를 자식 `cmd.exe` PID/TID로 스푸핑해 타이틀바 오버레이가 생성되지 않던 근본 원인 해결. `IsUnsupportedLayeredWindow`를 도입하여 `LWA_ALPHA` 표준 `WS_CAPTION` 창은 소유자 불투명도(`SourceConstantAlpha`)와 함께 지원하되, GPU HUD·WPF `AllowsTransparency=True`·투명 CEF 크롬 등 퍼픽셀 `UpdateLayeredWindow` / `LWA_COLORKEY` / `WS_EX_TRANSPARENT` 창은 계속 엄격하게 제외. `IsWindowOwnedByCurrentThread` (`EnumThreadWindows` 폴백), `IsOverlayZOrderAlignedWithOwner`, `Hook_SetWindowTextW`/`Hook_ShowWindow`의 `ConsoleWindowClass` 크로스 스레드 동기화 보강 | `src/hook/titlebar_hook.cpp` |
| **UxTheme `DrawThemeTextEx` (`DTT_COMPOSITED` / `DTT_CALLBACK`) · `DrawThemeText` 컬러 이모지 및 타 OS 심볼 보존** | Windows `uxtheme.dll`이 탐색기·공용 파일 열기 대화상자(`p4merge` 등) 주소 경로 표시줄(`ToolbarWindow32`)과 검색창(`SearchEditBoxWrapperClass` → `explorerframe.dll` `DTT_COMPOSITED \| DTT_CALLBACK`)을 흑백 마스크 DIB로 렌더링해 컬러 이모지를 단색 회색으로 뭉개던 현상 해결. `uxtheme.dll!DrawThemeTextEx` 및 `DrawThemeText`를 동적 후킹(`GetProcAddress`, 정적 링크 0)하여 `DT_CALCRECT`/`DTT_CALCRECT`/글로우/그림자/테두리 없는 일반·콜백 컴포지트 텍스트에서 테마 색상(`DTT_TEXTCOLOR`/`GetThemeColor`)과 프리멀티플라이드 알파(`BeginBufferedPaint(AC_SRC_ALPHA)`)를 그대로 보존하면서 컬러 이모지와 `Saeot Symbols`(` ⌘ ⌥ ⌃ ⇧ Ⓐ 🐧`)를 원본 색·모양으로 출력 | `src/hook/gdi_hook.cpp` |
| **Direct2D 자동 컬러 폰트 활성화 (`DrawText` / `DrawTextLayout`)** | `ID2D1RenderTarget` / `ID2D1DeviceContext`의 `DrawText`(vtable slot 27) 및 `DrawTextLayout`(slot 28)에 `D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT`를 안전하게 자동 부여(`DXGI_FORMAT_A8_UNORM` 마스크 타겟 제외)해 `D2D1_DRAW_TEXT_OPTIONS_NONE`을 쓰는 Direct2D 앱에서도 컬러 이모지가 단색으로 떨어지지 않도록 개선 | `src/hook/d2d_gdiplus_hook.cpp` |
| **불투명 XRGB(`alpha=0`) 이모지 블렌딩·LCD 프리멀티플라이드 표면 외곽선 보정** | `MacOSGammaBlender::BlendPremultipliedBGRAOverOpaque`를 추가하여 GDI `FillRect` / `IDWriteBitmapRenderTarget` 등 `alpha=0` 밝은 배경 위 컬러 이모지 안티앨리어싱 외곽선이 어둡게 클램핑되는 현상 제거. `isPremulArgbSurface` 투명 ARGB 표면 위 LCD 서브픽셀 모드도 평균 커버리지 프리멀티플라이드 블렌딩으로 전환해 라이트/다크 `BeginBufferedPaint` 검은 외곽선 원천 차단 | `src/engine/macos_blending.h`, `src/engine/macos_blending.cpp`, `src/engine/macos_freetype_engine.cpp`, `src/hook/gdi_hook.cpp`, `src/hook/dwrite_hook.cpp` |
| **버전 업(`v1.11.4`) · `[Test 14]` x64 회귀 테스트 추가 · 문서/IO 최신화** | `CMakeLists.txt` 및 4종 `.rc` 버전 `1.11.4` 반영, `tests/saeot_tests.cpp`에 `[Test 14]` 7종 회귀 테스트(`BlendPremultipliedBGRAOverOpaque`, `conhost.exe` `WS_EX_LAYERED` `LWA_ALPHA=255` 타이틀바 및 퍼픽셀/`LWA_COLORKEY`/`WS_EX_TRANSPARENT` 제외 검증, Dark/Light `BeginBufferedPaint(AC_SRC_ALPHA)` + `DTT_COMPOSITED`, `explorerframe.dll` `DTT_COMPOSITED \| DTT_CALLBACK`, 레거시 `DrawThemeText`/`DT_CALCRECT`, Direct2D `DrawText`/`DrawTextLayout(NONE)`) 추가 | `CMakeLists.txt`, `src/**/*.rc`, `tests/saeot_tests.cpp`, `README.md`, `README.ko.md`, `docs/05-build-and-deployment.md`, `docs/06-changelog-and-worklog.md`, `docs-site/*` |

### 82.2 검증 결과

| 항목 | 결과 |
|---|---|
| **x64 Release 전체 빌드 & 자동화 스위트 (`saeot_tests.exe`)** | **x64 155/155 PASS** (`[Test 14]` 신규 7종 포함, 0 실패) |
| **실제 Windows 11 `IFileOpenDialog` · `conhost` 패턴 `WS_EX_LAYERED` 타이틀바 육안 시각 검증** | 폰트 교체(`Noto Sans KR Medium`) 활성 상태에서 공용 파일 대화상자 주소 표시줄(`Dir_🤩_`)·검색창(`Search Dir_🤩_`), `WS_EX_LAYERED (LWA_ALPHA=255)` 타이틀바(`D:\Data\ 🤩 😍 ⌘ Ⓐ 🐧`), 다크/라이트 `BeginBufferedPaint` 및 Direct2D 전 경로 풀컬러·무결점 렌더링 확인 |

---

## 83. v1.11.5 `폰트 교체` 크롬 스타일 연결형 탭 디자인 개편 및 탭별 독립 활성화 체크박스 배치 (`2026-12-21`)

### 83.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **크롬 브라우저 스타일 연결형 탭 디자인 & 마스터 체크박스 제거** | `폰트 교체` 페이지 하단의 마스터 체크박스(`폰트 대체 기능 활성화`) 및 각 하위 페이지 내부의 활성화 체크박스를 제거하고, 3개 하위 탭(`폰트군 별 대체 규칙` · `윈도우 UI 시스템 폰트 교체` · `공통 스타일 대표 폰트 교체`)을 크롬 브라우저처럼 활성 탭과 아래 페이지 컨테이너(`FontSubConnectedPageFrame`)가 0px 이음새 없이 자연스럽게 연결되는 디자인으로 개편. 활성 탭 상단 티어별 강조 바, 비활성 탭 간 크롬 세로 구분선·호버 하이라이트, 반응형(좁은 창) 여백 최적화 적용 | `src/ui/App.xaml`, `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.h`, `src/ui/MainWindow.xaml.cpp`, `src/ui/pch.h` |
| **각 탭 타이틀 옆 독립 활성화 체크박스 & `rulesEnabled` 설정·CLI·다국어 동기화** | 3개 탭 타이틀 바로 옆에 독립 활성화 체크박스를 배치(클릭 시 탭 전환과 분리 동작, 툴팁·UI 자동화 이름 지원). `FontSubstitutionSettings::rulesEnabled` 및 `RulesEnabled=0/1` INI 저장/로드(구버전 INI 하위 호환 마이그레이션 포함), `saeot_cli fontsub rules on\|off` 명령, 3개 탭 상태 표시 문구(`gui.fontsub.saved_active_v3`, `balloon.fontsub_saved.msg_on_v3`) 추가 | `src/common/saeot_font_sub.h`, `src/common/saeot_font_sub.cpp`, `src/common/saeot_i18n.cpp`, `lang/ko.lang`, `lang/en.lang`, `src/cli/main.cpp`, `src/ui/TrayBackend.cpp`, `src/ui/App.xaml.cpp` |
| **버전 업(`v1.11.5`) · 회귀 테스트 추가 · 문서/IO 최신화** | `CMakeLists.txt` 및 4종 `.rc` 버전 `1.11.5` 반영, `tests/saeot_tests.cpp`에 `RulesEnabled` 독립 격리·INI 왕복·구버전 마이그레이션 검증 추가, `README`·`docs`·`docs-site` 버전 최신화 | `CMakeLists.txt`, `src/**/*.rc`, `tests/saeot_tests.cpp`, `README.md`, `README.ko.md`, `docs/05-build-and-deployment.md`, `docs/06-changelog-and-worklog.md`, `docs-site/*` |

### 83.2 검증 결과

| 항목 | 결과 |
|---|---|
| **x64 Release 빌드 & 자동화 스위트 (`saeot_tests.exe`)** | **x64 156/156 PASS** (`RulesEnabled` 독립 활성화·우선순위 격리·마이그레이션 회귀 테스트 포함, 0 실패) |
| **WinUI 3 실화면 시각 검증 (`--standalone-preview --demo-showcase`)** | 라이트/다크 × KO/EN × 와이드(`1820px`)/좁은 창(`840px`)에서 3개 크롬 연결형 탭 0px 무이음새 연결, 탭 타이틀 옆 체크박스 정렬, 마스터 체크박스 제거 및 하단 저장 바 레이아웃 확인 |

---

## 84. v2.0.0 `macOS 키 입력 방식 지원 (실험적 기능)` 정식 출시, 연속 입력 추적기 구현 및 문서·IO·스크린샷 전면 최신화 (`2026-12-21`)

### 84.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **macOS 특수문자 단축키 (94종) & macOS식 서브워드(CamelCase+기호) 커서 이동 엔진** | `src/common/saeot_mac_input.h/.cpp`와 `src/service/mac_input_engine.h/.cpp`에 시스템 전역 `WH_KEYBOARD_LL` + STA `IUIAutomation` (`TextPattern2`/`TextPattern`) + 클래식 Win32 `Edit` 고속 경로 구현. ① **94종 macOS Option / Option+Shift 단축키**(물리 스캔코드 기반 한/영 IME 무관 · 데드키 5종 1타 즉시 출력 · `⌥+⇧+K =  (U+F8FF)` 포함 · 항목별 비활성화 시 원본 키 유지 · 예외 앱 관리)와 ② **macOS식 서브워드 커서 이동**(기본 꺼짐 · CamelCase/약어/숫자/공백/기호/한글/UTF-16 서로게이트/CRLF 경계 · UIA 불가 시 `Ctrl+←/→` 폴백 또는 원본 입력 수용 선택 · 예외 앱 관리). 한국어 103/106키 키보드 자동 감지(`왼쪽 Alt` — 오른쪽 한/영 키 보존) vs 표준 키보드(`양쪽 Alt`), 비활성 또는 안티치트·보호 게임 실행 시 `UnhookWindowsHookEx` 즉시 완전 해제(유휴 `vgtray.exe` 오탐 방지 포함) | `src/common/saeot_mac_input.h`, `src/common/saeot_mac_input.cpp`, `src/service/mac_input_engine.h`, `src/service/mac_input_engine.cpp`, `src/service/main.cpp`, `src/setup/setup_core.cpp`, `CMakeLists.txt` |
| **트리거 홀드 연속 입력 버그 근본 수정 (`MacInputModifierTracker`)** | 트리거 키(Alt 등)를 누른 채 연속 입력할 때 1회차 이후 `SendInput(KEYUP)` 합성 해제 때문에 `GetAsyncKeyState()`가 물리 키를 해제된 것으로 오인해 2타 이후 동작하지 않던 문제 해결. 물리적 눌림 상태와 합성 억제 상태를 엄격 분리한 `MacInputModifierTracker`를 도입해 `SelfHealUnsuppressed()`가 억제 중인 키를 건드리지 않도록 보장하고, 억제 중 하드웨어 모디파이어 오토리피트 및 최종 중복 키업을 삼키며, 연속 서브워드 이동에 18ms UIA 페이싱 적용 | `src/common/saeot_mac_input.h`, `src/common/saeot_mac_input.cpp`, `src/service/mac_input_engine.cpp`, `tests/saeot_tests.cpp` |
| **WinUI 3 `macOS 키 입력 방식 지원` + `실험적 기능` 배지 · 트레이 · CLI 통합** | 환경설정 창에 크롬 스타일 연결형 2탭(`macOS 특수문자 단축키` · `macOS식 서브워드 커서 이동`), 94종 검색·일괄 제어 타일, 예외 앱 칩, CamelCase 인터랙티브 테스트란을 구현하고, 명칭을 **`macOS 키 입력 방식 지원`**으로 통일하며 내비게이션 사이드바(`실험적`)·페이지 상단 헤더(`● 실험적 기능` Amber 필 배지)·트레이 메뉴(`(실험적)`)·CLI(`saeot_cli status` / `saeot_cli macinput`) 전반에 실험적 기능 마킹을 일관 반영 | `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.h`, `src/ui/MainWindow.xaml.cpp`, `src/ui/TrayBackend.h`, `src/ui/TrayBackend.cpp`, `src/ui/App.xaml.cpp`, `src/ui/winmain.cpp`, `src/common/saeot_i18n.cpp`, `lang/ko.lang`, `lang/en.lang`, `src/cli/main.cpp` |
| **v2.0.0 정식 릴리스 · 문서·IO 사이트·16종 HiDPI 스크린샷 전면 최신화** | 프로젝트 버전을 `2.0.0`으로 상향하고, `README.ko.md` · `README.md` · `FAQ.md` · `docs/*` 및 `docs-site/*` 전체에 `macOS 키 입력 방식 지원 (실험적 기능)`·크롬 스타일 연결형 탭·`v2.0.0` 내용을 반영. 150% HiDPI(`DPI=144`) 환경에서 렌더링·폰트 교체·macOS 특수문자·macOS 서브워드 4개 화면 × 한/영 × 라이트/다크 총 16장 스크린샷을 새로 캡처·육안 검증해 반영 | `CMakeLists.txt`, `src/common/saeot_shared.h`, `src/ui/SaeotWinUI.vcxproj`, `scripts/build.ps1`, `src/**/*.rc`, `README*.md`, `FAQ.md`, `docs/*.md`, `docs-site/*`, `docs-site/assets/*.png` |

### 84.2 검증 결과

| 항목 | 결과 |
|---|---|
| **x64 Release 빌드 & 전체 자동화 스위트 (`saeot_tests.exe`)** | **162/162 PASS, 0 FAILED** (`[Test 15]` macOS 94종 단축키 · 자동 트리거 · `mac_input.ini` 왕복 · 서브워드 경계 · `MacInputModifierTracker` 연속 입력 · 안티치트 가드 포함) |
| **WinUI 3 v2.0.0 16종 스크린샷 육안 검증 (`--standalone-preview --demo-showcase`)** | 렌더링 · 폰트 교체 · macOS 특수문자 · macOS 서브워드 × KO/EN × 라이트/다크 전수 육안 확인 (`v2.0.0 · Release`, 사이드바 `macOS 키 입력 방식 지원 [실험적]` 잘림 0%, 페이지 상단 `● 실험적 기능` 배지 및 크롬 연결형 탭 무결점 확인) |

---

## 85. v2.0.1 `macOS 키 입력 지원` 명칭 간결화, 특수문자 단축키 옵션 기호(`⌥`) 표기 및 서브워드 `Backspace`·`Delete` 삭제 구현 (`2026-12-21`)

### 85.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **메뉴 · 헤더 · CLI 명칭 `macOS 키 입력 지원` 변경** | UI 내비게이션·페이지 헤더·툴팁·CLI·언어팩·문서·GitHub Pages 전반의 `macOS 키 입력 방식 지원`을 간결한 **`macOS 키 입력 지원`**으로 통일하고, 이에 맞춰 사이드바 폭(`OpenPaneLength="272"`)을 깔끔하게 조정 | `src/common/saeot_i18n.cpp`, `src/ui/MainWindow.xaml`, `src/cli/main.cpp`, `lang/ko.lang`, `README.ko.md`, `FAQ.md`, `docs/*`, `docs-site/*` |
| **macOS 특수문자 단축키 `Alt` → 옵션 기호(`⌥`) 표기** | `MacInputTriggerKeyShortLabel`의 `Alt`/`LAlt`/`RAlt`/`Ctrl+Alt` 문자열을 **`⌥`/`L⌥`/`R⌥`/`Ctrl+⌥`**로 변경하여 94종 특수문자 타일과 `saeot_cli macinput chars shortcut list`에서 macOS 스타일 `⌥+`, `⌥+⇧+` 키캡으로 직관적으로 표시되도록 개선하고 키캡 폰트 폴백(`Segoe UI, SaeotSymbols, Segoe UI Symbol, Consolas`) 보강 | `src/common/saeot_mac_input.cpp`, `src/ui/MainWindow.xaml.cpp` |
| **macOS식 서브워드 `Backspace` / `Delete` 삭제 기능 구현** | `macOS식 서브워드 커서 이동` 활성 시 `Trigger + Backspace`(이전 서브워드 경계까지 삭제) 및 `Trigger + Delete`(다음 서브워드 경계까지 삭제) 지원 추가. `ComputeSubwordDeleteRange` 순수 헬퍼를 도입해 기존 선택 영역이 있으면 해당 선택 영역만 삭제하고, 축소 커서에서는 CamelCase/약어/숫자/기호/UTF-16 서로게이트 경계까지 삭제. Win32 `Edit`는 `EM_SETSEL` + `EM_REPLACESEL(bCanUndo=TRUE)`로 즉시 삭제(읽기 전용 보호), UIA는 `Shift+Arrow` 선택 후 `VK_BACK` 원자적 삭제로 네이티브 Undo 보존 및 `Shift+Delete` 클립보드 잘라내기 부작용 차단, UIA 불가 시 `Ctrl+Backspace`/`Ctrl+Delete` 폴백 또는 원본 유지, `Ctrl+Alt+Delete` Windows SAS 절대 비간섭 보호, 트리거 홀드 연속 삭제(22ms UIA 페이싱) 지원 | `src/common/saeot_mac_input.h`, `src/common/saeot_mac_input.cpp`, `src/service/mac_input_engine.cpp`, `src/common/saeot_i18n.cpp`, `src/cli/main.cpp` |
| **버전 업(`v2.0.1`) · 단위 테스트 확장 · 스크린샷/문서 최신화** | `CMakeLists.txt`·`saeot_shared.h`·`SaeotWinUI.vcxproj`·`build.ps1`·4종 `.rc` 버전 `2.0.1` 상향, `tests/saeot_tests.cpp` `[Test 15]`에 `⌥` 키캡 및 `ComputeSubwordDeleteRange`(연속 `Backspace`/`Delete`, 선택 영역, UTF-16 서로게이트) 검증 추가, 16종 HiDPI 스크린샷 및 IO 사이트 최신화 | `CMakeLists.txt`, `src/common/saeot_shared.h`, `src/ui/SaeotWinUI.vcxproj`, `scripts/build.ps1`, `src/**/*.rc`, `tests/saeot_tests.cpp`, `docs-site/*` |

### 85.2 검증 결과

| 항목 | 결과 |
|---|---|
| **x64 Release 빌드 & 전체 자동화 스위트 (`saeot_tests.exe`)** | **163/163 PASS, 0 FAILED** (`⌥` 단축키 라벨 및 `ComputeSubwordDeleteRange` Backspace/Delete 회귀 테스트 포함) |
| **WinUI 3 v2.0.1 스크린샷 육안 검증 (`--standalone-preview --demo-showcase`)** | 좌측 사이드바 `macOS 키 입력 지원 [실험적]`, 94종 특수문자 타일 `⌥+\`` / `⌥+1` / `⌥+2` 기호 표시 및 서브워드 `Backspace / Delete` 안내 문구 무결점 확인 |

---

## 86. v2.0.2 업데이트 확인 실패(`HTTP 403` 레이트 리밋 · 대용량 페이로드 · 중복 호출) 근본 해결 (`2026-12-22`)

### 86.1 원인 분석
- **GitHub REST API 비인증 IP 제한 (`HTTP 403`)**: `api.github.com`은 동일 공인 IP 기준 시간당 60회 제한이 있으며, 트레이 자동 확인·설정 창·CLI·공유 NAT/회사망에서 소진되면 즉시 `HTTP 403`으로 업데이트 확인이 실패함.
- **비압축 대용량 페이로드 (`per_page=100`, ~1 MB) + 짧은 타임아웃**: 76개 릴리스가 누적되며 응답이 ~963 KB까지 커졌으나 WinHTTP 압축(`gzip`)과 조건부 캐시(`ETag` / `304 Not Modified`)가 미적용되어 전송 지연·타임아웃 및 쿼터 소모가 가중됨.
- **UI 채널 변경 시 중복 동시 호출**: `MainWindow::OnUpdateChannelChanged`가 `ActionChangeUpdateChannel`과 `StartUpdateCheck`를 연속 호출하며 캐시까지 삭제해 동일 시점에 API를 2회씩 소모함.

### 86.2 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **무제한 GitHub 웹 폴백 (`releases/latest` + `releases.atom` + `SHA256SUMS.txt` + `HEAD`)** | `api.github.com`이 `HTTP 403`/`429`·타임아웃·네트워크 오류 등으로 실패하거나 `per_page=25` 내 정식 릴리스가 밀린 경우, 레이트 리밋이 없는 `github.com/sky923/saeot/releases/latest`(`HEAD` 302 리다이렉트)·`releases.atom`(~7.5 KB XML)·`SHA256SUMS.txt`·설치 파일 `HEAD`(`Content-Length`) 경로로 자동 폴백하여 정식/베타 채널 모두 100% 동일하게 조회 (`v1.12.x → v2.0.x` 포함) | `src/common/saeot_updater.h`, `src/common/saeot_updater.cpp` |
| **ETag 조건부 캐시(`304 Not Modified`, 본문 0바이트) · gzip 압축 · TLS 1.2/1.3 & 프록시 폴백** | `per_page=25` 축소 + `WINHTTP_DECOMPRESSION_FLAG_ALL` 적용으로 트래픽 ~40배 절감, `update_cache.ini`에 채널·아키텍처별 `ApiETag`(`v:` 접두사로 INI 따옴표 보존) 저장 및 `If-None-Match` 전송으로 변경 없을 시 `304 Not Modified` 즉시 응답, Windows 10/11 TLS 1.2/1.3 명시 활성화 및 WPAD/PAC 자동 프록시 실패 시 직결 재시도, JSON UTF-16 서로게이트 이스케이프 디코딩 보강 | `src/common/saeot_updater.cpp`, `src/cli/main.cpp` |
| **UI 채널 전환 중복 API 호출 제거** | `ActionChangeUpdateChannel(ch, triggerAsyncCheck)` 옵션 추가 및 채널별 ETag 캐시 보존으로 `OnUpdateChannelChanged`에서 중복 요청 차단 | `src/ui/TrayBackend.h`, `src/ui/TrayBackend.cpp`, `src/ui/MainWindow.xaml.cpp` |
| **단위 테스트 확장 및 버전 업 (`v2.0.2`)** | `v1.12.0-beta.2 → v2.0.x` 메이저 버전 업, JSON 서로게이트, URL 태그 추출, `SHA256SUMS.txt` 아키텍처 매칭, Atom XML + `/releases/latest` 힌트(베타 10건 초과 윈도우 포함) 회귀 테스트 추가 및 `v2.0.2` 문서·IO 갱신 | `tests/saeot_tests.cpp`, `CMakeLists.txt`, `src/common/saeot_shared.h`, `src/ui/SaeotWinUI.vcxproj`, `scripts/build.ps1`, `src/**/*.rc`, `docs-site/*` |

### 86.3 검증 결과

| 항목 | 결과 |
|---|---|
| **x64 Release 빌드 & 전체 자동화 스위트 (`saeot_tests.exe`)** | **164/164 PASS, 0 FAILED** (`v1.12 → v2.0` 메이저 업그레이드, JSON 서로게이트, URL 태그/`SHA256SUMS.txt` 파서, Atom XML + `/releases/latest` 웹 폴백 포함) |
| **라이브 `saeot_cli.exe update` 실측 (`ETag` `304` + 웹 폴백)** | `ApiETag` 따옴표 보존으로 `If-None-Match` → `HTTP 304 Not Modified`(본문 0바이트) 정상 응답 확인 및 `api.github.com` 403/429 시 무제한 `github.com` 웹 폴백(`releases/latest`·`releases.atom`·`SHA256SUMS.txt`·`HEAD`) 엔드포인트 정상 검증 |

---

## 87. v2.1.0 기본 관리자 권한 승격 · 타이틀바 권한 표기 · 직렬 토글 가드 · Google Docs 투명 PNG 폴백 · VS Code / JetBrains 서브워드 브리지 (`2026-12-22`)

### 87.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **기본 관리자 권한 매니페스트 & 태스크 승격** | `saeot_tray.exe`(+ WinUI SxS), `saeot_cli.exe`, `saeot_svc.exe`, `saeot_setup.exe` 모두 `requireAdministrator` 매니페스트 기본 내장 및 `\saeot\SaeotTray` 스케줄러 태스크 `TASK_RUNLEVEL_HIGHEST` 상향 | `src/tray/saeot_tray.manifest`, `CMakeLists.txt`, `src/common/saeot_task_broker.cpp` |
| **타이틀바 권한 표기** | WinUI 3 확장 타이틀바(`AppTitleBar`)에 `관리자` / `일반 권한` 상태 배지 추가 및 Win32 창 제목(`BuildMainWindowTitle()`)에 `[관리자]`/`[일반 권한]` 병기 | `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.cpp`, `src/ui/TrayBackend.cpp`, `src/common/saeot_i18n.cpp` |
| **ON/OFF 직렬 토글 가드 (UI + CLI)** | `Local\SaeotToggleOpMutex` 비차단 단일 플라이트 가드 도입. UI `ActionToggleActive()`는 로컬 `SharedControlHandle` 백그라운드 완료(`WM_TOGGLE_OP_DONE`) 전까지 버튼 비활성화(`끄는 중...`/`켜는 중...`), CLI `on`/`off`/`stop`/`emergency-stop` 중복 호출 즉시 거부(종료 코드 `2`) | `src/common/saeot_safety.h/.cpp`, `src/ui/TrayBackend.h/.cpp`, `src/ui/MainWindow.xaml.cpp`, `src/cli/main.cpp` |
| **Google Docs 거부 문자 투명 PNG 붙여넣기** | `BuildAppleLogoGlyph()`(`U+F8FF`) 등 내장 벡터 4× 슈퍼샘플링 및 `◊ · ﬁ · ﬂ · ˇ ˘ ˙ ˚ ˛ ˝` GDI 256px 래스터화 → 16px 본문 높이 투명 RGBA PNG 인코딩 → Windows 11 클립보드 히스토리·클라우드 제외 포맷과 함께 `Ctrl+V`(연속 `⌥+⇧+K` 시 레이스 없는 Shift 복원) 후 원본 클립보드 자동 복원. 설정 창 최상단 카드 및 CLI `macinput chars gdocs-png on\|off` 제공 | `src/common/saeot_symbols_font.h/.cpp`, `src/common/saeot_mac_input.h/.cpp`, `src/service/mac_input_engine.cpp`, `src/ui/MainWindow.xaml*`, `src/cli/main.cpp` |
| **VS Code 계열 & Electron/Monaco 서브워드 4모드 + TSF 읽기** | `AutoHybrid`(연동 VS Code는 멀티커서 네이티브 브리지, 미연동·Electron/Monaco는 인프로세스 TSF 읽기), `KeybindingsBridge`(JSONC 인라인 주석 보존 6명령 등록/해제), `TsfInProcess`(`saeot_hook64.dll` 무정적 TLS·무정적 `msctf.dll` 임포트·공유 `DefWindowProcW`·읽기 전용 `TF_ES_SYNC\|TF_ES_READ`), `None` 4모드 및 편집기별 등록 현황 UI/CLI 구현 | `src/common/saeot_ide_bridge.h/.cpp`, `src/hook/tsf_subword_hook.h/.cpp`, `src/hook/titlebar_hook.cpp`, `src/hook/dllmain.cpp`, `src/service/mac_input_engine.cpp`, `src/ui/MainWindow.xaml*`, `src/cli/main.cpp` |
| **JetBrains IDE `InDifferentHumpsMode` 키맵 브리지** | `%APPDATA%\JetBrains\*` 및 `Google\AndroidStudio*` 자동 탐지, 기존 활성 키맵을 `parent`로 상속하는 비파괴 자식 키맵(`saeot macOS Subword.xml`, 6명령) 등록 및 해제 시 원복, 2모드(`KeymapBridge`/`None`) 및 상태 UI/CLI 구현 | `src/common/saeot_ide_bridge.h/.cpp`, `src/service/mac_input_engine.cpp`, `src/ui/MainWindow.xaml*`, `src/cli/main.cpp` |

### 87.2 검증 결과

| 항목 | 결과 |
|---|---|
| **전 아키텍처 Release 빌드 (`x64` / `x86` / `arm64`) & 패키징** | CMake + WinUI 3 전 아키텍처 오류 0건, 설치 파일·ZIP·`SHA256SUMS.txt` 생성 검증 |
| **전체 자동화 검증 스위트 (`saeot_tests.exe`)** | **167/167 PASS, 0 FAILED** (`requireAdministrator` 매니페스트, 직렬 토글 뮤텍스 경합, 256px→16px 투명 PNG 래스터라이저, JSONC 인라인 주석 보존 VS Code 6명령 브리지, JetBrains 키맵 등록/원복, TSF Read IPC 라운드트립 포함) |
| **훅 DLL 무결성 (`saeot_hook64.dll`)** | 정적 DLL 임포트 및 PE `Thread Storage Directory` 크기가 `v2.0.2`와 100% 동일 (`msctf.dll`/추가 DLL/정적 TLS 슬롯 증가 없음) |

---

## 88. v2.1.1 JetBrains `options\windows\keymap.xml` · 부모 단축키 충돌 해소 · WinUI 3 테스트 입력란/전역 UIA 포커스 수정 · FontCache 레이스 해결 (`2026-12-22`)

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **JetBrains Windows Per-OS 키맵 경로 & 충돌 자동 해소** | Windows JetBrains IDE(`RoamingType.PER_OS`)가 실제 참조하는 `options\windows\keymap.xml`을 우선 조회·갱신·복원하도록 수정하고, `Visual Studio 2022` / `Visual Studio` / `$default` / `ReSharper` / `VSCode` 부모 키맵의 충돌 단축키(`$Undo` `alt BACK_SPACE`, `CodeCompletion` `alt Right`, `PreviousTab`/`NextTab` `alt LEFT`/`RIGHT`, `SafeDelete` `alt DELETE`, `EditorLeft/RightWithSelection` `shift alt LEFT`/`RIGHT` 등)만 비파괴적으로 해제(`Ctrl+Z`, `Ctrl+Space`, `Shift+Left/Right` 등 기존 단축키 100% 보존) | `src/common/saeot_ide_bridge.cpp`, `tests/saeot_tests.cpp` |
| **WinUI 3 전역 서브워드 포커스 & 설정 창 테스트 입력란 수정** | Win32 `EVENT_OBJECT_FOCUS`를 발생시키지 않는 창 없는 WinUI 3/XAML 컨트롤을 위해 네이티브 `IUIAutomationFocusChangedEventHandler` 등록 + `TrySubwordViaUia` 단일 줄 `DocumentRange` 폴백 추가, 및 `TxtMacSubwordSandbox` 직접 `PreviewKeyDown` 지원으로 저장 전·후 모두 즉시 동작 | `src/service/mac_input_engine.cpp`, `src/ui/MainWindow.xaml*` |
| **CI/세션 0 DirectWrite FontCache 안정화** | `FlushDirectWriteSystemFontCache` 활성화 루프의 `IsInteractiveUserSession()` 제한 제거, 6개 앵커 Regular 페이스 정확 검증, 및 `head.fontRevision`/`head.modified` +1 상향으로 HKCU 중복 경합 제거 | `src/common/saeot_symbols_font.cpp`, `tests/saeot_tests.cpp` |

---

## 89. v2.2.0 고해상도 2ⁿ Google Docs 배경 적응형 투명 PNG · `CapsLock` 기본 트리거 키 · IDE 키바인딩 자동 동기화 (`2026-12-22`)

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **고해상도 `2ⁿ` Google Docs 투명 PNG (기본 `2048px`) & RFC 1951 Deflate 압축** | 기존 16px 저해상도 PNG 대신 A4 용지 전체 가로폭으로 확대해도 선명한 **`2048px`(2¹¹) 기본값**과 `32 / 64 / 128 / 256 / 512 / 1024 / 2048 / 4096 px` `2ⁿ` 해상도 선택 옵션(UI/CLI/INI) 제공. 128px 이상은 4× 슈퍼샘플링 Active-Edge-List 분석 벡터(및 GDI `GGO_NATIVE` TrueType 외곽선)로 직접 래스터화하고, 외부 DLL/COM 의존성 없는 순수 C++20 **8-bit Indexed(`PLTE`+`tRNS`) + PNG Sub 필터 + RFC 1951 Fixed-Huffman Deflate** 인코더로 `2048px` ~45 KB / `4096px` ~135 KB 초경량 압축(WIC 무손실 디코드 100% 검증) | `src/common/saeot_symbols_font.h/.cpp`, `src/common/saeot_mac_input.h/.cpp`, `src/ui/MainWindow.xaml*`, `src/cli/main.cpp` |
| **현재 캐럿 위치 문서 배경색 자동 적응 잉크** | 붙여넣기 직전 UIA `TextPattern2::GetCaretRange` → `GetGUIThreadInfo` 캐럿 → Google Docs 문서 캔버스 영역 순으로 `33×33` 픽셀 지배 배경색(5-bit/ch 히스토그램 최빈값, 깜빡이는 캐럿 열 제외)을 실시간 샘플링해 ITU-R BT.709 휘도 기준 어두운 배경에는 밝은 잉크(`#F1F3F4`/`#FFFFFF`), 밝은 A4 배경에는 짙은 잉크(`#1F1F1F`)를 자동 적용 | `src/service/mac_input_engine.cpp`, `src/common/saeot_symbols_font.h/.cpp` |
| **`CapsLock` 듀얼-롤 기본 트리거 키 & 한 문장 장점 안내** | `macOS 특수문자 단축키` 및 `macOS식 서브워드 커서 이동` 모두에 `CapsLock` 트리거를 추가하고 기본값으로 지정. 누른 채 조합 입력 시 `CapsLock` LED가 전혀 켜지지 않으며, 단독으로 짧게 누르면 원래 `CapsLock` 전환이 그대로 동작. 양쪽 설정 탭에 `CapsLock` 트리거 키 지정 장점 한 문장 안내 명시 | `src/common/saeot_mac_input.h/.cpp`, `src/service/mac_input_engine.cpp`, `src/common/saeot_i18n.cpp`, `lang/*.lang`, `src/ui/MainWindow.xaml*`, `src/cli/main.cpp` |
| **트리거 키 변경 시 VS Code · JetBrains IDE 키바인딩 자동 동기화** | `CapsLock`/`RightCtrl` 선택 시 VS Code(`keybindings.json`)와 JetBrains IDE(`saeot macOS Subword.xml`)에 부모 단축키 충돌이 전혀 없는 **`F13..F16` 네이티브 브리지**(`CapsLock+(Shift?)+←/→/BS/Del → F13..F16`)를 자동 구성하며, 설정 저장 및 적용 또는 CLI `macinput subword trigger`로 트리거 키 변경 시 이미 등록된(Opt-in) 편집기·IDE의 키바인딩을 자동으로 함께 갱신 | `src/common/saeot_ide_bridge.h/.cpp`, `src/service/mac_input_engine.cpp`, `src/ui/MainWindow.xaml.cpp`, `src/cli/main.cpp`, `tests/saeot_tests.cpp` |

### 89.1 검증 결과

| 항목 | 결과 |
|---|---|
| **x64 Release 빌드 & 전체 자동화 스위트 (`saeot_tests.exe`)** | **168/168 PASS, 0 FAILED** (`2048px`/`4096px` WIC 무손실 디코드, 배경색 적응 잉크, `CapsLock` 듀얼-롤 hold/tap, `F13..F16` VS Code·JetBrains 키바인딩 및 Opt-in 트리거 자동 동기화 포함) |
| **훅 DLL 순수도 (`saeot_hook64.dll`)** | 추가 DLL 임포트(`windowscodecs.dll`/`msctf.dll`) 및 정적 `.tls` 섹션 0건 유지 |

---

## 90. v2.2.1 Google Docs 거부 문자 고해상도 2ⁿ 투명 PNG 현재 글자색·글자 크기 자동 맞춤 (`2026-12-22`)

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **현재 글자색 실시간 자동 일치 (`DetectGoogleDocsTextStyle`)** | Google Docs에서 차단·누락되는 특수문자(`` 등) 입력 시 배경 밝기 기반 흑/백 추정 대신, ① Google Docs 상단 툴바 **텍스트 색상(`A`) 버튼 하단 색상 스와치 바 실시간 샘플링**(다크모드·흰색 박스형 스와치 포함), ② UIA `UIA_ForegroundColorAttributeId`, ③ 캐럿 인접 본문 획 픽셀 샘플링(깜빡이는 캐럿 열 및 안티앨리어싱 외곽 제거), ④ 문서 배경색 고대비 폴백의 4단계 감지로 **현재 문서의 정확한 글자색(`#RRGGBB`)**을 투명 PNG에 그대로 적용 | `src/common/saeot_symbols_font.h/.cpp`, `src/service/mac_input_engine.cpp` |
| **2ⁿ 고해상도 유지 + 현재 글자 크기 자동 조절 (`pHYs` DPI + 인라인 크기 자동 맞춤)** | 설정된 `2ⁿ` 고해상도 픽셀 자산(기본 `2048px`, A4 전체 폭 확대 시에도 선명)은 100% 보존하면서, ① Google Docs 상단 툴바 **글꼴 크기** 입력란(다국어 UIA 매칭) → UIA `FontSizeAttribute` → 캐럿 높이/DPI/배율 추정의 4단계로 현재 글자 크기(`pt`)를 판별하고, ② PNG 표준 **`pHYs` 물리 DPI 청크** 삽입(Word·LibreOffice 등 외부 앱 자동 크기 대응)과 함께, ③ 붙여넣기 직후 Google Docs **이미지 옵션 → 크기 및 회전 → 높이**를 로캘 단위(`cm`/`in`, `2.54×` 교차 검증 및 소수점 구분자 자동 대응, 비율 잠금 확인, 포커스 검증 가드 포함)에 맞춰 현재 글자 크기로 자동 조절한 뒤 사이드바 원복 및 캐럿 복귀 | `src/common/saeot_symbols_font.h/.cpp`, `src/service/mac_input_engine.cpp` |
| **문구·CLI·자동화 테스트 보강** | WinUI 3 설정 창 설명, `lang/ko.lang`, `lang/en.lang`, `saeot_cli macinput status` 안내를 현재 글자색·글자 크기 자동 맞춤 동작으로 갱신하고 `tests/saeot_tests.cpp`에 `2048px` `pHYs` WIC 해상도 왕복, 툴바 색상 스와치 5종(빨강·파랑·틴트 위 흰색·테두리 흰색·다크모드), 캐럿 인접 획 추출, UIA 매처 및 `cm`/`in` 변환 검증 테스트 추가 | `src/common/saeot_i18n.cpp`, `lang/*.lang`, `src/cli/main.cpp`, `tests/saeot_tests.cpp` |

### 90.1 검증 결과

| 항목 | 결과 |
|---|---|
| **x64 Release 빌드 & 전체 자동화 스위트 (`saeot_tests.exe`)** | **169/169 PASS, 0 FAILED** (`2048px` `pHYs` WIC `GetResolution` 11pt 왕복, 빨강 `#EA4335` 색 보존, 툴바 스와치 5종, 캐럿 인접 획 샘플링, 다국어 UIA 매처 및 `cm`/`in` 높이 포맷 검증 포함) |
| **훅 DLL 순수도 (`saeot_hook64.dll`)** | 추가 DLL 임포트 및 정적 `.tls` 섹션 0건 유지 |

---

## 91. v2.2.2 HiDPI Google Docs 텍스트 색상 오인식(`#F8FAFD`) 수정 (`PerMonitorV2` · `.goog-color-menu-button-indicator` 직접 샘플링 · `'A'` 아이콘 검증) (`2026-12-22`)

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **`saeot_svc.exe` `PerMonitorV2` DPI 인식 적용** | 기존 `saeot_svc.exe`가 DPI-Unaware(96 DPI)로 실행되어 125%·150%·175%·200% HiDPI 모니터에서 Firefox/Chrome UIA 물리 좌표(`192 DPI`)와 `BitBlt`/`GetWindowRect` 가상화 좌표(`96 DPI`)가 1.75×~2× 어긋나 Google Docs 빈 여백(`#F8FAFD`)을 샘플링하던 근본 원인을 수정. `saeot_svc.manifest`에 `PerMonitorV2` 선언 및 `wWinMain`·`MacInputEngine::WorkerThreadMain`에 `SetProcessDpiAwarenessContext`/`SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)` 추가 | `src/service/saeot_svc.manifest`, `src/service/main.cpp`, `src/service/mac_input_engine.cpp` |
| **`.goog-color-menu-button-indicator` 정밀 샘플링 & `'A'` 아이콘 실존 검증** | Google Docs `#textColorButton` 내부의 실제 CSS `border-bottom: 4px solid <color>` 요소(`.goog-color-menu-button-indicator`)를 최우선 타겟팅하고, ① 상단 절반 영역에서 `'A'` 글자 잉크 실존 여부를 필수 검증(오정렬·빈 여백 `#F8FAFD`·가려진 검은 영역 즉시 거부), ② 다중 행(`>= 2px`) + 고대비 우선 밴드 선택으로 외곽 1px 경계선 및 하단 `#F8FAFD` 여백 번짐 완전 배제, ③ `BitBlt` 실패 시 `PrintWindow(PW_RENDERFULLCONTENT)` 폴백 및 좁은 창 `moreButton`(`⋮`) 일시 확장·포커스 복원 지원 | `src/common/saeot_symbols_font.h/.cpp`, `src/service/mac_input_engine.cpp` |
| **회귀 테스트 및 라이브 Firefox 검증** | `tests/saeot_tests.cpp`에 `saeot_svc.exe` `PerMonitorV2` 매니페스트 검증, `64×60` 버튼 및 `44×48` `.goog-color-menu-button-indicator` 10종 색상/테마/여백 번짐 케이스, `#EDF2FA→#F8FAFD` 빈 패치 거부 회귀 테스트를 추가하고, 라이브 Firefox Google Docs 창(`DPI=192`) 대상 `PerMonitorV2` 1:1 좌표 일치·`moreButton`/`textColorButton`/`Kid[2]`/`글꼴 크기`·오인식 거부 동작을 검증 | `tests/saeot_tests.cpp` |

### 91.1 검증 결과

| 항목 | 결과 |
|---|---|
| **x64 Release 빌드 & 전체 자동화 스위트 (`saeot_tests.exe`)** | **169/169 PASS, 0 FAILED** (`saeot_svc.exe` `PerMonitorV2` 매니페스트, `goog-color-menu-button-indicator` 44×48 및 `#F8FAFD` 빈 패치 거부 회귀 검증 포함) |
| **훅 DLL 순수도 (`saeot_hook64.dll`)** | 추가 DLL 임포트 및 정적 `.tls` 섹션 0건 유지 |

---

## 92. v2.2.3 트리거 키 단독 길게 누르기 시 본연의 역할 연속 입력 지원 (`CapsLock` 200ms 홀드 승격 · 자동 반복 통과 · 지연 조합 원복) (`2026-12-22`)

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **트리거 키 단독 길게 누르기(Hold) 네이티브 승격** | `CapsLock`을 트리거 키로 사용할 때 다른 키 조합 없이 `CapsLock`을 누른 채 유지(`>= 200ms`)하면 `hookThread` Win32 타이머(`SetTimer`)가 즉시 OS 네이티브 `VK_CAPITAL KEYDOWN`(`WorkKind::HoldCapsLockDown`)으로 승격하고 이후 하드웨어 자동 반복(`WM_KEYDOWN`)을 그대로 통과시켜, 푸시 투 토크·길게 누르기 바인딩·원래 `CapsLock` 홀드 상태를 누르고 있는 동안 연속 유지하도록 구현. 물리 릴리스 시 FIFO 큐의 `WorkKind::ReleaseCapsLockUp`으로 레이스 없이 `VK_CAPITAL KEYUP` 전달 | `src/common/saeot_mac_input.h/.cpp`, `src/service/mac_input_engine.cpp` |
| **빠른 조합 무깜빡임 & 지연 조합 자동 원복** | 200ms 이내 빠른 조합(`CapsLock+←/→/BS/Del` · 특수문자)은 기존과 동일하게 `VK_CAPITAL`을 OS에 전혀 노출하지 않아 LED 깜빡임·OEM OSD가 발생하지 않음. 200ms 이상 길게 누른 뒤 뒤늦게 조합 키를 입력한 경우에도 `BeginTriggerSuppression()`이 `revertPromotedCapsLock`을 설정해 조합 실행 직전 `VK_CAPITAL UP+DOWN+UP`으로 원래 `CapsLock` 상태/LED를 정확히 복구한 뒤 연속 입력(2타·3타)을 자연스럽게 유지. `LeftAlt`·`RightAlt`·`BothAlt`·`RightCtrl`·`CtrlAlt` 단독 홀드 패스스루 및 0-step/읽기전용 경로 해제 누락도 일괄 보강 | `src/common/saeot_mac_input.h/.cpp`, `src/service/mac_input_engine.cpp` |
| **다국어 안내 & 자동화 테스트 확장** | `CapsLock` 장점 설명(`ko`/`en`)에 단독 길게 누르기 네이티브 유지 내용을 반영하고, `tests/saeot_tests.cpp`에 `CapsLock` 빠른 탭·빠른 조합·200ms 단독 연속 홀드·지연 조합 원복·연속 2타 및 `Alt`/`Ctrl` 단독 홀드 패스스루 상태머신 회귀 검증 추가 | `src/common/saeot_i18n.cpp`, `lang/ko.lang`, `lang/en.lang`, `tests/saeot_tests.cpp` |

### 92.1 검증 결과

| 항목 | 결과 |
|---|---|
| **x64 Release 빌드 & 전체 자동화 스위트 (`saeot_tests.exe`)** | **168/168 PASS, 0 FAILED** (`CapsLock` 200ms 홀드 승격/자동 반복 통과/FIFO 해제/지연 조합 `UP+DOWN+UP` 원복 및 `Alt`/`Ctrl` 단독 연속 홀드 패스스루 검증 포함) |
| **훅 DLL 순수도 (`saeot_hook64.dll`)** | `GDI32` · `USER32` · `ADVAPI32` · `SHELL32` · `KERNEL32` · `ole32` 6개 임포트 유지 (추가 임포트 0건) |

---

<a id="v2-3-0"></a>
## 93. v2.3.0 옵시디언 글래스 스플릿 앱 아이콘 & Windows 11 순정 정자체 `"옷"` 트레이 아이콘 전면 리디자인 (`2026-12-22`)

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **앱 아이콘 리디자인 (`Obsidian Glass Wipe` + 정자체 `"옷"`)** | 기존 초록 사각 배지를 풀블리드(`tilePad=1%`, 스퀘어클 `radius=19.5%`, 유리 림 베벨) 50:50 수직 분할 앱 아이콘으로 전면 교체. 좌측 50%는 매트 옵시디언(`#272D39→#191E27`) + 미세 픽셀 격자 위 28×28 3-tap FIR ClearType RGB 색번짐(`#48C6FF`/`#FF7044`/`#D8DEE8`), 우측 50%는 딥 사파이어-옵시디언(`#1D2C44→#111A2C`) + 광채 위 순백(`#FFFFFF`) 초선명 벡터, 중앙 50% 광학 유리 전환선으로 구성. 6종 멀티 해상도 PNG 레이어(`256, 64, 48, 32, 24, 16px`)를 담은 `src/tray/saeot.ico` 생성 및 `saeot_svc`/`saeot_setup`/`saeot_tray` RC 리소스 일괄 반영. `MainWindow`/`SetupWindow` 타이틀바·배너 브랜드 아이콘도 임베드 256px PNG(`LoadEmbeddedAppIconPremulBGRA`)로 교체하고 `WM_SETICON` 창/작업표시줄 아이콘을 `saeot.ico` 전용으로 분리 | `src/tray/saeot.ico`, `src/ui/TrayBackend.h/.cpp`, `src/ui/MainWindow.xaml/.cpp`, `src/ui/SetupWindow.xaml/.cpp`, `src/*/*.rc` |
| **시스템 트레이 아이콘 전면 리디자인 (후보 7 정자체 산세리프 `"옷"`)** | 유색 둥근 사각 배지를 제거하고 Windows 11 유선랜 연결(`14×13`) 비례의 무배경 단선 `"옷"`(`0..16` 광학 좌표, `saeot_tray_icon.h/.cpp` 순수 C++20 SDF 래스터라이저) 구현. 작업표시줄 DPI(`GetSystemMetricsForDpi(SM_CXSMICON)`) 1:1 물리 픽셀 동적 생성 및 `SystemUsesLightTheme` 실시간 연동: ① **활성** = 고대비 샤프닝 순정 단색(`#FFFFFF`/`#141414`), ② **비활성** = 수평선 번짐 0·수직/사선 가장자리 실제 RGB LCD 극성(다크 좌 시안/우 주황 · 라이트 좌 주황/우 시안) 3-tap FIR ClearType 색번짐, ③ **중지/경고** = ClearType 바탕 + 우하단 컷아웃 앰버(`#F59E0B`) `!` 배지. 설정 창 하단 안내 문구(`gui.footer`) 및 `EnsureCachedBrandIconFile` 바이트 단위 갱신 동기화 | `src/common/saeot_tray_icon.h/.cpp`, `src/ui/TrayBackend.h/.cpp`, `src/common/saeot_i18n.cpp`, `CMakeLists.txt` |
| **문서 · GitHub Pages(.io) 브랜드/파비콘/이미지 전면 갱신 & Test 16 추가** | `docs-site/assets/favicon.svg`, `app-icon-512.png`, `app-icon-256.png`, `apple-touch-icon.png`, `brand-icons-showcase.png` 생성 및 6개 HTML 전체 내비게이션 로고·파비콘·`og:image` 교체, UI 스크린샷 16종 타이틀바 아이콘 및 `README`/`docs` 반영. `tests/saeot_tests.cpp`에 Test 16(`RenderSaeotTrayIconBGRA` 16–32px 다크/라이트 3상태·수평선 무번짐·극성 반전·앰버 배지 & `saeot.ico` 6레이어 WIC/`LoadImageW` 검증) 추가 | `docs-site/*`, `README.md`, `README.ko.md`, `docs/01-architecture.md`, `docs/05-build-and-deployment.md`, `tests/saeot_tests.cpp` |

### 93.1 검증 결과

| 항목 | 결과 |
|---|---|
| **x64 Release CMake + WinUI 3 (`SaeotWinUI.vcxproj`) 빌드 & 자동화 스위트 (`saeot_tests.exe`)** | **170/170 PASS, 0 FAILED** (Test 16 신규 앱 아이콘 6레이어 WIC/`LoadImageW` 및 후보 7 트레이 아이콘 16–32px 다크/라이트 3상태·ClearType 극성 검증 포함) |
| **훅 DLL 순수도 (`saeot_hook64.dll`)** | `GDI32` · `USER32` · `ADVAPI32` · `SHELL32` · `KERNEL32` · `ole32` 6개 임포트 유지 (추가 임포트 0건) |

---

## 94. v2.3.1 폰트 대체 시 한국어 Windows 속성 창 글자 폭 왜곡 수정 (#1) & WinUI 타이틀바 아이콘 외곽선 선형 다운샘플링 개선 (`2026-12-22`)

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **Windows 속성 창 글자 폭 왜곡 근본 해결 (GitHub Issue #1)** | 한국어 Windows `comctl32.dll.mui` `#1006` 속성 시트가 `face="맑은 고딕"`(`DS_SHELLFONT=False`) 템플릿을 사용할 때 `user32!CreateDialogFont`가 `GDI32!GetTextFaceAliasW`로 요청 폰트와 실제 폰트명 불일치를 판정해 생성한 `HFONT`를 삭제하고 `SYSTEM_FONT`(`lfWidth=7/9`)로 폴백하며, 치환 시 남은 비정상 `lfWidth`가 대상 CJK 글꼴을 가로로 압축하던 문제를 근본 해결. `SubHfontPolicyEntry`에 치환 전 원본 요청 폰트명(`origRequestedFace`)과 핸들 재사용 해시를 저장하고 `gdi32full.dll`/`gdi32.dll` `GetTextFaceAliasW` 후킹으로 Windows 커널 `FontSubstitutes` 의미론과 동일하게 원본 요청명을 반환(`GetTextFaceW`는 실제 치환 폰트명 반환 유지). `GetStockObject`·`CreateFontIndirectW/ExW/ExA/IndirectA`·`CreateFontW/A`·GDI+ `GdipCreateFontFromLogfontW/A`에서 치환 시 `lfWidth=0` 정규화 및 8슬롯 lock-free `Hook_DeleteObject_Gdi` 보호를 추가해 `DeleteObject(GetStockObject(SYSTEM_FONT))`로 인한 캐시 `HFONT` 파괴 방지 | `src/hook/gdi_hook.cpp`, `src/hook/d2d_gdiplus_hook.cpp`, `tests/saeot_tests.cpp` |
| **WinUI 타이틀바·배너 브랜드 아이콘 외곽선 정밀도 개선** | `WriteableBitmap(256, 256)`을 24×24 DIP(`36×36` 등)로 GPU 단일 패스 빌리니어 축소할 때 밉맵 부재로 스쿼클 유리 테두리의 4개 둥근 모서리가 끊어져 보이던 문제 해결. `LoadEmbeddedAppIconPremulBGRA(..., targetSizePx)`에서 `256×256` 스트레이트 BGRA 마스터를 1회 디코드·캐시한 뒤 **선형 색공간(`γ=2.2`) 알파 가중 면적 평균(Area-Box) 다운샘플링**으로 `24×RasterizationScale`(24/30/36/42/48px 등) 1:1 물리 픽셀 `PBGRA` 비트맵을 직접 생성. `MainWindow`·`SetupWindow` 브랜드 `Image`에 `UseLayoutRounding="True"` 및 초기화/`Loaded`/`XamlRoot.Changed` DPI 연동 자동 갱신 적용 | `src/ui/TrayBackend.h/.cpp`, `src/ui/MainWindow.xaml/.h/.cpp`, `src/ui/SetupWindow.xaml/.h/.cpp` |

### 94.1 검증 결과

| 항목 | 결과 |
|---|---|
| **x64 Release CMake + WinUI 3 (`SaeotWinUI.vcxproj`) 빌드 & 자동화 스위트 (`saeot_tests.exe`)** | **173/173 PASS, 0 FAILED** (Issue #1 한국어 `"맑은 고딕"`/`"Segoe UI"` `CreateDialogIndirectParamW` + `GetTextFaceAliasW`/`GetTextFaceW` 분리·`SYSTEM_FONT` `lfWidth=0`·`DeleteObject` 면역 회귀 테스트 2종 포함) |
| **훅 DLL 순수도 (`saeot_hook64.dll`)** | `GDI32` · `USER32` · `ADVAPI32` · `SHELL32` · `KERNEL32` · `ole32` 6개 임포트 유지 (추가 임포트 0건) |

---

## 95. v2.3.2 ZWJ · 피부색 · 다중 글리프 합성 이모지(`👨‍👩‍👧‍👦 👩‍❤️‍👨 🫱🏻‍🫲🏿`) · 키캡(`1️⃣ #️⃣`) 렌더링 정상화 (`2026-12-22`)

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **다중 글리프 OpenType GPOS 합성 이모지 조립 (`ScriptTextOut`)** | `Segoe UI Emoji`의 가족(`👨‍👩‍👧‍👦`, `[adv=11,9,0,0 du=+3,0,-17,-9]`)·커플(`👩‍❤️‍👨`, `[adv=0,0,22]`)·악수(`🫱🏻‍🫲🏿`, `[adv=0,22]`) 등 다중 글리프 합성 이모지가 `conhost.exe`의 `piJustify` 셀 폭 확장 및 개별 `fitToCell` 축소로 분리·비산되던 문제를 근본 해결. `Hook_ScriptTextOut`이 `piJustify`와 원본 `piAdvance`(`lpOrigAdv`)를 함께 전달하고, `RenderGdiTextCore_Impl`이 선행 `adv=0` 오버레이 및 역방향 `du < 0` 연결 그래프로 합성 클러스터를 하나로 묶어 원본 OpenType 상대 좌표 조립·단일 바운딩 박스 균일 스케일링·중앙 정렬·공유 수직 클램핑을 적용 | `src/hook/gdi_hook.cpp` |
| **`conhost.exe` ZWJ/피부색/키캡/국기 셀 폭 정규화 & 키캡 두부 박스 제거** | `ScriptStringAnalyse`/`ScriptStringOut`/`ScriptStringFree` 훅을 추가해 `conhost.exe`/`OpenConsole.exe`가 ZWJ(`U+200D`)·피부색 수정자(`U+1F3FB..U+1F3FF`)에 4~11칸씩 부여하던 `piDx`를 표준 2칸 폭으로 정규화(비정상 여백 완전 제거). 모노스페이스 폰트에서 분리돼 `Microsoft Sans Serif` `.notdef` 두부 박스로 깨지던 키캡(`0️⃣..9️⃣`, `#️⃣`, `*️⃣`)도 길이 보존 공백 레이아웃 + 풀컬러 오버레이로 복구 | `src/hook/gdi_hook.cpp` |
| **UTS #51 이모지 클러스터 스캐너 & 동적 Uniscribe 셰이퍼 (Raw GDI · 타이틀바 · 미리보기)** | `ScanEmojiClusterUtf16` 및 동적 `gdi32full.dll` `ShapeEmojiClusterWithUniscribe` 캐시 셰이퍼(정적 DLL 임포트 0건 추가)를 구현해 비-Uniscribe `ExtTextOutW`·레거시 윈도우 타이틀바(`RenderStringToPremulBGRA`)·설정 미리보기(`RenderStringToBGRA`)에서도 ZWJ 합자·피부색 수정자·키캡 이모지가 원형 그대로 렌더링되도록 통합 | `src/engine/macos_color_emoji.h/.cpp`, `src/engine/macos_freetype_engine.h/.cpp`, `src/hook/gdi_hook.cpp` |
| **회귀 테스트 · 문서 · GitHub Pages 쇼케이스 갱신** | `tests/saeot_tests.cpp`에 UTS #51 클러스터 스캐너·셰이퍼, `ScriptStringOut` 합성 이모지·키캡, 타이틀바 ZWJ·피부색 회귀 검증 3건 추가 및 `docs-site/assets/conhost-before-after.png` 최신 결과 반영 | `tests/saeot_tests.cpp`, `docs-site/assets/conhost-before-after.png`, `docs-site/*`, `README.md`, `README.ko.md`, `docs/05-build-and-deployment.md` |

### 95.1 검증 결과

| 항목 | 결과 |
|---|---|
| **x64 Release 빌드 & 자동화 스위트 (`saeot_tests.exe`)** | **176/176 PASS, 0 FAILED** (ZWJ·피부색·합성 이모지·키캡·타이틀바 회귀 검증 3건 포함) |
| **훅 DLL 순수도 (`saeot_hook64.dll`)** | `GDI32` · `USER32` · `ADVAPI32` · `SHELL32` · `KERNEL32` · `ole32` 6개 임포트 유지 (추가 임포트 0건) |

---

## 96. v2.3.3 `conhost.exe` 복합 이모지 연속 입력 캐럿 밀림 해결 · 타 시스템 `macOS 키 입력` 미동작 근본 수정 (`2026-12-23`)

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **`conhost.exe` 복합 이모지 행 단위 논리↔시각 좌표 동기화** | `v2.3.2`의 `piDx` 압축 시 `conhost.exe` 내부 논리 셀(3~11칸)과 시각 폭(2칸) 차이로 인해 복합 이모지를 연속 입력할수록 캐럿이 비례해 멀어지던 문제 해결. `ConhostLayoutTracker`를 신설하고 `conhost.exe`/`OpenConsole.exe` 전용 `PatBlt`(`PATINVERT`/`DSTINVERT`/`PATCOPY`)·`InvertRect`·`FillRect`·`BitBlt`·`SetCaretPos`·`DeleteDC` 훅을 연동해 캐럿·다중 ANSI 컬러 런·드래그 선택·IME 후보창·스크롤·커서 깜빡임 더티 영역 `BitBlt`까지 1px 오차 없이 동기화 (타 프로세스 0 오버헤드, 6-import 순수성 유지) | `src/hook/conhost_layout.h`, `src/hook/gdi_hook.cpp`, `CMakeLists.txt` |
| **안티치트 상주 서비스 분리 (게임 미실행 시 `WH_KEYBOARD_LL` 영구 차단 해소)** | 게임이 실행 중이지 않아도 24시간 상주하는 `vgc.exe`, `beservice*.exe`, `eaanticheat.gameservice.exe`, `faceitservice.exe`, `sguardsvc64.exe`, `ace-tray.exe`, `ngm.exe`, `zksvc.exe`, `ucsvc.exe`가 전역 키보드 훅 설치 자체를 조용히 차단하던 문제 해결. DLL 인젝션 제외·포커스 바이패스는 100% 유지하면서, 실제 게임·안티치트 런타임(`valorant*`, `league of legends.exe`, `tslgame.exe`, `beclient*`, `easyanticheat*`, `gamemon*`, `blackcipher*`, `*-win64-shipping.exe` 등) 실행 시에만 즉시 훅 해제 | `src/common/saeot_mac_input.h/.cpp` |
| **크로스 환경 `macOS 키 입력` 안정화 (UAC 설정 충돌·지연 UIA·절전 복구·가상 키보드·실시간 진단)** | ① `%LOCALAPPDATA%` vs `%ProgramData%` `mac_input.ini`/`saeot.ini`의 `LastWriteTime` 비교(최신 파일 우선)로 별도 관리자 UAC 승격 환경의 설정 미반영 해소 ② `IsFullscreenD3DGameActive()`를 실제 포커스 창의 모니터 전체 무캡션 비-생산성 앱으로 한정(Wallpaper Engine·다중 모니터 오탐 제거) ③ `fgStale` 즉시 감지 및 `focusKnownNonEdit` 차단을 `Alt+←/→`로만 한정해 `CapsLock`/`RightCtrl` 및 지연 UIA 앱 정상화 ④ `WM_WTSSESSION_CHANGE`/`WM_POWERBROADCAST` 자동 재훅 및 초기 로그온 실패 재시도 ⑤ `scanCode == 0` `MapVirtualKeyW` 폴백 및 공용 modifier VK 정규화 ⑥ `SaeotSharedControl` 실시간 훅 상태(`활성`/`안티치트 일시정지(프로세스명)`/`훅 실패(err)`)를 설정 UI와 `saeot_cli status`에 표시 | `src/common/saeot_shared.h`, `src/common/saeot_config.cpp`, `src/service/mac_input_engine.h/.cpp`, `src/service/main.cpp`, `src/ui/TrayBackend.cpp`, `src/ui/MainWindow.xaml.cpp`, `src/cli/main.cpp` |
| **자동화 회귀 테스트 추가** | `ConhostLayoutTracker`(연속 4×`👩‍💻`, 다중 컬러 런, 커서 깜빡임 `BitBlt`, 선택, IME, 스크롤, `cls`), 상주 안티치트 서비스 vs 실제 게임 분류, 최신 타임스탬프 `mac_input.ini`, `scanCode == 0`/공용 VK 정규화, `CapsLock` 비편집 게이트 회귀 검증 추가 | `tests/saeot_tests.cpp` |

### 96.1 검증 결과

| 항목 | 결과 |
|---|---|
| **x64 Release CMake + WinUI 3 (`saeot_tray.exe`) 빌드 & 자동화 스위트 (`saeot_tests.exe`)** | **178/178 PASS, 0 FAILED** (신규 `ConhostLayoutTracker`·`macOS 키 입력` 크로스 환경 회귀 테스트 포함) |
| **실제 `conhost.exe` 라이브 시각 검증** | 연속 4×`👩‍💻` + `abc`, 다중 ANSI 컬러, 5×`👨‍👩‍👧‍👦` + 커서 깜빡임 + 백스페이스 모두 캐럿 오차 0px · 잔상 0건 확인 |
| **훅 DLL 순수도 (`saeot_hook64.dll`)** | `GDI32` · `USER32` · `ADVAPI32` · `SHELL32` · `KERNEL32` · `ole32` 6개 임포트 유지 (추가 임포트 0건) |

---

## 97. v2.3.4 `conhost.exe` 복합 이모지 1글자 단위 캐럿 이동·삭제 지원 (`2026-12-23`)

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **Closed-Loop 적응형 복합 이모지 클러스터 스테퍼** | `conhost.exe` / `OpenConsole.exe`에서 복합 이모지(ZWJ 시퀀스 `👨‍👩‍👧‍👦`/`👩‍💻`/`❤️‍🔥`, 피부색 `👍🏽`, 국기 `🇰🇷`, 키캡 `1️⃣`, `U+FE0F` 변형 `❤️`, 아스트랄 서로게이트 `😀`)를 `Left`/`Right`/`Backspace`/`Delete` 1회 입력만으로 온전한 1글자 단위로 이동·삭제하도록 구현. 1프레임 실제 캐럿 이동량(또는 `Delete` 시 행 비공백 우측 끝 축소량)을 관측해 그래핌 인식 앱(0회 추가) · 코드포인트 단위(`cmd.exe`/`powershell.exe`) · UTF-16 단위(`pwsh.exe 7`, BMP 선두 + 아스트랄 후미 2단계 포함)를 자동 판별해 초과 이동·삭제 없이 정확히 남은 단계만 보정 전송하며, 읽기 전용 TUI는 90ms 무변화 시 안전 중단 | `src/hook/conhost_layout.h`, `src/hook/gdi_hook.cpp` |
| **PowerShell 5.1 `EA=A` 커서 폭 보정 · `TranslateMessageEx` Backspace · 프레임 내 `FillRect` 레이스 해소** | ① 한국어 CP949 Windows PowerShell 5.1(`PSReadLine` 2.0)에서 `U+FE0F`·`U+2764` 등 `EA=A` BMP 기호의 커서가 2셀씩 밀리는 현상을 행 텍스트 성장 프레임에서 자동 캘리브레이션(후행 공백 오탐 0건) ② `conhost.exe` `TranslateMessageEx`가 `VK_BACK`을 `WM_CHAR(0x08)`(lParam bit 31 = 0)로 제자리 치환하는 경로를 `Hook_ConhostDispatchMessageW`에서 정확히 포착 ③ 블링크 오프 단일 행 `FillRect` 정리를 `BitBlt` 커밋(`FlushPendingClears`)까지 지연하고 `DcEntry` 캐럿 상태를 유지해 키 입력 유실 레이스 원천 차단 | `src/hook/conhost_layout.h`, `src/hook/gdi_hook.cpp` |
| **자동화 회귀 테스트 추가** | `ConhostEmojiCluster` 메타데이터, `cmd.exe`(코드포인트) · `pwsh 7`(UTF-16 및 2단계 `❤️‍🔥`) · PowerShell 5.1(`EA=A` 드리프트 및 후행 공백 비오탐), 프레임 중 `FillRect` 레이스, 그래핌 인식 앱/읽기 전용 TUI 안전성 회귀 검증(`6d`) 추가 | `tests/saeot_tests.cpp` |

### 97.1 검증 결과

| 항목 | 결과 |
|---|---|
| **실시간 `conhost.exe` 3종 셸 검증 (`cmd.exe` · `powershell.exe` 5.1 · `pwsh.exe` 7)** | **96/96 PASS (100%)** — 8종 이모지 × 4연산(`Left`/`Right`/`Backspace`/`Delete`) 및 연속 4이모지(`👨‍👩‍👧‍👦👩‍💻👍🏽❤️`)·후행 공백 시나리오 전원 통과 |
| **x64/x86 Release 빌드 & 자동화 스위트 (`saeot_tests.exe`)** | **179/179 PASS, 0 FAILED** (신규 `6d` 회귀 테스트 및 `saeot_hook64.dll` 6개 기본 임포트 무결성 유지) |

---

## 98. v2.3.5 `conhost.exe` 복합 이모지 1문자 단위 키보드·마우스 선택 지원 (`2026-12-23`)

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **`Shift+←/→` 키보드 1문자 단위 선택 (`cmd.exe` 네이티브 + `PSReadLine`)** | `Hook_ConhostDispatchMessageW` 및 `ConhostLayoutTracker`를 `ConhostEditKey::ShiftLeft`/`ShiftRight`로 확장하고, `OnUserKeyDown` 시점의 행 클러스터 스냅샷(원시 + PowerShell 5.1 `EA=A` 보정)과 `OnFrameCommitted` 양방향 관측을 통해 `cmd.exe` 네이티브 선택(`InvertRect` 좌/우 경계) 및 `powershell.exe` 5.1/`pwsh.exe` 7 `PSReadLine` 선택(캐럿 이동·색상 분할) 모두 복합 이모지를 1문자 단위로 선택·축소. `Hook_ConhostGetKeyState`로 빠른 `Shift` 해제 시에도 합성 키 동안 `VK_SHIFT` 눌림 상태를 유지하며, 앵커 교차 가드(`selOtherEdgeOrigX`)로 선택 축소 시 초과 이동 차단 | `src/hook/conhost_layout.h`, `src/hook/gdi_hook.cpp` |
| **마우스 클릭·드래그 시각→논리 역매핑 및 클러스터 스냅** | `MapVisualXToLogical` 및 `OnMouseMessage`를 구현해 압축된 복합 이모지가 포함된 행에서 `WM_LBUTTONDOWN`/`WM_MOUSEMOVE`/`WM_LBUTTONUP`/`WM_LBUTTONDBLCLK`의 시각 X 좌표를 정확한 논리 셀로 역매핑하고, 단일 클릭 시 전체 클러스터 확장(`needExtendCluster`), 순방향/역방향 드래그 경계 스냅, 이모지 내부 시작 후 반대 방향 전환 시 동적 재앵커링(`needReAnchor`) 적용. `TransformInvertRect(..., isSelectionInvert=true)` 분리로 1~2셀 선택 블록의 캐럿 덮어쓰기 방지 및 양 끝점 정밀 매핑 | `src/hook/conhost_layout.h`, `src/hook/gdi_hook.cpp` |
| **자동화 회귀 테스트 추가** | `cmd.exe` 네이티브 `InvertRect` 확장·축소·앵커 교차 가드, `pwsh 7` 색상 분할 중 UTF-16 선택, PowerShell 5.1 `EA=A` 드리프트 선택, 마우스 단일 클릭·드래그·동적 재앵커링·더블클릭 매핑 회귀 테스트(`6e`) 추가 | `tests/saeot_tests.cpp` |

### 98.1 검증 결과

| 항목 | 결과 |
|---|---|
| **실시간 `conhost.exe` 3종 셸 선택 검증** | `powershell.exe` 5.1 **24/24 PASS** · `pwsh.exe` 7 **24/24 PASS** · `cmd.exe` 네이티브 `Shift+←/→` 확장/축소/앵커교차 및 마우스 단일 클릭·순방향/역방향/재앵커 드래그 전원 정확한 논리 열 일치 |
| **x64/x86 Release 빌드 & 자동화 스위트 (`saeot_tests.exe`)** | **180/180 PASS, 0 FAILED** (신규 `6e` 회귀 테스트 및 `saeot_hook64.dll` 6개 기본 임포트 무결성 유지) |

---

## 99. v2.3.6 진단 · 오류 로그 설명 뷰 크기 조절·좌우 분할·크게 보기 지원 (`2026-12-24`)

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **네이티브 WinUI 3 드래그 스플리터 (`SplitHandle`) & 비례 리사이즈** | `PageDiag`의 고정 높이(`Height="132"`) 설명 뷰(`TxtDiagDetail`)를 2패널 분할 컨테이너(`DiagSplitGrid`)로 전환하고, `ProtectedCursor`(`SizeNorthSouth` `↕` / `SizeWestEast` `↔`) 기반 `SplitHandle` 커스텀 컨트롤 추가. 드래그로 설명 영역을 자유롭게 확대·축소하고 더블클릭으로 기본 비율(`44%`) 복원 지원 | `src/ui/SplitHandle.idl`, `src/ui/SplitHandle.h`, `src/ui/SplitHandle.cpp`, `src/ui/App.xaml.h`, `src/ui/SaeotWinUI.vcxproj`, `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.h`, `src/ui/MainWindow.xaml.cpp` |
| **좌우 분할 전환 · 원클릭 크게 보기 · 설정 영속 저장** | `ComputeDiagSplitLayout` / `ComputeDiagRatioFromDrag` 순수 레이아웃 엔진 구현(넓은 창 `≥760dp` 좌우 분할 ↔ 좁은 창 자동 상하 폴백, 원클릭 `크게 보기`/`원래대로` 전환). 사용자 분할 비율(`DiagDetailRatio`)과 배치 방향(`DiagSideBySide`)을 `saeot.ini` `[General]`에 저장·복원하고 한/영 UI 문자열 9종 추가 | `src/common/saeot_diag_layout.h`, `src/common/saeot_config.h`, `src/common/saeot_config.cpp`, `src/common/saeot_i18n.cpp`, `src/ui/TrayBackend.h`, `src/ui/TrayBackend.cpp`, `CMakeLists.txt` |
| **자동화 단위 테스트 추가** | 드래그 확대/축소 클램핑, 넓은 창 좌우 분할 및 좁은 창 폴백, 크게 보기 비율 보존, NaN/소형 창 방어 및 `DiagDetailRatio`/`DiagSideBySide` INI 왕복 테스트 추가 | `tests/saeot_tests.cpp` |

### 99.1 검증 결과

| 항목 | 결과 |
|---|---|
| **x64 Release CMake + WinUI 3 (`SaeotWinUI.vcxproj`) 빌드** | 오류 없이 `saeot_tray.exe` 및 전체 CMake 타겟 빌드 완료 |
| **자동화 테스트 스위트 (`saeot_tests.exe`)** | **181/181 PASS, 0 FAILED** (분할 레이아웃·INI 왕복·한/영 i18n 키 일치 검증 통과) |

---

## 100. v2.3.7 Windows GDI Scaling 상시 물리 DPI 렌더링 및 `DPI Unaware` 레거시 앱 자동 승격 (`2026-12-25`)

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **상시 적용: `UNAWARE_GDISCALED` 창 물리 DPI FreeType 렌더링** | Windows GDI Scaling(`DPI_AWARENESS_CONTEXT_UNAWARE_GDISCALED`) 창 DC(`OBJ_DC` + `WindowFromDC`)에서 실제 모니터 물리 DPI(`monitorDpi / 96.0`)를 동적 조회(추가 정적 DLL 임포트 0건)하고, `125%`~`300%` 배율의 win32k `floor(coord * dpi / 96)` 물리 경계에 맞춘 스냅(`GdiScalingSnapStep` / `ComputeGdiScalingBlitGeometry`) + `StretchBlt(COLORONCOLOR)` 1:1 물리 픽셀 읽기/쓰기 경로 구현. `OBJ_MEMDC`(`CreateCompatibleBitmap` / `BeginBufferedPaint`)는 논리 크기 그대로 유지해 오탐·클리핑 0건 보장 | `src/common/saeot_gdi_scaling.h`, `src/hook/gdi_hook.h`, `src/hook/gdi_hook.cpp`, `CMakeLists.txt` |
| **선택 옵션(기본 `true`): `DPI Unaware` 레거시 앱·설치기 자동 GDI Scaling 승격** | 조기 주입 초기화(`FT_Init_FreeType` 이전) 단계에서 순수 `DPI_AWARENESS_UNAWARE` 레거시 GDI 앱·설치기(Inno Setup 등)를 `SetProcessDpiAwarenessContext(UNAWARE_GDISCALED)`로 승격(3D/GPU·CEF·브라우저·Qt·WPF·Unity 등 비-GDI 런타임 모듈 자동 제외)하며, 프로세스 인식이 이미 고정된 경우 최상위 `CreateWindowExW/A`(`WS_CHILD` 제외) 스레드 컨텍스트 승격 폴백 제공. 공유 메모리(`disableAutoGdiScaling`, `SaeotConfig` 80B ABI 불변), `saeot.ini` `[Rendering] AutoGdiScaling=1` 및 렌더링 탭 `ToggleAutoGdiScaling`(기본 `켜짐`)·한/영 현지화 추가 | `src/hook/dllmain.cpp`, `src/hook/gdi_hook.cpp`, `src/common/saeot_shared.h`, `src/common/saeot_config.h`, `src/common/saeot_config.cpp`, `src/common/saeot_i18n.cpp`, `src/service/main.cpp`, `src/cli/main.cpp`, `src/ui/TrayBackend.h`, `src/ui/TrayBackend.cpp`, `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.h`, `src/ui/MainWindow.xaml.cpp` |
| **자동화·실시간 E2E 검증 추가** | `125%`~`300%` 스냅 좌표·승격 정책·`AutoGdiScaling` INI 왕복 및 실시간 `UNAWARE_GDISCALED` 물리 DPI FreeType 렌더링 회귀 테스트 추가 | `tests/saeot_tests.cpp` |

### 100.1 검증 결과

| 항목 | 결과 |
|---|---|
| **x64 / x86 Release CMake + WinUI 3 (`SaeotWinUI.vcxproj`) 빌드** | 오류 없이 `saeot_hook64.dll` · `saeot_hook32.dll` · `saeot_tray.exe` 전체 타겟 빌드 완료 |
| **자동화 테스트 스위트 (`saeot_tests.exe`) & 실시간 E2E 승격 검증** | **182/182 PASS, 0 FAILED** + 실시간 `DPI_AWARENESS_UNAWARE` GUI 앱(`144 DPI / 150%`) 자동 `UNAWARE_GDISCALED` 승격 및 `rgbFringe=0` 150% 물리 DPI FreeType 렌더링 확인 |

---

## 101. v2.3.8 폰트 가로 스케일 축소·확대 왜곡 전면 차단 (`2026-12-25`)

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **GDI `ppemX` 실측 보정 & Variable Font `'wdth'`/`'opsz'` 축 지원** | `ResolveGdiFont`의 부정확한 `lfWidth / OS/2.xAvgCharWidth` 추정식을 폐기하고, `MeasureFaceNaturalAdvances()`(현재 활성 가변 축 반영 등방성 FreeType 전진폭) 대비 실제 `GetCharWidth32W` GDI 전진폭 합 비율로 실측 보정(`±3.5%` 이내는 정확히 `1.0x` 스냅, `tmAveCharWidth`·named instance 키 분리). `ApplyVariableFontAxesForGdi()`로 `FT_Get_MM_Var` named instance(`Bahnschrift Condensed`/`SemiCondensed`, `Segoe UI Variable Small/Display`, `Noto Sans KR Medium` 등)와 폭 키워드·`ENUMLOGFONTEXDVW` 축을 GDI 및 타이틀바 캡션 폰트에 적용 | `src/engine/macos_freetype_engine.h`, `src/engine/macos_freetype_engine.cpp`, `src/hook/gdi_hook.cpp`, `src/hook/titlebar_hook.cpp` |
| **전 `LOGFONT` 경로 `lfWidth = 0` 정규화 & 양방향(축소/확대) 피드백 루프 차단** | `ShouldSanitizeLogFontWidthForRuntimeSub()` 추가 — 폰트 교체 활성 시 이미 교체된 타깃 폰트·영역별 보조(companion) 폰트·빈 폰트명(`""`)·Windows 레거시/`HKLM\FontSubstitutes` UI 폰트의 비정상 `lfWidth`(예: `Noto Sans KR` `0.944em` ↔ `Malgun Gothic` `0.463em` 간 50% 축소·200% 확대 루프)를 `CreateFontIndirectW/A/ExW/ExA`(교체 시 `lfHeight==0` 및 `elfDesignVector.dvNumAxes=0` 포함), `CreateFontW/A`, `GetStockObject(DEVICE_DEFAULT_FONT)`, `PatchLogFontW/AForWinUiComponent`, `Hook_GetThemeFont`, `TagGdiInteropCreateFontFromLogFont`, `GdipCreateFontFromLogfontW/A`, `GetNativeCaptionFontMetrics`, `WindowMetrics` 동기화까지 일괄 차단 (`conhost.exe` 및 `SYMBOL_CHARSET` 보호) | `src/common/saeot_font_sub.h`, `src/common/saeot_font_sub.cpp`, `src/common/saeot_safety.cpp`, `src/hook/gdi_hook.cpp`, `src/hook/dwrite_hook.cpp`, `src/hook/d2d_gdiplus_hook.cpp`, `src/hook/titlebar_hook.cpp` |
| **GDI+ `PageScale`/DPI 가드 · `GetTextFaceAliasW` 보호 · `GetTextCharacterExtra`** | `TryDrawGdiPlusTextViaMacOS`에 `GdipGetPageScale != 1.0`, 비대칭 DPI(`DpiX != DpiY`), HDC DPI 불일치 안전 폴백 추가. `g_subHfontPolicies` 1024개 도달 시 해제된 핸들(`GetObjectType != OBJ_FONT`)만 우선 회수해 장기 실행 프로세스(`explorer.exe`)의 `GetTextFaceAliasW` 원복 방지. `lpDx == nullptr` 경로 `GetTextCharacterExtra` 자간 보정 반영 | `src/hook/d2d_gdiplus_hook.cpp`, `src/hook/gdi_hook.cpp` |
| **자동화 회귀 테스트 추가** | 타깃/보조/빈 이름/높이 0/`ExW`/`CreateFontW`/`DEVICE_DEFAULT_FONT` `lfWidth = 0` 정규화(`SYMBOL_CHARSET` 제외), `Malgun Gothic (h=-16, w=7)` `1.0x` 픽셀 일치 스냅, `Bahnschrift Condensed` vs `SemiCondensed` vs `Regular` `'wdth'` 축 엔진·실시간 GDI 렌더링 회귀 테스트 추가 | `tests/saeot_tests.cpp` |

### 101.1 검증 결과

| 항목 | 결과 |
|---|---|
| **x64 Release 빌드 & `saeot_hook64.dll` 임포트 무결성** | `saeot_hook64.dll`, `saeot_cli.exe`, `saeot_svc.exe`, `saeot_setup.exe`, `saeot_tests.exe` 빌드 완료 · 6개 순수 시스템 임포트(`GDI32`, `USER32`, `ADVAPI32`, `SHELL32`, `KERNEL32`, `ole32`) 유지 |
| **자동화 테스트 스위트 (`saeot_tests.exe`)** | **184/184 PASS, 0 FAILED** (신규 가로 스케일 가드 및 가변 폰트 `'wdth'` 회귀 테스트 통과) |

---

## 102. v2.3.9 후행 인젝션 폰트 갈라짐 방지 및 레거시 다이얼로그(`fontext.dll` 등) 고해상도 GDI 스케일링 전면 강화 (`2026-12-25`)

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **스레드 단위 사전 생성 네이티브 폰트 일관성 가드 (갈라짐·겹침 차단)** | 후행 인젝션(`Git 2.56.1.2 Setup` 등 32비트 UAC Inno Setup / Delphi / MFC / WinForms)이나 실행 중 폰트 교체 전환 시, 동일 UI 스레드에 훅 설치 이전 생성된 네이티브 `HFONT`(예: `WizardForm`의 `Tahoma`)가 살아 있는 동안 파생 생성되는 같은 계열(`MS Shell Dlg 2` ↔ `Tahoma`, 한영 별칭 포함) 폰트(`CreateFontIndirectW/A/ExW/ExA`, `CreateFontW/A`, `GetStockObject`, 비시스템 `GetThemeFont`)를 원폰트로 일관 유지해 겹쳐 그려지는 링크·라벨(`symbolic links`)의 픽셀 갈라짐(0px 오차)을 원천 차단. 새 스레드(조기 인젝션 앱, 탐색기 속성 창·새 창), 무관한 폰트, `DeleteObject` 후 `WM_SETTINGCHANGE` 갱신은 정상 교체 유지 | `src/hook/gdi_hook.cpp` |
| **전 Win32 다이얼로그·메시지박스 GDI 스케일링 훅 & 셸 호스트 지원** | `user32!CreateDialog*` · `DialogBox*` · `MessageBox*`가 `CreateWindowExW`를 우회해 `fontext.dll` `글꼴 설치 중` 창이 `DPI_AWARENESS_UNAWARE` 저해상도로 생성되던 문제를 해결. 14종 다이얼로그·메시지박스 API와 `CreateWindowExW/A`에 ~5ns 패스트패스 `ScopedPerWindowGdiScalingGuard`를 적용(`WS_CHILD` 템플릿·`HWND_MESSAGE`·`PMv2`/`SystemAware` 스레드 보존)하고, `explorer.exe`/`dllhost.exe`/`rundll32.exe`/`mmc.exe` 등 Windows 셸 레거시 다이얼로그 호스트 정책(`IsWindowsShellLegacyDialogHost`, `IsDialogGdiScalingDisallowedRuntimeModule`)을 분리해 `dxgi`/`d3d11`/`d3d9`가 로드된 `explorer.exe`에서도 순수 `#32770` 다이얼로그가 물리 DPI로 선명하게 승격되도록 개선 | `src/common/saeot_gdi_scaling.h`, `src/hook/gdi_hook.cpp` |
| **`DllMain` 동기 조기 승격 & 무드라이버 커널 ETW 실시간 프로세스 시작 감시** | `DllMain(DLL_PROCESS_ATTACH)`에서 로더 락 안전하게 `TryEarlyDllMainPromoteToGdiScaling()`을 동기 실행해 `WinMain`/`CoInitializeEx` 이전 승격 레이스를 제거. `saeot_svc.exe`에 `Microsoft-Windows-Kernel-Process`(`ProcessStart`, Event ID 1) 실시간 ETW 감시(`ProcessStartMonitor`)와 적응형 조기 주입(`InjectGuiProcessByPidEarly`)을 추가해 `DcomLaunch`(`dllhost.exe`)·UAC(`Appinfo`)·32비트 신규 GUI 앱을 첫 창 생성 전에 조기 주입(비관리자 환경 자동 폴백) | `src/hook/gdi_hook.h`, `src/hook/gdi_hook.cpp`, `src/hook/dllmain.cpp`, `src/service/process_monitor.h`, `src/service/process_monitor.cpp`, `src/service/injector.h`, `src/service/injector.cpp`, `src/service/main.cpp`, `CMakeLists.txt` |
| **자동화 회귀 테스트 추가** | Inno Setup `symbolic links` 갈라짐 방지 회귀 테스트(`Test 12E`) 및 실제 Windows `C:\Windows\System32\fontext.dll` Dialog 1004(`글꼴 설치 중`) `UNAWARE_GDISCALED` 승격·`WS_CHILD`/`PMv2` 보존·ETW `ProcessStart` 페이로드 파서 테스트 추가 | `tests/saeot_tests.cpp` |

### 102.1 검증 결과

| 항목 | 결과 |
|---|---|
| **x64 / x86 Release 빌드 & 훅 DLL 임포트 무결성** | `saeot_hook64.dll` · `saeot_hook32.dll` · `saeot_svc.exe` · `saeot_tests.exe` 빌드 완료 · 두 훅 DLL 모두 6개 순수 시스템 임포트(`GDI32`, `USER32`, `ADVAPI32`, `SHELL32`, `KERNEL32`, `ole32`) 유지 |
| **자동화 테스트 스위트 (`saeot_tests.exe`)** | **186/186 PASS, 0 FAILED** (갈라짐 방지 및 실제 `fontext.dll` Dialog 1004 GDI 스케일링 승격 검증 통과) |

---

<a id="v2-4-0"></a>
## 103. v2.4.0 — 새옷 앱 & 공식 io 페이지 다국어 지원 확장 (일본어 `日本語` · 중국어 간체 `简体中文`)

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **내장 다국어 4개 언어 확장 (`ko` · `en` · `ja` · `zh-cn`)** | `saeot_common`에 전체 678개 UI/CLI/약관/트레이/폰트교체/macOS 키 입력 문자열의 일본어(`ja` — `日本語 (Japanese)`) 및 중국어 간체(`zh-cn` — `简体中文 (Chinese)`) 내장 사전을 추가하고 printf 포맷 지정자 100% 일치를 검증. `SetLanguage()`가 `ja-JP`→`ja`, `zh`/`zh-Hans`/`zh-SG`→`zh-cn` 로케일 태그를 자동 매핑하고 `GetAvailableLanguages()`가 `ko → en → ja → zh-cn` 순으로 표시하도록 개선. 동기화된 외부 참조 언어팩(`lang/ko.lang`, `lang/en.lang`, `lang/ja.lang`, `lang/zh-cn.lang`)도 함께 배포 | `src/common/saeot_i18n.h`, `src/common/saeot_i18n.cpp`, `src/common/saeot_i18n_ja.cpp`, `src/common/saeot_i18n_zh.cpp`, `lang/*.lang`, `lang/README.md`, `CMakeLists.txt` |
| **WinUI 3 설정 창·설치 마법사·진단 설명·CLI 4개 언어 일괄 현지화** | 기존 `ko ? ... : ...` 이분 분기로 남아 있던 WinUI 3 설정 창(Google Docs PNG 해상도, 키보드 훅 상태, VS Code/JetBrains 브리지 상태·피드백, 정보 화면), 설치/제거 마법사(`SetupWindow`·`setup_core`·`saeot_setup`), 진단 오류 해설(`ExplainDiagFailureForUser` Win32/HRESULT/SEH), CLI(`update`/`upgrade`/`logs`/`uninstall` 등)을 모두 `ko`/`en`/`ja`/`zh-cn` 4개 언어로 현지화 (`ExplainDiagFailureForUser(rec, bool)` 기존 오버로드 호환 유지) | `src/common/saeot_diag.h`, `src/common/saeot_diag.cpp`, `src/ui/MainWindow.xaml.cpp`, `src/ui/SetupWindow.xaml.cpp`, `src/setup/main.cpp`, `src/setup/setup_core.cpp`, `src/cli/main.cpp` |
| **공식 GitHub Pages (`docs-site/`) 4개 언어 드롭다운 & 358키 전체 번역** | 6개 전 페이지(`index.html`, `features.html`, `download.html`, `diagnostics.html`, `faq.html`, `terms.html`)의 상단 토글 버튼을 4개 언어 드롭다운(`한국어` · `English` · `日本語` · `简体中文`)으로 업그레이드하고, `docs-site/i18n-ja.js` 및 `docs-site/i18n-zh.js`(각 358키, 423개 `data-i18n` 100% 매칭) 추가. 브라우저 언어(`navigator.language`) 자동 감지, 페이지 제목·릴리스 배지·최신 빌드 문구 4개 언어화, 일본어/중국어 폰트 스택 보강 및 스크린샷 리소스 안전 폴백(`-en` 매핑) 적용 | `docs-site/i18n-ja.js`, `docs-site/i18n-zh.js`, `docs-site/app.js`, `docs-site/styles.css`, `docs-site/*.html` |
| **자동화 다국어 회귀 테스트 확장** | `tests/saeot_tests.cpp`에 4개 내장 언어 순서·로케일 매핑(`ja-JP`/`zh`/`zh-Hans`)·`TrFmt`·WinUI 3 필수 키 완전성·`ExplainDiagFailureForUser` 4개 언어 검증 및 외부 `.lang`(`de`) 폴백 검증 추가 | `tests/saeot_tests.cpp` |

### 103.1 검증 결과

| 항목 | 결과 |
|---|---|
| **C++ 내장 사전 & `docs-site` 번역 무결성** | C++ 4개 언어(`ko`/`en`/`ja`/`zh-cn`) 678/678키 및 printf 포맷 지정자 100% 일치 · `docs-site` 4개 언어 358/358키·6개 HTML 423개 `data-i18n` 참조 및 스크린샷 경로 검증 통과 |
| **x64 / WinUI 3 / x86 Release 빌드 & 훅 DLL 임포트 무결성** | `saeot_common`, `saeot_hook64.dll`, `saeot_hook32.dll`, `saeot_svc.exe`, `saeot_cli.exe`, `saeot_setup.exe`, `saeot_tray.exe`(WinUI 3), `saeot_tests.exe` 빌드 성공 · 두 훅 DLL 모두 6개 순수 시스템 임포트(`GDI32`, `USER32`, `ADVAPI32`, `SHELL32`, `KERNEL32`, `ole32`) 유지 |
| **자동화 테스트 스위트 (`saeot_tests.exe`)** | **186/186 PASS, 0 FAILED** (KO/EN/JA/ZH-CN 내장 언어·로케일 태그·WinUI 3 키 완전성·4개 언어 진단 설명·외부 `.lang` 폴백 검증 통과) |

---

<a id="v2-4-1"></a>
## 104. v2.4.1 — 대만 중국어 번체(`zh-tw` · 繁體中文 (台灣)) 다국어 지원 추가

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **내장 5개 언어 확장 (`ko` · `en` · `ja` · `zh-cn` · `zh-tw`)** | `saeot_common`에 전체 678개 문자열의 대만 현지화 번체 중국어(`zh-tw` — `繁體中文 (台灣)`) 내장 사전(`saeot_i18n_zh_tw.cpp`)과 동기화된 언어팩(`lang/zh-tw.lang`)을 추가(대만 Windows 11 표준 용어 적용: `設定`·`預設`·`字型`·`資料夾`·`檔案`·`系統匣`·`處理程序`·`登錄檔`·`解除安裝`·`快速鍵`). Windows 시스템 언어(`SUBLANG_CHINESE_TRADITIONAL`/`HONGKONG`/`MACAU`) 및 `zh-TW`/`zh-HK`/`zh-MO`/`zh-Hant*` 로케일 자동 매핑과 `Pick5`/`PickActive5` 5개 언어 분기 추가 | `src/common/saeot_i18n.h`, `src/common/saeot_i18n.cpp`, `src/common/saeot_i18n_zh_tw.cpp`, `lang/zh-tw.lang`, `lang/README.md`, `CMakeLists.txt` |
| **WinUI 3 설정·설치 마법사·진단 설명·CLI 대만 번체 현지화** | WinUI 3 설정 창(`MainWindow`), 설치·제거 마법사(`SetupWindow`·`setup_core`·`saeot_setup`), 진단 오류 해설(`ExplainDiagFailureForUser` Win32/HRESULT/SEH), CLI(`update`/`upgrade`/`logs`/`uninstall` 등)의 인라인 분기를 모두 대만 번체(`zh-tw`)까지 확장 | `src/common/saeot_diag.cpp`, `src/ui/MainWindow.xaml.cpp`, `src/ui/SetupWindow.xaml.cpp`, `src/setup/main.cpp`, `src/setup/setup_core.cpp`, `src/cli/main.cpp` |
| **공식 GitHub Pages (`docs-site/`) 번체 추가** | `docs-site/i18n-zh-tw.js`(358키, 6개 HTML 423개 `data-i18n` 100% 매칭) 추가, 6개 전 페이지 드롭다운에 `繁體中文` 옵션 및 스크립트 연결, `navigator.language`(`zh-TW`/`zh-HK`/`zh-MO`/`zh-Hant`) 자동 감지·제목/배지/최신 빌드 문구 번체화 및 `Microsoft JhengHei UI` 폰트 스택 보강 | `docs-site/i18n-zh-tw.js`, `docs-site/app.js`, `docs-site/styles.css`, `docs-site/*.html`, `README.ko.md`, `README.md` |
| **검증 결과** | x64 · WinUI 3(`saeot_tray.exe`) · x86 Release 빌드 성공 · 두 훅 DLL 6개 순수 시스템 임포트 유지 · `saeot_tests.exe` **186/186 PASS, 0 FAILED** (KO/EN/JA/ZH-CN/ZH-TW 5개 언어 매핑·WinUI 3 키 완전성·진단 설명 검증 포함) | `tests/saeot_tests.cpp` |

---

<a id="v2-5-0"></a>
## 105. v2.5.0 — 윈도우 UI 시스템 폰트 크기 지정·실시간 표기 및 콤보박스 스크롤·창 밖 노출 버그 수정

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **윈도우 UI 시스템 폰트 크기 지정 모델·백업·실시간 훅** | 7개 윈도우 UI 구성 요소(`SystemUi`, `Caption`, `SmallCaption`, `Menu`, `Message`, `Status`, `Icon`)별 포인트 크기 오버라이드(`0`=OS 기본값, `6..24 pt`) 및 `[WindowsUI]` `<Key>SizePt` INI 영속화 구현. 폰트 패밀리 변경 없이 크기만 단독 지정해도 활성화되도록 리졸버를 확장하고, `WindowMetrics` 백업/복원(96 DPI `lfHeight` 및 제목 표시줄·메뉴 바 높이 자동 보정·원본 복원)과 DPI별 실시간 훅(`SystemParametersInfoW/A/ForDpi`, `UxTheme::GetThemeSysFont`/`GetThemeFont`, 레거시 타이틀바 오버레이)을 연동 | `src/common/saeot_font_sub.h`, `src/common/saeot_font_sub.cpp`, `src/common/saeot_safety.h`, `src/common/saeot_safety.cpp`, `src/hook/gdi_hook.cpp`, `src/hook/titlebar_hook.cpp` |
| **설정 UI 크기 선택·미리보기·카드 표기·CLI·5개 언어 동기화** | 각 윈도우 UI 폰트 지정 카드에 현재 크기 배지(`기본 N pt` / `크기 N pt`), `6..24 pt` 크기 선택 콤보박스, `기본 크기` 초기화 버튼, 현재 적용/지정 크기 안내, 실시간 `pt → DIP` 미리보기 스케일링을 추가. 상단 윈도우 UI 미니어처 미리보기 배지와 텍스트에도 현재 폰트 크기(`· N pt` 및 실제 크기)를 실시간 표기. CLI `fontsub winui size <component> <6..24\|default\|clear>` 및 `status` 출력 추가, 5개 언어(`ko`/`en`/`ja`/`zh-cn`/`zh-tw`) 684개 키 100% 동기화 및 한국어 `cli.fontsub.err_src_index` 포맷 인자 순서 오류 수정 | `src/ui/MainWindow.xaml.h`, `src/ui/MainWindow.xaml.cpp`, `src/cli/main.cpp`, `src/common/saeot_i18n*.cpp`, `lang/*.lang` |
| **콤보박스·자동완성 팝업 스크롤 이탈 및 설정 창 밖 노출 버그 수정** | 설정 창 내 모든 콤보박스(22개)와 자동완성(`AutoSuggestBox`)의 내부 `Popup`에 `ShouldConstrainToRootBounds(true)` 및 `MaxDropDownHeight(300)`를 적용하여 창 프레임 밖으로 돌출되는 현상을 차단. 5개 페이지 `ScrollViewer`의 스크롤(`ViewChanging`/`ViewChanged`/`PointerWheelChanged`), 창 이동/크기 변경, 비활성화, 페이지·서브탭 전환 시 열려 있는 드롭다운을 즉시 닫아 폼 스크롤을 따라 내려가는 버그를 해결(드롭다운 내부 스크롤은 정상 유지) | `src/ui/MainWindow.xaml.h`, `src/ui/MainWindow.xaml.cpp` |
| **검증 결과** | x64 · WinUI 3(`saeot_tray.exe`) · x86 Release 빌드 성공 · 두 훅 DLL 6개 순수 시스템 임포트 유지 · `saeot_tests.exe` **188/188 PASS, 0 FAILED** (윈도우 UI 크기 클램핑·INI 왕복·크기 단독 런타임 리졸버·실시간 DPI별 훅·5개 언어 키 완전성 검증 포함) | `tests/saeot_tests.cpp` |

---

<a id="v2-5-1"></a>
## 106. v2.5.1 — 설정 창 타이틀바 리디자인·대/소형 전 페이지 반응형 레이아웃·단일 `VERSION` 버전 관리

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **타이틀바 리디자인 (iOS/Android 토글 스위치 · 아이콘 전용 관리자 · 리부트 배지 · 캡션 겹침 차단)** | 별도의 `동작 중` 배지와 긴 `새옷 끄기` 버튼을 `46×24` iOS/Android 스타일 토글 스위치(`TitleToggleTrack`/`TitleToggleThumb`, ON 에메랄드·OFF 슬레이트·중지 앰버·전환 중 `ProgressRing`)로 통합. `관리자` 권한 표기는 아이콘 전용으로 간소화하고, `시스템 리부트 필요` 상태를 타이틀바 클릭 가능 경고 배지(`BtnTitleRebootPill`) 및 왼쪽 `폰트 교체` 탭(`BadgeNavFontSubReboot` + 접힘 모드 `CautionIconInfoBadgeStyle`)에도 연동. `ColTitleBarCaptionReserve`와 `RightInset` 동기화 및 하드 클립으로 시스템 캡션 버튼(`─ □ ×`)과의 겹침을 원천 차단 | `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.h`, `src/ui/MainWindow.xaml.cpp` |
| **사이드바 버전 이동 및 `업데이트` 탭 공식 홈페이지 카드 추가** | 버전 표기를 타이틀바에서 왼쪽 메뉴 `일반 · 약관` 아래(`NavigationView.PaneFooter`)로 이동해 확장/접힘 모드에 따라 자동 축약(`v2.5.1 · Release` ↔ `v2.5.1`). `업데이트` 탭의 `업데이트 채널` 아래에 공식 웹페이지(`https://sky923.github.io/saeot/`) 안내 및 `홈페이지 열기` 버튼 카드를 추가하고 5개 언어(697키) 동기화 | `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.cpp`, `src/common/saeot_i18n*.cpp`, `lang/*.lang` |
| **소형~울트라와이드 전 페이지 5단계 유동 반응형 레이아웃** | 전 페이지·하단 고정 바의 `MaxWidth="980"` 제한을 해제해 창 확대 시 여백 없이 확장되며 폭에 맞춰 렌더링 옵션(`1×6`→`2×3`→`3×2`), 광학 미세 조정(`1×4`→`2×2`→`4×1`), 윈도우 UI 7개 카드(`1열`→`2열`), 공통 스타일 대표 폰트(`1열`→`3열`), IDE 브리지/업데이트/일반 카드(`1열`→`2열`)를 동적 재배치. 소형 창에서는 윈도우 UI 실시간 미리보기 내부 2×2 창 그리드를 1열로 스택하고 7개 헤더를 `WrapPanel`+줄임표로 교체해 제목 사라짐·세로 공백·배지 잘림을 제거하며, FreeType 미리보기를 상/하 세로 분할(`260dp`)로 자동 전환 | `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.cpp`, `src/ui/TrayBackend.cpp` |
| **단일 `VERSION` 파일 기반 버전 통합 관리** | 루트 `VERSION` 파일과 `saeot_version.h`를 단일 버전 원천(Single Source of Truth)으로 도입해 CMake(`CMAKE_CONFIGURE_DEPENDS`), MSBuild(`SaeotWinUI.vcxproj`), C++ 상수(`kAppVersionW`), CLI(`saeot_cli.rc` 신설 포함), 전 Win32 `.rc` 리소스(`FileVersion`/`ProductVersion`), `scripts/build.ps1`, GitHub Actions 워크플로에 자동 적용 | `VERSION`, `src/common/saeot_version.h`, `src/common/saeot_shared.h`, `CMakeLists.txt`, `src/ui/SaeotWinUI.vcxproj`, `src/*/*.rc`, `scripts/build.ps1`, `.github/workflows/build-release.yml` |
| **검증 결과** | 루트 `VERSION` 기반 x64 · WinUI 3(`saeot_tray.exe`) · x86 Release 빌드 및 6개 바이너리 `VS_FIXEDFILEINFO` 버전 일치 확인 · 두 훅 DLL 6개 순수 시스템 임포트 유지 · `saeot_tests.exe` **188/188 PASS, 0 FAILED** | `tests/saeot_tests.cpp` |

---

<a id="v2-6-0"></a>
## 107. v2.6.0 — 모던 Windows 11 UI 시스템 폰트/크기 교체 완전 지원·사실적 Windows 11 실시간 미리보기·개발자/개발 정보 카드·사이드바 버전 위치 교정

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **모던 Windows 11 UI(WinUI 3 / UWP / XAML / 탐색기 / 설정) 폰트 및 크기 교체 지원** | `IsSystemOrNullFontCollection`을 `DWRITE_FONT_FAMILY_MODEL_TYPOGRAPHIC` 및 downloadable 시스템 컬렉션까지 확장하고, `IDWriteFontCollection2::FindFamilyName`(slot 5) · `IDWriteFontCollection2::GetMatchingFonts`(slot 10) · `IDWriteFontSet::GetMatchingFonts(properties)`(slot 12) · `IDWriteFontSet4::GetMatchingFonts`(slot 31) · `IDWriteFontFallbackBuilder::AddMapping`(slot 3)을 후킹. `IDWriteFontFallback::MapCharacters` / `IDWriteFontFallback1::MapCharacters`에서 `baseFamilyName` 직접 치환과 `baseFamilyName == nullptr`/`baseFontCollection == nullptr` XAML `XamlAutoFontFamily` 복합 폴백 스팬 치환을 구현하며, `Noto Sans KR Medium` 등 굵기 접미사 폰트를 Typographic 모델에서 `기본 패밀리 + wght 축`으로 자동 분리. `ResolveRuntimeWinUiFontSizeScaleForFace`를 추가해 `CreateTextFormat`/`CreateTextFormat6`/`MapCharacters`에서도 이중 스케일링 없이 pt 크기 배율을 적용하고 컬러 이모지(`Segoe UI Emoji`), 시스템 아이콘(`Segoe Fluent Icons`/`Segoe MDL2 Assets`), 새옷 심볼(`Saeot Symbols`), 누락 스크립트 폴백을 보호 | `src/hook/dwrite_hook.cpp`, `src/common/saeot_font_sub.h`, `src/common/saeot_font_sub.cpp` |
| **사이드바 버전 표기를 `일반 · 약관` 메뉴 아래로 배치** | WinUI 3 `NavigationView.PaneFooter`가 `FooterMenuItems` 위 행에 렌더링되는 문제를 해결하기 위해, 버전 배지(`NavVersionFooterBorder`)를 `NavigationView.FooterMenuItems` 내부 `NavItemGeneral` 바로 아래의 비선택·무호버 항목(`NavItemVersionFooter`)으로 이동 | `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.cpp` |
| **사실적인 Windows 11 스타일 실시간 UI 미리보기 개편** | Windows 11 Bloom 스타일 배경화면 그라데이션 + 하단 중앙 정렬 미니 작업 표시줄(시작 버튼·검색·고정 앱·트레이 시계) 위에 좌측 반투명 바탕화면 아이콘 영역과 우측 Windows 11 앱 창(Segoe Fluent Icons 창 버튼·활성 메뉴 하이라이트/아이콘 드롭다운·슬라이더/스와치 포함 도구 창·설정 카드·헤더/푸터/강조 버튼 대화상자·상태 표시줄/호버 툴팁 말풍선)을 구현하고 좁은 화면 여백 늘어짐을 제거 | `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.cpp` |
| **`일반 · 약관` 개발자 · 개발 정보 카드 추가 및 5개 언어(712키) 동기화** | `PageGeneral`에 개발자(`sky923`), MIT 라이선스, GitHub 저장소·공식 홈페이지, 버전/채널/아키텍처/MSVC C++20 빌드 정보, WinUI 3 / FreeType 2.13.3 / MinHook 1.3.4 / 렌더링 파이프라인 정보 및 저장소·홈페이지·이슈 열기·개발 정보 복사 버튼을 제공하는 카드(`CardGenDevInfo`)를 추가하고 5개 언어(`ko`/`en`/`ja`/`zh-cn`/`zh-tw`) 및 `lang/*.lang` 동기화 | `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.h`, `src/ui/MainWindow.xaml.cpp`, `src/common/saeot_i18n*.cpp`, `lang/*.lang` |
| **검증 결과** | x64 · x86 · WinUI 3 Release 빌드 통과 · 두 훅 DLL 6개 순수 시스템 임포트 유지 · 모던 Windows 11 DirectWrite 13개 항목 라이브 검증 및 5개 언어 키 완전성 추가 후 `saeot_tests.exe` **190/190 PASS, 0 FAILED** | `tests/saeot_tests.cpp` |

---

<a id="v2-7-0"></a>
## 108. v2.7.0 — 크로미움 DPI 절반 뷰포트 수정·브라우저 UI 폰트 크기 상속/전파·즉시 적용 각주·`시스템 설정` 셸 아이콘 오버레이·문서/io 가독성 개편

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **크로미움/최신 앱 50%×50% 뷰포트 버그 수정 (DPI 레이스 제거)** | `chrome.exe`·`msedge.exe`·`firefox.exe` 등 매니페스트에 `<dpiAwareness>` 없이 `wWinMain()`에서 동적 `PerMonitorV2`를 선언하는 앱이 `DllMain`/초기 스레드의 프로세스 단위 `UNAWARE_GDISCALED` 승격으로 잠기며 GPU 프로세스와 2:1 DPI 불일치를 일으키던 버그를 해결. 프로세스 단위 조기 승격을 제거하고, 브라우저/Electron/Qt/IDE 프로세스·동일 폴더 표식·숨겨진 헬퍼 창 제외 필터와 레거시 Win32 창·`#32770` 대화상자 전용 스레드 범위 승격만 유지 | `src/common/saeot_gdi_scaling.h`, `src/hook/dllmain.cpp`, `src/hook/gdi_hook.h`, `src/hook/gdi_hook.cpp` |
| **Firefox·Chrome 타이틀바/UI 폰트 크기 상속·전파** | `ResolveEffectiveWinUiComponentFontSizePt` 및 `ResolveRuntimeWinUiComponentFontSizePt`에서 미지정(`자동`) 구성 요소가 `SystemUi` 크기를 자동 상속하도록 통일. 웹 렌더러를 제외한 CSD 메인 브라우저 UI 프로세스(`IsCurrentProcessCsdBrowserMainUi`)에서 `Caption` 크기를 `lfMessageFont`/`lfMenuFont`로 전파하고 `GetStockObject` 비례 스케일링과 `BroadcastSystemFontRefresh()`의 `WM_SETTINGCHANGE (SPI_SETNONCLIENTMETRICS)` 실시간 전파를 추가 | `src/common/saeot_font_sub.h`, `src/common/saeot_font_sub.cpp`, `src/hook/gdi_hook.cpp`, `src/common/saeot_safety.cpp` |
| **즉시 적용 정비 및 옵션별 명시적 각주 추가** | `WindowMetrics`만 변경된 경우(폰트 크기 단독 조정 등) 불필요한 시스템 재부팅 안내를 띄우지 않고 즉시 적용으로 처리하며, 실제 커널 부팅 시 로드되는 `HKLM\...\FontSubstitutes` 변경 시에만 재부팅을 안내. 크로미움 보강·레거시 DPI·폰트 교체 3개 탭·IDE 키맵·설정 창 렌더링·시스템 설정에 적용 시점 각주를 5개 언어(`ko`/`en`/`ja`/`zh-cn`/`zh-tw`)로 명시 | `src/common/saeot_safety.cpp`, `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.cpp`, `src/common/saeot_i18n*.cpp`, `lang/*.lang` |
| **`시스템 설정` 탭 신설 (바로가기 화살표 · UAC 방패 크기별 숨김/교체)** | 4개 주요 아이콘 크기(`16~24`, `32~40`, `48~64`, `96~256 px`)별로 독립 스타일(`Windows 기본`, `숨기기`, `미니멀`, `글래스 배지`, `초미니멀 도트`, `사용자 지정 .ico`)을 조합해 10개 해상도 32비트 ARGB + AND 마스크(검은 사각형 방지) `.ico`를 생성하는 `saeot_system_icons` 엔진, 원클릭 비승격(Medium-IL) 탐색기 재시작 캐시 초기화, WYSIWYG 4-크기 미리보기 UI, CLI `saeot_cli system`, 언인스톨 원본 복원 구현 | `src/common/saeot_system_icons.h`, `src/common/saeot_system_icons.cpp`, `CMakeLists.txt`, `src/cli/main.cpp`, `src/setup/setup_core.cpp`, `src/ui/MainWindow.xaml*`, `src/ui/TrayBackend.*`, `src/ui/winmain.cpp` |
| **폰트 크기 배지 생략 방지 · 문서/io 가독성 개편 · 중복 테스트 정리** | WinUI 실시간 미리보기 및 카드 배지를 2열 그리드(`*,Auto`)로 분리해 좁은 폭에서도 `· N pt`가 절대 생략되지 않도록 수정. `README*.md`, `FAQ.md`, `SECURITY.md`, `docs/*.md`, `docs-site/*` 5개 언어의 가독성·대비·목차·모바일 줄바꿈 전면 개선 및 `saeot_tests.cpp`의 중복/불필요 테스트 16건 정리 + 신규 회귀 테스트(`Test 16`) 추가 | `src/ui/MainWindow.xaml*`, `README*.md`, `FAQ.md`, `SECURITY.md`, `docs/*.md`, `docs-site/*`, `tests/saeot_tests.cpp` |
| **검증 결과** | x64 · x86 · WinUI 3 Release 빌드 통과 · 두 훅 DLL 6개 순수 시스템 임포트 유지 · 5개 언어(760키) 100% 일치 · `saeot_tests.exe` **177/177 PASS, 0 FAILED** | `tests/saeot_tests.cpp` |

---

<a id="v2-7-1"></a>
## 109. v2.7.1 — GDI+ 이미지 기반 검은 테두리(`Samsung Settings`·`Excel`) 수정·인터랙티브 MSI(`msiexec.exe`) EBDT 억제·바로가기 `숨기기` 검은 사각형 수정·폰트 교체 인앱 복사/붙여넣기

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **GDI+ 이미지 기반 `Graphics` 프리멀티플라이드 `PARGB` 합성 (`Samsung Settings`·`Microsoft Excel` 깨짐 수정)** | `gdiplus.dll`이 `Gdiplus::Bitmap` 기반 `Graphics`(`Graphics::FromImage`)의 `GdipGetDC`에서 반환하는 `0x000D0B0C` 크로마키 임시 DIB에 `ExtTextOutW`를 직접 그리면 모든 안티앨리어싱 외곽이 거의 검은색과 블렌딩된 뒤 `A=255` 불투명으로 찍히던 버그를 규명. `GdipGetImageGraphicsContext` / `GdipDeleteGraphics` 후킹 및 `IsGdiPlusChromaKeyDib` 이중 감지로 `Bitmap` 표면을 판별해 `0x00000000` 스크래치 DIB → `GdipCreateBitmapFromScan0(PixelFormat32bppPARGB)` → `GdipDrawImageRectI`로 합성하고, `Metafile`/프린터는 네이티브 벡터 출력을 보존. 아울러 `gdi_hook.cpp`의 프리멀티플라이드 ARGB 밑줄/취소선이 GDI `LineTo`로 알파 `0`이 되지 않도록 DIB에 직접 `A=255`로 그리도록 수정 | `src/hook/d2d_gdiplus_hook.cpp`, `src/hook/gdi_hook.cpp` |
| **DirectWrite `BitmapRenderTarget` 알파 보존 & Direct2D `ALIASED` `EndDraw` 수정** | `IDWriteBitmapRenderTarget::DrawGlyphRun`이 네이티브 DirectWrite와 동일하게 `dstPx[3]` 알파 바이트를 보존하도록 수정하고, `CreateRenderingParams`/`CreateCustomRenderingParams`에서 `DEFAULT`/`ALIASED`를 보존해 `D2D1_TEXT_ANTIALIAS_MODE_ALIASED`에서 `EndDraw()`가 `E_INVALIDARG (0x80070057)`로 실패해 글자가 사라지던 버그 해결 | `src/hook/dwrite_hook.cpp` |
| **인터랙티브 Windows Installer(`msiexec.exe`) 선택적 후킹 (EBDT 비트맵 억제)** | `msiexec.exe`를 일괄 제외 목록에서 분리해 `dllhost.exe`와 동일한 선택적 인터랙티브 GUI 정책(`IsMsiInstallerProcessName`, `IsInteractiveMsiInstallerCommandLine`)으로 전환. Session 0 서비스(`/V`), 무인 설치(`/qn`, `/quiet`), 백그라운드 `-Embedding` 워커는 제외하면서 사용자 세션의 인터랙티브 설치 UI 및 가시적 `MsiDialog` 창에 `IgnoreEmbeddedBitmaps=1`과 macOS 렌더링 적용 | `src/common/saeot_config.*`, `src/common/saeot_process_probe.*`, `src/service/injector.cpp`, `src/hook/process_hook.cpp`, `src/cli/main.cpp` |
| **바로가기 화살표 `숨기기` 검은 사각형 및 속성 아이콘 소실 수정** | `comctl32 v6 IImageList2`가 고해상도 아이콘을 16/20/32/48px로 축소할 때 1×1 코너 `alpha=1` 픽셀이 평균화되어 `0`이 되면서 1비트 AND 마스크가 폴백 적용되던 문제를 `max(2, sizePx / 6)` 비례 코너 패치 + `biSizeImage = 0`으로 해결하고 `IImageList2` 축소 `Draw`/`GetIcon` 회귀 테스트 추가 | `src/common/saeot_system_icons.cpp`, `tests/saeot_tests.cpp` |
| **폰트 교체 드롭다운 현재 폰트 위치 스크롤 & 시스템 클립보드 미사용 복사/붙여넣기** | 대체 폰트 입력란 활성화 시 `ScrollAutoSuggestListToFont()`로 현재 지정된 폰트 이름 위치에 맞춰 목록을 열고, 모든 대체 폰트·누락 영역 폴백 입력란 옆에 앱 내부 메모리 버퍼(`m_internalCopiedFontName`)만 사용하는 복사/붙여넣기 아이콘 버튼과 5개 언어 툴팁(764키) 추가 | `src/ui/MainWindow.xaml*`, `src/common/saeot_i18n*.cpp`, `lang/*.lang` |
| **검증 결과** | `VERSION` `2.7.1` 반영 · x64 · x86 · WinUI 3 Release 빌드 통과 · 두 훅 DLL 6개 순수 시스템 임포트 유지 · 5개 언어(764키) 동기화 · `saeot_tests.exe` **179/179 PASS, 0 FAILED** | `VERSION`, `tests/saeot_tests.cpp` |
