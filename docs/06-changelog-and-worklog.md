# saeot 개발 작업 로그 및 검증 보고서 (Changelog & Worklog)

**최신 버전**: `v2.19.1` · **검증 환경**: Windows 11 Pro (`26300`), MSVC 19.52 (VS 18 Community), Windows SDK `10.0.26100.0`, CMake + Ninja  

> [!TIP]
> v1.0 초기 구축부터 최신 릴리스까지 시간순으로 기록합니다. 최신 변경은 아래 목차로 이동하세요.

### 최신 릴리스 빠른 이동 (Latest Releases)

| 버전 | 주요 변경 요약 | 바로가기 |
|---|---|---|
| **v2.19.1** | **정식 릴리스 (`release` 채널) — 스네이크 게임 1,000스테이지 확장 · 무중단 클리어 연출 · 동적 4:3 그리드 확장(`20×15 → 48×36`) · 급진적 난이도 곡선 개편** — ① `src/common/saeot_snake_game.h/.cpp`를 `kSnakeMaxStage = 1000`으로 확장하고 차단형 `StageClear` 일시정지 상태를 제거해 각 스테이지 완료 시 뱀이 단 1프레임도 멈추지 않고 즉시 다음 스테이지로 연속 진행하며, 캔버스 충격파 링·외곽선 글로우 및 비차단 플로팅 배너(`SnakeStageBanner`, `IsHitTestVisible="False"`)로 클리어·그리드 확장 연출만 표시(전환 시 뱀 몸체·전방 6칸 안전 활주로 확보 + 새 장애물 900ms 반투명 홀로그램 예고), ② 고정 4:3 뷰포트(`720×540`) 내에서 난이도에 따라 8단계 정확한 4:3 동적 그리드(`20×15 → 24×18 → 28×21 → 32×24 → 36×27 → 40×30 → 44×33 → 48×36`)로 실시간 확장(뱀 세그먼트 중앙 오프셋 이동으로 인접성 100% 보존 + HUD 격자 배지 `BadgeSnakeGrid` 표시), ③ 속도(`145ms → 105ms@20 → 75ms@75 → 32ms@1000`, 서브프레임 누적기 `m_snakeStepAccumMs`) 및 장애물(Stage 2 즉시 등장 · 최대 ~26%, 전 1,000스테이지 연결성 100%·막다른 길 0 검증)을 급진적으로 상승시키고 5개 언어 현지화 및 `Test 43` 갱신, **329/329 PASS** | — |
| **v2.19.0** | **정식 릴리스 (`release` 채널) — 2단 폰트 선택기 목록(심볼 폰트 판독 + 긴 이름 자동 스크롤 마키 + 툴팁 유지) · `일반` 탭 `언어 및 테마` 개명 & 500스테이지 `스네이크` 게임(서브픽셀 → 새옷 렌더링 그래픽 진화 · 정렬 가능한 Top 10 최고 기록 · 숨겨진 탭 · 4:3 고정 비율 · 일시정지 · 단일 생명)** — ① 모든 폰트 자동완성 목록(`FontSuggestionItemTemplate`)을 2단 레이아웃으로 개편해 상단에는 기존 폰트 패밀리 실시간 미리보기를 유지하고 하단에는 가독성 좋은 UI 폰트(`Segoe UI`)로 전체 폰트 이름을 표시(심볼 폰트 `□□□`도 즉시 판별 가능), 드롭다운 폭을 초과하는 긴 폰트 이름은 좌→우로 부드럽게 자동 스크롤되며(`m_fontMarqueeTimer`, 드롭다운 닫힘 시 0% CPU 자동 정지, 기존 전체 이름 툴팁 유지), ② `일반` 탭 `언어 · 테마 · 자체 렌더링` 헤더를 **`언어 및 테마`**(`gui.sec.appearance`, 5개 언어)로 개명하고 바로 아래에 **`스네이크 최고 기록`** 카드(`CardGenSnakeScores`)를 추가해 최대 10개의 최고 기록(`획득한 점수`·`도달한 스테이지 수`·`기록 날짜` 열 클릭 오름/내림차순 정렬)과 타이틀 옆 **`도전`** 버튼을 제공, ③ `도전` 클릭 시 `일반` 탭 바로 위에 숨겨진 **`스네이크`** 탭(`NavItemSnake`)이 게임 종료 또는 설정 창 닫힘 전까지만 표시되며, 공평한 플레이를 위한 **4:3 고정 비율(`24×18` 격자 · `720×540` `Viewbox Uniform`)**·**단일 생명(1 Life)**·**일시정지(`Space`/`P`/탭 전환·창 비활성 자동 일시정지)**·**500개 점진 난이도 스테이지**(전 500스테이지 BFS 연결성·막다른 길 0·스폰 구역 안전 검증)를 제공하고, 스테이지 1의 서브픽셀 ClearType LCD 그래픽(RGB 인광 스트라이프·적/청 프린지)에서 스테이지 500의 새옷 macOS 부드러운 SDF 안티앨리어싱 렌더링 스타일로 점진적으로 변모하는 실시간 BGRA 렌더러(`src/common/saeot_snake_game.h/.cpp`, `saeot_updater` 링크로 훅 DLL `.tls 0 [0]` 불변식 100% 유지)를 구현, 신규 `Test 43` 포함 **329/329 PASS** | — |
| **v2.18.2** | **정식 릴리스 (`release` 채널) — 설정 창 메뉴 접힘 상태·창 위치·창 크기·최대화 상태 자동 기억/복원 및 디스플레이 설정 변경 시 안전 보정** — ① `src/common/saeot_window_placement.h` 및 `saeot_config.h/.cpp`(`SettingsWinNavPaneOpen`·`SettingsWinHasGeometry`·`SettingsWinX`/`Y`/`W`/`H`/`Dpi`/`Maximized`)에 설정 창 상태 영속화·복원 엔진을 구현해 재실행(및 트레이 숨김 후 재열기) 시 메뉴 접힘 상태, 음수 좌표를 포함한 멀티 모니터 창 위치, 창 크기, 최대화 상태를 그대로 복원(디바운스 400ms 저장 + 닫기/숨김/종료 시 즉시 플러시, 최소화 중 오좌표 저장 방지, 크로스 모니터 DPI 이동 보정 및 `NavigationView` 초기 자동 펼침 덮어쓰기 차단), ② 모니터 분리·배치 변경·해상도 축소·배율(DPI) 변경·타이틀바 화면 이탈 등 디스플레이 설정 변경으로 기존 위치/크기 복원이 원활하지 않은 상황에서도 **메뉴 접힘 상태(`navPaneOpen`)는 반드시 복원**하면서 창 위치와 크기는 현재 모니터 작업 영역 안에 무리 없이 표시되도록 자동 보정(DPI 비례 리스케일·안전 중앙 배치·숨김 상태 재열기 시 실시간 디스플레이 재검증), 신규 `Test 42` 포함 **324/324 PASS** | — |
| **v2.18.1** | **정식 릴리스 (`release` 채널) — `v2.18.1-beta.1`~`beta.2` 통합: `NVIDIA App` / CEF 기동 행잉 및 비주입 행 근본 해결 · `Live Windows UI Component Preview` 호버 스크롤 떨림 제거 · 서브 탭 색상 구분 바 제거 · 설정/설치 창 전체 Windows 시스템 색상 단일 계열 강조 팔레트 통일** — ① `dllmain.cpp` 지연 훅 AB-BA 로더락 교착 제거(`g_lazyHookMutex` 선해제 + `WaitForLoaderLockDrain` + `safeFontOnly` `LdrRegisterDllNotification` 단일 경로), `IsCigChromiumBrowserContext()`로 CEF(`libcef.dll` + `chrome_elf.dll`) 오분류 차단(Chrome/Edge/WebView2 100% 보존), 일반화 `libcef.dll` 동반 감지(`HasCefRuntimeSiblingFile`) 및 헤드리스 NVIDIA 데몬 8종 제외 동기화, `EvaluateGpuOverlayCefStartupSettled()`(메인/렌더러 `≥ 1500ms`)·지연 백오프 스냅샷 스톰 차단, `ShouldRunPassiveUiaNonEditProbe()` 크로스프로세스 UIA RPC 차단 및 `saeot_svc.exe` `SaeotSvcShutdownWatcher` 전용 스레드 분리로 `NVIDIA App` 및 CEF 앱 행잉 근본 해결, ② `Live Windows UI Component Preview` 호버 설명 배지를 고정 높이(`Height="30"`) 단일 행 상태 슬롯(`GridWinUiPreviewStatusBar`)과 `Opacity` 전환으로 분리해 호버 중 스크롤바 떨림 0px 달성, ③ 전 4개 메뉴 14개 서브 탭 상단 색상 구분 바(`AccentTab*`) 전면 제거, ④ 설정 창·설치 창(`MainWindow`·`SetupWindow`·`App.xaml`) 모든 강조 색상·배지·토글·접힌 내비게이션 `InfoBadge`·성능 모니터 6종 차트를 Windows 시스템 강조 색상(`anchorH`) 단일 계열로 통일하고 명도·밝기·하이라이트 계층으로 구분(전 360° WCAG `≥ 7.0:1` · 토글 `≥ 4.2:1`), PE 불변식 통과 & **319/319 PASS** | — |
| **v2.18.1-beta.2** | **`NVIDIA App` / CEF 비주입 상태 행잉 근본 차단 보강 · `Live Windows UI Component Preview` 호버 스크롤바 떨림 제거 · 서브 탭 색상 구분 바 제거 및 Windows 시스템 색상 단일 계열 강조 팔레트 개편 (`beta` 채널)** — ① 실제 `NVIDIA App` 비주입(`saeot=False`) 기동 행 로그 분석을 바탕으로 5중 방어선 보강: 일반화 `libcef.dll` 동반 실행파일 감지(`HasCefRuntimeSiblingFile`) 및 `CefViewWing`/`wallpaper64` 추가, 헤드리스 NVIDIA 데몬 4종(`nvsphelper64`·`nvsmartmaxapp`·`nvsmartmaxapp64`·`nvosc`) 제외 동기화, 렌더러 안정화 대기 `1500ms` 상향, `ShouldRunPassiveUiaNonEditProbe()`로 GPU/CEF 앱 대상 크로스프로세스 수동 UIA `GetFocusedElement()` RPC 원천 차단, `saeot_svc.exe` `SaeotSvcShutdownWatcher` 전용 비차단 스레드 분리(`HWND_BROADCAST` 스톨 제거), 지연 백오프 중 불필요한 형제 모듈 스냅샷 스톰 차단 및 `safeFontOnly` 창 리프레시 경량화(`RDW_INVALIDATE \| RDW_ALLCHILDREN`), ② `Live Windows UI Component Preview`의 호버 설명 배지를 고정 높이(`Height="30"`) 단일 행 상태 슬롯(`GridWinUiPreviewStatusBar`)과 `Opacity` 전환으로 분리해 호버 문구 길이에 따른 재줄바꿈 및 스크롤바 떨림을 0px로 제거, ③ 전 4개 메뉴 14개 서브 탭의 상단 색상 구분 바(`AccentTab*`) 전면 제거, ④ 설정 창·설치 창(`MainWindow`·`SetupWindow`·`App.xaml`)의 모든 강조 색상·배지·토글·접힌 내비게이션 `InfoBadge`·성능 모니터 6종 차트를 Windows 시스템 강조 색상(`anchorH`) 단일 계열로 통일하고 명도·밝기·하이라이트 계층으로 구분(전 360° WCAG `≥ 7.0:1` · 토글 `≥ 4.2:1`), PE 불변식 통과 & **320/320 PASS** | — |
| **v2.18.1-beta.1** | **`NVIDIA App` 기동 행잉 근본 해결 · CEF/GPU 컴패니언 앱 안전 부착 및 지연 훅 로더락 교착 제거 (`beta` 채널)** — ① `dllmain.cpp` `TryInstallLazyModuleHooks()`가 `g_lazyHookMutex`를 점유한 채 `WaitForLoaderLockDrain()` 없이 `MH_ApplyQueued()`(`SuspendThread`)를 호출하던 AB-BA 데드락을 수정(뮤텍스 선해제 후 `WaitForLoaderLockDrain()` → `MH_ApplyQueued()`, `InLazyModuleHook` RAII 보호)하고, `safeFontOnly` 앱(19개 CEF 플러그인 동시 로드 `NVIDIA App` 등)에서 인라인 `LoadLibraryExW` 훅을 제외해 공식 `LdrRegisterDllNotification` 경로만 사용(기존 일반 앱 무회귀), ② `saeot_process_probe.cpp`에 `IsCigChromiumBrowserContext()`를 도입해 `libcef.dll`이 정적 임포트하는 `chrome_elf.dll` 때문에 `NVIDIA App`·`CefViewWing` 등 CEF 앱이 CIG Chromium 브라우저로 오분류되어 `IDWriteLocalFontFileLoader` 경로가 리다이렉트되던 버그를 차단(Chrome·Edge·Brave·Vivaldi·Opera·Whale·WebView2는 GPU 오버레이 활성 환경 포함 100% 보존), ③ `process_hook.cpp`·`injector.cpp`에서 GPU/CEF UI 앱의 Pre-Entry Early APC 및 `t=5ms` 조기 원격 주입을 제거하고 `EvaluateGpuOverlayCefStartupSettled()`(메인 `≥ 1500ms` + 가시 창 `WM_NULL` 응답 확인, `--type=renderer` `≥ 450ms` `LowerToken()` 이후)로 안정 부착, ④ 헤드리스 NVIDIA App 보조 실행파일 4종(`darkmodecheck.exe`·`oawrapper.exe`·`nvappmcpserver.exe`·`nvidia app permission.exe`)을 `kHeadlessGpuDaemons`에 추가, PE 불변식 통과 & 신규 `Test 41` 포함 **316/316 PASS** | — |
| **v2.18.0** | **정식 릴리스 (`release` 채널) — 2027년 저작권(`Copyright © 2026-2027 sky923`) 문서·공식 사이트·CLI·설정 창·바이너리 전면 반영 + `v2.17.4-beta.1` 정식 통합(실제 Windows 11 테마 반영·비율 고정·클릭 포커스 `윈도우 UI 컴포넌트 미리보기`)** — ① `src/common/saeot_version.h`·`saeot_shared.h`에 단일 원본 저작권 매크로(`SAEOT_COPYRIGHT_A`/`W`/`DISP_W`/`SAEOT_RC_COPYRIGHT_STR`)를 도입하고 전 6종 Win32 바이너리 리소스(`.rc`) 및 `Saeot Symbols` 폰트 `name` 테이블에 `Copyright (c) 2026-2027 sky923 (saeot)` 반영, ② CLI(`saeot_cli.exe` 기본 배너·`status`·신규 `version`/`--version`/`-v`), 설정 창 `일반` 탭 `개발자 · 개발 정보` 카드 전용 저작권 행·클립보드 복사·하단 푸터 및 설치/제거 마법사 푸터(5개 언어 `ko`/`en`/`ja`/`zh-cn`/`zh-tw` + `lang/*.lang`), ③ 문서(`LICENSE`·`THIRD_PARTY_LICENSES.txt`·5개 언어 `README*.md`·`FAQ.md`·`SECURITY.md`·`docs/*.md`·`lang/README.md`) 및 공식 `.io` 사이트(`docs-site/*.html`·5개 언어 `app.js`/`i18n-*.js` 푸터·라이선스·`v2.18.0` 배지) 전면 최신화, ④ `v2.17.4-beta.1`의 실제 Windows 11 배경/Mica/DWM 테마 연동·울트라와이드 비율 고정(`MaxWidth="880"`)·7개 영역 호버/클릭 포커스 미리보기 정식 통합, 신규 `Test 40` 포함 **312/312 PASS** | — |
| **v2.17.4-beta.1** | **`윈도우 UI 컴포넌트 미리보기` 실제 Windows 11 테마 반영 · 비율 유지(4K/울트라와이드 대응) · 클릭하여 설정 카드 바로 이동/포커스 구현 (`beta` 채널)** — ① 미리보기 데스크톱과 창 크롬을 기존 하드코딩 네이비/에메랄드 대신 **실제 사용자의 Windows 11 테마**에 연동(`SPI_GETDESKWALLPAPER`/`TranscodedWallpaper` 실제 바탕 화면 이미지·단색 배경 `Control Panel\Colors\Background`·시스템 강조색 기반 Windows 11 Bloom 폴백, 다크/라이트 Mica 창 표면, `DWM\ColorPrevalence` 제목 표시줄/창 테두리 강조색 및 자동 대비 글자색, Windows 11 강조색 버튼·토글·슬라이더·메뉴 선택 바·작업 표시줄·실시간 시계), ② `MockDesktopStage` + `MockDesktopSurface` `MaxWidth="880"` 중앙 정렬 모니터 프레임(`MinHeight="380"`, 내부 `0.92*`/`1.08*` 및 아이콘 열 `148dp` 비율 고정, 좁은 창 `< 680dp` 세로 적층 유지)으로 2K/4K/울트라와이드 창에서도 찌그러지거나 길게 늘어지지 않도록 비율 보호, ③ 미리보기 안의 설정 가능한 7개 Windows UI 영역(`바탕 화면 아이콘`·`제목 표시줄`·`메뉴 표시줄/팝업`·`도구 창`·`시스템 기본 UI`·`메시지 박스`·`상태 표시줄/툴팁`) 모두에 호버 강조 테두리·실시간 안내 배지·툴팁 및 **클릭 시 해당 설정 카드로 부드러운 스크롤·입력창 포커스·2px 강조 펄스(1.5초) + 하단 카드 포커스 시 역방향 미리보기 하이라이트**를 구현(5개 언어 현지화, 신규 `Test 39` 포함 **308/308 PASS**) | — |
| **v2.17.3** | **정식 릴리스 (`release` 채널) — 설정 창 시스템 컬러 기반 보색 계열 저자극(OKLab/OKLCH) 조화 포인트 팔레트 적용 + `v2.17.3-beta.1` 통합(크로미움 파일/폴더 선택 대화상자 새옷 렌더링 · `폰트 교체` UI `gasp` 미지원 폰트 경고)** — ① `src/common/saeot_theme_palette.h`에 지각 균일 **OKLab/OKLCH** 기반 동적 테마 팔레트 엔진(`ComputeHarmonizedThemePalette`)을 구현해 Windows 시스템 강조 색상이 바뀔 때마다 설정 창의 모든 상태 강조 포인트(활성 토글 트랙·`SaeotBrandBrush`·상태 배너·우선순위 알약·`*` 배지·오류/경고/안내 카드·댓글 배지·성능 모니터 6종 차트 및 범례)를 실시간 조화 재계산: 일반 UI 표면·카드·테두리·`Slate`·안내(`Info`) 계열은 시스템 컬러 영역 내에 머물도록 미세 틴트/유사색으로 유지하고, 핵심 활성 강조(`Active`)는 시스템 색상의 분할 보색 계열에서 저채도(눈이 편안한 `C ≤ 0.125`, 네온 눈부심 제거)로 산출하며, 모든 배지·카드 배경과 테두리를 OKLab 직선 보간으로 시스템 표면에 녹여 WCAG AAA 텍스트 대비(`≥ 7.0:1`)와 흰색 체크마크 대비(`≥ 4.0:1`)를 전 360° 시스템 색상·다크/라이트 모드에서 보장(`ThemeDictionaries` 실시간 동기화 포함), ② 크로미움 계열(Chrome·Edge·Brave·Vivaldi·Opera·Whale) 파일/폴더 선택 대화상자(`chrome.mojom.UtilWin` · `ShellHandler`) 훅 허용 및 헤드리스 유틸리티 100% 스킵 유지, ③ `폰트 교체` 3개 탭에 OpenType `gasp` 미지원·UI 크기 그레이스케일 비활성 TrueType 폰트 경고(5개 언어) 추가, 신규 `Test 37`·`Test 38` 포함 **305/305 PASS** | — |
| **v2.17.3-beta.1** | **크로미움 계열 파일/폴더 선택 대화상자(`chrome.mojom.UtilWin` · `ShellHandler`) 새옷 렌더링 적용 & `폰트 교체` UI `gasp` 미지원 폰트 경고 추가 (`beta` 채널)** — ① 크로미움(Chrome·Edge·Brave·Vivaldi·Opera·Whale)이 Windows 공용 파일/폴더 선택 대화상자(`IFileOpenDialog`/`IFileSaveDialog`)를 띄울 때 실행하는 비샌드박스 유틸리티 프로세스(`--type=utility --utility-sub-type=chrome.mojom.UtilWin` 및 `chrome.mojom.ShellHandler`)가 기존 `--type=utility` 일괄 제외 규칙에 걸려 조기 APC(`process_hook.cpp`)·서비스 주입기(`injector.cpp`)·DLL 진입 게이트(`dllmain.cpp`) 3중으로 새옷 렌더링이 빠지던 문제를 근본 해결(`IsInteractiveUiChromiumUtilityCommandLine` / `IsCurrentProcessInteractiveUiChromiumUtility` 신설, 네트워크·스토리지·오디오 등 헤드리스 유틸리티 100% 스킵 유지, `UtilWin` 내부에서 Skia/CIG/PUA 스캔 및 `CreateProcess` 훅 제외로 순수 Win32/DirectUI FreeType 파이프라인 적용), ② `saeot_font_sub.h/.cpp`에 OpenType `gasp` 테이블 검사기(`EvaluateGaspTableForUiGdiStandard` · `GetInstalledFontGdiStandardGaspSupport`, OTF/CFF 예외 및 미설치 `Arial` 폴백 차단 + 캐시)를 추가하고, `폰트 교체` 3개 탭(`폰트군 별 대체 규칙` · `윈도우 UI 시스템 폰트 교체` · `공통 스타일 대표 폰트 교체`)에서 `gasp` 테이블이 없거나 UI 크기(9–17px) GDI 그레이스케일(`GASP_DOGRAY`)이 꺼진 TrueType 폰트 선택 시 비훅/예외/샌드박스 GDI 창에서의 1비트 깨짐 가능성을 5개 언어(`ko`/`en`/`ja`/`zh-cn`/`zh-tw`) 호박색 경고로 안내, 신규 `Test 37` 포함 **301/301 PASS** | — |
| **v2.17.2** | **정식 릴리스 (`release` 채널) — `v2.17.2-beta.1`~`beta.3` 전 기능 통합: Windows Terminal PowerShell 이모지 커서·잔상·원자적 편집 완전 해결, 클래식 `conhost.exe` + PowerShell NFD 붙여넣기·Backspace 보정, 폰트 교체 글로벌 `주요 문자 영역` 및 자기 참조 규칙 문자 영역 대체 기반 무한 순환 해소, 사이드바 접기/펼치기 즉시 반응** — ① Windows Terminal(`wt.exe`) PowerShell(`pwsh` 7 · Windows PowerShell 5.1)에서 서로게이트 쌍(`😀`·`🔥`)·BMP `Emoji_Presentation=Yes` 69자(`✨`·`✅`·`⭐`·`⚡`·`☕` 등)·VS16(`❤️`)·피부톤(`👍🏽`)·국기(`🇰🇷`·`🏴󠁧󠁢󠁥󠁮󠁧󠁿`)·ZWJ(`👨‍👩‍👧‍👦`)·키캡(`1️⃣`)·다중 행 줄바꿈·NFD 혼용의 커서 이탈(0셀)·잔상(`FillConsoleOutputCharacterW`)·단독 서로게이트(`U+FFFD`) 쪼개짐을 UTS #51/UAX #29 통합 그래핌 엔진(`saeot_psreadline_compat.h`)과 ConPTY 원시 입력 원자 편집 훅(`ReadConsoleInputW`/`PeekConsoleInputW`/`GetNumberOfConsoleInputEvents`, 선택 영역 보호·0ms 연타 버스트 대응)으로 완전 해결, ② 클래식 `conhost.exe`(`ConsoleWindowClass`) + PowerShell(`pwsh` 7 · Windows PowerShell 5.1 비-LVB 패킹 `ReadConsoleOutputW`)의 NFD 연속 붙여넣기 캐럿 중간 이탈 및 Backspace 오삭제를 ConPTY 클래스명 게이트(`IsConPtyPseudoConsoleWindowClass`) 및 `IsConsoleRowPackedWide` 패킹 행 감지로 근본 수정, ③ `WindowsTerminal.exe` `FILE_FLAG_OVERLAPPED` ConPTY 파이프 정규화 및 `PSReadLine` 희미한 인라인 예측 텍스트 제외로 첫 NFD 붙여넣기 Backspace 캐럿 이탈 해결, ④ 폰트 교체 글로벌 `주요 문자 영역` 관리·`+ 문자 영역 지원 추가`(15영역)·자기 참조 규칙의 다른 문자 영역 대체 기반 무한 순환 해소(`RegionFallbackSource` 경고 포함)·5개 언어 현지화, ⑤ `NavigationView` `PaneOpening`/`PaneClosing`/`IsPaneOpenProperty` 즉시 구독으로 사이드바 접기/펼치기 시 하단 상태/토글/버전과 내부 반응형 레이아웃 즉시 갱신, 신규 `Test 35`·`Test 36` 포함 **298/298 PASS** | — |
| **v2.17.2-beta.3** | **Windows Terminal(`wt.exe`) PowerShell(`pwsh` 7 · Windows PowerShell 5.1) 이모지 입력·커서 위치·잔상 제거 및 원자적 Backspace/Delete/화살표 편집 근본 해결 (`beta` 채널)** — ① `src/common/saeot_psreadline_compat.h`에 Unicode 16.0 BMP `Emoji_Presentation=Yes` 테이블(`✨`·`✅`·`❌`·`⭐`·`⚡`·`☕` 등 69자, `PSReadLine 2.4.5`가 1셀로 과소 산정하는 문제 대응)·UTS #51/UAX #29 통합 그래핌 클러스터 엔진(`BuildPsrlGraphemeSpans`·`ComputePsReadLineGraphemeEndCoords`·`RemapPsReadLineGraphemeCursorCoord`·`MapRealCoordToPsrlUtf16Index`) 및 Windows 11 `PSReadLine 2.0.0` 하위 서로게이트 0셀 패리티(`ComputePsReadLine200BuggyCellWidth`)를 구현해 서로게이트 쌍(`😀`·`🔥`)·BMP 이모지(`✨`·`✅`)·VS16(`❤️`·`☀️`)·피부톤(`👍🏽`)·국기(`🇰🇷`·`🏴󠁧󠁢󠁥󠁮󠁧󠁿`)·ZWJ 가족/복합 이모지(`👨‍👩‍👧‍👦`·`❤️‍🔥`)·키캡(`1️⃣`)·다중 행 줄바꿈(과다/과소 산정 양방향)·NFD 혼용 전 조합에서 커서 이탈 0셀 달성, ② `src/hook/psreadline_hook.cpp`에 ConPTY(`PseudoConsoleWindow`)·비-`ENABLE_LINE_INPUT`(PSReadLine 원시 키 모드) 한정 `ReadConsoleInputW`/`PeekConsoleInputW`/`GetNumberOfConsoleInputEvents` 훅과 태그 기반 버스트 큐(`QueuedConsoleInput`·`PrependSynthEventsLocked`·`shadowHasSelection` 선택 영역 보호)를 추가해 Backspace/Delete/Left/Right 1회 입력 시 복합 이모지 전체를 단일 렌더 패스에서 원자적으로 삭제·이동(`U+FFFD` 단독 서로게이트 쪼개짐 원천 차단, 연타/길게 누르기 0ms 버스트 대응, NFD 자모 단위 Backspace·클래식 `conhost.exe` 100% 무회귀 유지), ③ `Hook_SetConsoleCursorInfo(TRUE)`에 잔상 정리(`FillConsoleOutputCharacterW`/`FillConsoleOutputAttribute`)를 추가해 `✨` 등 과소 산정 이모지의 `Esc`/Backspace 잔상 및 입력 중 일시 `U+FFFD` 잔여 셀 완전 제거, 신규 `Test 36` 추가 | — |
| **v2.17.2-beta.2** | **클래식 `conhost.exe` + PowerShell(`pwsh` 7 · Windows PowerShell 5.1) NFD 연속 붙여넣기 캐럿 중간 이탈 및 Backspace 오삭제 근본 해결 (`beta` 채널)** — ① `psreadline_hook.cpp`의 ConPTY 전용 NFD 커서 축소(`IsPsrlNfdRemapActive`)를 `GetConsoleWindow()` 클래스명이 `"PseudoConsoleWindow"`인 ConPTY/Windows Terminal 호스트(`IsConPtyPseudoConsoleWindowClass`)로 엄격히 한정해, 이미 `ConhostLayoutTracker`가 시각 압축·캐럿 리매핑을 수행하는 클래식 `conhost.exe`(`"ConsoleWindowClass"`)에서 이중 축소로 캐럿이 문자열 한중간에 꽂히고 Backspace가 엉뚱한 음절을 지우던 문제를 근본 해결, ② Windows PowerShell 5.1(`PSReadLine 2.0.0`)이 `conhost.exe`에서 비-LVB 패킹 형식(`COMMON_LVB_LEADING_BYTE` 없이 2셀 전각/초성 자모를 1개 `CHAR_INFO`에 담고 행 끝을 `L'\0'`로 패딩)으로 `ReadConsoleOutputW`를 반환할 때 `RemapPsReadLine200CursorCoord`가 전각 한글·초성 자모를 1셀 오판해 커서를 좌측으로 당기던 버그를 `IsConsoleRowPackedWide` 패킹 행 감지 및 단일·다중 행 대응으로 완전 해결(한글 NFD/NFC 및 `` 혼용 포함 전 조합 오차 0셀, `conhost` + `pwsh`/`powershell`/`cmd`·`Ctrl+V`·ConPTY 실증 검증 및 `Test 35` 회귀 테스트 보강) | — |
| **v2.17.2-beta.1** | **폰트 교체 글로벌 `주요 문자 영역` 및 `+ 문자 영역 지원 추가`, 자기 참조 규칙 문자 영역 대체 기반 무한 순환 해소, `wt.exe` PowerShell 첫 NFD 붙여넣기 Backspace 캐럿 이탈 수정 & 사이드바 접기/펼치기 즉시 반응 (`beta` 채널)** — ① `대체 대상 폰트`의 `원본 폰트군에 없는 영역은 시스템 기본 폰트로 렌더링` 체크박스를 해제하면 글로벌 `주요 문자 영역` 관리 모드로 전환되어 원본 폰트군이 지원하는 주요 문자 영역 항목이 기본 표시되고, `+ 문자 영역 지원 추가` 버튼(15개 글로벌 문자 영역 메뉴, 체크 상태에서도 지원)으로 원본 폰트군에 없는 다른 주요 문자 영역을 추가·제거할 수 있도록 개편, ② 원본 폰트군과 같은 폰트가 대체 대상 폰트로 지정된 경우(예: `NanumMyeongjo → NanumMyeongjo`) 다른 폰트의 `주요 문자 영역` 대체가 하나라도 설정되면 해당 문자 영역만 대체 폰트로 렌더링하고 나머지는 원본 폰트를 유지해 무한 순환을 해소(GDI·Uniscribe·DirectWrite `MapCharacters`/`TextLayout`·FreeType 타이틀바 전 계층 반영); 유효한 다른 문자 영역 대체가 하나도 없을 때만 `SelfCycle` 경고·자동 차단하며, 직접 추가한 문자 영역을 포함해 원본 폰트군과 같은 폰트를 문자 영역 대체로 지정하면 `RegionFallbackSource` 무한 순환 경고·자동 차단 추가, ③ `WindowsTerminal.exe`(`TerminalConnection.dll`)의 `FILE_FLAG_OVERLAPPED` ConPTY 파이프 쓰기(`lpOverlapped != nullptr`)를 `Hook_WtWriteFile`에서 안전 정규화하고, `PSReadLine` 2.4.5가 히스토리 일치 첫 붙여넣기 NFD 문자열을 Backspace로 지울 때 붙이는 희미한 이탤릭 인라인 예측 텍스트(`<ESC>[97m<ESC>[2m<ESC>[3m...`)를 ANSI 파서에서 제외(`38;2;r;g;b` 보존 + 비예측 시 이중 축소 방지)해 첫 붙여넣기 문자열 Backspace 캐럿 이탈을 근본 해결, ④ `NavigationView`의 `PaneOpening`·`PaneClosing`·`IsPaneOpenProperty` 즉시 구독 및 전환 중 중간 폭 바운스 차단으로 사이드바 접기/펼치기 시 하단 관리자 방패·활성화 토글·버전 라벨과 내부 반응형 레이아웃이 한 박자 지연 없이 즉시 갱신, 5개 언어 현지화 & 신규 `Test 35` 추가 | — |
| **v2.17.1** | **Windows Terminal(PowerShell·Git Bash) NFD 캐럿·편집 보정, 단독 Git Bash(`mintty`) 입력 불능 해결, 접힌 사이드바 레이아웃·`*` 배지 원 제거, NFD 미세 점선·표식 미리보기 제거 & 무권한(Medium-IL) 자동화 테스트 정비 (`release` 채널)** — ① `WindowsTerminal.exe`에 ConPTY 입력 파이프(`kernelbase!WriteFile`, `FILE_TYPE_PIPE`) NFD→NFC 정규화(`src/common/saeot_wt_nfd.h` · `Hook_WtWriteFile`, Raw UTF-8·브래킷 붙여넣기 `\x1B[200~...\x1B[201~`·Win32 Input Mode `\x1B[0;0;uc;kd;0;1_` 지원)와 대화형 `pwsh.exe`/`powershell.exe` 콘솔 전용 모드 PSReadLine NFD 커서 리매핑(`RemapPsReadLineNfdCursorCoord`)을 구현해 Windows Terminal PowerShell 캐럿 이탈 및 Git Bash NFD 입력·편집 깨짐을 근본 해결, ② `git-bash.exe` 런처 제외 + `mintty.exe` 기동 안정화(1500ms+가시 창) 대기 및 경량 Cygwin/MSYS2 훅 모드로 단독 Git Bash 실행 시 `/dev/ptyX` `-icanon -echo` 고착(문자열 입력 불능)을 완전 해결, ③ 접힌 `NavigationView` 하단 상태·버전 푸터를 무여백 커스텀 템플릿 `NavigationViewItem`(`NavItemVersionFooter`) + `30×17` 콤팩트 토글 + `StretchDirection="DownOnly"` `Viewbox`로 정비해 우측 밀림·토글 잘림·`v2...` 말줄임 해소, ④ 폰트 교체 탭·공통 스타일·윈도우 UI·사용자 규칙 카드의 모든 `*` 배지에서 원을 제거하고 `XamlReader::Load` 기반 동일 6갈래 `*`로 통일, ⑤ `NFD 문자열 미세 점선 보기` 및 `NFD 표식 미리보기`를 훅·IPC(912B ABI 보존)·설정·CLI(`nfd-render nfc\|off`)·UI·5개 언어·문서에서 완전 제거(기본값 평범한 `NFD → NFC` 표시, 쌍방 NFC↔NFD 편집 테스트·클립보드 감지 유지), ⑥ Test 7/8 일반 권한 호환 개선 및 Test 23 고정폭 심볼 폴백 스케일링 버그 수정(`dwrite_hook.cpp` `ComputeMonospaceDWriteFallbackScale`), PE 감사 통과(`.tls 0 [0]`, 핵심 OS DLL 5개), 신규 `Test 34` 포함 비관리자 Medium-IL **288/288 PASS** | — |
| **v2.17.0** | **Direct2D 1.2/1.4 (`wt.exe` 등) `0xC0000002` 크래시 근본 해결 · 편집 가능한 다국어 `실시간 미리보기` · 앱별 자체 안티앨리어싱(Grayscale) 자동 감지/전환 · 전면 UI/UX 개편 & 공식 스크린샷 최신화 (`release` 채널)** — ① `d2d_gdiplus_hook.cpp`의 `ID2D1Device2::CreateDeviceContext`(14→**12**, `GetDxgiDevice` 오염 제거) 및 `ID2D1Device4::CreateDeviceContext`(18→**16**, `GetMaximumColorGlyphCacheMemory` 오염 제거) COM vtable 슬롯을 교정하고 `IsAddressInD2DModule` 모듈 범위 가드 및 `dwrite_hook.cpp` `wantObserve` WARP 게이팅을 추가해 `WindowsTerminal.exe`(`wt.exe`) 등 Direct2D 1.2/1.4 앱 실행 불가를 완전 해결(신규 `Test 32` 라이브 프로세스 회귀 검증), ② `폰트 렌더링` 탭에 **`앱별 자체 안티앨리어싱 설정 (Grayscale 전환)`** 카드(`src/common/saeot_app_aa.h/.cpp`)를 신설해 JetBrains IDE(`ui.lnf.xml` `IDE_AA_TYPE`/`EDITOR_AA_TYPE`=`Greyscale`)·Android Studio·Windows Terminal(`settings.json` `antialiasingMode`=`grayscale`)·Sublime Text(`font_options` `gray_antialias`)·Firefox/Thunderbird(`user.js` `cleartype_level=0`)·PuTTY(`FontQuality=1`)의 설치 현황·현재 모드를 감지하고 개별/일괄 Grayscale 전환 및 기본값 복원 지원(신규 `Test 33`), ③ `실시간 FreeType 미리보기`→**`실시간 미리보기`** 개명 및 폰트/크기/B·I·U·S 속성 변경·직접 편집·`기본 텍스트로 복원`·다국어(한국어·영어·중국어·일본어·RTL 연결형 아랍어) 지원, ④ 타이틀바 관리자 방패 및 활성화 토글을 `일반` 메뉴 아래 통합 상태·버전 그룹으로 이동(무스크롤바 보장), `렌더링·미리보기`→`폰트 렌더링`·`렌더링 프로파일`·`미세 조정`(항상 기본 접힘), 전 6개 페이지 타이틀 양식 통일, 전체 카드 접기 기능 추가, 새옷 활성화 배너를 `진단·로그`로 이동, `진단·로그` 6탭 확장(로그·성능·EBDT·언힌티드·심볼 폰트·기타 캐시), `공통 스타일`·`윈도우 UI` 모두 1/2/3열 지원, 재시작 각주 `⊛`→`*`, NFD 점선 세부 옵션·`감지된 키보드`·CapsLock 부가 문구·장황한 `saeot_diag.jsonl` 추적 로그 설명 제거, 5개 언어 현지화 및 `docs-site/assets/` 공식 스크린샷 20종 일괄 갱신, **290/290 PASS** | — |
| **v2.16.0** | **NFD 미세 점선 표식 전면 커스터마이즈 · 실시간 NFC↔NFD 쌍방 편집 테스트 · `conhost`(`cmd`/`pwsh`) NFD 간격/캐럿 수정 & macOS 2타 결합 부호(Dead-Key) 단축키 조합 · macOS 키 기호 통일 · `실험적` 배지 정리 (`release` 채널)** — ① Direct2D 1.0/1.1+(`DrawTextLayout`/`DrawGlyphRun` 및 후발 D3D11 WARP `EnsureD2DDeviceContextVtableHookedOnRenderThread`)·DirectWrite·GDI(`ETO_CLIPPED` 클램프)·GDI+ 전 계층에서 NFD 미세 점선이 누락 없이 표시되도록 수정하고, `렌더링` 탭에 **`NFD` 전용 섹션**(라인/박스 스타일, 가로/세로 방향, 높이/위치 0~100%, 픽셀 크기 1~4px, 알파 10~100%, 텍스트 알파 상속 토글, FreeType 100%/45% 실시간 미리보기 및 쌍방 NFC↔NFD 편집 테스트)을 추가(`SaeotSharedControl` 912B ABI), ② `conhost.exe`의 `cmd.exe`(조합 문자 간격 벌어짐) 및 `pwsh.exe`(캐럿 누적 이탈) NFD 문제를 한글·가나·유럽어 전 구간 해결, ③ `macOS 특수문자 단축키`에 공식 macOS US 5종 데드키(`` ` ``/`E`/`U`/`I`/`N`) 2타 조합 입력(`결합 안함` vs `결합 부호 입력 활성화`, 완성형 NFC 출력, `Space`/재입력/연쇄/`⌫`·`⎋` 취소/비결합 키 원자 리플레이/창 전환·타임아웃 해제)을 구현, ④ `macOS 키 입력 지원`에서 `실험적` 표기를 제거하고 `Google Docs 거부 문자 고해상도 투명 PNG 자동 붙여넣기`에 `실험적` 배지 부여 및 기본 비활성·접힘(활성화 시 펼침) 처리, ⑤ `macOS ⌥ 특수문자 단축키` 트리거 목록에서 `자동`을 제거하고 `⇪` 설명을 콤보박스 바로 하단에 배치하며 탭 전반을 macOS 키 기호(`⇪`/`⌥`/`⌃`/`⇧`/`⌫`/`⎋`)로 통일하고 하단 `저장 및 적용` 바에 Windows 키 대응 각주(5개 언어) 추가, **282/282 PASS** | [155. v2.16.0 ↓](#v2-16-0) |
| **v2.15.1** | **타이틀바 단독 브랜드 표기(`새옷`/`Saeot`) · 실행 아이콘 대문자화(`새옷 (Saeot)`) · 컨텐츠 뷰 스크롤 중첩 그림자 제거 · `새옷 설정·트레이 UI에도 적용` 렌더링 탭 이동 (`release` 채널)** — ① 한국어 UI 타이틀바는 `새옷` 단독 표기, 비한국어 UI(`en`/`ja`/`zh-cn`/`zh-tw` 등)는 첫 글자 대문자 `Saeot` 단독 표기로 정리(`MainWindow`·`SetupWindow`·5개 언어 `app.toast.brand`/`app.title*`), 프로그램 실행 바로가기 및 앱 정보는 `새옷 (Saeot)`으로 대문자 `S` 통일(업그레이드 시 NTFS 대소문자 갱신 포함), ② 컨텐츠 뷰(`PageViewportFrame`) 스크롤 시 기존 상단 그림자(`ViewportTopDepthShadow`) 위에 진한 2차 그림자(`ViewportTopScrollShadow`)가 중첩되거나 하단 그림자 불투명도가 급변하던 문제를 제거해 상·좌·하단 모두 단일 균일 14px 깊이 그림자로 정비, ③ `일반` 탭의 `새옷 설정·트레이 UI에도 적용`(`ToggleApplyToTray`) 토글과 각주를 `렌더링 · 미리보기` → `렌더링` 탭의 토글 스위치 카드(`GridFeatureToggles`)로 이동, **270/270 PASS** | [154. v2.15.1 ↓](#v2-15-1) |
| **v2.15.0** | **비영어권 NFD → NFC 투명 렌더링 · 미세 점선 밑줄 표시 · 클립보드 NFD 감지 및 변환 & 문서·공식 사이트 전면 최신화 (`release` 채널)** — ① 원본 텍스트·파일명을 수정하지 않고 DirectWrite(`MapCharacters`/`GetGlyphs`/`SaeotGlyphRunAnalysis`/`TryDrawBitmapGlyphRun_Impl`)·Uniscribe(`ScriptShape`/`ScriptShapeOpenType`)·GDI(`ExtTextOutW`/`GetTextExtent*`)·GDI+(`GdipDrawString`) 전 계층에서 한글 자모(U+1100..U+11FF)·일본어 가나 탁점/반탁점·베트남어·유럽어·그리스어·키릴 결합문자를 NFC 완성형으로 투명 렌더링(`src/common/saeot_nfd.h/.cpp`), ② 원본이 NFD인 글자 아래에만 글자색을 따르는 1px(`≥24px` 2px) 미세 점선 밑줄(`kNfdDotUnderlineAlpha=92`)을 표시해 순정 NFC와 자연스럽게 구분(기본값 `dotted` 활성, `nfc_only`/`off` 선택 가능), ③ `saeot_tray.exe` 클립보드 감시(`AddClipboardFormatListener`, `CF_HDROP` 파일 복사 엄격 제외, `GetClipboardSequenceNumber()` 자기 루프 차단)로 NFD 텍스트 복사 시 클릭 한 번 변환 알림(`notify` 기본 활성) 또는 즉시 자동 변환(`auto`)·트레이 메뉴 즉시 변환 지원, ④ 설정 창 `렌더링` 탭에 NFD 표시 방식·클립보드 감지 카드 및 실시간 NFD vs NFC 시각 비교 미리보기 추가, CLI(`nfd-render`/`nfd-clipboard`), 5개 언어 현지화(`ko`/`en`/`ja`/`zh-cn`/`zh-tw`), `v2.15.0` 설정 창 스크린샷 20종 신규 촬영 및 README·문서·공식 `.io` 사이트(5개 언어) 최신화, 신규 `Test 31` 포함 **269/269 PASS** | [153. v2.15.0 ↓](#v2-15-0) |
| **v2.14.2** | **`진단 · 로그` 상단 탭 통합 스크롤 & `폰트 교체` `*` 오버레이·간략 하단 각주 개편 (`release` 채널)** — ① `진단 · 로그`(`PageDiag`)를 외부 `ScrollViewer` + `DiagContainer` 구조로 전환하고 `성능` 탭 중첩 스크롤을 제거해 스크롤 시 상단 3개 탭(`로그`·`성능`·`EBDT 미러 캐시`)이 콘텐츠와 함께 자연스럽게 스크롤되도록 개선(`UpdateDiagEmbeddedPaneHeights`로 분할/목록 높이 동적 조정), ② `폰트 교체`(`PageFontSub`)에서 장황한 재부팅 안내 배너(`FontSubRestartNotice`·`BannerFontSubReboot`)·탭별 각주·저장 시 모달 대화상자를 제거하고 실제로 교체가 일어난 카드(규칙·윈도우 UI·공통 스타일) 및 탭 헤더에 6갈래 `*` 벡터 배지를 오버레이하며 하단 `저장 및 적용` 버튼 옆에 동일한 `*` 아이콘과 간략한 1줄 상태 각주(5개 언어)를 표시, **249/249 PASS** | [152. v2.14.2 ↓](#v2-14-2) |
| **v2.14.1** | **`일반` 탭의 중복 `오류 발생 시 Windows 시스템 알림 표시` 토글 제거 (`release` 채널)** — `일반` 탭(`CardGenAppearance`)에 중복 배치되어 있던 `ToggleGenErrorNotifications` 및 각주(`LblFootnoteGenErrorNotifications`)를 제거해 해당 옵션을 `진단 · 로그` → `로그` 탭으로 일원화하고 `Test 29` 계약을 갱신 | [151. v2.14.1 ↓](#v2-14-1) |
| **v2.14.0** | **설정 창 내비게이션·UI 대폭 간소화, 재시작 안내 표현 순화, 개발자 URL 클릭 열기 및 설정 창 열기 시 자동 업데이트 확인 (`release` 채널)** — ① 설정 창 타이틀바의 `시스템 리부트 필요` 알약(`BtnTitleRebootPill`)을 완전히 제거하고, 새옷 전반(GUI·트레이 알림·대화상자·배너·각주·CLI)의 `시스템 리부트 필요` 표현을 5개 언어(`ko`/`en`/`ja`/`zh-cn`/`zh-tw`) 모두 **시스템 재시작 권장** 표현으로 순화, ② `진단 · 오류 로그` 탭을 **`진단 · 로그`**로 개명하고 `성능` 서브 탭의 숫자 배지(`BadgeDiagPerfCount`)를 제거하며, 기존 독립 메뉴였던 **`EBDT 미러 캐시`**를 **`진단 · 로그`** 하위의 3번째 연결 서브 탭(`로그` · `성능` · `EBDT 미러 캐시`)으로 통합(`UiNavPage::EbdtMirrors` 단축 경로 자동 라우팅), ③ `일반 · 약관` 탭을 **`일반`**으로 개명하고 기존 `일반` 탭의 **`새옷 완전 끄기` 카드(`CardGenAbout`)**와 `업데이트` 탭의 **`공식 홈페이지` 카드(`CardUpdHomepage`)** 및 별도 `업데이트` 메뉴를 제거한 뒤 `업데이트` 컨텐츠(`UpdateHeroCard`·`CardUpdChannel`)를 `일반` 탭의 해당 위치로 통합(`UiNavPage::Updates` 단축 경로 자동 라우팅), ④ `개발자 · 개발 정보` 카드의 저자(`https://github.com/sky923`)·저장소(`https://github.com/sky923/saeot`)·웹사이트(`https://sky923.github.io/saeot/`) URL을 클릭 시 기본 브라우저로 즉시 열리는 `HyperlinkButton` 링크로 개선, ⑤ 설정 창이 열릴 때 비차단 백그라운드 업데이트 확인을 자동 실행하고 새 업데이트가 존재하면 **`일반` 탭**에 배지(`BadgeNavGeneralUpdate`·`NavGeneralUpdateBadge`·툴팁)를 실시간 표시, 신규 `Test 30` 포함 **249/249 PASS** | [150. v2.14.0 ↓](#v2-14-0) |
| **v2.13.4** | **폰트 교체(공통 스타일·윈도우 UI·폰트군 규칙) 카드 및 미지원 문자 영역 보완 레이아웃 붕괴 근본 수정 (`release` 채널)** — ① `PopulateSlotFallbackPanel`이 3열 공통 스타일·2열 윈도우 UI 카드 내부에서도 좌측 `255px` 고정 열을 강제해 우측 보완 폰트 버튼·칩·미리보기 텍스트가 1글자 세로 줄로 압착되던 근본 원인을 제거하고, 1순위 규칙 카드와 동일하게 영역 제목(줄바꿈 지원)과 보완 폰트 피커를 100% 전체 카드 폭으로 상하 적층, ② `공통 스타일 대표 폰트 교체` 3열 배치를 충분한 카드 폭(`>= 412dp`)이 확보되는 울트라와이드(`tier >= 4`, `>= 1360dp`)로 상향해 일반 창 폭(`1040~1359dp`)의 과밀 압착을 해소, ③ 공통 스타일·윈도우 UI·인라인 편집기의 모든 폰트 액션 버튼 바를 고정 `StackPanel`에서 자동 줄바꿈 `WrapPanel`로 전환하고 1순위 규칙 카드 상하 적층 임계값을 `tier < 2`(`< 680dp`)로 개선, **247/247 PASS** | [149. v2.13.4 ↓](#v2-13-4) |
| **v2.13.3** | **오류 로그 `빠른 조치`를 하단 설명 뷰 상단으로 이동 & 이미 조치 완료 시 버튼 숨김 + `조치가 취해짐` 상태 표시 (`release` 채널)** — ① 상단 오류 로그 리스트(`ListDiag`)에서 `빠른 조치` 열을 제거해 6열 테이블을 간결하게 복원하고, 조치 가능한 오류 항목 선택 시 하단 설명 뷰(`DiagDetailCard`) 최상단에 전용 **`빠른 조치` 바(`BorderDiagQuickActionBar`)**를 표시, ② 이미 새옷 렌더링 및 macOS식 단축키 예외 리스트에 모두 등록된 프로세스라면 **`예외 리스트 추가` 버튼을 완전히 숨기고(`Visibility::Collapsed`)** 에메랄드 **`✓ 조치가 취해짐`** 배지(`BadgeDiagActionTaken` · 5개 언어 현지화)를 표시, **247/247 PASS** | [148. v2.13.3 ↓](#v2-13-3) |
| **v2.13.2** | **오류 시스템 알림 프로세스·유형별 1회 중복 억제, 알림 비활성화 옵션, 선명한 트레이 아이콘 위 붉은 `!` 오류 오버레이 배지, 오류 로그 중복 프로세스당 1회 원클릭 통합 예외 추가 (`release` 채널)** — ① `INJECT/load_library_returned_null`(`l2.bin` 등 보호된 게임/앱) 등 동일 유형 오류가 재시도·다중 실행·재시작으로 반복 발생해도 `(오류 유형, 프로세스 종류)` 기준 **프로세스 종류별 1회만 시스템 알림**을 띄우도록 개선(`BuildDiagNotificationDedupKey` + `InjectOutcome::LoadLibraryRejected` 즉시 정착으로 중복 `helper32_failed`·`inject_retries_exhausted` 연쇄 로그·알림도 차단), ② 설정 창 **`진단 및 로그` → `로그`** 탭 및 **`일반 · 약관`** 탭에 **`오류 발생 시 Windows 시스템 알림 표시`** 토글(`EnableErrorNotifications`)을 추가해 시스템 알림을 완전히 끌 수 있도록 지원, ③ 알림 표시 여부와 무관하게 미확인 오류 발생 시 새옷 트레이 아이콘 우하단에 **고시인성 시그널 레드(`#EF233C`) 원형 + 흰색 `!` 배지**를 오버레이(동작 중에는 100% 선명한 활성 아이콘 유지·`로그` 탭 열람 또는 로그 초기화 시 자동 해제·트레이 툴팁 및 컨텍스트 메뉴 `⚠ 오류 로그 확인` 연동), ④ 오류 로그 리스트에 조치 가능한 프로세스 오류(`load_library_returned_null` 등, `.bin`/`.exe` 지원)에 대해 **중복 프로세스당 최신 1행에만 원클릭 `예외 리스트 추가` 버튼**(+ 상세 헤더 연동)을 제공해 클릭 한 번으로 **새옷 렌더링 예외 리스트 + macOS식 단축키(특수문자·서브워드) 예외 리스트**에 동시 등록·즉시 적용, 신규 `Test 29` 포함 **247/247 PASS** | [147. v2.13.2 ↓](#v2-13-2) |
| **v2.13.1** | **`성능` 서브 탭 `saeot processes` 리스트 깜박임 완전 제거 · 새옷 관련 프로세스 전용화 (`release` 채널)** — ① `MainWindow::RebuildPerfProcessListUi`가 매초 `ListPerfProcs().Items().Clear()`로 전체 행을 파괴·재생성하던 방식을 **동일 PID·테마·언어 시 변경된 셀(`TextBlock`/툴팁)만 제자리 갱신(in-place diff)**하고 `ListPerfProcs`의 WinUI 3 `ItemContainerTransitions`를 비워 1초 주기 리스트 깜박임을 완전히 제거, ② 프로세스 목록을 전체 훅 적용 앱 대신 **실행 중인 새옷 관련 프로세스(`saeot_svc.exe`·`saeot_tray.exe`·`saeot_helper32.exe`·`saeot_cli.exe`·`saeot_setup.exe`) 전용**으로 한정하고 역할별 고정 정렬·역할 배지(`백그라운드 서비스`·`트레이 · 설정 UI`·`32비트 WoW64 헬퍼`·`CLI 도구`·`설치 · 업데이터`)를 표시(상단 그래프·엔진 요약은 훅된 앱 텔레메트리 계속 집계), ③ 리스트 제목을 **`saeot processes`**(`ko` `saeot 프로세스` / `ja` `saeot プロセス` / `zh-cn` `saeot 进程` / `zh-tw` `saeot 處理程序`)로 개편하고 5개 언어(`saeot_i18n*.cpp`·`lang/*.lang`) 동기화 | [146. v2.13.1 ↓](#v2-13-1) |
| **v2.13.0** | **정식 릴리스 (`release` 채널) — 설치·업데이트 완료 시 시스템 재시작 권장 팝업 추가, 설정 창 `진단 및 로그` → `로그` · `성능` 서브 탭 분리 및 새옷 전용 실시간 리소스·퍼포먼스 모니터 신설 + `v2.12.4-beta.1`~`beta.2` 멀티 모니터·혼합 DPI·언인스톨러 수정 정식 통합** — ① 처음 설치 및 업데이트 설치 완료 시(`SetupWindow` 마법사 & 앱 내 원클릭 업그레이드 `MainWindow::ShowPostUpgradeReport`) 시스템 재시작을 권장하는 메시지와 **`시스템 재시작`**, **`Explorer 재시작`**(비상승 Medium-IL 셸 안전 재시작 및 아이콘 캐시 갱신), **`나중에`(기본값 · `ContentDialogButton::Close`)** 3종 버튼을 제공(수동 대화형 업데이트 시 트레이 중복 팝업 제거), ② 설정 창 `진단 및 로그` 페이지를 연결 크롬 탭 **`로그`**(기존 오류·진단 로그 뷰어 유지) · **`성능`** 서브 탭으로 분리하고, PC 전체가 아닌 **새옷 관련 코어 프로세스(`saeot_svc`/`saeot_tray`/`saeot_helper32`)와 훅된 앱 내부의 새옷 렌더링 로직**이 사용한 리소스만 분리 측정하는 전용 텔레메트리 IPC(`saeot_perf_ipc.h/.cpp`, 64B 캐시라인 프로세스 슬롯 256개 · `.tls 0 [0]` · `pdh`/`dxgi`/`ole32` 0임포트) 및 모니터 백엔드(`saeot_perf_monitor.h/.cpp`, 동적 `pdh.dll` GPU/VRAM · 동적 `dxgi.dll` GPU 제원 · 하이브리드 P/E 코어 · 멀티 모니터 토폴로지 · 고DPI 안티앨리어싱 실시간 차트 렌더러)를 구현해 **시스템 제원 카드**, **새옷 메모리 점유율(%)·변화율(Δ KB/s) 그래프**, **새옷 I/O 처리량·변화율 그래프**, **새옷 CPU·GPU 사용률(%) 그래프**, **새옷이 영향을 미치고 있는 프로세스 리스트**(유형 배지·프로세스별 새옷 CPU/GPU/메모리/I/O·실시간 필터)를 5개 언어(`ko`/`en`/`ja`/`zh-cn`/`zh-tw`)로 제공(비표시·숨김 시 타이머 자동 정지로 유휴 CPU 0%), ③ `v2.12.4-beta.1`~`beta.2`의 N대 멀티 모니터·하이브리드 P/E 코어·혼합 DPI·언인스톨러 근본 수정을 정식 통합, 신규 `Test 28` 포함 **241/241 PASS** | [145. v2.13.0 ↓](#v2-13-0) |
| **v2.12.4-beta.2** | **언인스톨러 무동작(프로그램 제거 시 미삭제) 근본 해결 & 모니터별 상이한 DPI(혼합 DPI) 멀티 모니터 전반 개선 (`beta` 채널)** — ① `프로그램 및 기능`(설정 → 앱) 제거 시 `saeot_setup.exe`가 `%TEMP%`로 스테이징한 **`saeot_tray.exe --setup-wizard --uninstall`**이 `PerformSystemUninstall` 첫 단계에서 `saeot_cli.exe uninstall --from-setup` → `StopRunningDaemons()`의 **`taskkill /F /IM saeot_tray.exe`**를 호출해 제거 마법사 본인을 즉시 강제 종료(exit code 1)시켜 레지스트리·파일·설정이 단 하나도 삭제되지 않던 치명적 버그를 근본 수정(`PerformSystemUninstall` 완전 인프로세스 실행 전환 + `StopExistingSaeotProcessesExceptSelf`의 `--setup-wizard` 명령줄 보호 + `saeot_cli` 블라인드 `taskkill` 제거 + 28MB `saeot_setup.exe`/`*.old.*` 스테이징 제외 + 사후 6회 재시도 정리 + WinUI 실패 시 직접 제거 폴백), ② 모니터별 혼합 DPI(예: 2K 100%/125% + 4K 150%/200%) 멀티 모니터 환경에서 크로스 모니터 드래그 시 `WM_DPICHANGED`의 `inSizeMove` 초기화 차단·실시간 `liveMonDpi` 감지 핸드오프·새 모니터 앵커 재정렬·워치독 DPI 변경 감지를 추가하고, `GetThemeSysFont`/`GetThemeFont`의 비례·윈도우 DPI 높이 계산(`ComputePerMonitorMetricFontHeight`), 보조 모니터 GDI+ `GetDpiForWindow` 호환성(`IsGdiPlusDpiCompatibleWithDc`), WinUI 3 설정/설치 창 최소 크기 및 프리뷰 비트맵 DPI 동적 재계산까지 전면 보강, **232/232 PASS** | [144. v2.12.4-beta.2 ↓](#v2-12-4-beta-2) |
| **v2.12.4-beta.1** | **멀티 모니터(듀얼·트리플·쿼드·N대 2K/4K 혼합 DPI) · 하이브리드 P/E 코어(Intel 12세대+) 시스템 극심한 저하 및 Windows 11 설정(특히 시스템→디스플레이) 진입 불능·정지 근본 해결 (`beta` 채널)** — ① Windows 셸 XAML 시스템 호스트(`SystemSettings.exe`·`ApplicationFrameHost.exe`·`ShellHost.exe`·`ShellExperienceHost.exe`·`StartMenuExperienceHost.exe`·`SearchHost.exe`·`TextInputHost.exe`·`Widgets.exe` 등)에서 GDI/DirectWrite/GDI+ 폰트 렌더링을 100% 유지하면서 `d2d1.dll`·인라인 `LoadLibraryExW`(공식 `LdrRegisterDllNotification` 사용)·`CreateProcess*`·`Titlebar` 훅을 제외하고, 헤드리스 디스플레이 토폴로지 브로커 4종(`SystemSettingsBroker.exe`·`SystemSettingsAdminFlows.exe`·`SystemSettingsRemoveDevice.exe`·`DisplaySwitch.exe`)을 필수 제외 목록에 추가, ② D2D/DirectWrite 런타임 vtable 훅(`d2d_gdiplus_hook.cpp`·`dwrite_hook.cpp`)에서 내부 뮤텍스를 `MH_ApplyQueued()`(MinHook `SuspendThread`) **이전**에 해제하고 모든 `MH_ApplyQueued()` 직전에 `WaitForOsLoaderLockDrain()`을 삽입해 77+ 스레드 XAML/D2D/로더락 교착 원천 차단, ③ 임의 N대 모니터(듀얼/트리플/쿼드/6대+/DisplayLink/MST) `EnumDisplayMonitors` + `MONITORINFOEXW` 기반 `Avalon.Graphics` 열거·정확한 CSV 토큰 비교(`ContainsDisplayTokenInCsv`, `DISPLAY1`/`DISPLAY10` 오매칭 해소)·1500ms `WM_DISPLAYCHANGE` 디바운스 비동기 토폴로지 동기화(`HWND_BROADCAST` 스톰 제거)·`TagCreateMonParams0` 원본 `HMONITOR` 검증, ④ **공유 읽기 `SRWLOCK` 글리프 캐시**(`MacOSFreeTypeEngine`, 모니터 대수 연동 `8,192~32,768` 자동 확장·토폴로지 변경 시 워밍 캐시 유지·`GetTickCount64` 0-dirty-write MESI 최적화)로 20스레드 하이브리드 CPU 락 경합 제거, ⑤ `EnsureCatalogLoaded`의 15영역 전수 cmap 프로브를 온디맨드 단일 폰트 지연 프로브(훅 우회 `GetFontFamily` 검증 포함)로 전환하고 전역 `IUIAutomation::AddFocusChangedEventHandler` 제거 및 서비스 스냅샷·프로세스 경로 캐싱 최적화, **229/229 PASS** | [143. v2.12.4-beta.1 ↓](#v2-12-4-beta-1) |
| **v2.12.3** | **`conhost`·`wt.exe + cmd` 서브워드 편집, `Notepad++`(`Scintilla`) 서브워드 이동/편집 & 최대화 타이틀바 위치 보정, 설정 창 컨텐츠 영역 상시 그림자 적용** — ① `conhost.exe` 및 `wt.exe + cmd.exe` 등 콘솔/터미널(`IsConsoleOrTerminalFocus`)에서 서브워드 삭제 시 `Shift+Arrow` 선택(Mark Mode 진입·`ReadConsoleW` 미지원) 대신 직접 `VK_BACK`/`VK_DELETE` 반복 입력(`SendDirectDeleteSteps`)으로 전환하고 콘솔 UIA 라인 끝의 빈 스크린 버퍼 공백(`TrimConsoleTrailingPadding`)을 정리해 편집·끝 이동 오동작 완전 해소, ② `Notepad++` 등 `Scintilla` 에디터(`IsScintillaWindowClassName`) 전용 포인터-프리 `SCI_*` 메시지 서브워드 엔진(`TrySubwordViaScintilla` + `ComputeEncodedSubwordByteTarget`)을 추가해 DLL 주입·`VirtualAllocEx` 없이도 UTF-8 한글/영문 CamelCase/기호·ANSI·Shift 선택·Backspace/Delete(Undo 보존)·줄 경계 이동·다중 커서까지 전면 지원, ③ 최대화 `HMENU` 메뉴바 창(`Notepad++` 등)에서 `DWMWA_CAPTION_BUTTON_BOUNDS`의 세로 기준을 `extRc.top`이 아닌 `winRc.top`에 앵커링(`ComputeMaximizedAwareCaptionBottom`, 144 DPI 45px→34px·0px 오차)·DPI 비례 `ComputeCaptionLeftPad`·PMv2 스레드 `PhysicalToLogicalPointForPerMonitorDPI` 오변환 차단(`ShouldConvertDwmExtRectWithP2L`)으로 최대화 타이틀바 텍스트 밀림/이탈 근본 해소, ④ 설정 창 컨텐츠 뷰포트(`PageViewportFrame`)에 상시 표시 상단 깊이 그림자(`ViewportTopDepthShadow`)·좌측 깊이 그림자(`ViewportLeftDepthShadow`) 및 하단 상시 그림자(`kAlwaysOnBottomShadowOpacity`)를 적용(스크롤 시 부드럽게 심화), **224/224 PASS** | [142. v2.12.3 ↓](#v2-12-3) |
| **v2.12.2** | **정식 릴리스 (`beta.1`~`beta.11` 전 기능 통합 + Windows Terminal `wt.exe` + PowerShell 5.1 `PSReadLine 2.0.0` 사과 문자 등 캐럿 누적 이탈 근본 해결)** — ① Windows 11 내장 Windows PowerShell 5.1(`powershell.exe`)의 `PSReadLine 2.0.0`(`PSConsoleReadLine.LengthInBufferCells`)이 `U+2189..U+FFE6` 범위 전체(` U+F8FF`·`⌘ U+2318`·`⌥ U+2325`·`⇧ U+21E7`·`⌃ U+2303` 등)를 1셀이 아닌 2셀로 오판해 `SetConsoleCursorPosition` 시 글자 수만큼 `<ESC>[NC` 커서 우측 이탈을 일으키던 버그를 규명·해결(`src/common/saeot_psreadline_compat.h`·`src/hook/psreadline_hook.h/.cpp`, 대화형 `powershell.exe` 한정 FreeType/GDI/DWrite 훅 0건의 초경량 **Console-Only 모드**, 19바이트 IL 시그니처 자동 감지로 `PSReadLine 2.1+/2.4.5+` 및 `pwsh.exe`·비대화형 스크립트 자동 무간섭, 실시간 `ReadConsoleOutputW` `COMMON_LVB_LEADING_BYTE` 자가 보정으로 `conhost` CP949·`wt.exe` UTF-8 모두 오차 0셀, 10× `` 실창 `wt.exe` 육안 검증 완료), ② `beta.1`~`beta.11` 핵심 개선 통합: Microsoft Excel `16.0.20729+` 620회 무한 재귀 스택 오버플로 해결 및 0ms Pre-Frame-1 부착·32비트 안티앨리어싱 폰트 드롭다운, JetBrains IDE 패치 업데이터/Java Swing 외부 `freetype.dll` 훅·AWT GASP 해제, 고정폭(Monospace) 섀도우 폰트·DirectWrite/GDI 1셀 대칭 피팅, `/CETCOMPAT` · `.tls 0 [0]` · `ole32.dll` 0임포트, **220/220 PASS** | [141. v2.12.2 ↓](#v2-12-2) |
| **v2.12.2-beta.11** | **고정폭(Monospace) 폰트에서 사과 문자(``) 등 새옷 특수문자 2배 폭 쏠림(Notepad 등) 및 Windows Terminal 캐럿 누적 이탈 근본 해결 (`beta` 채널)** — ① `AugmentTrueTypeBufferWithSaeotSymbols`가 고정폭 섀도우 폰트(`Jetendard`·`D2Coding`·`GulimChe`·`MS Gothic`·`Consolas`·`Cascadia Mono`·`Courier New`·`Lucida Console`·`Intel One Mono` 등)에 비례 폭(`0.82~1.02 em`)을 그대로 주입해 CJK 고정폭의 DirectWrite GDI 호환 배치(Notepad `riched20.dll`)에서 **2셀 폭(`20px`/`16px`)**으로 스냅·좌측 쏠림되고 Windows Terminal `AtlasEngine`의 1셀 그리드와 글리프 배치 폭 차이만큼 캐럿이 글자 수에 비례해 이탈하던 근본 원인을 해결(`DetectMonospaceCellAdvance` + `ScaleBuiltGlyphForMonospace`로 1셀 정확 폭·등방성 윤곽 축소·좌우 대칭 센터링·`hhea.advanceWidthMax` 비팽창, 혼합 TTC `gulim.ttc`/`msgothic.ttc` 비례/고정폭 이중 변형 지원, `sym_fonts`/`ebdt_cache`/`unhint_cache` 캐시 솔트 자동 갱신), ② OTF/CFF 등 미증강 고정폭 폰트가 DirectWrite `MapCharacters`/`MapCharacters1`으로 `"Saeot Symbols"` 또는 비례 섀도우 폰트에 폴백할 때도 `ComputeMonospaceDWriteFallbackScale`이 정확한 1셀 스케일을 자동 적용(연속 기호 폭이 다르면 경계 분할), ③ GDI/Uniscribe(`ExtTextOutW`·`ScriptPlace`·`ScriptStringAnalyse`·`GetCharWidth*`·`GetCharABCWidths*`·`GetTextExtent*`)도 증강 1셀 글리프 우선 사용 및 미증강 고정폭 폴백 1셀 스케일링 패리티 적용(214/214 PASS) | [140. v2.12.2-beta.11 ↓](#v2-12-2-beta-11) |
| **v2.12.2-beta.10** | **JetBrains IDE 패치 업데이터(`SwingUpdaterUI`) 및 Java Swing / JBR 앱 새옷 폰트 렌더러 미동작 근본 해결 (`beta` 채널)** — ① OpenJDK / JetBrains Runtime(`fontmanager.dll`)이 GDI/DirectWrite 대신 번들 **`freetype.dll`**로 모든 Swing 텍스트를 직접 래스터화하던 공백을 해소하는 **외부 FreeType 훅 레이어(`src/hook/freetype_hook.h/.cpp`, `src/common/saeot_external_freetype.h`)**를 신설(초기 로드 + `LdrRegisterDllNotification`/`LoadLibraryExW` 지연 로드 대응, 언힌티드/설정 힌팅·`FT_LOAD_NO_BITMAP` EBDT 억제·macOS 광학 스템 다크닝·광학 대비 LUT·그레이스케일 모드 LCD 색수차 제거·`FT_Outline_Get_Bitmap` JBR 서브픽셀 경로 통합, 호스트 FreeType 2.x ABI 검증·명시적 1비트 `FT_RENDER_MODE_MONO` 보호), ② `saeot`가 `FE_FONTSMOOTHINGSTANDARD`를 설정할 때 OpenJDK `WDesktopProperties`가 `VALUE_TEXT_ANTIALIAS_GASP`로 내려가 `Arial`/`Gulim` 9–17px 텍스트를 1비트 비안티앨리어싱으로 강제하던 문제를 Java AWT(`awt.dll`) 한정 `SPI_GETFONTSMOOTHINGTYPE` → `FE_FONTSMOOTHINGCLEARTYPE` 응답으로 근본 해소(그레이스케일 설정 시 색수차 0% macOS 그레이스케일 출력), ③ CUI `java.exe`의 10초 `attempts=1` 백오프 차단 버그를 수정(`deferredCount` 분리로 창 생성 시 0ms 즉시 기상)하고 JetBrains 업데이터(`com.intellij.updater.Runner`·`-Dswing.defaultlaf=`·`patch-update\jre\bin\java.exe`) 조기 주입(`t≈10ms`, 헤드리스 Gradle/Maven/`-version` 제외) 추가(207/207 PASS, Rider JBR 무플래그 실창 전후 육안 검증 완료) | [139. v2.12.2-beta.10 ↓](#v2-12-2-beta-10) |
| **v2.12.2-beta.9** | **Office/Excel 첫 프레임 즉시(0ms, 전환 깜빡임 없음) 새옷 렌더링 복원 — `beta.7` 620회 재귀 근본 수정 + 0ms Pre-Frame-1 골든 윈도우 + `beta.8` 60ms `WM_NULL` 폴백 통합 (`beta` 채널)** — 크래시 근본 원인이 초기 부착 타이밍이 아닌 `ANSI_CHARSET → 0xFE` 수식 입력줄 620회 무한 재귀였음이 `beta.7`에서 입증됨에 따라, ① `MsoSplash` 종료 + 숨김 정품 메인 프레임(`XLMAIN`/`OpusApp`/`PPTFrameClass`, `NUIDialog` 제외) 생성 + 전체 렌더링 DLL 스택(`dwrite`+`mso`+`gdiplus`+`oart`+`uiautomationcore`/`gfx`) 로드 완료 직후(첫 화면 표시 ~200~350ms 전) 부착하는 **0ms Pre-Frame-1 골든 윈도우**를 복원(초기 App-V/스플래시 구간 모듈 스냅샷 0회, Startup Boost·닫기 잔류·단기 스텁 가드 100% 유지), ② Pre-Frame-1 성공 시 첫 픽셀부터 새옷으로 바로 렌더링되어 불필요한 사후 `WM_FONTCHANGE` 깜빡임 0회, ③ 스플래시가 `ShowWindow`까지 유지되거나 Startup Boost에서 깨어난 경우에도 `beta.8`의 60ms `WM_NULL`-idle 자동 폴백이 끊김 없이 보완 | [138. v2.12.2-beta.9 ↓](#v2-12-2-beta-9) |
| **v2.12.2-beta.8** | **Office/Excel `v2.12.2-beta.7` 절대 안정성 유지 + 새옷 렌더러 체감 적용 지연 대폭 단축 (`~1~2초 → ~60~90ms`, `beta` 채널)** — `MsoSplash` 종료·실제 문서 메인 프레임(`XLMAIN` 등) 가시화·`WM_NULL` 유휴 메시지 펌프 응답 확인이라는 무크래시 안전 불변식을 100% 유지하면서, ① 과도했던 사후 대기 임계값(`visibleSettledMs >= 450ms` & `uptimeMs >= 1000ms`)을 2회 이상 독립 `WM_NULL` 확인(`>= 50ms` & `uptimeMs >= 250ms`)으로 정교화, ② `ClickToRunGoldenWindowWaitWorker` 초반 3초 폴링 주기를 `100ms → 20ms`(모듈 스냅샷 0회, Startup Boost 점검 10회마다 1회) 및 `fastClickToRun` 백오프 `20ms`로 최적화, ③ 이미 가시 `XLMAIN`이 뜬 2차 창이 백그라운드에서 닫히는 이전 Excel 프로세스(~2.3초 잔류)를 불필요하게 기다리지 않도록 개선, ④ `saeot_hook` `DeferredInitThread` 우선순위를 `ABOVE_NORMAL`로 상향하고 `fbc*.tmp` 디스크 정리를 첫 비동기 리페인트 직후로 지연 및 후속 패스를 `300ms → 180ms`로 단축 | [137. v2.12.2-beta.8 ↓](#v2-12-2-beta-8) |
| **v2.12.2-beta.7** | **Microsoft Excel `16.0.20729+` 수식 입력줄 620회 무한 재귀 스택 오버플로(`0xc0000005`·`OFFICE_MODULE_VERSION_MISMATCH`·안전모드 루프) 근본 원인 규명 및 완전 해결 (`beta` 채널)** — 문제 PC 크래시 미니덤프 및 `EXCEL.EXE 16.0.20729.20116` 역어셈블리 분석으로 모든 크래시가 `EXCEL.EXE` 수식 입력줄 폰트 동기화(`0x18BFD0`) ↔ `RICHED20.DLL`(`TxNotify`) 간 **620회 무한 재귀에 따른 1020 KB 메인 스레드 스택 오버플로**임을 증명. ① `ResolveSubLogFontCharSet`이 `ANSI_CHARSET(0x00)` 등 비-DBCS 구체 문자셋을 `DEFAULT_CHARSET(1)`로 덮어써 Windows GDI `GetTextMetricsW`가 `tmCharSet=0xFE(254)`를 반환하고 Excel `FindFontComparator`가 직전 삽입한 폰트 테이블 항목과 영구 불일치(`0xFE != 0x00`)하던 버그를 전 구체 문자셋 보존으로 수정(`CreateFont*`·`GetStockObject`·`SystemParametersInfo*`·`GetThemeFont` 전 경로 통일), ② Office Click-to-Run 프로세스에 `GetTextFaceW` 원본 요청 폰트명 패리티 훅을 확대 적용해 Excel `GdiFontInit` → `CompareLogFont`의 5회 `ANSI/OEM/SYMBOL` 재시도 루프 원천 차단, ③ Office 전용 `GetTextMetricsW` 메타데이터 패리티 훅(`ApplyOfficeSubFontTextMetricsParity`)을 추가해 DBCS→라틴 전용 대체나 `FF_SWISS`→`FF_DONTCARE` 대체 시에도 요청 `tmCharSet`·패밀리 상위 니블을 정확히 유지(기하 메트릭·`TMPF_*` 비트 100% 보존, 203/203 PASS) | [136. v2.12.2-beta.7 ↓](#v2-12-2-beta-7) |
| **v2.12.2-beta.6** | **Microsoft 365 v2612(Excel `16.0.20729+`) 간헐 크래시·안전모드 반복 루프 근본 차단 + 전체 UI 즉시 비동기 갱신 (`beta` 채널)** — ① `v2.12.2-beta.1~beta.5`까지 남아 있던 숨김 `XLMAIN` 단계(pre-Frame-1, `t≈280~400ms`) 조기 주입과 20ms `TH32CS_SNAPMODULE` 크로스-프로세스 폴링이 Microsoft 365 v2612 App-V/C2R 모듈 검증·통합 문서 열기·안전모드 Resiliency 기동 플래그 해제 전 시점과 경합해 간헐 크래시 및 안전모드 권유 루프를 유발하던 근본 원인을 제거, ② **`MsoSplash` 종료 + 실제 문서 메인 프레임(`XLMAIN`/`OpusApp`/`PPTFrameClass`, `NUIDialog`·안전모드·모달 대화상자 엄격 배제) 가시화 + `WM_NULL` 유휴 메시지 펌프 응답 확인 + 450ms 연속 안정화 & 1000ms 업타임** 이후에만 1회 안전 부착(이미 5초 이상 실행 중인 창은 즉시 부착, 100ms 저부하 폴링·기동 중 모듈 스냅샷 0회)해 `v2.11.7`의 무크래시 안정성과 `v2.12.2`의 12대 보호(상호배제 `inFlight`·종료 UAF 차단·Startup Boost·2.4초 잔류 보호·원자적 MinHook·`/CETCOMPAT`)를 결합, ③ 부착 직후 `v2.11.7`의 `RedrawWindow` 단독 부분 갱신 한계와 `v2.11.9`의 동기 `SendMessageTimeoutW(WM_SETTINGCHANGE)` 재진입 위험을 모두 해소한 **100% 순수 비동기 `PostMessageW(WM_FONTCHANGE/WM_THEMECHANGED/WM_SYSCOLORCHANGE)` + `SWP_FRAMECHANGED\|SWP_ASYNCWINDOWPOS` + 300ms 후속 패스**로 타이틀바·리본·수식 입력줄·행/열 머리글·모든 셀·상태 표시줄까지 즉시 균일 macOS FreeType 렌더링 달성 | [135. v2.12.2-beta.6 ↓](#v2-12-2-beta-6) |
| **v2.12.2-beta.5** | **Excel/Office 폰트 목록(Font Dropdown) 1비트 계단 현상 근본 해소 — 내장 32비트 직접 렌더링 경로 활성화 (`beta` 채널)** — Microsoft Office(`mso98win32client.dll`)가 로컬 세션에서 모든 설치 폰트 목록 미리보기를 20년 전 레거시 1비트 모노크롬(`CreateBitmap(390, 30, 1, 1)` + `fbc*.tmp` + `TransparentBlt`)으로 강제 캐싱해 안티앨리어싱 없이 계단 현상(`#FFFFFF`/`#3B3B3B` 단색 2치 픽셀)으로 거칠게 보이던 문제를 규명·개선. Office 앱 프로세스 한정 `user32.dll!GetSystemMetrics(SM_REMOTESESSION)` 훅을 추가하고 호출 스택(`ShouldBypassOfficeFontBitmapCacheFromStack`)이 NetUI 폰트 목록 페인트(`mso40uiwin32client.dll` → `mso98win32client.dll`)인 단 1회 초기화 경로에만 한정 응답해 Office 자체 내장 32비트 직접 그리기(`ExtTextOutW(destDC, ..., TRANSPARENT)`) 경로를 활성화함으로써 모든 설치 폰트 이름과 다국어 샘플 텍스트(`สวัสดี`·`ΑβΧδΕφΓηΙφ` 등)를 부드러운 macOS FreeType 안티앨리어싱으로 렌더링(비-Office 프로세스 무후킹, Office 툴팁·애니메이션·기존 `< 16bpp` 안전 가드 100% 유지) | [134. v2.12.2-beta.5 ↓](#v2-12-2-beta-5) |
| **v2.12.2-beta.4** | **Excel/Office 폰트 목록(Font Dropdown) 검은 막대 및 `[X]` 두부 깨짐 근본 수정 + 손상 캐시 자동 복구 (`beta` 채널)** — ① GDI `RenderGdiTextCore_Impl`이 1비트 모노크롬(`CreateBitmap(390, 30, 1, 1)`) 등 `< 16bpp` 메모리 비트맵을 그대로 가로채 32비트 `0xFFFFFFFF`(A=255) 스크래치 DIB를 `BitBlt(SRCCOPY)`하던 문제 수정(GDI의 32bpp→1bpp 변환이 `GetBkColor == 0x00FFFFFF` 불일치로 전체 픽셀을 검정 `0`으로 매핑해 설치 폰트 및 로컬 테마 폰트 미리보기가 `#3B3B3B` 단색 막대로 변하던 버그를 `dstBm.bmBitsPixel < 16` 네이티브 패스스루로 완전 해소), ② Office 클라우드 폰트 미리보기 전용 프라이빗 PUA 글리프 아틀라스(`msofp_*` / `flat_officeFontsPreview_*.ttf`, `U+F0000..U+F022E`)가 공통 스타일(`FF_SWISS`) 폰트 대체에 가로채여 `[X]`(`.notdef`)로 깨지거나 `Saeot Symbols`(`U+F0035`)와 충돌하지 않도록 폰트 대체·기호 증강 제외 및 아이콘 폰트 보호 적용, ③ 이전 버전에서 이미 디스크에 영구 저장된 손상 Office 폰트 비트맵 캐시(`%APPDATA%\Microsoft\Office\fbc*.tmp`, 1bpp 항목 85% 이상 `0x00`)를 서비스 기동·Office 훅 초기화·긴급 복구 시 자동 탐지·정리(`PurgeCorruptedOfficeFontBitmapCaches`)해 업그레이드 직후 즉시 정상 복구 | [133. v2.12.2-beta.4 ↓](#v2-12-2-beta-4) |
| **v2.12.2-beta.3** | **Microsoft 365 v2612(`16.0.20729+`) 대응 보강(Office Startup Boost · `/CETCOMPAT`) 및 비-Office 영향 다듬기 (`beta` 채널)** — ① Microsoft 365 최신 빌드(v25xx~v2612)의 **Office Startup Boost**(사전 워밍업·일시 정지 백그라운드 `EXCEL.EXE`/`WINWORD.EXE`)를 명령줄(`/startupboost`·`/prelaunch`·`/boost`·`/automation` 등)과 부모 프로세스(`sdxhelper.exe`·`OfficeClickToRun.exe`·`taskeng.exe`)로 탐지해 비가시 상태 조기 주입을 원천 차단하고, 일시 정지 프로세스·Startup Boost 대기 프로세스를 영구 `settled` 처리하지 않아(기존 10초 포기 버그 수정) 사용자가 문서를 열어 재개되는 즉시 안전 부착·캐시 플러시, ② `HasOtherMainSameAppProcess`가 잠자는 Startup Boost/일시 정지 백그라운드 Excel은 무시해 정상 Excel의 첫 프레임 전 주입을 방해하지 않으며, 명시적 2차 독립 창(`EXCEL.EXE /x`)은 선행 창 가시 상태일 때 첫 프레임 전 즉시 허용, ③ `saeot_hook64.dll`·`saeot_hook32.dll`에 **`/CETCOMPAT`**(Intel CET / AMD Shadow Stack 호환) 링크 적용, ④ 500ms 스윕의 불필요한 `OpenProcess` 제거 및 안티치트 게임 영구 무접촉(`isAntiCheatSkip`) 유지, 다중 `DWriteCore.dll` 모듈명 폴백, `OneNote`·`Access` 등 비-`oart.dll` Office 앱의 `expectsOart` 분기 정교화 | [132. v2.12.2-beta.3 ↓](#v2-12-2-beta-3) |
| **v2.12.2-beta.2** | **Excel 닫기→즉시 재실행 크래시 및 잔류·종료 UAF 5대 근본 원인 수정 (`beta` 채널)** — ① 프로세스 종료(`LdrShutdownProcess`) 시 동적 로드된 `saeot_hook*.dll`의 C++ 정적 `std::mutex`/`std::unordered_map`이 `mso.dll`/`oart.dll`/`gdiplus.dll`보다 먼저 파괴된 뒤 `ScriptFreeCache`·`ScriptStringFree`·`GdipDeleteGraphics`·`DeleteObject` 등 전 훅이 호출되며 발생하던 종료 UAF 크래시(Excel `Resiliency` 크래시 플래그 기록 → 다음 실행 실패)를 trivially-destructible `IsHookProcessTerminating()` 선두 패스스루로 전면 차단, ② Excel 창 종료 후 프로세스가 약 2.4초 잔류하는 동안 재실행된 2차 `EXCEL.EXE`나 단일 인스턴스 전달용 단기 스텁에 조기 주입되던 경합을 `hasOtherMainSameAppProcess` 가드로 차단(선행 종료 직후 첫 프레임 전 깔끔 주입), ③ `oart.dll` + `uiautomationcore.dll`/`gfx.dll` 요구로 `t≈270ms` 임시 숨김 `XLMAIN #1` 조기 주입을 건너뛰고 실제 UI 스택 안정화 후 첫 프레임 200~370ms 전 주입, ④ MinHook `EnableHookLL`의 비원자적 5바이트 JMP 기록을 `InterlockedExchange64`/`InterlockedExchange16` 원자 패치(`src/hook/minhook_hook_atomic.c`)로 교체, ⑤ `injector.cpp` `PidState`에 `createTime100ns` 타임스탬프 검증을 추가해 빠른 Windows PID 재사용 오인 차단 | [131. v2.12.2-beta.2 ↓](#v2-12-2-beta-2) |
| **v2.12.2-beta.1** | **Excel 문서 직접 열기 크래시 근본 수정 (`v2.12.1` 기반 · `beta` 채널 배포)** — ① `TryInjectSinglePid`에 PID별 `inFlight` 원자적 상호배제 가드를 추가해 `ClickToRunGoldenWindowWaitWorker`와 `OnDesktopWindowEvent`/스윕이 동일 `EXCEL.EXE`에 `CreateRemoteThread(LoadLibraryW)`를 동시 이중 주입하던 경합을 원천 차단, ② `v2.11.8`/`v2.12.1`의 조기 `t≈174ms`(`dwrite+mso*`만 로드·`MsoSplash` 미검사) 주입 대신 **`MsoSplash` 비가시 확인 → 숨김 `XLMAIN`/`OpusApp`/`PPTFrameClass` 생성 완료 + `dwrite.dll`+`mso.dll`+`gdiplus.dll` 전부 로드 완료** 시점(`t≈280~400ms`, 첫 프레임 표시 250~390ms 전)으로 정교화해 1회 단일 `MH_ApplyQueued()`로 첫 픽셀부터 균일 렌더링(Protected View `/Embedding` AppContainer 자식 400ms 안정화 포함), ③ 훅 초기화 전·후 `ntdll!LdrLockLoaderLock` 드레인 및 `OnLdrDllNotification` 불필요 워커 생성 차단, ④ DirectWrite `VTableSlotTable`에 `dwrite.dll`/`DWriteCore.dll` 모듈 주소 소속 검증을 추가해 Office 자체 커스텀 COM 객체(`mso.dll`·`oart.dll`·`EXCEL.EXE`) 패치·런타임 중 스레드 정지 차단, ⑤ 초기 실행 2.5초 이내 Office 창에 대한 `WM_THEMECHANGED`/`WM_SYSCOLORCHANGE` 자식 일괄 송신 제거 | [130. v2.12.2-beta.1 ↓](#v2-12-2-beta-1) |
| **v2.12.1** | **Excel 전용 옵션 · COM Add-in 구현 전면 제거 및 Excel 포함 전 Office 제품군 `v2.11.8` 방식 회귀** — '렌더링' 탭 Excel 렌더링 방식 콤보박스·수동 예외 상태 배지·CLI `excel-mode`·`SaeotExcelRenderMode`·훅 DLL 내장 COM Add-in(`DllGetClassObject`/`IDTExtensibility2`)을 전부 제거하고 Excel을 포함한 모든 Office 제품군을 `v2.11.8` 골든 윈도우(25ms 사전 주입 + `WM_THEMECHANGED`/`WM_SYSCOLORCHANGE` 캐시 플러시) 방식으로 복귀. `v2.11.11`~`v2.12.0` 업그레이드 PC의 구 `Saeot.ExcelFontAddin` HKCU 레지스트리 잔여 키는 자동 정리(197/197 PASS) | [129. v2.12.1 ↓](#v2-12-1) |
| **v2.12.0** | **'렌더링' 탭 Microsoft Excel 전용 렌더링 방식 선택 옵션(3개 모드) 및 수동 예외 상태 배지 추가** — ① `새옷 렌더링 예외 항목에 지정 (안전함)`(`exclude`: 무주입·무간섭·기실행 Excel 즉시 네이티브 복귀), ② `엑셀 COM Add-in (실험적, 기본값)`(`com_addin`: 외부 주입 0건·공식 `IDTExtensibility2` 메인 UI 스레드 부착), ③ `v2.11.8 방식의 렌더링 (실험적)`(`v2118`: 25ms 골든 윈도우 사전 주입 + `XLMAIN` `WM_THEMECHANGED`/`WM_SYSCOLORCHANGE` 캐시 플러시) 선택 콤보박스를 5개 언어·CLI(`excel-mode`)·공유 메모리(`SaeotSharedControl` 904B ABI 불변)로 완결 구현, 호환성 탭에 `excel.exe`가 수동 등록된 경우 콤보박스 우측에 활성(예외 우선 적용 중)/비활성 상태 배지를 실시간 표기(198/198 PASS) | [128. v2.12.0 ↓](#v2-12-0) |
| **v2.11.11** | **Microsoft Excel 공식 네이티브 COM Add-in(`IDTExtensibility2`) 전환 — 외부 원격 주입 0건 + 첫 픽셀부터 100% macOS FreeType 렌더링** — 비후킹 Excel이 DirectWrite(`Avalon.Graphics`) 대신 GDI(`ExtTextOutW`)로 UI·시트 대부분을 그려 OS 보정만으로 macOS 렌더링이 적용되지 않던 한계를 근본 해결. `saeot_hook64.dll`·`saeot_hook32.dll` 자체에 `ole32.dll` 0임포트·PE `.tls` `0 [0]` 경량 COM 서버(`DllGetClassObject`/`DllCanUnloadNow`/`IDTExtensibility2`)를 내장하고 HKCU 자동 등록/해제(`Saeot.ExcelFontAddin`)를 연동해, 외부 `CreateRemoteThread`·초기 APC 없이 Excel 스스로 App-V·`MsoSplash` 완료 직후·`XLMAIN` 첫 프레임 표시 전 메인 UI 스레드에서 FreeType을 부착·리본 폭 재측정하도록 구현(보안 경고 0건·크래시 0건·잘림/부분 갱신 0건, Excel 외 Office는 `v2.11.8` 유지, 198/198 PASS) | [127. v2.11.11 ↓](#v2-11-11) |
| **v2.11.10** | **Microsoft Excel Zero-Injection(OS 네이티브 보정 전용) 전환 & 나머지 Office 제품군 `v2.11.8` 복원** — ① `excel.exe`·`excelcnv.exe`를 기본 필수 제외 및 신규 `OS 네이티브 보정 전용 (무주입)` 카테고리(5개 언어)로 분리해 DLL 주입·추가 창 메시지 0건으로 크래시·안전모드·부분 렌더링을 원천 차단하고 Windows `Avalon.Graphics` DirectWrite 감마/대비·그레이스케일 및 HKCU EBDT 제거 섀도우 폰트로만 깔끔하게 렌더링, ② Word·PowerPoint·Outlook·OneNote 등 Excel 외 Office 제품군은 `v2.11.8`의 `dwrite.dll`+`mso*.dll` 25ms 골든 윈도우 사전 주입(첫 프레임 전 부착) 및 `WM_THEMECHANGED`+`WM_SYSCOLORCHANGE` 캐시 플러시로 복원(197/197 PASS) | [126. v2.11.10 ↓](#v2-11-10) |
| **v2.11.9** | Microsoft Office(Excel·Word·PowerPoint·Outlook) **무크래시 안전 주입 + 즉시 전체 균일 렌더링** 동시 달성 — `v2.11.8`의 `MsoSplash` 중 조기 주입을 전면 폐기하고 `v2.11.7`에서 크래시 0건으로 검증된 **post-`MsoSplash` 메인 프레임 가시화 + 50ms 안정화** 주입 게이트로 복원(비차단 40ms 워커 최대 15초 대기), 부착 직후 및 250ms 안정화 패스에서 동기 전용 `WM_SETTINGCHANGE(SPI_SETNONCLIENTMETRICS, "WindowMetrics")`(`SendMessageTimeoutW`, 비-UI 스레드 전용) + `WM_THEMECHANGED` + `WM_SYSCOLORCHANGE` + `SWP_FRAMECHANGED\|SWP_ASYNCWINDOWPOS` + 전체 `RedrawWindow`로 타이틀바·리본·수식 입력줄·시트 그리드·시트 탭·상태 표시줄까지 잘림·부분 갱신 없이 100% 즉시 macOS FreeType 렌더링(197/197 PASS) | [125. v2.11.9 ↓](#v2-11-9) |
| **v2.11.8** | Microsoft Office(Excel·Word·PowerPoint·Outlook 등) 실행 직후 부분 갱신 영역에만 새옷이 적용되던 지연·불균일 렌더링 문제 해소 — ① `dwrite.dll`+`mso*.dll` 로드 완료 직후(`t≈130~260ms`, `XLMAIN`/`OpusApp`/`PPTFrameClass` 첫 프레임 그리기 450~700ms 전) 비차단 25ms 골든 윈도우 대기 워커로 즉시 주입해 타이틀바·리본·수식 입력줄·시트·문서 전체를 첫 픽셀부터 macOS FreeType으로 균일 렌더링, ② 이미 실행 중인 Office 창 부착 및 ON/OFF·설정 전환 시 NetUI 리본·그리드 캐시까지 즉시 비우는 `WM_THEMECHANGED`+`WM_SYSCOLORCHANGE`+자식 창 전체 무효화 추가 | [124. v2.11.8 ↓](#v2-11-8) |
| **v2.11.7** | Microsoft Excel Click-to-Run 문서 직접 열기 시 `ntdll.dll` `0xc0000005` 크래시 근본 해결 — 훅 DLL(`saeot_hook64`/`32.dll`) 정적 PE `.tls` 디렉터리(`thread_local` 14종 + MSVC `_Init_thread_epoch` 매직 스태틱 전량) 및 정적 `ole32.dll` 임포트 완전 제거(`0 [0]`), DirectWrite `HookFactoryVTableOnce`·`AugmentCatalogWithDirectWriteLocalizedNames`·GDI `ScriptShape*`·GDI+ `GdipDrawString` 재진입/재귀 차단, FreeType 스택 여유 가드(64 KB) 및 `EXCEPTION_STACK_OVERFLOW` `_resetstkoflw()` 복구 추가, Office Click-to-Run 프로파일(D2D/SFNT 재작성/크로스 팩토리 미러/`HWND_MESSAGE` 브로드캐스트 제외) 및 `MsoSplash` 완료 대기 강화(197/197 PASS) | [123. v2.11.7 ↓](#v2-11-7) |
| **v2.11.6** | Microsoft Excel/Office Click-to-Run(`.c2r`/`.detourc`·`AppVIsvSubsystems*.dll`) 문서 직접 열기 시 크래시·안전모드 진입·렌더러 미적용 근본 수정(Click-to-Run 인프라 데몬 제외, Explorer 조기 APC·ETW 5ms 충돌 차단, Detours 중복 훅 제거·지연 로드 캐시 갱신), `conhost` 폰트 변경 `'Point size should be between 5 and 72'` 오류 및 macOS 특수문자(`` 등 94종) 1셀 자간 수정, ≤2K DPI 타이틀바 토글 스위치 벡터화 및 Accent Color 아웃라인 방패 적용, UAC 없는 194항목 자동화 테스트 정립 | [122. v2.11.6 ↓](#v2-11-6) |
| **v2.11.5** | 폰트 대체 기능 전 3단계(폰트군 규칙·윈도우 UI·공통 스타일 및 영역 보완) 통합 무한 순환 점검·차단 구현 — `RuleCount==0` 환경, 공통 스타일 상호 순환(`Sans-serif`↔`Serif`↔`Fixed-width`), 교차 단계 순환(Tier 2/3↔Tier 1), 웨이트 서브패밀리 순환, 부분 자기 순환까지 모두 탐지해 순환이 시작되는 정확한 설정 지점(원본 칩·대상 카드·영역 보완 행·전역 배너·탭 배지)에 5개 언어 경고를 표시하고 렌더링 시 시스템 기본 폰트로 안전 폴백 | [121. v2.11.5 ↓](#v2-11-5) |
| **v2.11.4** | Windows Terminal(`wt.exe`)에서 `Jetendard` 등 고정폭(Monospace) 폰트가 공통 스타일 `Sans-serif`(비례 폰트)로 오분류·치환되어 자간 겹침·벌어짐(`W ndows`, `gi t`, `Consol e`)이 발생하던 버그 수정 — `IDWriteFont1::IsMonospacedFont()` 실측 메타데이터 우선 판별, `Jetendard` 고정폭 목록 교정·`Monotype Corsiva` 오탐 차단, Tier-3 공통 스타일이 활성 대체 대상·영역 보완 폰트를 재가로채기하지 않도록 보호 | [120. v2.11.4 ↓](#v2-11-4) |
| **v2.11.3** | PotPlayer 선택 탭 등 32비트 혼합 XRGB DIB(`0x00FFFFFF` 내부 + `0xFF` 테두리)의 안티앨리어싱 검은 외곽 점 버그 수정(프리멀티플라이드 불변성 검사 + 픽셀별 가드), 레거시 Win32 GDI/Uniscribe(`ScriptStringAnalyse`·`DrawTextExW`·`GetCharWidth32W`·`GetCharABCWidthsW`·`GetTextExtent*`)에서 ``(`U+F8FF`) 등 새옷 전용 기호 폭을 공식 `piDx`·메트릭 훅으로 정확히 전달하고 `BuildAppleLogoGlyph` 좌우 사이드베어링 대칭 정렬(`lsb=105`/`rsb=105`)해 가짜 후행 공백·겹침 완전 해소 | [119. v2.11.3 ↓](#v2-11-3) |
| **v2.11.2** | `Noto Sans KR` / Source Han CJK 대체 폰트에서 Windows 11 설정(`taskbar`/`title bars`/`window`/`accent`)의 `bar`·`in`·`cc` 가로 폭이 1-em CJK 사각 단위(`㍴`/`㏌`/`㏄`)로 뭉개지는 OpenType `dlig` 버그 차단(DirectWrite `GetGlyphs`·`SetTypography` & Uniscribe `ScriptShapeOpenType`), Windows `제목 표시줄 및 창 테두리에 테마 색 표시`(`DWM\ColorPrevalence=1`) 활성 시 설정 창 외곽선에 Accent Color 실시간 적용, x64 단독 패키징 시 32비트 WoW64 헬퍼 자동 동봉 및 업그레이드 전 구 오류 로그 정리 | [118. v2.11.2 ↓](#v2-11-2) |
| **v2.11.1** | `v2.11.0` 업그레이드 직후 실행 불가(`0xc000027b` XAML 크래시) 긴급 수정 — `%TEMP%` 위저드 스테이징에서 `saeot_helper32.exe`/`saeot_hook*.dll` 제외, RCDATA 직접 메모리 설치, 핵심 페어(`saeot_tray.exe`+`MainWindow.xbf`+`resources.pri`) 우선 설치·자동 롤백, 선택적 32비트 WoW64 AV 차단 시 코어 64비트 설치 보호, `saeot_helper32.exe` 버전 리소스·매니페스트 추가 | [117. v2.11.1 ↓](#v2-11-1) |
| **v2.11.0** | Google Docs 투명 PNG 자동 붙여넣기 기본 비활성화, `macOS 키 입력 지원` 3탭 평탄화(`특수문자 단축키`·`서브워드 커서 이동`·`호환성`), 설정 창 Windows 시스템 테마 컬러 배경 연동 및 안티그라비티 스타일 스크롤·뷰 깊이 그림자 적용, 5개 언어(`en`/`ko`/`ja`/`zh-cn`/`zh-tw`) README 및 공식 `.io` 페이지 최신화 | [116. v2.11.0 ↓](#v2-11-0) |
| **v2.10.0** | `macOS 키 입력 지원` 페이지를 `macOS식 키 입력` · `호환성` 최상위 크롬 탭으로 분리하고, 특수문자 단축키·서브워드 커서 이동의 예외 프로그램 관리(토글·코멘트·적용 대상 선택·검색·즉시 저장·기본 내장 안티치트/게임 보호 목록)를 `호환성` 탭으로 통합 | [115. v2.10.0 ↓](#v2-10-0) |
| **v2.9.2** | 전 문서·5개 언어 공식 페이지(`docs-site/`)의 `브라우저 · 앱별 적용 방식` UI/본문 서술 및 ACG·Direct2D 위임·CEF 안전 폰트 전용 모드·호환성 예외 탭·테스트 수(181항목) 등 기술 정확성 전면 정비 | [114. v2.9.2 ↓](#v2-9-2) |
| **v2.9.1** | `윈도우 UI 시스템 폰트 교체` 탭에 자체 클라이언트 영역(CSD) 앱 안내 배너 추가 — CSD 앱 예시 및 의도한 폰트/크기와 다르게 표시될 수 있음을 5언어로 명시 | [113. v2.9.1 ↓](#v2-9-1) |
| **v2.9.0** | 폰트 렌더링 예외 목록 등록 시 선택 코멘트(메모) 입력·UTF-8 안전 INI 영속화(`[ExcludeProcessComments]`)·항목별 코멘트 배지 표시 및 코멘트 검색 지원(5언어) | [112. v2.9.0 ↓](#v2-9-0) |
| **v2.8.1** | 새옷 제공 `관리자 권한 방패 오버레이` 3종 크기 2배 확대, 모노크롬 오버레이(`미니멀 모서리 화살표`·`미니 모노크롬 방패`) 외곽선 보강, `시스템 설정` → `시스템 디자인 설정` 탭명 변경(5언어) | [111. v2.8.1 ↓](#v2-8-1) |
| **v2.8.0** | `7-Zip` 실행 크래시(`ActivationContext` APC 누수)·`dwrite.dll` 언로드 레이스 수정, `렌더링·미리보기` 내부 `렌더링`/`호환성` 탭 분리 및 렌더링 예외 리스트(토글·추가·제거·기본 내장 목록) 추가, 최초 설치 시 셸 아이콘 오버레이 기본값(미니멀 화살표·미니 모노크롬 방패) 및 `Windows 기본` 방패 미리보기 비례 교정, 문서·공식 페이지 간결화 | [110. v2.8.0 ↓](#v2-8-0) |
| **v2.7.1** | GDI+ 이미지 기반 `0x000D0B0C` 검은/남색 테두리 수정(`Samsung Settings`·`Microsoft Excel`), 인터랙티브 MSI(`msiexec.exe`) 선택적 후킹(EBDT 억제), DirectWrite `BitmapRenderTarget` 알파 보존·Direct2D `ALIASED` `EndDraw` 수정, 바로가기 `숨기기` 검은 사각형 수정, 폰트 교체 현재 위치 스크롤 및 앱 내부 복사·붙여넣기 버튼 추가 | [109. v2.7.1 ↓](#v2-7-1) |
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
- `C:\Projects\saeot` 디렉터리 구성 (`src/common`, `src/engine`, `src/hook`, `src/service`, `src/tray`, `src/cli`, `tests`, `scripts`, `docs`, `third_party`)
- 아키텍처, macOS 렌더링 명세, Windows 11 API 후킹 전략, 7단계 안전 장치 문서 작성:
  - `README.md`, `docs/01-architecture.md`, `docs/02-macos-rendering-spec.md`, `docs/03-windows-font-apis.md`, `docs/04-safety-and-recovery.md`, `docs/05-build-and-deployment.md`

### 단계 2: 서드파티 의존성 확보 (정적 링크 구성)
- `third_party/freetype` (`VER-2-13-3`, 공식 저장소), `third_party/minhook` (`v1.3.4`, 공식 저장소)
- 외부 런타임 DLL 의존성 제거: `FT_DISABLE_ZLIB/BZIP2/PNG/HARFBUZZ/BROTLI=ON`, `BUILD_SHARED_LIBS=OFF`, MSVC 정적 CRT(`/MT`) 통합 구성

### 단계 3: FreeType 기반 macOS 렌더링 엔진 구현 (`src/engine/`)
- `macos_blending.h/.cpp` (`MacOSGammaBlender`):
  - macOS 표준 감마(기본 `1.80`) `sRGB <-> Linear` 룩업 테이블
  - 전경 휘도(Rec.709 Luma) 기반 대비 보정: 라이트 모드 어두운 텍스트 `darkTextContrast = 1.45`(획 코어 밀도 강화), 다크 모드 밝은 텍스트 `lightTextContrast = 1.12`(흰 글자 번짐 억제)
  - DirectWrite 텍스처 전용 광학 커브(`ShapeDirectWriteAlpha`)
- `macos_freetype_engine.h/.cpp` (`MacOSFreeTypeEngine`):
  - `FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP | FT_LOAD_NO_AUTOHINT`로 Windows ClearType 힌팅 배제
  - 크기 적응형 광학 스템 다크닝(`FT_Outline_EmboldenXY` + 중심 이동 보정 `FT_Outline_Translate`)
  - 4위상 분수 서브픽셀 위치 보정(`subpixelPhases = 4`) 및 4,096 엔트리 LRU 글리프 캐시
  - 합성 볼드 / 12도 합성 이탤릭(`shear = 0.212556`) 및 `.ttc` 폰트 컬렉션 자동 인덱스 매칭
  - 기본 **균형 그레이스케일(Balanced)** 모드 + 선택적 **macOS Classic FreeType Light LCD** 모드

### 단계 4: 공유 메모리 IPC 및 7단계 안전 복구 시스템 (`src/common/`)
- `saeot_shared.h/.cpp`:
  - x64/x86 ABI 오프셋 일치(`#pragma pack(push, 8)` + `static_assert`) `Global\saeotSharedControl_v1` 공유 메모리
  - Windows 11 AppContainer(`S-1-15-2-1`) 접근 가능 SDDL 적용
  - 원자적 `enabled` / `emergencyKill` / `generation` 플래그로 O(1) 순정 패스스루 및 무중단 핫 리로드
- `saeot_config.h/.cpp`: `%ProgramData%\saeot\saeot.ini` 영속화 및 30종 필수 시스템/PPL/안티치트 프로세스 제외 목록
- `saeot_safety.h/.cpp`: `IsWindowsSafeMode()`(`SM_CLEANBOOT`), `IsBootBypassKeyHeld()`(`Left Ctrl + Left Shift`), `StartupWatchdog`(60초 내 3회 비정상 종료 시 자동 안전 우회), `NativeRegistryGuard`(순정 ClearType 최초 1회 백업·원복), `GrantAppContainerReadExecuteAcl()`(UWP/WinUI3 AppContainer DLL ACL 부여), `BroadcastSystemFontRefresh()`(시스템 전역 리페인트)

### 단계 5: 전 계층 Windows 11 API 후킹 DLL (`src/hook/`)
- `gdi_hook.h/.cpp`:
  - `gdi32.dll`·`gdi32full.dll` `ExtTextOutW` / `ExtTextOutA` 이중 진입점 후킹(재진입 가드로 중복 렌더링 방지)
  - `ETO_GLYPH_INDEX`(Uniscribe 한글/복합 스크립트), `ETO_OPAQUE`, `ETO_CLIPPED`, `ETO_PDY`, `lpDx`, 정렬(`TA_*`), 클리핑, 밑줄/취소선 지원
  - 스레드 로컬 재사용 32비트 DIBSection 스크래치 버퍼 및 SEH(`__try / __except`) 서킷 브레이커
- `dwrite_hook.h/.cpp`:
  - `DWriteCreateFactory` 후킹 + 기실행 앱 즉시 적용용 Isolated Factory VTable 프로빙
  - Windows 11 SDK `10.0.26100.0` 검증 VTable 슬롯 후킹: `IDWriteFactory::CreateCustomRenderingParams` (slot 12), `IDWriteFactory::CreateGlyphRunAnalysis` (slot 23), `IDWriteFactory2::CreateGlyphRunAnalysis` (slot 30), `IDWriteFactory3::CreateGlyphRunAnalysis` (slot 31)
  - 커스텀 `saeotGlyphRunAnalysis` COM 객체: `IDWriteFontFace` 원본 바이너리 FreeType 래스터화, `DWRITE_TEXTURE_CLEARTYPE_3x1` 요청에도 색 번짐 없는 그레이스케일 `(A, A, A)`·`clearTypeLevel = 0.0f`·`gamma = 1.80f` 공급
  - `enabled == 0` 시 기생성 COM 인스턴스도 즉시 원본 DirectWrite 위임
- `d2d_gdiplus_hook.h/.cpp`: `D2D1CreateFactory`·`GdipSetTextRenderingHint` 후킹으로 Direct2D/GDI+ ClearType 강제 차단
- `dllmain.cpp`: 로더 락 외부 지연 초기화 스레드 + `LoadLibraryExW` 지연 로드 감시 + `WH_CBT` 콜백(`saeotCbtHookProc`) Export

### 단계 6: 항시 활성 서비스, 트레이 GUI, CLI, 복구 스크립트
- `src/service/main.cpp`, `injector.cpp`, `helper32_main.cpp`: x64 `saeot_svc.exe` + x86(WoW64) `saeot_helper32.exe` 이중 아키텍처 인젝션 및 `WH_CBT` 데스크톱 후킹
- `src/tray/main.cpp`: Windows 11 트레이 컨트롤러, 실시간 라이트/다크 비교 프리뷰·슬라이더 튜닝 창, 글로벌 긴급 해제 **`Ctrl + Alt + Shift + F12`**
- `src/cli/main.cpp`: `status`, `enable`, `disable`, `preset`, `install`, `uninstall`, `start`, `preview`, `emergency-stop`
- `scripts/build.ps1`, `install.ps1`, `uninstall.ps1`, `restore-native.ps1`

---

## 2. 개발 중 발견 및 해결한 주요 기술 이슈

1. **Windows 11 26H2 `gdi32.dll` vs `gdi32full.dll` 이중 진입점**:
   - `gdi32.dll!ExtTextOutW`(`0x7FFC8E0D4470`)와 `gdi32full.dll!ExtTextOutW`(`0x7FFC8C1E7460`) 주소가 상이하며 일반 클라이언트는 `gdi32.dll!ExtTextOutW` → 비공개 `ExtTextOutWImpl` 경로 사용.
   - **해결**: `InstallGdiHooks()`에서 두 주소가 다르면 양쪽 모두 후킹하고 `ReentrancyGuard`로 중복 진입 차단 → `ExtTextOutW` 100% 인터셉트·ClearType 색 번짐 0픽셀 통과.
2. **MSVC `mspdbsrv.exe` C1902 충돌**: CMake `CMP0141`(`CMAKE_MSVC_DEBUG_INFORMATION_FORMAT=Embedded`, `/Z7`)으로 병렬 Ninja 빌드 안정성·속도 확보.
3. **CLI 파이프 출력 인코딩**: `_O_U16TEXT` → `SetConsoleOutputCP(CP_UTF8)` 전환으로 PowerShell 파이프·일반 터미널 출력 깨짐 해소.

---

## 3. 최종 검증 결과

### 3.1 빌드 및 바이너리 의존성 감사 (`dumpbin /dependents`)
- **x64 Release**: 71/71 타겟 성공 (`saeot_hook64.dll`, `saeot_svc.exe`, `saeot_tray.exe`, `saeot_cli.exe`, `saeot_tests.exe`)
- **x86 Release**: 65/65 타겟 성공 (`saeot_hook32.dll`, `saeot_helper32.exe`)
- **후킹 DLL 의존성**: `saeot_hook64.dll`·`saeot_hook32.dll` 모두 Windows 시스템 DLL 4개(`GDI32.dll`, `USER32.dll`, `SHELL32.dll`, `KERNEL32.dll`)만 의존 — **외부 DLL 0개**.

### 3.2 자동화 테스트 스위트 (`dist\saeot_tests.exe`)
- **44/44 PASS, 0 FAIL**:
  - 공유 메모리 IPC / 긴급 킬 스위치 / 안전 모드 감지 / 필수 제외 목록: **12/12 PASS**
  - FreeType 2.13.3 macOS 엔진(무힌팅, 스템 다크닝 +28.2% 획 밀도 증가, 4위상 서브픽셀, 라이트/다크 감마 블렌딩, R==G==B 0% 색 번짐): **12/12 PASS**
  - 라이브 GDI `ExtTextOutW` 후킹(`CLEARTYPE_QUALITY` 요청에도 색 번짐 0픽셀, `enabled=0` 즉시 순정 우회): **9/9 PASS**
  - 라이브 DirectWrite `IDWriteGlyphRunAnalysis` COM 대체(`gamma=1.80`, `clearTypeLevel=0.0`, `DWRITE_TEXTURE_CLEARTYPE_3x1` 순수 그레이스케일, `enabled=0` 즉시 위임, SEH 0 fault): **10/10 PASS**
  - 시각 비교 비트맵 생성(`dist\comparison_macos_vs_native.bmp` / `.png`): **1/1 PASS**

---

## 4. v1.1 추가 구현: macOS 스타일 컬러 이모지 렌더링 (`2026-12-09`)

- **신규 모듈**: `src/engine/macos_color_emoji.h/.cpp`, `docs/07-color-emoji-rendering.md`
- **지원 포맷**:
  - OpenType **COLRv1**(FreeType 2.13.3 페인트 트리 전체: Linear/Radial 2-Circle/Sweep 그라디언트, 2D 아핀 변환 스택, 글리프 클립 마스크, Porter-Duff·CSS 합성 모드)
  - OpenType **COLRv0**(레이어드 벡터 컬러 합성)
  - Apple **`sbix`**(`Apple Color Emoji.ttc/.ttf` PNG 스트라이크 직접 파싱 + `windowscodecs.dll` 동적 WIC 디코딩 + Mitchell-Netravali 바이큐빅 스케일링 → 외부 DLL 0개 유지)
  - Google **`CBDT/CBLC`**(`FT_PIXEL_MODE_BGRA` 비트맵 스트라이크 + 바이큐빅 스케일링)
- **통합 개선**:
  - `MacOSGammaBlender::BlendPremultipliedBGRA` 추가
  - `MacOSFreeTypeEngine` 자동 컬러 이모지 폴백 캐스케이드(Apple Color Emoji → Windows 11 `seguiemj.ttf` → Noto Color Emoji) 및 Variation Selector `U+FE0F` 처리
  - GDI `ExtTextOutW` 풀컬러 BGRA 합성·자동 폴백, DirectWrite 컬러 레이어 스템 다크닝 차단·비트맵(`sbix`/`CBDT`) 이모지 보호
  - `scripts/build.ps1` 핫스왑 패키징(로드된 `saeot_hook64.dll` 이름 변경 후 안전 교체)
- **검증 (`saeot_tests.exe`)**: **54 PASSED, 0 FAILED**
  - `seguiemj.ttf` COLRv1 `U+1F600` @48px: `48x48 BGRA, vibrantPx=1449, smoothEdgePx=144`
  - GDI 일반 폰트 자동 이모지 폴백 검증, `comparison_macos_vs_native.png` 라이트/다크 텍스트 + 10종 컬러 이모지(`😀 😍 🚀 🍎 🔥 ❤️ 🎉 ✨ 🌈 💻`) 육안 확인
  - `dumpbin /dependents`: `saeot_hook64.dll`·`saeot_hook32.dll` 모두 4개 시스템 DLL(`GDI32`, `USER32`, `SHELL32`, `KERNEL32`)만 의존

---

## 5. v1.2 추가 구현: 레거시 Win32 순정 UI 풀컬러 이모지 전면 지원 (`2026-12-09`)

- **Windows 11 26H2 우회 경로**:
  - `gdi32.dll`/`gdi32full.dll`의 `TextOutW`와 `gdi32full.dll`/`usp10.dll`의 `ScriptTextOut`(`DrawTextW`/`DrawTextExW`/`DrawThemeTextEx` 및 Win32 `STATIC`/`BUTTON`/`EDIT`/`MENU`/`LISTVIEW` 내부 경로)이 공개 `ExtTextOutW` 대신 내부 `ExtTextOutWImpl`을 직접 호출.
  - Uniscribe가 `❤️`, `✨` 등을 단색 `Segoe UI Symbol` 글리프 인덱스로 매핑.
- **구현 내역**:
  - `src/hook/gdi_hook.cpp`: `TextOutW/A`, `PolyTextOutW`(`gdi32`/`gdi32full`), `ScriptTextOut`(`pwGlyphs`/`piAdvance`/`piJustify`/`pGoffset`) 후킹 추가
  - `src/engine/macos_freetype_engine.cpp`: `LookupEmojiCodepointForGlyph()` 역방향 CMAP으로 단색 심볼 글리프 인덱스를 풀컬러 이모지로 승격
  - `src/engine/macos_blending.cpp`: UxTheme 32비트 ARGB DIB 호환 Porter-Duff `SRC_OVER`(`outA = srcA + dstA * (1 - srcA)`) 적용
  - `src/hook/d2d_gdiplus_hook.cpp`: `GdipDrawString` 후킹으로 .NET WinForms/GDI+ 풀컬러 이모지 지원
- **검증**: **57 PASSED, 0 FAILED** — `TextOutW`/`ExtTextOutW`/`DrawTextW`(`colorful emoji pixels = 1710`)/`DrawTextExW` 통과, `dist\legacy_win32_emoji_proof.png` 육안 확인

---

## 6. v1.3 대규모 개선: 전 UI 커버리지 완성, 레거시 타이틀바 컬러 이모지, UX/명령어/권한 개편 및 초경량 성능 최적화 (`2026-12-09`)

### 6.1 UI 미적용 구간 해결
- **읽기 전용 공유 메모리 보호 (`saeot_shared.h/.cpp`, `hook_state.cpp`, `dllmain.cpp`)**: AppContainer/샌드박스가 `FILE_MAP_READ` 매핑 후 `InterlockedIncrement` 쓰기로 `0xC0000005` 서킷 브레이커를 유발하던 버그 수정(`IsReadOnly()` 쓰기 차단).
- **DirectWrite RenderingParams 전 경로 오버라이드 (`dwrite_hook.cpp`)**: SDK `10.0.26100.0` 검증 후 `CreateRenderingParams`(slot 10), `CreateMonitorRenderingParams`(slot 11), `Factory1/2/3::CreateCustomRenderingParams`(slots 25, 29, 32) 후킹으로 ClearType 누수 차단.
- **Direct2D 1.1+ 전면 지원 (`d2d_gdiplus_hook.cpp`)**: `ID2D1Factory1::CreateDevice`(slot 17), `ID2D1Device::CreateDeviceContext`(slot 4), `D2D1CreateDevice`, `D2D1CreateDeviceContext`, `CreateDxgiSurfaceRenderTarget`(slot 15), `ID2D1RenderTarget::SetTextAntialiasMode`(slot 34, 다중 VTable) 및 기동 직후 팩토리 프로빙.
- **GDI / GDI+ 보강 (`gdi_hook.cpp`, `d2d_gdiplus_hook.cpp`)**: `HFONT` 재사용 오캐시 수정(`lfFaceName` 해시+`lfWeight`+`lfItalic` 검증), CJK FontLink 폴백(`EnsureSystemCjkFallbackFace`), UxTheme 32비트 ARGB 프리멀티플라이드 알파 보존, `GdipDrawString` 단일행 라우팅 확장.
- **UWP / 멀티프로세스 브라우저 커버 (`injector.cpp`)**: `ApplicationFrameWindow` 하위 UWP `CoreWindow` PID 및 Edge/Chrome/VS Code/Electron 자식 렌더러 자동 탐지·인젝션.

### 6.2 레거시 Win32 타이틀바 컬러 이모지 및 불필요 픽셀 제거 (`src/hook/titlebar_hook.h/.cpp`, `macos_color_emoji.cpp`, `macos_blending.cpp`)
- Win11 26H2 실측(`WTNCA_NODRAWCAPTION` 적용 시 단색 제목 픽셀 `275→28`[아이콘만 잔존]) 기반: `DefWindowProcW/A`·`DefDlgProcW`·`ShowWindow`·`SetWindowTextW/A` 후킹 + 동일 프로세스 클릭-투과(`WS_EX_LAYERED | WS_EX_TRANSPARENT`) 프리멀티플라이드 ARGB 오버레이.
- 커스텀 크롬/탭 기하 제외, 다크/라이트/강조색(`ColorPrevalence`·`AccentColorInactive`·`DwmGetColorizationColor`) 감지, 이동 시 재래스터화 0%, 비활성화 시 즉시 원복.
- **불필요 픽셀 제거 (v1.3.1)**:
  - `IsIgnorableNonSpacingCodepoint` 및 `.notdef`(`gidx == 0`) 스킵으로 제어 문자(`U+200B..200F`, `U+202A..202E`, `U+2060..206F`, `U+FEFF`, `U+E0020..E007F`), 단독 피부톤(`U+1F3FB..1F3FF`), 키캡(`U+20E3`) 점/사각형 차단 및 `U+FE0E` 존중.
  - `PreHideNativeCaptionIfTracked` + 테마/스타일 변경 시 `WTNCA_NODRAWCAPTION` 재보장, 오버레이 `DWMNCRP_DISABLED`/`DWMWCP_DONOTROUND`, DPI 좌표 보정 및 아이콘 여백(`34px @96DPI`) 적용.
  - `FloatSurfaceToCachedGlyph`/`BlendPremultipliedBGRA` 프리멀티플라이드 불변식(`B, G, R <= A`) 강제, COLRv1 `ClipBox` 클리핑, UxTheme 32비트 ARGB 4모서리 감지.

### 6.3 초경량 성능 최적화
- **제로 카피 OS 파일 매핑 (`macos_freetype_engine.cpp`, `dwrite_hook.cpp`)**: `RegisterOrGetFaceFromFile`·`IDWriteLocalFontFileLoader`로 시스템 폰트를 `PAGE_READONLY` 단일 물리 메모리로 공유(**프로세스당 사설 RAM 90%+ 절감**).
- **이벤트 기반 서비스 (`service/main.cpp`, `injector.cpp`, `saeot_config.cpp`)**: 글로벌 `WH_CBT`·상시 `helper32` 폴링·2초 전체 스냅샷 제거 → `SetWinEventHook(WINEVENT_OUTOFCONTEXT)` + `MsgWaitForMultipleObjects`로 **유휴 CPU 0.00%**, 헤드리스 CLI/컴파일러/인덱서/워커 30여 종 제외.
- **핫패스 경량화**: 락-프리 설정 버전 동기화, 불투명 GDI 시 GPU 리드백 `BitBlt` 생략, 문자열당 휘도 1회 선계산, 텔레메트리 32회 배치 플러시, 이모지 역매핑 CJK 스킵(~100배 가속), 비동기 `BroadcastSystemFontRefresh`(`RDW_UPDATENOW` 제거), 트레이 프리뷰 DIB 캐싱.

### 6.4 트레이/창 UI, CLI 및 권한 안내
- **트레이 & 제어 창 (`src/tray/main.cpp`)**: 32×32 안티앨리어싱 동적 배지(**초록=활성 / 회색=비활성 / 주황=중지됨**), 상단 상태 배너(활성·스타일·권한·적용 앱 수), 레거시 타이틀바 이모지 토글.
- **CLI 및 권한 가이드 (`src/cli/main.cpp`, `scripts/*.ps1`, `README.md`)**: `on`/`off`/`status`/`style`/`gui`/`stop`/`install`/`uninstall` 간결화(기존 별칭 호환), `WriteConsoleW`/UTF-8 한글 잘림 수정, `[일반 권한]` vs `[★ 관리자 권한 권장]` 자동 진단·안내.

### 6.5 v1.3 최종 검증 결과
- **빌드**: x64 + x86 Release 0 경고 0 에러
- **자동화 테스트 (`dist\saeot_tests.exe`)**: **72 PASSED, 0 FAILED** (읽기 전용 IPC, 제로 카피 매핑, `RenderStringToPremulBGRA` `RGB <= A` 위반 0픽셀, `seguiemj.ttf` 1,379종 이모지 0결함, DirectWrite `CreateRenderingParams`, 라이브 타이틀바 오버레이 부착·복원)
- **의존성 감사 (`dumpbin /dependents`)**: `saeot_hook64.dll`·`saeot_hook32.dll` 모두 코어 DLL 5개(`GDI32`, `USER32`, `ADVAPI32`, `SHELL32`, `KERNEL32`)만 의존 — **외부 DLL 0개**.

---

## 7. v1.3.2 버그 수정: 파이어폭스 등 동적 웹폰트 앱의 잘못된 문자 출력 해결 (`2026-12-09`)

### 7.1 원인 분석
- **`IDWriteFontFace*` 힙 포인터 재사용 충돌 (핵심)**: Firefox 등이 `@font-face` 웹폰트 서브셋(`woff2` → 커스텀 `IDWriteFontFileLoader`)을 빈번히 생성·해제할 때 `g_dwFaceKeyCache`가 포인터 주소만 키로 써서 재할당된 주소의 새 글리프 인덱스가 이전 폰트로 래스터화됨.
- **대용량 서브셋 해시 충돌 및 캐시 축출**: `ComputeFontKeyHash()`의 64KB 초과 폰트 24KB 샘플링 한계, `kMaxCachedFaces = 48` 제한 및 비-LRU(`m_faces.begin()`) 축출.
- **TTC 인덱스 0 폴백 및 한글 TTC 이름 불일치**: 명시적 `faceIndex > 0` 실패 시 인덱스 `0` 폴백, GDI 비-ASCII 한글 패밀리명(`돋움`/`궁서`) 매칭 누락.
- **OpenType Variable Font (`IDWriteFontFace5`) 축 미구분**: 동일 가변 폰트의 `wght`/`wdth`/`opsz` 인스턴스가 같은 `faceKey` 공유.

### 7.2 수정 내역
- **`src/hook/dwrite_hook.cpp`**:
  - 제로할당 `ComputeFontFaceFingerprint()` 추가(`GetType()`, `GetIndex()`, `GetGlyphCount()`, `GetMetrics()`, SFNT `head`/`cmap`/`glyf`/`CFF `/`CFF2`/`name` 샘플, `IDWriteFontFace5` 가변 축 해싱).
  - `g_dwFaceKeyCache` 조회마다 `fingerprint`·`HasFace(faceKey)`·`GetFaceGlyphCount(faceKey) == expectedGlyphCount` 검증(불일치 시 무효화·재등록 또는 네이티브 폴백), `faceKey` 가변 축 솔트 및 `ApplyVariableFontAxes()` 적용.
- **`src/engine/macos_freetype_engine.h/.cpp`**:
  - `ComputeFontKeyHash()` 강화(256KB 이하 전 바이트 / 초과 시 8균등 구간 × 8KB + 정확 크기), `kMaxCachedFaces` 48→256 확대 및 LRU(`lastUseSerial`) 선택 축출.
  - 명시적 `faceIndex >= 0`의 인덱스 `0` 폴백 제거, SFNT `head`(54바이트)·UTF-16BE `name` 매칭, `GetFaceGlyphCount()`, `ApplyVariableFontAxes()`(`FT_Set_Var_Design_Coordinates`) 추가.
- **`src/hook/gdi_hook.cpp`**: `GetFontData(hdc, 'head', ...)` 54바이트로 `faceKey` 솔트 및 TTC 서브페이스 정밀 매칭.
- **`tests/saeot_tests.cpp`**: 글리프 수 검증, 잘못된 TTC 인덱스 거부, Variable Font `wght`(300 vs 800) 질량 구분, 5종 폰트 포인터 재사용 회귀, `GW_OWNER` 기반 타이틀바 테스트 격리 추가.

### 7.3 v1.3.2 최종 검증 결과
- **빌드**: x64 + x86 Release 성공 (`saeot_hook64.dll`/`saeot_hook32.dll` 핫스왑)
- **자동화 테스트 (`dist\saeot_tests.exe`)**: **78 PASSED, 0 FAILED** (SEH 0 fault)
- **의존성 감사**: 코어 DLL 5개(`GDI32`, `USER32`, `ADVAPI32`, `SHELL32`, `KERNEL32`)만 의존 — **외부 DLL 0개**.

---

## 8. v1.3.3 개선: 해상도·DPI 전환 렌더링 정렬 수정 및 필수 픽셀 옵션 추가 (`2026-12-09`)

### 8.1 해상도·DPI 변경 시 폰트 렌더링 틀어짐 해결
- **DirectWrite `transform(dx, dy) * pixelsPerDip` 보정 (`src/hook/dwrite_hook.cpp`)**:
  - Win11 `dwrite.dll` 실측 기준식 `(baselineOrigin * m + d) * pixelsPerDip` 적용으로 125%·150%·200% DPI 어긋남 수정.
  - 반전/퇴화 변환(`m11 <= 0 || m22 <= 0`) 폴백, `m_original->GetAlphaTextureBounds()` 기반 `1x1`/`3x1` 슬롯 일치, `CreateMonitorRenderingParams` 시 `IDWriteFactory3::CreateCustomRenderingParams` 우선 적용(`gridFitMode` 보존).
- **분수 서브픽셀 `+1px` 자리올림 (`src/engine/macos_freetype_engine.cpp`)**: 125%·150%·175% DPI의 `frac >= (1 - 0.5 / phases)` 래핑 1px 튐을 `+64`(+1px) 윤곽선 시프트로 수정.
- **GDI / GDI+ / 타이틀바 / 트레이 DPI 전환 대응**:
  - `gdi_hook.cpp`: `TA_CENTER`/`TA_RIGHT` 소수 X 위상 재정렬, `lfWidth != 0` 폴백 및 캐시 검증.
  - `d2d_gdiplus_hook.cpp`: `GdipGetPageUnit`·`GdipIsMatrixIdentity` 검증으로 스케일된 GDI+ 좌표 어긋남 차단.
  - `titlebar_hook.cpp`: `WM_DISPLAYCHANGE` 추적 및 `PhysicalToLogicalPointForPerMonitorDPI` 적용.
  - `saeot_shared.h`, `hook_state.cpp`, `tray/main.cpp`: `displayEpoch` 공유 메모리 필드 추가, `WM_DISPLAYCHANGE` 시 전 프로세스 글리프 캐시 무효화, 트레이 Per-Monitor DPI v2 동적 스케일링.

### 8.2 필수 픽셀 렌더링 옵션 추가 (ABI 80바이트 100% 호환 유지)
- **픽셀 모드 (`renderMode`)**: `그레이스케일 (Grayscale · 권장)`, `서브픽셀 LCD (RGB)`, `서브픽셀 LCD (BGR, R↔B 미러링)`, `픽셀 선명 (Aliased 1-bit Mono)`
- **힌팅 (`hintingMode`)**: `없음 (macOS 무힌팅 · 권장)`, `약하게 (Light · 수직 정렬)`, `표준 (Normal · 픽셀 맞춤)`
- **서브픽셀 위치 (`subpixelPhases`)**: `1px` / `1/2px` / `1/4px (권장)` / `1/8px`
- **LCD 필터 (`lcdFilterMode`)**: `약하게 (Light · 권장)` / `표준 (Default)` / `없음 (None)`
- **UI & CLI**: 트레이 `픽셀 모드` 서브메뉴, 설정 창 픽셀 옵션 4종·컬러 이모지 토글·다크 대비 슬라이더, CLI `pixel`/`hinting`/`subpixel`/`lcdfilter`.

### 8.3 v1.3.3 최종 검증 결과
- **빌드**: x64 + x86 Release 0 경고 0 에러 (`saeot_hook64.dll` 핫스왑)
- **자동화 테스트 (`dist\saeot_tests.exe`)**: **84 PASSED, 0 FAILED** (150% DPI `transform(dx,dy)` 정렬, `10.90px → 11.00px` 자리올림, LCD RGB/BGR 미러링, 1-bit Aliased, Light/Normal 힌팅, `displayEpoch` 증분, SEH 0건)
- **의존성 감사**: 코어 DLL 5개(`GDI32`, `USER32`, `ADVAPI32`, `SHELL32`, `KERNEL32`)만 의존 — **외부 DLL 0개**.

---

## 9. v1.4.0 대규모 마일스톤: `새옷 (saeot)` 리브랜딩, 설정 영구 저장/기본값 복원, 확장형 다국어(i18n), x86/x64/ARM64 통합 빌드 & GitHub Pages 배포 (`2026-12-09`)

### 9.1 `새옷 (saeot)` 전면 리네이밍
- 공식 명칭 **`새옷` / `saeot`** 확정: CMake 타겟(`saeot_hook64.dll`, `saeot_hook32.dll`, `saeot_hookarm64.dll`, `saeot_svc.exe`, `saeot_helper32.exe`, `saeot_tray.exe`, `saeot_cli.exe`, `saeot_tests.exe`), 파일(`saeot_shared/config/safety/i18n`), `namespace saeot`, IPC(`Global\SaeotSharedControl_v1`, `SAEO`), 예약 작업(`saeot\SaeotService`, `saeot\SaeotTray`), 설정 경로(`%LOCALAPPDATA%\saeot\saeot.ini` / `%ProgramData%\saeot\saeot.ini`), 스크립트·문서 일괄 전환.

### 9.2 설정 영구 저장 및 기본값 복원
- **이중 위치 저장 (`saeot_config.cpp`)**: `%LOCALAPPDATA%\saeot\saeot.ini`와 `%ProgramData%\saeot\saeot.ini`에 렌더링·픽셀·`Enabled`·`Language` 동기 저장(일반 권한·재부팅 후 유지).
- **기본값 복원 (`ResetConfigToDefaults`)**: 설정 창 `기본값 복원` 버튼, 트레이 메뉴, CLI(`saeot_cli reset`)에서 폰트·픽셀 설정을 기본값(`균형 그레이스케일 · Balanced`)으로 복원(언어 유지).

### 9.3 확장형 다국어 (i18n) 시스템 (`src/common/saeot_i18n.h/.cpp`, `lang/*.lang`)
- `ko`/`en` 기본 내장 + 실행/사용자 폴더 `lang\*.lang` UTF-8 자동 스캔으로 재컴파일 없이 언어 확장.
- `Language=auto` Windows UI 언어 자동 감지, 설정 창 드롭다운 및 `saeot_cli lang <auto|ko|en|...>` 실시간 전환.

### 9.4 x86 · x64 · ARM64 통합 빌드 환경 & 배포 파이프라인
- **네이티브 ARM64 훅 엔진 (`src/hook/saeot_hook_api.h`, `src/hook/arm64_hook.cpp`)**: 외부 의존성 0개 AArch64 인라인 트램펄린 백엔드 구현.
- **빌드·배포 자동화**: `scripts/setup-build-env.ps1`, `scripts/build.ps1 -Arch all -Package`(`dist\releases\*.zip` + `SHA256SUMS.txt`), GitHub Actions(`.github/workflows/build-release.yml`, `pages.yml`).
- **GitHub Pages (`docs-site/`)**: 한/영 전환, 라이트/다크 테마, GitHub Releases API(x64/ARM64/x86) 다운로드 카드, 실시간 **GitHub Star History** 차트.

### 9.5 v1.4.0 최종 검증 결과
- **자동화 테스트 (`dist\saeot_tests.exe`)**: **92 PASSED, 0 FAILED** (설정 영속화, 기본값 복원, `ko`/`en`·외부 `.lang` 로드/폴백, 150% DPI, 픽셀 모드, SEH 0건)
- **의존성 감사**: 코어 DLL 5개(`GDI32`, `USER32`, `ADVAPI32`, `SHELL32`, `KERNEL32`)만 의존 — **외부 DLL 0개**.

---

## 10. v1.4.1 개선: Google Chrome · Microsoft Edge · WebView2 (Skia + CIG 렌더러) 폰트 렌더링 전면 지원 (`2026-12-09`)

### 10.1 원인 분석
1. **Chrome CIG(`RendererCodeIntegrity`) + `Avalon.Graphics` 미동기화**: Chrome 118+ 렌더러는 `MicrosoftSignedOnly` CIG로 비서명 DLL을 차단. `HKCU\Software\Microsoft\Avalon.Graphics\<DISPLAY*>` 미조정으로 Chrome 132+ 페이지가 저대비(`EnhancedContrastLevel=50`)·고감마(`2200`) 회색 텍스트로 출력됨.
2. **DirectWrite `RenderingParams` 저대비 및 `SHARED` 팩토리·`GetRecommendedRenderingMode` 누락**:
   - `CreateSaeotRenderingParamsFromFactory0`가 `(darkTextContrast - 1.0) * 0.6 = 0.27f`(Windows 기본 `0.50f` 미만)를 반환하고 `CreateCustomRenderingParams0..3`가 대비를 미보정.
   - `InstallDirectWriteHooks()`가 `ISOLATED`만 프로빙하고 `IDWriteFontFace*::GetRecommendedRenderingMode`를 미후킹해 소형·한글 폰트가 `GDI_CLASSIC`/`ALIASED`로 강등되었으며 125%/150% DPI 분수 Y 반올림 점프 발생.

### 10.2 구현 내역
- **`src/common/saeot_shared.h`**: `ComputeDirectWriteEnhancedContrast()`, `ComputeDirectWriteGrayscaleContrast()`, `ComputeDirectWriteClearTypeLevel()` 추가(ABI 80바이트 유지).
- **`src/engine/macos_freetype_engine.h/.cpp`**: `RasterizeGlyph()` 1/4px 수직 서브픽셀 보정(`fractionalY`, `+1px` 자리올림) 및 `GlyphCacheKey::subpixelPhaseY`.
- **`src/hook/dwrite_hook.cpp`**:
  - `DWRITE_FACTORY_TYPE_SHARED` + `ISOLATED` 동시 프로빙·스레드 안전 멀티 VTable 후킹.
  - SDK `10.0.26100.0` 슬롯 기반 `IDWriteFontFace{,1,2,3}::GetRecommendedRenderingMode`(슬롯 `15`, `27`, `34`, `44`) 후킹으로 소형/한글 `NATURAL_SYMMETRIC` + `GridFitMode` 유지.
  - `CreateRenderingParams`, `CreateMonitorRenderingParams`, `CreateCustomRenderingParams0..3`, `GetAlphaBlendParams` 보정 및 `SaeotGlyphRunAnalysis` 분수 Y 적용.
- **`src/common/saeot_safety.h/.cpp`, `src/service/main.cpp`, `src/tray/main.cpp`, `src/cli/main.cpp`, `scripts/restore-native.ps1`**: 활성 모니터(`EnumDisplayDevicesW`) `HKCU\Software\Microsoft\Avalon.Graphics\<DISPLAY*>`(`GammaLevel`, `EnhancedContrastLevel`, `GrayscaleEnhancedContrastLevel`, `ClearTypeLevel`, `PixelStructure`, `TextContrastLevel`) 및 `SPI_SETFONTSMOOTHING*` 동기화·백업·복원.
- **`src/service/injector.cpp`**: `GetProcessMitigationPolicy(ProcessSignaturePolicy)`로 CIG(`MicrosoftSignedOnly`/`StoreSignedOnly`) 사전 스킵(탭 크래시 `STATUS_INVALID_IMAGE_HASH` 차단), Edge Startup Boost(`msedge.exe`)·WebView2(`msedgewebview2.exe`)·PWA 프록시(`msedge_proxy.exe`/`chrome_proxy.exe`)·`whale.exe`/`arc.exe` 능동 탐지(`IsProactiveChromiumHost`).
- **`src/common/saeot_safety.cpp`**: `BroadcastSystemFontRefresh()`에 `SPI_SETFONTSMOOTHINGTYPE`·`SPI_SETFONTSMOOTHINGCONTRAST` 추가.

### 10.3 검증 결과
- **빌드**: x64 + x86 Release 0 경고 0 에러 (`saeot_hook64.dll` 핫스왑)
- **자동화 테스트 (`dist\saeot_tests.exe`)**: **102 PASSED, 0 FAILED** (`SHARED` 팩토리 대비/감마, `GetRecommendedRenderingMode` 12px `NATURAL_SYMMETRIC` 승격, `SkScalerContext_DW` 125% DPI `(dx,dy)`, 분수 Y 자리올림, `Avalon.Graphics` 매핑, SEH 0건)
- **의존성 감사**: 코어 DLL 5개(`GDI32`, `USER32`, `ADVAPI32`, `SHELL32`, `KERNEL32`)만 의존 — **외부 DLL 0개**.

---

## 11. v1.4.2 심층 해결: 크로미움 계열 브라우저(Chrome·Edge·Brave·Vivaldi·Opera·Whale·Arc·Electron·WebView2) 렌더링 근본 수정 (`2026-12-09`)

### 11.1 근본 원인 분석
1. **`Avalon.Graphics` 감마 방향 반전 및 대비 상한 클램프 (CIG 렌더러 핵심)**:
   - DirectWrite/Skia의 `GammaLevel`은 **낮을수록** 어두운 텍스트가 진해지고 **높을수록** 얇아짐. 기존 `cfg.gamma * 1000` 기록으로 `Balanced(1800)`·`Strong(1950)`이 Windows 기본(`1200`)보다 얇아졌고, `EnhancedContrastLevel` 상한 `1.0(100)` 고정으로 `Light`/`Balanced`/`Strong` 차이가 미미했음.
2. **Chromium LPAC 샌드박스(`S-1-15-2-2`) 및 Mandatory Integrity Label 누락**:
   - Chrome/Edge/WebView2 샌드박스는 `ALL APPLICATION PACKAGES(S-1-15-2-1)` 대신 **LPAC(`ALL RESTRICTED APPLICATION PACKAGES`, `S-1-15-2-2`)**·Low/Untrusted 무결성 레벨 사용. ACL·`Global\SaeotSharedControl_v1` SDDL에 `S-1-15-2-2` 및 `S:(ML;;NW;;;S-1-16-0)` 누락.
3. **DirectWrite 단일 VTable 훅·합성 이탤릭(`m21 != 0`) 탈락·Skia 이중 대비 증폭·스트림 단일 읽기 한계**:
   - 메서드당 1개 VTable만 후킹해 `SHARED`/`ISOLATED`·`@font-face` 구현 누락, 수평 전단(`DWRITE_MATRIX::m21 != 0`) 네이티브 폴백, Skia 자체 감마 프리블렌드 위 `ShapeDirectWriteAlpha` 중복 적용.
4. **신규 탭 10초 지연 주입 및 일시 실패 영구 캐시**: 10초 주기 대기로 `SkStrikeCache` 선점, 일시 실패 PID 영구 제외, 지연 부착 시 `HWND_MESSAGE`(`gfx::SingletonHwnd`) 캐시 무효화 누락.

### 11.2 구현 내역
- **`src/common/saeot_shared.h/.cpp`**:
  - `CreateAppContainerReadableSD`에 `S-1-15-2-2`(LPAC) 및 `S:(ML;;NW;;;S-1-16-0)`/`LW` Mandatory Label(No-Write-Up)·단계적 폴백 추가.
  - `ComputeAvalonGammaForConfig()`, `ComputeAvalonEnhancedContrastForConfig()`, `ComputeAvalonGrayscaleContrastForConfig()` 및 `SaeotSharedControl::cigProtectedProcesses` CIG 텔레메트리 추가.
- **`src/common/saeot_safety.h/.cpp`, `scripts/install.ps1`**:
  - `GrantAppContainerReadExecuteAcl()`·`install.ps1`에서 `S-1-15-2-1` + `S-1-15-2-2` 이중 부여.
  - `ComputeAvalonParamsForConfig()`를 `Light(1562) > Classic(1494) > Balanced(1421) > Strong(1256)` 단조 감마 + `EnhancedContrastLevel(0..400)`/`GrayscaleEnhancedContrastLevel(0..400)` 전 범위 보정 + `Aliased 1-bit` 시 `SPI_SETFONTSMOOTHING = FALSE`로 수정.
  - `EnumerateTargetAvalonDisplays()`의 `DISPLAY1` 보장 및 `BroadcastSystemFontRefresh()`에 `SPI_SETFONTSMOOTHINGORIENTATION`·빈 `WM_SETTINGCHANGE` 추가.
- **`src/engine/macos_freetype_engine.h/.cpp`, `src/hook/dwrite_hook.cpp`, `src/hook/dllmain.cpp`**:
  - `VTableSlotTable`(메서드당 최대 4 VTable) + 락-프리 `IDWriteFontFace` VTable 자동 감지.
  - `DWRITE_MATRIX::m21` 수평 전단(`skewX`, `GlyphCacheKey::skewQuant`)으로 합성 이탤릭/기울임 FreeType 렌더링.
  - `IDWriteFontFileStream` 256KB 청크 리더, `IsSkiaChromiumProcess()`의 `ShapeDirectWriteAlpha` 이중 증폭 제거, 지연 부착 시 `EnumWindows` + `HWND_MESSAGE`(`SingletonHwnd`) `WM_SETTINGCHANGE` 플러시.
- **`src/service/injector.h/.cpp`, `src/service/main.cpp`, `src/cli/main.cpp`, `src/common/saeot_i18n.cpp`**:
  - 전 크로미움/Electron 호스트(`chrome`, `msedge`, `msedgewebview2`, `brave`, `opera`, `vivaldi`, `whale`, `arc`, `chromium`, `thorium`, `comet`, `dia`, `electron`, `code`, `cursor`, `discord`, `slack`, `notion`, `obsidian`, `teams`, `spotify`) 능동 탐지, 일시 실패 2회 재시도, `EVENT_OBJECT_NAMECHANGE` 탭 전환 감지 + 2초 동기화, `saeot_cli status` CIG 출력.

### 11.3 검증 결과
- **빌드**: x64 + x86 Release 0 경고 0 에러 (`saeot_hook64.dll` 핫스왑)
- **자동화 테스트 (`dist\saeot_tests.exe`)**: **108 PASSED, 0 FAILED** (Avalon Light→Balanced→Strong 단조 가중치·Aliased 스무딩 해제, `cigProtectedProcesses` IPC, 합성 이탤릭 `m21=-0.25` FreeType·`GetRecommendedRenderingMode` 승격, `IDWriteInMemoryFontFileLoader` `@font-face`, SEH 0건)
- **의존성 감사**: 코어 DLL 5개(`GDI32`, `USER32`, `ADVAPI32`, `SHELL32`, `KERNEL32`)만 의존 — **외부 DLL 0개**.

---

## 12. v1.4.3 개선: P4V(Qt 5/6 · QtWebEngine) 및 유사 데스크톱 앱 전면 지원 (`2026-12-09`)

### 12.1 근본 원인 분석
1. **GDI `GetGlyphOutlineW/A` 미후킹 (Qt GDI/OpenGL/D3D/CAD/Java AWT)**: `FE_FONTSMOOTHINGSTANDARD`에서 Qt `QWindowsFontEngine::alphaMapForGlyph`가 `GetGlyphOutlineW(..., GGO_GRAY8_BITMAP | GGO_GLYPH_INDEX, ...)`로 알파맵을 직접 캐싱해 P4V·OBS·Wireshark·VirtualBox·VLC·Qt Creator가 네이티브 GDI로 우회됨.
2. **GDI `GM_ADVANCED` `XFORM` 및 `lfWidth != 0` 거부**: Qt `drawGDIGlyph`의 High-DPI(125%/150%/200%)·이탤릭·서브픽셀 `SetWorldTransform`과 `lfWidth != 0` 폰트를 기존 `gdi_hook.cpp`가 폴백.
3. **전이적 DLL 지연 로드 누락 (`qwindows.dll`/`wpfgfx` → `dwrite.dll`)**: `Hook_LoadLibraryExW`가 직접 로드 경로명만 검사해 Qt(`platforms\qwindows.dll`·`Qt6Gui.dll`), WPF(`wpfgfx_*.dll`), WinForms(`System.Drawing`)의 전이적 `dwrite`/`d2d1`/`gdiplus`/`usp10` 로드 누락.
4. **대형 DLL 로더 락 인젝션 레이스 및 헤드리스 자식 렌더러 미탐지**: `p4v.exe` 초기 `Qt6WebEngineCore.dll` 1.5초+ 로더 락 점유 시 `InjectDllSameArch` 타임아웃 후 조기 `VirtualFreeEx`·성공 오마킹; `QtWebEngineProcess.exe`·`jcef_helper.exe`·`obs-browser-page.exe`·`steamwebhelper.exe`·CEF 누락.
5. **`IDWriteBitmapRenderTarget::DrawGlyphRun` 미후킹 및 캐시 무효화 부족**: RichEdit·Office/Outlook·Scintilla의 `CreateBitmapRenderTarget` 32비트 DIB 경로가 `CreateGlyphRunAnalysis`를 우회했고 지연 부착 시 `WM_FONTCHANGE` 미전송.

### 12.2 구현 내역
- **`src/hook/gdi_hook.h/.cpp`, `src/engine/macos_freetype_engine.h/.cpp`**:
  - `gdi32full.dll` + `gdi32.dll` `GetGlyphOutlineW/A` 후킹(`GGO_GRAY8/4/2_BITMAP`·`GGO_BITMAP`·`GGO_GLYPH_INDEX`·`MAT2`+`XFORM`·4바이트 stride·`GGO_METRICS` `gmCellIncX/Y` 보존, `GGO_NATIVE`/`GGO_BEZIER` 패스스루).
  - `RenderGdiTextCore_Impl`에서 `GM_ADVANCED` `XFORM`(RAII `WorldTransform` 복원) 및 `lfWidth != 0`(OS/2 `xAvgCharWidth` 종횡비 `0.4~2.5`) 지원.
- **`src/hook/dwrite_hook.h/.cpp`**:
  - `IDWriteBitmapRenderTarget::DrawGlyphRun`(slot 3)·`IDWriteBitmapRenderTarget1::SetTextAntialiasMode`(slot 12) 후킹으로 32비트 DIB 직접 FreeType 합성·`blackBoxRect` 출력.
  - `DetectSkiaChromiumProcess()`에 `qtwebengineprocess.exe`, `jcef_helper.exe`, `obs-browser-page.exe`, `steamwebhelper.exe`, `cefclient.exe`, `cefsimple.exe`, `nw.exe`, `webviewhost.exe` 추가.
- **`src/hook/dllmain.cpp`, `src/hook/d2d_gdiplus_hook.h/.cpp`**:
  - `Hook_LoadLibraryExW` 전이적 로드 후 `dwrite`/`d2d1`/`gdiplus`/`usp10` 미설치 훅 자동 설치(TLS 재진입 가드).
  - `RefreshCurrentProcessFontCachesIfNeeded()`에서 `WM_SETTINGCHANGE(SPI_SETFONTSMOOTHING / SPI_SETFONTSMOOTHINGTYPE)` + `WM_FONTCHANGE` 전송.
- **`src/service/injector.h/.cpp`, `src/service/main.cpp`, `src/common/saeot_config.cpp`**:
  - `InjectDllSameArch` 대기 3500ms, `WAIT_OBJECT_0` 완료 시에만 `VirtualFreeEx`·모듈 로드 검증, 타임아웃 재시도(`kMaxRetryAttempts = 4`).
  - `EVENT_OBJECT_CREATE` 조기 WinEvent 훅(`IsPidSettled()` 필터), GUI 자식 프로세스 자동 탐지(`HasGuiOrFontRenderingModuleLoaded`), `p4.exe`/`svn.exe`/`hg.exe` 제외.

### 12.3 검증 결과
- **빌드**: x64 + x86 Release 0 경고 0 에러 (`saeot_hook64.dll` 핫스왑)
- **자동화 테스트 (`dist\saeot_tests.exe` x64 & `dist\x86\saeot_tests.exe` x86)**: **119 PASSED, 0 FAILED** *(Session 0 DWM 타이틀바 1건 스킵, 대화형 120/120; `GetGlyphOutlineW/A`·150% `MAT2`·`GGO_BITMAP`/`GGO_NATIVE`, `GM_ADVANCED` `XFORM`, `lfWidth != 0`, `IDWriteBitmapRenderTarget::DrawGlyphRun`, `p4`/`p4v`/`qtwebengineprocess` 정책, SEH 0건)*

---

## 13. v1.4.4 개선: 시스템 설치 폰트 EBDT 내장 비트맵 무시 렌더링 옵션 추가 (`2026-12-09`)

### 13.1 배경 및 설계 원칙
- 시스템 폰트(`calibri.ttf`, `cambria.ttc`, `cour.ttf`, `lucon.ttf`, `gulim.ttc`, `batang.ttc`, `msgothic.ttc`, `simsun.ttc`, `simsunb.ttf` 등)의 내장 비트맵(`EBDT`/`EBLC`/`EBSC`/`bdat`/`bloc`)이 소형 크기에서 거친 1비트 강등·앨리어싱을 유발.
- **Zero System File Modification** 원칙 준수: `C:\Windows\Fonts` 무수정, 전 계층 런타임 토글 구현(컬러 이모지 `CBDT`/`CBLC`/`COLR`/`sbix` 보존).

### 13.2 구현 내역
- **공유 ABI · INI · 스캐너 (`src/common/saeot_shared.h`, `src/common/saeot_config.h/.cpp`)**:
  - `SaeotConfig::reserved[1]` → `uint32_t ignoreEmbeddedBitmaps`(기본 `1`, `sizeof(SaeotConfig) == 80` ABI 유지), `saeot.ini` `[Rendering] IgnoreEmbeddedBitmaps` 영속화.
  - SFNT/TTC 헤더 파서 `InspectFontFileForEbdt()` 및 `%WINDIR%\Fonts`·`%LOCALAPPDATA%\Microsoft\Windows\Fonts` 스캐너 `EnumerateSystemEbdtFonts()`(컬러 폰트 제외).
- **FreeType 엔진 (`src/engine/macos_freetype_engine.h/.cpp`)**:
  - `FaceHasEbdtTables` 감지, `GlyphCacheKey::ignoreEbdt` 추가·전환 시 캐시 플러시.
  - `ignoreEmbeddedBitmaps == 1`: `FT_LOAD_NO_BITMAP` 무힌팅+스템 다크닝 벡터 렌더링 / `== 0`: `±0.75px` 스트라이크 `FT_Select_Size`(`MONO`/`GRAY2`/`GRAY4`/`GRAY`) 언패킹(`isEmbeddedBitmap = true`), 광학 커브 생략.
- **DirectWrite & GDI 마스킹 (`src/hook/dwrite_hook.cpp`, `src/hook/gdi_hook.cpp`)**:
  - DirectWrite `IDWriteFontFace::TryGetFontTable`(slot 12)로 `EBDT`/`EBLC`/`EBSC`/`bdat`/`bloc` `*exists = FALSE` 마스킹 및 `ALIASED`/`GDI_CLASSIC`/`GDI_NATURAL` → `NATURAL_SYMMETRIC` 승격.
  - GDI `gdi32full.dll` + `gdi32.dll` `GetFontData` 후킹으로 해당 태그에 `GDI_ERROR` 반환.
- **GUI · CLI · 다국어 (`src/tray/main.cpp`, `src/cli/main.cpp`, `src/common/saeot_i18n.cpp`, `lang/ko.lang`, `lang/en.lang`)**: Row 4 `EBDT 내장 비트맵 무시 (부드러운 벡터 렌더링)` 체크박스(`kCtrlIgnoreEbdtChk`), 프리셋 변경 시 설정 보존, CLI `saeot_cli ebdt [on|off|list]`·`status` 표시.

### 13.3 검증 결과
- **빌드**: x64 + x86 Release 0 경고 0 에러 (`saeot_hook64.dll` 핫스왑)
- **자동화 테스트 (`dist\saeot_tests.exe` x64 & x86)**: **128 PASSED, 0 FAILED** *(Session 0 1건 스킵, 대화형 129/129; `InspectFontFileForEbdt`, 실제 EBDT 폰트 FreeType ON/OFF, GDI `GetFontData('EBDT')`, DirectWrite `TryGetFontTable('EBDT')`, INI·`ResetConfigToDefaults`, SEH 0건)*
- **CLI 스캔 (`saeot_cli ebdt list`)**: `calibri.ttf` 4종, `cambria.ttc`/`cambriab.ttf`, `cour.ttf`, `lucon.ttf`, `simsunb.ttf` 등 **9개 EBDT/EBLC 폰트** 탐지.

---

## 14. v1.4.5 버그 수정: Edge · Chrome · Chromium 계열 EBDT 내장 비트맵 무시 미동작 근본 해결 (`2026-12-09`)

### 14.1 원인 분석
1. **CIG(`RendererCodeIntegrity`) 렌더러의 `C:\Windows\Fonts` 원본 EBDT 직접 로드**: `--type=renderer`는 `MicrosoftSignedOnly`로 훅 DLL 불가. 브라우저 프로세스(`DWriteFontProxyImpl::AddFilesForFont` / `FontDataServiceImpl`)가 `IDWriteLocalFontFileLoader::GetFilePathFromKey`로 반환한 `C:\Windows\Fonts` 원본 경로를 렌더러가 직접 읽어 `EBDT`/`EBLC`·비-`GASP_DOGRAY` `gasp`로 1비트 렌더링.
2. **후킹된 Chromium/Electron/WebView2 지연 VTable 훅 및 `ALIASED` 누락**: `HookFontFaceVTableIfNew()`가 `CreateGlyphRunAnalysis()` 이후에만 실행되어 `TryGetFontTable`/`GetRecommendedRenderingMode` 초기 호출을 놓쳤고, `CreateGlyphRunAnalysis2/3`이 `DWRITE_RENDERING_MODE_ALIASED`를 미처리.

### 14.2 구현 내역
- **Zero System File Modification EBDT 제거 미러 캐시 (`src/common/saeot_config.h/.cpp`)**:
  - `StripEbdtFromSfntBuffer()`: 원본 무수정, 단일 TTF/OTF·멀티페이스 TTC의 `EBDT`/`EBLC`/`EBSC`/`bdat`/`bloc`(및 `DSIG`) 제거, `gasp` `GASP_DOGRAY | GASP_SYMMETRIC_SMOOTHING` 정규화, 테이블·`head.checkSumAdjustment` 재계산(컬러 이모지 `CBDT`/`CBLC`/`COLR`/`sbix`/`SVG `·비트맵 전용 폰트 보호).
  - `EnsureEbdtStrippedFontCopy()` / `VerifyStrippedEbdtMirrorFile()` / `InspectSystemEbdtMirrorStatus()` / `RebuildSystemEbdtCache()`: `%ProgramData%\saeot\ebdt_cache\`(폴백 `%LOCALAPPDATA%\saeot\ebdt_cache\`) 원자적 캐싱·검증, AppContainer(`S-1-15-2-1`)+LPAC(`S-1-15-2-2`) ACL 부여, 고아 캐시 정리.
- **Chromium/Edge `DWriteFontProxyImpl`·`FontDataServiceImpl` 인터셉션 (`src/common/saeot_shared.h`, `src/hook/hook_state.h/.cpp`, `src/hook/dwrite_hook.cpp`)**:
  - `IDWriteLocalFontFileLoader::CreateStreamFromKey`(slot 3), `GetFilePathLengthFromKey`(slot 4), `GetFilePathFromKey`(slot 5) 후킹: `ignoreEmbeddedBitmaps == 1` 시 `ebdt_cache` 미러로 리다이렉트 → `DWriteFontProxyImpl`의 `custom_font_path_set` → `base::File` Mojo IPC로 **CIG 렌더러에도 EBDT 없는 폰트 공급**(`== 0` 즉시 원복, `generation` 변경 시 무효화).
  - `SaeotSharedControl` 텔레메트리(`ebdtTotalFonts`, `ebdtCachedMirrors`, `totalEbdtMirrorRedirects`) 추가(`SaeotConfig` 80바이트 유지).
  - `IDWriteFactory::CreateFontFace`(slot 9) 직후 `TryGetFontTable`·`GetRecommendedRenderingMode` 선행 후킹, `CreateGlyphRunAnalysis2/3` `ALIASED` 시 `1x1` 계약 유지 + `NATURAL_SYMMETRIC`·`GRAYSCALE` 승격.
- **미러 상태 UI · 갱신 버튼 · 선제 캐싱 (`src/service/main.cpp`, `src/tray/main.cpp`, `src/cli/main.cpp`, `src/common/saeot_i18n.cpp`, `lang/*.lang`)**:
  - 서비스 기동·`saeot_cli install` 시 EBDT 폰트 선제 캐싱·게시.
  - 설정 창 컬러 상태 바(초록 `● 유효·활성`+리다이렉트 수 / 주황 `● 점검 필요` / 회색 `● 대기`), `미러 갱신` 버튼, `폰트별 미러 확인...` 창, CLI `status`·`ebdt list|cache|refresh`.

### 14.3 검증 결과
- **빌드**: x64 + x86 Release 0 경고 0 에러, `v1.4.5-preview` ZIP + `SHA256SUMS.txt` 패키징
- **자동화 테스트 (`dist\saeot_tests.exe` x64 & x86)**: **146 PASSED, 0 FAILED** *(Session 0 1건 스킵; `IDWriteLocalFontFileLoader` ON/OFF·`totalEbdtMirrorRedirects`, `CreateGlyphRunAnalysis3(ALIASED)` 1x1 그레이스케일, 고아 정리·유효성, 비후킹 CIG DirectWrite의 TTF/TTC EBDT 제거 로드·글리프 수 일치, SEH 0건)*
- **의존성 감사**: 코어 DLL 5개(`GDI32`, `USER32`, `ADVAPI32`, `SHELL32`, `KERNEL32`)만 의존 — **외부 DLL 0개**.

---

## 15. v1.4.6 개선: 일반화된 GUI/폰트 엔진 자동 탐지, `CreateProcess` 조기 주입(`QueueUserAPC`), 일괄 훅 고속화 및 프로세스 진단 CLI (`2026-12-09`)

### 15.1 원인 분석 (`p4v` 정상 적용 vs `p4merge` 등 고속 기동·자식 앱 미적용)
1. **비동기 지연 주입 레이스 + 58회 개별 스레드 정지**:
   - `saeot_svc.exe`의 `EVENT_OBJECT_CREATE` 비동기(`WINEVENT_OUTOFCONTEXT`) 주입 + `DeferredInitThread` 58회 개별 `MH_EnableHook()`(매회 전체 스레드 정지)에 30~150ms 소요.
   - `p4v.exe`는 초기화에 수 초 걸려 훅이 먼저 부착되나 `p4merge.exe`처럼 수십 ms 내 그려 `QTextureGlyphCache`를 채우는 경량 GUI 앱은 훅 전 네이티브 글리프가 캐싱됨.
2. **하드코딩 목록 · 재시도 조기 소진 · 32비트 타임아웃 불일치**: 33종 `.exe` 하드코딩 의존, 연속 `EVENT_OBJECT_CREATE` 백오프 누락으로 재시도 4회 수 ms 내 소진, `InvokeHelper32Inject`(`2500ms`) < `InjectDllSameArch`(`3500ms`).
3. **누락 경로**: `LdrLoadDll`/delay-load, Windows App SDK `DWriteCore.dll`, Qt `IDWriteGdiInterop::CreateFontFaceFromHdc`, Factory0 `CreateGlyphRunAnalysis(ALIASED)` EBDT 승격, GDI `MS Shell Dlg 2` → `GetTextFaceW`, `StringFormat` 포함 단일행 `GdipDrawString`.

### 15.2 구현 내역 (하드코딩 없는 일반화 아키텍처)
- **PE 서브시스템 & 렌더링 모듈 분류기 (`src/common/saeot_process_probe.h/.cpp`)**:
  - `QueryExecutablePeInfo()`: 경로 캐시 기반 DOS/PE 판독(`IMAGE_SUBSYSTEM_WINDOWS_GUI`/`CUI`, `x64`/`x86`/`ARM64`).
  - `ClassifyProcessRenderingModules()`: GDI, DirectWrite/DWriteCore, Direct2D, GDI+, Qt 5/6(`qt*gui`/`qwindows`/`qt*webengine`), Chromium/Skia/CEF/WebView2, WPF, Java/AWT, 외부 FreeType, GTK/Flutter/SDL 자동 분류.
  - `IsCurrentProcessSkiaChromiumRuntime()`: 33종 `.exe` 목록 제거, 로드 모듈·메인 export(`GetHandleVerifier`/`IsSandboxedProcess`)로 런타임 식별.
- **GUI 자식 선행 주입 (`src/hook/process_hook.h/.cpp`)**: 후킹된 부모(`explorer.exe`, `p4v.exe`, IDE)의 `CreateProcessW/A`를 후킹해 동일 아키텍처 비제외 GUI 자식을 `CREATE_SUSPENDED`로 생성, `WinMain`/`QApplication` 전(`LdrpInitializeProcess -> NtTestAlert`) `QueueUserAPC(LoadLibraryW)` 선행 로드(CUI·제외·CIG·샌드박스 우회).
- **일괄 훅 고속화 · `LdrRegisterDllNotification` · API 보강 (`src/hook/dllmain.cpp`, `saeot_hook_api.h`, `arm64_hook.cpp`, `dwrite_hook.h/.cpp`, `gdi_hook.cpp`, `d2d_gdiplus_hook.cpp`, `titlebar_hook.cpp`)**:
  - x86/x64·ARM64 `MH_QueueEnableHook`/`MH_ApplyQueued` 단일 정지(~1~2ms) 일괄 활성화 + `DeferredInitThread` `THREAD_PRIORITY_HIGHEST`.
  - `ntdll!LdrRegisterDllNotification` + `QueueUserWorkItem`으로 지연 로드 `dwrite`/`DWriteCore`/`d2d1`/`gdiplus`/`usp10`·Chromium/Skia 즉시 후킹.
  - `DWriteCoreCreateFactory`, `CreateFontFaceFromHdc` 선행 프로빙, Factory0 `ALIASED` EBDT 승격, GDI `GetTextFaceW` 물리명 해소, `StringFormat` 단일행 `GdipDrawString`.
- **서비스 탐색 · 백오프 · 진단 CLI (`src/service/injector.h/.cpp`, `src/service/main.cpp`, `src/common/saeot_config.cpp`, `src/cli/main.cpp`, `src/common/saeot_i18n.cpp`)**:
  - 500ms 신규 GUI 델타 스윕, BFS 프로세스 트리, 지수 백오프(`250ms → 750ms → 2s → 5s`), 로더 락 중복 주입 방지, `helper32` 타임아웃 `5000ms`, 잠금화면/GPU 호스트(`lockapp.exe`, `taskhostw.exe`, `nvdisplay.container.exe`, `atieclxx.exe`) 제외.
  - `saeot_cli diagnose [필터]` 추가(아키텍처·PE·CIG·엔진·훅 상태 표).

### 15.3 검증 결과
- **빌드 & 패키징**: x64 + x86 Release 0 경고 0 에러, `v1.4.6-preview` ZIP + `SHA256SUMS.txt`
- **자동화 테스트 (`dist\saeot_tests.exe` x64 & x86)**: **156 PASSED, 0 FAILED** *(PE `GUI`/`CUI`, 모듈 분류, `cmd.exe` CUI 무간섭, `CreateProcessW` `QueueUserAPC` `main()` 전 선행 로드, SEH 0건)*
- **의존성 감사**: 코어 DLL 5개만 의존 — **외부 DLL 0개**.
- **실시간 서비스 검증**: 자동 적용 프로세스 **31개 → 66개**, 안전 폴백 0회.

---

## 16. v1.4.7 긴급 수정: Firefox 등 DirectWrite Factory0 `ALIASED` 및 샌드박스 EBDT 미러 오탐지로 인한 문자 누락 해결 (`2026-12-09`)

### 16.1 원인 분석
1. **DirectWrite Factory0 `CreateGlyphRunAnalysis(ALIASED)` `1x1` 계약 파손 (`src/hook/dwrite_hook.cpp`)**: Factory0은 `DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE` 파라미터가 없어 `ALIASED`→`NATURAL_SYMMETRIC` 변환 호출 시 원본이 `3x1` 슬롯을 생성하고 `m_prefer1x1 = false`로 덮어씀 → `DWRITE_TEXTURE_ALIASED_1x1` 호출자(Firefox 등)에 빈 `{0,0,0,0}` 바운드 반환.
2. **Firefox Chromium export 오탐지 및 샌드박스 EBDT 리다이렉트 (`src/common/saeot_process_probe.cpp`, `src/hook/dwrite_hook.cpp`)**: `firefox.exe`가 내장 Chromium `sandbox/win`의 `GetHandleVerifier`/`IsSandboxedProcess`를 export(`mozglue.dll` 동반)해 Chromium으로 오인 → 콘텐츠 샌드박스 내 `ebdt_cache` 리다이렉션으로 EBDT 폰트 로드 차단.

### 16.2 수정 내역
- **`src/hook/dwrite_hook.cpp`**: Factory0 `TagCreateAnalysis0` 원본 호출 시 `ALIASED` 유지(`1x1` 슬롯 보존 + FreeType 그레이스케일), `SaeotGlyphRunAnalysis` 생성자 `m_prefer1x1 = true` 보호.
- **`src/common/saeot_process_probe.h/.cpp`**: `IsGeckoFirefoxRuntime()`(`mozglue.dll`/`xul.dll`) 제외, Electron 판별 시 동반 리소스(`ffmpeg.dll`, `vk_swiftshader.dll`, `libGLESv2.dll`, `icudtl.dat`) 검증, `IsCurrentProcessChromiumBrowserForEbdtRedirect()` 분리(샌드박스 `IsCurrentProcessSandboxed()`·Firefox 차단).
- **`src/hook/process_hook.cpp` & `src/hook/d2d_gdiplus_hook.cpp`**: 호출자 지정 `CREATE_SUSPENDED`에 `QueueUserAPC` 미개입, GDI+ `HotkeyPrefix`+`&` 네이티브 폴백.
- **`tests/saeot_tests.cpp`**: Factory0 `ALIASED` + `IgnoreEmbeddedBitmaps=1` `ALIASED_1x1` 회귀 추가.

### 16.3 검증 결과
- **빌드 & 패키징**: x64 + x86 + ARM64 Release 0 경고 0 에러, `v1.4.7-preview` ZIP + `SHA256SUMS.txt`
- **자동화 테스트 (`dist\saeot_tests.exe` x64 & x86)**: **157 PASSED, 0 FAILED** (SEH 0건)
- **의존성 감사**: 코어 DLL 5개만 의존 — 외부 DLL 0개.

---

## 17. v1.4.8 긴급 수정: Sublime Text / Sublime Merge 등 `IDWriteBitmapRenderTarget::DrawGlyphRun` 글자 완전 미표시 해결 (`2026-12-09`)

### 17.1 원인 분석
1. **`GetObjectW(DIBSECTION)` `biHeight` 부호 정규화로 상하 반전 + 오프스크린 렌더링 (`src/hook/dwrite_hook.cpp`)**:
   - Win32 `GetObjectW`는 탑다운(`biHeight < 0`) DIBSection에도 `ds.dsBmih.biHeight`를 항상 양수(`+H`)로 반환.
   - `IDWriteBitmapRenderTarget`은 항상 32비트 탑다운 DIBSection이나 기존 `topDown = (biHeight < 0)`이 항상 `false`가 되어 `physY = bmpH - 1 - y`로 하단에 반전 기록.
   - **Sublime Text / Sublime Merge**(`direct_write_font::draw`)는 **2배 크기(`w*2 × h*2`)** 비트맵의 상단(`0..h-1`)만 읽어 아틀라스에 복사하므로 상단이 전부 `0x00000000`으로 남아 글자 미표시.
2. **GDI 배치 플러시 누락 & 검정 배경 `isTransparentArgb` 오탐지**: `FillRect(..., blackBrush)` 직후 `GdiFlush()` 누락 및 4모서리 `== 0u` 검사가 검정 배경을 투명 ARGB로 오인해 감마(`GetGamma()`) 대신 선형 프리멀티플라이드 블렌딩 적용.

### 17.2 수정 내역
- **`src/hook/dwrite_hook.cpp` (`TryDrawBitmapGlyphRun_Impl`)**: 탑다운 계약(`bits + y * stride`) 직접 참조, `bmBits` 접근 전 `GdiFlush()`, XRGB 불투명 계약에 맞춰 `isTransparentArgb` 분기 제거 및 `BlendGrayscaleBGRAWithLuma` 적용.
- **`tests/saeot_tests.cpp`**: 2배 크기 `IDWriteBitmapRenderTarget` + 검정 `FillRect` + 흰 `'T'` 회귀 추가(상단 `y=0..31`만 제로 프린지·하단 `y=32..63` 0픽셀·상단 가로획>하단 기둥 정방향 검증).

### 17.3 검증 결과
- **빌드**: x64 + x86 Release 0 경고 0 에러 (`saeot_hook64.dll`/`saeot_hook32.dll` 핫스왑)
- **회귀 테스트**: x64·x86 모두 `IDWriteBitmapRenderTarget::DrawGlyphRun writes upright top-down pixels in top half (Sublime Text 2x DIB regression)` PASS.

---

## 18. Windows Terminal 미표시·로그온 트레이 미표시·Open-Shell 검은 박스·타이틀바 이모지 애니메이션 동기화 해결 (`2026-12-09`)

### 18.1 원인 분석
1. **Windows Terminal (`wt.exe` / `WindowsTerminal.exe`) 실행 후 창 미표시**:
   - **원인 A (`dxgi.dll+0x46A74` `0xC0000005` 레이스)**: `Windows.UI.Xaml.dll`의 `CreateDXGIFactory1` 중 `InstallDirect2DHooks` 선행 `D2D1CreateFactory`+`CreateDCRenderTarget` 프로빙·즉시 해제가 DXGI 전역 상태와 충돌(`MainWindowHandle == 0`).
   - **원인 B (`OpenConsole.exe` & PE `.tls` `gs:[0x58]` NULL)**: `OpenConsole.exe` 제외 누락 + 함수-지역 `static`(`/Zc:threadSafeInit`)·`thread_local`이 조기 주입 스레드에서 `gs:[0x58]` NULL 역참조(`0xC0000005`) 유발.
2. **로그온 자동 실행 시 `saeot_tray` 아이콘 미표시**: `explorer.exe`(`Shell_TrayWnd`) 준비 전 `Shell_NotifyIconW(NIM_ADD)` 실패 미재시도·`TaskbarCreated` 미처리; 관리자 생성 `Global\SaeotSharedControl_v1`에 일반 사용자가 `Local\`로 분기되던 IPC 불일치.
3. **`Open-Shell Menu` Windows 설정 아이콘 검은 박스**:
   - **원인 A (32비트 GDI DIB 알파 오염)**: 제로-알파 XRGB DIB(`0x00000000`) `BkMode=OPAQUE` 채우기 시 `0xFF000000` 기록, 반투명 ARGB(`0 < A < 255`, Metro/Glass 스킨)에 `dstPx[3] = 255` 덮어쓰기 → `ImageList`/`CreateIconIndirect`/`StartMenuDLL`이 검은 박스로 해석.
   - **원인 B (`SYMBOL_CHARSET` `.notdef`)**: `Marlett`/`Wingdings`/`Webdings`/`Symbol`에서 `FT_ENCODING_UNICODE` 실패.
4. **레거시 타이틀바 이모지 전환 애니메이션 조기 표시**: 별도 `WS_POPUP | WS_EX_LAYERED` 창이 DWM 애니메이션(~250ms) 중 목표 `RECT`로 먼저 이동.

### 18.2 수정 내역
- **`src/hook/d2d_gdiplus_hook.cpp` & `src/common/saeot_config.cpp`**: 선행 `D2D1CreateFactory`/`CreateDCRenderTarget` 프로빙 제거 및 3개 생성 익스포트 `MH_QueueEnableHook` 배치 후킹, `openconsole.exe` `kMandatoryExcludes` 추가, `TryDrawGdiPlusTextViaMacOS` `SYMBOL_CHARSET` 패스스루.
- **`src/hook/hook_state.h/.cpp`, `dllmain.cpp`, `dwrite_hook.cpp`, `gdi_hook.cpp`, `saeot_process_probe.cpp`, `macos_freetype_engine.cpp`**: 싱글턴(`GetHookState()`, `GetGlobalEngine()`)·재진입 플래그를 파일 스코프 전역·Win32 `TlsAlloc`/`TlsGetValue`/`TlsSetValue`·4슬롯 락프리 `DibScratchPool`로 전환(`gs:[0x58]` 위험 제거).
- **`src/tray/main.cpp` & `src/common/saeot_shared.cpp`**: `TaskbarCreated` + `ChangeWindowMessageFilterEx(MSGFLT_ALLOW)`, `EnsureTrayIconAdded()` 500ms 재시도(`kTrayRetryTimerId`)·`NIM_MODIFY` 실패 재등록·`trayPid` 재동기화, `SharedControlHandle::CreateOrOpen` 기존 `Global\SaeotSharedControl_v1` 우선 `OpenFileMappingW`.
- **`src/hook/gdi_hook.cpp` & `src/engine/macos_freetype_engine.cpp`**: 32비트 `OBJ_MEMDC` DIBSection 알파 계약 4분류(제로-알파 `alpha=0` 보존, 반투명 ARGB `SRC_OVER`), `SYMBOL_CHARSET` GDI 패스스루·FreeType `FT_ENCODING_MS_SYMBOL` 폴백.
- **`src/hook/titlebar_hook.cpp`**: `OverlayWndProc` 추가, `WM_ENTERSIZEMOVE`/`WM_EXITSIZEMOVE`(0ms 추적) vs `SC_MAXIMIZE`/`SC_RESTORE`/`SC_MINIMIZE`·`ShowWindow`·비드래그 점프 감지 시 DWM 애니메이션(`260ms`, 비활성 시 `0ms`) 숨김 후 3단계 페이드인; x86 `ntdll!NtdllDefWindowProc_W` `FF 25` 간접 점프 추적(`user32!RealDefWindowProcW`).
- **`tests/saeot_tests.cpp`**: 제로-알파 DIB(`OPAQUE`), 반투명 ARGB(`0x80202020`), `SYMBOL_CHARSET`(Marlett), `openconsole.exe` 제외, 타이틀바 최대화 억제·복귀 회귀 추가.

### 18.3 검증 결과
- **빌드**: x64 + x86 Release 0 경고 0 에러
- **자동화 테스트 (`dist\saeot_tests.exe` x64 & x86)**: **166 PASSED, 0 FAILED**
- **실전 검증**: `wt.exe` 5회 연속 실행 **5/5 정상 표시**(크래시·행 0건), 32비트 DIB 프로브 `opaqueBlack=0`, `Marlett` 네이티브 일치.

---

## 19. v1.4.9 신규 기능: `conhost.exe` (`cmd` / `pwsh`) macOS 폰트 렌더링 및 풀컬러 이모지 지원 (`2026-12-10`)

### 19.1 배경 및 원인 분석
1. **제외 목록 차단**: `conhost.exe`/`openconsole.exe`가 `kMandatoryExcludes`에 포함되어 `cmd.exe`/`pwsh.exe` 창 미적용.
2. **`ConsoleWindowClass` PID 스푸핑**: `win32k`(`NtUserConsoleControl`)가 `GetWindowThreadProcessId()`를 실제 `conhost.exe` 대신 클라이언트(`cmd`/`pwsh`) PID로 반환해 일반 `EnumWindows`/WinEvent 탐지 불가.
3. **헤드리스 ConPTY 보호 & GDI/Uniscribe 특성**: 백그라운드 ConPTY도 PE `GUI`이므로 가시 창 선별 필요; `GdiEngine::_FlushBufferLines`는 ASCII에 `ExtTextOutW(..., ETO_IGNORELANGUAGE, lpDx)`, 한글/이모지에 `ScriptStringAnalyse(SSA_GLYPHS | SSA_FALLBACK, piDx)`→`ScriptStringOut`→`ScriptTextOut` 호출(순정 GDI는 단색 선화).

### 19.2 구현 내역
- **가시 콘솔 선별 탐지 (`saeot_config.h/.cpp`, `saeot_process_probe.h/.cpp`, `injector.cpp`, `service/main.cpp`, `process_hook.cpp`, `cli/main.cpp`)**:
  - `conhost.exe`/`openconsole.exe`를 `IsConsoleHostProcessName()` 가시성 게이팅으로 전환(`cmd`/`pwsh` 제외 유지).
  - `TH32CS_SNAPTHREAD` + `EnumThreadWindows` 기반 `HasVisibleConsoleWindow()`, `ResolveConsoleHostPidForWindow()`, `CollectVisibleConsoleHostPids()`, `EnumOwnProcessTopWindows()`로 **가시 `ConsoleWindowClass` 호스트만 인젝션**, 헤드리스 ConPTY 미주입(`diagnose`에 `HEADLESS`).
- **GDI/Uniscribe 콘솔 최적화 (`src/hook/gdi_hook.cpp`)**:
  - 물리 폰트 메타 + 54바이트 `'head'` 2차 캐시(`g_gdiFaceKeyByMeta`) 및 `Segoe UI Emoji` 제로카피 매핑으로 Uniscribe 임시 `HFONT` 12.9MB/11MB 반복 복사 제거.
  - GDI Variable Font(`Cascadia Mono Light`/`Bold`) `outTm.tmWeight` `wght` 자동 적용, 고정폭 셀(`lpDx`)/`tmHeight` 초과 컬러 이모지 비율 축소·중앙 정렬, `HasColorGlyph` 검증으로 터미널 기호(`─`, `❯`) 보존.
- **기실행 창 리프레시 & 테스트 (`dllmain.cpp`, `titlebar_hook.cpp`, `tests/saeot_tests.cpp`, `docs/*`, `docs-site/*`)**: `EnumOwnProcessTopWindows()` 즉시 갱신, 콘솔 게이팅·`ExtTextOutW`+`ScriptStringOut` 풀컬러 이모지 6항목 추가(총 **172항목**).

### 19.3 검증 결과
- **빌드 & 패키징**: x64 + x86 Release 0 경고 0 에러 (`v1.4.9-preview`)
- **자동화 테스트**: x64·x86 모두 **172 PASSED, 0 FAILED** (SEH 0건)
- **실전 `conhost.exe` 검증**: `diagnose conhost` 백그라운드 ConPTY 5개 `HEADLESS`·가시 창만 `HOOKED`, `pwsh`/`cmd` ASCII·한글·일반/ZWJ/스킨톤 이모지(`😀 🚀 🔥 🎉 ❤️ ✨ ✅ ⚡ ⭐ 👩‍💻 👍🏽 🫠 🫡 🫶 🦀`) 및 타이틀바 확인(`colorfulPx: 0 → 2900`).

---

## 20. v1.4.10 버그 수정: Open-Shell 우클릭 Explorer 교착(로더 락 데드락) 및 `conhost.exe` 타이틀바 드래그 추적 수정 (`2026-12-10`)

### 20.1 근본 원인 분석
1. **Open-Shell 우클릭 시 Explorer/Taskbar 재시작 (`AppHangB1`)**:
   - `Windows Defender\shellext.dll`의 정적 `gdiplus.dll` 로드 중 OS 로더 락(`LdrpLoaderLock`) ↔ `g_lazyHookMutex` AB-BA 데드락.
   - `OnLdrDllNotification("gdiplus.dll")` 워커(`LdrDeferredLazyHookWorker`)가 `g_lazyHookMutex` 보유 후 `GetProcAddress`/`MH_ApplyQueued()`에서 로더 락 대기, 동시에 메인 스레드가 `shellext!DllMain` 재귀 `LoadLibraryExW` → `TryInstallLazyModuleHooks()`에서 `g_lazyHookMutex` 대기.
2. **`conhost.exe` 드래그 시 타이틀바 미추적**: `ConsoleWindowProc`이 `WM_WINDOWPOSCHANGED`를 직접 처리하고 `DefWindowProcW` 미호출로 `0` 반환 → `DefWindowProc`만 감시하던 오버레이 좌표 미갱신.

### 20.2 수정 내역
- **로더 락 ↔ `g_lazyHookMutex` 데드락 차단 (`src/hook/hook_state.h/.cpp`, `src/hook/dllmain.cpp`)**:
  - TLS `LoadLibraryExW` 중첩 깊이(`GetLoadLibraryDepth`/`AdjustLoadLibraryDepth`)로 `DllMain` 내부 중첩 호출 스킵, 최외곽 종료 후 실행(`GetLastError()` 보존·`try_lock` 비블로킹 위임).
  - `Hook_LoadLibraryExW` 내부 스레드의 중복 `OnLdrDllNotification` 워커 억제, `LdrDeferredLazyHookWorker`는 `g_lazyHookMutex` 전 `ntdll!LdrLockLoaderLock`/`LdrUnlockLoaderLock`으로 진행 중 `LdrLoadDll` 완료 대기.
- **커스텀 `WM_WINDOWPOSCHANGED` 추적 (`src/hook/titlebar_hook.cpp`)**: 오버레이 부착 UI 스레드에 로컬 `WH_CALLWNDPROCRET`(`TitlebarCallWndRetProc`) 지연 설치(`WM_WINDOWPOSCHANGED`·`WM_ENTERSIZEMOVE`·`WM_EXITSIZEMOVE`·`WM_DESTROY` 추적), `WM_EXITSIZEMOVE` 최종 동기화, 크로스-스레드 `ShowWindow`/`SetWindowTextW/A` `kMsgOverlaySync` 위임.
- **회귀 테스트 (`tests/saeot_tests.cpp`)**: Part I(`DefWindowProcW` 우회 드래그 4항목)·Part J(`shellext`/`gdiplus` 전이 로드 데드락 1항목) 추가 — 총 **177항목**.

### 20.3 검증 결과
- **빌드 & 패키징**: x64 + x86 Release 0 경고 0 에러, `v1.4.10-preview` ZIP
- **자동화 테스트**: x64·x86 **177 PASSED, 0 FAILED** (SEH 0건)
- **실환경 검증**: `shellext.dll` 전이 로드 **10/10 통과**, `conhost.exe` 라이브 드래그 오차 **0px (`LIVE_CONHOST_DRAG_PASS`)**.

---

## 21. v1.4.11 실험적 버전 전환·분리형 진단 로깅·고도화 검사 창·배포 페이지 리뉴얼 및 `SystemSettings.exe` 크래시 해결 (`2026-12-12`)

### 21.1 배경 및 `SystemSettings.exe` 크래시 원인 분석
1. **실험적 버전 체계 & 구조화 진단**: 프리 릴리스 표기를 **실험적 버전(Experimental Version)**으로 전환, 암묵적 동의 약관 및 AI·개발자 친화 JSONL 진단 로깅/실시간 알림 구축.
2. **`SystemSettings.exe` `0xC0000005` 크래시 (`SystemSettings.DataModel.dll+0x10144`)**:
   - `settingsenvironmentdatabaseserver.cpp`는 `LoadLibraryExW(L"SettingsEnvironment.dll", nullptr, 0x4000)` 실패 시 `GetLastError() == ERROR_MOD_NOT_FOUND(126)`(`HRESULT 0x8007007E`)일 때만 `shell32.dll` 서수 `0x394` 폴백으로 `[rbx+0x58]` 초기화.
   - `Hook_LoadLibraryExW` 종료부 `AdjustLoadLibraryDepth(-1)` → `ReadHookTlsBits()`의 `TlsGetValue()`가 `TEB->LastErrorValue`를 `0`으로 덮어써 폴백이 생략되고 `[rbx+0x58]` `NULL` 역참조 발생.

### 21.2 수정 및 구현 내역
- **실험적 버전 & 사용자 약관 (`lang/ko.lang`, `lang/en.lang`, `saeot_i18n.cpp`, `cli/main.cpp`, `tray/main.cpp`, `scripts/install.ps1`, `build-release.yml`, `README.md`)**: 전 구간 **실험적 버전 (`Experimental Version`)** 통일, 로컬 전용 진단 로깅·암묵적 동의 약관 `saeot_cli terms` 및 설정 창 **[사용자 약관...]** 노출.
- **분리형 JSONL 진단 로깅 & 쉬운 해설 (`saeot_diag.h/.cpp`, `saeot_shared.h/.cpp`, `hook/*`, `service/*`, `cli/main.cpp`)**:
  - 전체 시도 `%ProgramData%\saeot\logs\saeot_diag.jsonl`, 경고/오류/예외(WARN/ERROR/FAULT)는 **`%ProgramData%\saeot\logs\saeot_errors.jsonl`** 분리(샌드박스 `%LOCALAPPDATA%\saeot\logs\` 폴백, 핫패스 중복 제거).
  - `SaeotSharedControl` v2(`Global\SaeotSharedControl_v2`)로 실패 실시간 알림 연동, `ExplainDiagFailureForUser()`로 Win32(`5`/`8`/`87`/`126`/`299`/`1455`), DirectWrite/COM(`0x80070005`, `0x88985000`~`0x8898500A`), SEH(`0xC0000005`/`0xC00000FD`) 한/영 해설(`saeot_cli logs [clear]`).
- **전용 EBDT 미러 · 진단 로그 검사 창 (`src/tray/main.cpp`)**:
  1. **폰트별 EBDT 미러 상태 (`ShowEbdtMirrorStatusDialog`)**: 상단 KPI 카드, `ListView`(`LVS_REPORT`), 상태 필터(`전체`/`준비됨`/`문제 있음`), 미러 갱신·폴더 열기·복사.
  2. **호환성 진단 로그 (`ShowDiagLogDialog`)**: 상단 배너·심각도 필터(`전체`/`치명적`/`오류`/`경고`), `ListView` + 하단 **오류 코드 쉬운 해설 카드**(의미·원인·권장 조치·원본 JSON), 폴더 열기·초기화·복사.
- **배포 페이지(`docs-site/`) 에디토리얼 리뉴얼 (`index.html`, `styles.css`, `app.js`)**: 과장된 템플릿 요소 제거, 오프화이트 페이퍼 톤·고대비 타이포그래피·표 중심 레이아웃, 실험적 버전·진단 로깅·약관 핵심 배치.
- **`SystemSettings.exe` 크래시 수정 — 전역 `LastErrorGuard` (`hook_state.h/.cpp`, `dllmain.cpp`, `titlebar_hook.cpp`, `process_hook.cpp`)**: `ReadHookTlsBits()`/`WriteHookTlsBits()` 및 훅 경로에 RAII `LastErrorGuard`(`GetLastError()`/`SetLastError()`) 적용해 호출 스레드 `LastError` 변조 차단.
- **회귀 테스트 (`tests/saeot_tests.cpp`)**: Part J `SettingsEnvironment.dll` `ERROR_MOD_NOT_FOUND(126)`·임의 `SetLastError()` 보존 2항목 + `[Test 12]` 분리 로깅·중복 제거·IPC 알림·한/영 해설·약관 16항목 — 총 **195항목**.

### 21.3 검증 결과
- **빌드**: x64 + x86 Release 0 경고 0 에러 (`v1.4.11-experimental`)
- **자동화 테스트 (`dist\saeot_tests.exe` x64 & x86)**: **195 PASSED, 0 FAILED** (`[Test 12]` 16/16, `LastError` 2/2, SEH 0건).

---

## 22. v1.4.12 진단 오류 로그(`saeot_errors.jsonl`) 25건 전량 해결: 커널 샌드박스 정책 감지·단명 CUI/종료 레이스 차단·핫스왑 ACL 유지 (`2026-12-12`)

### 22.1 실환경 `saeot_errors.jsonl` 원인 분석
1. **단명 CUI(`vswhere.exe`) 오주입 & 종료 레이스 (`17건`)**: `OnDesktopWindowEvent`가 비가시 COM 창(`OleMainThreadWndClass`)을 만든 CUI 도구에 `saeot_helper32.exe` 주입 → 10ms 내 종료 대상에 `ERROR_ACCESS_DENIED(5)`, `helper32` 종료 코드 `2`가 `ERROR_FILE_NOT_FOUND`로 오기록.
2. **Firefox 콘텐츠 커널 샌드박스(`IL=0x0` Untrusted + `Win32kLockdown`) 미감지 (`5건`)**: 비-CIG(`ProcessSignaturePolicy == 0`)이나 `USER_LOCKDOWN`(`SECURITY_MANDATORY_UNTRUSTED_RID`, `NULL SID`) + `DisallowWin32kSystemCalls = 1`로 커널이 DLL 로드 차단(실제 렌더링은 후킹된 부모·WebRender GPU가 수행).
3. **Chromium/Electron/Edge `LowerToken()` CIG 레이스 (`3건`)**: 사전 검사 직후 `LowerToken()`으로 `MicrosoftSignedOnly(Sig=0x5)`·`IL=0x0` 활성화 시 `LoadLibraryW == NULL`이 사후 재검사 없이 오류 기록.
4. **핫스왑 ACL 유실 & 동일 밀리초 로그 정렬**: `scripts\build.ps1` 복사 후 AppContainer/LPAC RX 미유지, `ReadRecentDiagFailures()` 동일 `ts` 역순 누락.

### 22.2 수정 내역
- **커널 샌드박스 정책 분류기 (`saeot_process_probe.h/.cpp`, `cli/main.cpp`)**: `QueryProcessKernelSandboxBlock()`으로 `CodeIntegrity`/`Win32kLockdown`/`UntrustedToken` 일반 감지(UWP AppContainer·Firefox GPU 허용), `saeot_cli diagnose`에 `SANDBOX (Lock)` 표기.
- **비가시 CUI 필터링·종료 레이스·`LowerToken()` 사후 재검사 (`service/main.cpp`, `injector.h/.cpp`, `helper32_main.cpp`)**: 비가시 `EVENT_OBJECT_CREATE`는 `ShouldInjectWindowEventPid()` 통과 대상만 주입, 구조화 `InjectOutcome`(`Succeeded`/`Failed`/`TargetExited`/`SandboxProtected`/`LoaderLockTimeout`)·`saeot_helper32` 종료 코드(`0`/`10`/`11`/`12`/`2`) 도입, 전후 대상 종료(`STILL_ACTIVE`/`WAIT_OBJECT_0`)·커널 샌드박스 전환 재검사.
- **핫스왑 ACL 보존 & 로그 정렬 (`scripts/build.ps1`, `injector.cpp`, `saeot_diag.cpp`)**: `Copy-ArtifactSafe` 직후 `*S-1-15-2-1:(RX)`·`*S-1-15-2-2:(RX)` 부여, `LoadLibraryW == NULL` 시 ACL 자가 복구, `ReadRecentDiagFailures()` `std::reverse` + `std::stable_sort` 최신순 보장.
- **테스트 (`tests/saeot_tests.cpp`)**: `QueryProcessKernelSandboxBlock()`·`KernelSandboxBlockReasonName()` 2항목 추가 — 총 **197항목**.

### 22.3 검증 결과
- **빌드 & 테스트**: x64 + x86 Release 0 경고 0 에러, x64·x86 **197 PASSED, 0 FAILED** (SEH 0건)
- **실환경 스모크**: `saeot_hook64.dll` ACL 부여, `diagnose firefox` 부모·GPU `HOOKED`/콘텐츠 `SANDBOX (Lock)`, 종료 PID `saeot_helper32` 코드 `10 (TargetExited)`, `saeot_errors.jsonl` 0건.

---

## 23. v1.4.13 `.NET AnyCPU` 조기 APC 아키텍처 불일치 해결·한국어 **`옷`** 아이콘 적용 및 멀티 페이지 배포 사이트 개편 (`2026-12-12`)

### 23.1 변경 및 수정 내역
- **`.NET AnyCPU` 교차 아키텍처 조기 APC 오류(`apc_queue_failed`, `win32: 6`) 해결 (`src/hook/process_hook.cpp`)**:
  - `Visual Studio Installer\setup.exe` 등 디스크 PE32(`0x14C`) `.NET AnyCPU` 바이너리가 런타임에 `x64`로 승격될 때 32비트 부모(`saeot_hook32.dll`)의 교차 `QueueUserAPC`(`ERROR_INVALID_HANDLE(6)`)를 `IsSameRuntimeArchAsCurrentProcess()`(`IsWow64Process2`, TLS 미사용)로 차단하고 `saeot_svc`에 위임(`INFO` `early_apc_skipped_arch_mismatch`).
  - 사전 검사를 `QueryProcessKernelSandboxBlock()`으로 통일(`Win32kLockdown`·`UntrustedLockdown` 포함).
- **브랜드 아이콘 `A` → 한국어 `옷` (`src/tray/main.cpp`, `docs-site/*`, `docs/05-build-and-deployment.md`)**: `CreateStatusBadgeIcon()`을 `Malgun Gothic Bold` **`옷` (`U+C637`)**(`GGO_GRAY8_BITMAP` + 16×16 광학 보정·정중앙 정렬·폴백)로 교체, `docs-site/` 5페이지 배지·`assets/favicon.svg` 통일.
- **GitHub Pages (`docs-site/`) 5페이지 개편 (`index.html`, `features.html`, `download.html`, `diagnostics.html`, `terms.html`, `styles.css`, `app.js`)**: **홈·기능/미리보기·다운로드/빌드·호환성/진단·사용자 약관** 분리, 에메랄드 글래스 내비게이션·벤토 카드·1:1 라이트박스·원클릭 CLI 복사·`localStorage` 다크/라이트·한/영 유지.

### 23.2 검증 결과
- **빌드 & 테스트**: x64 + x86 Release 0 경고 0 에러, x64·x86 **197 PASSED, 0 FAILED** (SEH 0건)
- **웹 UI 검증**: 5페이지 한/영 i18n 키·링크·이미지 누락 0건, `1280×860` 오버플로 0건·JS 콘솔 오류 0건.

---

## 24. v1.4.14 `SQL Server Profiler` / `ChooseFont` 깨짐 해결 · `SYMBOL_CHARSET` 및 다국어(`GB2312` 등) 제로카피 폴백 구현 · 문서 전면 시각화 개편 (`2026-12-12`)

### 24.1 핵심 원인 및 수정 요약

| 대상 문제 | 근본 원인 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **`SQL Server Profiler` / `ChooseFont` 깨짐 (`] _ ~ ¶ ® ¤`, `o ¤ «`)** | Uniscribe `ScriptTextOut`이 `Batang`/`Dotum`/`Gulim`·`eScript==0`에 `psa->fNoGlyphIndex = 1` + UTF-16 코드포인트를 전달했으나 `Hook_ScriptTextOut`이 `ETO_GLYPH_INDEX` 강제 | `psa->fNoGlyphIndex != 0` 시 `ETO_GLYPH_INDEX` 해제 + `ResolveGdiFont` `GetTextFaceW` 물리 폰트명 반영 + `Dispatch_ExtTextOutA` DBCS `lpDx` 가드 (`src/hook/gdi_hook.cpp`) |
| **`Script: Symbol` (`Webdings`/`Wingdings`/`Symbol`/`Marlett`) 미적용** | 구 `.notdef` 방어용 `SYMBOL_CHARSET` 우회 잔존으로 1비트 네이티브 GDI 출력 | GDI·GDI+ `SYMBOL_CHARSET` 우회 해제, `FT_ENCODING_MS_SYMBOL`(`0xF000+cp`) + `GetGlyphIndicesW` 폴백, 심볼 구간 이모지/CJK 치환 차단 (`src/hook/gdi_hook.cpp`, `src/hook/d2d_gdiplus_hook.cpp`) |
| **`Script: Chinese GB2312` (`SimSun-ExtG` 등) 미적용** | Plane 3 전용 `SimSun-ExtG`에 BMP 간체(`微软中文软件`) 부재, 단일 `malgun.ttf` 폴백에도 `软` 누락 | `ResolveSystemFallbackGlyph()` 8슬롯 지연 제로카피(`MapViewOfFile`) 폴백 — `GB2312`→`msyh.ttc`/`simsun.ttc`, `Big5`→`msjh.ttc`, `Shift-JIS`→`YuGothR.ttc`, `Thai`→`LeelawUI.ttf`, `Arabic/Hebrew/Greek/Cyrillic`→`segoeui.ttf`/`Nirmala.ttf` (`src/engine/macos_freetype_engine.h/.cpp`, `src/hook/gdi_hook.cpp`) |
| **문서 가독성 개편** | 장문 서술 위주 문서를 다이어그램 중심으로 개선 | `README.md`·`docs/01`~`07` 전체를 테이블 + Mermaid(`flowchart`/`sequenceDiagram`) 중심으로 개편 |

### 24.2 검증 결과 (`tests/saeot_tests.cpp`)

| 검증 항목 | 결과 |
|---|---|
| `Uniscribe ScriptTextOut(psa->fNoGlyphIndex=1)` (`Batang` `Regular` 픽셀 100% 일치) | **PASS** (x64 & x86) |
| `GDI SYMBOL_CHARSET (Marlett)` (화살표 실루엣 검증, `.notdef` 0건) | **PASS** (x64 & x86) |
| `GDI SYMBOL_CHARSET (Webdings)` (그레이스케일 · 색 번짐 0) | **PASS** (x64 & x86) |
| `GDI GB2312_CHARSET (SimSun-ExtG -> YaHei/SimSun 폴백)` (`微软中文软件`) | **PASS** (x64 & x86) |
| **전체 자동화 검증 스위트** | **x64 200/200 PASS · x86 200/200 PASS** (SEH 0건) |

---

## 25. v1.4.15 타이틀바 Smart 1:1 Lockstep + Targeted DWM Handoff · 제품형 트레이 알림 및 문구 정비 · 설정/트레이 자체 렌더링(`ApplyToTray`) · 테스트 스위트 경량화 (`2026-12-12`)

### 25.1 핵심 변경 요약

| 영역 | 문제 / 요구사항 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **레거시 타이틀바 Smart 1:1 Lockstep + Targeted DWM Handoff** | Snap Layouts·최대화·최소화·화면 회전·`conhost.exe` 오버레이 어긋남 및 일반 드래그 시 컬러 이모지 소실 *(`DWMWA_ALLOW_NCPAINT`는 Win11 8px 테두리·`conhost` 상단 색 번짐 유발)* | `WTNCA_NODRAWCAPTION` + 클릭-투과 오버레이로 Win11 1px 테두리·`conhost` 보존. 일반 1:1 드래그는 `WH_CALLWNDPROC(WM_WINDOWPOSCHANGING)` 동기 이동(0px 지연·이모지 유지), 독립 DWM 변환(상단 Snap Bar `24dp`/`200dp` 히스테리시스·가장자리 스냅·최대화·회전·`Win+Tab`) 시 즉시 DWM 인계 후 정착 복원 (`src/hook/titlebar_hook.h/.cpp`) |
| **제품형 트레이 아이덴티티 & 알림** | Win11 토스트에 `saeot_tray.exe` 파일명·기본 아이콘 노출 | 다중 해상도(`16~256px`) 에메랄드 `옷` 아이콘(`src/tray/saeot.ico`), UTF-8 `VERSIONINFO`(`FileDescription="새옷 (saeot)"`, `saeot_tray.rc`/`saeot_svc.rc`), `AppUserModelID("saeot.Desktop")` + `HKCU` 등록, 48×48 브랜드 대형 알림(`NIIF_USER \| NIIF_LARGE_ICON`) (`CMakeLists.txt`, `src/tray/main.cpp`) |
| **트레이 메뉴·알림 문구 정비** | 완전 종료 시 모순 문구 노출 및 유령 트레이 아이콘 잔류 | `TriggerInstantRevertToNative(kPause \| kEmergency \| kStopAll)` 3모드 분리 — 완전 종료 시 `완전 종료됨` + `DestroyWindow(hwnd)` 정리, 트레이 닫기 시 엔진 유지 안내, 활성화 시 `IsServiceRunning()` 확인, 한/영 문구 일치 (`src/tray/main.cpp`, `src/common/saeot_i18n.cpp`) |
| **설정 창·트레이 자체 렌더링 (`ApplyToTray`)** | 설정 패널·트레이 메뉴 자체 렌더링 토글 옵션 | `[General] ApplyToTray=1`(기본 ON, ABI 무변경), `SaeotSetProcessEnabled(BOOL)`(x86 undecorated alias 포함), `saeot_tray.exe` 동일 아키텍처 훅 직접 로드(`InstallProcessHooks` 스킵)로 무재시작 즉시 토글 (`saeot_config.h/.cpp`, `hook_state.h/.cpp`, `dllmain.cpp`, `titlebar_hook.cpp`, `tray/main.cpp`) |
| **테스트 스위트 경량화** | 207개 중복 체크·불필요 BMP 덤프 정리 | 중복 체크·EBDT 루프 반복·`comparison_macos_vs_native.bmp`/`legacy_win32_emoji_proof.bmp` 제거 → **2,844줄 → ~700줄(50개 핵심 항목)** (`tests/saeot_tests.cpp`) |

### 25.2 검증 결과 (`tests/saeot_tests.cpp`)

| 항목 | 결과 |
|---|---|
| **Release 빌드 (`x64` · `x86` · `ARM64` CI)** | 0 경고 · 0 에러 (`/MT` 정적 링크, `sizeof(SaeotSharedControl)==752`) |
| **핵심 자동화 검증 스위트 (`saeot_tests.exe`)** | **x64 50~51/50~51 PASS · x86 50~51/50~51 PASS** (SEH 0건) |
| **실시간 드래그 · Snap Bar · 트레이 실측** | 일반 드래그 0px 이모지 유지, 상단 Snap Bar 즉시 DWM 인계/복원, `새옷 (saeot)` 토스트, 실시간 `ApplyToTray` 토글 확인 |

---

## 26. v1.4.16 관리자 시스템 설치 패키지 (`saeot_setup.exe`) · 조용한 설치 약관 자동 동의 표시 · 설정 창 정상 설치 경로 검증 · 문서/웹사이트 실행 안내 정비 (`2026-12-12`)

### 26.1 핵심 변경 요약

| 영역 | 요구사항 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **관리자 설치 패키지 (`saeot_setup.exe`)** | 관리자 설치 패키징, 기본/사용자 경로 및 조용한 설치 | UAC `requireAdministrator`·Per-Monitor DPI v2·`cabinet.dll` LZMS 자체 압축 해제(`RCDATA #101`) 네이티브 C++ 설치기. 기본 `C:\Program Files\saeot` + 경로 지정(`/DIR="..."`), AppContainer/LPAC·`%ProgramData%\saeot` ACL, `HKLM\SOFTWARE\saeot`·`Uninstall\saeot`·`App Paths`·Machine `PATH`·시작 메뉴·`saeot_cli install`/`uninstall` 연동 (`src/setup/main.cpp`, `saeot_setup.rc`, `saeot_setup.manifest`, `CMakeLists.txt`, `scripts/build.ps1`, `.github/workflows/build-release.yml`) |
| **약관 동의 & 조용한 설치 표시** | 실험적 버전 약관 동의 페이지, 조용한 설치 시 자동 동의 + 화면 표시 | 마법사 1단계 전문 스크롤·필수 동의 체크박스. `/S`·`/SILENT`·`--silent` 시 자동 진행하되 약관 전문·`"자동 동의되었습니다"` 비차단 창·콘솔 출력 (`src/setup/main.cpp`) |
| **정상 설치 경로 검증 표시** | 정상 설치 경로 실행 여부 환경설정 표시 | `QuerySaeotInstallStatus()`(`HKLM\SOFTWARE\saeot\InstallDir` vs 트레이·서비스 경로 비교) → 상단 배너 3번째 줄 `✓ 정상 설치 경로 실행 중` / `⚠ 비설치 경로 실행 중` / `○ 미설치(포터블/빌드) 경로` (`saeot_safety.h/.cpp`, `tray/main.cpp`, `cli/main.cpp`, `saeot_i18n.cpp`) |
| **문서 & GitHub Pages 정리** | 설치 패키지·`saeot_cli install`/`uninstall`·소스 빌드 중심으로 정비 | `README.md`, `docs/01`·`04`·`05`, `docs-site/download.html`·`app.js`·`terms.html`에서 `install.ps1`/`uninstall.ps1`/`restore-native.ps1` 제거 및 **`*-setup.exe` · `saeot_cli install`/`uninstall` · 소스 빌드** 중심으로 정비 |

### 26.2 검증 결과

| 항목 | 결과 |
|---|---|
| **LZMS 페이로드 · UAC 매니페스트 검증** | `x64-setup.exe`(2.82 MB, 14파일 / 8.15 MB), `x86-setup.exe`(2.06 MB, 13파일 / 6.55 MB) `requireAdministrator`·LZMS 100% PASS |
| **핵심 자동화 검증 스위트 (`saeot_tests.exe`)** | **x64 51/51 PASS · x86 51/51 PASS** (SEH 0건, 설치 경로 검증 포함) |

---

## 27. v1.4.17 타이틀바 원본 0px 정렬 · 무지연 모드 전환 · 설정 창 버전 배지 · 전체 추적 로그 기본 비활성화 옵션 (`2026-12-12`)

### 27.1 핵심 변경 요약

| 영역 | 요구사항 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **타이틀바 원본 1:1 0px 정렬** | 제목 텍스트와 앱 아이콘 간격 불일치 해소 | Win11 순정 DWM Normal/Maximized × Icon/NoIcon 4조합 실측 후 `ComputeCaptionTextRect()`에 `IsZoomed(hwnd)` 분기(Normal+Icon `extRc.left+30dp`, Maximized+Icon `extRc.left+23dp`)·수직 베이스라인 보정 (`src/hook/titlebar_hook.cpp`) |
| **모드 전환 딜레이 제거** | 컬러 이모지 ↔ 순정 DWM 전환 가속 | `300ms` 안정화·`150ms` 워치독을 `16ms`(1프레임)/`50ms`로 단축, 상단 Snap Bar 복귀 시 `kMsgOverlaySync` 즉시 포스트(`0ms`) (`src/hook/titlebar_hook.cpp`) |
| **설정 창 버전 배지** | 환경설정 패널에 현재 버전 표시 | 상단 배너 우측 상단 `v1.4.17 · 실험적 버전` 라운드 필 배지 (`src/tray/main.cpp`, `src/common/saeot_i18n.cpp`) |
| **전체 추적 로그 기본 OFF** | `saeot_diag.jsonl` 기본 OFF, `saeot_errors.jsonl` 기본 ON + 옵션화 | `SaeotSharedControl::enableTraceLog`(오프셋 `752`, v2 보존) + `[General] EnableTraceLog=0` + `LogDiagEvent()` Attempt/Info 단락(Warn/Error/Fault 항상 기록) + 설정 창 체크박스(`kCtrlTraceLogChk`) (`saeot_shared.h`, `saeot_config.h/.cpp`, `saeot_diag.cpp`, `service/main.cpp`, `tray/main.cpp`, `saeot_i18n.cpp`) |

### 27.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 설치 패키지 (`x64` · `x86` · `ARM64` CI)** | 0 경고 · 0 에러 (`/MT`, `sizeof(SaeotSharedControl)==760` 전방 호환) |
| **핵심 자동화 검증 스위트 (`saeot_tests.exe`)** | **x64 52/52 PASS · x86 52/52 PASS** (`EnableTraceLog` 기본 OFF/오류 ON, Normal·Max 0px 정렬) |

---

## 28. v1.4.18 커널 안티치트/EDR 핸들 권한 박탈(`ObRegisterCallbacks`)·PPL 일반 감지 & OS 애니메이션 연동 레거시 타이틀바 전환 (`2026-12-12`)

### 28.1 핵심 변경 요약

| 영역 | 요구사항 / 문제 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **커널 안티치트/EDR 핸들 보호 & PPL 감지** | Riot Vanguard(`vgm.exe`, `vgk.sys` `ObRegisterCallbacks`) 보호 게임(`valorant.exe`, `valorant-win64-shipping.exe`, `epicwebhelper.exe`)에서 `VirtualAllocEx` `Win32 5`·5회 재시도(`inject_retries_exhausted`) 반복 | `HasHandleAccessRights()`(`NtQueryObject(ObjectBasicInformation)`)로 `VirtualAllocEx` 전 `GrantedAccess` 검사 + `NtQueryInformationProcess(ProcessProtectionInformation)` PPL 감지 → 0회 재시도·`Info` 1회 안전 정착. `vgm.exe`, `easyanticheat_eos.exe`, `start_protected_game.exe`, `beclient*`, `faceit*`, `gamemon*`, `xhunter1.exe`, `saeot_setup.exe` 제외 추가 (`saeot_process_probe.h/.cpp`, `saeot_config.cpp`, `injector.cpp`, `process_hook.cpp`) |
| **OS 애니메이션 연동 타이틀바 전환** | 최대화/최소화 애니메이션 ON 시 재생 시간만큼 지연, OFF 시 즉시 전환 | `IsWindowMinMaxAnimationEnabled()`(`SPI_GETANIMATION::iMinAnimate` & `SPI_GETCLIENTAREAANIMATION`) + `HandoffSettleMode`(`None`/`QuickFrame 16ms`/`MinMaxAnimation`): ON 시 `270ms` 대기(이중 타이머 리셋 방지), OFF 시 `0ms` 동기 전환 (`src/hook/titlebar_hook.cpp`) |

### 28.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 설치 패키지 (`x64` · `x86` · `ARM64` CI)** | 0 경고 · 0 에러 (`/MT`, 함수 로컬 정적 TLS 0건) |
| **핵심 자동화 검증 스위트 (`saeot_tests.exe`)** | **x64 52/52 PASS · x86 52/52 PASS** (`HasHandleAccessRights`, OS 애니메이션 ON/OFF 전환 타이밍) |

---

## 29. v1.4.19 `EARLY_APC` 안티탬퍼/샌드박스 차단 시 `saeot_svc` 안전 위임 (`2026-12-12`)

| 항목 | 내용 |
|---|---|
| **문제** | `Riot Client.exe` 안티탬퍼·샌드박스 훅이 `VirtualAllocEx`를 가로채 `LastError = 0`/`NULL` 반환 시 `EARLY_APC`가 `saeot_errors.jsonl`에 `ERROR`(`apc_virtual_alloc_failed`) 오탐 기록 |
| **해결** | `QueueEarlyApcLoadLibrary_Impl()`에서 `VirtualAllocEx`·`WriteProcessMemory`·`QueueUserAPC` 차단 시 `DiagLevel::Info`(`early_apc_deferred_to_svc`)만 기록 후 자식 스레드 재개·`saeot_svc` 위임 (`src/hook/process_hook.cpp`, SEH `apc_seh_exception`은 `Fault` 유지) |
| **검증** | `x64`·`x86` Release 빌드 및 자동화 테스트 **52/52 PASS** (SEH 0건) |

---

## 30. v1.4.20 내장 업데이트 확인 · 원클릭 업그레이드 · 업그레이드 후 재시작 필요 프로세스 목록 (`2026-12-12`)

### 30.1 핵심 변경 요약

| 영역 | 요구사항 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **공유 업데이터 & 재시작 추적 (`saeot_updater`)** | CLI·설정·트레이 새 버전 확인·업그레이드·재시작 필요 프로세스 목록 | `winhttp.dll`+`bcrypt.dll` 별도 정적 라이브러리 `saeot_updater`(`saeot_hook*.dll` 미링크로 의존성 0 유지): GitHub Releases SemVer 비교, 아키텍처별 `*-setup.exe` 다운로드·`SHA256SUMS.txt` SHA-256 검증, 업그레이드 전 `saeot_hook*.dll` 스냅샷(`PID+생성시각+아키텍처+창 제목`)·후 생존 필터 (`src/common/saeot_updater.h/.cpp`, `CMakeLists.txt`) |
| **CLI 업데이트·업그레이드** | CLI 조회·업그레이드·재시작 프로세스 표 | `saeot_cli update`, `saeot_cli upgrade [-y\|--check-only]`(진행률 → SHA-256 → UAC `/UPGRADE-CLI` → 재시작 표) (`src/cli/main.cpp`) |
| **설정 창 · 트레이 · 재시작 창** | 설정·트레이 업그레이드, 트레이 메뉴 폭 축소, 업그레이드 후 재시작 창 | 트레이 메뉴 경량화 + `업데이트 확인...`/`업데이트 (vX.Y.Z)...`, 설정 창 Row 4.75 `업데이트 확인...`, 비동기 `ShowUpdateCheckDialog` + `saeot_setup.exe /UPGRADE-UI` 완료 후 `ShowPostUpgradeRestartDialog`(ListView·복사·새로고침) 자동 표시 (`src/tray/main.cpp`, `src/setup/main.cpp`, `src/common/saeot_i18n.cpp`) |

### 30.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 설치 패키지 (`x64` · `x86` · `ARM64` CI)** | 0 경고 · 0 에러 (`saeot_hook*.dll` WinHTTP/BCrypt 의존성 0) |
| **핵심 자동화 검증 스위트 (`saeot_tests.exe`)** | **x64 55/55 PASS · x86 55/55 PASS** (Test 9: SemVer/JSON, BCrypt SHA-256, `PendingUpgradeReport` 1회 소비·PID+생성시각 필터) |
| **실시간 `saeot_cli update` E2E** | GitHub Releases HTTPS 실시간 조회 정상 |

---

## 31. v1.4.21 고속 드래그 Top Snap Bar 선제 핸드오프 · 실행(`Win+R`) 창 아이콘 정렬 · WMP 리사이즈 동기화 · 테스트 로그 보존 (`2026-12-13`)

### 31.1 핵심 변경 요약

| 영역 | 문제 / 요구사항 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **고속 상향 드래그 Top Snap Bar 선제 핸드오프** | 상단 분할 도구 고속 드래그 시 컬러 이모지 타이틀 잔류 레이스 | `WH_GETMESSAGE`(`TitlebarGetMsgProc`, 드래그 중 활성·유휴 시 원자적 로드 1회)로 `user32!xxxMoveSize` `WM_MOUSEMOVE` 0지연 감시 + 상향 플릭 3프레임 선제 예측(`dy <= -12dp`), `36dp` 존, `wp->y` 상단 접촉, 비클로킹 `XamlExplorerHostIslandWindow` 감지, 이탈(`260dp` + `220ms`/`48ms`)·비동기 스냅 정착(`SnapDropAsync`) (`src/hook/titlebar_hook.cpp`) |
| **실행(`Win+R`) 창 아이콘·텍스트 겹침** | `#32770` + `WS_EX_DLGMODALFRAME`에서 `WM_SETICON` 아이콘과 텍스트 겹침 | `ComputeCaptionTextRect()`에 `WM_GETICON(ICON_SMALL/ICON_BIG)`(`ICON_SMALL2` 제외)·`WM_SETICON` 추적 추가 → 아이콘 시 `30dp` 정렬 (`src/hook/titlebar_hook.cpp`) |
| **WMP Legacy 리사이즈 동기화** | WMP Legacy 크기 변경 시 타이틀바 추적 지연 | `HandleInteractiveDragStep()`(`WM_WINDOWPOSCHANGING`)에서 좌측/상단 리사이즈에도 `overlayHwnd` 동기 이동, 확장 시 여유 너비 재래스터화 생략 (`src/hook/titlebar_hook.cpp`) |
| **테스트 시 진단 로그 보존** | Test 8 `ClearDiagLogs()`의 실제 `saeot_errors.jsonl` 삭제 | `TestDiagnosticLogging()` 전후 로그·IPC 알림 상태 백업·복원 (`tests/saeot_tests.cpp`) |

### 31.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 설치 패키지 (`x64` · `x86` · `ARM64` CI)** | 0 경고 · 0 에러 |
| **핵심 자동화 검증 스위트 (`saeot_tests.exe`)** | **x64 56/56 PASS · x86 56/56 PASS** (`WS_EX_DLGMODALFRAME + WM_SETICON` `+21dp` 시프트 회귀) |

---

## 32. v1.4.22 레거시 타이틀바 단순 최대화 꿀렁임·깜빡임·1px 베이스라인 오차 완전 해결 (`2026-12-13`)

### 32.1 핵심 변경 요약

| 영역 | 문제 / 원인 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **DWM 최대화/복원 애니메이션 타이밍** | Win11 DWM 애니메이션(`~303~312ms`, 안정화 `~325ms`) 종료 전 `270ms`에 오버레이 선표시로 텍스트 꿀렁임 | `kMinMaxAnimSettleMs = 330ms`(애니메이션 OFF `0ms`), `UpdateTitlebarForWindow()` `isZoomOrRestore` 커밋 시 `forceResetTimer` 동기화 (`src/hook/titlebar_hook.cpp`) |
| **전환 양끝 빈 타이틀바 깜빡임 제거** | `HideOverlayWindowNow`→`SetNativeCaptionHidden(false)` / `SetNativeCaptionHidden(true)`→`ShowWindow` 순서로 동기 `WM_NCPAINT` 1~2프레임 공백 노출 | 진입 `SetNativeCaptionHidden(false)`→`HideOverlayWindowNow`, 복귀 `RenderOverlayBitmap`→`ShowWindow(SW_SHOWNOACTIVATE)`→`SetNativeCaptionHidden(true)`로 빈 프레임 0건 (`src/hook/titlebar_hook.cpp`) |
| **수직 0px 베이스라인 일치 & `WM_GETICON` 단축** | `std::floor`로 1px 상승 + 불필요한 `WM_GETICON` 동기 전송 | `baselineY` `std::round` 적용(수평/수직 0px), `WM_GETICON` 조회 `WS_EX_DLGMODALFRAME` 한정 (`src/hook/titlebar_hook.cpp`) |

### 32.2 검증 결과

| 항목 | 결과 |
|---|---|
| **프레임별 실측 (`x64`/`x86`)** | 빈 프레임 **0건**, 최대화 원본 DWM vs 오버레이 바운딩 박스 `(24, 6)-(93, 17)` **0px 오차** |
| **Release 빌드 & 핵심 스위트 (`saeot_tests.exe`)** | **x64 56/56 PASS · x86 56/56 PASS** (`GetTickCount64()` `200ms` 유지/`480ms` 복귀) |

---

## 33. v1.4.23 환경설정 패널 · 서브 창 · 트레이 메뉴 Windows 11 시스템 다크모드 및 CLI/GUI 테마 옵션 (`2026-12-13`)

### 33.1 핵심 변경 요약

| 영역 | 요구사항 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **UI 테마 영속화 & 다크모드 감지** | `시스템 설정`/`light`/`dark` 저장 및 실시간 OS 감지 | `SaeotGeneralSettings::uiTheme`(`UiTheme=auto\|light\|dark`), `NormalizeUiThemePreference()`, `IsSystemAppsDarkTheme()`(`AppsUseLightTheme`), `IsSystemTaskbarDarkTheme()`(`SystemUsesLightTheme`), `ResolveEffectiveUiDarkMode()` (`src/common/saeot_config.h/.cpp`) |
| **설정 창 · 서브 창 · 트레이 네이티브 다크모드** | 시스템 다크모드 대응 및 설정 창 즉시 전환 | `uxtheme.dll` `SetPreferredAppMode`(#135)·`FlushMenuThemes`(#136)·`AllowDarkModeForWindow`(#133), `DWMWA_USE_IMMERSIVE_DARK_MODE`, `DarkMode_CFD`/`DarkMode_Explorer`/`DarkMode_ItemsView`, `NM_CUSTOMDRAW` 체크박스·리스트뷰 헤더, `WM_SETTINGCHANGE(ImmersiveColorSet)`·`WM_SYNC_UI_THEME`, **UI 테마** 콤보박스 (`src/tray/main.cpp`) |
| **CLI `theme` · `status` & 다국어** | CLI 테마 설정·조회 | `saeot_cli theme [auto\|system\|light\|dark]`(INI + 실행 중 트레이 동기화), `status` `UI 테마` 출력, 한/영 i18n (`src/cli/main.cpp`, `src/common/saeot_i18n.cpp`) |

### 33.2 검증 결과

| 항목 | 결과 |
|---|---|
| **CLI & 시각 검증** | `theme` 인자 검증 + Win11 다크 컨트롤(콤보·체크박스·슬라이더·리스트뷰·버튼) 캡처 확인 |
| **Release 빌드 & 핵심 스위트 (`saeot_tests.exe`)** | **x64 56/56 PASS · x86 56/56 PASS** (`UiTheme` INI 왕복, `NormalizeUiThemePreference`, `ResolveEffectiveUiDarkMode`) |

---

## 34. v1.4.24 6K(6144×3456)·175% 스케일 레거시 타이틀바 최대화 소실·상단 드래그·비-DPI-인식 창 보정 (`2026-12-13`)

### 34.1 핵심 변경 요약

| 영역 | 문제 / 원인 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **6K/8K 최대화 타이틀 소실** | `RenderOverlayBitmap()` 4K(`w > 3840`) 상한 초과(`6K` 최대화 `w = 5746px`)로 조기 반환하면서 원본 DWM 캡션만 숨김 | 상한 `16384 × 256`(`ppem <= 64`, 8K/16K·500% DPI) 확장·제목 폭 기반 경량 DIB, `bool` 반환으로 렌더 실패 시 원본 캡션 숨김 방지 (`src/hook/titlebar_hook.cpp`) |
| **175% HiDPI 상단 드래그 이모지 미출력** | 175%(`168 DPI`)에서 `topEdgeZone=36dp(63px)`·`releaseZone=260dp(455px)` 과민 판정으로 `snapBarEngaged` 유지 | 상향 플릭 3프레임 예측(`36dp`) 유지·직접 진입 `14dp` 정밀화, Snap Bar 미확장 시 `48dp` 이탈 즉시 복귀, 드래그 중 최신 `GetDpiForWindow(hwnd)` 조회 (`src/hook/titlebar_hook.cpp`) |
| **175%+ 비-DPI-인식 창 `capBtnRc` 이중 축소** | 비-DPI-인식 창 `DWMWA_CAPTION_BUTTON_BOUNDS` 논리 X좌표에 `convW/extW` 중복 적용 | `capBtnRc.right > winW + 16`일 때만 X 변환, 높이(`bottom - top > 44dp`)만 별도 스케일 (`src/hook/titlebar_hook.cpp`) |

### 34.2 검증 결과

| 항목 | 결과 |
|---|---|
| **6K(`6144×3456`) 175% 실측** | PMv2 최대화(`ovRc=(40,0,1496,40)`), 상단(`y=0`), 비-DPI-인식 창(`w=257 → 483`) 모두 0px 정상 출력 |
| **Release 빌드 & 핵심 스위트 (`saeot_tests.exe`)** | **x64 56/56 PASS · x86 56/56 PASS** (`ovMaxRc.top <= 8` 회귀) |

---

## 35. v1.4.25 전 DPI(100%~600%) · 전 창 스타일 0px 타이틀바 정렬, 8K GDI 와이드 행 및 저해상도/고배율 UI 자동 피팅 (`2026-12-13`)

### 35.1 핵심 변경 요약

| 영역 | 문제 / 원인 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **전 DPI 타이틀바 0px 정렬 & 11종 창 스타일** | 175%(`168 DPI`) 근사 `baselineY`(`ppem*0.71`)·일괄 `MulDiv(30/23/9/2)`로 `Δx=+2px, Δy=-2px` 오차, `FixedSingle`/`FixedDialog`/`Fixed3D`/`FixedToolWindow`에서 `+9px` 밀림 | `SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS)` + `GetTextMetricsW` DPI 캐시로 DWM `DT_VCENTER` 동일 `((h - tmHeight) / 2) + tmAscent` 베이스라인, `extOff + 2*borderPx` + `GetSystemMetricsForDpi(SM_CXSMICON)` + `5dp` 공식으로 11종 0px 정렬 (`src/hook/titlebar_hook.cpp`) |
| **상단 일반 드롭 지연 제거 · 혼합 DPI · 초고배율** | 상단 일반 드롭 시 오탐 `snapBarEngaged`로 330ms 대기, 혼합 DPI 드래그 시 이전 모니터 DPI 사용, 초고배율 상한 부족 | `!snapBarOpenNow && !atEdge && !zoomChanged` 0ms 복귀, `ResolveCursorMonitorEffectiveDpi()` 커서 모니터 DPI 실시간 조회, 보조 모니터 원점 보정, 상한 `600% DPI(576)`·`ppem <= 128`·`16384×384` (`src/hook/titlebar_hook.cpp`) |
| **5K/6K/8K GDI 와이드 행(`boxW > 4096`)** | `ThreadDibScratch`·`RenderGdiTextCore_Impl()` `4096×1024` 상한 초과 시 ClearType 폴백 | 상한 `16384×2048`(16M 픽셀 가드 + `> 8 MB` 일시 버퍼 해제) (`src/hook/gdi_hook.cpp`) |
| **저해상도·고배율 설정창 & 설치 마법사 피팅** | `1920×1080@150%`, `1366×768@100%`, `2560×1440@200%`, `4K@300%`에서 `900×744dp` 하단 잘림 및 설치창 `WM_DPICHANGED` 누락 | `ComputeEffectivePanelDpi()` `mi.rcWork` 자동 피팅·중앙 배치(`WM_CREATE`/`WM_DPICHANGED`/`WM_DISPLAYCHANGE`) 및 `saeot_setup` `WM_DPICHANGED` 피팅 (`src/tray/main.cpp`, `src/setup/main.cpp`) |

### 35.2 검증 결과

| 항목 | 결과 |
|---|---|
| **`uxtheme!DrawThemeTextEx` `100%~400%` 실측** | 10개 DPI(`96..384`) × `Normal/Fixed/Maximized` = **30/30 수직 오차 `0px`** |
| **6K 175% (`168 DPI`) 11종 창 스타일 실측** | `Sizable`, `Maximized`, `FixedSingle`, `FixedDialog`, `Fixed3D`, `SizableTool`, `FixedTool`(아이콘 유/무) **11/11 `dX=0px, dY=0px`** |
| **Release 빌드 & 핵심 스위트 (`saeot_tests.exe`)** | **x64 56/56 PASS · x86 56/56 PASS** (8K `7680px` GDI 와이드 행, DirectWrite `100%~400%` 제로-프린지) |

---

## 36. v1.4.26 `Raster Fonts` (`Terminal`) 하이브리드 비영어권 · 컬러 이모지 렌더링 지원 (`2026-12-13`)

### 36.1 핵심 변경 요약

| 영역 | 문제 / 원인 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **래스터 폰트(`Terminal` `.FON`) 비영어권·이모지 깨짐** | `conhost.exe` `Raster Fonts`(`Terminal` `6×8~12×16`, `OEM_CHARSET`, `TMPF_TRUETYPE=0`)에 GDI FontLink 미적용으로 한글·CJK·키릴·그리스·박스 드로잉·이모지가 `` ` ``/`▼`/공백으로 깨지고 `é`가 `Ú`로 출력 | `ResolveGdiFont()` `isRasterFont` 추가: 순수 7-bit ASCII(`cp < 0x80`)는 0 오버헤드 원본 패스스루, `cp >= 0x80` 포함 줄은 ASCII를 `dibScratch.memDC`에 원본 `Terminal` 출력 → `GdiFlush()` → 비영어권·COLRv1 이모지를 FreeType 다국어 폴백으로 합성(`lpDx` 축소·중앙 정렬·단일 `BitBlt`) (`src/hook/gdi_hook.cpp`) |
| **`PolyTextOutW` 항목별 개별 폴백** | 혼합 `PolyTextOutW` 호출에서 순수 ASCII 패스스루 시 전체 `origFn` 재호출로 비영어권 덮어쓰기 | 항목별 `SafeInvokeGdiRender` 실패/패스스루 시 `origFn(hdc, &ppt[i], 1)` 개별 실행 (`src/hook/gdi_hook.cpp`) |

### 36.2 검증 결과

| 항목 | 결과 |
|---|---|
| **`Terminal` 전 크기(`6×8~12×16`) 실측** | `12×16`, `8×12`, `7×12`, `16×12`, `8×8`, `6×8`, `16×8`(`lpDx` 유/무) 한글·일어·중어·`café`·키릴·그리스·박스 드로잉·컬러 이모지 정상 |
| **Release 빌드 & 핵심 스위트 (`saeot_tests.exe`)** | **x64 57/57 PASS · x86 57/57 PASS** (순수 ASCII 패스스루 + 혼합 `A 한글 😍` 하이브리드 회귀) |

---

## 37. v1.4.27 BattlEye/안티치트 3중 격리 및 일시 정지·로더 락 주입 오류 해결 (`2026-12-13`)

### 37.1 핵심 변경 요약

| 영역 | 문제 / 원인 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **BattlEye(`*_be.exe`) 및 안티치트 게임 3중 격리** | `beservice.exe`/`beclient*.exe`만 제외되어 `TslGame_BE.exe` 등 `*_be.exe` 런처·게임에 `Steam.exe` 조기 APC·`saeot_svc` BFS 주입 | `IsAntiCheatProcessName()`(`*_be.exe`/`*_be_x64.exe`/`*_eac.exe`/`*_zk.exe`/`*_uc.exe`, BattlEye·PUBG·EAC·Vanguard·EA AntiCheat·ACE·GameGuard·XIGNCODE) + `IsAntiCheatProtectedImagePath()`(상위 2단계 `BattlEye\`/`EasyAntiCheat\`/`BEClient_x64.dll`/`*_BE.exe` 마커 캐시) + 부모 계보(`GetParentProcessId`) 검사, `process_hook`/`injector`/`dllmain` 3중 차단 (`saeot_config.cpp`, `process_hook.cpp`, `injector.cpp`, `dllmain.cpp`) |
| **일시 정지/로더 미초기화(`dotnetfx35.exe`) 타임아웃 & 중복 스레드** | AppCompat/Fondue 정지·미초기화(`modules=""`) 32비트 부트스트래퍼에 즉시 `LoadLibraryW` 시도 + `wasPendingLoaderLock` 버그로 원격 스레드 3회 중복 생성(`loader_lock_timeout` ×3 + `inject_retries_exhausted`) | `IsProcessSuspendedOrUninitialized()`(`NtQuerySystemInformation(SystemProcessInformation)` 전 스레드 `Suspended` + `kernel32.dll` 매핑) → `InjectOutcome::Deferred`(`kHelper32ExitDeferred = 13`) 보류, `remoteLoadQueued = true` 유지(중복 `CreateRemoteThread` 0회·폴링 전용), 비-GUI 정지 부트스트래퍼 `Info` 정착 (`saeot_process_probe.cpp`, `injector.cpp`, `helper32_main.cpp`) |

### 37.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 핵심 스위트 (`saeot_tests.exe`)** | **x64 59/59 PASS · x86 59/59 PASS** (`*_be.exe`/PUBG/EAC/폴더 마커 제외 + `CREATE_SUSPENDED` 자식 감지 2건 추가) |

---

## 38. v1.4.28 Java/JetBrains IDE `KEY_TEXT_LCD_CONTRAST` (`0`) 시작 크래시 해결 (`2026-12-14`)

### 38.1 핵심 변경 요약

| 영역 | 문제 / 원인 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **`FontSmoothingGamma = 0` 백업·복원 차단 및 자가 치유** | `cttune.exe` 미실행 Win11의 `HKCU\Control Panel\Desktop\FontSmoothingGamma = 0`을 백업·복원(`ClearType(2) + FontSmoothingGamma=0`)해 JetBrains IDE(IntelliJ/Rider/Android Studio)·Java Swing `WDesktopProperties.getDesktopAAHints()`(`contrast/10 ∈ [100, 250]`)에서 `IllegalArgumentException: 0 incompatible with Text-specific LCD contrast key` 크래시 발생 | `SanitizeFontSmoothingContrast()`(`[1000, 2200]` → Java `[100, 220]`, 범위 외 `1200`), `SanitizeFontSmoothingType()`, `SanitizeFontSmoothingOrientation()`, `REG_DWORD` 검증 + `SPI_GETFONTSMOOTHINGCONTRAST` 폴백, 기존 `=0` 백업 자가 치유, `RepairInvalidSystemContrastIfNeeded()`(`saeot_svc`/`saeot_tray` 기동 시 복구) (`saeot_safety.h/.cpp`, `service/main.cpp`, `tray/main.cpp`, `scripts/restore-native.ps1`) |
| **원자적 `SystemParametersInfoW` 순서** | `SPI_SETFONTSMOOTHINGTYPE` 선브로드캐스트로 `(ClearType=2, contrast=0)` 중간 상태 노출 | `ApplyDesktopFontSmoothingAtomically()`에서 `CONTRAST`→`ORIENTATION`→`TYPE`(`SPIF_UPDATEINIFILE`) 후 마지막 `SPI_SETFONTSMOOTHING`에서만 단일 `SPIF_SENDCHANGE` (`saeot_safety.cpp`, `scripts/restore-native.ps1`) |

### 38.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 핵심 스위트 (`saeot_tests.exe`)** | **x64 60/60 PASS · x86 60/60 PASS** (`[1000, 2200]` 강제, `0` 거부, 라이브 `SPI_GETFONTSMOOTHINGCONTRAST`) |

---

## 39. v1.4.29 Chrome/Edge CIG 렌더러 `gasp` 무힌팅 미러(`unhint_cache`) & `Avalon.Graphics` 라이트/다크 재보정 (`2026-12-14`)

### 39.1 핵심 변경 요약

| 영역 | 문제 / 원인 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **온디맨드 `gasp` 무힌팅 TrueType 미러 (`unhint_cache`)** | CIG Chrome/Edge 렌더러에서 비후킹 DirectWrite가 `gasp` `GASP_GRIDFIT(0x0001)`·`GASP_SYMMETRIC_GRIDFIT(0x0004)`로 격자 스냅을 적용하고 기존 `ebdt_cache`도 `beh \|= 0x000A`로 격자 비트를 미해제 | `StripEbdtFromSfntBuffer` `gasp = 0x000A`(`GASP_DOGRAY \| GASP_SYMMETRIC_SMOOTHING`, 해시 솔트 v2). `StripGaspGridfitFromSfntBuffer`·`VerifyUnhintedGaspMirrorFile`·`EnsureUnhintedGaspFontCopy`로 힌팅된 비컬러 TrueType(`malgun`/`segoeui`/`arial`/`consola` 등)만 온디맨드 `%ProgramData%\saeot\unhint_cache\`(AppContainer/LPAC ACL, 원본·컬러 이모지·OTF/CFF 무변경) 미러링 → 크로미움 `IDWriteLocalFontFileLoader`가 `HintingMode == None && RenderMode != AliasedMono` 시 공급(`Light`/`Normal`/`Aliased` 시 즉시 해제). `saeot_cli uninstall`·`RebuildSystemEbdtCache` 정리 연동 (`saeot_config.h/.cpp`, `dwrite_hook.cpp`, `cli/main.cpp`) |
| **`Avalon.Graphics` 라이트/다크 균형 감마·대비 재보정** | 기존 공식(Balanced `GammaLevel=1421`, `GrayscaleEnhancedContrastLevel=230`)이 다크모드 흰 글자를 어둡게·라이트모드 외곽을 뭉개던 문제 | Win11 실픽셀 1:1 비교 기반 `ComputeAvalonGammaForConfig`(`1.45~2.20`, Balanced `1738` / Light `1807` / Strong `1659`), `ComputeAvalonEnhancedContrastForConfig`(`0~2.0`, Balanced `112`), `ComputeAvalonGrayscaleContrastForConfig`(`0~2.5`, Balanced `165`), `TextContrastLevel`(`0..4`, Balanced `2`) 재보정. 단조성(`Light > Balanced > Strong`)·Java `[1000, 2200]` 유지 (`src/common/saeot_shared.h`, `src/common/saeot_safety.cpp`) |

### 39.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 핵심 스위트 (`saeot_tests.exe`)** | **x64 62/62 PASS · x86 62/62 PASS** (`Avalon.Graphics` 단조성, `HintingMode` None↔Normal 토글, 비후킹 CIG DirectWrite `unhint_cache` `gasp 0x000A` 실픽셀 변화·`seguiemj.ttf` 무변경) |

---

## 40. v1.4.30 혼합 와인딩 글리프 컨투어 정규화 (`Dotum`/`Gulim`/`Batang`/`SimSun` 획 침식·소실 해결) (`2026-12-15`)

### 40.1 핵심 변경 요약

| 영역 | 문제 / 원인 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **혼합 컨투어 와인딩 글리프의 `FT_Outline_EmboldenXY` 역팽창 해결** | `gulim.ttc`(535글리프), `batang.ttc`(1,300글리프), `simsun.ttc`, `NotoSansKR-VF` 일부 글리프가 한 글자 내 반대 와인딩 혼용(예: `Dotum 12px bold` **`영`(`U+C601`)**의 초성/중성은 CCW 외곽·CW 구멍, 종성 `ㅇ`은 CW 외곽·CCW 구멍). `FT_Outline_EmboldenXY`는 단일 전역 `FT_Outline_Get_Orientation()`만 써서 합성 볼드(`kSynthBold`)·스템 다크닝 시 반대 컴포넌트(받침 `ㅇ`, `용`의 `ㅛ`, `%` 빗금, 한자 부수)가 안쪽으로 수축·침식됨 | `NormalizeOutlineWindingForEmbolden()` 구현·호출: 2차(TrueType)/3차(CFF) 베지어 평탄화 → 최소 면적 포함 부모 트리(중첩 섬 `◎`·겹침 획 `+` 보존) → 비제로 규칙 하 지배적 최상위 방향과 반대인 독립 컴포넌트 트리 원자 반전(`points`/`tags` 병렬 반전, `FT_OUTLINE_EVEN_ODD_FILL` 깊이 패리티 교대). 단일 방향 글리프 0-할당 패스트패스 우회 (`src/engine/macos_freetype_engine.h/.cpp`) |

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
| **Win11 CJK/한글·가변 폰트 전수 스캔** | `gulim.ttc`(4페이스×35,762 중 535건), `batang.ttc`(4페이스×34,844 중 1,300건), `simsun.ttc`(9건), `NotoSansKR-VF`(7건) 균일 팽창; `MS Gothic`/`Yu Gothic`/`Segoe UI Variable`/`Webdings`/`Wingdings` 무변경(오탐 0) |
| **`Dotum` 12px/16px (`2560×1440 100%`) 실측** | `영`(`U+C601`), `어`(`U+C5B4`), `용`(`U+C6A9`), `%` — Balanced 기본 및 Strong + `kSynthBold`에서 받침 `ㅇ`·중성 `ㅛ` 정상 복원 |
| **Release 빌드 & 핵심 스위트 (`saeot_tests.exe`)** | **x64 62/62 PASS · x86 62/62 PASS** (합성 이중 고리, `◎`/`+` 보존, `gulim.ttc` `'영'` 하단 잉크 밀도 회귀) |

---

## 41. v1.4.31 Chromium CIG 브라우저 `CreateRenderingParams` 감마 덮어쓰기 버그 수정 & Firefox 일체감 기본값 재보정 (`2026-12-15`)

### 41.1 핵심 변경 요약

| 영역 | 문제 / 원인 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **Chromium CIG 브라우저 `CreateRenderingParams()` 감마 역행 수정** | Chromium 계열 브라우저(`chrome.exe`, `msedge.exe`, Brave, Vivaldi, Opera, Whale, WebView2, `ui/gfx/font_util_win.cc`)는 `Avalon.Graphics\<DISPLAY>` 확인 후 `IDWriteFactory::CreateRenderingParams()`의 `gamma`·`contrast`(Skia `[0, 1]`)를 CIG 렌더러(`SkSurfaceProps`→`SkMaskGamma`)에 전달. 기존 `CreateSaeotRenderingParamsFromFactory0`가 FreeType용 `cfg.gamma`(`Balanced 1.80`, `Strong 1.95`)를 반환해 `Avalon.Graphics`를 덮어쓰고 `Strong`일수록 더 엷어짐(`yahoo.co.jp` `MS PGothic`/`Yu Gothic`이 Firefox 대비 `75.6~82.1%` 밀도) | `IsCurrentProcessCigChromiumBrowser()`(`chrome.dll`/`chrome_elf.dll`/`msedge.dll`/`msedge_elf.dll`/`embeddedbrowserwebview.dll`, Firefox/Electron 제외) + `ComputeDirectWriteCalibrationForProcess()`: CIG Chromium 브라우저의 `CreateRenderingParams`/`CreateMonitorRenderingParams`/`CreateCustomRenderingParams*`가 `Avalon.Graphics` 보정 감마·대비와 동기 반환 (`saeot_process_probe.h/.cpp`, `saeot_shared.h`, `dwrite_hook.cpp`) |
| **Firefox FreeType 일체감 `Avalon.Graphics` 재보정** | 비후킹 CIG Chromium에는 `FT_Outline_EmboldenXY`가 없어 `v1.4.29` `GammaLevel=1738`로는 라이트 모드 획이 Firefox 대비 엷음 | Skia `SkMaskGamma`(라이트 `1-(1-srca)^(1/g)`·다크 `raw^(1/g)`+`adjustedContrast=0`) 및 `MacOSFreeTypeEngine` 1:1 실측 반영 — **Balanced(기본)** `GammaLevel=1257, EC=122(Skia 1.00), GEC=228, TC=3`, **Strong** `GammaLevel=1044, EC=158(Skia 1.00), GEC=284, TC=4`, **Light** `GammaLevel=1442, EC=90, GEC=177, TC=2`, **Classic** `GammaLevel=1334, EC=110, GEC=209, TC=3`(Java `[1000, 2200]`·단조성 유지) (`src/common/saeot_shared.h`, `src/common/saeot_safety.cpp`) |

```mermaid
flowchart LR
    A["saeot Config<br/>(Balanced / Strong / Light)"] --> B["Avalon.Graphics\\DISPLAY*<br/>Gamma 1257 / 1044 / 1442"]
    A --> C{"Process Type?"}
    C -- "CIG Chromium Browser<br/>(Chrome/Edge/Brave/Vivaldi)" --> D["CreateRenderingParams() Hook<br/>returns Avalon Gamma + EC≥1.0"]
    D --> E["IPC → Unhooked CIG Renderer<br/>SkMaskGamma + unhint_cache"]
    C -- "Hooked App<br/>(Firefox / Electron / Win32)" --> F["FreeType Stem Darkening<br/>+ cfg.gamma (1.80 / 1.95)"]
    E -. "92~96% Ink Parity" .-> F
```

### 41.2 검증 결과

| 항목 | 결과 |
|---|---|
| **`yahoo.co.jp` (`MS PGothic 14px/12px`, `Yu Gothic 14px`, `맑은 고딕`, `Segoe UI`) 1:1 실측** | Chromium 라이트 잉크 밀도(Firefox 대비): **Balanced** `82.1% → 92.3%`, **Strong** `75.6% → 91.5%`(Firefox Balanced 대비 `96.5%`), 다크 번짐 0% 유지 |
| **Release 빌드 & 핵심 스위트 (`saeot_tests.exe`)** | **x64 62/62 PASS · x86 62/62 PASS** (`Avalon.Graphics` 범위/단조성, `ComputeDirectWriteCalibrationForProcess` CIG vs Firefox 분기) |

---

## 42. v1.4.32 Chromium 한자(CJK Ideograph) 전용 `glyf` 광학 획 보강 & 환경설정/CLI 옵션화 (`2026-12-15`)

### 42.1 핵심 변경 요약

| 영역 | 요구사항 / 문제 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **중국어·일본어 한자 전용 `glyf` 광학 획 보강 (`ApplyHanjaGlyfBoostToSfntBuffer`)** | `v1.4.31` 전역 감마 하향이 한글·영문·가나까지 일괄 두껍게 만듦; 한자 폰트(`msgothic`/`YuGothR`/`malgun`/`simsun`/`meiryo`/`msyh`/`mingliub`/`gulim`/`batang`)는 100% TrueType 단순 `glyf` 저장 | `cmap`(Format 4/12)에서 **순수 한자(`U+3400..4DBF`, `U+4E00..9FFF`, `U+F900..FAFF`, `U+20000..2FA1F`, 비한자 공용 GID 제외)** 단순 `glyf`에만 `FT_Outline_EmboldenXY` 동등 외곽 보강(깊이 패리티 + 개별 와인딩 검사로 혼합 와인딩·`回`/`國` 무침식) 적용 후 미러(`ebdt_cache`/`unhint_cache`) 저장. 한글·가나·라틴·숫자·Bold(`usWeightClass>=600`/`macStyle&1`)·컬러 이모지·OTF/CFF·`C:\Windows\Fonts` 무변경. 3단계 티어(`Light 0.95%/0.60%`·`Balanced 1.35%/0.85%`·`Strong 1.75%/1.10%`) (`saeot_config.h/.cpp`, `dwrite_hook.cpp`) |
| **3단계 `ChromiumBoostMode` (`hanja`/`all`/`off`) 옵션화** | 한자 전용·전역(`v1.4.31`)·기본 균형(`off`) UI/CLI 선택 지원 | `SaeotChromiumBoostMode`(`kChromiumBoostHanjaOnly=0`·`All=1`·`Off=2`), `reservedDiagPad`(오프셋 `756`) 재활용(`sizeof==760` ABI 유지), INI `[Rendering] ChromiumBoostMode`, `hanja`/`off` 시 균형(`Balanced Gamma=1734`)·`all` 시 전역(`1257`), 설정 창 Row 4 **`크로미움 보강`**(`900×768dp`)·`saeot_cli chromium-boost <hanja\|all\|off>`·한/영 i18n (`saeot_shared.h`, `saeot_safety.h/.cpp`, `saeot_config.h/.cpp`, `saeot_i18n.cpp`, `service/main.cpp`, `tray/main.cpp`, `cli/main.cpp`) |

```mermaid
flowchart TD
    OPT{"ChromiumBoostMode<br/>(Settings UI / saeot_cli chromium-boost)"}
    OPT -- "hanja (기본·권장)" --> B1["Avalon.Graphics: 라이트/다크 균형 (Gamma 1.73)<br/>한글 · 가나 · 영문 · 다크모드 100% 순정 균형"]
    OPT -- "hanja (기본·권장)" --> B2["ebdt_cache / unhint_cache SFNT 미러<br/>한자(CJK Ideograph) glyf만 광학 획 보강 (Tier 1~3)<br/>한글·영문·Bold 글리프 바이트 무변경"]
    OPT -- "all" --> A1["Avalon.Graphics & CreateRenderingParams<br/>전역 감마/대비 보강 (Balanced 1.26 / Strong 1.04)"]
    OPT -- "off" --> O1["Avalon.Graphics: 균형 (1.73)<br/>순수 무힌팅 gasp(0x000A) 미러만 공급"]
    B1 --> CIG["CIG Chromium/Edge 렌더러<br/>(CIG 비우회 · Windows\\Fonts 무수정)"]
    B2 --> CIG
    A1 --> CIG
    O1 --> CIG
```

### 42.2 검증 결과

| 항목 | 결과 |
|---|---|
| **1:1 픽셀·속도 실측 (`msgothic`/`YuGothR`/`malgun`)** | 최초 캐시 `78~172ms`(적중 `<0.1ms`), `hanja` 모드에서 한자(`東`·`漢`·`主要`·`東京`·`鬱`)만 보강·**한글(`한`)·영문(`A`)·Bold(`malgunbd.ttf`) 0픽셀 차이(비트 동일)** |
| **Release 빌드 & 핵심 스위트 (`saeot_tests.exe`)** | **x64 63/63 PASS · x86 63/63 PASS** (`ChromiumBoostMode` IPC/INI, `ComputeHanjaBoostTier`, 비후킹 DirectWrite 한자(`東`) 증가 vs `한`/`A`/Bold 동일) |

---

## 43. v1.5.0 업데이트 채널(`release`/`beta`), 스마트 업데이트 알림 & 크로미움 보강 기본값 개편 (`2026-12-15`)

### 43.1 핵심 변경 요약

| 영역 | 요구사항 / 변경 내용 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **크로미움 보강 기본값·문구 정비** | `한자` 표기 통일 및 기본값 `꺼짐 (기본 균형)` 전환 | `SaeotChromiumBoostMode` 재배치(`kChromiumBoostOff=0` 기본·`HanjaOnly=1`·`All=2`, `sizeof==760`), **`한자만 선명하게`**(`Hanja Only (Sharp Ideographs)`), `ResetConfigToDefaults`·UI·CLI 기본 `off` (`saeot_shared.h`, `saeot_config.h/.cpp`, `saeot_i18n.cpp`, `dwrite_hook.cpp`, `tray/main.cpp`, `cli/main.cpp`) |
| **`master`(`release`) / `develop`(`beta`) 파이프라인** | 브랜치별 안정 `release`/불안정 `beta` 자동 분류 | `CMakeLists.txt` `VERSION 1.5.0`·`SAEOT_FULL_VERSION`/`SAEOT_BUILD_CHANNEL`, `build.ps1` `-Channel auto\|release\|beta` + `.saeot_ver_stamp`, `build-release.yml` 채널·`prerelease`·`make_latest` 자동 분기 (`CMakeLists.txt`, `scripts/build.ps1`, `.github/workflows/build-release.yml`, `src/*/*.rc`, `saeot_setup.manifest`) |
| **채널별 SemVer 2.0 업데이터 & 캐시** | `release` 안정 전용 / `beta` 통합 최고 SemVer | `SaeotUpdateChannel`(`Release=0`·`Beta=1`), `[General] UpdateChannel=release\|beta`, `SaeotSemVer::preRelease` 비교(`beta.2 < beta.10 < stable`), `ParseGitHubReleasesJson(..., channel)`(`per_page=30`), 채널별 로컬 캐시(`%LOCALAPPDATA%\saeot\update_cache.ini`, `CheckForUpdateCachedOrQuick`) (`saeot_updater.h/.cpp`, `saeot_config.h/.cpp`) |
| **트레이 조건부 메뉴 · 설정/CLI 배너** | 업데이트 존재 시에만 트레이 메뉴 노출, 설정 오픈·CLI 실행 시 안내 | `ShowContextMenu`에서 `cachedUpdate.ok && cachedUpdate.updateAvailable`일 때만 `업데이트 (vX.Y.Z)...` 노출. 설정(`900×792dp`) Row 5 **업데이트 채널** + Bar 3 배너(`TriggerAsyncUpdateCheck`·`WM_SYNC_UPDATE_CHANNEL`), CLI `saeot_cli channel <release\|beta>`·`PrintCliUpdateBannerIfAvailable()` (`tray/main.cpp`, `cli/main.cpp`, `saeot_i18n.cpp`) |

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
| **Release 빌드 & 핵심 스위트 (`saeot_tests.exe`)** | **x64 64/64 PASS · x86 64/64 PASS** (SemVer 2.0 정렬, 채널 필터, 캐시 격리, `UpdateChannel` INI, `ChromiumBoostMode` `off` 기본값·로컬라이징) |

---

## 44. v1.5.1 Firefox 설정 적용 시 `DWrite.dll` NULL 역참조 크래시 및 GitHub Pages `master` 배포 해결 (`2026-12-15`)

### 44.1 원인 분석 및 핵심 변경 요약

| 영역 | 원인 분석 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **Firefox `설정 저장 및 적용` 시 `DWrite.dll` 크래시 (`0xC0000005` @ `0x0`)** | `WM_FONTCHANGE` 후 Firefox(`xul.dll` `gfxDWriteFont`)가 신규 `IDWriteFontFace`에서 `TryGetFontTable('EBLC')`를 호출하고 `exists==FALSE`여도 무조건 `ReleaseFontTable(ctx)`(`nullptr`) 호출. `TagTryGetFontTable`이 `orig()`를 생략해 `m_fontFileStream`(`[this+0x100]`)이 `nullptr`로 남아 `DWrite.dll!ReleaseFontTable`에서 `0x0` 역참조(`R8='EBLC'`, `RCX=0`, `RDX=0`) | **이중 방어**: ① `IDWriteFontFace::ReleaseFontTable`(slot 13)을 `TryGetFontTable`(slot 12)보다 먼저 후킹해 `tableContext==nullptr` no-op(`TagReleaseFontTable`) ② EBDT/EBLC 마스킹 시에도 `orig()` 선조회로 `m_fontFileStream` 초기화 후 즉시 해제·`exists=FALSE` ③ `CreateSaeotRenderingParamsFromFactory0` NULL 가드 (`src/hook/dwrite_hook.cpp`) |
| **GitHub Pages `master` 배포 차단** | `github-pages` Environment 허용 브랜치에 `develop`만 등록되어 `master` 배포 거부 | `github-pages` 배포 정책에 `master` 추가 |

### 44.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 핵심 스위트 (`saeot_tests.exe`)** | **x64 65/65 PASS · x86 65/65 PASS** (미초기화 `ISOLATED` `IDWriteFontFace` 2종 `TryGetFontTable('EBLC')+ReleaseFontTable(ctx)` 및 `ReleaseFontTable(nullptr)` 회귀) |

---

## 45. v1.5.2 `macOS Classic Grayscale` 프리셋 신설 및 기본값 전환 (`2026-12-15`)

### 45.1 핵심 변경 요약

| 영역 | 변경 내용 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **`macOS Classic Grayscale` 신설 & 기본값 전환** | `macOS Classic (Light LCD)`(`stemDarkeningStrength=0.45`, `gamma=1.80`, `darkTextContrast=1.38`, `lightTextContrast=1.10`, `subpixelPhases=4`, `hintingMode=None`, `lcdFilterMode=Light`)와 동일·픽셀 모드만 `Grayscale`인 기본 프리셋 신설 | INI `0..4` 호환 유지, `kPresetMacOSClassicGrayscale = 5`·`kDefaultPreset` 정의 및 전 계층 기본값 통일 (`saeot_shared.h/.cpp`, `saeot_config.cpp`, `saeot_safety.cpp`, `macos_freetype_engine.cpp`, `dllmain.cpp`, `service/main.cpp`) |
| **UI · 트레이 · CLI · 다국어 연동** | 설정 콤보·트레이·CLI `style`·다국어팩 최상단 추가 | `PresetToComboIndex`/`ComboIndexToPreset`, `kCmdPresetClassicGrayscale`, `saeot_cli style classic-grayscale`, `saeot_i18n.cpp`·`lang/ko.lang`·`lang/en.lang` (`tray/main.cpp`, `cli/main.cpp`, `saeot_i18n.cpp`, `lang/*.lang`) |

### 45.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 핵심 스위트 (`saeot_tests.exe`)** | **x64 65/65 PASS · x86 65/65 PASS** (`macOS Classic Grayscale` vs `Light LCD` 일치·`Grayscale` 분기, `ResetConfigToDefaults`, KO/EN) |

---

## 46. v1.5.3 환경설정 패널 `업데이트 채널` 컨트롤 배치 개선 (`2026-12-15`)

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **업데이트 행 통합 배치 (`900×784dp`)** | **업데이트 채널** 콤보박스를 Bar 3 `[업데이트 확인...]` 좌측(`상태 바 20..428`·`라벨 434..530`·`콤보 536..728`·`버튼 734..862`)으로 통합하고 상태 바 문구 축약 | `src/tray/main.cpp`, `src/common/saeot_i18n.cpp` |
| **검증 결과** | **x64 65/65 PASS · x86 65/65 PASS** | `tests/saeot_tests.cpp` |

---

## 47. v1.5.4 혼합 DPI 팝업 타이틀바 드래그 어긋남 해결 · 정식/베타 약관 분리 · 트레이 메뉴 경량화 (`2026-12-15`)

### 47.1 근본 원인 및 변경 사항

| 영역 | 원인 / 변경 내용 | 수정 파일 |
|---|---|---|
| **혼합 DPI 타이틀바 배율 이탈 수정 (`ScopedWindowDpiContext`)** | PMv2 프로세스(`saeot_tray.exe` 등) 내 System-Aware/DPI-Unaware `#32770` `MessageBoxW` 팝업에 워치독·드래그 훅이 PMv2 좌표로 `GetWindowRect`/`UpdateLayeredWindow`를 호출해 DWM 가상화가 배율만큼 중복 곱셈(192/96=2×, `(3344,1952)→(6688,3904)`). `ScopedWindowDpiContext(hwnd)`로 모든 좌표·생성·`SetWindowPos`·`UpdateLayeredWindow`·워치독을 대상 창 `DPI_AWARENESS_CONTEXT`에서 실행 + `WS_EX_TOPMOST` Z-순서 동기화·`extRc` 지연 방어·`DWMWA_CAPTION_BUTTON_BOUNDS` 보정 | `src/hook/titlebar_hook.cpp` |
| **`사용자 약관` PMv2 다크모드 전용 창** | 레거시 `MessageBoxW` → PMv2 다크/라이트 전용 모달 창(`SaeotUserTermsDialogClass`, 채널 배지·스크롤 본문·복사/확인) | `src/tray/main.cpp` |
| **정식(Release) / 베타(Beta) 약관 분리** | `terms.release.*`·`terms.beta.*` 분리 및 `kAppIsBetaBuild` 연동(트레이·설정·`saeot_cli terms [release\|beta]`·`saeot_setup`·`docs-site/terms.html`) | `src/common/saeot_i18n.cpp`, `src/cli/main.cpp`, `src/setup/main.cpp`, `docs-site/terms.html`, `docs-site/app.js` |
| **트레이 메뉴 경량화** | `스타일`, `픽셀 모드`, `기본값 복원`, `트레이만 닫기 (엔진 유지)` 4항목·미사용 핸들러 제거 | `src/tray/main.cpp` |
| **회귀 테스트** | Test 2 KO/EN 정식·베타 약관 검증, Test 6 Part C 혼합 DPI 모달 드래그·워치독 0px 이탈 검증 | `tests/saeot_tests.cpp` |

### 47.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 스위트 (`saeot_tests.exe`)** | **x64 66/66 PASS · x86 66/66 PASS** (혼합 DPI 모달 0px 정렬, KO/EN 정식·베타 약관) |

---

## 48. v1.5.5 새옷 ON/OFF 토글 · Firefox 동시 실행 시 `DWrite.dll` `ReleaseFontTable` 크래시 및 초기화 경합 근본 강화 (`2026-12-15`)

### 48.1 원인 분석 및 핵심 변경 요약

| 영역 | 원인 분석 | 해결 구현 (`수정 파일`) |
|---|---|---|
| **`TryGetFontTable` 비-SFNT 오류 전파 복원 (`TagTryGetFontTable`)** | Firefox 162(`xul.dll+0x30A2F90` `gfxDWriteFont::HasBitmapStrikeForSize`)는 `FAILED(hr)` 시 탈출, `SUCCEEDED(hr)`+`!exists` 시 `ReleaseFontTable(ctx)` 호출. `BITMAP`/`VECTOR`/`TYPE1`/`UNKNOWN`/`RAW_CFF` 실패 시 네이티브 `DWrite.dll`은 `DWRITE_E_FILEFORMAT`(`0x88985009`/`0x88985000`) 반환·`m_fontFileStream=NULL`이나 기존 훅이 `S_OK`+`exists=FALSE`로 삼켜 크래시 유발 | 출력 포인터 초기화 후 `orig()` 호출, **`FAILED(probeHr)` 시 원본 `HRESULT` 전파**. `MixSfntTableSample`도 `tableCtx != nullptr`일 때만 해제 (`src/hook/dwrite_hook.cpp`) |
| **`ReleaseFontTable` NULL/SEH 다중 방어 (`TagReleaseFontTable`)** | `DWrite.dll+0xAEF70`→`0xAF063`의 `tableContext`/`[this+0x100]` NULL 미검사로 `EXCEPTION_ACCESS_VIOLATION_READ @ 0x0` 발생 | `if (!self \|\| !tableContext \|\| !orig) return;` + SEH 래퍼(`SafeCallReleaseFontTableImpl`) 보호 및 `dwrite_release_font_table_seh` 해설 추가 (`dwrite_hook.cpp`, `saeot_diag.cpp`) |
| **지연 vtable 원자 배치 (`ScopedDWriteBatchApply`) & 쌍 불변식** | `Hook_DWriteCreateFactory`·`TagCreateFontFace`·`TryWrapGlyphRunAnalysis` 개별 `MH_EnableHook`(최대 15회 정지), `ReleaseFontTable` 실패 미확인, `g_seenFaceVtables[0]` 체크로 `ISOLATED`/`DWriteCore` 프로브 생략 | ① `ScopedDWriteBatchApply`+`g_dwriteQueueEpoch` 단일 `MH_ApplyQueued()` 원자화·종료 시 일괄 해제(`QueueDisableAllLocked`→`MH_ApplyQueued`→`RemoveAllLocked`) ② `if (releaseHookOk)`일 때만 `TryGetFontTable` 후킹 ③ `g_seenFactoryVtables[8]` 락프리 캐시로 전 팩토리(`SHARED`/`ISOLATED`/`DWriteCore`) 1회 원자 프로브 (`src/hook/dwrite_hook.cpp`) |
| **`LdrRegisterDllNotification` 경합 창 차단 & 훅 버전 리소스** | `InstallDirectWriteHooks()`~`LdrRegisterDllNotification` 1~2ms 경합 창 및 `saeot_hook*.dll` 버전 리소스 부재 | 등록 직후 `if (AnyLazyFontModuleNeedsHook()) TryInstallLazyModuleHooks(false);` 재검사, `src/hook/saeot_hook.rc`(`VFT_DLL` `VS_VERSION_INFO`) 연동 (`dllmain.cpp`, `saeot_hook.rc`, `CMakeLists.txt`) |

### 48.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 스위트 (`saeot_tests.exe`)** | **x64 67/67 PASS · x86 67/67 PASS** (비-SFNT 오류 전파, NULL/비-NULL `ReleaseFontTable` SEH 방어, 200회 동시 ON/OFF 토글 + Firefox `EBLC`/`EBSC` 스트레스) |

---

## 49. v1.5.6 설치 패키지 실행 파일 관리자 권한(UAC) 요구 및 자동 시작 승격 연동 (`2026-12-15`)

### 49.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **`saeot_tray.exe`·`saeot_svc.exe` UAC 매니페스트 (`requireAdministrator`)** | 직접 실행 시 표준 권한(`elevated=0`) 저하 방지를 위해 `requireAdministrator` 매니페스트 내장 + `/MANIFEST:NO`(`saeot_cli.exe`는 `asInvoker` 유지) | `saeot_tray.manifest`, `saeot_tray.rc`, `saeot_svc.manifest`, `saeot_svc.rc`, `CMakeLists.txt` |
| **시작 메뉴 `SLDF_RUNAS_USER`** | `CreateStartMenuShortcut` `새옷 (saeot).lnk`에 `IShellLinkDataList::SetFlags(SLDF_RUNAS_USER)` 설정 | `src/setup/main.cpp` |
| **작업 스케줄러 `/RL HIGHEST` & CLI 단일 UAC** | `saeot\SaeotTray` `/RL HIGHEST` 추가, 일반 터미널 `saeot_cli on`/`gui` 시 `ERROR_ELEVATION_REQUIRED(740)` 없이 `saeot_tray.exe --start-svc` 단일 UAC 승격, 기실행 트레이 `WM_OPEN_PREVIEW_FROM_CLI`(UIPI 허용) 즉시 포커스 | `src/cli/main.cpp`, `src/tray/main.cpp` |

### 49.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 스위트 (`saeot_tests.exe`)** | **x64 68/68 PASS · x86 68/68 PASS** (`RT_MANIFEST` `requireAdministrator` 및 `saeot_cli.exe` `asInvoker`) |

---

## 50. v1.5.7 일상 실행 UAC / `Unknown publisher` 경고 제거 — Task Scheduler COM 관리자 브로커 아키텍처 (`2026-12-15`)

### 50.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **Task Scheduler 2.0 COM 브로커 (`saeot_task_broker`)** | 최초 설치 1회 승격 시 `\saeot\SaeotService`(`TASK_RUNLEVEL_HIGHEST`, 대화형)와 `\saeot\SaeotTray`(`TASK_RUNLEVEL_LUA`)를 COM `ITaskService`로 등록. `\saeot\SaeotService` SDDL에 **설치 본인 SID 읽기·실행 전용(`GRGX`)**만 부여해 Medium-IL `saeot_tray`/`saeot_cli`가 `IRegisteredTask::Run()`으로 관리자 엔진(`elevated=1`)을 **UAC 0회** 기동(경로·`RunLevel` 검증). 배터리 제한·72시간 강제 종료 해제(`DisallowStartIfOnBatteries=false`, `StopIfGoingOnBatteries=false`, `ExecutionTimeLimit=PT0S`) | `src/common/saeot_task_broker.h/.cpp`, `CMakeLists.txt` |
| **트레이·시작 메뉴 `asInvoker` 복귀 & UIPI** | `saeot_tray.exe` `asInvoker` 복귀·`SLDF_RUNAS_USER` 제거로 UAC/`Unknown publisher` 제거(`saeot_svc.exe`는 `requireAdministrator` 유지), 단일 인스턴스 포커스 `WM_OPEN_PREVIEW_FROM_CLI` 통일 | `saeot_tray.manifest`, `tray/main.cpp`, `setup/main.cpp`, `cli/main.cpp` |
| **Medium-IL 안전 종료 이벤트 SDDL (`Local\SaeotDaemonStopEvent`)** | `D:(A;;GA;;;SY)(A;;GA;;;BA)(A;;0x00100002;;;AU)S:(ML;;NW;;;ME)` 적용으로 일반 권한 `saeot_tray`/`saeot_cli stop`이 관리자 `saeot_svc`를 `ACCESS_DENIED` 없이 중지(AppContainer/Low 차단 유지) | `src/service/main.cpp` |

### 50.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 스위트 (`saeot_tests.exe`)** | **x64 69/69 PASS · x86 69/69 PASS** (매니페스트 검증, `GRGX` SDDL 파싱, 불일치 실행 경로 거부) |

---

## 51. v1.5.8 GUI/CLI 동시성·연타 방어 강화 및 Qt/Perforce 96 DPI (100% 스케일) GDI 글리프 클리핑 해결 (`2026-12-16`)

### 51.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **Qt / Perforce 96 DPI (100%) GDI 글리프 외곽 클리핑 수정** | `devicePixelRatio == 1.0`(2560×1440 @ 100%)에서 Qt(`QWindowsFontEngine`) `GetGlyphOutlineW(GGO_METRICS \| GGO_GLYPH_INDEX)`가 미후킹 GDI 박스를 반환해 `drawGDIGlyph(margin=0)` DIB 외곽이 잘리던 문제 수정: `GGO_METRICS`에서 FreeType 외접 박스(`gmBlackBoxX/Y`, `gmptGlyphOrigin`) 반환 + 원본 `gmCellIncX/Y` 보존, 단일 글리프 흑백 알파 마스크 DIB 컬러 이모지 치환 방지 | `src/hook/gdi_hook.cpp` |
| **GUI 연타·재진입 및 CLI 동시성 하드닝** | `ScopedNamedMutex` 크로스-프로세스 락(`ConfigIni`, `EbdtCache`, `Control`, `UpgradeOp`, `Svc`/`Tray`/`Setup` 단일 인스턴스), 원자적 임시파일 교체(`MoveFileExW`+INI 플러시), `BroadcastSystemFontRefresh` 직렬화·병합, 전 버튼 `BN_CLICKED` 필터·`ScopedPanelActionGuard`·`DrainQueuedButtonClicks`·단일 모달·`opSeq`·쿨다운 | `saeot_safety.h/.cpp`, `saeot_config.cpp`, `saeot_updater.cpp`, `saeot_i18n.cpp`, `tray/main.cpp`, `cli/main.cpp`, `service/main.cpp`, `setup/main.cpp` |

### 51.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 스위트 (`saeot_tests.exe`)** | **x64 74/74 PASS · x86 74/74 PASS** (Qt 96 DPI `margin=0` `GGO_METRICS`↔`ExtTextOutW` 0px 클리핑, `GM_ADVANCED`, `[Test 10]` 멀티스레드 동시성) |

---

## 52. v1.5.9 업데이트 확인 창 버튼 가시성·중복 요청 차단 및 WinUI 지원 안내 정비 (`2026-12-16`)

### 52.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **초기 조회 데드락 해소 & 최신 버전 시 `지금 업그레이드` 숨김** | `UpdateDialogState::phase` 초기값 `UpdateDialogPhase::Idle` 분리로 초기 조회 정상 기동. `지금 업그레이드` 버튼은 상위 다운로드 가능 릴리스 확인 시에만 표시, 최신·확인 중·오류·미존재 시 숨김 후 3버튼(`다시 확인`/`릴리스 페이지 열기`/`닫기`) 재배치 | `src/common/saeot_updater.h`, `src/tray/main.cpp` |
| **중복 요청 차단 (`EvaluateUpdateDialogPolicy`)** | 조회/다운로드/설치 중 비활성, `다시 확인` 3초(`kUpdateRecheckCooldownMs`)·실패/취소 2초(`kUpdateUpgradeCooldownMs`) 쿨다운, 원자적 슬롯(`g_app.upgradeOpInFlight`) + 기동 10초 유예(`g_app.upgradeLaunchedTick`) + 크로스-프로세스 뮤텍스(`kMutexUpgradeOpName`/`kMutexSetupInstanceName`), `WM_COMMAND` 상태 재검증·클릭 드레인 | `src/common/saeot_updater.h`, `src/tray/main.cpp`, `tests/saeot_tests.cpp` |
| **WinUI 2/3 지원 안내 정비** | WinUI 3, WinUI 2/XAML Islands, CIG/PPL 스토어 앱, WebView2, OS 보호 호스트별 적용 범위 표·FAQ를 문서 및 GitHub Pages(한/영) 반영 | `docs/03-windows-font-apis.md`, `README*.md`, `FAQ.md`, `docs-site/features.html`, `faq.html`, `app.js` |

### 52.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 스위트 (`saeot_tests.exe`)** | **x64 75/75 PASS · x86 75/75 PASS** (`EvaluateUpdateDialogPolicy` 초기 `Idle`, 최신/확인/오류 버튼 숨김, 쿨다운/진행/유예 차단) |

---

## 53. v1.6.0-beta.1 새옷 전체 UI 네이티브 C++/WinRT WinUI 3 (Self-Contained) 전면 개편 (`2026-12-17`)

### 53.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **C++/WinRT WinUI 3 환경설정·미리보기 앱 전면 개편** | Win32 GDI `src/tray/main.cpp` → Windows App SDK 1.7 **Self-Contained C++/WinRT WinUI 3**(`/MT`, `.NET`/외부 VC++ 0 의존). `MicaBackdrop` + 확장 타이틀바(에메랄드 `옷` 배지·버전/상태 알약) + 좌측 `NavigationView` 5개 뷰(**렌더링·미리보기**, **EBDT 미러 캐시**, **진단·오류 로그**, **업데이트**, **일반·약관**)·재시작 프로세스 `ContentDialog`. `MacOSFreeTypeEngine`→`WriteableBitmap` 1:1 라이트/다크 분할 미리보기 및 `EvaluateUpdateDialogPolicy` 반영 | `src/ui/SaeotWinUI.vcxproj`, `App.xaml*`, `MainWindow.*`, `TrayBackend.*`, `winmain.cpp`, `SaeotWinUI.rc` |
| **WinUI 3 설치·업그레이드·제거 마법사 & 부트스트래퍼** | `saeot_setup_core` 분리, `saeot_setup.exe` 경량 UAC 부트스트래퍼 전환: LZMS 페이로드(`RCDATA #101`) `%TEMP%` 스테이징 → 관리자 토큰 상속 WinUI 3 `SetupWindow`(`--setup-wizard`)로 3단계 설치·조용한 설치(`/S`, 약관+자동 동의)·업그레이드·제거 통합 | `src/setup/setup_core.h/.cpp`, `src/setup/main.cpp`, `src/ui/SetupWindow.*` |
| **멀티-아키텍처 빌드 통합 & 회귀 테스트** | `scripts/build.ps1` CMake(`/MT`) + MSBuild WinUI 3(`x64`/`x86`/`arm64`, VS 2022 `v143`·VS 2026 `v145` 자동 감지) 일괄 패키징, `asInvoker`+`Microsoft.UI.Xaml` SxS 매니페스트·`setup_core` CLI 파서 테스트 추가 | `CMakeLists.txt`, `scripts/build.ps1`, `.gitignore`, `tests/saeot_tests.cpp` |

### 53.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 스위트 (`saeot_tests.exe`)** | **x64 76/76 PASS · x86 76/76 PASS** (SxS 매니페스트, `setup_core` CLI/경로 안전성, `x64`/`x86` `MainWindow`·`SetupWindow` PMv2 DPI 스크린샷 검증) |

---

## 54. v1.6.0 정식 릴리즈 — WinUI 3 반응형 UI·다국어 버튼 줄바꿈·광학 미세 조정 가이드·트레이 메뉴 간소화 및 백그라운드 업데이트 알림 (`2026-12-17`)

### 54.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **다국어 버튼·텍스트 잘림 해소 (`WrapPanel` + 줄바꿈)** | 커스텀 `SaeotWinUI.WrapPanel`(`MeasureOverride`/`ArrangeOverride`) 및 전 버튼 `TextWrapping="Wrap"`(`SetButtonLabel`)·토글 헤더(`SetToggleHeader`) 적용 | `src/ui/WrapPanel.idl/.h/.cpp`, `MainWindow.xaml*`, `SetupWindow.xaml*`, `SaeotWinUI.vcxproj` |
| **반응형 리사이즈 (`Auto` 네비게이션 + 3단계 리플로우)** | `NavigationView` `PaneDisplayMode="Auto"`(`Expanded`≥820dp / `Compact` 460~819dp), 2열↔1열 자동 전환, EBDT·진단 가로 스크롤 보호, 툴바/토글 행 분리, `PreferredMinimumWidth/Height` | `src/ui/MainWindow.xaml`, `MainWindow.xaml.h/.cpp` |
| **광학 미세 조정 카드화** | 누락 키(`gui.lbl.stem` 등) 보강 및 4항목(**획 굵기 보강**, **감마 곡선**, **라이트 모드 글자 대비**, **다크 모드 글자 대비**) 제목·실시간 수치 배지·슬라이더·상세 설명 카드화(한/영 완비) | `src/common/saeot_i18n.cpp`, `lang/*.lang`, `src/ui/MainWindow.xaml*` |
| **트레이 간소화 & 백그라운드 업데이트 배지** | 트레이 메뉴 정리(상태 헤더·`설정`·업데이트 시 `업데이트(vX.Y.Z)...`·`새옷 완전히 끄기`, `Ctrl+Alt+Shift+F12` 유지). 설정창 오픈 시 비차단 업데이트 체크 후 새 버전 시 **업데이트** 탭 `AttentionValueInfoBadgeStyle` 배지·툴팁 즉시 표시 | `src/ui/TrayBackend.cpp`, `src/ui/MainWindow.xaml*`, `src/common/saeot_i18n.cpp` |
| **정식 릴리즈 (`v1.6.0`) 배포 & i18n 검증** | `master` 정식 승격, WinUI 3 전체 `i18n` 키 누락 차단 테스트(77개), README·SECURITY·GitHub Pages 갱신 | `CMakeLists.txt`, `saeot_shared.h`, `scripts/build.ps1`, `tests/saeot_tests.cpp`, `README*.md`, `SECURITY.md`, `docs-site/*` |

### 54.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 스위트 (`saeot_tests.exe`)** | **x64 77/77 PASS · x86 77/77 PASS** (WinUI 3 `i18n` 351키 누락 0건, `1060dp`/`580dp`/`480dp` 리사이즈 라이브 캡처) |

---

## 55. v1.6.1 설정 창 업데이트 탭 및 스크롤 뷰 반응형 레이아웃 정렬 수정 (`2026-12-17`)

### 55.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **`ScrollViewer` 우측 밀림·잘림 수정** | `ScrollViewer` 직접 `Padding` + `StackPanel MaxWidth` 조합의 `ScrollContentPresenter` 오프셋 밀림 해소 → 좌측 정렬 반응형 `Grid`(`Width="*" MaxWidth="980"` + `Auto`) 전 탭(**업데이트·렌더링·일반·하단 바**) 통일 | `src/ui/MainWindow.xaml`, `MainWindow.xaml.cpp` |
| **업데이트 탭 Win11 설정 스타일 재구성** | `ComboUpdateChannel`을 2열→1열 설정 카드(`GridUpdChannelRow`)로 재배치, 상단 히어로 카드에 배지·진행률·액션 버튼(`지금 업그레이드`/`다시 확인`/`릴리스 페이지 열기`) 통합, 중복 오류·원시 URL 정리, `gui.upd.channel_desc` 추가 | `MainWindow.xaml`, `MainWindow.xaml.cpp`, `saeot_i18n.cpp`, `lang/*.lang`, `tests/saeot_tests.cpp` |

### 55.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 스위트 (`saeot_tests.exe`)** | **x64 77/77 PASS · x86 77/77 PASS** (`1060×840`, `1420×860`, `680×720`, `480×640` 4개 창 크기 라이브 검증) |

---

## 56. v1.6.2 내장 플랫폼 심볼 폰트("Saeot Symbols") — 애플 로고 · 애플 키보드 · 닌텐도 버튼 · 리눅스 턱스 펭귄 (`2026-12-17`)

### 56.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **자체 생성 벡터 TrueType (`saeot_symbols.ttf`)** | 외부 폰트 없이 C++ 표준 TrueType SFNT(`OS/2`, `cmap` 4+12, `gasp=0x000A`, `glyf` 2차 베지어+자동 와인딩 정규화) 생성 → `%ProgramData%\saeot\fonts\saeot_symbols.ttf`(폴백 `%LOCALAPPDATA%\saeot\fonts`, AppContainer/LPAC ACL, `C:\Windows\Fonts` 무수정). 지원: **애플 로고**(`U+F8FF`/`U+F302`/`U+F179`), **애플 키보드 28종**(`⌘ ⌥ ⌃ ⇧ ⇪ ⌫ ⌦ ⎋ ⏎ ↩ ⌅ ⌤ ⇥ ⇤ ⇞ ⇟ ↖ ↘ ⌧ ⏏ ⏻ ⏼ ⏽ ⏾ ⭘ ␣ ⎈ ⌨`), **닌텐도 Switch & DS/3DS 66종**(`A/B/X/Y/L/R/ZL/ZR/SL/SR/D-Pad/+/-/Home/Capture/Stick/L3/R3/Circle Pad/Joy-Con/Pro`), **리눅스 턱스 4종**(`U+F17C`/`U+F31A`/`U+E712`/`U+F033D`) | `src/common/saeot_symbols_font.h/.cpp`, `CMakeLists.txt` |
| **전 계층 폴백 연동 (DirectWrite·DWriteCore·FreeType·GDI)** | ① `dwrite`/`DWriteCore` `IDWriteFontFallback::MapCharacters`·`IDWriteFontFallback1::MapCharacters` 훅(Chrome/Edge CIG·Firefox·Skia·Qt) ② `IDWriteFontFallbackBuilder`+`CreateTextFormat`/`CreateTextLayout`/`CreateGdiCompatibleTextLayout`/`IDWriteFactory6::CreateTextFormat`(Notepad·WinUI 3·Terminal·Office·D2D, `Segoe Fluent Icons`/`Segoe UI Symbol` 보존) ③ `MacOSFreeTypeEngine` `kFbSaeotSymbols`·GDI `ExtTextOutW`/타이틀바/미리보기 | `dwrite_hook.cpp`, `hook_state.h`, `gdi_hook.cpp`, `macos_freetype_engine.h/.cpp`, `TrayBackend.cpp` |
| **활성화 연동 생명주기 & 완전 원복** | 새옷 활성 시에만 등록, 일시 중지/긴급 복구/종료/제거(`RestoreNativeWindowsSettings`/`restore-native.ps1`) 시 레지스트리(`Fonts`/`FontLink\SystemLink`)·GDI 리소스·DirectWrite 폴백 즉시 원복 | `saeot_safety.cpp`, `service/main.cpp`, `scripts/restore-native.ps1` |

### 56.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 스위트 (`saeot_tests.exe`)** | **x64 82/82 PASS · x86 82/82 PASS** (101개 코드포인트 FreeType 16px/48px 검수, `MapCharacters`/`IDWriteFontFallback1`/`IDWriteTextLayout` ON/OFF, 기본 아이콘 폰트 보존) |

---

## 57. v1.6.3 애플 로고(`U+F8FF` ``) 렌더링 근본 해결 — 읽기 전용 SFNT 심볼 보강 미러 · `CreateFontFace` 훅 · FontCache ACL (`2026-12-17`)

### 57.1 원인 분석
- **PUA(`U+F8FF` ``) 크로스-폰트 폴백 차단**: Chromium/Edge/Electron CIG 및 DirectWrite 기본 폴백이 `U+E000–F8FF` PUA에서 자동 폴백하지 않아 ``가 두부(`□`)로 표시됨.
- **`FontCache` 권한·세션 등록 누락**: `saeot_symbols.ttf` 및 상위 폴더에 `LOCAL SERVICE`(`S-1-5-19`)·`Everyone`(`S-1-1-0`) 읽기 권한 부재, 관리자 활성화 시 `HKCU\...\Fonts` 삭제로 현재 세션 `FontCache` 즉시 인덱싱 실패.

### 57.2 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **`FontCache`·샌드박스 ACL & 이중 등록** | `GrantAppContainerReadExecuteAcl()`에 `S-1-5-19`·`S-1-1-0` 권한 추가(상위 폴더 포함), `ActivateSaeotSymbolsFont()` `HKLM`+`HKCU` 이중 등록·트레이 초기화 세션 동기화 | `saeot_safety.cpp`, `saeot_symbols_font.cpp`, `TrayBackend.cpp` |
| **읽기 전용 SFNT 심볼 보강 미러 (`AugmentTrueTypeBufferWithSaeotSymbols`)** | 원본 무수정, `ebdt_cache`/`unhint_cache` 미러에 누락 심볼만 UPEM 정규화 추가(`BuildCmapFormat4Compact()`로 28K+ CJK `malgun.ttf` 64KB 한도 준수, `cmap` 14 UVS·`vmtx`/`vhea` 보존, 아이콘/이모지/가변/심볼 폰트 제외). `U+E711`/`U+F0035` 추가 | `saeot_symbols_font.h/.cpp`, `saeot_config.cpp`, `service/main.cpp` |
| **DirectWrite `CreateFontFace` & Chromium 미러 리다이렉트** | `IDWriteFont::CreateFontFace`, `IDWriteFontFaceReference::CreateFontFace`/`CreateFontFaceWithSimulations` 훅으로 즉시 표시·원복, Chromium `IDWriteLocalFontFileLoader` `EnsureSymbolAugmentedFontCopy()` 전달 | `src/hook/dwrite_hook.cpp` |
| **자동화 테스트** | `Test 11` `segoeui.ttf`+`malgun.ttf`(28K+ CJK) 교차 검증, `IDWriteFont::CreateFontFace` ON(`gid!=0`)/OFF(`gid==0`), `U+E711`/`U+F0035`·아이콘 보호 | `tests/saeot_tests.cpp` |

### 57.3 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 스위트 (`saeot_tests.exe`)** | **x64 83/83 PASS · x86 83/83 PASS** (`segoeui`/`malgun` OTS·FreeType·DirectWrite 교차 검증) |
| **CIG Chrome 시각 실증** | `"Segoe UI", "Malgun Gothic", sans-serif`·`"Jetendard", "Segoe UI", sans-serif`에서 CSS `"Saeot Symbols"` 없이 ``(U+F8FF/U+F302/U+F179/U+E711/U+F0035), `⌘⌥⌃⇧⎋`, `ⒶⒷⓍⓎ🏠📷`, `🐧` 정상 출력(Firefox Lv.9 콘텐츠 샌드박스는 Win32k Lockdown 준수, UI/주소창·CSS·비-PUA 폴백 지원) |

---

## 58. v1.6.4 업데이트 페이지 `지금 업그레이드` 버튼 미표시(`WrapPanel` 레이아웃 무효화 버그) 해결 및 상태 전환 보강 (`2026-12-17`)

### 58.1 원인 분석
- **`WrapPanel` `Collapsed` 자식 `Measure()` 생략**: `WrapPanel::MeasureOverride()`가 `Visibility::Collapsed`인 `BtnUpgradeNow`의 `child.Measure()`를 생략해 `IsMeasureDirty`가 `true`로 잔류. 비동기 조회 완료로 `Collapsed → Visible` 전환 시 WinUI 3 `CUIElement::InvalidateMeasure()`가 부모로 전파하지 않고 조기 반환해 버튼이 `(∞, ∞)`로 사라짐.

### 58.2 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **`WrapPanel::MeasureOverride` 수정** | 모든 자식에 `child.Measure(childConstraint)` 선호출 후 `Collapsed` 분기(`IsMeasureDirty` 체인 유지, 전 `WrapPanel` 일괄 적용) | `src/ui/WrapPanel.cpp` |
| **업데이트 페이지 액션 바 & 상태 복구** | ① `UpdActionWrap`·가시성 전환 시 `InvalidateMeasure()`/`InvalidateArrange()` ② 다운로드 실패 시 `지금 업그레이드` 유지(2초 쿨다운 재시도) ③ 설치기 취소·종료 시 `Launching→Available` 자동 복구 ④ 비캐시 직행 중복 요청 방지·외부 채널 변경 동기화 | `MainWindow.xaml`, `MainWindow.xaml.cpp` |

### 58.3 검증 결과

| 항목 | 결과 |
|---|---|
| **비캐시 `Checking→Available` UIA 실증** | 수정 전 `BtnUpgradeNow Rect=(∞,∞,-∞x-∞)` → 수정 후 `Rect=(1509,692,201x52) Off=False En=True` |
| **Release 빌드 & 전체 스위트 (`saeot_tests.exe`)** | **x64 83/83 PASS · x86 83/83 PASS** |

---

## 59. v1.6.5 전 환경 플랫폼 기호 일관 렌더링 근본 해결 — OpenType 가변 폰트(`gvar`/`HVAR`) · `.ttc` 컬렉션 · HKCU 섀도우 미러 · FontCache 동기 플러시 (`2026-12-17`)

### 59.1 원인 분석
- **클린 Windows 11 PC 환경의 4대 구조 공백** (`v1.6.2`~`v1.6.3`에서 개발 PC의 Nerd Font와 달리 클린 PC에서 두부 `□` 발생):
  1. **가변 폰트(`SegUIVar`/`CascadiaMono`/`CascadiaCode`) 및 `.ttc`(`gulim`/`YuGothR`/`meiryo`/`msyh`/`cambria`) 미보강**: 기존 단일 정적 `.ttf`만 지원.
  2. **언훅 샌드박스(Firefox Lv.9 / CIG Chromium·Edge) 공백**: 훅 리다이렉트만 존재해 언훅 프로세스는 원본 `C:\Windows\Fonts\*`만 읽음.
  3. **커스텀 `IDWriteFontFallbackBuilder`·GDI `DrawTextW`/Uniscribe 누락**: `Segoe UI Symbol` 구형 단색 키보드 출력 잔류.
  4. **`FontCache` 교차 프로세스 동기 플러시 & 비관리자 ACL 미비**: `checkForUpdates=FALSE` 섹션 미갱신 및 `%ProgramData%\saeot\sym_fonts` 쓰기 실패.

### 59.2 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **전 포맷 SFNT 보강 (`TTF` + 가변 `gvar`/`HVAR` + `.ttc`)** | `RebuildGvarForAppendedGlyphs()`(32-bit 오프셋 업그레이드+0-델타 패딩), `RebuildHvarForAppendedGlyphs()`(암시적 1:1·명시적 `DeltaSetIndexMap`), `AugmentTrueTypeCollectionWithSaeotSymbols()`(공유 `glyf`/`loca` 중복 제거) 구현 → `SegUIVar`/`Cascadia*`/CJK `.ttc` 축·글리프 100% 보존 보강 | `saeot_symbols_font.h/.cpp`, `saeot_config.cpp` |
| **`%ProgramData%\saeot\sym_fonts\` HKCU 섀도우 미러 & CJK 감지** | 원본 무수정, Win11 핵심 48종 + `HKLM\...\Fonts` CJK/웹 폰트(`Gulim/Batang/Dotum`, `Noto Serif KR`, `NanumGothic`, `Pretendard` 등) 미러를 `HKCU\...\Fonts`에 `(saeot)` 라벨 등록(`ResolveOriginalPathForSymbolMirror()` 역추적으로 `unhint_cache`/`ebdt_cache` 호환) | `saeot_symbols_font.cpp`, `dwrite_hook.cpp` |
| **`FontCache` 동기 플러시 & 전원/재부팅 보존** | `AddFontResourceW`/`RemoveFontResourceW` win32k 펄스 + `\saeot\sym_fonts\` 교차 프로세스 검증으로 ON/OFF 즉시 반영. `SERVICE_CONTROL_SHUTDOWN`·`WM_QUERYENDSESSION`/`WM_ENDSESSION` 시 활성 상태 유지(명시적 중지/제거 시 완전 원복). `EnsureSaeotDataDirectoryAcls()` `(OI)(CI)` 상속 ACL·`restore-native.ps1` `.NET RegistryKey.DeleteValue` | `saeot_safety.h/.cpp`, `saeot_symbols_font.cpp`, `service/main.cpp`, `TrayBackend.h/.cpp`, `setup_core.cpp`, `scripts/restore-native.ps1` |
| **커스텀 폴백 · `.ttc` 대체 · GDI `DrawTextW` 키보드 업그레이드** | `IDWriteFontFallbackBuilder::CreateFontFallback` 훅, `CreateSymbolAugmentedReplacementFace()` `.ttc` 인덱스 지원, `Segoe UI Symbol`/`Yu Gothic`/`MS Gothic`/`Cambria Math` 구형 키보드 → `Saeot Symbols` 자동 업그레이드(`LookupSaeotKeyboardCodepointForGlyph`) | `dwrite_hook.cpp`, `gdi_hook.cpp`, `macos_freetype_engine.h/.cpp` |

### 59.3 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 스위트 (`saeot_tests.exe`)** | **x64 86/86 PASS (3회 연속) · x86 86/86 PASS** — Static TTF + Variable(`SegUIVar`/`CascadiaMono`) + `.ttc`(`gulim`/`YuGothR`/`cambria`) + `IDWriteFontFallbackBuilder` + 언훅 `FontCache` ON & `--check-fontcache-clean` OFF |
| **멀티 브라우저 · 네이티브 · OFF 원복 실증** | **Chrome 159 (CIG)** 16/16 · **Edge 159 (CIG)** 16/16 · **언훅 Firefox 162 (Lv.9)** 전 스택 · **GDI `ExtTextOutW`/`DrawTextW` + DirectWrite + WinUI 3 `DWriteCore.dll`** 정상 · **OFF 즉시 원복**(Firefox hexbox 복귀, `HKCU` 0개, 외부 `checkForUpdates=FALSE` `withF8FF=0`, `C:\Windows\Fonts` 무수정) |

---

## 60. v1.6.6 WPF(`RaiDrive`) 글꼴 처리 충돌 및 `NVIDIA App` / GPU 오버레이 호환성 근본 해결 (`2026-12-17`)

### 60.1 원인 분석
1. **WPF(`RaiDrive`) 첫 텍스트 렌더링 직후 종료 (4중 원인)**:
   - **`HKLM\...\Fonts`·`FontLink\SystemLink` 절대 경로 오염**: `v1.6.2`~`v1.6.5`가 `HKLM` 17개 항목에 절대 경로(`C:\ProgramData\saeot\fonts\saeot_symbols.ttf`) 기록 → 순정 상대 파일명만 허용하는 WPF(`PresentationCore`/`MS.Internal.FontCache`)가 `ArgumentException`으로 종료.
   - **WPF `IDWriteFontFace` 무단 교체(`TagFontCreateFontFace`)**: `IDWriteFont::CreateFontFace` 반환값을 `DWRITE_FACTORY_TYPE_SHARED` `sym_fonts\` 페이스로 치환해 WPF `FontUri`/`GlyphCount` 불변식 및 `ISOLATED` 번들 폰트(`MahApps.Metro` 등) 훼손.
   - **WPF + WebView2 호스트 오분류**: `EmbeddedBrowserWebView.dll`이 CIG Chromium 판별에 포함되어 WPF 내부에서 `IDWriteLocalFontFileLoader` 리다이렉트 실행(실제 WebView2 프로세스는 `msedgewebview2.exe`).
   - **SFNT 검증·`Zone.Identifier` 보강**: Format 4 `cmap` 누락 가능성, `glyf` 4바이트 정렬·`hhea` `minLSB`/`minRSB`/`xMaxExtent` 미갱신, DirectWrite 사전 검증·`:Zone.Identifier` ADS 정리 부재.
2. **`NVIDIA App` / GPU 오버레이 충돌**: 구형 `nvdisplay.container.exe`/`atieclxx.exe`만 제외되어 CEF+DXGI/Vulkan 오버레이(`NVIDIA App`/`Overlay`/`Share`/`Web Helper`/`nvcontainer`/`nvcplui`/`Broadcast`, `AMD Adrenalin`, `Intel Arc Control`, `RTSS`/`MSI Afterburner`)에 훅 주입 충돌.

### 60.2 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **`HKLM` 순정 보존 & 자동 치유** | `ActivateSaeotSymbolsFont()` `HKLM\...\Fonts`·`FontLink\SystemLink` 절대 경로 제거 및 `v1.6.2`~`v1.6.5` 잔여 정리, `HKCU\...\Fonts` 일원화·구 `(saeot)` 정리 | `src/common/saeot_symbols_font.h/.cpp` |
| **WPF 감지 & WebView2 분리** | `IsCurrentProcessWpfRuntime()`(`wpfgfx_*`/`PresentationNative_*`/`DirectWriteForwarder.dll`) + `LdrRegisterDllNotification` 연동, `EmbeddedBrowserWebView.dll` Chromium 판별 제외, WPF에서 `IDWriteLocalFontFileLoader`·`TrySubstituteSymbolAugmentedFontFace` 우회, 비-WPF 페이스 대체도 `\windows\fonts\`·`\microsoft\windows\fonts\` 한정 | `saeot_process_probe.h/.cpp`, `dwrite_hook.cpp`, `dllmain.cpp` |
| **SFNT 강화 · DirectWrite 검증 게이트 · `Zone.Identifier` 제거** | `ValidateSfntBufferWithDirectWrite()`(`ISOLATED`+`IDWriteInMemoryFontFileLoader` 전 페이스 `Analyze`/`CreateFontFace`/`GetGlyphCount>0`) 저장 전 게이트, 캐시 솔트 v3, `glyf` 4바이트 패딩, `hhea` 갱신, Format 4 필수화, 서드파티 아이콘 팩(`FontAwesome`/`MaterialDesign`/`FluentIcons`/`MahApps`/`Nerd`) 제외, `:Zone.Identifier` 제거, `OrigForTarget`·`glyphIndices` 널 가드 | `saeot_symbols_font.cpp`, `saeot_config.cpp`, `dwrite_hook.cpp` |
| **`NVIDIA App` / GPU 오버레이 원천 차단** | `IsGpuOverlayProcessName()`(38종)·`IsGpuOverlayProtectedImagePath()`(14종) 추가 → `IsMandatoryExcludedProcess`·`injector`(단일/BFS/전체/`IsDescendantOfGpuOverlayProcess`)·`process_hook`·`dllmain` 일괄 차단 | `saeot_config.h/.cpp`, `injector.cpp`, `process_hook.cpp`, `dllmain.cpp` |

### 60.3 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 스위트 (`saeot_tests.exe`)** | **x64 89/89 PASS · x86 89/89 PASS** (GPU 오버레이 제외, `ValidateSfntBufferWithDirectWrite`, 아이콘 필터, `HKLM` 순정 유지, `HKCU` ON/OFF) |
| **WPF (`.NET 4.8`/`.NET 8.0` + `pack://` + `EmbeddedBrowserWebView.dll`) 실증** | `GlyphTypeface.FontUri` 무변조(`C:/WINDOWS/FONTS/...`), `EXIT=0`, `saeot_errors.jsonl` 0건 |

---

## 61. v1.7.0 전 Windows 11 시스템 UI 타 OS 전용 기호 완전 지원 및 `RaiDrive`/`NVIDIA App`/GPU 오버레이 활성 렌더링(Safe Font-Only Mode) (`2026-12-18`)

### 61.1 원인 분석
1. **불특정 Win11 시스템 UI 타 OS 기호(``·`⌘⌥⌃⇧`·닌텐도·리눅스 펭귄) 누락 (5중 원인)**:
   - **Win32 GDI / Uniscribe `ScriptShape` `.notdef`(GID=0) 손실**: `ScriptShape`/`ScriptShapeOpenType` 단계에서 103개 기호가 즉시 `GID=0` 변환, `Segoe UI Symbol`(`seguisym.ttf`)이 88개(애플 키보드 28 + 닌텐도 PUA 60)와 겹쳐 Metro 아이콘 출력.
   - **WinUI 3 / `DWriteCore.dll` 커스텀 폴백 비가상 디스패치**: `IDWriteFontFallbackBuilder::CreateFontFallback()` 결과물이 `MapCharacters` vtable을 우회해 75개 PUA가 네모 박스로 잔류.
   - **가변 폰트(`SegUIVar`/`Bahnschrift`/`Cascadia*`) 치환 누락**: `HasVariations() == TRUE` 우회로 기실행 셸 프로세스에서 기호 누락.
   - **`kCoreShadowSpecs` 누락**: `micross.ttf`, `bahnschrift.ttf`, `SansSerifCollection.ttf`, `SitkaVF`, `Segoe UI` 전 웨이트 미포함으로 언훅 시스템 UI(`SystemSettings`, `Taskmgr`, Store 앱)에서 75개 PUA 누락.
   - **모노크롬 폴백 누락**: `Segoe UI Emoji`(비-`FE0F`)·`Malgun Gothic` 화살표/키보드(`↖↘⌨⏏`) 미업그레이드.
2. **`RaiDrive`·`NVIDIA App`·GPU 오버레이 활성 렌더링 안정화**: 충돌 원인은 폰트 렌더링이 아닌 (a) `--type=gpu-process`/`utility`/`crashpad-handler` 주입, (b) DXGI/Vulkan `d2d1.dll` 훅, (c) `CreateProcessW` APC 간섭, (d) 투명 오버레이(`WS_EX_LAYERED`/`WS_EX_TRANSPARENT`) 타이틀바 훅, (e) 비-CIG CEF(`libcef.dll`) 경로 리다이렉트·샌드박스 win32k/GDI 프로브.

### 61.2 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **Safe Font-Only Mode (GPU/오버레이/CEF/WPF 활성 렌더링)** | `NVIDIA App`/`Overlay`/`Share`/`Web Helper`/`Broadcast`/`nvcplui`/`AMD Adrenalin`/`Intel Arc Control`/`RTSS`/`MSI Afterburner` 제외 해제, 텍스트 없는 순수 드라이버 데몬(`IsHeadlessGpuDriverDaemonName`)만 제외. `IsCurrentProcessSafeFontOnlyUi()`(`libcef.dll`, `nvspcap*`, `rtsshooks*`, `gameoverlayrenderer*`)에서 **GDI+DirectWrite+GDI+ 100% 활성**, D2D/`CreateProcess`/Titlebar 훅만 생략. `IsNonRenderingChromiumSubprocessCommandLine`/`Pid`로 `--type=gpu-process`/`utility`/`crashpad-handler`만 제외, `IsCurrentProcessChromiumBrowserForEbdtRedirect()` CIG(`chrome.dll`/`msedge.dll`) 한정, `titlebar_hook` `WS_EX_LAYERED`/`WS_EX_TRANSPARENT` 제외 | `saeot_config.h/.cpp`, `saeot_process_probe.h/.cpp`, `injector.cpp`, `process_hook.cpp`, `dllmain.cpp`, `d2d_gdiplus_hook.cpp`, `titlebar_hook.cpp` |
| **GDI / Uniscribe 센티널 파이프라인** | `ScriptShape`/`ScriptShapeOpenType`/`ScriptPlace`/`ScriptPlaceOpenType`/`ScriptFreeCache` 후킹: 103개 기호·`Segoe UI Symbol` 폴백(88개)을 센티널(`0xFD00..0xFDFD`, 꼬리 `0xFDFE`)로 전달 → `ScriptPlace*` `Saeot Symbols` 폭/`pABC` 계산 → `ScriptTextOut`/`ExtTextOutW` 벡터 렌더링(OFF 시 `0` 정화). `LookupSaeotSymbolCodepointForGlyph()` 추가 | `gdi_hook.cpp`, `macos_freetype_engine.h/.cpp` |
| **`DWriteCore`/WinUI 3 3단계 폴백 체이닝 & 가변 폰트 치환** | `TagFallbackBuilderCreate`에서 `[28 키보드 → Saeot Symbols] → [원본 커스텀 폴백(Fluent Icons 보존)] → [75 PUA → Saeot Symbols]` 3단계 체이닝 + `DWriteCore.dll` `ISOLATED` 프로브. `CreateSymbolAugmentedReplacementFace()`·`IDWriteFontResource::CreateFontFace`(슬롯 13) 훅으로 `SegUIVar`/`Bahnschrift`/`CascadiaMono` `wght`/`opsz` 보존 치환 | `src/hook/dwrite_hook.cpp` |
| **시스템 UI 섀도우 확장 (`kCoreShadowSpecs`)** | `Segoe UI` 전 웨이트, `SansSerifCollection.ttf`, `micross.ttf`, `Bahnschrift`, `SitkaVF`, `Lucida Console`/`Sans Unicode`, `Cascadia*Italic`, `Consolas` 전 웨이트, CJK Light/ExtB 등 90여 종 `HKCU` 안전 섀도우(`ValidateSfntBufferWithDirectWrite` 검증, `HKLM` 순정 유지) | `src/common/saeot_symbols_font.cpp` |

### 61.3 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 스위트 (`saeot_tests.exe`)** | **x64 92/92 PASS · x86 92/92 PASS** (Safe Font-Only Mode, `--type=gpu-process`/`utility`/`crashpad` 필터, `wght=700` 축 보존, 3단계 폴백 체이닝, Uniscribe 0 TOFU/OFF 정화, `HKCU` `FontCache` ON/OFF) |
| **시스템 UI 103기호 전수 감사 (`sysui_symbol_audit.exe`)** | `DWrite`(훅/언훅)·`DWriteCore`(훅/언훅, 기본/커스텀 폴백)·GDI/Uniscribe 16개 시스템 UI 폰트 × 103기호 **TOFU 0개(100%)** |
| **WPF(`RaiDrive`) · WebView2 재검증** | `.NET 4.8`/`.NET 8.0`/`pack://`+`EmbeddedBrowserWebView.dll` `CONTENT_RENDERED_OK`, `EXIT=0`, `HKCU` 잔여 0 |

---

## 62. v1.7.1 임의 설치 폰트·Google 가변 폰트·Qt/사전캐시·래스터 폰트 전면 타 OS 전용 기호 지원 및 바이너리 아이콘 팩 호환성 방패 (`2026-12-18`)

### 62.1 배경 및 원인 분석
`C:\Windows\Fonts` 179개 `.ttf`/`.ttc` 감사 결과 5대 사각지대 확인:
1. **Google/fonttools 가변 폰트(`NotoSansKR-VF`/`Inter VF`/`Roboto VF`/`Pretendard VF`) `HVAR` 거부**: `advanceWidthMappingOffset == 0`에서 `rowBytes > 0` `ItemVariationData` 거부 및 `lsbMappingOffset`/`rsbMappingOffset` 미지원.
2. **사용자 설치 폰트(`HKCU\...\Fonts`) 및 비핵심 `HKLM` 폰트 누락**: `Intel One Mono`, `Comic Sans MS`, `Impact`, `Nirmala UI`, `Gadugi`, `Palatino Linotype`, `Noto Sans/Serif KR`, `%LOCALAPPDATA%\Microsoft\Windows\Fonts` 미포함.
3. **이름 없는 아이콘/바코드/악보/Nerd 폰트 바이너리 보호 필요**: 파일명 필터만으로 비정형 아이콘 팩 충돌 방어 불가.
4. **Qt GDI `GetGlyphOutlineW`·사전 예열 `ScriptShape(hdc==NULL)`·`Raster Fonts`·`Lucida Sans Unicode` 누락**: 센티널(`0xFD00..0xFDFE`) 미지원, `hdc==NULL` 조기 반환, `Raster Fonts` 우선순위 역전.
5. **구버전 `sym_fonts\` 고아 캐시 누적**: v1/v2 솔트 파일 미정리.

### 62.2 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **Google/fonttools `HVAR` 완전 지원** | `RebuildHvarForAppendedGlyphs()` Branch A(`awOff==0`, `rowBytes>0`) 제로 델타 행 확장/끝단 재배치(`itemVariationDataOffsets[0]` 갱신), `lsbMappingOffset`/`rsbMappingOffset` 0-델타 클램핑, `ValidateSfntBufferWithDirectWrite()` 검증 | `src/common/saeot_symbols_font.cpp` |
| **바이너리 `cmap` 아이콘 팩 방패** | (1) ASCII/주요 문자 20자 미만 이름 없는 아이콘/바코드/악보 폰트 거부, (2) `U+E000..F8FF` 500+개 & Saeot PUA 40+개 충돌 대형 Nerd/아이콘 팩 거부. 파일명 차단(`barcode`/`qrcode`/`powerline`/`braille`/`bravura`/`petaluma`/`mscore`/`symbola`/`glyphicons`/`webicon`) 추가 | `src/common/saeot_symbols_font.cpp` |
| **3단계 `HKCU` 섀도우 & 고아 캐시 정리** | **Tier 1(Win11 핵심 90여 종) → Tier 2(`HKCU\...\Fonts` 전체, 원본 보존) → Tier 3(`HKLM\...\Fonts` 적격 폰트, 최대 300개/40MB)**. `PruneStaleSymbolMirrors()`로 60초+ 고아 `*_sym_*.ttf/ttc`·`.tmp.*` 자동 정리(`C:\Windows\Fonts`·`HKLM` 무수정) | `src/common/saeot_symbols_font.cpp` |
| **GDI `GetGlyphOutlineW` · `ScriptShape(NULL)` · 래스터 · 폴백** | `RenderGdiGlyphOutline_Impl` 센티널·BMP 심볼·`gmCellIncX`·OFF `0` 정화, `PatchScriptShapeForSaeotSymbols_Impl` `hdc==NULL` 확정 `.notdef` 치환, `Raster Fonts` `preferSaeotSymbol` 우선, `Lucida Sans Unicode` 업그레이드, `TagFallbackMapChars0/1` `Segoe UI Symbol` 폴백 업그레이드(명시 기본 폰트 보존) | `gdi_hook.cpp`, `dwrite_hook.cpp` |

### 62.3 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 스위트 (`saeot_tests.exe`)** | **x64 96/96 PASS · x86 96/96 PASS** (`NotoSansKR-VF` `HVAR`, 바이너리 아이콘 가드, `GetGlyphOutlineW`, `ScriptShape(NULL)`, `HKCU` 섀도우 보존) |
| **179개 시스템 폰트 감사 (`audit_all_fonts.exe`)** | **적격 171/171(100.0%) 성공 (`augFail=0`, `dwFail=0`, 1.12초)**, `sym_fonts\` 897.6MB(338개) → 459.5MB(172개) 경량화 |
| **언훅 13개 폰트 · 시스템 UI · WPF 검증** | 비핵심 13개 폰트 언훅 DirectWrite **103/103(TOFU 0)**, `sysui_symbol_audit.exe` 0 TOFU, 172개 섀도우 활성 시 WPF `.NET 4.8`/`.NET 8.0`/Pack-URI+WebView2 `EXIT=0` |

---

## 63. v1.7.2 Firefox `@font-face` 웹폰트(`meeco.kr` `Pretendard, sans-serif` 등) Apple 로고·PUA 기호 미출력 해결 및 `SharedFontList` `cmap` 오염 수정 (`2026-12-18`)

### 63.1 원인 분석
Firefox `https://meeco.kr`(본문·`.in_global_search`) ``(`U+F8FF`)·`🐧`(`U+F17C`) `[F8FF]` TOFU 2중 원인(Gecko `gfxTextRun.cpp`/`gfxDWriteFontList.cpp`/`SharedFontList.cpp` 분석):
1. **`SharedFontList` `cmap` 오염 (`dwrite_hook.cpp`)**: 메인 프로세스가 `SharedFontList` 생성 시 `TrySubstituteSymbolAugmentedFontFace*`가 원본 `malgun.ttf`(`mIndex=2`)를 `malgun_sym`으로 치환해 `mIndex=2` `mCharacterMap`에 `U+F8FF=true`가 기록됨 → 언훅 탭이 `mIndex=3` 대신 원본 `mIndex=2`(`GID=0`)를 열어 TOFU.
2. **Gecko W3C CSS Fonts Lv.4 제네릭 패밀리 PUA 차단 (`gfxTextRun.cpp:3419`·`gfxPlatformFontList.cpp:885`)**: `'Pretendard', sans-serif`처럼 원격 `@font-face` 뒤 제네릭 패밀리만 있으면 `SkipFontFallbackForChar(PUA)`로 섀도우를 의도적 스킵.

### 63.2 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **Firefox `SharedFontList` `cmap` 오염 방지** | `IsCurrentProcessGeckoBrowser()`(`mozglue`/`xul`, `firefox`/`waterfox`/`librewolf`/`floorp`/`zen`/`thunderbird`) 공개 및 `TrySubstituteSymbolAugmentedFontFace`/`3`/`5`에서 제외 → `mIndex=2` 정직한 `cmap` 유지·`mIndex=3` 자연 진행 | `saeot_process_probe.h/.cpp`, `dwrite_hook.cpp` |
| **비파괴 Gecko `@font-face` PUA 브리지 (`userContent.css` + `user.js`)** | 활성 Gecko 프로필(`prefs.js`) `chrome/userContent.css`·`user.js`에 `SAEOT-SYMBOLS-BEGIN..END` 마커로 PUA 75종(`local('Saeot Symbols')`, `font-weight: 100 900`, `normal`/`italic`) 원자적 동기화·완전 제거. 로컬 설치 패밀리 자동 제외, 웹폰트 자체 글리프(`Pretendard` `U+E0E0`)·아이콘 보존 | `src/common/saeot_symbols_font.h/.cpp` |
| **자동화 테스트** | Gecko PUA 브리지(기존 CSS/`user.js` 보존·로컬 제외·멱등성·빈 파일 정리) 및 Mixed-DPI 커서 독립 대기 보강 | `tests/saeot_tests.cpp` |

### 63.3 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 스위트 (`saeot_tests.exe`)** | **x64 96/96 PASS · x86 96/96 PASS** |
| **Firefox 162 `meeco.kr` `.in_global_search` 실증** | 수정 전 `Apple [F8FF] Mac ⌘ Linux [F17C]` → 수정 후 **`Apple  Mac ⌘ Linux 🐧`** (`Pretendard`·`XEIcon` 100% 보존) |

---

## 64. v1.7.3 크로미움 계열 브라우저 주소표시줄(Omnibox) · 탭 제목 · Views UI 타 OS PUA 기호(``·닌텐도·리눅스 펭귄) 렌더링 해결 (`2026-12-18`)

### 64.1 원인 분석
Chrome 159·Edge 159 Omnibox·탭 제목·북마크 바 등 Views UI에서 PUA 기호가 `◆?`(`U+FFFD`)로 깨지는 원인(`ui/gfx/render_text.cc` 분석):
- **`RenderText::ReplaceControlCharacter()` Windows PUA 치환**: HarfBuzz/Skia/DirectWrite 이전에 Windows 빌드(`#if BUILDFLAG(IS_WIN)`)는 Xbox PUA 13개(`0xF093..F096`, `0xF108..F10E`, `0xEECA`, `0xEDE3`)만 예외로 두고 나머지 `u_charType(cp) == U_PRIVATE_USE_CHAR(17)` 전부를 `0xFFFD`로 치환.
- **Skia `IDWriteFontSet1::CreateFontFace`(슬롯 24) 경로**: `IDWriteFontSet4::GetMatchingFonts()`→`IDWriteFontSet1::CreateFontFace()`에 심볼 증강 페이스 치환 미연결.

### 64.2 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **Chromium `ReplaceControlCharacter` 호출지점 훅 (`chromium_pua_hook`)** | 비샌드박스 코어 모듈(`chrome`/`msedge`/`vivaldi`/`opera_browser`/`whale`/`brave`/`chromium.dll`) 내 단일 `call u_charType`만 구조적 스캔(`matchCount==1`) + 11개 상수 SEH 자가검증 후 W^X(`PAGE_EXECUTE_READ`) 트램펄린 패치. `< 0xE000` 2명령어 패스트패스, `>= 0xE000` 중 Saeot PUA 75종만 `U_OTHER_SYMBOL(27)` 반환(비-Saeot PUA·제어문자 순정 위임). `HKCU\Software\saeot\ChromiumRvaCache` 캐시(`<0.1ms`), 최초 1MB 순차 파일 스캔 백그라운드 워커, OFF 즉시 복귀·언로드 시 원본 4B `rel32` 복원 | `chromium_pua_hook.h/.cpp`, `dllmain.cpp`, `saeot_process_probe.cpp`, `setup_core.cpp`, `CMakeLists.txt` |
| **`IDWriteFontSet1::CreateFontFace` 후킹** | `HookFactoryVTableOnce` 슬롯 24 추가(WPF/Gecko/샌드박스 제외 유지) | `src/hook/dwrite_hook.cpp` |
| **회귀 테스트** | 구조적 스캐너(유일/중복/손상)·패치/패스트패스/슬로우패스/ON·OFF/바이트 언패치 복원 | `tests/saeot_tests.cpp` |

### 64.3 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 스위트 (`saeot_tests.exe`)** | **x64 98/98 PASS · x86 98/98 PASS** |
| **Chrome 159 & Edge 159 Omnibox · 탭 제목 실증** | Chrome(63ms 스캔→캐시)·Edge(40ms) 모두 탭(`Apple  Mac ⌘ Nin Ⓐ Tux 🐧`)·Omnibox(`Apple  Mac ⌘⌥⌃⇧ Nin ⒶⒷⓍⓎ Tux 🐧 🐧 NonSaeot:◆?`) 정상 출력 + 비-Saeot `U+E999` 순정 `◆?` 유지 |
| **WPF(`RaiDrive`) 재검증** | `.NET 4.8`/`.NET 8.0` WPF `FontUri` 순정 유지·`EXIT=0` |

---

## 65. v1.7.4 Windows 11 ARM64 실행 오류(`KakaoTalk` x64 Prism · `AIXHost` ACG · `GameInputRawInputProxy` · `MixedRealityPairingHelper`) 근본 해결 및 ARM64 훅 엔진 W^X 하드닝 (`2026-12-18`)

### 65.1 원인 분석
ARM64 `saeot_errors.jsonl` 7건(4개 프로세스)의 4대 구조 원인:
1. **`kakaotalk.exe` (`IsWow64Process2` 64-on-64 오판)**: ARM64에서 x64 Prism/ARM64EC에도 `procMachine = IMAGE_FILE_MACHINE_UNKNOWN(0)`을 반환해 `saeot_hookarm64.dll` 주입 시도 → `LoadLibraryW == NULL` · 5회 재시도.
2. **`AIXHost.exe` (`MH_ERROR_MEMORY_ALLOC`, status 9 — ACG 미감지)**: `ProcessDynamicCodePolicy::ProhibitDynamicCode = 1`이 동적 실행 페이지를 `ERROR_DYNAMIC_CODE_BLOCKED`로 차단하나 기존 감지 누락, `arm64_hook.cpp`의 `PAGE_EXECUTE_READWRITE` 할당.
3. **`GameInputRawInputProxy.exe`·`MixedRealityPairingHelper.exe`**: 무가시창/무폰트 헤드리스 브로커가 `kFontModShellUi`·`postMods == kFontModNone` 오판으로 5회 재시도; 설치 폴더 자체 LPAC ACL 및 `MitigationOptIn` 검사 누락.
4. **ARM64 훅 엔진(`arm64_hook.cpp`) 하드닝**: W^X 전환, 4B `B`/12B `ADRP+LDR+BR` 스텁 추적, 프롤로그 내부 분기 재매핑, `LDRSW`/SIMD 재배치, 형제 스레드 일시 정지(`CONTEXT::Pc` 보정) 필요.

### 65.2 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **정확한 런타임 머신 판별 & 교차 아키텍처 전략** | `GetProcessInformation(ProcessMachineTypeInfo)` 우선 + `IsWow64Process2`/PE 폴백 기반 `QueryProcessRuntimeMachine()`·`ClassifyTargetHookStrategy()`: ARM64(`0xAA64`)·x86(`0x014C`)·x64 Prism/ARM64EC(`0x8664`) 정확 구분, 에뮬레이션 프로세스는 `Info`(`inject_skipped_cross_arch`) 정착(`Avalon.Graphics` 유지). `process_hook`·`diagnose` 동일 적용 | `saeot_process_probe.h/.cpp`, `injector.cpp`, `process_hook.cpp`, `cli/main.cpp` |
| **커널 ACG & `MitigationOptIn` 감지** | `HasDynamicCodeProhibition()`·`DynamicCodeProhibited` 추가, `HasCodeIntegrityGuard()`에 `sig.MitigationOptIn` 포함 → `saeot_svc`/`dllmain`/`dwrite_hook` 3단계 무오류 우회, `diagnose`에 `ACG (Avalon)` 표시 | `saeot_process_probe.h/.cpp`, `dllmain.cpp`, `dwrite_hook.cpp`, `cli/main.cpp` |
| **LPAC 디렉터리 ACL & 헤드리스 프록시 정제** | 설치 디렉터리+DLL `S-1-15-2-1`/`S-1-15-2-2` RX ACL, 비가시 `kFontModShellUi` 제거, `gameinputrawinputproxy`/`gameinputredistservice`/`gameinputsvc`/`mixedrealitypairinghelper.exe` 제외, `LoadLibraryW == NULL` LPAC/무폰트 `Info` 정착·`FormatProcessMitigationDiagSummary()` 메타데이터 | `injector.cpp`, `service/main.cpp`, `setup_core.cpp`, `saeot_config.cpp`, `saeot_process_probe.cpp` |
| **ARM64 훅 엔진 W^X 보강 (`arm64_reloc.h`·`arm64_hook.cpp`)** | 크로스플랫폼 테스트 가능 `arm64_reloc.h`(`ADRP`/`ADR`/`B`/`BL`/`CBZ`/`B.cond`/`B.AL`/`TBZ`/`LDR`/`LDRSW`/`LDR SIMD S·D·Q`/`PRFM`, 2패스 내부 분기 재매핑, 4B/12B 스텁 추적), W^X 트램펄린(`PAGE_READWRITE`→`PAGE_EXECUTE_READ`, 영구 RWX 0), 무할당 스레드 정지 + `CONTEXT::Pc` 보정 | `arm64_reloc.h`, `arm64_hook.cpp`, `CMakeLists.txt` |

### 65.3 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 스위트 (`saeot_tests.exe`)** | **x64 103/103 PASS · x86 103/103 PASS** (`[Test 12]` 교차 아키텍처 매트릭스, 실제 OS 커널 ACG 자식 프로세스, 헤드리스 필터, 디렉터리+DLL DACL, AArch64 재배치) |
| **GitHub Actions 3아키텍처(`x64`/`x86`/`arm64`) `-StrictArch`** | 3아키텍처 100% 성공·7개 릴리즈 아티팩트 배포 |

---

## 66. v1.7.5 P4V·P4Merge·Qt 5/6 앱 타 OS 전용 기호(Apple 로고·Apple 키보드·Nintendo·Linux Tux) 완전 지원 (`2026-12-18`)

### 66.1 원인 분석
Qt 5/6(P4V·P4Merge 등 96 DPI/100% GDI·DirectWrite 혼용) 기호 미출력·`Segoe UI Symbol`(`🗑 × < >`) 왜곡 원인:
1. **Qt GDI(`QWindowsFontEngine`) `GetFontData` 직접 SFNT 파싱**: `Qt6Gui`/`Qt5Gui`가 GDI `GetFontData()`로 순정 `C:\Windows\Fonts\*.ttf` 테이블(`cmap`/`maxp`/`hhea`/`hmtx`/`head`/`loca`/`glyf`)을 읽어 내장 HarfBuzz 셰이핑 → 기본 폰트 `cmap`에 Saeot 기호 0개.
2. **`IDWriteGdiInterop::CreateFontFaceFromHdc`(슬롯 6) 미후킹**: `QWindowsFontEngineDirectWrite`의 `HDC`→`IDWriteFontFace` 경로가 순정 페이스 반환.
3. **추가 GID 메트릭 API 미대응**: `origGlyphCount <= gid < augGlyphCount` 조회 시 `GetCharWidthI`·`GetCharABCWidthsI`·`GetGlyphOutlineW`가 `GDI_ERROR` 반환.

### 66.2 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **`IDWriteGdiInterop::CreateFontFaceFromHdc` 후킹** | 슬롯 6 `TblGdiInteropCreateFaceFromHdc` 설치(`HookFontFaceVTableIfNew`+`TrySubstituteSymbolAugmentedFontFace`), `CreateFontFromLOGFONT` 1회 프로빙, 대칭 해제 | `src/hook/dwrite_hook.cpp` |
| **GDI 인메모리 SFNT 보강 (`GetFontData` ↔ `ResolveGdiFont` 공유)** | 원본/`HKLM` 무수정(WPF/Gecko/샌드박스/아이콘/심볼/래스터 제외), TTF/Variable/TTC(54바이트 `'head'`+`'name'` 매칭) 16개/48 MB LRU 캐시로 동일 GID 공유 | `src/hook/gdi_hook.cpp` |
| **GDI 메트릭·윤곽·OFF 정화** | `GetCharWidthI`·`GetCharABCWidthsI`·`GetGlyphIndicesW` 후킹, `RenderGdiGlyphOutline_Impl` 추가 GID FreeType `gmBlackBox`/`gmptGlyphOrigin`/`gmCellIncX` 산출, 단일 알파 마스크 모노크롬 업그레이드, OFF 시 추가 GID→`0` 정화 | `src/hook/gdi_hook.cpp` |
| **회귀 테스트 (`[Test 11]`)** | `CreateFontFaceFromHdc` ON/OFF, `GetFontData` TTF/TTC/아이콘 보호, Qt GDI 전 파이프라인 + OFF 정화 3종 | `tests/saeot_tests.cpp` |

### 66.3 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 스위트 (`saeot_tests.exe`)** | **x64 106/106 PASS · x86 106/106 PASS** |
| **Perforce `p4merge.exe` (Qt 6.8.6) 실증** | `fontengine=gdi`/`directwrite`/96 DPI(`QT_ENABLE_HIGHDPI_SCALING=0`) 모두 Apple 로고 5종·키보드 18종·Nintendo(`🗑 × < >` 제거)·Linux Tux 4종·한글 출력 및 오류 0건 |
| **WPF(`RaiDrive`) 재검증** | `.NET 4.8` WPF `PresentationFramework` `EXIT=0` |

---

## 67. v1.8.0-beta.1 시스템 전역 폰트 교체(Font Substitution) 기능 추가 — WinUI 3 `'폰트 교체'` 탭 · CLI · GDI/DirectWrite/GDI+ 훅 (`2026-12-19`)

### 67.1 기능 요약
`feature/font-substitution` 브랜치에서 비파괴 런타임 **폰트 교체(Font Substitution)** 구현 후 `develop` 병합·`beta` 배포:
1. **공통 스타일 대표 폰트 (`Sans-serif`·`Serif`·`Fixed-width`)**: 시스템 전반 일치 폰트군 자동 적용(미지정/미설치 시 시스템 기본), 항목별 실시간 미리보기 및 독립 체크박스 제어.
2. **특정 폰트 대체 규칙 리스트 뷰 (N:1 · 인라인 자동완성 칩 UX)**:
   - `+ 규칙 추가`로 **다수 원본 폰트군 → 단일 대상 폰트** 매핑.
   - `+` 버튼 → `AutoSuggestBox` 한/영 부분 일치 제안·미설치 직접 입력(`Enter`/포커스 이탈 확정, `Esc` 취소), 칩 클릭/`Enter` 재편집, `×`/`Delete` 제거.
   - 원본 2개+ 시 `[0]`, `[1]` 인덱스 및 세로 미리보기, 미설치 폰트 안내, 최하단 고정 바(활성 체크박스·`저장 및 적용`).
3. **비파괴 런타임 훅 & CLI**:
   - `C:\Windows\Fonts`/레지스트리 무수정, UTF-8 `%ProgramData%\saeot\font_sub.ini`/`%LOCALAPPDATA%\saeot\font_sub.ini` + `generation` 핫 리로드로 **GDI**(`CreateFontW/A`, `CreateFontIndirectW/A/ExW`), **DirectWrite**(`FindFamilyName`, `CreateTextFormat`, `FontSet::GetMatchingFonts`(slot 11), `FontSet1::GetMatchingFonts`(slot 13), `CreateFontFromLOGFONT`), **GDI+**(`GdipCreateFontFamilyFromName`) 치환.
   - 아이콘/이모지/심볼(`Segoe UI Emoji`, `Segoe MDL2 Assets`, `Marlett`, `Saeot Symbols`), WPF, `saeot_tray.exe` 자동 우회.
   - CLI: `saeot_cli fontsub [status|on|off|common|add|edit|add-source|remove-source|set-target|remove|clear|installed]`.

### 67.2 핵심 변경 파일

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **공통 엔진 & UTF-8 영속화** | `FontSubstitutionSettings`/`Rule`, 원자적 듀얼 `font_sub.ini` I/O(ACL), 설치 카탈로그·한영 별칭 검색, 아이콘 보호, 공통 스타일 분류기, 리졸버 | `saeot_font_sub.h/.cpp`, `CMakeLists.txt` |
| **GDI·DirectWrite·GDI+ 훅** | HFONT 치환(ANSI→Unicode 승격), DirectWrite 전 경로 후킹·대칭 언훅, GDI+ 후킹, 핫 리로드 익스포트 | `gdi_hook.cpp`, `dwrite_hook.cpp`, `d2d_gdiplus_hook.cpp`, `dllmain.cpp`, `hook_state.h/.cpp` |
| **WinUI 3 `'폰트 교체'` 탭** | `NavItemFontSub`/`PageFontSub`, `TrayBackend` 저장·`WM_FONTCHANGE`, `--page=fontsub` | `MainWindow.xaml*`, `TrayBackend.h/.cpp`, `App.xaml.h/.cpp`, `winmain.cpp`, `pch.h` |
| **CLI & KO/EN** | `saeot_cli fontsub` 전 서브커맨드·`status` 요약, KO/EN i18n | `cli/main.cpp`, `saeot_i18n.cpp`, `lang/*.lang` |
| **테스트 (`[Test 13]`)** | INI 왕복, 카탈로그/보호막, 우선순위/기본값 보장, 실제 `saeot_hook64/32.dll` GDI+DirectWrite 치환·복귀 | `tests/saeot_tests.cpp` |

### 67.3 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 스위트 (`saeot_tests.exe`)** | **x64 112/112 PASS · x86 112/112 PASS** (`[Test 13]` 6개 통합 시나리오) |
| **WinUI 3 시각 · CLI · WPF 검증** | `--standalone-preview --page=fontsub` UI 캡처 확인, `saeot_cli fontsub` 왕복, `.NET 4.8` WPF `WPF_COMPAT_OK=1` |

---

## 68. v1.8.0-beta.2 `'폰트 교체'` 전체 시스템 폰트 드롭다운 · 각 폰트 서체 직접 미리보기 및 OEM 래스터 폰트 보호 (`2026-12-19`)

### 68.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **빈 입력 시 전체 시스템 폰트 표시** | `SearchInstalledSystemFonts(query, 0)` 무제한 지원, 공통 스타일(3종)·규칙 인라인 입력창 빈 입력 시 등록 폰트 전체 드롭다운(`MaxSuggestionListHeight=320`) 제시 | `saeot_font_sub.cpp`, `MainWindow.xaml*` |
| **항목별 자체 서체 렌더링** | `FontSuggestionItem`(`IStringable`, 지연 `FontFamily` 캐시) + `{x:Bind}` `DataTemplate`(`FontSuggestionItemTemplate`) 가상화 렌더링, 170+개 목록 스크롤 중 조기 커밋 방지(`IsSuggestionListOpen()`) | `FontSuggestionItem.idl/.h/.cpp`, `SaeotWinUI.vcxproj`, `App.xaml.h`, `MainWindow.xaml*` |
| **`OEM_CHARSET` 래스터 보호 & 테스트 격리** | `Fixed-width` 활성 시에도 `Terminal`/`Fixedsys`(`OEM_CHARSET`) 치환 차단, `[Test 6]`/`[Test 11]` 호스트 `font_sub.ini` 격리, `[Test 13]` 빈 쿼리·`OEM_CHARSET` 회귀 | `gdi_hook.cpp`, `saeot_font_sub.cpp`, `tests/saeot_tests.cpp` |

### 68.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 스위트 (`saeot_tests.exe`)** | **x64 112/112 PASS · x86 112/112 PASS** (호스트 `Fixed-width=Cascadia Code` 활성 포함) |
| **WinUI 3 드롭다운 실화면 검증** | 빈 입력창 클릭 시 173종 전체 폰트 자체 서체 렌더링·스크롤 확인 |

---

## 69. v1.8.0-beta.3 시스템 폰트 설치 프로그레스 창(`dllhost.exe` 선별 COM Surrogate) 지원 (`2026-12-19`)

### 69.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **선별 COM Surrogate(`dllhost.exe`) 분류** | `dllhost.exe`를 일괄 제외에서 분리, `IsComSurrogateProcessName()`·`QueryProcessCommandLineW()`·`IsInteractiveUiComSurrogateCommandLine()`·`HasVisibleTopLevelWindowForPid()` 도입 → 폰트 설치(`{642ef9d6-48a5-476b-919a-a507cfd02c0f}`·`{50d69d24-961d-4828-9d1c-5f4717f226d1}`), 관리자 파일 작업(`{3ad05575-8857-4850-9277-11b85bdb8e09}`), 보안/속성/사진 뷰어 등 가시 UI만 허용(헤드리스 `HEADLESS` 유지) | `saeot_config.h/.cpp`, `saeot_process_probe.h/.cpp`, `cli/main.cpp` |
| **첫 페인트 전 즉시 주입 & 형제 격리** | `#32770`·`OperationStatusWindow` `EVENT_OBJECT_CREATE` 시 즉시 주입, 형제 `dllhost.exe` 팬아웃 차단·500ms 스윕 무백오프, `NotifyOwnProcessWindowFontRefresh` `RDW_ERASE` 추가 | `service/main.cpp`, `injector.cpp`, `process_hook.cpp`, `dllmain.cpp` |
| **`fontext.dll` `#1004` 회귀 & 문서화** | `[Test 1]` COM Surrogate 분류, `[Test 6]` `fontext.dll` `#1004`(*"Installing Fonts"*) 본문·타이틀바 검증, `docs/04-safety-and-recovery.md` 갱신 | `tests/saeot_tests.cpp`, `docs/04-safety-and-recovery.md` |

### 69.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 스위트 (`saeot_tests.exe`)** | **x64 113/113 PASS · x86 113/113 PASS** (`fontext.dll` `#1004`, SEH 0건) |
| **헤드리스 `dllhost.exe` 무간섭** | `saeot_cli diagnose dllhost` 백그라운드 4개 `HEADLESS`/`0 hooked` |

---

## 70. v1.8.0 정식 릴리스 — 앱 재시작/재부팅 안내 · 폰트 교체 등록/미등록 색상 표시 · 타이틀바 토글 배치 및 `master` 안정 승격 (`2026-12-20`)

### 70.1 핵심 변경 요약
`v1.8.0-beta.1~beta.3` 검증 기능(전역 폰트 교체·전체 폰트 드롭다운·`dllhost.exe` 선별 지원·수동 제거 가이드) + 아래 WinUI 3 UX 개선을 반영해 `master` 정식 릴리스(`v1.8.0`) 승격:

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **재시작·재부팅 필요 안내** | 렌더링·폰트 교체 탭 인포 배너 및 저장 트레이 알림에 앱 재시작/재부팅 필요 안내 명시(`KO`/`EN`) | `MainWindow.xaml*`, `saeot_i18n.cpp`, `lang/*.lang`, `tests/saeot_tests.cpp` |
| **폰트 등록(초록)/미등록(붉은색) 구분** | 공통 스타일·대체 규칙 칩·미리보기 행에 설치 여부 실시간 반영: 등록 **`Emerald`**, 미등록 **`Red`**, 빈 값 중립 | `MainWindow.xaml`, `MainWindow.xaml.h/.cpp` |
| **`새옷 끄기` 타이틀바 배치** | `BtnToggleActive`를 `TitleStatusPill`(`● 동작 중`) 우측 이동, `ExtendsContentIntoTitleBar(true)` + `SetDragRectangles`(`HTCLIENT`/`HTCAPTION` 분리), `TabIndex="99"` 초기 포커스 링 제거, 하단 `설정 저장 및 적용` Accent 승격 | `pch.h`, `MainWindow.xaml*` |
| **정식 `v1.8.0` 승격** | 안정 채널 `1.8.0`(`release`) 승격 및 문서·`docs-site/` 버전 갱신 | `saeot_shared.h`, `SaeotWinUI.vcxproj`, `scripts/build.ps1`, `README*.md`, `docs/05*`, `docs-site/*` |

### 70.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 스위트 (`saeot_tests.exe`)** | **x64 113/113 PASS · x86 113/113 PASS** |
| **타이틀바 `WM_NCHITTEST` & 실화면 검증** | `DPI=144`: 좌(`40..320dp`)·우(`520..760dp`) `HTCAPTION(2)`, `BtnToggleActive`(`360..480dp`) `HTCLIENT(1)` |

---

## 71. v1.8.1 릴리스/베타 채널 전환 업그레이드 정책 강화 · 라이트 모드 배너/캡션 보정 · 공식 `.io` 페이지 WinUI 3 스크린샷 전면 최신화 (`2026-12-20`)

### 71.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **릴리스/베타 채널 전환 업데이터** | `ParseGitHubReleasesJson` 개선: **Release 채널**은 베타 설치 중에도 최신 정식 전환(`isChannelSwitch=true`), **Beta 채널**은 통합 최고 SemVer 선정. `per_page=100`, `update_cache.ini` `IsChannelSwitch` 저장 | `saeot_updater.h/.cpp`, `MainWindow.xaml.cpp`, `TrayBackend.cpp`, `cli/main.cpp`, `saeot_i18n.cpp`, `lang/*.lang` |
| **WinUI 3 라이트 모드 동기화 수정** | 초기화 직후 `onThemeChanged` 지연 덮어쓰기 경합 제거(`Backend().uiDarkMode` 실시간 참조 + `ApplyTheme` 강제) | `App.xaml.cpp`, `MainWindow.xaml*` |
| **`.io` WinUI 3 스크린샷 최신화** | v1.8.1 WinUI 3 8종(`렌더링`/`폰트 교체` × KO/EN × 라이트/다크) 교체, `features.html` 4방향 탭·테마 자동 연동·`index.html` 2×2 쇼케이스 | `docs-site/assets/*.png`, `docs-site/*.html`, `app.js`, `styles.css` |

### 71.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 스위트 (`saeot_tests.exe`)** | **x64 113/113 PASS · x86 113/113 PASS** (`[Test 9]` 채널 전환·`IsChannelSwitch`, `[Test 10]` i18n) |
| **`.io` 스크린샷 & i18n 정합성** | 8종 캡처 검수 및 `docs-site/app.js` KO/EN 100% 일치 |

---

## 72. v1.8.2 언인스톨러 잔여물 완전 제거 · 사용자 설정 삭제 선택/질문 생략 파라미터 · Windows 10 (1809+/22H2) 공식 호환성 수정 (`2026-12-20`)

### 72.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **언인스톨러 잔여물 0% 정리** | ① 종료 직전 `CWD=%TEMP%` 분리 워커(`SchedulePostExitUninstallCleanup`)로 `saeot_setup.exe`·빈 설치 폴더 삭제 + 잠긴 파일 `MOVEFILE_DELAY_UNTIL_REBOOT` 등록 ② `CleanupSaeotUserDataDirectories()`로 `%ProgramData%\saeot`/`%LOCALAPPDATA%\saeot`/`%TEMP%\saeot-upgrade` 정리 ③ `HKCU\Software\Classes\AppUserModelId\saeot.Desktop`·`WOW6432Node`·시작 메뉴 삭제 | `setup_core.h/.cpp`, `setup/main.cpp`, `cli/main.cpp`, `CMakeLists.txt` |
| **설정 삭제 선택 & 질문 생략 파라미터** | 대화형 제거(`PanelUninstallConfirm`·`saeot_cli uninstall`) 설정·로그 삭제 선택(기본 삭제, 해제 시 `.ini` 보존). `/DELETE-SETTINGS`(`--delete-settings`/`/PURGE`)·`/KEEP-SETTINGS`(`--keep-settings`/`/KEEP-DATA`) 전달 시 질문 생략(`uninstall.ps1` `-DeleteSettings`/`-KeepSettings`) | `setup_core.h/.cpp`, `setup/main.cpp`, `SetupWindow.xaml*`, `cli/main.cpp`, `saeot_i18n.cpp`, `scripts/uninstall.ps1` |
| **Windows 10 (1809+/22H2) 호환성** | ① `WindowsTargetPlatformMinVersion` `10.0.17763.0` 하향 ② `IsCustomizationSupported()==false` 시 네이티브 Win10 타이틀바 폴백 ③ `titlebar_hook` `RtlGetVersion` `IsWindows11OrNewer()` 가드(Snap Bar·`DWMWA_WINDOW_CORNER_PREFERENCE` 보호) ④ `setup-build-env.ps1` Build 17763+ 완화 | `SaeotWinUI.vcxproj`, `MainWindow.xaml.cpp`, `SetupWindow.xaml*`, `titlebar_hook.cpp`, `scripts/setup-build-env.ps1` |
| **문서 · 수동 제거 가이드 · `.io` 갱신** | 언인스톨러 없는 100% 수동 완전 제거 가이드·신규 플래그·Win10/11 지원 반영 | `README*.md`, `FAQ.md`, `docs/04*`, `docs/05*`, `docs-site/*` |

### 72.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 스위트 (`saeot_tests.exe`)** | **x64 116/116 PASS · x86 116/116 PASS** (`[Test 10]` 질문 생략·`CleanupSaeotUserDataDirectories`) |
| **`.io` I18N · 스크립트 구문** | KO/EN 100% 일치·PowerShell 구문 오류 0건 |

---

## 73. v1.9.0 윈도우 UI 시스템 폰트 교체 · 2탭 폰트 교체 UI · 3단계 우선순위 엔진 및 실시간 컴포넌트 미리보기 (`2026-12-20`)

### 73.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **3단계 우선순위 엔진 & 충돌 분석기** | **1순위 특정 폰트군 > 2순위 윈도우 UI 시스템 > 3순위 공통 스타일** 체계화(2·3순위 지정 폰트가 1순위 원본이면 연쇄 재지정). `AnalyzeFontSubstitutionPriorities()` 충돌/조정 사유 산출 및 `[WindowsUI]` UTF-8 INI 저장 | `src/common/saeot_font_sub.h/.cpp` |
| **Windows UI 7개 공식 컴포넌트 훅** | `SystemUi`/`Caption`/`SmallCaption`/`Menu`/`Message`/`Status`/`Icon` 대상 `SystemParametersInfoW/A/ForDpi`(`SPI_GETNONCLIENTMETRICS`, `SPI_GETICONTITLELOGFONT`), `uxtheme!GetThemeSysFont`(`TMT_CAPTIONFONT`~`TMT_ICONTITLEFONT`, 지연 로드 포함), 타이틀바 오버레이 커스텀 캡션 폰트 로더 연동 | `gdi_hook.h/.cpp`, `dllmain.cpp`, `titlebar_hook.cpp` |
| **WinUI 3 2탭 UI & 실시간 미리보기** | `윈도우 UI 시스템 폰트 교체`·`그밖의 폰트 교체` 분리, 3단계 우선순위 배너, 7종 컴포넌트 실시간 미리보기, 호박색 조정 사유 박스·등록(초록)/미등록(붉은색) 표시 | `MainWindow.xaml*`, `App.xaml.h/.cpp`, `winmain.cpp`, `TrayBackend.cpp` |
| **CLI · KO/EN · `.io` 갱신** | `saeot_cli fontsub winui on\|off`·`<system\|caption\|smcaption\|menu\|message\|status\|icon> <폰트\|clear>`, `TrFmt` 포맷 순서 테스트, `.io` 스크린샷 4종 | `cli/main.cpp`, `saeot_i18n.cpp`, `lang/*.lang`, `tests/saeot_tests.cpp`, `docs-site/*` |

### 73.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 스위트 (`saeot_tests.exe`)** | **x64 120/120 PASS · x86 120/120 PASS** (`TrFmt`, `[WindowsUI]` INI, 3단계 연쇄, 라이브 `SystemParametersInfoW`/`GetThemeSysFont`) |
| **WinUI 3 시각 검증** | 라이트/다크 × KO/EN 9종 캡처 검수(잘림 0건) |

---

## 74. v1.9.1 레거시 Windows UI 폰트 대체 완전 지원 · 가역적 OS 시스템 폰트 동기화 · 리부트 필수 시 저장·적용 안내 (`2026-12-20`)

### 74.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **로케일별 OS 기본 UI 폰트 인식 & 이중 치환 차단** | 한국어/CJK/레거시 기본 폰트(`맑은 고딕`/`굴림`/`MS Shell Dlg`/`MS Shell Dlg 2`/`Tahoma`/`MS Sans Serif`/`Yu Gothic UI`/`Microsoft YaHei UI`) 인식, `AreSameFontFamilyByAlias()` 루프 방지, 전 `CreateFont*`/`GetStockObject`/`GdipCreateFont*` `ReentrancyGuard` 적용 | `saeot_font_sub.h/.cpp`, `gdi_hook.cpp`, `d2d_gdiplus_hook.cpp`, `titlebar_hook.cpp` |
| **레거시 Win32/UxTheme/GDI+ 훅 확장** | `uxtheme!GetThemeFont`(`TMT_GLYPHFONT` 제외), `GetStockObject`(`DEFAULT_GUI_FONT`/`ANSI_VAR_FONT`/`SYSTEM_FONT`/`ANSI_FIXED_FONT`/`SYSTEM_FIXED_FONT`, `OEM_FIXED_FONT` 제외), `CreateFontIndirectExA`, `GdipCreateFontFromLogfontW/A` 후킹 | `gdi_hook.cpp`, `d2d_gdiplus_hook.cpp` |
| **가역적 `WindowMetrics` & `FontSubstitutes` 동기화** | `NativeRegistryGuard` 유니코드(`\uXXXX`) 원본 백업, `Local\SaeotConfigSyncEvent`로 관리자 `saeot_svc` 즉시 동기화(UAC 0회, `HKLM\Fonts` 무수정), 비활성/종료/제거/`restore-native.ps1` 100% 원복 | `saeot_safety.h/.cpp`, `service/main.cpp`, `scripts/restore-native.ps1` |
| **리부트 필수 판별 및 명시 안내** | `FontSubstitutes`/`WindowMetrics` 변경 시에만 `rebootRequired=true`, `SystemTimeOfDayInformation` 64비트 부팅 ID로 세션 추적(재부팅 후 자동 해제), `ContentDialog`·지속 경고 배너(`BannerFontSubReboot`)·상태 줄·트레이 `NIIF_WARNING`·CLI 경고 | `MainWindow.xaml*`, `TrayBackend.h/.cpp`, `cli/main.cpp`, `saeot_i18n.cpp`, `lang/*.lang` |

### 74.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 스위트 (`saeot_tests.exe`)** | **x64 122/122 PASS · x86 122/122 PASS** (라이브 `GetStockObject`/`GetThemeFont`/`CreateFontIndirectExA`, `FontSubstitutes` 한글 백업/복원·리부트 판별) |
| **시각 & 스크립트 검증** | `--demo-reboot` KO/EN 라이트/다크 검수, `restore-native.ps1` AST 오류 0건 |

---

## 75. v1.9.2 레거시 타이틀바 드래그 중 폰트 풀림 해결 · 폰트 교체 우선순위 3탭 분리 · 광학 미세 조정 기본 잠금 (`2026-12-20`)

### 75.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **타이틀바 드래그 중 폰트 풀림·떨림 해결** | `EnsureCustomCaptionFontFace()`/`GetNativeCaptionFontMetrics()` `ReentrancyGuard`·Variable Font `wght` 반영, `Pure-Move` 고속 경로, `ComputeCaptionTextRect` 좌우 대칭 보정·`capBtnRc` 재고정, 스냅바/언맥시마이즈 가드·워치독, `DefDlgProcA` 후킹, `UninstallTitlebarHooks()` `UnregisterClassW`, `WindowMetrics` NUL 정규화 | `titlebar_hook.h/.cpp`, `hook_state.cpp`, `dllmain.cpp`, `saeot_safety.cpp` |
| **`폰트 교체` 우선순위 3탭 분리** | **1순위 `폰트군 별 대체 규칙`**(에메랄드) › **2순위 `윈도우 UI 시스템 폰트 교체`**(블루) › **3순위 `공통 스타일 대표 폰트 교체`**(앰버) 독립 탭 분리 및 안내·CLI 표기 통일 | `MainWindow.xaml*`, `App.xaml.h`, `winmain.cpp`, `saeot_i18n.cpp`, `lang/*.lang` |
| **`광학 미세 조정` 기본 잠금 & 자동 재잠금** | 4개 슬라이더 기본 비활성(`IsEnabled=false`, `Opacity=0.60`, `OnSliderValueChanged` 이중 방어) + `편집`/`잠금` 토글(`BtnTuningEdit`), 창 닫기(`Closing`)/열기(`ShowAndNavigate()`) 자동 재잠금, 안내 배너(`BorderTuningLockNotice`) | `MainWindow.xaml*`, `saeot_i18n.cpp`, `lang/*.lang`, `tests/saeot_tests.cpp` |

### 75.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 스위트 (`saeot_tests.exe`)** | **x64 124/124 PASS · x86 124/124 PASS** (`UnregisterClassW` 3회 연속, 드래그 0px 드리프트) |
| **WinUI 3 시각 검증** | 3개 우선순위 탭(`rules`/`winui`/`common`) 및 광학 잠금/편집 캡처 검수 |

---

## 76. v1.9.3 `conhost`/DirectWrite 한글·이모지 입력 크래시(`0xc0000409`) 해결 · 드래그 중 타이틀바 크기/DPI 불일치 해결 · HWiNFO 등 배경 창 Z-순서 침투 해결 (`2026-12-20`)

### 76.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **`conhost`/DirectWrite `0xc0000409` (`FAST_FAIL_FATAL_APP_EXIT`) 수정** | 덤프 10종(`conhost` 5건, `ApplicationFrameHost`, `EpicGamesLauncher`, `RiotClientCrashHandler`, `GeminiAppLauncher`) 분석: `noexcept` `HasActiveRuntimeFontSubstitution` 내 `g_runtimeMutex` 보유 중 `CompileSettings()`→`EnsureCatalogLoadedLocked()`→`DWriteCreateFactory`/`GetSystemFontCollection`/`SystemParametersInfoW` 훅 재진입으로 동일 스레드 `std::mutex` `resource_deadlock_would_occur` → `std::terminate()` → `__fastfail(7)` 발생. I/O·카탈로그·컴파일을 락 밖 분리, TLS 재진입 가드(`t_runtimeCompileDepth`, `t_catalogBuildDepth`), `noexcept` `try/catch(...)`, 훅 선행 가드 적용 | `saeot_font_sub.cpp`, `dwrite_hook.cpp`, `gdi_hook.cpp`, `titlebar_hook.cpp` |
| **타이틀바 드래그 폰트 크기·네이티브 깜빡임 수정** | Win11 24H2/26100+ 투명 `XamlExplorerHostIslandWindow`(3768×540) 오탐 유발 `IsWin11TopSnapBarWindowExpanded` 제거·커서 기하 판정 교체, `ScopedOverlayDpiContext`로 DPI-Unaware/System-Aware 오버레이도 `PER_MONITOR_AWARE_V2` 물리 DPI(`shcore.dll` 동적 로드) 렌더링, `WM_WINDOWPOSCHANGING` 앵커 보간·`WM_DPICHANGED` 유지·양수 `lfHeight` 보정·우측 3dp 정렬 | `src/hook/titlebar_hook.cpp` |
| **배경/소유 창(HWiNFO64 등) 오버레이 Z-순서 침투 수정** | `HWND_TOP` 끌어올림(`ShowWindow`/`HWND_NOTOPMOST`) 제거 → `SyncOverlayZOrderImmediatelyAboveOwner()`로 `GetWindow(owner, GW_HWNDPREV)` 뒤 원자 배치(`SWP_SHOWWINDOW`+UIPI 폴백), 순수 Z-순서 `WM_WINDOWPOSCHANGED` 즉시 재정렬, 50ms 워치독 `IsOverlayZOrderAlignedWithOwner()` 상시 차단 | `src/hook/titlebar_hook.cpp` |

### 76.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 스위트 (`saeot_tests.exe`)** | **x64 127/127 PASS · x86 127/127 PASS** (콜드 재로드 무데드락, HWiNFO 2단 소유 Z-순서 가림, DPI-Unaware PMv2 물리 DPI) |
| **4K 150% (144 DPI) 라이브 실측** | UNAWARE·SYSTEM·PMV2 전 구간 `ovDpi=144, ovAw=2, vis=True, drift=(0,0)px`, 배경 가림 0px 누출 |

---

## 77. v1.10.0 다국어 누락 영역 보완 폰트 · 규칙별 시스템 기본 폴백 · 무한 순환 자동 경고/차단 · CLI 통합 `status` 리포트 (`2026-12-20`)

### 77.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **15개 유니코드 영역 `cmap` 분석기 & 전 계층 다국어 폴백** | 15개 문자 영역(`기본/확장 라틴`, `베트남어`, `그리스어`, `키릴`, `히브리어`, `아랍어`, `태국어`, `데바나가리`, `한글`, `일본어 가나`, `일본어 신자체·국자`, `중국어 간체`, `중국어 번체·정자`, `기호`) 실측 `cmap` 분석, 규칙별 `fallbackToSystemDefault`(기본 `true`)·`regionFallbacks` INI 저장, 3순위 비라틴 스크립트 보호, `IDWriteFontFallbackBuilder`+`FontFallbackTlsGuard`+GDI 256-슬롯 동적 센티널(`0xFE00..0xFEFF`) 구현 | `saeot_font_sub.h/.cpp`, `macos_freetype_engine.h/.cpp`, `dwrite_hook.cpp`, `gdi_hook.cpp`, `titlebar_hook.cpp` |
| **누락 영역 보완 폰트 UI (지원 폰트 필터)** | 각 규칙 하단 **`원본 폰트군에 없는 영역은 시스템 기본 폰트로 렌더링`** 체크박스(기본 ON) + 누락 영역 카드(대표 문자 `ÀÉÜÑßçøł`, `込働駅桜広読`, `这说为们国发` 등) + **해당 영역 지원 설치 폰트만 필터링**하는 보완 폰트 자동완성 | `MainWindow.xaml.h/.cpp`, `App.xaml.cpp`, `saeot_i18n.cpp`, `lang/*.lang` |
| **무한 순환 감지 · 경고 · 자동 차단** | `AnalyzeFontSubstitutionCycles()`(한/영 별칭 정규화 방향 그래프)로 자기 참조(`A→A`), 교차 순환(`A→B→A`/`A→B→C→A`), 진입 규칙(`X→A→B→A`), 보완 폰트 순환, 2·3순위 `TargetBlockedByCycle` 감지 → UI 붉은 배너·원인 박스·CLI 경고, `CompileSettings()`에서 순환 항목을 렌더링·레지스트리 동기화에서 완전 제외(비순환 `A→B→C`는 안전 평탄화) | `saeot_font_sub.h/.cpp`, `MainWindow.xaml.h/.cpp`, `App.xaml.h/.cpp`, `winmain.cpp`, `cli/main.cpp`, `saeot_i18n.cpp`, `lang/*.lang` |
| **CLI `saeot_cli status` 6섹션 통합 & `.io` 갱신** | ①엔진/서비스/권한/채널 ②렌더링/광학/`Avalon.Graphics`/리부트 ③EBDT/무힌팅/심볼 ④3단계 폰트 교체/순환/조정 ⑤프로세스/통계 ⑥로그 통합 리포트, `--brief`·`--font "<폰트명>"` 추가, `fontsub fallback`/`region`/`regions`, `.io` 8종 스크린샷(`v1.10.0`)·문서 갱신 | `cli/main.cpp`, `CMakeLists.txt`, `src/**/*.rc`, `README*.md`, `docs/*`, `docs-site/*` |

### 77.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 스위트 (`saeot_tests.exe`)** | **x64 136/136 PASS · x86 136/136 PASS** (`[Test 13]` Part 8 `cmap`/3종 폴백 + Part 9 전 순환 패턴·라이브 훅 차단) |
| **CLI & WinUI 3 시각 검증** | `status`/`--brief`/`--font "Noto Sans KR"` 및 `.io` 8종(`v1.10.0`) 육안 검수 |

---

## 78. v1.11.0 윈도우 UI 시스템 폰트 & 공통 스타일 대표 폰트 주요 문자 영역(C/J/K…) 누락 분석 · 보완 폰트 지정 · 시스템 UI 기본 폴백 (`2026-12-20`)

### 78.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **Tier 2(윈도우 UI 7개) & Tier 3(공통 스타일 3개) 주요 영역 분석 · 영속화 · 순환 차단** | `GetMajorFontUnicodeRegionsMask()`(기본/확장 라틴·한글·일본어 가나·일본어 신자체·중국어 간체·중국어 번체/한국 한자·기호) + `ComputeMajorMissingRegionsForFont()` 확장, `FontSlotFallbackPolicy`(`fallbackToSystemDefault=true`+`regionFallbacks`) `[WindowsUI]`/`[General]` 하위 호환 저장, `AnalyzeFontSubstitutionCycles()` Pass 4 2·3순위 순환 감지·차단 | `src/common/saeot_font_sub.h/.cpp` |
| **전 런타임 훅 2·3순위 정책 연동** | `fromCustomRule` 가드 해제·`slotTargetToPolicy`(1>2>3순위) 역방향 매핑 추가 → OS `SystemParametersInfoW`/`FontSubstitutes` 교체 후에도 DirectWrite(`CreateTextFormat`/`MapCharacters`/`IDWriteFontFallbackBuilder`), GDI(`CreateFont*`+Uniscribe 256-슬롯), 타이틀바(`ResolveRuntimeWinUiComponentFontWithPolicy`) 일관 적용 | `dwrite_hook.cpp`, `gdi_hook.cpp`, `titlebar_hook.cpp` |
| **WinUI 3 2·3순위 UI & CLI 확장** | 7종 UI/3종 공통 카드 하단 **`미지정·미지원 문자 영역은 시스템 UI 기본 폰트로 렌더링`**(기본 ON) + 주요 누락 영역 보완 칩·필터 자동완성, CLI `fontsub winui/common fallback/region`·`status` 출력 | `MainWindow.xaml*`, `App.xaml.cpp`, `cli/main.cpp`, `saeot_i18n.cpp`, `lang/*.lang` |
| **버전 업(`v1.11.0`) · 테스트 4종 · `.io` 갱신** | `1.11.0` 반영, `[Test 13]` Part 10 4종 추가, `.io` 8종 스크린샷(`v1.11.0`)·문서 갱신 | `CMakeLists.txt`, `src/**/*.rc`, `tests/saeot_tests.cpp`, `README*.md`, `docs/*`, `docs-site/*` |

### 78.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 스위트 (`saeot_tests.exe`)** | **x64 140/140 PASS · x86 140/140 PASS** (`[Test 13]` Part 10 4종) |
| **시각 & CLI 검증** | `--subtab=winui`/`common` 라이트/다크 × KO/EN 검수, `fontsub help`·`status --font "Segoe UI"` |

---

## 79. v1.11.1 폰트 교체 활성화 시 레거시 타이틀바·GDI/Uniscribe·DirectWrite 컬러 이모지 및 타 플랫폼 전용 심볼 렌더링 보장 (`2026-12-20`)

### 79.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **타이틀바(`RenderStringToPremulBGRA`)·미리보기(`RenderStringToBGRA`) 심볼·이모지 최우선 라우팅** | 교체 캡션 폰트 자체 `cmap` 가로채기 차단: `preferSaeotSymbol`(`!nextIsEmojiVS && IsSaeotSymbolCodepoint`) → `EnsureSaeotSymbolsFallbackFace()` 최우선, 컬러 이모지 `HasColorGlyph` 확인·`kSynthNone`, `IsEmojiCodepoint` UTS #51 `U+25FD..25FE`(`◽◾`) 추가, `LookupEmojiCodepointForGlyph` `Saeot Symbols` 제외(`⌨`/`⏏` 오분류 차단) | `macos_color_emoji.cpp`, `macos_freetype_engine.cpp` |
| **엔진 폴백 코어 컬러 이모지 상시 보호** | `ResolveSystemFallbackGlyph()`/`ResolvePolicyFallbackGlyph()`에서 `IsSaeotSymbolCodepoint` 직후 `IsEmojiCodepoint` → `EnsureSystemEmojiFace()` 최우선 연결(`SymbolsPunct`·`fallbackToSystemDefault=false` 시에도 컬러 이모지/심볼 보호) | `src/engine/macos_freetype_engine.cpp` |
| **타이틀바 세대 캐시 무효화 & 동일 패밀리 정책 조회** | `g_lastCaptionCacheGen` 기반 캐시 즉시 갱신, OS 기본 패밀리 동일 지정 시 `LookupRuntimeFontSubPolicyForBaseFamily()` 정책 전달 | `src/hook/titlebar_hook.cpp` |
| **GDI/Uniscribe & DirectWrite 보호** | `PatchScriptShapeForSaeotSymbols_Impl` 누락 이모지(`⌨️`/`⏏️`+`U+FE0F`) 선구출·`PatchScriptPlaceForSaeotSymbols_Impl`(`allowColor=true`, `kSynthNone`, `isIconFont` 보존). DirectWrite `BuildRuleChainedFallbackLocked()` **Stage 1B(`Segoe UI Emoji`)** 추가·`EvaluatePolicyForDWriteMapChars()` 이모지 구출 | `gdi_hook.cpp`, `dwrite_hook.cpp` |
| **버전 업(`v1.11.1`) · 테스트 4종 · 문서/IO** | `1.11.1` 반영, `[Test 13]` Part 11 4종(엔진/타이틀바/DirectWrite/GDI) 추가 | `CMakeLists.txt`, `src/**/*.rc`, `tests/saeot_tests.cpp`, `README*.md`, `docs/*`, `docs-site/*` |

### 79.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 스위트 (`saeot_tests.exe`)** | **x64 144/144 PASS · x86 144/144 PASS** (`[Test 13]` Part 11 4종) |
| **레거시 타이틀바 시각 검증** | 5종 조건에서 `🚀 😀 ✨ ❤️ ⚠️ ⌨️ ◽` 풀컬러 이모지·` ⌘⌥⌃⇧⌫⏎ ⒶⒷ 🐧` 4종 심볼 육안 확인 |

---

## 80. v1.11.2 폰트 교체 대상 폰트 입력란 `입력 취소` · `대체 폰트 지정 안함` 버튼 추가 및 편집 중단 시 연쇄 드롭다운·기존 값 유실 수정 (`2026-12-20`)

### 80.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **`입력 취소`·`대체 폰트 지정 안함` 버튼 추가 (3탭 전체)** | 전 대체 대상 입력란 우측 **`입력 취소`(`Cancel`)**(목록 접기·기존 값 유지)·**`대체 폰트 지정 안함`(`No Replacement`)**(비우기·시스템 기본 복귀) 배치, Compact Tier 0 줄바꿈 0% 잘림 | `MainWindow.xaml*`, `saeot_i18n.cpp`, `lang/*.lang` |
| **연쇄 드롭다운 근본 수정** | `GotFocus` 자동 열림 제거 → 명시 클릭(`PointerPressed`)·타이핑(`TextChanged(UserInput)`)·`Down`에서만 열림, `FontSubFocusSink` 중립 파킹·`AllowFocusOnInteraction(false)`·300ms 억제(`m_suppressFontAutoOpenUntilTick`)·`IsElementOrDescendantFocused()` | `MainWindow.xaml*` |
| **편집 중단 시 기존 값 보존** | `m_fontSubDraft` 확정을 `QuerySubmitted`·`대체 폰트 지정 안함`으로 단일화, `PreviewKeyDown` `Escape` 선가로채기, 이탈/전환 시 원복, 인라인 편집기 `Loaded` 시 전체 목록 오픈 | `src/ui/MainWindow.xaml.cpp` |
| **버전 업(`v1.11.2`) · 테스트 · 문서/IO** | `1.11.2` 반영, 신규 4종 i18n 키(`gui.fontsub.btn.cancel_edit*`, `no_replacement*`) 검증 | `CMakeLists.txt`, `src/**/*.rc`, `tests/saeot_tests.cpp`, `README*.md`, `docs/*`, `docs-site/*` |

### 80.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 스위트 (`saeot_tests.exe`)** | **x64 144/144 PASS · x86 144/144 PASS** |
| **WinUI 3 인터랙티브 시각 검증** | Common/Tab 1/WinUI 탭 원복·비우기·`Escape`·연쇄 드롭다운 0건·KO/EN × 라이트/다크 × 와이드/Tier 0 확인 |

---

## 81. v1.11.3 3단계 폰트 교체 누락 문자 영역의 대체 전 본래·시스템 기본 폰트 폴백 전면 수정 (`2026-12-20`)

### 81.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **3단계 원폰트 추적 & Win32 굵기 서브패밀리 매칭** | `RuntimeFontSubPolicy::originalRequestedFont`·`HasAnyOriginalSource()` 추가, 3티어 모두 백업 OS 원폰트+요청 폰트를 `originalInstalledSources` 선두 배치, `StripWeightStyleSuffixLower`로 `"Jetendard Medium"`/`"Cascadia Code SemiBold"` 매칭 보강 | `src/common/saeot_font_sub.h/.cpp` |
| **DirectWrite 게이트 제거 · `sysCol`/`SetFontFamilyName`/`SetFontFallback` 후킹 · 브라우저 2단계 루프 차단** | 기본값(`fallbackToSystemDefault==true`) 스킵 게이트 제거, `CreateTextFormat(..., sysCol, ...)`·`IDWriteTextLayout::SetFontFamilyName`(slot 31)·`IDWriteTextFormat1::SetFontFallback`(slot 34)·`IDWriteTextLayout2::SetFontFallback`(slot 78) 후킹, Stage 2C 원폰트 최우선 체이닝, `MapCharacters→FindFamilyName/GetMatchingFonts` 되돌림 방지 단기 TLS+크로스-스레드 바이패스 | `src/hook/dwrite_hook.cpp` |
| **GDI / Uniscribe / FreeType / 타이틀바 폴백 수정** | `RecordSubHfontPolicy` 2·3티어 게이트 제거, `GetStockObject(DEFAULT_GUI_FONT)`/`ExtTextOutW`/`GetGlyphOutlineW` `ResolvePolicyFallbackGlyph` 적용, `USP_E_SCRIPT_NOT_IN_FONT` `CreateFontIndirectW` 단기 바이패스, FreeType 원폰트 우선·ASCII(`<0x80`) 허용·`FindFamilyName` 우회·Win11 `Nirmala.ttc` 경로 수정 | `gdi_hook.cpp`, `macos_freetype_engine.cpp` |
| **`FontSubstitutes` 스크립트 보호** | `ComputeDesiredFontSubstitutesPlan`에서 지역 OS 키(`맑은 고딕`/`Malgun Gothic`)가 미지원 폰트(`Consolas`/`Georgia`)로 덮여 `FontLink`가 손상되는 현상 방지 | `src/common/saeot_safety.cpp` |
| **버전 업(`v1.11.3`) · 테스트 4종 · 문서/IO** | `1.11.3` 반영, `[Test 13]` Part 12 4종 + `FontSubstitutes` 한글 키 보호 테스트 | `CMakeLists.txt`, `src/**/*.rc`, `tests/saeot_tests.cpp`, `README*.md`, `docs/*`, `docs-site/*` |

### 81.2 검증 결과

| 항목 | 결과 |
|---|---|
| **Release 빌드 & 전체 스위트 (`saeot_tests.exe`)** | **x64 148/148 PASS · x86 148/148 PASS** (`[Test 13]` Part 12 4종·한글 키 보호) |
| **실환경 폰트 프로브** | `Jetendard`/`Cascadia Code`/`NanumSquare`/`Consolas`/`Arial` 3티어 DirectWrite·브라우저 2단계·GDI 누락 0건 |

---

## 82. v1.11.4 폰트 교체 활성 시 `conhost.exe` 타이틀바·탐색기/파일 대화상자 주소/검색창·Direct2D 컬러 이모지 및 타 OS 심볼 전면 수정 (`2026-12-21`)

### 82.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **`conhost.exe` `WS_EX_LAYERED` (`LWA_ALPHA`) 타이틀바 오버레이 지원** | `conhost.exe` 기본 `WS_EX_LAYERED`+`LWA_ALPHA=255`(`exStyle=0xC0110`) 및 win32k PID/TID 스푸핑으로 오버레이 미생성 해결. `IsUnsupportedLayeredWindow`로 `LWA_ALPHA` 표준 `WS_CAPTION`은 `SourceConstantAlpha`와 함께 지원, 퍼픽셀 `UpdateLayeredWindow`/`LWA_COLORKEY`/`WS_EX_TRANSPARENT`(GPU HUD·WPF `AllowsTransparency`·투명 CEF) 제외 유지. `IsWindowOwnedByCurrentThread`(`EnumThreadWindows`)·`IsOverlayZOrderAlignedWithOwner`·`ConsoleWindowClass` 크로스 스레드 동기화 | `src/hook/titlebar_hook.cpp` |
| **UxTheme `DrawThemeTextEx` (`DTT_COMPOSITED`/`DTT_CALLBACK`) · `DrawThemeText` 컬러 이모지 보존** | 탐색기/공용 파일 대화상자 주소줄(`ToolbarWindow32`)·검색창(`SearchEditBoxWrapperClass`→`explorerframe.dll` `DTT_COMPOSITED \| DTT_CALLBACK`) 흑백 뭉개짐 해결: `uxtheme.dll!DrawThemeTextEx`/`DrawThemeText` 동적 후킹(`GetProcAddress`, 정적 링크 0)으로 테마색·프리멀티플라이드 알파(`BeginBufferedPaint(AC_SRC_ALPHA)`) 보존 + 컬러 이모지·`Saeot Symbols`(` ⌘ ⌥ ⌃ ⇧ Ⓐ 🐧`) 원본 출력 | `src/hook/gdi_hook.cpp` |
| **Direct2D 자동 컬러 폰트 (`DrawText`/`DrawTextLayout`)** | `ID2D1RenderTarget`/`ID2D1DeviceContext` `DrawText`(slot 27)·`DrawTextLayout`(slot 28)에 `D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT` 자동 부여(`DXGI_FORMAT_A8_UNORM` 제외) | `src/hook/d2d_gdiplus_hook.cpp` |
| **불투명 XRGB(`alpha=0`) · LCD 프리멀티플라이드 외곽선 보정** | `BlendPremultipliedBGRAOverOpaque`로 `alpha=0` 밝은 배경 이모지 어두운 외곽선 제거, `isPremulArgbSurface` LCD 평균 커버리지 전환으로 `BeginBufferedPaint` 검은 외곽선 차단 | `macos_blending.h/.cpp`, `macos_freetype_engine.cpp`, `gdi_hook.cpp`, `dwrite_hook.cpp` |
| **버전 업(`v1.11.4`) · `[Test 14]` 7종 · 문서/IO** | `1.11.4` 반영, `[Test 14]` 7종(`BlendPremultipliedBGRAOverOpaque`, `LWA_ALPHA=255`·제외 검증, Dark/Light `BeginBufferedPaint`, `DTT_CALLBACK`, `DrawThemeText`/`DT_CALCRECT`, Direct2D) 추가 | `CMakeLists.txt`, `src/**/*.rc`, `tests/saeot_tests.cpp`, `README*.md`, `docs/*`, `docs-site/*` |

### 82.2 검증 결과

| 항목 | 결과 |
|---|---|
| **x64 Release 빌드 & 스위트 (`saeot_tests.exe`)** | **x64 155/155 PASS** (`[Test 14]` 7종 포함) |
| **Win11 `IFileOpenDialog`·`conhost` 실증** | `Noto Sans KR Medium` 교체 시 주소줄(`Dir_🤩_`)·검색창(`Search Dir_🤩_`)·타이틀바(`D:\Data\ 🤩 😍 ⌘ Ⓐ 🐧`)·Direct2D 풀컬러 무결점 확인 |

---

## 83. v1.11.5 `폰트 교체` 크롬 스타일 연결형 탭 디자인 개편 및 탭별 독립 활성화 체크박스 배치 (`2026-12-21`)

### 83.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **크롬 스타일 연결형 탭 & 마스터 체크박스 제거** | 하단 마스터 체크박스·하위 페이지 내부 체크박스 제거, 3개 하위 탭(`폰트군 별 대체 규칙`·`윈도우 UI 시스템 폰트 교체`·`공통 스타일 대표 폰트 교체`)과 `FontSubConnectedPageFrame` 0px 무이음새 연결, 티어별 상단 강조 바·세로 구분선·호버·반응형 여백 적용 | `App.xaml`, `MainWindow.xaml*`, `pch.h` |
| **탭 타이틀 옆 독립 체크박스 & `rulesEnabled`** | 탭별 독립 체크박스(탭 전환 분리·툴팁·UIA 이름), `FontSubstitutionSettings::rulesEnabled`/`RulesEnabled=0/1` INI(구버전 마이그레이션), `saeot_cli fontsub rules on\|off`, 3탭 상태 문구(`gui.fontsub.saved_active_v3`, `balloon.fontsub_saved.msg_on_v3`) | `saeot_font_sub.h/.cpp`, `saeot_i18n.cpp`, `lang/*.lang`, `cli/main.cpp`, `TrayBackend.cpp`, `App.xaml.cpp` |
| **버전 업(`v1.11.5`) · 테스트 · 문서/IO** | `1.11.5` 반영, `RulesEnabled` 격리·INI·마이그레이션 검증 | `CMakeLists.txt`, `src/**/*.rc`, `tests/saeot_tests.cpp`, `README*.md`, `docs/*`, `docs-site/*` |

### 83.2 검증 결과

| 항목 | 결과 |
|---|---|
| **x64 Release 빌드 & 스위트 (`saeot_tests.exe`)** | **x64 156/156 PASS** |
| **WinUI 3 실화면 검증** | 라이트/다크 × KO/EN × `1820px`/`840px` 3개 연결형 탭 0px 정렬·체크박스 확인 |

---

## 84. v2.0.0 `macOS 키 입력 방식 지원 (실험적 기능)` 정식 출시, 연속 입력 추적기 구현 및 문서·IO·스크린샷 전면 최신화 (`2026-12-21`)

### 84.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **macOS 특수문자 단축키 (94종) & macOS식 서브워드 커서 이동 엔진** | `WH_KEYBOARD_LL` + STA `IUIAutomation`(`TextPattern2`/`TextPattern`) + Win32 `Edit` 고속 경로 구현. ① **94종 Option/Option+Shift**(물리 스캔코드·IME 무관·데드키 5종 1타·`⌥+⇧+K =  (U+F8FF)`·개별 토글·예외 앱) ② **서브워드 커서 이동**(기본 OFF·CamelCase/약어/숫자/공백/기호/한글/UTF-16 서로게이트/CRLF·UIA 불가 시 `Ctrl+←/→` 폴백/원본 선택·예외 앱). 한국어 103/106키 자동 감지(`왼쪽 Alt`·한/영 키 보존) vs 표준(`양쪽 Alt`), 비활성·안티치트 게임 실행 시 `UnhookWindowsHookEx` 완전 해제(`vgtray.exe` 오탐 방지) | `saeot_mac_input.h/.cpp`, `mac_input_engine.h/.cpp`, `service/main.cpp`, `setup_core.cpp`, `CMakeLists.txt` |
| **트리거 홀드 연속 입력 수정 (`MacInputModifierTracker`)** | 1회차 `SendInput(KEYUP)` 합성 해제로 `GetAsyncKeyState()`가 물리 키를 해제 오인하던 문제 수정: 물리 눌림/합성 억제 분리 추적(`SelfHealUnsuppressed()` 보호), 오토리피트·중복 키업 흡수, 연속 이동 18ms UIA 페이싱 | `saeot_mac_input.h/.cpp`, `mac_input_engine.cpp`, `tests/saeot_tests.cpp` |
| **WinUI 3 `macOS 키 입력 방식 지원` + `실험적 기능` 배지 · 트레이 · CLI** | 크롬 연결형 2탭(`macOS 특수문자 단축키`·`macOS식 서브워드 커서 이동`), 94종 검색/일괄 타일, 예외 앱 칩, CamelCase 테스트란, 사이드바(`실험적`)·상단 `● 실험적 기능` Amber 배지·트레이·CLI(`status`/`macinput`) 통일 | `MainWindow.xaml*`, `TrayBackend.h/.cpp`, `App.xaml.cpp`, `winmain.cpp`, `saeot_i18n.cpp`, `lang/*.lang`, `cli/main.cpp` |
| **v2.0.0 릴리스 · 문서 · 16종 HiDPI 스크린샷 최신화** | `2.0.0` 상향, `README*`/`FAQ`/`docs/*`/`docs-site/*` 갱신, 150% HiDPI(`DPI=144`) 4화면 × KO/EN × 라이트/다크 16장 캡처·검증 | `CMakeLists.txt`, `saeot_shared.h`, `SaeotWinUI.vcxproj`, `scripts/build.ps1`, `src/**/*.rc`, `README*.md`, `FAQ.md`, `docs/*.md`, `docs-site/*` |

### 84.2 검증 결과

| 항목 | 결과 |
|---|---|
| **x64 Release 빌드 & 스위트 (`saeot_tests.exe`)** | **162/162 PASS, 0 FAILED** (`[Test 15]` macOS 특수문자 94종 단축키 · 자동 트리거 · `mac_input.ini` 왕복 · 서브워드 경계 · `MacInputModifierTracker` 연속 입력 · 안티치트 가드) |
| **WinUI 3 v2.0.0 16종 스크린샷 검증** | 4화면 × KO/EN × 라이트/다크 육안 확인(`v2.0.0 · Release`, 잘림 0%) |

---

## 85. v2.0.1 `macOS 키 입력 지원` 명칭 간결화, 특수문자 단축키 옵션 기호(`⌥`) 표기 및 서브워드 `Backspace`·`Delete` 삭제 구현 (`2026-12-21`)

### 85.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **명칭 `macOS 키 입력 지원` 통일** | UI·CLI·언어팩·문서·GitHub Pages 전반 명칭 간결화 및 사이드바 폭(`OpenPaneLength="272"`) 조정 | `saeot_i18n.cpp`, `MainWindow.xaml`, `cli/main.cpp`, `lang/ko.lang`, `README.ko.md`, `FAQ.md`, `docs/*`, `docs-site/*` |
| **옵션 기호(`⌥`) 표기** | `MacInputTriggerKeyShortLabel` `Alt`/`LAlt`/`RAlt`/`Ctrl+Alt` → **`⌥`/`L⌥`/`R⌥`/`Ctrl+⌥`** 전환 및 키캡 폰트 폴백(`Segoe UI, SaeotSymbols, Segoe UI Symbol, Consolas`) 보강 | `saeot_mac_input.cpp`, `MainWindow.xaml.cpp` |
| **서브워드 `Backspace`/`Delete` 삭제** | `Trigger+Backspace`/`Delete` 지원: `ComputeSubwordDeleteRange`(선택 영역 우선·CamelCase/약어/숫자/기호/서로게이트 경계), Win32 `Edit` `EM_SETSEL`+`EM_REPLACESEL(bCanUndo=TRUE)`(읽기 전용 보호), UIA `Shift+Arrow`+`VK_BACK`(Undo 보존·`Shift+Delete` 클립보드 잘라내기 차단), UIA 불가 시 `Ctrl+Backspace/Delete` 폴백/원본 유지, `Ctrl+Alt+Delete` SAS 비간섭, 22ms 연속 삭제 페이싱 | `saeot_mac_input.h/.cpp`, `mac_input_engine.cpp`, `saeot_i18n.cpp`, `cli/main.cpp` |
| **버전 업(`v2.0.1`) · 테스트 · 스크린샷/문서** | `2.0.1` 상향, `[Test 15]` `⌥` 키캡·`ComputeSubwordDeleteRange` 검증, 16종 HiDPI 스크린샷·IO 갱신 | `CMakeLists.txt`, `saeot_shared.h`, `SaeotWinUI.vcxproj`, `scripts/build.ps1`, `src/**/*.rc`, `tests/saeot_tests.cpp`, `docs-site/*` |

### 85.2 검증 결과

| 항목 | 결과 |
|---|---|
| **x64 Release 빌드 & 스위트 (`saeot_tests.exe`)** | **163/163 PASS, 0 FAILED** (`⌥` 라벨·`ComputeSubwordDeleteRange`) |
| **WinUI 3 v2.0.1 스크린샷 검증** | 사이드바 `macOS 키 입력 지원 [실험적]`, 94종 `⌥+\``/`⌥+1`/`⌥+2` 타일, `Backspace / Delete` 안내 확인 |

---

## 86. v2.0.2 업데이트 확인 실패(`HTTP 403` 레이트 리밋 · 대용량 페이로드 · 중복 호출) 근본 해결 (`2026-12-22`)

### 86.1 원인 분석
- **GitHub REST API IP 제한 (`HTTP 403`)**: `api.github.com` 시간당 60회 제한 소진 시 즉시 실패.
- **비압축 대용량 (`per_page=100`, ~963 KB) + 짧은 타임아웃**: `gzip`·`ETag`(`304 Not Modified`) 미적용으로 지연·쿼터 낭비.
- **UI 채널 변경 중복 호출**: `MainWindow::OnUpdateChannelChanged`가 `ActionChangeUpdateChannel`·`StartUpdateCheck` 연속 호출 + 캐시 삭제로 2회 소모.

### 86.2 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **무제한 GitHub 웹 폴백 (`releases/latest`+`releases.atom`+`SHA256SUMS.txt`+`HEAD`)** | `api.github.com` `HTTP 403`/`429`·타임아웃·정식 밀림 시 무제한 `github.com/sky923/saeot/releases/latest`(302)·`releases.atom`(~7.5 KB XML)·`SHA256SUMS.txt`·`HEAD`(`Content-Length`) 자동 폴백(`v1.12.x → v2.0.x` 포함) | `saeot_updater.h/.cpp` |
| **ETag `304` · gzip · TLS 1.2/1.3 & 프록시 폴백** | `per_page=25` + `WINHTTP_DECOMPRESSION_FLAG_ALL`(트래픽 ~40배 절감), `update_cache.ini` `ApiETag`(`v:` 접두사로 따옴표 보존) + `If-None-Match` → `304 Not Modified`(0바이트), TLS 1.2/1.3·WPAD/PAC 직결 재시도, JSON UTF-16 서로게이트 디코딩 | `saeot_updater.cpp`, `cli/main.cpp` |
| **채널 전환 중복 호출 제거** | `ActionChangeUpdateChannel(ch, triggerAsyncCheck)` 및 채널별 ETag 보존 | `TrayBackend.h/.cpp`, `MainWindow.xaml.cpp` |
| **단위 테스트 & 버전 업 (`v2.0.2`)** | `v1.12.0-beta.2 → v2.0.x`, JSON 서로게이트, URL 태그, `SHA256SUMS.txt`, Atom+`/releases/latest` 회귀 테스트 및 문서·IO 갱신 | `tests/saeot_tests.cpp`, `CMakeLists.txt`, `saeot_shared.h`, `SaeotWinUI.vcxproj`, `scripts/build.ps1`, `src/**/*.rc`, `docs-site/*` |

### 86.3 검증 결과

| 항목 | 결과 |
|---|---|
| **x64 Release 빌드 & 스위트 (`saeot_tests.exe`)** | **164/164 PASS, 0 FAILED** |
| **라이브 `saeot_cli.exe update` 실측** | `If-None-Match` → `HTTP 304`(0B) 및 `403`/`429` 시 웹 폴백 정상 확인 |

---

## 87. v2.1.0 기본 관리자 권한 승격 · 타이틀바 권한 표기 · 직렬 토글 가드 · Google Docs 투명 PNG 폴백 · VS Code / JetBrains 서브워드 브리지 (`2026-12-22`)

### 87.1 핵심 변경 요약

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **기본 관리자 매니페스트 & 태스크 승격** | `saeot_tray`(+WinUI SxS)·`saeot_cli`·`saeot_svc`·`saeot_setup` `requireAdministrator` 내장, `\saeot\SaeotTray` `TASK_RUNLEVEL_HIGHEST` | `saeot_tray.manifest`, `CMakeLists.txt`, `saeot_task_broker.cpp` |
| **타이틀바 권한 표기** | `AppTitleBar` `관리자`/`일반 권한` 배지 및 `BuildMainWindowTitle()` `[관리자]`/`[일반 권한]` 병기 | `MainWindow.xaml*`, `TrayBackend.cpp`, `saeot_i18n.cpp` |
| **ON/OFF 직렬 토글 가드** | `Local\SaeotToggleOpMutex` 단일 플라이트 가드: UI `ActionToggleActive()` 완료(`WM_TOGGLE_OP_DONE`) 전 비활성(`끄는 중...`/`켜는 중...`), CLI 중복 즉시 거부(종료 코드 `2`) | `saeot_safety.h/.cpp`, `TrayBackend.h/.cpp`, `MainWindow.xaml.cpp`, `cli/main.cpp` |
| **Google Docs 투명 PNG 붙여넣기** | `BuildAppleLogoGlyph()`(`U+F8FF`) 4× 슈퍼샘플링 및 `◊ · ﬁ · ﬂ · ˇ ˘ ˙ ˚ ˛ ˝` 256px→16px 투명 RGBA PNG, 히스토리/클라우드 제외 `Ctrl+V`(연속 `⌥+⇧+K` Shift 복원) 후 원본 클립보드 복원, UI 카드·CLI `macinput chars gdocs-png on\|off` | `saeot_symbols_font.h/.cpp`, `saeot_mac_input.h/.cpp`, `mac_input_engine.cpp`, `MainWindow.xaml*`, `cli/main.cpp` |
| **VS Code / Electron / Monaco 서브워드 4모드 + TSF 읽기** | `AutoHybrid`/`KeybindingsBridge`(JSONC 주석 보존 6명령)/`TsfInProcess`(무정적 TLS·무정적 `msctf.dll`·`TF_ES_SYNC\|TF_ES_READ`)/`None` 4모드 및 현황 UI/CLI | `saeot_ide_bridge.h/.cpp`, `tsf_subword_hook.h/.cpp`, `titlebar_hook.cpp`, `dllmain.cpp`, `mac_input_engine.cpp`, `MainWindow.xaml*`, `cli/main.cpp` |
| **JetBrains `InDifferentHumpsMode` 브리지** | `%APPDATA%\JetBrains\*`·`Google\AndroidStudio*` 탐지, `parent` 상속 비파괴 `saeot macOS Subword.xml`(6명령) 등록/원복, `KeymapBridge`/`None` UI/CLI | `saeot_ide_bridge.h/.cpp`, `mac_input_engine.cpp`, `MainWindow.xaml*`, `cli/main.cpp` |

### 87.2 검증 결과

| 항목 | 결과 |
|---|---|
| **전 아키텍처 Release (`x64`/`x86`/`arm64`)** | 0 오류, 설치 파일·ZIP·`SHA256SUMS.txt` 검증 |
| **전체 스위트 (`saeot_tests.exe`)** | **167/167 PASS, 0 FAILED** |
| **훅 DLL 무결성 (`saeot_hook64.dll`)** | 정적 임포트·PE `.tls` `v2.0.2`와 100% 동일 |

---

## 88. v2.1.1 JetBrains `options\windows\keymap.xml` · 부모 단축키 충돌 해소 · WinUI 3 테스트 입력란/전역 UIA 포커스 수정 · FontCache 레이스 해결 (`2026-12-22`)

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **JetBrains Per-OS 키맵 & 충돌 해소** | `options\windows\keymap.xml` 우선 조회·갱신·복원, `Visual Studio 2022`/`Visual Studio`/`$default`/`ReSharper`/`VSCode` 충돌 단축키(`$Undo` `alt BACK_SPACE`, `CodeCompletion` `alt Right`, `PreviousTab`/`NextTab` `alt LEFT`/`RIGHT`, `SafeDelete` `alt DELETE`, `EditorLeft/RightWithSelection` `shift alt LEFT`/`RIGHT`)만 비파괴 해제(`Ctrl+Z`/`Ctrl+Space`/`Shift+Left/Right` 보존) | `saeot_ide_bridge.cpp`, `tests/saeot_tests.cpp` |
| **WinUI 3 전역 포커스 & 테스트 입력란** | `IUIAutomationFocusChangedEventHandler` + `TrySubwordViaUia` 단일 줄 `DocumentRange` 폴백, `TxtMacSubwordSandbox` 직접 `PreviewKeyDown` | `mac_input_engine.cpp`, `MainWindow.xaml*` |
| **CI/세션 0 FontCache 안정화** | `FlushDirectWriteSystemFontCache` `IsInteractiveUserSession()` 제한 제거, 6개 앵커 Regular 검증, `head.fontRevision`/`head.modified` +1 상향 | `saeot_symbols_font.cpp`, `tests/saeot_tests.cpp` |

---

## 89. v2.2.0 고해상도 2ⁿ Google Docs 배경 적응형 투명 PNG · `CapsLock` 기본 트리거 키 · IDE 키바인딩 자동 동기화 (`2026-12-22`)

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **고해상도 `2ⁿ` PNG (기본 `2048px`) & RFC 1951 Deflate** | **`2048px`(2¹¹) 기본값** + `32/64/128/256/512/1024/2048/4096 px` 선택(UI/CLI/INI). 128px+ 4× 슈퍼샘플링 Active-Edge-List 벡터(및 `GGO_NATIVE`) 래스터화, 순수 C++20 **8-bit Indexed(`PLTE`+`tRNS`) + Sub 필터 + RFC 1951 Fixed-Huffman Deflate**(`2048px` ~45 KB / `4096px` ~135 KB, WIC 무손실 디코드 100%) | `saeot_symbols_font.h/.cpp`, `saeot_mac_input.h/.cpp`, `MainWindow.xaml*`, `cli/main.cpp` |
| **캐럿 위치 문서 배경색 자동 적응 잉크** | `GetCaretRange`→`GetGUIThreadInfo`→문서 캔버스 순 `33×33` 지배 배경색(5-bit/ch 최빈값, 캐럿 열 제외) 샘플링 → BT.709 휘도 기준 어두운 배경 `#F1F3F4`/`#FFFFFF`, 밝은 배경 `#1F1F1F` | `mac_input_engine.cpp`, `saeot_symbols_font.h/.cpp` |
| **`CapsLock` 듀얼-롤 기본 트리거** | 특수문자·서브워드 양쪽 기본값 지정: 누른 채 조합 시 LED 점등 0, 단독 탭 시 원래 `CapsLock` 동작, 한 문장 장점 안내 | `saeot_mac_input.h/.cpp`, `mac_input_engine.cpp`, `saeot_i18n.cpp`, `lang/*.lang`, `MainWindow.xaml*`, `cli/main.cpp` |
| **트리거 변경 시 IDE 키바인딩 자동 동기화** | `CapsLock`/`RightCtrl` 시 **`F13..F16` 네이티브 브리지**(`CapsLock+(Shift?)+←/→/BS/Del → F13..F16`) 구성, UI 저장/CLI `macinput subword trigger` 시 등록(Opt-in) IDE 자동 갱신 | `saeot_ide_bridge.h/.cpp`, `mac_input_engine.cpp`, `MainWindow.xaml.cpp`, `cli/main.cpp`, `tests/saeot_tests.cpp` |

### 89.1 검증 결과

| 항목 | 결과 |
|---|---|
| **x64 Release 빌드 & 스위트 (`saeot_tests.exe`)** | **168/168 PASS, 0 FAILED** (`2048px`/`4096px` WIC, 배경 적응, `CapsLock` hold/tap, `F13..F16` 자동 동기화) |
| **훅 DLL 순수도 (`saeot_hook64.dll`)** | 추가 임포트(`windowscodecs`/`msctf`) 및 정적 `.tls` 0건 |

---

## 90. v2.2.1 Google Docs 거부 문자 고해상도 2ⁿ 투명 PNG 현재 글자색·글자 크기 자동 맞춤 (`2026-12-22`)

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **현재 글자색 실시간 일치 (`DetectGoogleDocsTextStyle`)** | ① 툴바 텍스트 색상(`A`) 하단 스와치 샘플링 ② UIA `UIA_ForegroundColorAttributeId` ③ 캐럿 인접 본문 획 샘플링 ④ 배경 고대비 폴백 4단계로 현재 글자색(`#RRGGBB`) 적용 | `saeot_symbols_font.h/.cpp`, `mac_input_engine.cpp` |
| **2ⁿ 고해상도 유지 + 현재 글자 크기 자동 조절** | ① 툴바 글꼴 크기 → UIA `FontSizeAttribute` → 캐럿 높이/DPI 추정 4단계로 `pt` 판별 ② PNG **`pHYs` 물리 DPI 청크** 삽입 ③ 붙여넣기 직후 **이미지 옵션 → 크기 및 회전 → 높이**를 로캘 단위(`cm`/`in`, `2.54×` 검증·소수점·비율 잠금·포커스 가드)로 자동 조절 후 사이드바 원복·캐럿 복귀 | `saeot_symbols_font.h/.cpp`, `mac_input_engine.cpp` |
| **문구·CLI·테스트 보강** | WinUI 설명·`lang/*.lang`·`macinput status` 갱신, `2048px` `pHYs` 왕복·스와치 5종·캐럿 획·UIA·`cm`/`in` 테스트 추가 | `saeot_i18n.cpp`, `lang/*.lang`, `cli/main.cpp`, `tests/saeot_tests.cpp` |

### 90.1 검증 결과

| 항목 | 결과 |
|---|---|
| **x64 Release 빌드 & 스위트 (`saeot_tests.exe`)** | **169/169 PASS, 0 FAILED** (`2048px` `pHYs` 11pt 왕복, `#EA4335` 보존, 스와치 5종, `cm`/`in`) |
| **훅 DLL 순수도 (`saeot_hook64.dll`)** | 추가 임포트·정적 `.tls` 0건 |

---

## 91. v2.2.2 HiDPI Google Docs 텍스트 색상 오인식(`#F8FAFD`) 수정 (`PerMonitorV2` · `.goog-color-menu-button-indicator` 직접 샘플링 · `'A'` 아이콘 검증) (`2026-12-22`)

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **`saeot_svc.exe` `PerMonitorV2` 적용** | DPI-Unaware(96 DPI) `saeot_svc`에서 HiDPI UIA 물리 좌표(`192 DPI`)와 `BitBlt`/`GetWindowRect` 가상 좌표(`96 DPI`) 1.75×~2× 불일치로 여백(`#F8FAFD`) 샘플링 수정: 매니페스트 `PerMonitorV2` + `wWinMain`/`WorkerThreadMain` `DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2` | `saeot_svc.manifest`, `service/main.cpp`, `mac_input_engine.cpp` |
| **`.goog-color-menu-button-indicator` 정밀 샘플링 & `'A'` 검증** | `#textColorButton` 내 `border-bottom: 4px solid` 요소 타겟팅: ① 상단 절반 `'A'` 잉크 실존 검증 ② 다중 행(`>= 2px`)+고대비 밴드 선택으로 1px 경계/`#F8FAFD` 번짐 배제 ③ `PrintWindow(PW_RENDERFULLCONTENT)` 폴백·좁은 창 `moreButton`(`⋮`) 일시 확장·포커스 복원 | `saeot_symbols_font.h/.cpp`, `mac_input_engine.cpp` |
| **회귀 테스트 & 라이브 Firefox 검증** | `PerMonitorV2` 매니페스트, `64×60`/`44×48` 10종 색상/여백 번짐, `#EDF2FA→#F8FAFD` 거부 회귀 추가 및 라이브 Firefox(`DPI=192`) 1:1 검증 | `tests/saeot_tests.cpp` |

### 91.1 검증 결과

| 항목 | 결과 |
|---|---|
| **x64 Release 빌드 & 스위트 (`saeot_tests.exe`)** | **169/169 PASS, 0 FAILED** |
| **훅 DLL 순수도 (`saeot_hook64.dll`)** | 추가 임포트·정적 `.tls` 0건 |

---

## 92. v2.2.3 트리거 키 단독 길게 누르기 시 본연의 역할 연속 입력 지원 (`CapsLock` 200ms 홀드 승격 · 자동 반복 통과 · 지연 조합 원복) (`2026-12-22`)

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **트리거 단독 길게 누르기 네이티브 승격** | 조합 없이 `CapsLock` `>= 200ms` 유지 시 `SetTimer`가 `VK_CAPITAL KEYDOWN`(`WorkKind::HoldCapsLockDown`) 승격 + 하드웨어 반복(`WM_KEYDOWN`) 통과, 릴리스 시 FIFO `WorkKind::ReleaseCapsLockUp`으로 `VK_CAPITAL KEYUP` 전달 | `saeot_mac_input.h/.cpp`, `mac_input_engine.cpp` |
| **빠른 조합 무깜빡임 & 지연 조합 자동 원복** | 200ms 이내 조합은 LED/OSD 0; 200ms+ 후 조합 시 `revertPromotedCapsLock`으로 직전 `VK_CAPITAL UP+DOWN+UP` 원복 후 2타·3타 연속 유지. `LeftAlt`/`RightAlt`/`BothAlt`/`RightCtrl`/`CtrlAlt` 단독 홀드·0-step/읽기전용 보강 | `saeot_mac_input.h/.cpp`, `mac_input_engine.cpp` |
| **다국어 & 테스트** | `ko`/`en` `CapsLock` 설명 갱신 및 200ms 홀드/자동 반복/지연 조합 원복/연속 2타/`Alt`/`Ctrl` 상태머신 회귀 추가 | `saeot_i18n.cpp`, `lang/*.lang`, `tests/saeot_tests.cpp` |

### 92.1 검증 결과

| 항목 | 결과 |
|---|---|
| **x64 Release 빌드 & 스위트 (`saeot_tests.exe`)** | **168/168 PASS, 0 FAILED** |
| **훅 DLL 순수도 (`saeot_hook64.dll`)** | `GDI32`·`USER32`·`ADVAPI32`·`SHELL32`·`KERNEL32`·`ole32` 6임포트 유지 |

---

<a id="v2-3-0"></a>
## 93. v2.3.0 옵시디언 글래스 스플릿 앱 아이콘 & Windows 11 순정 정자체 `"옷"` 트레이 아이콘 전면 리디자인 (`2026-12-22`)

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **앱 아이콘 리디자인 (`Obsidian Glass Wipe` + 정자체 `"옷"`)** | 풀블리드(`tilePad=1%`, 스퀘어클 `radius=19.5%`, 유리 림) 50:50 분할: 좌측 옵시디언(`#272D39→#191E27`)+28×28 3-tap FIR ClearType RGB(`#48C6FF`/`#FF7044`/`#D8DEE8`), 우측 딥 사파이어(`#1D2C44→#111A2C`)+순백(`#FFFFFF`) 벡터, 중앙 유리 전환선. 6해상도(`256,64,48,32,24,16px`) `src/tray/saeot.ico`·RC 반영, 타이틀바/배너 `LoadEmbeddedAppIconPremulBGRA` 교체, `WM_SETICON` 분리 | `src/tray/saeot.ico`, `TrayBackend.h/.cpp`, `MainWindow.xaml/.cpp`, `SetupWindow.xaml/.cpp`, `src/*/*.rc` |
| **시스템 트레이 아이콘 리디자인 (후보 7 정자체 `"옷"`)** | 유색 배지 제거, Win11 유선랜(`14×13`) 비례 무배경 단선 `"옷"`(`0..16`, `saeot_tray_icon.h/.cpp` SDF). `SM_CXSMICON` 1:1 생성·`SystemUsesLightTheme` 연동: ① **활성** 순정 단색(`#FFFFFF`/`#141414`), ② **비활성** 수평 무번짐·수직/사선 RGB LCD 극성 3-tap FIR, ③ **중지/경고** ClearType+우하단 앰버(`#F59E0B`) `!` 배지. `gui.footer`·`EnsureCachedBrandIconFile` 갱신 | `saeot_tray_icon.h/.cpp`, `TrayBackend.h/.cpp`, `saeot_i18n.cpp`, `CMakeLists.txt` |
| **문서 · `.io` 브랜드 갱신 & Test 16** | `favicon.svg`/`app-icon-512.png`/`app-icon-256.png`/`apple-touch-icon.png`/`brand-icons-showcase.png` 교체, 6 HTML·16 스크린샷·문서 갱신, Test 16(`RenderSaeotTrayIconBGRA` 16–32px 3상태·극성 & `saeot.ico` 6레이어 WIC/`LoadImageW`) 추가 | `docs-site/*`, `README*.md`, `docs/01*`, `docs/05*`, `tests/saeot_tests.cpp` |

### 93.1 검증 결과

| 항목 | 결과 |
|---|---|
| **x64 Release CMake + WinUI 3 & 스위트 (`saeot_tests.exe`)** | **170/170 PASS, 0 FAILED** (Test 16 포함) |
| **훅 DLL 순수도 (`saeot_hook64.dll`)** | 6임포트 유지 |

---

## 94. v2.3.1 폰트 대체 시 한국어 Windows 속성 창 글자 폭 왜곡 수정 (#1) & WinUI 타이틀바 아이콘 외곽선 선형 다운샘플링 개선 (`2026-12-22`)

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **Windows 속성 창 글자 폭 왜곡 수정 (Issue #1)** | 한국어 `comctl32.dll.mui` `#1006`(`face="맑은 고딕"`, `DS_SHELLFONT=False`)에서 `user32!CreateDialogFont`가 `GetTextFaceAliasW` 불일치로 `SYSTEM_FONT`(`lfWidth=7/9`) 폴백 시 가로 압축 발생. `SubHfontPolicyEntry`에 `origRequestedFace` 저장 + `GetTextFaceAliasW` 후킹으로 원본 요청명 반환(`GetTextFaceW`는 치환명 유지), 전 `CreateFont*`/`GetStockObject`/`GdipCreateFontFromLogfontW/A` `lfWidth=0` 정규화 + 8슬롯 lock-free `Hook_DeleteObject_Gdi` 보호 | `gdi_hook.cpp`, `d2d_gdiplus_hook.cpp`, `tests/saeot_tests.cpp` |
| **WinUI 브랜드 아이콘 선형 다운샘플링** | `256×256` 마스터 캐시 → **선형 색공간(`γ=2.2`) 알파 가중 Area-Box 다운샘플링**으로 `24×RasterizationScale`(24/30/36/42/48px) 1:1 `PBGRA` 생성, `UseLayoutRounding="True"` 및 `XamlRoot.Changed` DPI 연동 | `TrayBackend.h/.cpp`, `MainWindow.xaml*`, `SetupWindow.xaml*` |

### 94.1 검증 결과

| 항목 | 결과 |
|---|---|
| **x64 Release CMake + WinUI 3 & 스위트 (`saeot_tests.exe`)** | **173/173 PASS, 0 FAILED** (Issue #1 회귀 2종 포함) |
| **훅 DLL 순수도 (`saeot_hook64.dll`)** | 6임포트 유지 |

---

## 95. v2.3.2 ZWJ · 피부색 · 다중 글리프 합성 이모지(`👨‍👩‍👧‍👦 👩‍❤️‍👨 🫱🏻‍🫲🏿`) · 키캡(`1️⃣ #️⃣`) 렌더링 정상화 (`2026-12-22`)

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **다중 글리프 OpenType GPOS 합성 이모지 조립 (`ScriptTextOut`)** | `👨‍👩‍👧‍👦`(`[adv=11,9,0,0 du=+3,0,-17,-9]`)·`👩‍❤️‍👨`(`[adv=0,0,22]`)·`🫱🏻‍🫲🏿`(`[adv=0,22]`) 분리 해결: `piJustify`+원본 `piAdvance`(`lpOrigAdv`) 전달, 선행 `adv=0`/역방향 `du<0` 연결 그래프로 클러스터 조립·단일 바운딩 박스 균일 스케일링·중앙 정렬 | `src/hook/gdi_hook.cpp` |
| **`conhost.exe` 셀 폭 정규화 & 키캡 두부 박스 제거** | `ScriptStringAnalyse`/`ScriptStringOut`/`ScriptStringFree` 후킹으로 ZWJ(`U+200D`)/피부색(`U+1F3FB..U+1F3FF`) 4~11칸 `piDx`를 2칸 정규화, 키캡(`0️⃣..9️⃣`, `#️⃣`, `*️⃣`) 공백 레이아웃+풀컬러 오버레이 복구 | `src/hook/gdi_hook.cpp` |
| **UTS #51 스캐너 & 동적 Uniscribe 셰이퍼** | `ScanEmojiClusterUtf16` + 동적 `gdi32full.dll` `ShapeEmojiClusterWithUniscribe`(임포트 0 추가)로 Raw `ExtTextOutW`·타이틀바·미리보기 통합 | `macos_color_emoji.h/.cpp`, `macos_freetype_engine.h/.cpp`, `gdi_hook.cpp` |
| **회귀 테스트 · 문서 · `.io` 갱신** | 3종 회귀 테스트 추가 및 `docs-site/assets/conhost-before-after.png` 갱신 | `tests/saeot_tests.cpp`, `docs-site/*`, `README*.md`, `docs/05*` |

### 95.1 검증 결과

| 항목 | 결과 |
|---|---|
| **x64 Release 빌드 & 스위트 (`saeot_tests.exe`)** | **176/176 PASS, 0 FAILED** |
| **훅 DLL 순수도 (`saeot_hook64.dll`)** | 6임포트 유지 |

---

## 96. v2.3.3 `conhost.exe` 복합 이모지 연속 입력 캐럿 밀림 해결 · 타 시스템 `macOS 키 입력` 미동작 근본 수정 (`2026-12-23`)

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **`conhost.exe` 복합 이모지 논리↔시각 좌표 동기화** | `ConhostLayoutTracker` 신설 + `conhost`/`OpenConsole` 전용 `PatBlt`(`PATINVERT`/`DSTINVERT`/`PATCOPY`)·`InvertRect`·`FillRect`·`BitBlt`·`SetCaretPos`·`DeleteDC` 훅으로 캐럿·다중 ANSI 컬러·선택·IME·스크롤·더티 `BitBlt` 1px 오차 없이 동기화(타 앱 0 오버헤드) | `conhost_layout.h`, `gdi_hook.cpp`, `CMakeLists.txt` |
| **안티치트 상주 서비스 분리** | 상주 서비스(`vgc`, `beservice*`, `eaanticheat.gameservice`, `faceitservice`, `sguardsvc64`, `ace-tray`, `ngm`, `zksvc`, `ucsvc`)가 게임 미실행 시 `WH_KEYBOARD_LL`을 차단하던 문제 해소: DLL 제외 유지, 실제 게임/안티치트 런타임(`valorant*`, `league of legends`, `tslgame`, `beclient*`, `easyanticheat*`, `gamemon*`, `blackcipher*`, `*-win64-shipping.exe`) 실행 시에만 즉시 훅 해제 | `src/common/saeot_mac_input.h/.cpp` |
| **크로스 환경 `macOS 키 입력` 안정화** | ① `%LOCALAPPDATA%` vs `%ProgramData%` `LastWriteTime` 최신 우선 ② `IsFullscreenD3DGameActive()` 포커스 무캡션 비생산성 앱 한정 ③ `fgStale` 즉시 감지·`focusKnownNonEdit` `Alt+←/→` 한정 ④ `WM_WTSSESSION_CHANGE`/`WM_POWERBROADCAST` 자동 재훅·초기 재시도 ⑤ `scanCode==0` `MapVirtualKeyW` 폴백·공용 VK 정규화 ⑥ `SaeotSharedControl` 실시간 훅 상태 UI/`status` 표시 | `saeot_shared.h`, `saeot_config.cpp`, `mac_input_engine.h/.cpp`, `service/main.cpp`, `TrayBackend.cpp`, `MainWindow.xaml.cpp`, `cli/main.cpp` |
| **회귀 테스트** | `ConhostLayoutTracker`, 상주 서비스 vs 게임 분류, 최신 타임스탬프 `mac_input.ini`, `scanCode==0`, `CapsLock` 게이트 검증 | `tests/saeot_tests.cpp` |

### 96.1 검증 결과

| 항목 | 결과 |
|---|---|
| **x64 Release CMake + WinUI 3 & 스위트 (`saeot_tests.exe`)** | **178/178 PASS, 0 FAILED** |
| **실제 `conhost.exe` 라이브 검증** | 4×`👩‍💻`+`abc`, 다중 ANSI, 5×`👨‍👩‍👧‍👦`+깜빡임+백스페이스 캐럿 오차 0px·잔상 0건 |
| **훅 DLL 순수도 (`saeot_hook64.dll`)** | 6임포트 유지 |

---

## 97. v2.3.4 `conhost.exe` 복합 이모지 1글자 단위 캐럿 이동·삭제 지원 (`2026-12-23`)

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **Closed-Loop 복합 이모지 클러스터 스테퍼** | `conhost`/`OpenConsole`에서 복합 이모지(ZWJ `👨‍👩‍👧‍👦`/`👩‍💻`/`❤️‍🔥`, 피부색 `👍🏽`, 국기 `🇰🇷`, 키캡 `1️⃣`, `U+FE0F` `❤️`, 아스트랄 `😀`)를 `Left`/`Right`/`Backspace`/`Delete` 1타로 1글자 이동·삭제. 1프레임 이동/축소량 관측으로 그래핌 인식(0회)·코드포인트(`cmd`/`powershell`)·UTF-16(`pwsh 7`, BMP+아스트랄 2단계) 자동 판별, 읽기 전용 TUI 90ms 무변화 시 중단 | `conhost_layout.h`, `gdi_hook.cpp` |
| **PowerShell 5.1 `EA=A` · `TranslateMessageEx` Backspace · `FillRect` 레이스** | ① CP949 PowerShell 5.1(`PSReadLine` 2.0) `EA=A` BMP(`U+FE0F`/`U+2764`) 2셀 밀림 자동 캘리브레이션(후행 공백 오탐 0) ② `TranslateMessageEx` `VK_BACK`→`WM_CHAR(0x08)`(lParam bit 31=0) `Hook_ConhostDispatchMessageW` 포착 ③ 단일 행 `FillRect` `BitBlt`(`FlushPendingClears`) 지연·`DcEntry` 캐럿 유지 | `conhost_layout.h`, `gdi_hook.cpp` |
| **회귀 테스트 (`6d`)** | `cmd`·`pwsh 7`(`❤️‍🔥` 2단계)·PowerShell 5.1(`EA=A`/후행 공백)·`FillRect` 레이스·그래핌/TUI 안전성 | `tests/saeot_tests.cpp` |

### 97.1 검증 결과

| 항목 | 결과 |
|---|---|
| **실시간 `conhost.exe` 3종 셸 (`cmd`/`powershell 5.1`/`pwsh 7`)** | **96/96 PASS(100%)** — 8이모지×4연산·연속 4이모지·후행 공백 |
| **x64/x86 Release & 스위트 (`saeot_tests.exe`)** | **179/179 PASS, 0 FAILED** (6임포트 유지) |

---

## 98. v2.3.5 `conhost.exe` 복합 이모지 1문자 단위 키보드·마우스 선택 지원 (`2026-12-23`)

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **`Shift+←/→` 1문자 선택 (`cmd`+`PSReadLine`)** | `Hook_ConhostDispatchMessageW`/`ConhostLayoutTracker`에 `ShiftLeft`/`ShiftRight` 추가, `OnUserKeyDown` 클러스터 스냅샷(원시+`EA=A` 보정)·`OnFrameCommitted` 양방향 관측으로 `cmd` `InvertRect` 및 `PSReadLine` 선택 모두 1문자 단위 처리. `Hook_ConhostGetKeyState` `VK_SHIFT` 유지·`selOtherEdgeOrigX` 앵커 교차 가드 | `conhost_layout.h`, `gdi_hook.cpp` |
| **마우스 시각→논리 역매핑 & 클러스터 스냅** | `MapVisualXToLogical`/`OnMouseMessage`로 `WM_LBUTTONDOWN`/`MOUSEMOVE`/`LBUTTONUP`/`LBUTTONDBLCLK` 역매핑, 단일 클릭 확장(`needExtendCluster`), 드래그 경계 스냅, 반대 방향 재앵커(`needReAnchor`), `TransformInvertRect(..., isSelectionInvert=true)` 캐럿 덮어쓰기 방지 | `conhost_layout.h`, `gdi_hook.cpp` |
| **회귀 테스트 (`6e`)** | `cmd` `InvertRect`·앵커 가드, `pwsh 7` 색상 분할 UTF-16, PowerShell 5.1 `EA=A`, 마우스 클릭·드래그·재앵커·더블클릭 | `tests/saeot_tests.cpp` |

### 98.1 검증 결과

| 항목 | 결과 |
|---|---|
| **실시간 `conhost.exe` 3종 셸 선택 검증** | `powershell 5.1` **24/24** · `pwsh 7` **24/24** · `cmd` `Shift+←/→` 및 마우스 전 시나리오 일치 |
| **x64/x86 Release & 스위트 (`saeot_tests.exe`)** | **180/180 PASS, 0 FAILED** (6임포트 유지) |

---

## 99. v2.3.6 진단 · 오류 로그 설명 뷰 크기 조절·좌우 분할·크게 보기 지원 (`2026-12-24`)

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **WinUI 3 드래그 스플리터 (`SplitHandle`)** | `PageDiag` `TxtDiagDetail` 고정 높이(`132`) → 2패널 `DiagSplitGrid` + `ProtectedCursor`(`SizeNorthSouth` `↕`/`SizeWestEast` `↔`) `SplitHandle`, 드래그 리사이즈·더블클릭 기본 비율(`44%`) 복원 | `SplitHandle.idl/.h/.cpp`, `App.xaml.h`, `SaeotWinUI.vcxproj`, `MainWindow.xaml*` |
| **좌우 분할 · 크게 보기 · 영속 저장** | `ComputeDiagSplitLayout`/`ComputeDiagRatioFromDrag`(`≥760dp` 좌우 ↔ 좁은 창 상하 폴백, `크게 보기`/`원래대로`), `[General] DiagDetailRatio`/`DiagSideBySide` 저장, 한/영 9키 | `saeot_diag_layout.h`, `saeot_config.h/.cpp`, `saeot_i18n.cpp`, `TrayBackend.h/.cpp`, `CMakeLists.txt` |
| **단위 테스트** | 드래그 클램핑, 좌우/상하 전환, 크게 보기 보존, NaN/소형 창 방어, INI 왕복 | `tests/saeot_tests.cpp` |

### 99.1 검증 결과

| 항목 | 결과 |
|---|---|
| **x64 Release CMake + WinUI 3 빌드** | `saeot_tray.exe` 및 전 타겟 0 오류 |
| **자동화 스위트 (`saeot_tests.exe`)** | **181/181 PASS, 0 FAILED** |

---

## 100. v2.3.7 Windows GDI Scaling 상시 물리 DPI 렌더링 및 `DPI Unaware` 레거시 앱 자동 승격 (`2026-12-25`)

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **상시 적용: `UNAWARE_GDISCALED` 물리 DPI 렌더링** | `OBJ_DC`+`WindowFromDC` 물리 DPI(`monitorDpi/96.0`) 동적 조회(임포트 0 추가), `125%`~`300%` win32k `floor(coord*dpi/96)` 스냅(`GdiScalingSnapStep`/`ComputeGdiScalingBlitGeometry`) + `StretchBlt(COLORONCOLOR)` 1:1 물리 읽기/쓰기(`OBJ_MEMDC` 논리 유지) | `saeot_gdi_scaling.h`, `gdi_hook.h/.cpp`, `CMakeLists.txt` |
| **선택 옵션(기본 `true`): `DPI Unaware` 자동 승격** | 조기 초기화(`FT_Init_FreeType` 전) 순수 `DPI_AWARENESS_UNAWARE` 레거시 앱/설치기 `SetProcessDpiAwarenessContext(UNAWARE_GDISCALED)` 승격(3D/GPU·CEF·브라우저·Qt·WPF·Unity 제외) + 최상위 `CreateWindowExW/A`(`WS_CHILD` 제외) 스레드 폴백. `disableAutoGdiScaling`(`SaeotConfig` 80B ABI 불변), `[Rendering] AutoGdiScaling=1`, `ToggleAutoGdiScaling` | `dllmain.cpp`, `gdi_hook.cpp`, `saeot_shared.h`, `saeot_config.h/.cpp`, `saeot_i18n.cpp`, `service/main.cpp`, `cli/main.cpp`, `TrayBackend.h/.cpp`, `MainWindow.xaml*` |
| **자동화·E2E 검증** | `125%`~`300%` 스냅·승격 정책·INI·라이브 `UNAWARE_GDISCALED` FreeType 회귀 | `tests/saeot_tests.cpp` |

### 100.1 검증 결과

| 항목 | 결과 |
|---|---|
| **x64/x86 Release CMake + WinUI 3 빌드** | `saeot_hook64/32.dll`·`saeot_tray.exe` 0 오류 |
| **스위트 (`saeot_tests.exe`) & 실시간 E2E** | **182/182 PASS, 0 FAILED** + `144 DPI/150%` `UNAWARE_GDISCALED` 자동 승격·`rgbFringe=0` |

---

## 101. v2.3.8 폰트 가로 스케일 축소·확대 왜곡 전면 차단 (`2026-12-25`)

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **GDI `ppemX` 실측 보정 & `'wdth'`/`'opsz'` 축 지원** | `lfWidth/xAvgCharWidth` 추정 폐기 → `MeasureFaceNaturalAdvances()` 대비 `GetCharWidth32W` 실측 비율 보정(`±3.5%` 이내 `1.0x` 스냅, `tmAveCharWidth`·named instance 키 분리). `ApplyVariableFontAxesForGdi()`로 `FT_Get_MM_Var` named instance(`Bahnschrift Condensed`/`SemiCondensed`, `Segoe UI Variable Small/Display`, `Noto Sans KR Medium`)·`ENUMLOGFONTEXDVW` 축 적용 | `macos_freetype_engine.h/.cpp`, `gdi_hook.cpp`, `titlebar_hook.cpp` |
| **전 `LOGFONT` `lfWidth=0` 정규화 & 피드백 루프 차단** | `ShouldSanitizeLogFontWidthForRuntimeSub()`로 타깃/보조/빈 폰트명/레거시 UI 폰트 비정상 `lfWidth`(`Noto Sans KR` `0.944em` ↔ `Malgun Gothic` `0.463em` 50%/200% 왜곡)을 전 `CreateFont*`(`lfHeight==0`/`dvNumAxes=0`)·`DEVICE_DEFAULT_FONT`·`PatchLogFont*`·`GetThemeFont`·`CreateFontFromLogFont`·GDI+·캡션·`WindowMetrics`에서 일괄 차단(`conhost`/`SYMBOL_CHARSET` 보호) | `saeot_font_sub.h/.cpp`, `saeot_safety.cpp`, `gdi_hook.cpp`, `dwrite_hook.cpp`, `d2d_gdiplus_hook.cpp`, `titlebar_hook.cpp` |
| **GDI+ `PageScale`/DPI · `GetTextFaceAliasW` · `GetTextCharacterExtra`** | `GdipGetPageScale!=1.0`/비대칭 DPI/HDC DPI 불일치 폴백, `g_subHfontPolicies` 1024 한도 시 `GetObjectType!=OBJ_FONT` 우선 회수, `lpDx==nullptr` `GetTextCharacterExtra` 반영 | `d2d_gdiplus_hook.cpp`, `gdi_hook.cpp` |
| **회귀 테스트** | 전 경로 `lfWidth=0`, `Malgun Gothic(h=-16, w=7)` `1.0x` 스냅, `Bahnschrift Condensed`/`SemiCondensed`/`Regular` `'wdth'` 축 | `tests/saeot_tests.cpp` |

### 101.1 검증 결과

| 항목 | 결과 |
|---|---|
| **x64 Release 빌드 & 훅 임포트** | 전 타겟 빌드·6임포트(`GDI32`, `USER32`, `ADVAPI32`, `SHELL32`, `KERNEL32`, `ole32`) 유지 |
| **자동화 스위트 (`saeot_tests.exe`)** | **184/184 PASS, 0 FAILED** |

---

## 102. v2.3.9 후행 인젝션 폰트 갈라짐 방지 및 레거시 다이얼로그(`fontext.dll` 등) 고해상도 GDI 스케일링 전면 강화 (`2026-12-25`)

| 영역 | 변경 내용 | 수정 파일 |
|---|---|---|
| **스레드 사전 생성 네이티브 폰트 일관성 가드** | 후행 인젝션(32비트 Inno Setup/Delphi/MFC/WinForms) 시 동일 UI 스레드에 훅 전 `HFONT`(`WizardForm` `Tahoma`)가 살아 있는 동안 파생 동계열(`MS Shell Dlg 2`↔`Tahoma`, 한영 별칭) 폰트를 원폰트로 유지해 `symbolic links` 갈라짐(0px) 차단(새 스레드·무관 폰트·`DeleteObject` 후 `WM_SETTINGCHANGE` 정상 교체) | `src/hook/gdi_hook.cpp` |
| **전 Win32 다이얼로그·메시지박스 GDI 스케일링 & 셸 호스트 지원** | 14종 `CreateDialog*`/`DialogBox*`/`MessageBox*` + `CreateWindowExW/A`에 ~5ns `ScopedPerWindowGdiScalingGuard` 적용(`WS_CHILD`/`HWND_MESSAGE`/`PMv2`/`SystemAware` 보존), `explorer`/`dllhost`/`rundll32`/`mmc` 셸 다이얼로그 호스트 정책(`IsWindowsShellLegacyDialogHost`/`IsDialogGdiScalingDisallowedRuntimeModule`) 분리로 `dxgi`/`d3d` 로드된 `explorer`에서도 `#32770` 물리 DPI 승격 | `saeot_gdi_scaling.h`, `gdi_hook.cpp` |
| **`DllMain` 조기 승격 & 무드라이버 ETW 프로세스 감시** | `DllMain` 동기 `TryEarlyDllMainPromoteToGdiScaling()`, `saeot_svc` `Microsoft-Windows-Kernel-Process`(`ProcessStart`, Event ID 1) 실시간 ETW `ProcessStartMonitor` + `InjectGuiProcessByPidEarly`(비관리자 폴백) | `gdi_hook.h/.cpp`, `dllmain.cpp`, `process_monitor.h/.cpp`, `injector.h/.cpp`, `service/main.cpp`, `CMakeLists.txt` |
| **회귀 테스트** | `Test 12E` `symbolic links` 갈라짐 방지, `fontext.dll` Dialog 1004 승격·보존, ETW `ProcessStart` 파서 | `tests/saeot_tests.cpp` |

### 102.1 검증 결과

| 항목 | 결과 |
|---|---|
| **x64/x86 Release & 훅 임포트** | 두 훅 DLL 모두 6임포트 유지 |
| **자동화 스위트 (`saeot_tests.exe`)** | **186/186 PASS, 0 FAILED** |

---

<a id="v2-4-0"></a>
## 103. v2.4.0 — 새옷 앱 & 공식 io 페이지 다국어 지원 확장 (일본어 `日本語` · 중국어 간체 `简体中文`)

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **내장 4개 언어 확장 (`ko`·`en`·`ja`·`zh-cn`)** | 678키 일본어(`ja`)·중국어 간체(`zh-cn`) 내장 사전 + printf 100% 검증, `ja-JP`→`ja`/`zh`/`zh-Hans`/`zh-SG`→`zh-cn` 자동 매핑, `ko→en→ja→zh-cn` 정렬, `lang/*.lang` 동기화 | `saeot_i18n.h/.cpp`, `saeot_i18n_ja.cpp`, `saeot_i18n_zh.cpp`, `lang/*.lang`, `lang/README.md`, `CMakeLists.txt` |
| **WinUI 3·마법사·진단·CLI 4개 언어 현지화** | 이분 분기(`ko ? ... : ...`) 잔여 구간(설정 창·`SetupWindow`·`setup_core`·`ExplainDiagFailureForUser`·CLI) 4개 언어화(기존 오버로드 호환) | `saeot_diag.h/.cpp`, `MainWindow.xaml.cpp`, `SetupWindow.xaml.cpp`, `setup/main.cpp`, `setup_core.cpp`, `cli/main.cpp` |
| **`.io` 4개 언어 드롭다운 & 358키 번역** | 6 HTML 4개 언어 드롭다운, `i18n-ja.js`/`i18n-zh.js`(358키, 423 `data-i18n` 100%), `navigator.language` 감지, 폰트 스택·스크린샷 `-en` 폴백 | `docs-site/i18n-ja.js`, `i18n-zh.js`, `app.js`, `styles.css`, `docs-site/*.html` |
| **다국어 회귀 테스트** | 4언어 순서·로케일·`TrFmt`·WinUI 키·`ExplainDiagFailureForUser`·외부 `.lang`(`de`) 폴백 | `tests/saeot_tests.cpp` |

### 103.1 검증 결과

| 항목 | 결과 |
|---|---|
| **사전 & `docs-site` 무결성** | C++ 4언어 678/678키·printf 100% 일치 · `docs-site` 358/358키·423 `data-i18n` 통과 |
| **x64/WinUI 3/x86 빌드 & 임포트** | 전 타겟 성공 · 두 훅 DLL 6임포트 유지 |
| **자동화 스위트 (`saeot_tests.exe`)** | **186/186 PASS, 0 FAILED** |

---

<a id="v2-4-1"></a>
## 104. v2.4.1 — 대만 중국어 번체(`zh-tw` · 繁體中文 (台灣)) 다국어 지원 추가

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **내장 5개 언어 확장 (`ko`·`en`·`ja`·`zh-cn`·`zh-tw`)** | 678키 대만 번체(`zh-tw`, Win11 대만 표준 용어: `設定`·`預設`·`字型`·`資料夾`·`檔案`·`系統匣`·`處理程序`·`登錄檔`·`解除安裝`·`快速鍵`) 내장 사전(`saeot_i18n_zh_tw.cpp`)·`lang/zh-tw.lang`, `SUBLANG_CHINESE_TRADITIONAL`/`HONGKONG`/`MACAU`·`zh-TW`/`HK`/`MO`/`Hant*` 매핑, `Pick5`/`PickActive5` | `saeot_i18n.h/.cpp`, `saeot_i18n_zh_tw.cpp`, `lang/zh-tw.lang`, `lang/README.md`, `CMakeLists.txt` |
| **WinUI 3·마법사·진단·CLI 번체 확장** | `MainWindow`·`SetupWindow`·`setup_core`·`saeot_setup`·`ExplainDiagFailureForUser`·CLI 인라인 분기 `zh-tw` 확장 | `saeot_diag.cpp`, `MainWindow.xaml.cpp`, `SetupWindow.xaml.cpp`, `setup/main.cpp`, `setup_core.cpp`, `cli/main.cpp` |
| **`.io` 번체 추가** | `docs-site/i18n-zh-tw.js`(358키, 423 `data-i18n`), 6 HTML `繁體中文` 옵션, `navigator.language` 감지·`Microsoft JhengHei UI` 스택 | `docs-site/i18n-zh-tw.js`, `app.js`, `styles.css`, `docs-site/*.html`, `README*.md` |
| **검증 결과** | x64·WinUI 3·x86 빌드 성공 · 6임포트 유지 · `saeot_tests.exe` **186/186 PASS, 0 FAILED** | `tests/saeot_tests.cpp` |

---

<a id="v2-5-0"></a>
## 105. v2.5.0 — 윈도우 UI 시스템 폰트 크기 지정·실시간 표기 및 콤보박스 스크롤·창 밖 노출 버그 수정

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **윈도우 UI 폰트 크기 모델·백업·실시간 훅** | 7종 UI(`SystemUi`~`Icon`) 포인트 크기(`0`=OS 기본, `6..24 pt`)·`[WindowsUI] <Key>SizePt` 저장, 크기 단독 지정 리졸버, `WindowMetrics` 백업/복원(96 DPI `lfHeight`·제목/메뉴 높이 보정) + DPI별 훅(`SystemParametersInfo*`/`GetThemeSysFont`/`GetThemeFont`/타이틀바) | `saeot_font_sub.h/.cpp`, `saeot_safety.h/.cpp`, `gdi_hook.cpp`, `titlebar_hook.cpp` |
| **설정 UI · 미리보기 · CLI · 5언어 동기화** | 카드별 크기 배지(`기본 N pt`/`크기 N pt`)·`6..24 pt` 콤보·`기본 크기`·`pt→DIP` 스케일링, 상단 미니어처 `· N pt` 표기, CLI `fontsub winui size <component> <6..24\|default\|clear>`·`status`, 5언어 684키 동기화·`cli.fontsub.err_src_index` 수정 | `MainWindow.xaml.h/.cpp`, `cli/main.cpp`, `saeot_i18n*.cpp`, `lang/*.lang` |
| **콤보박스·자동완성 팝업 이탈/창 밖 노출 수정** | 22개 콤보박스·`AutoSuggestBox` `Popup`에 `ShouldConstrainToRootBounds(true)`·`MaxDropDownHeight(300)` 적용, 5페이지 `ScrollViewer` 스크롤·창 이동/크기 변경·비활성화·탭 전환 시 드롭다운 즉시 닫힘(내부 스크롤 유지) | `MainWindow.xaml.h/.cpp` |
| **검증 결과** | x64·WinUI 3·x86 빌드 성공 · 6임포트 유지 · `saeot_tests.exe` **188/188 PASS, 0 FAILED** | `tests/saeot_tests.cpp` |

---

<a id="v2-5-1"></a>
## 106. v2.5.1 — 설정 창 타이틀바 리디자인·대/소형 전 페이지 반응형 레이아웃·단일 `VERSION` 버전 관리

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **타이틀바 리디자인 (iOS/Android 토글 · 아이콘 관리자 · 리부트 배지)** | 상태 배지+토글 버튼을 `46×24` 스위치(`TitleToggleTrack`/`TitleToggleThumb`, ON 에메랄드/OFF 슬레이트/중지 앰버/전환 `ProgressRing`) 통합, 관리자 아이콘화, 리부트 배지(`BtnTitleRebootPill`·`BadgeNavFontSubReboot`·`CautionIconInfoBadgeStyle`), `ColTitleBarCaptionReserve`+`RightInset` 하드 클립으로 캡션(`─ □ ×`) 겹침 차단 | `MainWindow.xaml*` |
| **사이드바 버전 & `업데이트` 홈페이지 카드** | 버전 표기 `PaneFooter` 이동(`v2.5.1 · Release`↔`v2.5.1`), `업데이트` 탭 공식 홈페이지(`https://sky923.github.io/saeot/`)·`홈페이지 열기` 카드, 5언어 697키 동기화 | `MainWindow.xaml`, `MainWindow.xaml.cpp`, `saeot_i18n*.cpp`, `lang/*.lang` |
| **5단계 유동 반응형 레이아웃** | `MaxWidth="980"` 해제 → 폭별 동적 열 전환(렌더링 `1×6→2×3→3×2`, 광학 `1×4→2×2→4×1`, WinUI `1열→2열`, 공통 `1열→3열`, IDE/업데이트/일반 `1열→2열`), 소형 창 1열 스택·`WrapPanel`+줄임표·FreeType 상하 분할(`260dp`) | `MainWindow.xaml`, `MainWindow.xaml.cpp`, `TrayBackend.cpp` |
| **단일 `VERSION` 통합 관리** | 루트 `VERSION`+`saeot_version.h` 단일 원천 → CMake(`CMAKE_CONFIGURE_DEPENDS`)·MSBuild·`kAppVersionW`·`saeot_cli.rc`/전 `.rc`·`build.ps1`·GitHub Actions 자동 연동 | `VERSION`, `saeot_version.h`, `saeot_shared.h`, `CMakeLists.txt`, `SaeotWinUI.vcxproj`, `src/*/*.rc`, `scripts/build.ps1`, `build-release.yml` |
| **검증 결과** | 6바이너리 `VS_FIXEDFILEINFO` 버전 일치 · 6임포트 유지 · `saeot_tests.exe` **188/188 PASS, 0 FAILED** | `tests/saeot_tests.cpp` |

---

<a id="v2-6-0"></a>
## 107. v2.6.0 — 모던 Windows 11 UI 시스템 폰트/크기 교체 완전 지원·사실적 Windows 11 실시간 미리보기·개발자/개발 정보 카드·사이드바 버전 위치 교정

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **모던 Win11 UI(WinUI 3/UWP/XAML/탐색기/설정) 폰트·크기 교체** | `IsSystemOrNullFontCollection`을 `DWRITE_FONT_FAMILY_MODEL_TYPOGRAPHIC`·downloadable 컬렉션 확장, `FontCollection2::FindFamilyName`(slot 5)/`GetMatchingFonts`(slot 10)·`FontSet::GetMatchingFonts(props)`(slot 12)·`FontSet4::GetMatchingFonts`(slot 31)·`FallbackBuilder::AddMapping`(slot 3) 후킹. `MapCharacters`/`MapCharacters1` `baseFamilyName` 및 `XamlAutoFontFamily` 치환, 굵기 접미사→`기본 패밀리 + wght` 분리, `ResolveRuntimeWinUiFontSizeScaleForFace` 이중 스케일 방지·이모지/아이콘/심볼/폴백 보호 | `dwrite_hook.cpp`, `saeot_font_sub.h/.cpp` |
| **사이드바 버전 위치 교정** | `NavVersionFooterBorder`를 `NavigationView.FooterMenuItems` 내 `NavItemGeneral` 아래 비선택·무호버 항목(`NavItemVersionFooter`)으로 이동 | `MainWindow.xaml`, `MainWindow.xaml.cpp` |
| **사실적 Win11 실시간 미리보기** | Bloom 배경+하단 작업 표시줄+바탕화면 아이콘+Win11 앱 창(Fluent 창 버튼·메뉴·도구 창·설정 카드·대화상자·상태 표시줄/툴팁) 개편 및 좁은 화면 여백 제거 | `MainWindow.xaml`, `MainWindow.xaml.cpp` |
| **개발자·개발 정보 카드 & 5언어(712키)** | `PageGeneral` `CardGenDevInfo`(개발자 `sky923`, MIT, 저장소/홈페이지, 빌드·엔진 정보, 이슈/복사 버튼) + 5언어·`lang/*.lang` 동기화 | `MainWindow.xaml*`, `saeot_i18n*.cpp`, `lang/*.lang` |
| **검증 결과** | x64·x86·WinUI 3 빌드 통과 · 6임포트 유지 · 모던 DirectWrite 13항목+5언어 완전성 → `saeot_tests.exe` **190/190 PASS, 0 FAILED** | `tests/saeot_tests.cpp` |

---

<a id="v2-7-0"></a>
## 108. v2.7.0 — 크로미움 DPI 절반 뷰포트 수정·브라우저 UI 폰트 크기 상속/전파·즉시 적용 각주·`시스템 설정` 셸 아이콘 오버레이·문서/io 가독성 개편

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **크로미움/최신 앱 50%×50% 뷰포트 버그 수정** | `chrome`/`msedge`/`firefox` 등 동적 `PerMonitorV2` 앱이 `DllMain`/초기 프로세스 `UNAWARE_GDISCALED` 승격으로 잠겨 GPU와 2:1 DPI 불일치 발생 → 프로세스 조기 승격 제거, 브라우저/Electron/Qt/IDE·헬퍼 창 제외 + 레거시 Win32/`#32770` 스레드 승격만 유지 | `saeot_gdi_scaling.h`, `dllmain.cpp`, `gdi_hook.h/.cpp` |
| **Firefox·Chrome UI 폰트 크기 상속·전파** | 미지정(`자동`) 구성 요소 `SystemUi` 크기 자동 상속(`ResolveEffective/RuntimeWinUiComponentFontSizePt`), CSD 메인 브라우저(`IsCurrentProcessCsdBrowserMainUi`) `Caption`→`lfMessageFont`/`lfMenuFont` 전파, `GetStockObject` 비례 스케일·`WM_SETTINGCHANGE(SPI_SETNONCLIENTMETRICS)` 브로드캐스트 | `saeot_font_sub.h/.cpp`, `gdi_hook.cpp`, `saeot_safety.cpp` |
| **즉시 적용 정비 & 적용 시점 각주** | `WindowMetrics` 단독 변경 시 즉시 적용(재부팅 안내 생략), `HKLM\...\FontSubstitutes` 변경 시에만 재부팅 안내; 전 옵션 적용 시점 각주 5언어 명시 | `saeot_safety.cpp`, `MainWindow.xaml*`, `saeot_i18n*.cpp`, `lang/*.lang` |
| **`시스템 설정` 탭 (바로가기 화살표 · UAC 방패)** | 4크기(`16~24`/`32~40`/`48~64`/`96~256 px`) 독립 스타일(`Windows 기본`/`숨기기`/`미니멀`/`글래스 배지`/`초미니멀 도트`/`사용자 지정 .ico`) 10해상도 32비트 ARGB+AND 마스크 `.ico` 생성(`saeot_system_icons`), Medium-IL 탐색기 재시작, WYSIWYG 미리보기, CLI `saeot_cli system`, 언인스톨 복원 | `saeot_system_icons.h/.cpp`, `CMakeLists.txt`, `cli/main.cpp`, `setup_core.cpp`, `MainWindow.xaml*`, `TrayBackend.*`, `winmain.cpp` |
| **배지 생략 방지 · 문서/io 개편 · 테스트 정리** | 미리보기·카드 배지 2열(`*,Auto`) 분리(`· N pt` 생략 방지), 5언어 문서/io 가독성 개편, 중복 테스트 16건 정리 + `Test 16` 추가 | `MainWindow.xaml*`, `README*.md`, `FAQ.md`, `SECURITY.md`, `docs/*.md`, `docs-site/*`, `tests/saeot_tests.cpp` |
| **검증 결과** | x64·x86·WinUI 3 빌드 통과 · 6임포트 유지 · 5언어(760키) 일치 · `saeot_tests.exe` **177/177 PASS, 0 FAILED** | `tests/saeot_tests.cpp` |

---

<a id="v2-7-1"></a>
## 109. v2.7.1 — GDI+ 이미지 기반 검은 테두리(`Samsung Settings`·`Excel`) 수정·인터랙티브 MSI(`msiexec.exe`) EBDT 억제·바로가기 `숨기기` 검은 사각형 수정·폰트 교체 인앱 복사/붙여넣기

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **GDI+ 이미지 `PARGB` 합성 (`Samsung Settings`·`Excel` 수정)** | `Gdiplus::Bitmap`(`Graphics::FromImage`) `GdipGetDC`의 `0x000D0B0C` 크로마키 임시 DIB 직접 `ExtTextOutW` 시 검은 외곽선+`A=255` 오염 발생. `GdipGetImageGraphicsContext`/`GdipDeleteGraphics` 후킹·`IsGdiPlusChromaKeyDib` 판별 → `0x00000000` 스크래치 DIB→`GdipCreateBitmapFromScan0(PixelFormat32bppPARGB)`→`GdipDrawImageRectI` 합성(`Metafile`/프린터 벡터 보존). 프리멀티플라이드 ARGB 밑줄/취소선도 DIB 직접 `A=255` 그리기 | `d2d_gdiplus_hook.cpp`, `gdi_hook.cpp` |
| **DirectWrite `BitmapRenderTarget` 알파 보존 & D2D `ALIASED` `EndDraw` 수정** | `DrawGlyphRun` `dstPx[3]` 알파 보존, `CreateRenderingParams`/`CreateCustomRenderingParams` `DEFAULT`/`ALIASED` 보존으로 `D2D1_TEXT_ANTIALIAS_MODE_ALIASED` `EndDraw()` `E_INVALIDARG (0x80070057)` 해결 | `src/hook/dwrite_hook.cpp` |
| **인터랙티브 `msiexec.exe` 선택적 후킹 (EBDT 억제)** | `msiexec.exe` 일괄 제외 해제 → `IsMsiInstallerProcessName`/`IsInteractiveMsiInstallerCommandLine` 정책: Session 0(`/V`)·무인(`/qn`/`/quiet`)·`-Embedding` 제외, 사용자 인터랙티브 `MsiDialog`에 `IgnoreEmbeddedBitmaps=1`·macOS 렌더링 적용 | `saeot_config.*`, `saeot_process_probe.*`, `injector.cpp`, `process_hook.cpp`, `cli/main.cpp` |
| **바로가기 `숨기기` 검은 사각형·속성 아이콘 소실 수정** | `comctl32 v6 IImageList2` 축소 시 1×1 코너 `alpha=1` 소실→AND 마스크 폴백을 `max(2, sizePx / 6)` 비례 패치+`biSizeImage = 0`으로 해결, `IImageList2` 축소 회귀 테스트 추가 | `saeot_system_icons.cpp`, `tests/saeot_tests.cpp` |
| **폰트 교체 현재 위치 스크롤 & 인앱 복사/붙여넣기** | `ScrollAutoSuggestListToFont()` 현재 지정 폰트 위치 오픈, 시스템 클립보드 미사용 앱 내부 버퍼(`m_internalCopiedFontName`) 복사/붙여넣기 버튼·5언어 툴팁(764키) 추가 | `MainWindow.xaml*`, `saeot_i18n*.cpp`, `lang/*.lang` |
| **검증 결과** | `VERSION` `2.7.1` · x64·x86·WinUI 3 빌드 통과 · 6임포트 유지 · 5언어(764키) 동기화 · `saeot_tests.exe` **179/179 PASS, 0 FAILED** | `VERSION`, `tests/saeot_tests.cpp` |

---

<a id="v2-8-0"></a>
## 110. v2.8.0 — `7-Zip` 실행 크래시·`dwrite.dll` 언로드 레이스 수정 · `렌더링`/`호환성` 예외 리스트 탭 · 최초 설치 셸 아이콘 기본값·미리보기 비례 교정 · 문서/io 간결화

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **`7-Zip` 실행 크래시 & 동적 DLL 언로드 레이스 수정** | 자식 프로세스 조기 주입 시 부모 스레드의 WinSxS `ActivationContext`가 `QueueUserAPC`로 누수되던 문제 차단(`ntdll!RtlFindActivationContextSectionString` `0xC0000005` 해결). 동적 후킹 시스템 렌더링 DLL(`dwrite.dll`, `DWriteCore.dll`, `d2d1.dll`, `gdiplus.dll`, `usp10.dll`, `uxtheme.dll`) 수명 고정 및 `DeferredInitThread` SEH 보호 추가 | `process_hook.cpp`, `dllmain.cpp`, `hook_state.*` |
| **`렌더링·미리보기` → `렌더링`/`호환성` 탭 분리 & 예외 리스트** | Chrome 스타일 연결 서브탭으로 분리, 사용자 렌더링 예외 리스트(좌측 활성/비활성 토글·추가/찾아보기·우측 제거, `=1`/`=0` 보존)와 읽기 전용 기본 내장 호환성 예외(5개 범주) 구현, 서비스·ETW 모니터·실행 중 훅 실시간 동기화 및 5언어(805키) 동기화 | `MainWindow.xaml*`, `TrayBackend.*`, `saeot_config.*`, `process_monitor.*`, `service/main.cpp`, `saeot_i18n*.cpp`, `lang/*.lang` |
| **최초 설치 셸 아이콘 기본값 & `Windows 기본` 방패 미리보기 비례 수정** | 최초 설치(`saeot_setup.exe` / `saeot_cli install`) 시 기존 `system_settings.ini`가 없으면 모든 아이콘 크기에서 바로가기 화살표 `미니멀 모서리 화살표`, UAC 방패 `미니 모노크롬 방패` 기본 적용(업그레이드 시 기존 설정 보존). `imageres.dll,-78` 풀캔버스 방패를 Windows 실제 우측 하단 배지 크기로 축소 합성해 `Windows 기본` 미리보기 비례 교정 | `saeot_system_icons.*`, `setup_core.cpp`, `cli/main.cpp`, `tests/saeot_tests.cpp` |
| **문서·공식 웹페이지 간결화** | 전 문서·5언어 공식 페이지에서 특정 macOS 버전 표기 제거, 장황한 문장 정리, 공식 페이지 대표 문구를 기능 중심 설명으로 개편 | `README*.md`, `FAQ.md`, `SECURITY.md`, `docs/*.md`, `docs-site/*` |
| **빌드 및 버전** | `VERSION` `2.8.0`, `docs-site/app.js` `v2.8.0` 갱신 · Release x64·WinUI 3 빌드 통과 | `VERSION`, `docs-site/app.js` |

---

<a id="v2-8-1"></a>
## 111. v2.8.1 — 관리자 권한 방패 오버레이 2배 확대 · 모노크롬 외곽선 보강 · `시스템 디자인 설정` 탭명 개편

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **관리자 권한 방패 오버레이 3종 크기 2배 확대** | `UacShield` 내장 3종(`Minimal`, `Badge`, `SubtleDot`)의 모든 크기 구간 기본 치수를 2배 확대(`hw: 0.236`, `hh: 0.276`, `r: 0.164`)하여 16~256 px 전 해상도에서 시인성 확보 및 좌측 하단 바로가기 화살표와 무겹침 유지 | `saeot_system_icons.cpp`, `tests/saeot_tests.cpp` |
| **모노크롬 오버레이 외곽선 보강** | `미니 모노크롬 방패`에 고대비 다크 외곽선(`alpha=0.97`) + 실버-화이트 키라인(`alpha=0.99`) 이중 윤곽 적용, `미니멀 모서리 화살표` 다크 아웃라인 두께·불투명도(`0.78→0.95`) 및 경계 선명도 보강 | `saeot_system_icons.cpp` |
| **`시스템 디자인 설정` 탭명 변경 (5언어)** | 사이드바 `시스템 설정`을 `시스템 디자인 설정`으로 변경(`ko`/`en`/`ja`/`zh-cn`/`zh-tw`, XAML, CLI, 문서 동기화) | `MainWindow.xaml`, `saeot_i18n*.cpp`, `lang/*.lang`, `cli/main.cpp`, `docs/*.md` |
| **빌드 및 버전** | `VERSION` `2.8.1`, `docs-site/app.js` `v2.8.1` 갱신 · Release x64·WinUI 3 빌드 통과 | `VERSION`, `docs-site/app.js` |

---

<a id="v2-9-0"></a>
## 112. v2.9.0 — 폰트 렌더링 예외 목록 코멘트(메모) 등록·표시·검색 지원

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **코멘트 데이터 모델 & UTF-8 안전 INI 저장** | `UserExclusionEntry::comment` 추가, `NormalizeExclusionComment()`(단일 행·최대 160자), `[ExcludeProcessComments]` 섹션에 비ASCII/특수문자 UTF-8 안전 인코딩(`u8:`) 저장 및 설정 저장 시 코멘트 보존 | `saeot_config.h/.cpp`, `tests/saeot_tests.cpp` |
| **예외 목록 UI 코멘트 입력 & 배지 표시** | `호환성` 탭 추가 카드에 코멘트 입력란(`TxtCompatAddComment`) 추가(`찾아보기` 후 바로 코멘트 입력·Enter 등록 및 기존 항목 코멘트 업데이트 지원), 코멘트 보유 항목에 다크/라이트 대응 라운드 노트 배지 표시 및 코멘트 검색 통합, 5언어 동기화 | `MainWindow.xaml`, `MainWindow.xaml.cpp`, `saeot_i18n*.cpp`, `lang/*.lang` |
| **빌드 및 버전** | `VERSION` `2.9.0`, `docs-site/app.js` `v2.9.0` 갱신 · Release x64·WinUI 3 빌드 통과 | `VERSION`, `docs-site/app.js` |

---

<a id="v2-9-1"></a>
## 113. v2.9.1 — `윈도우 UI 시스템 폰트 교체` 자체 클라이언트 영역(CSD) 앱 안내 명시

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **자체 클라이언트 영역(CSD) 안내 배너 (5언어)** | `윈도우 UI 시스템 폰트 교체` 탭에 Amber 안내 카드(`BorderWinUiCsdNotice`) 추가 — 탭 통합 브라우저(Chrome·Edge·Firefox), Electron/WebView2(VS Code·Discord·Notion), Visual Studio·JetBrains IDE, Office·Adobe 및 일부 WinUI 등 CSD 앱에서는 자체 글꼴·크기·레이아웃 정책으로 인해 의도한 결과와 다르게 표시될 수 있음을 5언어로 명시 | `MainWindow.xaml`, `MainWindow.xaml.cpp`, `saeot_i18n*.cpp`, `lang/*.lang` |
| **빌드 및 버전** | `VERSION` `2.9.1`, `docs-site/app.js` `v2.9.1` 갱신 · Release x64·WinUI 3 빌드 및 `saeot_tests.exe` 검증 통과 | `VERSION`, `docs-site/app.js` |

---

<a id="v2-9-2"></a>
## 114. v2.9.2 — 문서 및 공식 페이지(`docs-site/`) 렌더링·적용 방식 기술 정확성 전면 정비

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **`브라우저 · 앱별 적용 방식` 정밀 교정 (5언어)** | Chrome·Edge·WebView2는 비-CIG 메인 프로세스의 네이티브 UI만 FreeType 직접 적용되고 WebUI(설정·DevTools)·WebView2·웹 본문은 CIG OS 보정임을 명시. WinUI 2/3는 비-CIG 앱에서 DirectWrite(`dwrite`/`DWriteCore`) FreeType + Direct2D 그레이스케일·컬러 이모지 보강, Electron·Qt·CEF·Win32는 GDI/DirectWrite 기반 UI만 직접 적용(자체 래스터라이저·CIG/ACG 제외, CEF/GPU 오버레이 안전 폰트 전용 모드), `conhost.exe`는 가시 창(타이틀바 포함) 직접 적용·ConPTY 제외로 정확화 | `README*.md`, `FAQ.md`, `docs/03-*.md`, `docs/05-*.md`, `docs-site/features.html`, `docs-site/faq.html`, `docs-site/app.js`, `docs-site/i18n-*.js` |
| **문서·IO 전반 정합성 보강** | ACG(`ProhibitDynamicCode`) 보안 경계 명시, 예외 추가 안내를 설정 **렌더링·미리보기 → 호환성** 탭 기준으로 갱신, 서브워드 트리거 설명 통일, 테스트 수(`181항목`) 및 버전 배지(`v2.9.2`) 동기화 | `SECURITY.md`, `docs/01-*.md`, `docs/04-*.md`, `docs-site/*.html`, `VERSION` |

---

<a id="v2-10-0"></a>
## 115. v2.10.0 — `macOS 키 입력 지원` 최상위 `macOS식 키 입력` / `호환성` 탭 분리 및 통합 예외 관리

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **최상위 크롬 탭 분리 (`macOS식 키 입력` · `호환성`)** | `macOS 키 입력 지원` 페이지를 `렌더링·미리보기`와 동일한 최상위 크롬 연결 탭 구조(`macOS식 키 입력` / `호환성` + 활성 예외 카운트 배지)로 재구성. 기존 `macOS 특수문자 단축키`·`macOS식 서브워드 커서 이동` 내부의 예외 칩 카드를 제거하고 `호환성` 탭으로 통합 | `MainWindow.xaml`, `MainWindow.xaml.h`, `MainWindow.xaml.cpp` |
| **예외 데이터 모델·UTF-8 `mac_input.ini` 영속화** | `MacExcludedAppEntry { processName, enabled, comment }`, `NormalizeMacExcludedAppComment()`, `GetBuiltInMacInputExclusionEntries()`(안티치트 즉시 해제 · 상주 서비스 · 게임 자동 감지 3분류) 추가. 기존 `ExcludedApp*`(활성 목록)와 함께 `ExcludedEntry*`/`ExcludedEntryEnabled*`/`ExcludedEntryComment*`를 UTF-8로 저장·호환 마이그레이션 | `saeot_mac_input.h/.cpp`, `TrayBackend.h/.cpp`, `cli/main.cpp` |
| **`호환성` 탭 통합 예외 UI (5언어)** | 실행 파일명 입력 + `찾아보기...` + 선택 코멘트 입력 + 적용 대상 선택(`모두` / `특수문자 단축키만` / `서브워드 커서 이동만`), 실시간 검색 필터, 항목별 좌측 활성/비활성 토글(목록 유지)·코멘트 배지·우측 `제거` 버튼, 즉시 저장(`ActionSaveMacInputExclusions`), 읽기 전용 `기본 호환성 예외 프로그램` 목록 구현 및 5개 언어(`ko`/`en`/`ja`/`zh-cn`/`zh-tw`) 동기화 | `MainWindow.xaml`, `MainWindow.xaml.cpp`, `saeot_i18n*.cpp`, `lang/*.lang`, `tests/saeot_tests.cpp` |
| **빌드 및 버전** | `VERSION` `2.10.0`, `docs-site/app.js` `v2.10.0` 갱신 · Release x64·WinUI 3 빌드 및 `saeot_tests.exe` 검증 통과 | `VERSION`, `docs-site/app.js` |

---

<a id="v2-11-0"></a>
## 116. v2.11.0 — Google Docs PNG 기본 비활성화 · `macOS 키 입력` 3탭 평탄화 · 시스템 테마 컬러 배경 & 스크롤 깊이 표현 · 5개 언어 문서/IO 최신화

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **Google Docs 투명 PNG 자동 붙여넣기 기본 꺼짐** | `MacInputSettings::googleDocsPngPaste` 기본값을 `false`로 변경(필요 시 Opt-in 활성화) 및 `Test 15` 기본값/왕복 단언 갱신 | `saeot_mac_input.h`, `tests/saeot_tests.cpp` |
| **`macOS 키 입력 지원` 3탭 평탄화** | 중첩된 `macOS식 키 입력` 상위 탭을 제거하고 `macOS 특수문자 단축키` · `macOS식 서브워드 커서 이동` · `호환성`(활성 카운트 배지 포함) 3탭 단일 크롬 셸로 통합 | `MainWindow.xaml`, `MainWindow.xaml.h`, `MainWindow.xaml.cpp` |
| **시스템 테마 컬러 배경 & 실시간 연동** | 고정 `<MicaBackdrop />` 대신 Windows 시스템 테마 색(`UISettings::GetColorValue(Accent)` / `DwmGetColorizationColor`)과 라이트/다크 모드를 블렌딩해 창 셸·사이드바·타이틀바·DWM 테두리에 적용하고 `ColorValuesChanged`·`WM_DWMCOLORIZATIONCOLORCHANGED` 실시간 추적 | `pch.h`, `TrayBackend.cpp`, `MainWindow.xaml`, `MainWindow.xaml.h`, `MainWindow.xaml.cpp` |
| **스크롤·뷰 계층 깊이 표현** | 라운드 콘텐츠 뷰포트 프레임(`PageViewportFrame`)으로 타이틀바·메뉴·하단 바와 깊이를 분리하고, 좌측 경계 그림자와 스크롤 위치 연동 상/하단 멀티스톱 페이드·드롭 섀도(`ViewportTopScrollShadow`, `*BottomScrollShadow`) 적용 | `MainWindow.xaml`, `MainWindow.xaml.cpp` |
| **5개 언어 문서·공식 페이지(`.io`) 최신화** | `README.ja.md`, `README.zh-CN.md`, `README.zh-TW.md` 신설 및 5개 언어 상호 링크, `README.md`/`README.ko.md`/`FAQ.md`/`docs/`/`docs-site/*.html` 및 5개 언어 JS 사전(`app.js`, `i18n-ja.js`, `i18n-zh.js`, `i18n-zh-tw.js`)을 `v2.11.0` 기준으로 동기화 | `README*.md`, `FAQ.md`, `docs/*.md`, `docs-site/*`, `VERSION` |

---

<a id="v2-11-1"></a>
## 117. v2.11.1 — 업그레이드 중 부분 손상(`0xc000027b`) 긴급 수정 및 `%TEMP%` AV 오탐 차단

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **`%TEMP%` 훅/헬퍼 추출 완전 제거** | `ExtractWinUiRuntimePayloadToDir` / `CopyWinUiRuntimeForUninstallToDir` 추가 — 설치·제거 WinUI 3 위저드 스테이징 시 `saeot_helper32.exe`, `saeot_hook*.dll`, `saeot_svc.exe`, `saeot_cli.exe`를 `%TEMP%`에 절대 추출하지 않고 `PerformSystemInstall`이 설치 EXE의 RCDATA #101에서 `Program Files\saeot`로 직접 기록(`Trojan:Win32/Wacatac.H!ml` `%TEMP%` 드로퍼 오탐 원인 차단) | `src/setup/setup_core.h/.cpp`, `src/setup/main.cpp` |
| **핵심 파일 우선 설치 · 트랜잭션 롤백 · 선택적 WoW64 보호** | `saeot_tray.exe`, `MainWindow.xbf`, `App.xbf`, `SetupWindow.xbf`, `resources.pri`, `saeot_svc.exe`, `saeot_cli.exe`, 주 아키텍처 훅 DLL을 1순위로 백업 후 설치하고, 치명 실패 시 자동 롤백해 버전 불일치(`0xc000027b`) 원천 차단. 64비트 시스템에서 선택적 32비트 WoW64 파일(`saeot_helper32.exe`/`saeot_hook32.dll`)이 백신에 막혀도 코어 64비트 업그레이드를 중단하지 않고 정상 완료 | `src/setup/setup_core.h/.cpp` |
| **`saeot_helper32.exe` 정식 메타데이터·매니페스트 추가** | `VS_VERSION_INFO`(제품명·설명·버전·저작권·아이콘) 및 `asInvoker` Win10/11 매니페스트(`saeot_helper32.rc`, `saeot_helper32.manifest`) 추가로 ML 오탐 점수 저감 | `src/service/saeot_helper32.rc`, `src/service/saeot_helper32.manifest`, `CMakeLists.txt` |

---

<a id="v2-11-2"></a>
## 118. v2.11.2 — CJK 사각 단위 `dlig` 가로 폭 왜곡 차단 · 설정 창 Accent Color 테두리 적용 · WoW64 패키징 보강

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **CJK 사각 단위 `dlig` 셰이핑 가드 (`taskbar`/`title bars` `bar` 수정)** | Windows 11 XAML(`SystemSettings.exe`)이 UI 텍스트에 `dlig=1`을 전달할 때 `Noto Sans KR` / `Noto Serif KR` / Source Han CJK의 `GSUB` Lookup #33이 영문 `bar`·`in`·`cc` 등을 1-em 정사각형 CJK 호환 단위 글리프(`㍴` `U+3374`, `㏌` `U+33CC`, `㏄` `U+33C4`)로 치환해 가로 폭이 왜곡되던 문제를 차단. 경계 안전 `GSUB` 스캐너(`SfntGsubHasCjkSquareUnitDlig`, Type 4 및 Extension Type 7→4)로 해당 폰트만 판별해 `IDWriteTextAnalyzer::GetGlyphs`, `IDWriteTextLayout::SetTypography`/`SetFontFamilyName`, Uniscribe `ScriptShapeOpenType`에서 `dlig=0`으로 교정하며 `liga`·`calt` 및 서양권/코딩 폰트 `dlig`는 100% 보존 | `src/common/saeot_gsub_dlig_guard.h`, `src/hook/dwrite_hook.cpp`, `src/hook/gdi_hook.cpp`, `tests/saeot_tests.cpp` |
| **설정 창 Accent Color 외곽선 연동** | `HKCU\Software\Microsoft\Windows\DWM\ColorPrevalence == 1`("제목 표시줄 및 창 테두리에 테마 색 표시") 활성 시 활성 창 `DWMWA_BORDER_COLOR`에 Windows Accent Color를, 비활성 시 OS 기본 비활성 테두리(`DWMWA_COLOR_DEFAULT`)를 적용하고 `Window::Activated`·`ColorValuesChanged`·`WM_DWMCOLORIZATIONCOLORCHANGED`로 실시간 동기화 | `src/ui/MainWindow.xaml.h`, `src/ui/MainWindow.xaml.cpp` |
| **x64 패키징 32비트 WoW64 동봉 & 구 오류 로그 정리** | `scripts/build.ps1`이 `-Arch x64 -Package` 단독 실행 시에도 기존 `dist\x86\saeot_helper32.exe`/`saeot_hook32.dll`을 자동 동봉하고, `setup_core.cpp`가 정상 업그레이드 완료 시 업그레이드 전 `saeot_errors.jsonl` 잔여 오류를 정리하도록 보강 | `scripts/build.ps1`, `src/setup/setup_core.cpp` |

---

<a id="v2-11-3"></a>
## 119. v2.11.3 — 32비트 혼합 XRGB 외곽 검은 점 수정 · 레거시 GDI/Uniscribe `` 기호 폭·정렬 정공법 수정

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **PotPlayer 선택 탭 등 32비트 혼합 XRGB 외곽선 버그 수정** | GDI가 `0x00FFFFFF`로 채운 내부 배경과 `0xFFA7AEDB` 등 불투명 테두리가 공존하는 32비트 DIB에서 기존 알파 분류기가 `isPremulArgbSurface=true`로 오인해 `BlendPremultipliedBGRA`의 `outRGB <= outA` 클램프가 안티앨리어싱 외곽을 검은/회색 점(`#060606..#888888`)으로 뭉개던 버그 수정. 영역 내 비프리멀티플라이드 픽셀(`R/G/B > A`) 감지 및 픽셀 단위 프리멀티플라이드 불변성 가드를 추가해 정상 불투명 알파 블렌딩 보장(Test 6 회귀 테스트 추가) | `src/hook/gdi_hook.cpp`, `tests/saeot_tests.cpp` |
| **GDI · Uniscribe `ScriptStringAnalyse` 새옷 전용 기호 메트릭 정공법 일치** | Windows 11 `gdi32full!ScriptStringAnalyse`가 내부 배치 경로에서 미등록 센티널(`0xFD00`)을 호스트 폰트 `.notdef` 폭(`Noto Sans KR` 18px → 가짜 후행 공백, `Segoe UI` 9px → 우측 겹침)으로 측정하던 문제를 공식 `ScriptStringGetLogicalWidths` + 공식 `piDx` 전달 및 `SSA_CLIP` 클러스터 경계 정밀 재계산으로 해결. 직접 GDI 메트릭 4종(`GetCharWidth32W`, `GetCharABCWidthsW`, `GetTextExtentPoint32W`, `GetTextExtentExPointW`, `gdi32`/`gdi32full` 이중 보정 방지 가드 포함)도 동일 FreeType `Saeot Symbols` 폭과 일치시켜 `DrawTextExW`·바탕화면 아이콘·메뉴·`DT_END_ELLIPSIS`·커서 좌표가 일관되게 동작(Test 19 추가, 186/186 PASS) | `src/hook/gdi_hook.cpp`, `tests/saeot_tests.cpp` |
| **`BuildAppleLogoGlyph` 좌우 사이드베어링 대칭 정렬** | 내장 `Saeot Symbols` ``(`U+F8FF`/`U+F0035`) 벡터 윤곽을 `+9.0` UPM 중앙 보정(`xMin≈105, xMax=715, advance=820 → lsb=105, rsb=105`)하고 HKCU 심볼 미러 캐시 솔트를 `v5`로 갱신해 DirectWrite·GDI 양쪽 모두에서 좌우 여백이 완벽하게 대칭되도록 개선 | `src/common/saeot_symbols_font.cpp` |

---

<a id="v2-11-4"></a>
## 120. v2.11.4 — Windows Terminal(`wt.exe`) 고정폭 폰트 비례 폰트 오치환 수정 · 실측 Monospace 분류 · Tier-3 대상 보호

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **실측 `IDWriteFont1::IsMonospacedFont()` 기반 고정폭 분류** | 설치된 폰트 카탈로그 구축 시 DirectWrite `IDWriteFont1::IsMonospacedFont()`(Windows Terminal과 동일한 고정폭 판별 기준) 및 Win32 서브패밀리·이중언어 별칭의 고정폭 메타데이터를 수집해 `ClassifyFontGenericStyle` 최우선 단계에서 판별하도록 개편. `Jetendard`가 기존 `kSansExact[]`에 오등록되어 Windows Terminal에서 비례 `Noto Sans KR`로 치환되며 셀 격자와 충돌(`W ndows`, `Ter mi nal`, `gi t`, `Consol e`)하던 근본 원인을 해소하고 `Monaspace`·`HackGen`·`Cica`·`Sarasa Term` 등 커스텀 코딩 폰트 전반을 일관 보호 | `src/common/saeot_font_sub.cpp` |
| **비례 폰트 부분문자열 오탐 차단 & 웨이트 서브패밀리 정규화** | 실측상 비례 폰트(`IsMonospacedFont() == FALSE`)로 확인된 서체(예: `Monotype Corsiva`) 및 `monotype`/`encode`/`decode`가 `kFixedSub` 부분일치로 고정폭에 오분류되던 문제 차단. `StripWeightStyleSuffixLower`를 `ClassifyFontGenericStyle`에도 적용해 `Jetendard Medium`·`Consolas Bold` 등 서브패밀리명 분류 정합성 확보 | `src/common/saeot_font_sub.cpp` |
| **Tier-3 공통 스타일 활성 대상·보완 폰트 재가로채기 방지** | `ResolveFromCompiled`의 3순위 공통 스타일 단계에서 Tier 1/2/3 활성 대체 대상(예: `FixedWidth=Jetendard`) 및 영역 보완 폰트(예: `Google Sans Medium`)를 다른 공통 스타일 슬롯(`SansSerif` 등)으로 재치환하지 않도록 보호 가드 및 회귀 테스트 추가(187/187 PASS) | `src/common/saeot_font_sub.cpp`, `tests/saeot_tests.cpp` |

---

<a id="v2-11-5"></a>
## 121. v2.11.5 — 폰트 대체 전 3단계 통합 무한 순환 점검 · 설정 지점별 인라인 경고 · 시스템 기본 폰트 안전 렌더링

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **전 3단계 통합 순환 그래프 분석 및 런타임 시스템 기본 폰트 차단** | 기존 `RuleCount == 0` 조기 종료로 누락되던 Tier 2(윈도우 UI)·Tier 3(공통 스타일) 및 영역 보완 순환 검사를 전면 활성화. Tier 3 상호 스타일 순환(`Sans-serif`↔`Serif`↔`Fixed-width` 2/3-사이클 및 진입 경로), Tier 2/3↔Tier 1 교차 단계 순환, 웨이트 서브패밀리 순환(`Arial → Segoe UI Semibold` + `Segoe UI → Arial`), Tier 2 경유 보완 폰트 순환, 부분 자기 순환(`{ Helvetica, Arial } → Arial`의 `Arial` 단독 차단)까지 탐지해 `CompileSettings`·`CompileTierSlotTarget`에서 시스템 기본 폰트로 안전 렌더링 보장 | `src/common/saeot_font_sub.h`, `src/common/saeot_font_sub.cpp` |
| **순환 시작 설정 지점별 인라인 경고 UI & CLI 상태 연동** | 설정 창 `폰트 교체` 상단 전역 순환 경고 배너(`BannerFontSubGlobalCycle`) 및 탭 헤더 적색 `⚠` 경고를 추가하고, 순환이 시작되는 정확한 지점 — Tier 1 원본 폰트 칩/미리보기 행·대상 칩/미리보기·영역 보완 칩, Tier 2 윈도우 UI 카드·미리보기·영역 보완, Tier 3 공통 스타일 카드·미리보기·영역 보완 — 에 적색 강조 및 5개 언어(`ko`/`en`/`ja`/`zh-cn`/`zh-tw`) 경고 메시지 표시. `saeot_cli status`/`fontsub list`/`fontsub trace`에도 2·3순위 순환 차단 표시 반영(188/188 PASS) | `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.cpp`, `src/common/saeot_i18n*.cpp`, `src/cli/main.cpp`, `tests/saeot_tests.cpp` |

---

<a id="v2-11-6"></a>
## 122. v2.11.6 — Microsoft Excel/Office Click-to-Run 호환성·렌더링 안정화 · `conhost` 폰트 대화상자/1셀 특수문자 수정 · 타이틀바 벡터 UI · UAC 없는 자동화 테스트

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **Microsoft Excel / Office Click-to-Run(`.c2r`·`.detourc`) 호환성 & 문서 직접 열기 안정화** | Office Click-to-Run 바이너리의 `.c2r`·`.detourc`/`.detourd` PE 섹션 및 `AppVIsvSubsystems*.dll`/`C2R*.dll` 런타임 자동 탐지 도입. ① `OfficeClickToRun.exe`·`OfficeC2RClient.exe`·`IntegratedOffice.exe`·`SDXHelper.exe`·`ProtocolHandler.exe`·`OfficeScrBroker.exe` 등 가상화 인프라 데몬은 필수 예외로 분리하고 사용자 Office 앱(`EXCEL.EXE`·`WINWORD.EXE`·`POWERPNT.EXE` 등)은 렌더링 활성 유지, ② 탐색기에서 `.xlsx` 등 문서를 직접 열 때 발생하는 `CreateProcessW` 사전 APC 주입 및 ETW `t=5ms` 조기 주입을 생략해 지연 로드 DLL 조기 초기화·Detours 레이스·안전모드 진입 원천 차단, ③ `IsProcessReadyForClickToRunInjection`으로 `XLMAIN` 표시 또는 `dwrite.dll` 로드 완료 직후 안전하게 주입(가시 창 이벤트 시 대기 즉시 해제), ④ Office 프로세스 내부에서는 `AppVIsvSubsystems*.dll`의 Microsoft Detours 훅과 충돌하는 `CreateProcessW/A`·`LoadLibraryExW`·`CreateWindowExW/A`(AutoGdiScaling)·타이틀바 훅을 생략하고 공식 `ntdll!LdrRegisterDllNotification` + 지연 훅 후 폰트 캐시 자동 갱신으로 GDI·DirectWrite·Direct2D·GDI+ FreeType 렌더링이 안정적으로 적용되도록 구현 | `src/common/saeot_config.h/.cpp`, `src/common/saeot_process_probe.h/.cpp`, `src/common/saeot_gdi_scaling.h`, `src/hook/process_hook.cpp`, `src/hook/dllmain.cpp`, `src/hook/gdi_hook.cpp`, `src/service/injector.cpp` |
| **`conhost` 폰트 변경 오류(`Point size should be between 5 and 72`) & macOS 특수문자 1셀 자간 수정** | `console.dll` 호출자 폰트 대체 우회(`IsCallerInConsoleDll`), DBCS 문자셋(`HANGEUL_CHARSET` 등) 보존(`ResolveSubLogFontCharSet`), `conhost` 전용 `GetTextFaceW` 정합성 훅을 추가해 속성창 크기 목록 소실 오류를 해소. ``(`U+F8FF`) 포함 macOS 특수문자 94종을 `conhost.exe`에서 1셀(`'0'` 폭)로 고정하고 1셀 슬롯 중앙 광학 피팅(`ComputeConhostNarrowSymbolFitScale`)으로 가짜 후행 공백 제거 | `src/hook/conhost_layout.h`, `src/hook/gdi_hook.cpp` |
| **설정 창 타이틀바 토글 스위치 ≤2K DPI 벡터 개선 & Accent Color 아웃라인 방패** | 타이틀바 토글 스위치를 `Border`/비트맵 글리프 대신 순수 Direct2D 벡터(`Rectangle` `44×24`, `Ellipse` `16×16`, 벡터 `Path` 체크, 대칭 `8×8` `Ellipse`)로 교체해 ≤2K 배율 지글거림 해소. 관리자 권한 표기를 채움 없는 외곽선 전용 방패 `Path`(`TitlePrivShieldOutline`, `StrokeThickness="1.5"`)로 변경하고 Windows 시스템 Accent Color(`UISettings`)에 연동 | `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.cpp` |
| **UAC 확인 없는 194항목 자동화 검증 스위트 정립** | 권한 상승 확인이 필요하던 외부 UI 캡처 스크립트를 제거하고, `saeot_tests.exe`(`asInvoker`) 내부에서 `MainWindow.xaml` 타이틀바 벡터/방패 불변성·Office Click-to-Run PE 섹션 파서·조기 APC 건너뛰기·`conhost` DBCS/1셀 자간까지 무인 검증하도록 통합(Test 20~21 추가, 194/194 PASS) | `tests/saeot_tests.cpp` |

---

<a id="v2-11-7"></a>
## 123. v2.11.7 — Microsoft Excel Click-to-Run `ntdll.dll` `0xc0000005` 크래시 근본 수정 (PE `.tls` 0바이트화 · 재진입/스택 보호 · Office 프로파일/주입 타이밍 강화)

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **훅 DLL 정적 PE `.tls` 디렉터리 & `ole32.dll` 임포트 완전 제거 (`0 [0]`)** | `saeot_hook64.dll`·`saeot_hook32.dll` 내부의 `thread_local` 14종을 Win32 `TlsAlloc()` 비트마스크(`HookTlsFlag` / `HookTlsFlag2`) 및 락프리 타임스탬프 TID 링 캐시로 교체하고, MSVC `/Zc:threadSafeInit`(`_Init_thread_epoch`·`gs:[0x58]` 참조)을 유발하던 함수 내부 매직 스태틱 전량을 `InitOnceExecuteOnce` / `std::atomic`으로 전환해 양 아키텍처 훅 DLL의 `IMAGE_DIRECTORY_ENTRY_TLS`를 `0 [0]`으로 완전 소거(100+ 스레드를 가진 `EXCEL.EXE` 동적 `LoadLibraryW` 시 `ntdll!LdrpHandleTlsData` 스레드 순회·`gs:[0x58]` 접근 위반 원천 차단). `saeot_diag.cpp`의 `CoTaskMemFree`도 `SHGetFolderPathW`로 대체해 정적 `ole32.dll` 임포트 제거 | `src/hook/hook_state.h/.cpp`, `src/hook/gdi_hook.cpp`, `src/hook/dwrite_hook.cpp`, `src/hook/titlebar_hook.cpp`, `src/hook/conhost_layout.h`, `src/common/saeot_font_sub.cpp`, `src/common/saeot_config.cpp`, `src/common/saeot_symbols_font.cpp`, `src/common/saeot_diag.cpp`, `src/engine/macos_color_emoji.cpp`, `src/engine/macos_freetype_engine.cpp` |
| **DirectWrite / GDI / GDI+ 재진입 차단 및 `dwrite.dll` 조기 로드 방지** | `HookFactoryVTableOnce`가 vtable을 사전에 선점 기록하고 `HookTlsFlag::InDWriteFactoryInit` + `ReentrancyGuard`를 보유하도록 수정해 `CreateFontW` → `EnsureCatalogLoaded` → `DWriteCreateFactory(ISOLATED)` 무한 재귀 원천 차단. `AugmentCatalogWithDirectWriteLocalizedNames`가 훅 DLL 내부에서는 이미 로드된 `dwrite.dll`만 `GetModuleHandleExW`로 참조하도록 변경해 `EXCEL.EXE`의 `dwrite.dll` 이중 로드·저주소 재배치 제거. `Hook_ScriptShape`/`ScriptShapeOpenType`/`ScriptStringAnalyse`의 `HasActiveRuntimeFontSubstitution`을 `ReentrancyGuard` 내부로 이동하고 `Hook_GdipDrawString`에 전용 `InGdiPlusDrawString` 가드 추가 | `src/hook/dwrite_hook.cpp`, `src/hook/gdi_hook.cpp`, `src/hook/d2d_gdiplus_hook.cpp`, `src/common/saeot_font_sub.cpp` |
| **스택 여유 가드(64 KB) & `EXCEPTION_STACK_OVERFLOW` 안전 SEH 복구** | `HasSufficientStackHeadroom(64 KB)`(`GetCurrentThreadStackLimits`)를 모든 FreeType 래스터화 진입점(`SafeInvokeGdiRender`, `SafeInvokeGetGlyphOutline`, `SafeTryWrapAnalysis`, `SafeTryDrawBitmapGlyphRun`, `Hook_GdipDrawString`)에 적용해 저스택 워커 스레드에서의 스택 소진을 원천 방지. `RecordFaultAndTripBreaker`가 `EXCEPTION_STACK_OVERFLOW`(`0xC00000FD`) 발생 시 회로 차단기를 즉시 원자적으로 설정한 뒤 `_resetstkoflw()` 및 스택 여유 검증을 선행해 로깅 중 `ntdll!__chkstk` `0xc0000005` 2차 크래시 차단 | `src/hook/hook_state.h/.cpp`, `src/hook/gdi_hook.cpp`, `src/hook/dwrite_hook.cpp`, `src/hook/d2d_gdiplus_hook.cpp` |
| **Office Click-to-Run 프로파일 정밀 격리 & `MsoSplash` 완료 대기 강화** | `officeClickToRun` 프로세스에서 ① 중프레임 스레드 정지(`MH_ApplyQueued`)를 유발하는 Direct2D 렌더타깃 훅 생략(D2D 텍스트는 DirectWrite `CreateGlyphRunAnalysis`로 100% FreeType 렌더링 유지), ② `AppVIsvSubsystems64` 파일 훅을 타는 크로스 팩토리 심볼 미러 교체 및 `GetFontData` 전체 SFNT 재작성 생략(DirectWrite Fallback·Uniscribe 센티널·EBDT 억제는 유지), ③ `HWND_MESSAGE` OLE/C2R IPC 창 브로드캐스트 생략 및 `DeferredInitThread` 정상 우선순위 유지. `IsProcessReadyForClickToRunInjection`이 `MsoSplash` 표시 중에는 주입을 보류하고 실제 프레임(`XLMAIN` 등) 가시화 또는 `/Embedding` 1초 안정화 후 주입하도록 강화(`maxDeferCount=60`). Test 21 회귀 검증 3종 추가(197/197 PASS) 및 실 `EXCEL.EXE` `.xlsx` 직접 열기 검증 완료 | `src/hook/dllmain.cpp`, `src/hook/dwrite_hook.cpp`, `src/hook/gdi_hook.cpp`, `src/common/saeot_process_probe.cpp`, `src/service/injector.cpp`, `tests/saeot_tests.cpp` |

---

<a id="v2-11-8"></a>
## 124. v2.11.8 — Microsoft Office 제품군 즉시 전체 렌더링 적용 (골든 윈도우 사전 주입 · NetUI 리본/시트 캐시 전체 갱신)

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **Office Click-to-Run 골든 윈도우 사전 주입 (첫 프레임 전 부착)** | 기존 `v2.11.7`에서 `MsoSplash` 종료 및 `XLMAIN`/`OpusApp`/`PPTFrameClass` 가시화 이후에 주입되어 첫 프레임(리본·수식 입력줄·그리드·문서)이 Windows 기본 렌더러로 먼저 그려지던 문제를 해결. `IsProcessReadyForClickToRunInjection`이 `dwrite.dll`과 Office 코어 모듈(`mso.dll`·`mso20win32client.dll`·`mso30win32client.dll`·`mso40uiwin32client.dll`) 동시 로드 완료 시점(`t≈130~260ms`, 메인 창 표시 450~700ms 전, App-V/Detours 부트스트랩 완료 및 `dwrite.dll` 정상 고주소 매핑 확인)을 즉시 준비 상태로 판정하고, `InjectGuiProcessByPidEarly`·`TryInjectSinglePid`가 최대 8개 동시 상한의 비차단 25ms 대기 워커(`ScheduleClickToRunGoldenWindowInject`)로 해당 시점에 즉시 주입하도록 개선 | `src/common/saeot_process_probe.cpp`, `src/service/injector.cpp` |
| **기실행 Office 창·실시간 ON/OFF 전환 시 NetUI 리본/그리드 캐시 전체 플러시** | Office UI(`NetUIHWND`·`EXCEL7`·`_WwG`·`mdiClass`)가 일반 `WM_SETTINGCHANGE`/`WM_FONTCHANGE`/`RedrawWindow`에 오프스크린 텍스트 캐시를 유지해 마우스 호버·스크롤 영역만 부분 갱신되던 현상을 해결. `dllmain.cpp`의 `NotifyOwnProcessWindowFontRefresh`와 `saeot_safety.cpp`의 `BroadcastSystemFontRefresh`가 가시 Office 메인 프레임(`XLMAIN`·`OpusApp`·`PPTFrameClass`·`rctrl_renwnd32` 등) 및 모든 가시 자식 창에 `WM_THEMECHANGED` + `WM_SYSCOLORCHANGE` + `RedrawWindow(RDW_INVALIDATE\|RDW_ERASE\|RDW_ALLCHILDREN\|RDW_FRAME)`를 전파하도록 보강(`HWND_MESSAGE`·`MsoSplash`·숨김 창 제외 유지). Test 21 검증 추가 및 실 `EXCEL.EXE`/`WINWORD.EXE`/`POWERPNT.EXE` 라이브 캡처 검증 완료(197/197 PASS) | `src/hook/dllmain.cpp`, `src/common/saeot_safety.cpp`, `tests/saeot_tests.cpp` |

---

<a id="v2-11-9"></a>
## 125. v2.11.9 — Microsoft Office 안전 post-`MsoSplash` 주입 복원 및 NetUI 리본·시트 전체 리레이아웃/즉시 균일 렌더링

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **post-`MsoSplash` 무크래시 주입 게이트 복원 & 40ms 즉응 대기 워커** | `v2.11.8`의 `dwrite.dll`+`mso*.dll` 조기 주입이 일부 PC에서 `MsoSplash` 초기화 중 `ntdll.dll 0xc0000005` / `OFFICE_MODULE_VERSION_MISMATCH` 크래시를 재발시키는 것을 확인하고 조기 주입을 전면 폐기. `IsProcessReadyForClickToRunInjection`을 `v2.11.7`에서 크래시 0건으로 검증된 **엄격한 post-`MsoSplash` + 실제 프레임(`XLMAIN`·`OpusApp`·`PPTFrameClass`·`rctrl_renwnd32` 등) 가시화 완료(헤드리스 `/Embedding`은 1초+`dwrite.dll`)** 조건으로 복원하고, `injector.cpp`의 비차단 워커가 40ms 간격(최대 15초)으로 완료를 감지한 뒤 50ms 안정화 직후 즉시 주입해 기존 500~2,500ms 스윕 지연을 제거 | `src/common/saeot_process_probe.cpp`, `src/service/injector.cpp` |
| **Office NetUI 리레이아웃·캐시 전면 플러시 & 250ms 안정화 패스** | `MsoSplash` 이후 안전 주입 시에도 `v2.11.7`의 부분 갱신(patchwork)이나 리본 라벨 잘림(`AutoSav(e)`·`(P)age Layout`)이 남지 않도록 `dllmain.cpp`와 `saeot_safety.cpp`를 전면 보강. ① Win32에서 `PostMessageW` 시 `ERROR_MESSAGE_SYNC_ONLY(1159)`로 무시되던 `WM_SETTINGCHANGE(SPI_SETNONCLIENTMETRICS, "WindowMetrics")`를 비-UI 워커 스레드(`wndTid != GetCurrentThreadId()`)에서만 제한 시간 `SendMessageTimeoutW`로 안전 전달해 리본·타이틀바 버튼 폭을 대체 폰트 기준으로 재측정(잘림 0건), ② `WM_FONTCHANGE`·`WM_THEMECHANGED`·`WM_SYSCOLORCHANGE` + `SetWindowPos(SWP_FRAMECHANGED\|SWP_ASYNCWINDOWPOS)` + `RedrawWindow(RDW_INVALIDATE\|RDW_ERASE\|RDW_ALLCHILDREN\|RDW_FRAME)`로 프레임 및 모든 가시 자식 창(`NetUIHWND`·`EXCEL7`·`_WwG`·`mdiClass`) 캐시 전면 무효화, ③ `DeferredInitThread`에 SEH 보호 250ms 2차 안정화 패스를 추가해 비동기 로드되는 워크북·문서 영역까지 100% 균일 렌더링. PE `.tls` `0 [0]` 및 `ole32.dll` 0임포트 유지, Test 21 검증 확장(197/197 PASS) 및 실 `EXCEL.EXE`/`WINWORD.EXE`/`POWERPNT.EXE` 전체 창 캡처 검증 완료 | `src/hook/dllmain.cpp`, `src/common/saeot_safety.cpp`, `tests/saeot_tests.cpp` |

---

<a id="v2-11-10"></a>
## 126. v2.11.10 — Microsoft Excel Zero-Injection(OS 네이티브 보정 전용) 전환 & 나머지 Office 제품군 `v2.11.8` 복원

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **Microsoft Excel(`excel.exe`·`excelcnv.exe`) Zero-Injection 전환** | 특정 Microsoft 365 / Click-to-Run / COM·XLL·DRM 환경에서 유독 Excel만 충돌·이상이 재발하는 문제를 근본 해소하기 위해 `excel.exe`·`excelcnv.exe`를 `IsMandatoryExcludedProcess` 및 기본 내장 호환성 예외 카탈로그의 신규 `BuiltInExclusionCategory::NativeOsPipeline`(5개 언어: `OS 네이티브 보정 전용 (무주입)` 등)에 편입. 프로세스 메모리 내 DLL 주입·초기 APC·`XLMAIN` 추가 테마/색상 메시지 송신을 0건으로 차단하고, Windows OS 레벨의 `Avalon.Graphics` DirectWrite 감마/대비·그레이스케일(`ClearTypeLevel=0`) 및 HKCU EBDT 제거 섀도우 폰트·`Saeot Symbols`만 적용해 크래시 0%·부분 렌더링 0% 보장 | `src/common/saeot_config.h/.cpp`, `src/common/saeot_i18n*.cpp`, `src/ui/MainWindow.xaml.cpp`, `src/common/saeot_safety.cpp` |
| **Excel 외 나머지 Office 제품군(`WINWORD.EXE`·`POWERPNT.EXE`·`OUTLOOK.EXE` 등) `v2.11.8` 복원** | Excel을 제외한 모든 Office 데스크톱 앱은 `v2.11.8` 방식의 `dwrite.dll`+`mso*.dll` 25ms 골든 윈도우 사전 주입(첫 프레임 전 부착, 첫 픽셀부터 macOS FreeType 균일 렌더링) 및 기실행/실시간 전환 시 `WM_THEMECHANGED`+`WM_SYSCOLORCHANGE`+자식 창 `RedrawWindow` 전체 캐시 플러시로 복원. Test 21 검증 갱신 및 PE `.tls` `0 [0]` 유지 확인(197/197 PASS) | `src/common/saeot_process_probe.cpp`, `src/service/injector.cpp`, `src/hook/dllmain.cpp`, `src/common/saeot_safety.cpp`, `tests/saeot_tests.cpp` |

---

<a id="v2-11-11"></a>
## 127. v2.11.11 — Microsoft Excel 공식 네이티브 COM Add-in(`IDTExtensibility2`) 전환 (외부 원격 주입 0건 · 첫 픽셀부터 100% macOS FreeType 렌더링)

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **비후킹 Excel GDI 렌더링 한계 원인 규명** | `EXCEL.EXE`는 UI(타이틀바·리본·수식 입력줄·시트 탭·상태 표시줄)와 워크시트 그리드 대부분을 DirectWrite가 아닌 GDI(`ExtTextOutW`)로 그려 `Avalon.Graphics` 보정과 `HKCU` 섀도우 폰트를 읽지 못하며, 새옷 전역 `FontSmoothingType=1`(Grayscale) 상태에서 구형 GDI 힌팅 그레이스케일로 떨어지는 한계를 실측 확인 | — |
| **훅 DLL 내장 공식 Excel COM Add-in 서버(`IDTExtensibility2`) 구현** | 신규 DLL 추가 없이 `saeot_hook64.dll`·`saeot_hook32.dll` 자체에 `DllGetClassObject`/`DllCanUnloadNow`(x86/x64 무장식 `PRIVATE` export)·`IClassFactory`·`IDTExtensibility2`를 내장(`ole32.dll` 정적 임포트 0·PE `.tls` `0 [0]` 유지). `excel.exe`는 `IsMandatoryExcludedProcess`로 외부 `CreateRemoteThread`/초기 APC를 영구 차단하고, Excel 스스로 App-V·Click-to-Run·`MsoSplash` 완료 직후(`dwrite=1, mso=1, splashVis=0, xlmain=1, xlVis=0`) 자신의 메인 UI 스레드에서 `OnConnection`→`OnStartupComplete`로 FreeType 훅을 동기 부착. 폰트 대체 활성 시 `OnStartupComplete`에서 Excel 자체 UI 스레드로 `WM_SETTINGCHANGE(SPI_SETNONCLIENTMETRICS)`를 1회 전달해 `Page Layout`·`Comments` 등 리본 탭 폭 잘림까지 0px로 제거 | `src/hook/dllmain.cpp` |
| **HKCU 자동 등록/해제 · 사용자 예외 선택 해제 · 긴급 복구 연동** | `NativeRegistryGuard::SyncExcelComAddinRegistration`이 새옷 활성 시 64/32비트 WOW64 양 레지스트리 뷰에 `HKCU\Software\Microsoft\Office\Excel\Addins\Saeot.ExcelFontAddin` (`LoadBehavior=3`)을 자동 등록하고, 비활성/제거/복구(`restore-native.ps1`) 또는 사용자가 `excel.exe`를 개인 예외 목록에 추가할 경우 즉시 해제. 호환성 탭 카테고리 라벨을 5개 언어(`공식 Add-in 전용 (외부 주입 제외)` 등)로 갱신하고, Test 21 Part 9 COM 서버·레지스트리 왕복 검증 추가(198/198 PASS) 및 실 `EXCEL.EXE` 전체 창 육안 검증 완료 | `src/common/saeot_safety.h/.cpp`, `src/service/main.cpp`, `src/ui/TrayBackend.cpp`, `src/ui/MainWindow.xaml.cpp`, `src/common/saeot_i18n*.cpp`, `scripts/restore-native.ps1`, `tests/saeot_tests.cpp` |

---

<a id="v2-12-0"></a>
## 128. v2.12.0 — '렌더링' 탭 Microsoft Excel 전용 렌더링 방식 선택 옵션(3개 모드) 및 수동 예외 상태 표시

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **Excel 3모드 설정(`SaeotExcelRenderMode`) · 공유 메모리 ABI · CLI 통합** | `SaeotSharedControl`의 기존 4바이트 패딩 슬롯(오프셋 `900`, 총 크기 `904`바이트 불변)에 `excelRenderMode`를 추가하고 `[Rendering] ExcelRenderMode=exclude\|com_addin\|v2118` 영속화 및 CLI `excel-mode`·`status`·`reset`을 연동. ① `exclude`(안전함): 원격 주입·COM Add-in·`XLMAIN` 캐시 플러시 전면 차단 및 기실행 Excel 즉시 네이티브 패스스루, ② `com_addin`(실험적·기본값): 원격 주입 0건·HKCU 공식 `IDTExtensibility2` COM Add-in 자동 등록/부착, ③ `v2118`(실험적): COM Add-in 자동 해제 후 `v2.11.8` 25ms 골든 윈도우 사전 주입 + `XLMAIN` `WM_THEMECHANGED`/`WM_SYSCOLORCHANGE` 캐시 플러시 적용 | `src/common/saeot_shared.h`, `src/common/saeot_config.h/.cpp`, `src/common/saeot_safety.cpp`, `src/service/injector.cpp`, `src/service/main.cpp`, `src/hook/dllmain.cpp`, `src/hook/hook_state.cpp`, `src/cli/main.cpp` |
| **'렌더링' 탭 콤보박스 UI · 호환성 탭 수동 예외 상태 배지** | `렌더링` 서브탭의 엔진 설정 카드에 `Microsoft Excel 렌더링 방식` 콤보박스(`ComboExcelRenderMode`, 5개 언어)를 배치하고, 호환성 탭의 사용자 예외 목록에 `excel.exe`가 수동 등록되어 있을 경우 콤보박스 바로 옆에 실시간 상태 배지(`BadgeExcelManualExcl` — 활성 시 Amber 경고 `호환성 탭 예외에 수동 등록됨 (예외 우선 적용 중)`, 비활성 시 Slate 안내 `호환성 탭 예외 목록에 수동 등록됨 (비활성)`)를 표시하도록 구현. Test 21(3모드 INI 왕복·XAML 컨트롤·`XLMAIN` 정책 검증) 통과(198/198 PASS) | `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.h/.cpp`, `src/ui/TrayBackend.h/.cpp`, `src/common/saeot_i18n*.cpp`, `tests/saeot_tests.cpp` |

---

<a id="v2-12-1"></a>
## 129. v2.12.1 — Excel 전용 렌더링 옵션 및 COM Add-in 전면 제거 · `v2.11.8` 방식 회귀

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **'렌더링' 탭 Excel 옵션 · CLI · COM Add-in 전면 제거 및 `v2.11.8` 회귀** | `v2.11.9`~`v2.12.0`에서 도입한 '렌더링' 탭 Excel 렌더링 방식 콤보박스·수동 예외 상태 배지·CLI `excel-mode`·`SaeotExcelRenderMode`·훅 DLL 내장 COM Add-in(`DllGetClassObject`/`DllCanUnloadNow`/`IDTExtensibility2`) 구현을 모두 제거하고, Excel(`EXCEL.EXE`)을 포함한 전 Office 제품군을 `v2.11.8` 골든 윈도우(25ms 사전 주입 + `WM_THEMECHANGED`/`WM_SYSCOLORCHANGE` 캐시 플러시) 방식으로 회귀. 기존 `v2.11.11`~`v2.12.0` 설치 PC 업그레이드 시 잔류할 수 있는 구 `Saeot.ExcelFontAddin` HKCU 레지스트리 키는 `CleanupLegacyExcelComAddinKeys()` 및 `restore-native.ps1`에서 자동 정리(197/197 PASS, PE `.tls` `0 [0]`) | `src/hook/dllmain.cpp`, `src/hook/hook_state.cpp`, `src/service/injector.cpp`, `src/service/main.cpp`, `src/common/saeot_shared.h`, `src/common/saeot_config.h/.cpp`, `src/common/saeot_process_probe.cpp`, `src/common/saeot_safety.h/.cpp`, `src/common/saeot_i18n*.cpp`, `src/ui/MainWindow.xaml*`, `src/ui/TrayBackend.h/.cpp`, `src/cli/main.cpp`, `tests/saeot_tests.cpp` |

---

<a id="v2-12-2-beta-1"></a>
## 130. v2.12.2-beta.1 — `v2.12.1` 기반 Excel 문서 직접 열기 크래시 근본 수정 (`beta` 채널)

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **PID별 `inFlight` 상호배제 가드로 동시 이중 주입 레이스 원천 차단** | `v2.11.8`·`v2.11.9`·`v2.12.1`에서 `ClickToRunGoldenWindowWaitWorker`(스레드풀 워커)와 `OnDesktopWindowEvent`/`ScanAndInjectNewGuiProcesses`(메인 스레드)가 `PidState`에 진입 잠금 없이 동시에 `TryInjectSinglePid`를 통과해 동일 `EXCEL.EXE` PID에 `CreateRemoteThread(LoadLibraryW)`를 2회 병렬 실행하던 치명적 경합을 규명·수정. `PidState::inFlight` + RAII `InFlightGuard`를 도입하고 `EnumWindows`/`CreateToolhelp32Snapshot` 조회를 `g_injCacheMutex` 밖으로 분리했으며, `ClickToRunGoldenWindowWaitWorker` 적응형 대기(최대 12초)가 `inFlight`/`settled`/`remoteLoadQueued` 상태를 준수하도록 정비 | `src/service/injector.cpp` |
| **안정화 Pre-Frame-1 골든 윈도우 게이트 정교화 (`EvaluateClickToRunReadiness`)** | `v2.11.8`/`v2.12.1`이 `t≈174ms`(`dwrite.dll`+`mso*.dll`만 로드, 88/178 DLL 진행 중, `MsoSplash` 미검사)에 조기 주입해 App-V/C2R 모듈 검증 경합 및 `gdiplus.dll` 로드 시 2차 `MH_ApplyQueued()` 스레드 정지를 유발하던 문제를 해소. `EnumWindows`로 ① `MsoSplash` 가시 상태를 최우선 차단하고, ② **숨김 상태의 메인 프레임(`XLMAIN`·`XLMAINPV`·`OpusApp`·`PPTFrameClass` 등)이 이미 생성되고 `dwrite.dll`+`mso.dll`+`gdiplus.dll`이 모두 로드 완료된 시점(`t≈280~400ms`, 첫 프레임 표시 250~390ms 전)**에 정확히 1회 부착해 `v2.11.7` 지연/부분 갱신 없이 첫 픽셀부터 100% 균일 렌더링 달성. Protected View AppContainer 자식(`EXCEL.EXE /Embedding`, `XLMAINPV`)은 400ms IPC 안정화 후 부착하고, 헤드리스 폴백(2.5초)은 실제 `/Embedding` 자식에만 제한해 느린 `.xlsx` 일반 실행의 조기 오작동 차단 | `src/common/saeot_process_probe.h/.cpp`, `tests/saeot_tests.cpp` |
| **훅 초기화 로더 락 드레인 · DWrite 외부 COM VTable 패치 차단 · 초기 창 메시지 안전화** | ① `InitializeAllHooksInternal()`에서 DirectWrite 프로빙 전 및 `MH_ApplyQueued()` 직전에 `ntdll!LdrLockLoaderLock` 드레인을 수행해 `LoadLibraryW` 및 App-V 지연 로드가 로더 락을 완전히 해제한 뒤 MinHook 스레드 정지를 실행하도록 보장, ② `OnLdrDllNotification`에서 이미 후킹된 모듈(`gdi32full`로 이미 후킹된 `usp10.dll`, Office에서 제외된 `d2d1.dll`)에 대해 불필요한 지연 워커 생성 차단, ③ `dwrite_hook.cpp` `VTableSlotTable` 및 동적 VTable 후커에 `IsAddressInDWriteModule()`(`dwrite.dll`/`DWriteCore.dll` 소속 검증)을 적용해 Office(`mso.dll`·`oart.dll`·`EXCEL.EXE`)·애드인 자체 구현 COM 객체 인라인 패치 및 실행 중 스레드 정지 차단, ④ `NotifyOwnProcessWindowFontRefresh`에서 초기 2.5초 이내 Office 창에 대한 `WM_THEMECHANGED`/`WM_SYSCOLORCHANGE`·`PostMessageW(WM_SETTINGCHANGE)` 일괄 송신을 제거하고 기실행 창(≥2.5초)에만 캐시 플러시 유지 | `src/hook/dllmain.cpp`, `src/hook/dwrite_hook.cpp` |

---

<a id="v2-12-2-beta-2"></a>
## 131. v2.12.2-beta.2 — Excel 닫기→즉시 재실행 크래시 및 종료 UAF 5대 근본 원인 수정 (`beta` 채널)

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **프로세스 종료(`DLL_PROCESS_DETACH`) Use-After-Destruction 전면 차단** | 동적 로드된 `saeot_hook64/32.dll`이 `ntdll!LdrShutdownProcess`에서 `mso.dll`·`oart.dll`·`gfx.dll`·`gdiplus.dll`보다 먼저 분리·소멸되며 정적 `std::mutex`·`std::unordered_map`이 파괴된 직후 `Hook_ScriptFreeCache`·`Hook_ScriptStringFree`·`Hook_GdipDeleteGraphics`·`Hook_DeleteObject_Gdi` 등이 호출되어 종료 크래시(`0xc0000005`) 및 Excel `Resiliency` 손상(→ 다음 실행 실패)을 유발하던 문제를 규명·수정. 소멸자 없는 POD 전역 `std::atomic<bool> g_hookProcessTerminating`과 `IsHookProcessTerminating()`을 도입하고 `DLL_PROCESS_DETACH`(`lpReserved != nullptr`) 최선두에서 마킹하며, GDI·Uniscribe·User32·UxTheme·DirectWrite(`VTableSlotTable::Thunk` 포함)·Direct2D·GDI+·Titlebar·Process·TSF·Chromium PUA 전 훅 진입점에서 최우선 즉시 패스스루 적용 | `src/hook/hook_state.h/.cpp`, `src/hook/dllmain.cpp`, `src/hook/gdi_hook.cpp`, `src/hook/dwrite_hook.cpp`, `src/hook/d2d_gdiplus_hook.cpp`, `src/hook/titlebar_hook.cpp`, `src/hook/process_hook.cpp`, `src/hook/tsf_subword_hook.cpp`, `src/hook/chromium_pua_hook.cpp` |
| **Excel 2.4초 종료 잔류 · 단기 전달 스텁 · 임시 `XLMAIN #1` 차단 (`EvaluateClickToRunReadiness`)** | 실측 결과 `WM_CLOSE` 후 `XLMAIN`은 `88ms` 만에 사라지지만 `EXCEL.EXE #1` 프로세스는 약 `2,333ms` 잔류하며, 이 사이 재실행된 `EXCEL.EXE #2`가 숨김 창으로 `1,900ms` 대기하거나 이미 열린 `#1`로 문서를 전달하고 `300ms` 내 종료하는 스텁이 생성됨을 확인. ① `HasOtherMainSameAppProcess()`(동일 세션 내 비-`/Embedding`·비-AppContainer 동명 프로세스 존재 시 pre-Frame-1 주입 보류)를 추가해 `#1` 종료 완료 직후 `#2`의 첫 프레임 직전에 안전 부착하고 단기 전달 스텁은 아예 미주입(명시적 2차 가시 창 `EXCEL.EXE /x`는 가시화 즉시 허용, Protected View 자식은 무영향), ② `oart.dll` 및 `uiautomationcore.dll`/`gfx.dll` 조건을 추가해 `t≈270ms` 임시 숨김 `XLMAIN #1`을 건너뛰고 실제 UI 스택 안정화 후 첫 프레임 `200~370ms` 전에 주입 | `src/common/saeot_process_probe.h/.cpp`, `tests/saeot_tests.cpp` |
| **MinHook `EnableHookLL` 원자적 JMP 패치 & 서비스 인젝터 PID 재사용 보호** | ① `src/hook/minhook_hook_atomic.c`를 도입해(`third_party/minhook` 서브모듈 순정 유지) `EnableHookLL`의 비원자적 `0xE9`+4바이트 분리 쓰기를 `InterlockedExchange64` / `InterlockedExchange16`+`MemoryBarrier` 원자 패치로 교체해 `Freeze()` 직후 신규 생성된 스레드의 찢어진 점프(torn-JMP) 크래시 차단, ② `injector.cpp`의 `PidState`·`ClickToRunWaitArgs`에 프로세스 생성 시각(`createTime100ns`) 검증을 추가하고 적응형 폴링(`20ms×200` 4초 + `40ms×250` 14초)으로 2.4초 잔류 해제 직후에도 첫 프레임 전에 포착·PID 재사용 오인 차단 | `src/hook/minhook_hook_atomic.c`, `CMakeLists.txt`, `src/service/injector.cpp` |

---

<a id="v2-12-2-beta-3"></a>
## 132. v2.12.2-beta.3 — Microsoft 365 v2612(`16.0.20729+`) 대응 보강(Startup Boost · `/CETCOMPAT`) 및 전역 영향 다듬기 (`beta` 채널)

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **Office Startup Boost (v25xx~v2612+) 백그라운드 사전 로드·일시 정지 프로세스 완전 대응** | `16.0.19127`(v2508) 대비 `16.0.20729`(v2612)에서 확대 도입된 Office Startup Boost(백그라운드 사전 워밍업 후 일시 정지 상태로 대기하는 `EXCEL.EXE`/`WINWORD.EXE`) 충돌을 원천 차단. ① `IsOfficeStartupBoostCommandLine`(`/startupboost`·`/boost`·`/prelaunch`·`/preload`·`/warmup`·`/b`·`/automation`) 및 부모 프로세스(`sdxhelper.exe`·`OfficeClickToRun.exe`·`taskeng.exe`)로 Startup Boost 워밍업 인스턴스를 식별해 비가시 상태 조기 주입을 전면 금지하고, 사용자가 문서를 열어 실제 창이 가시화(`hasVisibleMainFrame`)되는 즉시 안전 부착(기실행 2.5초 이상 경로로 NetUI 캐시 자동 플러시), ② `TryInjectSinglePid`의 `markDeferred(..., neverSettle=true)`로 일시 정지/Startup Boost 대기 프로세스를 10초 뒤 영구 포기(`settled=true`)하던 잠재 버그 수정, ③ `QueryOtherMainSameAppProcess`가 일시 정지·Startup Boost 백그라운드 프로세스는 무시하도록 개선해 일반 Excel의 pre-Frame-1 주입을 방해하지 않도록 보장 | `src/common/saeot_process_probe.h/.cpp`, `src/service/injector.cpp`, `tests/saeot_tests.cpp` |
| **훅 DLL `/CETCOMPAT` (Intel CET / AMD Shadow Stack) 링크 적용** | `saeot_hook64.dll`·`saeot_hook32.dll`에 MSVC `/CETCOMPAT` 링커 플래그를 적용해 Windows 11 24H2+ / Microsoft 365 v2612 하드웨어 강제 스택 보호(Shadow Stack) 환경 호환성 확보(PE `.tls` `0 [0]`, `ole32.dll` 0임포트 유지) | `CMakeLists.txt` |
| **전역 영향 다듬기 (안티치트 무접촉 · 다중 `DWriteCore.dll` · 비-`oart.dll` Office & `/x`)** | ① `IsPidSettledOrBackingOff(pid, verifyCreateTime=false)` 분리 및 `PidState::isAntiCheatSkip` 도입으로 500ms 스윕의 불필요한 `OpenProcess`와 경로 기반 안티치트 게임 반복 핸들 오픈을 0건으로 제거하고 이벤트 콜백(ETW/WinEvent)에서만 PID 재사용 검증 유지, ② `IsAddressInDWriteModule()`에 `GetModuleFileNameW` 파일명 폴백을 추가해 프로세스 내 다중 `DWriteCore.dll` 사본도 정상 인식, ③ `expectsOart` 플래그로 `OneNote`·`Access` 등 비-`oart.dll` Office 앱도 첫 프레임 전 부착을 유지하고, `IsOfficeExplicitNewInstanceCommandLine`(`/x`)으로 선행 창이 정상 가시 상태일 때의 명시적 2차 독립 창도 첫 프레임 전 허용 | `src/service/injector.h/.cpp`, `src/hook/dwrite_hook.cpp`, `src/common/saeot_process_probe.h/.cpp`, `tests/saeot_tests.cpp` |

---

<a id="v2-12-2-beta-4"></a>
## 133. v2.12.2-beta.4 — Excel/Office 폰트 목록(Font Dropdown) `#3B3B3B` 막대 및 `[X]` 깨짐 근본 수정 (`beta` 채널)

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **GDI `< 16bpp` (1비트 모노크롬 / 팔레트) 메모리 비트맵 네이티브 패스스루** | Microsoft Office가 설치된 폰트 목록의 미리보기 이름을 `390×30` 1비트 모노크롬 비트맵(`CreateBitmap(..., 1, 1)`)에 `ExtTextOutW(ETO_OPAQUE\|ETO_CLIPPED)`로 렌더링할 때, `RenderGdiTextCore_Impl`이 32비트 `dibScratch`(`bgPixel=0xFFFFFFFF`, 알파 `0xFF`)를 1비트 대상으로 `BitBlt(SRCCOPY)`해 GDI 색상→모노크롬 변환 규칙(`0xFFFFFFFF != GetBkColor(0x00FFFFFF)`)상 100% 모든 픽셀이 전경 잉크(`0`)로 매핑되며 `#3B3B3B` 단색 막대로 망가지던 버그를 규명·수정. `objType == OBJ_MEMDC`에서 선택된 `HBITMAP`의 `BITMAP::bmBitsPixel < 16`이면 즉시 네이티브 GDI로 패스스루하도록 차단해 1비트 모노크롬 마스크와 팔레트 비트맵을 100% 온전하게 보존 | `src/hook/gdi_hook.cpp`, `tests/saeot_tests.cpp` |
| **Office 클라우드 폰트 미리보기 아틀라스(`msofp_*`) 폰트 대체 및 PUA 기호 충돌 차단** | Office가 `AddFontResourceExW(FR_NOT_ENUM)`로 로드하는 프라이빗 클라우드 폰트 미리보기 글리프 아틀라스(`flat_officeFontsPreview_*.ttf`, 패밀리명 `msofp_4_43`, `U+F0000..U+F022E` 단일 글리프 미리보기)가 `lfPitchAndFamily=0x27`(`FF_SWISS`) 때문에 공통 스타일(`SansSerif`) 폰트 대체에 가로채여 `[X]`(`.notdef`) 두부로 깨지던 원인을 규명·수정. ① `IsFontExcludedFromSubstitution`에 `msofp_*` 및 `officefontspreview` 제외 추가, ② `ResolveGdiFont`·`IsGdiFaceEligibleForSymbolAugment`·`IsFontPathEligibleForSaeotSymbols`에서 `msofp_*`를 아이콘/아틀라스 폰트로 보호해 `Saeot Symbols`의 보조 PUA(`U+F0035`)와 겹쳐도 오치환되지 않도록 차단 | `src/common/saeot_font_sub.cpp`, `src/common/saeot_symbols_font.cpp`, `src/hook/gdi_hook.cpp`, `tests/saeot_tests.cpp` |
| **손상된 Office 영구 폰트 비트맵 캐시(`%APPDATA%\Microsoft\Office\fbc*.tmp`) 자동 자가 복구** | 구버전 `saeot`가 1비트 모노크롬 비트맵을 `0x00` 단색 검정으로 오염시킨 뒤 Office가 `%APPDATA%\Microsoft\Office\fbc*.tmp`에 영구 저장해 업그레이드 후에도 캐시 히트로 검은 막대가 잔류하던 문제를 규명. `IsCorruptedOfficeFontBitmapCacheBytes` / `PurgeCorruptedOfficeFontBitmapCaches`를 추가해 `kernel32` API만으로 Office FBC v4 바이너리 항목을 검사하고 85% 이상 `0x00`으로 오염된 `fbc*.tmp` 파일만 선별 삭제(정상 캐시 100% 보존). `saeot_svc.exe` 기동, Office C2R 훅 초기화(`dllmain.cpp`), `restore-native.ps1`에 연동해 별도 수동 조치 없이 업그레이드 직후 즉시 깔끔하게 복구(201/201 PASS, 실 Excel 드롭다운 육안 검증 완료) | `src/common/saeot_safety.h/.cpp`, `src/hook/dllmain.cpp`, `src/service/main.cpp`, `scripts/restore-native.ps1`, `tests/saeot_tests.cpp` |

---

<a id="v2-12-2-beta-5"></a>
## 134. v2.12.2-beta.5 — Excel/Office 폰트 목록(Font Dropdown) 1비트 계단 현상 근본 해소 (`beta` 채널)

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **Office 폰트 목록 내장 32비트 직접 그리기 활성화 (`Hook_GetSystemMetrics` + 스택 정밀 필터링)** | `v2.12.2-beta.4`에서 `#3B3B3B` 막대와 `[X]` 깨짐을 해소한 뒤에도 로컬 설치 폰트(`Garamond`·`Georgia`·`Google Sans`·`HYGraphic-Medium`·`Ink Free`·`Intel One Mono`·`Lucida Console` 등)가 거친 1비트 계단 픽셀(`#FFFFFF`/`#3B3B3B` 2색, 안티앨리어싱 0)로 출력되던 원인을 `mso98win32client.dll` 분석으로 규명. Office가 로컬 세션(`SM_REMOTESESSION == 0`)에서는 1비트 모노크롬 `fbc*.tmp` 캐시(`CreateBitmap(390, 30, 1, 1)` + `TransparentBlt`)를 사용하지만, 캐시가 비활성화되면 Office에 이미 내장된 32비트 직접 그리기 경로(`SetBkMode(TRANSPARENT)` + `ExtTextOutW(destDC, ...)`)로 즉시 전환됨을 확인. Office 프로세스(`IsOfficeClickToRunAppProcessName`)에 한해 `user32.dll!GetSystemMetrics`를 후킹하고, `nIndex == SM_REMOTESESSION`이면서 호출 스택(`ShouldBypassOfficeFontBitmapCacheFromStack`, x64/x86 공용·하드코딩 오프셋 0)이 `mso40uiwin32client.dll`(NetUI 페인트) → `mso98win32client.dll`(FontBitmapCache 초기화)인 경우에만 응답해 모든 폰트 이름·호버 하이라이트·다국어/기호 샘플(`สวัสดี`·`ΑβΧδΕφΓηΙφ`)을 풀 32비트 macOS FreeType 안티앨리어싱(185+ 그레이스케일 단계)으로 렌더링(비-Office 프로세스 훅 미설치·기존 `< 16bpp` 안전 가드 유지, 202/202 PASS, 실 Excel 드롭다운 육안 검증 완료) | `src/common/saeot_safety.h/.cpp`, `src/hook/gdi_hook.cpp`, `tests/saeot_tests.cpp` |

---

<a id="v2-12-2-beta-6"></a>
## 135. v2.12.2-beta.6 — Microsoft 365 v2612(Excel `16.0.20729+`) 간헐 크래시·안전모드 루프 근본 차단 & 비동기 전체 UI 즉시 갱신 (`beta` 채널)

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **숨김 `XLMAIN` 조기 주입 전면 폐기 & `WM_NULL` 유휴·안정화 후 부착 게이트 (`EvaluateClickToRunReadiness`)** | 문제 PC(Excel `16.0.20729.20116`, Windows 11 `26100`)에서 `v2.11.7`만 무크래시로 통과하고 `v2.11.8`~`v2.12.2-beta.5`에서 간헐 크래시 및 안전모드 권유 루프가 반복되던 핵심 원인이 **숨김 `XLMAIN` 단계(pre-Frame-1)의 조기 원격 주입·`MH_ApplyQueued()` 스레드 정지·20ms `TH32CS_SNAPMODULE` 폴링**과 Excel의 App-V/C2R 모듈 검증·통합 문서 열기·안전모드 Resiliency 기동 플래그 해제 시점 간의 타이밍 경합임을 `v2.11.7..HEAD` 전수 대조로 규명. ① 숨김 `XLMAIN` 조기 주입을 전면 제거하고, `NUIDialog` 및 모달 대화상자(안전모드 권유·로그인·열기 진행 창)가 메인 프레임으로 오인되지 않도록 `IsOfficeMainFrameWindowClass`를 실제 문서 프레임(`XLMAIN`·`OpusApp`·`PPTFrameClass` 등)으로 엄격 제한, ② 실제 메인 프레임이 가시화되고 `SendMessageTimeoutW(hwnd, WM_NULL)` 응답으로 UI 스레드가 동기 기동을 마치고 유휴 메시지 펌프에 진입(Resiliency 기동 플래그 해제)했음이 확인된 뒤 **450ms 연속 안정화 + 1000ms 업타임**(기실행 5초 이상 창은 즉시 부착, 100ms 저부하 폴링·기동 중 모듈 스냅샷 0회)을 거쳐 단 1회 안전 부착(Zero-TLS `SRWLOCK` POD 테이블 적용) | `src/common/saeot_process_probe.h/.cpp`, `src/service/injector.cpp`, `tests/saeot_tests.cpp` |
| **100% 비동기 `PostMessageW` 전체 UI 캐시 플러시 (`NotifyOwnProcessWindowFontRefresh`)** | 지연 부착 시 `RedrawWindow`만 호출해 호버·갱신 영역만 부분 적용되던 `v2.11.7`의 시각 결함과, 동기 `SendMessageTimeoutW(WM_SETTINGCHANGE)`를 자식 창에 쏴 기동 중 재진입 위험을 만들던 `v2.11.9`의 문제를 모두 해소. 부착 직후(업타임 `< 2500ms` 제한 제거) 실제 가시 Office 메인 프레임과 자식 창(`NetUIHWND`·`EXCEL7` 등)에 **순수 비동기 `PostMessageW(WM_FONTCHANGE\|WM_THEMECHANGED\|WM_SYSCOLORCHANGE)` + `SWP_FRAMECHANGED\|SWP_ASYNCWINDOWPOS` + `RedrawWindow`(+ 300ms 후속 1회 패스)**만 송신해 타이틀바·리본·수식 입력줄·문서 복구 창·행/열 머리글·모든 워크시트 셀까지 100% 균일한 macOS FreeType 렌더링을 실 Excel 3단계 비교 스크린샷으로 검증(202/202 PASS, PE `.tls 0 [0]`, `/CETCOMPAT`, `ole32.dll` 0임포트) | `src/hook/dllmain.cpp`, `tests/saeot_tests.cpp` |

---

<a id="v2-12-2-beta-7"></a>
## 136. v2.12.2-beta.7 — Excel `16.0.20729+` 수식 입력줄 620회 무한 재귀 스택 오버플로 근본 해결 (`beta` 채널)

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **크래시 미니덤프·역어셈블리로 증명한 근본 원인 (`EXCEL.EXE ↔ RICHED20.DLL` 620회 무한 재귀)** | 문제 PC(`Windows 11 10.0.26100.9711`, `EXCEL.EXE 16.0.20729.20116`, 폰트 대체 `Malgun Gothic → Noto Sans KR Medium`·`SansSerif=Noto Sans KR` 활성)의 실시간 크래시 미니덤프와 역어셈블리를 대조해, `ntdll!__chkstk` (`+0x166447`) · `KERNELBASE!BaseFormatObjectAttributes` (`+0x78AE0`) · `ntdll!RtlpHpLfhSubsegmentDelayFreeListBatch` (`+0x833B6`)에서 반복 발생하던 `0xC0000005` 및 `OFFICE_MODULE_VERSION_MISMATCH`/안전모드 루프가 모두 **1020 KB 메인 스레드 스택을 620단계 재귀로 소진하는 단일 버그**임을 100% 입증. `saeot_hook64.dll` 부착 후 `WM_FONTCHANGE`가 기존 폰트 테이블을 비우면 수식 입력줄 동기화(`0x18BFD0`)가 사전 로드된 통합 문서 기본 폰트(`XLFONT.+0x52 = ANSI_CHARSET(0x00)`)로 `AddFontToTable` → `GdiFontInit` → `CreateFontIndirectW`를 호출하는데, ① 기존 `ResolveSubLogFontCharSet`이 `ANSI_CHARSET(0x00)`을 `DEFAULT_CHARSET(1)`로 덮어써 GDI `GetTextMetricsW`가 `tmCharSet=0xFE(254)`를 반환하고 Excel `GdiFontInit`이 이를 테이블 항목 `+0x52`에 기록, ② 직후 `ApplyFontToRichEdit` → `RICHED20::TxNotify` 재진입 시 `FindFontComparator`(`0x153040`)가 `0xFE != 0x00` 불일치로 매번 `-1`을 반환해 새 폰트 ID(`N+1 != [rbx+0B8h]`)를 무한 추가하며 스택 오버플로로 즉사하던 구조였음 | 포렌식 분석 (미니덤프 + `EXCEL.EXE 16.0.20729.20116`) |
| **전역 GDI `ResolveSubLogFontCharSet` 구체 문자셋 보존 (`ANSI_CHARSET` 포함 전 비-`DEFAULT` 문자셋)** | 기존 5종 CJK DBCS 문자셋에만 한정되었던 `ResolveSubLogFontCharSet`의 보존 대상을 **`DEFAULT_CHARSET`/`SYMBOL_CHARSET`/`OEM_CHARSET`을 제외한 모든 구체 요청 문자셋(`ANSI_CHARSET 0x00`·`HANGEUL_CHARSET 0x81`·`EASTEUROPE`/`RUSSIAN` 등)**으로 일반화해 대상 폰트가 해당 문자셋을 지원하면 원 요청 `lfCharSet`을 그대로 보존(`tmCharSet=0x00`, `0xFE` 오염 원천 차단, 미지원 시에만 `DEFAULT_CHARSET` 폴백). `CreateFontIndirectW/A/ExW/ExA`·`CreateFontW/A`뿐만 아니라 `GetStockObject`·`SystemParametersInfoW/A/ForDpi`·`GetThemeSysFont`·`GetThemeFont` 경로에도 일괄 적용 | `src/hook/gdi_hook.cpp`, `tests/saeot_tests.cpp` |
| **Office `GetTextFaceW` & `GetTextMetricsW` 메타데이터 패리티 훅 (`ApplyOfficeSubFontTextMetricsParity`)** | ① 기존 `conhost.exe` 전용이던 `GetTextFaceW` 원본 폰트명 패리티 훅(`Dispatch_GetTextFaceW_OrigParity`)을 Office Click-to-Run 프로세스에도 확대 적용해 Excel `GdiFontInit → CompareLogFont`가 첫 시도에서 즉시 일치 통과하도록 보장(5회 `ANSI/OEM/SYMBOL` 재시도 폴백 루프 제거, 내부 `ResolveGdiFont`·`ArmUniscribeFallbackCreateFontBypass`는 `ReentrancyGuard` 하에서 실제 대체 폰트 정상 인식), ② `SubHfontPolicyEntry`에 원본 `origCharSet`·`origPitchAndFamily`를 함께 기록하고 Office 전용 `GetTextMetricsW` 패리티 훅(`ApplyOfficeSubFontTextMetricsParity`)을 추가해 DBCS 원본→라틴 전용 대상이나 `FF_SWISS`→`FF_DONTCARE` 대체처럼 GDI 레벨 문자셋/패밀리가 달라지는 극단적 설정에서도 요청 `tmCharSet`·상위 패밀리 니블이 100% 일치하도록 보장(기하 메트릭 및 `TMPF_*` 비트 100% 보존, x64/x86 PE `.tls 0 [0]` · `/CETCOMPAT` · `ole32.dll` 0임포트, 203/203 PASS) | `src/common/saeot_safety.h/.cpp`, `src/hook/gdi_hook.cpp`, `tests/saeot_tests.cpp` |

---

<a id="v2-12-2-beta-8"></a>
## 137. v2.12.2-beta.8 — Office/Excel 절대 안정성 유지 + 새옷 렌더러 즉시 적용 최적화 (`~1~2초 → ~60~90ms`, `beta` 채널)

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **Post-Visible `WM_NULL` 유휴 게이트 안전 불변식 유지 & 인위적 대기 제거 (`EvaluateClickToRunReadiness`)** | `v2.12.2-beta.7`에서 문제 PC Excel `16.0.20729.20116`의 무크래시 정상 동작이 검증된 뒤 체감되던 `1~2초` 적용 지연을 근본 해소. ① `MsoSplash` 종료·실제 문서 메인 프레임(`XLMAIN`/`OpusApp`/`PPTFrameClass`, `NUIDialog`/안전모드/숨김 스텁/Startup Boost 엄격 배제) 가시화·`WM_NULL` 유휴 메시지 펌프 응답 확인(Resiliency 기동 플래그 해제 보장)·기동 중 `TH32CS_SNAPMODULE` 0회라는 핵심 안전 불변식을 100% 유지하면서, ② 과도했던 사후 대기 임계값(`visibleSettledMs >= 450ms` & `uptimeMs >= 1000ms`)을 **2회 이상 독립 `WM_NULL` 왕복 확인(`visibleSettledMs >= 50ms` & `uptimeMs >= 250ms`)**으로 정교화, ③ 이미 가시·유휴 `XLMAIN`을 띄운 2차 창이 백그라운드에서 닫히는 이전 Excel 프로세스(~2.3초 App-V 잔류) 종료를 불필요하게 기다리며 2초 이상 지연되던 병목을 제거 | `src/common/saeot_process_probe.h/.cpp`, `tests/saeot_tests.cpp` |
| **적응형 20ms 저부하 워커 & 첫 리페인트 우선 실행 (`ClickToRunGoldenWindowWaitWorker` · `DeferredInitThread`)** | ① `ClickToRunGoldenWindowWaitWorker`가 초반 3.0초 동안 `20ms` 주기로 저부하 `EnumWindows`+`WM_NULL` 폴링(이후 17.0초는 `100ms`, `IsOfficeStartupBoostPid`는 10회마다 1회 점검)하고 `TryInjectSinglePid` `fastClickToRun` 백오프도 `20ms`로 맞춰 창 표시 직후 `~60~90ms` 내 즉시 부착, ② `saeot_hook` `DeferredInitThread` 우선순위를 Office에서 `THREAD_PRIORITY_ABOVE_NORMAL`로 상향(이미 유휴 펌프 진입 후 부착이므로 App-V 기동 스레드 경합 0건), ③ `PurgeCorruptedOfficeFontBitmapCaches()` 디스크 스캔을 `MH_ApplyQueued()` + 첫 비동기 `RefreshCurrentProcessFontCachesIfNeeded()` 직후로 옮겨 화면 전환 지연 `0ms`를 달성하고 늦은 작업 창 후속 패스도 `300ms → 180ms`로 단축(x64/x86 PE `.tls 0 [0]` · `/CETCOMPAT` · `ole32.dll` 0임포트, 203/203 PASS) | `src/service/injector.cpp`, `src/hook/dllmain.cpp` |

---

<a id="v2-12-2-beta-9"></a>
## 138. v2.12.2-beta.9 — Office/Excel 0ms 첫 프레임 즉시 렌더링(Pre-Frame-1) 복원 + 60ms `WM_NULL` 폴백 통합 (`beta` 채널)

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **0ms Pre-Frame-1 골든 윈도우 + 60ms Post-Visible `WM_NULL` 하이브리드 게이트 (`EvaluateClickToRunReadiness`)** | `v2.12.2-beta.7`에서 실제 크래시 원인이 `ANSI_CHARSET → 0xFE` 수식 입력줄 620회 무한 재귀였음이 100% 규명·해결됨에 따라, 전환 딜레이를 완전히 0ms로 없애는 하이브리드 부착 게이트 구축. ① **1차(0ms Pre-Frame-1)**: `MsoSplash` 종료 + 숨김 정품 메인 프레임(`XLMAIN`/`OpusApp`/`PPTFrameClass`, `NUIDialog` 제외) 생성 + 전체 렌더링 모듈 스택(`dwrite.dll`+`mso.dll`+`gdiplus.dll`+[`oart.dll`]+`uiautomationcore.dll`/`gfx.dll`) 로드 완료 직후(첫 프레임 표시 ~200~350ms 전) 부착해 타이틀바·리본·수식 입력줄·머리글·셀·상태 표시줄까지 첫 픽셀부터 macOS FreeType으로 렌더링(숨김 메인 프레임 생성 전 초기 App-V·스플래시 구간에는 `TH32CS_SNAPMODULE` 0회, Startup Boost·닫기 잔류·300ms 단기 전달 스텁 가드 100% 유지), ② **2차(60ms Post-Visible 폴백)**: Startup Boost에서 깨어난 창이나 스플래시가 `ShowWindow`까지 유지된 경우에는 `beta.8`의 `WM_NULL`-idle(`>= 50ms` & `>= 250ms` 업타임) 폴백으로 매끄럽게 보완 | `src/common/saeot_process_probe.h/.cpp`, `tests/saeot_tests.cpp` |
| **Pre-Frame-1 무깜빡임 초기화 (`DeferredInitThread`)** | `DeferredInitThread`가 부착 전후 가시 Office 메인 프레임 존재 여부를 판별(`HasVisibleOfficeMainFrameInCurrentProcess`)해, Pre-Frame-1으로 첫 화면 표시 전에 이미 훅이 장착된 경우에는 불필요한 180ms 후속 `WM_FONTCHANGE`/`WM_THEMECHANGED` 재갱신 깜빡임을 생략하고 Post-Visible 폴백 부착 시에만 후속 캐시 플러시를 실행(x64/x86 PE `.tls 0 [0]` · `/CETCOMPAT` · `ole32.dll` 0임포트, 203/203 PASS) | `src/hook/dllmain.cpp` |

---

<a id="v2-12-2-beta-10"></a>
## 139. v2.12.2-beta.10 — JetBrains IDE 업데이터(`SwingUpdaterUI`) 및 Java Swing / JBR 외부 FreeType 렌더링 근본 해결 (`beta` 채널)

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **외부 번들 FreeType 훅 레이어 신설 (`freetype_hook.h/.cpp`, `saeot_external_freetype.h`)** | JetBrains IDE 패치 업데이터(`com.intellij.updater.Runner` / `SwingUpdaterUI`), JetBrains IDEs, Android Studio 및 OpenJDK Swing 앱이 GDI `ExtTextOutW`/DirectWrite를 거치지 않고 번들 `jbr\bin\freetype.dll`(`fontmanager.dll` → `FT_Load_Glyph` / `FT_Render_Glyph` / `FT_Outline_Get_Bitmap`)로 직접 텍스트를 렌더링해 새옷이 적용되지 않던 근본 원인을 해결. `freetype.dll`·`freetype6.dll`·`libfreetype-6.dll`을 초기·지연 로드(`LdrRegisterDllNotification` + `LoadLibraryExW` + 모듈 참조 유지) 모두에서 후킹해 ① 설정된 힌팅 모드(기본 언힌티드) 및 `FT_LOAD_NO_BITMAP`(굴림/돋움/SimSun EBDT 비트맵 억제, `FT_LOAD_NO_SCALE`/컬러/비트맵 전용 폰트 보존), ② 호스트 `freetype.dll` 자체 함수(`FT_Outline_EmboldenXY`/`FT_Outline_Translate`) + 윤곽 와인딩 정규화(`NormalizeOutlineWindingForEmbolden`)를 이용한 macOS 광학 스템 다크닝(외부 `FT_Face`와 정적 FreeType 미혼용, FreeType 2.x ABI 검증), ③ `FT_Render_Glyph` 및 JBR 다중 서브픽셀 `FT_Outline_Get_Bitmap` 비트맵에 macOS 광학 대비 LUT 적용(그레이스케일 모드에서는 LCD 3채널 색수차를 100% 제거한 균일 그레이스케일 변환, Classic LCD RGB/BGR은 `FT_LCD_FILTER_LIGHT` + 채널 정렬 유지, 명시적 1비트 `FT_RENDER_MODE_MONO`는 비-AA 파이프 오염 방지를 위해 그대로 통과) | `src/common/saeot_external_freetype.h`, `src/hook/freetype_hook.h/.cpp`, `src/hook/hook_state.h/.cpp`, `src/hook/dllmain.cpp`, `CMakeLists.txt` |
| **Java AWT `GASP` 1비트 강제 해제 (`PatchJavaFontSmoothingSpi`)** | 새옷이 `FE_FONTSMOOTHINGSTANDARD`를 설정하면 OpenJDK `awt.dll`(`WDesktopProperties`)이 `awt.font.desktophints`를 `VALUE_TEXT_ANTIALIAS_GASP`로 내려 `arial.ttf` 등 `gasp` 테이블(9–17px `GRIDFIT` 전용) 폰트에서 Java2D 알파 블렌딩 자체를 끄고 1비트 모노크롬으로 강제하던 문제를 규명. `awt.dll`이 로드된 Java 프로세스 한정(비-Java 앱 무영향, `AliasedMono`/`WindowsNative` 제외)으로 `SystemParametersInfoW/A(SPI_GETFONTSMOOTHING/SPI_GETFONTSMOOTHINGTYPE)`에 `FE_FONTSMOOTHINGCLEARTYPE`을 응답해 Java2D가 모든 폰트·크기에서 8비트 안티앨리어싱 파이프라인을 선택하도록 유도하고, 실제 글리프는 `freetype_hook`이 색수차 없는 macOS 그레이스케일(또는 설정된 Light LCD)로 렌더링 | `src/hook/gdi_hook.cpp`, `src/common/saeot_external_freetype.h` |
| **CUI `java.exe` 10초 백오프 버그 수정 & JetBrains 업데이터 조기 주입 (`IsInteractiveJavaUiCommandLine`)** | ① `ScanAndInjectNewGuiProcesses`가 아직 `awt.dll`을 로드하지 않은 CUI `java.exe`에 `attempts=1` + 10초 백오프를 찍어 직후 `SunAwtFrame` 창이 떠도 WinEvent 주입이 10초간 차단되던 버그를 `deferredCount` 분리(백그라운드 스윕만 10초 유예, 창/GUI 프레임워크 감지 시 0ms 즉시 기상)로 수정, ② `IsInteractiveJavaUiCommandLine`/`IsInteractiveJavaUiPid`를 추가해 JetBrains 패치 업데이터(`com.intellij.updater.Runner`·`-Dswing.defaultlaf=`·`-Didea.updater.log=`·`patch-update\jre\bin\java.exe`)를 ETW `ProcessStart`·`CreateProcessW` 단계(`t≈10ms`, `awt.dll`/`freetype.dll` 로드 전)에서 즉시 조기 주입하고 헤드리스 CLI(`-Djava.awt.headless=true`·`-version`·Gradle·Maven·JPS 컴파일러)는 완전 제외(x64/x86 PE `.tls 0 [0]` · `/CETCOMPAT` · `ole32.dll` 0임포트, 207/207 PASS, Rider JBR 25 무플래그 실창 전후 육안 검증 완료) | `src/common/saeot_config.h/.cpp`, `src/common/saeot_process_probe.h/.cpp`, `src/service/injector.cpp`, `src/hook/process_hook.cpp`, `tests/saeot_tests.cpp` |

---

<a id="v2-12-2-beta-11"></a>
## 140. v2.12.2-beta.11 — 고정폭(Monospace) 폰트 사과 문자(``) 등 2배 폭 쏠림(Notepad) & Windows Terminal 캐럿 누적 이탈 근본 해결 (`beta` 채널)

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **고정폭 TrueType/Variable/TTC 섀도우 폰트 1셀 등방성 피팅 & 좌우 대칭 센터링 (`DetectMonospaceCellAdvance` · `ScaleBuiltGlyphForMonospace`)** | 기존 `AugmentTrueTypeBufferWithSaeotSymbols`가 호스트 폰트의 고정폭 여부를 무시하고 `ScaleBuiltGlyph(sym, hostUpem / 1000.0f)`로 비례 폭(`0.82~1.02 em`, 예: `Jetendard` 600셀에 `=820`, `D2Coding`/`GulimChe` 500셀에 `=820`, `Consolas` 1126셀에 `=1679`·`advMax=2089`)을 그대로 주입하던 근본 원인을 수정. ① `hmtx` ASCII 대표 문자(`A,M,W,i,l,I,0,a,e,m`) 실측으로 순수 라틴 고정폭과 CJK 1:2 고정폭을 `post.isFixedPitch` 누락 여부와 무관하게 정확 판별(`DetectMonospaceCellAdvance`), ② 고정폭 페이스에 추가되는 모든 새옷 기호(``·`⌘`·`⌥`·`⇧`·`⌃` 등)를 `advanceWidth == monoCellAdv`로 고정하고 윤곽이 셀 폭 90%를 초과하면 등방성 비율 축소·수평 정중앙(`lsb ≈ rsb`, 오차 `≤ 1` 디자인 유닛)·캡하이트 중앙선 기준 광학 수직 정렬(`ScaleBuiltGlyphForMonospace`)해 Notepad `riched20.dll`의 DirectWrite GDI 호환 배치에서 2셀 폭(`20px`/`16px`)으로 튀며 좌측 쏠림되던 현상과 Windows Terminal `AtlasEngine`의 1셀 그리드 대비 글리프 배치 폭 초과(`+3.5~5.1px`/글자)로 인한 캐럿 누적 이탈을 동시에 해소, ③ `gulim.ttc`(`Gulim`+`GulimChe`)·`msgothic.ttc`(`MS Gothic`+`MS PGothic`) 등 혼합 TTC에서 비례 페이스(`0.82 em`)와 고정폭 페이스(정확한 1셀)에 별도 GID 변형을 부여하고 `hhea.advanceWidthMax`가 비례 폭으로 팽창하지 않도록 보호, ④ `sym_fonts`(v6)·`ebdt_cache`(v5)·`unhint_cache`(v4) 캐시 솔트를 상향해 업그레이드 즉시 자동 재생성 | `src/common/saeot_symbols_font.h/.cpp`, `src/common/saeot_config.cpp` |
| **미증강/OTF 고정폭 DirectWrite 폴백 1셀 스케일링 (`ComputeMonospaceDWriteFallbackScale`) & GDI/Uniscribe 패리티** | ① OTF/CFF 고정폭 폰트 등 `sym_fonts` 미증강 폰트가 DirectWrite `MapCharacters`/`MapCharacters1`으로 `"Saeot Symbols"`나 비례 섀도우 폰트(`Segoe UI`·`Sans Serif Collection` 등)에 폴백할 때도 호스트 고정폭 1셀 비율(`monoRatio / symRatio`, `ComputeMonospaceSymbolFallbackScale`)을 계산해 `*scale`에 자동 반영(연속된 기호의 원래 폭이 서로 다르면 런 경계를 분할해 각각 정확한 1셀 유지), ② GDI/Uniscribe(`ExtTextOutW`·`ScriptPlace`·`ScriptStringAnalyse`·`GetCharWidth*`·`GetCharABCWidths*`·`GetTextExtent*`)가 `hasAugmentedSfnt` 호스트의 1셀 피팅 글리프를 우선 사용하고 미증강 고정폭 폴백 시에도 동일한 1셀 스케일링·중앙 정렬을 적용(`ResolveUpgradedSaeotSymbolFaceAndGlyph` · `ComputeGdiMonospaceSymbolFitScale`, x64/x86 PE `.tls 0 [0]` · `/CETCOMPAT` · `ole32.dll` 0임포트, 신규 `Test 23` 포함 **214/214 PASS**) | `src/hook/dwrite_hook.cpp`, `src/hook/gdi_hook.cpp`, `tests/saeot_tests.cpp` |

---

<a id="v2-12-2"></a>
## 141. v2.12.2 — 정식 릴리스 (`beta.1`~`beta.11` 통합 + Windows Terminal `wt.exe` + PowerShell 5.1 `PSReadLine 2.0.0` 캐럿 누적 이탈 근본 해결)

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **Windows Terminal + PowerShell 5.1(`PSReadLine 2.0.0`) 캐럿 누적 이탈 근본 원인 규명 & 초경량 Console-Only 보정 (`saeot_psreadline_compat.h` · `psreadline_hook.h/.cpp`)** | `v2.12.2-beta.11`에서 고정폭 폰트 글리프 폭과 Notepad 2배 폭 쏠림을 해소한 뒤에도 **Windows Terminal(`wt.exe`) + Windows PowerShell 5.1(`powershell.exe`)** 조합에서만 ``(`U+F8FF`) 등 macOS 특수문자 입력 시 캐럿이 입력 글자 수만큼 오른쪽으로 누적 이탈(`a×10` → 10칸 공백 뒤 캐럿)하던 현상을 ConPTY 바이트 스트림 추적 및 `Microsoft.PowerShell.PSReadLine.dll` (`2.0.0`, `10.0.26100.*`) IL 역어셈블리로 완전 규명. Windows 11 내장 `PSReadLine 2.0.0`의 `PSConsoleReadLine.LengthInBufferCells(char c)` 오프셋 `+0x10F..+0x120`에 `(c == 0x2189 \|\| (c >= 0xFFE0 && c <= 0xFFE6))` 대신 **`(c >= 0x2189 && c <= 0xFFE6)`**로 컴파일된 서비싱 버그가 존재해, `cmd.exe`·`pwsh.exe`(`PSReadLine 2.4.5`)·`OpenConsole.exe`(ConPTY)는 모두 1셀로 배치하는 `U+F8FF`/`U+2318`/`U+2325`/`U+21E7`/`U+2303` 등을 `PSReadLine 2.0.0`만 2셀로 계산해 `SetConsoleCursorPosition` 시 `<ESC>[1C`, `<ESC>[2C`, … 우측 이동을 직접 출력하고 있었음. ① 대화형 `powershell.exe` 세션(`IsInteractiveWinPowerShellCommandLine`로 `-Command`/`-File`/`-EncodedCommand`/`-NonInteractive`/`-WindowStyle Hidden`/스크립트·`pwsh.exe` 엄격 배제)에만 **FreeType·GDI·DirectWrite·D2D·GDI+·Titlebar 훅을 단 1개도 설치하지 않는 초경량 Console-Only 모드**로 진입해 `kernelbase.dll` 콘솔 커서/버퍼 훅 5종만 설치, ② CLR 메모리 매핑(`VirtualQuery` + `K32GetMappedFileNameW`)에서 19바이트 버그 IL 시그니처(`BufferContainsPsReadLine200WidthBug`)를 지연 검증해 수정된 `PSReadLine 2.1+/2.4.5+`에서는 자동 영구 패스스루, ③ `SetConsoleCursorPosition` 호출 시 실시간 `ReadConsoleOutputW`의 실제 `COMMON_LVB_LEADING_BYTE` 셀 폭과 `ComputePsReadLine200BuggyCellWidth` 차이를 대조(`RemapPsReadLine200CursorCoord`)해 단일 행·한글 혼용·좌우 화살표·Backspace·자동 줄바꿈·명시적 연속 행(`>> `)까지 오차 0셀로 정확히 재매핑(호스트가 실제로 2셀을 점유하는 CP949 `conhost.exe` 등에서는 자동 무간섭, `Test 24` 실 ConPTY 종단간 검증 및 `wt.exe` 10× `` 실창 전후 육안 검증 완료) | `src/common/saeot_psreadline_compat.h`, `src/hook/psreadline_hook.h/.cpp`, `src/common/saeot_config.h/.cpp`, `src/common/saeot_process_probe.h/.cpp`, `src/hook/hook_state.h/.cpp`, `src/hook/dllmain.cpp`, `src/hook/process_hook.cpp`, `src/service/injector.cpp`, `CMakeLists.txt`, `tests/saeot_tests.cpp` |
| **정식 릴리스 `v2.12.2` 통합 검증 (`master` 승격)** | `v2.12.2-beta.1`~`beta.11` 전 개선 사항(Excel `16.0.20729+` 620회 무한 재귀·0ms Pre-Frame-1 부착·32비트 안티앨리어싱 폰트 드롭다운·Office Startup Boost 보호, JetBrains IDE 업데이터/Java Swing 외부 `freetype.dll` 훅·AWT GASP 해제, 고정폭 1셀 대칭 기호 피팅, PowerShell 5.1 `PSReadLine 2.0.0` 캐럿 이탈 보정)을 정식 `v2.12.2`로 통합 배포. x64/x86 Release 빌드 통과, `saeot_hook64.dll`·`saeot_hook32.dll` PE 불변식(`.tls == 0 [0]`, `/CETCOMPAT`, `ole32.dll` 0임포트) 검증 완료, 신규 `Test 24` 포함 **220/220 PASS** | `VERSION`, `README*.md`, `docs-site/*`, `docs/06-changelog-and-worklog.md` |

---

<a id="v2-12-3"></a>
## 142. v2.12.3 — `conhost`·`wt+cmd`·`Notepad++` 서브워드 편집/이동, 최대화 타이틀바 위치 보정 & 설정 창 상시 깊이 그림자

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **`conhost.exe` 및 `wt.exe + cmd.exe` 서브워드 편집 수정 (`SendDirectDeleteSteps` · `TrimConsoleTrailingPadding`)** | `conhost.exe`(`ConsoleWindowClass`) 및 `wt.exe + cmd.exe`(`CASCADIA_HOSTING_WINDOW_CLASS`/`TermControl`)에서 서브워드 삭제(`Trigger+Backspace`/`Delete`)가 기존 `Shift+Arrow × N + VK_BACK` 경로를 타며 `conhost` Mark Mode 선택 진입 또는 `cmd.exe` `ReadConsoleW` 선택 미지원으로 동작하지 않던 문제를 해결. ① `IsConsoleOrTerminalFocus`로 콘솔/터미널 표면을 판별해 삭제 시 `Shift+Arrow` 없이 정확한 글자 수만큼 `VK_BACK`/`VK_DELETE`를 직접 전송(`SendDirectDeleteSteps`), ② 콘솔 UIA 라인(`ExpandToEnclosingUnit(Line)`) 끝에 채워진 80~120열 빈 스크린 버퍼 공백을 `TrimConsoleTrailingPadding`으로 커서 우측부터 제거해 줄 끝에서 전방 이동/삭제 시 빈 칸으로 폭주하지 않도록 보호 | `src/common/saeot_mac_input.h/.cpp`, `src/service/mac_input_engine.cpp` |
| **`Notepad++` (`Scintilla`) 네이티브 서브워드 이동 및 편집 지원 (`TrySubwordViaScintilla` · `ComputeEncodedSubwordByteTarget`)** | `Notepad++`의 `Scintilla` 컨트롤이 Win32 `Edit`·UIA `TextPattern`·TSF를 구현하지 않아 서브워드 이동·편집이 모두 실패하던 공백을 해소. ① `RefreshFocusCacheOnWorker`에서 `IsScintillaClass`를 즉시 편집 가능 컨트롤로 인식해 Alt/CapsLock/RightCtrl 전 트리거 키에서 정상 개입, ② 포인터를 전혀 쓰지 않는 공식 `SCI_*` Win32 메시지(`SCI_GETCURRENTPOS`/`SCI_GETANCHOR`/`SCI_GETCHARAT`/`SCI_GOTOPOS`/`SCI_SETSELECTION`/`SCI_DELETERANGE`/`SCI_CLEAR`/`SCI_WORDPART*` 등)로 x64·x86·ARM64·폰트 훅 제외 여부와 무관하게 UTF-8 한글/CamelCase/약어/기호·ANSI·Shift 선택·Undo 보존 삭제·줄 경계 이동·다중 커서 편집을 100% 네이티브 속도로 구현 | `src/common/saeot_mac_input.h/.cpp`, `src/service/mac_input_engine.cpp` |
| **`Notepad++` 최대화 창 타이틀바 텍스트 위치 오류 근본 수정 (`saeot_titlebar_layout.h` · `titlebar_hook.cpp`)** | ① `ComputeCaptionTextRect`가 최대화 창에서도 `outRect.bottom = extRc.top + min(topChromeH, capBtnH + 1)`을 사용해, `HMENU` 메뉴바가 있는 창(`Notepad++` 등)에서 `winRc.top`의 음수 오프셋(`-11px` @ 144 DPI)만큼 오버레이 높이가 34px→45px로 팽창해 타이틀 텍스트가 아래 메뉴바 위로 밀려 내려오던 버그를 `ComputeMaximizedAwareCaptionBottom(winRc.top, extRc.top, clientOrigin.y, capBtnRc.bottom, capBtnH)`으로 수정(실측 `max_hmenu_native` `X=36, Y=11` 대비 `X=36, Y=11`, **0px 오차** 달성), ② `ComputeCaptionLeftPad`로 최대화 좌측 여백을 DPI 비례 보정, ③ `ScopedOverlayDpiContext`(PMv2) 안에서 `PhysicalToLogicalPointForPerMonitorDPI`를 호출해 System-Aware 창(`Notepad++`)이 혼합 DPI 모니터에서 최대화될 때 좌표가 엉뚱한 논리 좌표로 튀던 버그를 `ShouldConvertDwmExtRectWithP2L`로 차단하고 최대화 지연 `extRc` 폴백에 `MONITORINFO::rcWork` 앵커링 적용 | `src/common/saeot_titlebar_layout.h`, `src/hook/titlebar_hook.cpp`, `CMakeLists.txt` |
| **설정 창 컨텐츠 영역 깊이 그림자 상시 표시 (`MainWindow.xaml` · `MainWindow.xaml.cpp`)** | 스크롤 시(`VerticalOffset > 0`)에만 나타나던 컨텐츠 뷰포트 그림자를 상시 표시로 개편. ① `PageViewportFrame` 최상단에 14px 순수 섀도우 잉크 그라데이션 `ViewportTopDepthShadow`를 신설(첫 카드·탭 헤더를 가리지 않으면서 타이틀바와의 깊이 차이를 상시 표현, Minimal 내비게이션 시 `CornerRadius` 자동 동기화), ② 좌측 `ViewportLeftDepthShadow`(12px) 보강 및 하단 깊이 그림자(`kAlwaysOnBottomShadowOpacity = 0.58`, 스크롤 여유 존재 시 `1.0`으로 심화)를 전 페이지(`EBDT`/`진단` 포함)에 상시 적용. x64/x86·WinUI 3 트레이 빌드 통과, PE `.tls 0 [0]` · `/CETCOMPAT` · `ole32.dll` 0임포트, 신규 `Test 25` 포함 **224/224 PASS** | `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.cpp`, `tests/saeot_tests.cpp`, `VERSION` |

---

<a id="v2-12-4-beta-1"></a>
## 143. v2.12.4-beta.1 — 멀티 모니터(듀얼·트리플·쿼드·N대) · 하이브리드 P/E 코어 성능 저하 & Windows 11 설정(디스플레이) 진입 불능 근본 해결 (`beta` 채널)

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **Windows 11 설정(`SystemSettings.exe`) / 셸 XAML 호스트 안전 프로파일 & 디스플레이 브로커 필수 제외** | Intel 12세대 하이브리드(P+E 코어) + 듀얼(2K+4K)/멀티 모니터 Windows 11 환경에서 `설정 → 시스템 → 디스플레이` 진입 시 `SettingsHandlers_Display.dll` 동적 로드 및 77+ 스레드 XAML/D2D 컴포지터와 훅이 경합해 정지·진입 불능이 발생하던 근본 원인을 해결. ① `IsWindowsShellXamlSystemAppName` / `IsCurrentProcessWindowsShellXamlHost`를 신설해 `SystemSettings.exe`·`ApplicationFrameHost.exe`·`ShellHost.exe`·`ShellExperienceHost.exe`·`StartMenuExperienceHost.exe`·`SearchHost.exe`·`TextInputHost.exe`·`Widgets.exe`·`WidgetService.exe` 및 XAML AppContainer 호스트에서 GDI/DirectWrite/GDI+ macOS 폰트 렌더링은 100% 유지하되 `d2d1.dll`·인라인 `LoadLibraryExW`(공식 `LdrRegisterDllNotification` 유지)·`CreateProcess*`·`Titlebar` 훅을 제외, ② GUI 서브시스템 헤드리스 설정/디스플레이 브로커 4종(`SystemSettingsBroker.exe`·`SystemSettingsAdminFlows.exe`·`SystemSettingsRemoveDevice.exe`·`DisplaySwitch.exe`)을 `IsMandatoryExcludedProcess` 및 기본 내장 제외 목록에 추가 | `src/common/saeot_config.cpp`, `src/common/saeot_process_probe.h/.cpp`, `src/hook/dllmain.cpp` |
| **D2D/DirectWrite 런타임 vtable 훅 교착 제거 & 로더락 드레인 (`WaitForOsLoaderLockDrain`)** | ① `d2d_gdiplus_hook.cpp`(`ConfigureAndHookRenderTarget`, `HookD2DDeviceOnce`, `HookD2DFactoryOnce`)와 `dwrite_hook.cpp`(`HookLocalFontFileLoaderIfNew`, `HookFontFaceVTableIfNew`, `HookFontFallbackVTableIfNew`, `HookTextFormatVTableIfNew`, `HookTextLayoutVTableIfNew`)에서 내부 뮤텍스를 유지한 채 `MH_ApplyQueued()`/`MH_EnableHook()`(내부 `SuspendThread`)를 호출하던 잠재 교착을 제거해 반드시 뮤텍스 해제 후 일괄 커밋하고 직전 `WaitForOsLoaderLockDrain()`(`ntdll!LdrLockLoaderLock` 드레인)을 수행, ② `TagCreateMonParams0`가 `HMONITOR` 유효성을 원본 `CreateMonitorRenderingParams`로 먼저 검증하도록 보강해 N대 모니터 핫언플러그 시 OS 에러 코드 보존, ③ `IsSystemOrNullFontCollection`의 2ns 빠른 거절(`famCount < 20`) + 32슬롯 캐시 + `includeDownloadableFonts=TRUE` 제거 및 로컬 OS 폰트 15ns 0-테이블-리드 캐시 히트 경로(`ExtractFontFaceToFreeType` 스택 `fvar` 해시)로 DirectWrite RPC 폭주 제거 | `src/hook/hook_state.h/.cpp`, `src/hook/d2d_gdiplus_hook.cpp`, `src/hook/dwrite_hook.cpp` |
| **임의 N대 멀티 모니터(듀얼·트리플·쿼드·6대+) `Avalon.Graphics` & `WM_DISPLAYCHANGE` 스톰 제거** | ① `EnumerateTargetAvalonDisplays`를 `EnumDisplayMonitors` + `GetMonitorInfoW(MONITORINFOEXW)` 기반으로 확장해 DisplayLink·MST·비연속 인덱스 포함 임의 대수 모니터를 모두 열거(어댑터 64·레지스트리 128), ② `[Avalon] Displays` 백업/복구 버퍼를 4,096자로 확대하고 `ContainsDisplayTokenInCsv` 정확한 쉼표 토큰 비교로 `DISPLAY1`↔`DISPLAY10` 부분문자열 오매칭 버그 수정, ③ `TrayBackend.cpp`의 `WM_DISPLAYCHANGE` 400ms 동기 `BroadcastSystemFontRefresh`(7× `SendMessageTimeoutW(HWND_BROADCAST)`)를 1,500ms 코얼레싱 디바운스 + `NotifyDisplayChanged()` + 비동기 `SyncAvalonDisplaysForTopologyChange`(`SPIF_SENDCHANGE`/`HWND_BROADCAST` 0회)로 교체해 디스플레이 설정 진입·해상도/DPI/모니터 연결 전환 시 전역 프리징 완전 제거 | `src/common/saeot_safety.h/.cpp`, `src/ui/TrayBackend.cpp` |
| **`SRWLOCK` 공유 읽기 글리프 캐시(모니터 대수 연동 자동 확장) & 온디맨드 폰트 카탈로그** | ① `MacOSFreeTypeEngine`의 단일 배타 `m_mutex` + `std::list` LRU 스플라이스를 **`SRWLOCK` 공유 읽기 캐시**(`m_glyphCacheLock` + `m_faceCacheMeta` + `m_cacheConfig` + `m_cacheBlender`, 엄격한 `m_mutex → m_glyphCacheLock` 락 순서, 12.5% 배치 축출)로 개편하고 `GetTickCount64()` 15ms 버킷 기반 0-dirty-write 갱신으로 20스레드 P/E 코어 L1 캐시라인 바운싱 제거, ② `ComputeRecommendedGlyphCacheCapacity(monitorCount)`(`1→8,192`, `2→12,288`, `3→16,384`, `4→20,480`, `7+→32,768`) 및 `RefreshDisplayTopologyCapacity()`를 도입해 `displayEpoch` 변경 시 워밍 글리프를 비우지 않고 용량만 탄력 조정, ③ `EnsureCatalogLoaded`의 300+ 전체 폰트 15영역 cmap 프로브를 제거하고 `GetInstalledFontUnicodeRegions` 온디맨드 단일 폰트 프로브(활성 `FindFamilyName` 대체 훅에 속지 않는 `familyMatchesAnyTarget` + `GetFontFamily` 폴백 포함) 및 `EnsureAllCatalogRegionsLoaded`(설정 UI/CLI 전용)로 분리해 모든 후킹 프로세스 UI 스레드 초기 지연 대폭 단축 | `src/engine/macos_freetype_engine.h/.cpp`, `src/hook/hook_state.cpp`, `src/common/saeot_font_sub.cpp` |
| **전역 UIA 포커스 훅 제거 & 서비스 스냅샷/프로세스 경로 캐싱 최적화** | ① `mac_input_engine.cpp`의 상시 전역 `IUIAutomation::AddFocusChangedEventHandler`를 제거(Windows 11 XAML/Chromium/Explorer 전역 접근성 트리 강제 활성화 및 디스플레이 설정 응답 지연 해소)하고 `IUIAutomation`을 지연 초기화(서브워드 활성 + Alt 누름 + 비-셸 XAML 앱 한정)로 전환, ② `saeot_mac_input.cpp` 안티치트/게임 스캔에 PID별 경로 캐시 추가, ③ `service/main.cpp`·`injector.cpp`의 `EVENT_OBJECT_SHOW`/`EVENT_SYSTEM_FOREGROUND` 정착 PID 조기 스킵, 3초 트리 스캔 스로틀링, 헤드리스 `conhost`/`dllhost`/`msiexec` 백오프 및 백그라운드 폴백 스윕 주기 완화(`500ms→2.5s`, `2s→5s`, `10s→15s`). 신규 `Test 26` 포함 **229/229 PASS** | `src/service/mac_input_engine.cpp`, `src/common/saeot_mac_input.cpp`, `src/service/main.cpp`, `src/service/injector.cpp`, `tests/saeot_tests.cpp`, `VERSION` |

---

<a id="v2-12-4-beta-2"></a>
## 144. v2.12.4-beta.2 — 언인스톨러 무동작 근본 수정 & 모니터별 상이한 DPI(혼합 DPI) 멀티 모니터 개선 (`beta` 채널)

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **언인스톨러 무동작(`taskkill` 자기 종료) 근본 해결 & 제거 신뢰성 강화** | Windows `프로그램 및 기능`(설정 → 앱)에서 제거 시 `saeot_setup.exe /UNINSTALL`이 `%TEMP%`로 스테이징한 **`saeot_tray.exe --setup-wizard --uninstall`**을 실행하는데, `PerformSystemUninstall` 15% 단계에서 호출하던 `saeot_cli.exe uninstall --from-setup` → `StopRunningDaemons()`가 **`taskkill /F /IM saeot_tray.exe`**를 실행해 **제거 마법사 본인을 즉시 강제 종료(exit code 1)**시켜 레지스트리(`Uninstall\saeot`)·바로가기·PATH·데이터 폴더·프로그램 파일이 단 하나도 제거되지 않던 치명적 버그를 해결. ① `PerformSystemUninstall`에서 외부 `saeot_cli.exe` 호출을 완전 제거하고(구버전 설치 PC에서 신버전 `saeot_setup.exe`로 제거해도 안전), 긴급 중지(`TriggerEmergencyKill`)·위저드 보호 프로세스 종료(`StopExistingSaeotProcessesExceptSelf`)·예약 작업/레거시 작업 삭제·EBDT/Unhint 캐시 정리·순정 폰트/아이콘 복원을 전부 인프로세스로 직접 실행, ② `StopExistingSaeotProcessesExceptSelf`와 `saeot_cli.exe`(`StopRunningDaemons`) 모두 `QueryProcessCommandLineW` + `IsSetupWizardCommandLine`으로 `--setup-wizard` 프로세스를 엄격 보호, ③ `CopyWinUiRuntimeForUninstallToDir`에서 `saeot_setup.exe`(28MB)·`*.old.*`·`*.bak.*` 스테이징 제외(`IsSetupUninstallTempExcludedFile`), `SchedulePostExitUninstallCleanup` 6회 재시도 루프, `%TEMP%` 스테이지 정리 재시도, 비정상 종료 시 `exitCode=1` 기본값(`winmain.cpp`), 손상 설치로 WinUI 3 UI 기동 실패 시 `MessageBoxW` 직접 제거 폴백 추가 | `src/setup/setup_core.h/.cpp`, `src/setup/main.cpp`, `src/cli/main.cpp`, `src/ui/winmain.cpp` |
| **모니터별 상이한 DPI(혼합 DPI) 크로스 모니터 타이틀바 드래그 & 워치독 보강 (`titlebar_hook.cpp`)** | ① `UpdateTitlebarForWindow`의 `WM_DPICHANGED` 분기가 `EnterNativeHandoff(hwnd, false, ...)`로 `inSizeMove`를 초기화해 드래그 중 2K(100%)↔4K(150%/200%) 모니터를 넘나들 때 동기 추적과 `WM_EXITSIZEMOVE` 정리가 끊기던 버그 수정(`keepInSizeMove = (triggerMsg == WM_DPICHANGED)`), ② `HandleInteractiveDragStep`이 매 프레임 `ResolveWindowPhysicalMonitorDpi(hwnd)`를 비교해 `WM_DPICHANGED`를 받지 않는 System-Aware(`Notepad++` 등)·DPI-Unaware 창이 서로 다른 DPI 모니터 경계를 넘을 때도 즉시 `QuickFrame` 핸드오프 후 새 모니터의 물리/논리 앵커(`dragAnchorLog/Phys/Dpi`, `dragScaleLogToPhys`)를 재보정, ③ `OverlayWndProc` `kWatchdogTimerId`에 `liveMonDpi != st.lastDpi` 감지를 추가해 `Win+Shift+화살표` 이동 및 디스플레이 설정 실시간 배율 변경 시에도 즉시 새 DPI로 재렌더링 | `src/hook/titlebar_hook.cpp` |
| **혼합 DPI 보조 모니터 WinUI 테마 폰트 크기·GDI+ 렌더링·WinUI 3 설정/설치 창 대응** | ① `ComputePerMonitorMetricFontHeight` 및 `ResolveThemeDcDpi`를 도입해 `GetThemeSysFont`(`OpenThemeDataForDpi`)·`GetThemeFont`가 주 모니터 `GetDpiForSystem()`/`GetDeviceCaps(LOGPIXELSY)`로 보조 4K/2K 모니터 폰트 크기를 왜곡하던 문제 수정(윈도우 DC는 `GetDpiForWindow(WindowFromDC)`, `explicitDpi == 0`은 원본 `lfHeight` 비례 스케일링으로 모니터별 정확한 DPI 보존), ② `d2d_gdiplus_hook.cpp`에 `IsGdiPlusDpiCompatibleWithDc`를 추가해 주 모니터와 DPI가 다른 보조 모니터의 GDI+ 창(`GetDpiForWindow` == `gpDpi`, `GetDeviceCaps` == 주 모니터 DPI)이 불일치 오판으로 ClearType으로 빠지던 문제 해소(프린터·비등방성 표면 차단 유지), ③ `MainWindow`·`SetupWindow`의 `XamlRoot.Changed`에서 `PreferredMinimumWidth/Height`를 현재 모니터 DPI에 맞춰 동적 갱신(`UpdateMinWindowSizeForCurrentDpi`)하고 설정 창을 다른 DPI 모니터로 이동할 때 실시간 FreeType 미리보기 비트맵(`RefreshLivePreviewBitmap`)도 즉시 선명하게 재렌더링. 신규 `Test 27` 포함 **232/232 PASS** | `src/common/saeot_titlebar_layout.h`, `src/hook/gdi_hook.cpp`, `src/hook/d2d_gdiplus_hook.cpp`, `src/ui/MainWindow.xaml.h/.cpp`, `src/ui/SetupWindow.xaml.h/.cpp`, `tests/saeot_tests.cpp` |

---

<a id="v2-13-0"></a>
## 145. v2.13.0 — 설치·업데이트 완료 재시작 권장 팝업, `진단 및 로그` → `로그` · `성능` 서브 탭 & 새옷 전용 실시간 리소스 모니터 (`release` 채널)

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **처음 설치 / 업데이트 설치 완료 시 시스템 재시작 권장 팝업 (`시스템 재시작` · `Explorer 재시작` · `나중에` 기본값)** | ① `src/setup/setup_core.h/.cpp`에 `InitiateSystemRestart()`(`SE_SHUTDOWN_NAME` 권한 활성화 + `ExitWindowsEx(EWX_REBOOT \| EWX_FORCEIFHUNG)` + `shutdown.exe /r /t 0` 폴백), `RestartExplorerShellGracefully()`(기존 Medium-IL 비상승 `RefreshShellIconCache(true)` 재사용), `InstallOutcomeInfo`를 추가하고, 대화형 설치 마법사(`!opts.silent`)가 직접 완료 팝업을 표시할 때 `saeot_tray.exe`의 중복 `PendingUpgradeReport` 팝업이 겹치지 않도록 분리, ② `SetupWindow::ShowPostInstallRestartDialog`와 앱 내 원클릭 업그레이드 완료 창 `MainWindow::ShowPostUpgradeReport` 모두에 시스템 재시작 권장 안내와 **`시스템 재시작`(Primary)**, **`Explorer 재시작`(Secondary)**, **`나중에`(Close · `DefaultButton(ContentDialogButton::Close)`)** 3종 버튼을 5개 언어로 일관 구현 | `src/setup/setup_core.h/.cpp`, `src/ui/SetupWindow.xaml.h/.cpp`, `src/ui/MainWindow.xaml.cpp` |
| **크로스 프로세스 새옷 전용 성능 텔레메트리 IPC & 모니터 백엔드 (`saeot_perf_ipc` · `saeot_perf_monitor`)** | ① `SaeotSharedControl`(904B ABI 불변)과 완전 분리된 전용 공유 메모리 `Global\SaeotPerfTelemetry_v1` (`saeot_perf_ipc.h/.cpp`, `saeot_common` 소속)에 프로세스별 64바이트 캐시라인 정렬 슬롯 256개를 배치해 멀티코어 캐시라인 경합과 프로세스 강제 종료 시 메모리 드리프트를 원천 제거(정적 PE `.tls 0 [0]` · `ole32`/`pdh`/`dxgi` 0임포트 유지), ② `MacOSFreeTypeEngine`·`dwrite_hook`·`d2d_gdiplus_hook`·`hook_state`·`dllmain`·`service/main`에서 글리프/페이스 캐시 실바이트, FreeType 래스터화 CPU QPC 틱, DWrite/D2D GPU 파이프라인 QPC 틱, 폰트/미러 I/O 바이트, 배치 히트 카운터를 락프리로 수집, ③ `saeot_updater` 소속 `saeot_perf_monitor.h/.cpp`에 시스템 제원 조회(`QuerySaeotSystemSpecs`: CPU 하이브리드 P/E 코어, 동적 `dxgi.dll` GPU/VRAM, RAM, OS 빌드, 멀티 모니터 해상도/Hz/DPI, 글리프 캐시 상한), 새옷 전용 샘플러(`SaeotPerfMonitor`: 코어 프로세스 + 훅 로직 CPU/GPU/메모리/I/O 분리 집계, 동적 `pdh.dll` GPU Engine·Dedicated VRAM, 60초 롤링 히스토리, 영향 프로세스 병합), 고DPI 안티앨리어싱 BGRA 차트 렌더러(`RenderPerfChartBGRA`) 구현 | `src/common/saeot_perf_ipc.h/.cpp`, `src/common/saeot_perf_monitor.h/.cpp`, `src/engine/macos_freetype_engine.h/.cpp`, `src/hook/hook_state.h/.cpp`, `src/hook/dllmain.cpp`, `src/hook/dwrite_hook.cpp`, `src/hook/d2d_gdiplus_hook.cpp`, `src/service/main.cpp`, `CMakeLists.txt` |
| **설정 창 `진단 및 로그` → `로그` · `성능` 연결 서브 탭 UI & 5개 언어 현지화** | ① `MainWindow.xaml` `PageDiag`를 연결 크롬 2탭(`TabDiagLogs` 오류 배지 · `TabDiagPerf` 영향 프로세스 배지)으로 개편해 기존 로그 뷰어·스플리터를 `로그` 탭에 100% 보존하고, `성능` 탭(`ScrollDiagPerf`)에 시스템 제원 6타일 카드, 일시정지/재개/즉시 갱신 컨트롤, 3종 실시간 고DPI 그래프(**새옷 메모리 점유율·Δ 변화율**, **새옷 I/O 처리량·Δ 변화율**, **새옷 CPU·GPU 사용률**), **새옷이 영향을 미치고 있는 프로세스 리스트**(코어/전체 훅/Shell XAML 안전/안전 폰트 전용/Office C2R/콘솔 호환/외부 FreeType 배지·검색 필터·툴팁 상세)를 반응형 5티어 레이아웃·다크/라이트 테마·스크롤 깊이 그림자와 함께 구현(비표시·창 숨김 시 타이머 정지, 유휴 CPU 0%), ② 5개 언어(`ko`/`en`/`ja`/`zh-cn`/`zh-tw`) C++ 내장 번역 및 `lang/*.lang` 동기화, ③ `v2.12.4-beta.1`~`beta.2` 멀티 모니터·혼합 DPI·언인스톨러 수정 정식 통합. 신규 `Test 28` 포함 **241/241 PASS** | `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.h/.cpp`, `src/common/saeot_i18n.cpp`, `src/common/saeot_i18n_ja.cpp`, `src/common/saeot_i18n_zh.cpp`, `src/common/saeot_i18n_zh_tw.cpp`, `lang/*.lang`, `tests/saeot_tests.cpp`, `VERSION` |

---

<a id="v2-13-1"></a>
## 146. v2.13.1 — `성능` 서브 탭 `saeot processes` 리스트 깜박임 완전 제거 및 새옷 프로세스 전용화 (`release` 채널)

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **`ListPerfProcs` 100% 무깜박임(Flicker-Free) 제자리 셀 갱신 & 트랜지션 제거** | 기존 `MainWindow::RebuildPerfProcessListUi`가 1초 샘플링마다 `ListPerfProcs().Items().Clear()`로 전체 `ListViewItem`/`Grid`를 파괴·재생성해 WinUI 3 `AddDeleteThemeTransition` 깜박임이 반복되던 원인을 제거. ① `MainWindow.xaml` `ListPerfProcs`에 빈 `<TransitionCollection />` 및 `IsItemClickEnabled="False"`를 지정, ② `MainWindow.xaml.h/.cpp`에 `PerfProcRowUi` 행 캐시(`m_perfProcRows`)를 도입해 필터링된 PID 목록·테마·언어가 동일하면 행을 재구성하지 않고 값이 바뀐 `TextBlock`(CPU/GPU/메모리/I/O/창 제목) 및 툴팁만 제자리에서 갱신 | `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.h`, `src/ui/MainWindow.xaml.cpp` |
| **`saeot processes` 리스트 이름 변경 및 새옷 관련 프로세스 전용 필터링** | ① `saeot_perf_monitor.cpp`에서 제3자 훅 앱 스캔(`EnumerateHookedProcesses`) 및 리스트 포함을 제거해 `snap.processes`에 실행 중인 **새옷 관련 프로세스(`saeot_svc.exe`·`saeot_tray.exe`·`saeot_helper32.exe`·`saeot_cli.exe`·`saeot_setup.exe`)**만 역할 기반 결정적 순서(`SaeotCoreProcessSortRank`)로 수집·표시(상단 실시간 메모리·I/O·CPU/GPU 그래프 및 엔진 요약의 훅된 앱 텔레메트리 집계는 그대로 유지), ② 리스트 제목을 **`saeot processes`**(`ko` `saeot 프로세스` / `ja` `saeot プロセス` / `zh-cn` `saeot 进程` / `zh-tw` `saeot 處理程序`)로 변경하고 역할 열 및 5종 역할 배지(`gui.perf.role.*`)를 5개 언어(`saeot_i18n*.cpp`·`lang/*.lang`)에 전면 반영 | `src/common/saeot_perf_monitor.h/.cpp`, `src/ui/MainWindow.xaml.cpp`, `src/common/saeot_i18n.cpp`, `src/common/saeot_i18n_ja.cpp`, `src/common/saeot_i18n_zh.cpp`, `src/common/saeot_i18n_zh_tw.cpp`, `lang/*.lang`, `VERSION` |

---

<a id="v2-13-2"></a>
## 147. v2.13.2 — 오류 알림 프로세스별 1회 중복 억제 · 알림 끄기 옵션 · 선명한 트레이 아이콘 붉은 `!` 오버레이 · 오류 로그 원클릭 통합 예외 추가 (`release` 채널)

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **오류 시스템 알림 `(오류 유형, 프로세스 종류)` 기준 1회 중복 억제 & `LoadLibraryRejected` 연쇄 로그 차단** | ① `saeot_diag.h/.cpp`에 `BuildDiagNotificationDedupKey(category, event, procName)`을 추가하고 `TrayBackend::RefreshDiagFailureStatus`에서 기기록 항목 시드 및 신규 발생 오류의 정규화 키(`<category>|<event>|<proc_basename>`)를 추적해 동일 유형 오류가 같은 종류의 프로세스(`l2.bin` 등)에서 재시도·다중 실행·재시작으로 반복되어도 시스템 알림을 **프로세스 종류별 최대 1회**만 표시, ② `injector.h/.cpp`·`helper32_main.cpp`에 `InjectOutcome::LoadLibraryRejected`(`kHelper32ExitLoadLibraryRejected=14`)를 추가해 `LoadLibraryW`가 NULL을 반환한 보호 프로세스에 대해 중복 `helper32_failed` 및 5회 재시도 `inject_retries_exhausted` 연쇄 로그·알림을 원천 차단 | `src/common/saeot_diag.h/.cpp`, `src/service/injector.h/.cpp`, `src/service/helper32_main.cpp`, `src/ui/TrayBackend.h/.cpp` |
| **오류 시스템 알림 비활성화 옵션 (`EnableErrorNotifications`) 추가** | `SaeotGeneralSettings::enableErrorNotifications`(기본 `true`, `saeot.ini [General] EnableErrorNotifications=1/0`, `%LOCALAPPDATA%`+`%ProgramData%` 이중 미러링)를 추가하고 설정 창 **`진단 및 로그` → `로그`** 탭(`ToggleErrorNotifications`)과 **`일반 · 약관`** 탭(`ToggleGenErrorNotifications`) 양쪽에 상호 동기화된 토글 및 안내 각주를 배치. 비활성화 시 Windows 오류 알림을 완전히 억제하고 트레이 아이콘의 붉은 `!` 배지로만 안내 | `src/common/saeot_config.h/.cpp`, `src/ui/TrayBackend.h/.cpp`, `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.h/.cpp` |
| **선명한 활성 트레이 아이콘 위 붉은 색 `!` 오류 배지 오버레이** | ① `RenderSaeotTrayIconBGRA(..., bool errorBadge)`를 확장해 오류 발생 시 기본 아이콘의 선명도(동작 중 순백 `#FFFFFF` / 차콜 `#141414` 활성 아이콘 100% 보존)를 유지한 채 우하단에 4× 슈퍼샘플링·픽셀 그리드 정렬된 **고시인성 시그널 레드(`#EF233C`) 원형 + 투명 컷아웃 링 + 선명한 흰색 `!`** 배지를 합성(16/20/24/32/48px, 다크/라이트 작업 표시줄 대응), ② `TrayBackend`에서 6종 아이콘(정상 3 + 오류 오버레이 3)을 관리하고 미확인 오류 발생 시 즉시 오버레이 표시·트레이 툴팁 및 컨텍스트 메뉴 `⚠ 오류 로그 확인 (%zu건)...` 연동·`진단 및 로그` → `로그` 탭 열람 또는 로그 초기화 시 자동 해제 | `src/common/saeot_tray_icon.h/.cpp`, `src/ui/TrayBackend.h/.cpp`, `src/ui/MainWindow.xaml.cpp` |
| **오류 로그 리스트 중복 프로세스당 1회 원클릭 통합 예외 추가 (`새옷 렌더링` + `macOS식 단축키`)** | ① `IsActionableProcessExclusionDiagError`로 `INJECT/load_library_returned_null` 등 대상 프로세스 호환성 오류를 판별(설치 파일 누락·새옷 내부 프로세스 제외, `.bin`/`.exe` 모두 지원), ② `MainWindow::PopulateDiagList`에 7번째 열(`ColDiagAction`)을 신설하고 `seenQuickExcludeProcs`로 **중복 프로세스당 최신 1행에만** `예외 리스트 추가` 버튼(이미 양쪽 등록 시 `✓ 예외 등록됨` 배지)을 표시하며 상세 헤더(`BtnDiagQuickExclude`)에도 연동, ③ 클릭 시 `ActionQuickExcludeProcessFromDiag`가 오류 이벤트명 코멘트와 함께 **새옷 렌더링 예외 리스트(`saeot.ini [ExcludeProcesses]`)**와 **macOS식 단축키 예외 리스트(특수문자·서브워드 `mac_input.ini`)**에 동시 등록·즉시 핫리로드 및 호환성 탭 배지 동기화. 5개 언어 현지화 및 신규 `Test 29` 포함 **247/247 PASS** | `src/common/saeot_diag.h/.cpp`, `src/ui/TrayBackend.h/.cpp`, `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.h/.cpp`, `src/common/saeot_i18n*.cpp`, `lang/*.lang`, `tests/saeot_tests.cpp`, `VERSION` |

---

<a id="v2-13-3"></a>
## 148. v2.13.3 — 오류 로그 `빠른 조치` 설명 뷰 상단 이동 및 `조치가 취해짐` 상태 표기 개선 (`release` 채널)

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **`빠른 조치` 하단 설명 뷰 상단 배치 및 조치 완료 시 버튼 숨김 + `조치가 취해짐` 표시** | ① 상단 오류 로그 테이블(`ListDiag`)에서 `빠른 조치` 열(`ColDiagAction`)을 제거해 기존 6열(`시각`·`등급`·`프로세스`·`단계/이벤트`·`오류 코드`·`쉬운 요약`) 레이아웃을 깔끔하게 복원, ② 오류 항목을 선택했을 때 나타나는 하단 설명 뷰(`DiagDetailCard`) 최상단(`TxtDiagDetail` 바로 위)에 전용 **`빠른 조치` 바(`BorderDiagQuickActionBar`)**를 신설(비조치 항목 선택 시 자동 숨김), ③ 아직 예외 등록 전이면 `+ 예외 리스트 추가` 버튼을 표시하고, 이미 새옷 렌더링 및 macOS식 단축키 예외 리스트에 모두 등록되어 조치가 완료된 상태라면 **버튼을 보이지 않게 숨기고(`Visibility::Collapsed`)** 에메랄드 **`✓ 조치가 취해짐`** 배지(`gui.diag.action_taken`, 5개 언어 `ko`/`en`/`ja`/`zh-cn`/`zh-tw`)를 표시. **247/247 PASS** | `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.cpp`, `src/common/saeot_i18n*.cpp`, `lang/*.lang`, `tests/saeot_tests.cpp`, `VERSION` |

---

<a id="v2-13-4"></a>
## 149. v2.13.4 — 폰트 교체(공통 스타일·윈도우 UI·규칙) 카드 및 미지원 문자 영역 보완 레이아웃 붕괴 수정 (`release` 채널)

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **미지원 문자 영역 보완 행 `255px` 고정 좌측 열 압착 제거 (`PopulateSlotFallbackPanel`)** | `공통 스타일`(3열)·`윈도우 UI`(2열) 카드 안의 미지원 문자 영역 보완 패널(`PopulateSlotFallbackPanel`)이 `m_lastCompactTier == 0`일 때만 상하 적층하고 `tier >= 1`에서는 좌측 열을 `255.0px` 고정 폭으로 잡아 3열/2열 카드 내부(실효 폭 `~240dp`)에서 우측 `+`/붙여넣기 버튼·폰트 칩·안내 문구가 1글자 세로 줄로 압착되던 버그를 근본 수정. 1순위 규칙 카드와 동일하게 영역 제목·샘플 배지(`TextWrapping::Wrap`)와 보완 폰트 피커·미리보기를 전체 카드 폭 기준 상하 적층(`StackPanel`)으로 통일 | `src/ui/MainWindow.xaml.cpp` |
| **다중 열 브레이크포인트 상향 & 액션 버튼 `WrapPanel` 전환** | ① `GridCommonStyleCards`의 3열 배치 임계값을 `tier >= 3`(`1040dp`)에서 `tier >= 4`(`1360dp`, 카드당 `>= 412dp`)로 상향해 일반 창 폭(`1040~1359dp`)에서 1열 전체 폭으로 여유롭게 표시, ② `ApplyFontSubInputRowsResponsiveLayout(stackWinUi, stackCommon, stackWinUiSystemUi)`를 분리해 2열 폭을 쓰는 `SystemUi` 카드는 좁은 창에서만 버튼 적층하고 공통 스타일 카드는 `tier <= 1 \|\| tier >= 4`에서만 적층, ③ 공통 스타일(`PanelCommon*Actions`)·윈도우 UI(`WinUiComponentCardUi::actionsPanel`)·인라인 폰트 편집기(`BuildInlineFontEditorControl`)의 고정 가로 `StackPanel`을 자동 줄바꿈 `WrapPanel`로 교체, ④ 1순위 규칙 카드(`RebuildFontSubRuleList`)의 좌우→상하 전환 임계값을 `tier < 2`(`< 680dp`)로 보강. `Test 29` 회귀 검증 추가 | `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.h`, `src/ui/MainWindow.xaml.cpp`, `tests/saeot_tests.cpp`, `VERSION` |

---

<a id="v2-14-0"></a>
## 150. v2.14.0 — 설정 창 내비게이션·UI 간소화 · 재시작 안내 표현 순화 · 클릭 가능한 개발자 URL · 자동 업데이트 확인 및 `일반` 탭 배지 (`release` 채널)

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **타이틀바 리부트 알약 제거 & 전역 재시작 권고 표현 순화 (5개 언어)** | ① 설정 창 타이틀바(`AppTitleBarContent`)에서 `BtnTitleRebootPill` 및 관련 히트테스트/반응형 로직을 완전히 제거, ② 앱 전반(`saeot_i18n.cpp`·`saeot_i18n_ja.cpp`·`saeot_i18n_zh.cpp`·`saeot_i18n_zh_tw.cpp`·`lang/*.lang`·`src/cli/main.cpp`)의 강압적인 `시스템 리부트 필요` / `Reboot Required` 문구를 5개 언어 모두 자연스러운 **시스템 재시작 권장(`시스템 재시작 권장` / `System Restart Recommended` / `システムの再起動を推奨` / `建议重启系统` / `建議重新啟動系統`)** 표현으로 일괄 순화 | `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.h`, `src/ui/MainWindow.xaml.cpp`, `src/common/saeot_i18n*.cpp`, `lang/*.lang`, `src/cli/main.cpp` |
| **`진단 · 로그` 통합 (`로그` · `성능` · `EBDT 미러 캐시`) & `성능` 탭 숫자 배지 제거** | ① 좌측 메뉴 `진단 · 오류 로그`를 **`진단 · 로그`**(`ko`/`ja`/`zh-cn`/`zh-tw`/`en`)로 변경, ② `성능` 서브 탭(`TabDiagPerf`)의 프로세스 개수 숫자 배지(`BadgeDiagPerfCount`)를 완전히 제거, ③ 기존 독립 메뉴 `EBDT 미러 캐시`(`NavItemEbdt`·`PageEbdt`)를 제거하고 `PageDiag`의 3번째 연결 서브 탭(`TabDiagEbdt`·`PanelDiagEbdtTab`)으로 통합(기존 렌더링 탭 EBDT 바로가기 및 CLI `--page=ebdt`는 자동으로 `진단 · 로그` → `EBDT 미러 캐시` 서브 탭으로 라우팅) | `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.h`, `src/ui/MainWindow.xaml.cpp` |
| **`일반` 탭 통합 (업데이트 이관 · `새옷 완전 끄기`/`공식 홈페이지` 제거) & 클릭 가능한 개발자 URL** | ① 좌측 메뉴 `일반 · 약관`을 **`일반`**으로 변경, ② `업데이트` 메뉴(`NavItemUpdates`)·독립 페이지(`PageUpdates`)·`공식 홈페이지` 카드(`CardUpdHomepage`) 및 `일반` 탭의 `새옷 완전 끄기` 카드(`CardGenAbout`·`BtnStopAll`, 트레이 컨텍스트 메뉴 종료 기능은 유지)를 제거하고, `업데이트` 컨텐츠(`UpdateHeroCard`·`CardUpdChannel`)를 `일반` 탭의 해당 자리(`PanelGenUpdates`)로 통합(트레이/히어로/CLI 업데이트 단축 경로는 `일반` 탭으로 자동 라우팅), ③ `개발자 · 개발 정보` 카드(`CardGenDevInfo`)의 저자(`https://github.com/sky923`), 저장소(`https://github.com/sky923/saeot`), 웹사이트(`https://sky923.github.io/saeot/`) URL을 `ShellExecuteW` 기반 `HyperlinkButton`으로 교체해 클릭 즉시 기본 브라우저로 열람 가능 | `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.h`, `src/ui/MainWindow.xaml.cpp` |
| **설정 창 열기 시 자동 업데이트 확인 및 `일반` 탭 알림 배지 표시** | 설정 창이 열릴 때(`MainWindow::ShowAndNavigate`) 비차단 백그라운드 업데이트 확인(`TriggerAsyncUpdateCheck`)을 자동 실행하고, 새 업데이트가 존재하면 `일반` 탭에 확장 시 인라인 배지(`BadgeNavGeneralUpdate`)·축소 시 아이콘 배지(`NavGeneralUpdateBadge`) 및 버전 툴팁을 실시간 표시. 신규 `Test 30` 추가 및 전 테스트 검증 | `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.h`, `src/ui/MainWindow.xaml.cpp`, `tests/saeot_tests.cpp`, `VERSION` |

---

<a id="v2-14-1"></a>
## 151. v2.14.1 — `일반` 탭 중복 `오류 발생 시 Windows 시스템 알림 표시` 토글 제거 (`release` 채널)

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **`일반` 탭 중복 오류 알림 토글 제거 (`진단 · 로그` → `로그` 탭으로 일원화)** | `일반` 탭(`CardGenAppearance`)에 중복 노출되던 `오류 발생 시 Windows 시스템 알림 표시` 토글(`ToggleGenErrorNotifications`·`LblFootnoteGenErrorNotifications`·`OnGenErrorNotificationsToggled`)을 제거해 `진단 · 로그` → `로그` 탭의 `ToggleErrorNotifications` 한 곳에서만 깔끔하게 관리하도록 일원화하고 `Test 29` 검증 계약 업데이트 | `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.h`, `src/ui/MainWindow.xaml.cpp`, `tests/saeot_tests.cpp`, `VERSION` |

---

<a id="v2-14-2"></a>
## 152. v2.14.2 — `진단 · 로그` 상단 탭 통합 스크롤 및 `폰트 교체` `*` 오버레이·하단 간략 각주 (`release` 채널)

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **`진단 · 로그` (`PageDiag`) 상단 탭 포함 전체 통합 스크롤** | `PageDiag`를 외부 `ScrollViewer` + `DiagContainer`로 전환하고 `성능` 탭의 중첩 `ScrollDiagPerf`를 제거해, `로그`·`성능`·`EBDT 미러 캐시` 어느 서브 탭에서든 스크롤 시 상단 연결 탭 스트립이 콘텐츠와 함께 자연스럽게 스크롤되도록 개선. `UpdateDiagEmbeddedPaneHeights()`로 뷰포트 높이에 맞춰 `DiagSplitGrid`와 `EbdtListCard` 높이를 동적 동기화하고 드롭다운 닫기 가드 및 스크롤 깊이 그림자 연동 | `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.h`, `src/ui/MainWindow.xaml.cpp`, `tests/saeot_tests.cpp` |
| **`폰트 교체` (`PageFontSub`) 장황한 재부팅 안내 제거 · 실제 교체 항목 `*` 오버레이 · 하단 간략 각주 (5개 언어)** | 상단 재시작 안내 배너(`FontSubRestartNotice`)·재부팅 대기 경고 배너(`BannerFontSubReboot`)·탭별 재부팅 각주(`LblFootnoteFontSubRules`/`WinUi`/`Common`)·저장 시 모달 대화상자(`ShowFontSubRebootRequiredDialog`)를 모두 제거. 대신 실제로 교체가 활성화된 카드(1순위 폰트군 규칙·2순위 윈도우 UI·3순위 공통 스타일) 좌측 상단에 6갈래 `*` 벡터 배지를 오버레이하고 해당 탭 헤더에도 미니 `*` 배지를 표시하며, 하단 `저장 및 적용` 버튼 바로 왼쪽에 동일한 `*` 아이콘과 간략한 1줄 상태 각주(`gui.fontsub.footnote.*`, `ko`/`en`/`ja`/`zh-cn`/`zh-tw`)를 표시. **249/249 PASS** | `src/ui/pch.h`, `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.h`, `src/ui/MainWindow.xaml.cpp`, `src/common/saeot_i18n*.cpp`, `lang/*.lang`, `tests/saeot_tests.cpp`, `VERSION` |

---

<a id="v2-15-0"></a>
## 153. v2.15.0 — 비영어권 NFD → NFC 투명 렌더링 · 미세 점선 밑줄 · 클립보드 NFD 감지 및 변환 & 문서·`.io` 사이트 최신화 (`release` 채널)

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **투명 NFD → NFC 정규화·인덱스 매핑 코어 (`saeot_nfd`) & IPC/설정 통합** | ① `src/common/saeot_nfd.h/.cpp`에 O(N) 빠른 비-NFD 통과(`HasPotentialNfdUnits`), `NormalizeString(NormalizationC)` + 결정적 한글 자모(L+V[+T]) 조합기, 각 NFC 글자별 원본 UTF-16 범위(`nfcOrigStart`/`nfcOrigLen`) 및 `nfcWasNfd` 플래그 추적을 구현(원본 파일명·앱 버퍼 0바이트 수정), ② `SaeotSharedControl`(904B ABI 불변, 오프셋 900 `nfdRenderModeEncoded` 예약 슬롯 활용)에 `SaeotNfdRenderMode`(`kNfdRenderOff`/`kNfdRenderNfcOnly`/`kNfdRenderNfcDotted`, 기본 `kNfdRenderNfcDotted`)와 `SaeotClipboardNfdMode`(`kClipboardNfdOff`/`kClipboardNfdNotify`/`kClipboardNfdAuto`, 기본 `kClipboardNfdNotify`)를 추가하고 `saeot.ini [Rendering]`(`NfdRenderMode`/`ClipboardNfdMode`) 영속화 및 서비스·트레이·CLI(`nfd-render`/`nfd-clipboard`/`status`/`reset`) 연동 | `src/common/saeot_nfd.h/.cpp`, `src/common/saeot_shared.h`, `src/common/saeot_config.h/.cpp`, `src/hook/hook_state.h/.cpp`, `src/service/main.cpp`, `src/cli/main.cpp`, `CMakeLists.txt` |
| **전 계층 투명 NFD → NFC 렌더링 & 미세 점선 밑줄 (DirectWrite · Uniscribe · GDI · GDI+)** | ① **DirectWrite(`dwrite_hook.cpp`)**: `TagFallbackMapChars0`/`1`에 `NfdTextAnalysisSourceProxy`를 적용해 NFD 한글 자모 등이 한글 완성형 폰트로 매핑되도록 보장하고, `TagTextAnalyzerGetGlyphs`에서 NFC 조합 셰이핑 + 원본 길이 `clusterMap` 복원 및 `NfdDwGlyphRunEntry`(64슬롯 링) 기록. `SaeotGlyphRunAnalysis`(1×1/3×1 텍스처)와 `TryDrawBitmapGlyphRun_Impl`이 NFD 기원 글리프 하단에만 글자 전경색을 따르는 1px(`≥24px` 2px) 미세 점선 밑줄(`kNfdDotUnderlineAlpha=92`)을 합성(순정 NFC는 밑줄 0px), ② **Uniscribe·GDI·GDI+(`gdi_hook.cpp`)**: `Hook_ScriptShape`/`Hook_ScriptShapeOpenType`에서 NFC 조합 셰이핑 + 원본 `pwLogClust` 매핑 복원 및 `NfdGdiGlyphRunEntry` 기록, `RenderGdiTextCore_Impl`(GDI+ `Hook_GdipDrawString` 포함)·`Dispatch_GetTextExtentPoint32W`/`ExPointW`에서 NFD 문자열의 메트릭·글리프·미세 점선 밑줄을 일관 처리. 정적 PE `.tls 0 [0]` 및 핵심 5개 OS DLL 임포트 불변 유지 | `src/hook/dwrite_hook.cpp`, `src/hook/gdi_hook.cpp` |
| **클립보드 NFD 감지·알림·자동 변환 & 설정 창 `렌더링` 탭 UI · 5개 언어 현지화** | ① `TrayBackend`에 `AddClipboardFormatListener`/`WM_CLIPBOARDUPDATE` 모니터를 구현해 복사된 텍스트(`CF_UNICODETEXT`)에 NFD 시퀀스가 있으면 `CF_HDROP` 파일 복사는 엄격히 건너뛰고, `notify`(기본값) 모드에서는 클릭 시 즉시 NFC 변환되는 트레이 알림(`NIN_BALLOONUSERCLICK`) 및 트레이 메뉴 `클립보드 NFD → NFC 변환`을 제공, `auto` 모드에서는 즉시 NFC로 정규화(`GetClipboardSequenceNumber()` 자기 재진입 방지), ② `MainWindow.xaml` `렌더링` 탭에 `CardNfdSettings`(표시 방식·클립보드 감지 콤보박스 + 실시간 NFD 미세 점선 vs 순정 NFC 비교 미리보기)를 추가하고 25개 신규 i18n 키를 5개 언어(`ko`/`en`/`ja`/`zh-cn`/`zh-tw`) 및 `lang/*.lang`에 완비 | `src/ui/TrayBackend.h/.cpp`, `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.h/.cpp`, `src/common/saeot_i18n*.cpp`, `lang/*.lang` |
| **테스트 스위트 `Test 31` & `v2.15.0` 스크린샷·문서·공식 `.io` 사이트 전면 최신화** | ① `tests/saeot_tests.cpp`에 `Test 31`(20개 세부 검증: 한글·일본어·베트남어·유럽어 NFD 조합, 라이브 GDI 메트릭·DIB 미세 점선/`nfc_only` 픽셀 일치, 라이브 Uniscribe `ScriptShape`, 라이브 DirectWrite `GetGlyphs`·`CreateGlyphRunAnalysis` 점선 vs NFC 대조, 904B ABI, INI, 25×5 i18n, UI/Tray 배선)을 추가해 **269/269 PASS**, ② `v2.15.0` WinUI 3 설정 창 스크린샷 20종(렌더링·NFD→NFC·폰트 교체·macOS 특수문자·서브워드 × 한/영 × 라이트/다크)을 재촬영하고 5개 언어 README, `FAQ.md`, `docs/*.md`, 공식 `.io` 사이트(`docs-site/` 5개 언어)를 최신화 | `tests/saeot_tests.cpp`, `README*.md`, `FAQ.md`, `docs/*.md`, `docs-site/*`, `VERSION` |

---

<a id="v2-15-1"></a>
## 154. v2.15.1 — 타이틀바 단독 브랜드(`새옷`/`Saeot`) · 실행 아이콘 `새옷 (Saeot)` · 스크롤 중첩 그림자 제거 · `새옷 설정·트레이 UI에도 적용` 렌더링 탭 이동 (`release` 채널)

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **타이틀바 단독 표기(`새옷` / `Saeot`) & 실행 아이콘 대문자화(`새옷 (Saeot)`)** | ① `MainWindow`·`SetupWindow` 타이틀바와 5개 언어(`ko`/`en`/`ja`/`zh-cn`/`zh-tw`) `app.toast.brand`/`app.title*`에서 한국어는 **`새옷`** 단독 표기, 비한국어 언어는 첫 글자 대문자 **`Saeot`** 단독 표기로 통일, ② 시작 메뉴 실행 바로가기(`GetStartMenuShortcutPath` → `새옷 (Saeot).lnk`, 덮어쓰기 업그레이드 시 `DeleteFileW` 선행으로 NTFS 파일명 대소문자까지 즉시 갱신), 프로그램 목록 `DisplayName`(`새옷 (Saeot)`), `SaeotWinUI.rc`·`saeot_setup.rc`의 `FileDescription`/`ProductName`은 병기 형식을 유지하되 대문자 **`S`**로 통일 | `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.cpp`, `src/ui/SetupWindow.xaml`, `src/ui/SetupWindow.xaml.cpp`, `src/ui/TrayBackend.cpp`, `src/setup/setup_core.cpp`, `src/ui/SaeotWinUI.rc`, `src/setup/saeot_setup.rc`, `src/common/saeot_i18n*.cpp`, `lang/*.lang` |
| **컨텐츠 뷰 스크롤 시 중첩 그림자·급격한 진해짐 제거** | 기존에 상시 상단 그림자(`ViewportTopDepthShadow`, 14px) 위로 스크롤 시 고불투명 2차 그림자(`ViewportTopScrollShadow`, 32px · alpha 250/244)가 중첩되며 갑자기 진해지고, 하단 그림자도 스크롤에 따라 0.58→1.0으로 급변하던 문제를 해결. `ViewportTopScrollShadow`를 상시 숨김(`Collapsed`/`Opacity 0`)으로 고정하고 하단 그림자도 상단과 동일한 단일 14px 투명 그라데이션·고정 불투명도로 통일해 모든 스크롤 위치에서 중첩 없이 균일한 깊이감을 유지 | `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.cpp` |
| **`새옷 설정·트레이 UI에도 적용` 옵션을 `렌더링 · 미리보기` 토글 섹션으로 이동** | `일반` 탭(`CardGenAppearance`)에 있던 `ToggleApplyToTray`와 안내 각주(`LblFootnoteApplyToTray`)를 `렌더링 · 미리보기` → `렌더링` 탭의 토글 스위치 카드(`GridFeatureToggles`, `PanelApplyToTray`)로 이동하고 반응형 1열/2열 레이아웃(`ApplyResponsiveLayout`)에 통합. 회귀 검증 추가 포함 **270/270 PASS** | `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.cpp`, `tests/saeot_tests.cpp`, `VERSION` |

---

<a id="v2-16-0"></a>
## 155. v2.16.0 — NFD 미세 점선 커스터마이즈 · 쌍방 NFC↔NFD 실시간 테스트 · `conhost` NFD 간격/캐럿 수정 & macOS 2타 결합 부호 단축키 · macOS 키 기호 통일 (`release` 채널)

| 항목 | 상세 내용 | 파일 |
|---|---|---|
| **NFD 미세 점선 미표시 근본 수정 & `NFD` 전용 설정·실시간 프리뷰·쌍방 편집 테스트** | ① Direct2D 1.0/1.1+(`DrawTextLayout`/`DrawGlyphRun` 및 후발 D3D11 WARP vtable 부착 `EnsureD2DDeviceContextVtableHookedOnRenderThread`), DirectWrite, GDI(`ETO_CLIPPED` 타이트 사각형 클램프), GDI+ 전 경로에서 NFD 미세 점선이 누락 없이 그려지도록 수정, ② `SaeotNfdIndicatorConfig`(스타일: 라인/박스, 방향: 가로/세로, 위치: 맨 위~맨 아래 / 맨 왼쪽~맨 오른쪽 0~100%, 픽셀 크기 1~4px, 알파 10~100%, 텍스트 알파 상속 여부)를 `SaeotSharedControl`(912B ABI, 오프셋 904 `nfdIndicatorPacked`)과 `saeot.ini`에 통합, ③ `렌더링` 탭에 `NFD` 전용 섹션과 FreeType 라이트/다크(일반 100% vs 반투명 45%) 실시간 미리보기, NFC↔NFD 쌍방 연동 실시간 편집 테스트(한글·일본어·베트남/유럽·혼합 샘플 버튼 포함) 추가 | `src/common/saeot_nfd.h/.cpp`, `src/common/saeot_shared.h`, `src/common/saeot_config.h/.cpp`, `src/hook/d2d_gdiplus_hook.cpp`, `src/hook/dwrite_hook.cpp`, `src/hook/gdi_hook.cpp`, `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.h/.cpp` |
| **`conhost.exe`(`cmd` · `pwsh`) NFD 간격 벌어짐 & 캐럿 누적 이탈 수정** | `ConhostLayoutTracker`(`src/hook/conhost_layout.h`) 및 `gdi_hook.cpp`에서 ① `cmd.exe` NFD 한글/가나 조합 시 실제 NFC 표시 폭(1셀/2셀)에 맞게 컴팩트 스팬을 기록해 문자 간 빈 간격 제거, ② `pwsh.exe`에서 조합 글자 간격은 정상이나 캐럿만 조합 개수만큼 우측으로 밀리던 현상을 첫 프레임 자동 캘리브레이션으로 한글·가나 NFD 모두 0셀 오차로 정렬 | `src/hook/conhost_layout.h`, `src/hook/gdi_hook.cpp`, `tests/saeot_tests.cpp` |
| **macOS 2타 결합 부호(Dead-Key) 단축키 조합 구현 & `결합 안함` 명칭 통일** | ① `MacDeadKeyMode`(`NoCombine`/`CombineActive`) 및 `MacDeadKeyStateMachine`을 구현해 macOS US 5종 데드키(`` ` ``/`E`/`U`/`I`/`N`)의 2타 조합 입력(완성형 NFC 출력, 대소문자 `⇧`/`⇪`, `Space`/동일 데드키 단독 출력, 타 데드키 연쇄, `⌫`/`⎋` 취소, 비결합 키 단일 `SendInput` 원자 리플레이, 단축키·방향키·창 전환·10초 타임아웃 자동 취소)과 `mac_input.ini`(`DeadKeyMode=none\|combine`)·CLI(`saeot_cli macinput chars deadkey`)를 연동, ② 기존 `1타에 즉시 입력`/`1타 즉시` 표현을 5개 언어 전체에서 **`결합 안함`**으로 변경 | `src/common/saeot_mac_input.h/.cpp`, `src/service/mac_input_engine.cpp`, `src/cli/main.cpp`, `src/common/saeot_i18n*.cpp`, `lang/*.lang` |
| **`실험적` 배지 정리 · Google Docs 접힘 카드 · `자동` 제거 · macOS 키 기호 및 하단 각주** | ① `macOS 키 입력 지원`의 모든 `실험적` 표기(사이드바·헤더·트레이 메뉴·CLI)를 제거하고, `Google Docs 거부 문자 고해상도 투명 PNG 자동 붙여넣기` 카드에 주황 `실험적` 배지를 추가(기본값 비활성·접힘 상태, 체크 활성화 시에만 펼침), ② `macOS ⌥ 특수문자 단축키` 트리거 목록에서 `자동`을 제거하고 `⇪` 설명을 콤보박스 바로 하단에 배치, ③ 탭 전반의 트리거 키 표기를 macOS 키 기호(`⇪`/`⌥`/`⌃`/`⇧`/`⌫`/`⎋`)로 통일하고 하단 `저장 및 적용` 고정 프레임에 Windows 키 대응 각주 범례 추가. **282/282 PASS** | `src/ui/MainWindow.xaml`, `src/ui/MainWindow.xaml.h/.cpp`, `src/common/saeot_i18n*.cpp`, `lang/*.lang`, `tests/saeot_tests.cpp`, `VERSION`, `docs-site/*` |

---

*Copyright © 2026-2027 sky923 (새옷 · saeot) · MIT License*
