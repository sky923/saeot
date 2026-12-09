(() => {
  const OWNER = "sky923";
  const REPO  = "saeot";
  const REPO_API = `https://api.github.com/repos/${OWNER}/${REPO}`;

  const I18N = {
    ko: {
      "nav.preview": "설정 화면",
      "nav.strengths": "새옷의 강점",
      "nav.downloads": "다운로드",
      "nav.features": "주요 기능",
      "nav.stars": "스타 추이",
      "nav.quickstart": "빌드 · 설치",
      "hero.title": "Windows 11에 macOS의 선명한<br />타이포그래피와 컬러 이모지를 입히다",
      "hero.subtitle": "<strong>새옷 (saeot)</strong>은 ClearType의 RGB 색 번짐을 완전히 걷어낸 FreeType 2.13.3 기반 macOS CoreGraphics/CoreText 렌더링 엔진입니다. 직관적인 실시간 미리보기 설정 창, 전 UI 계층 및 레거시 타이틀바 풀컬러 이모지, <strong>유휴 CPU 0%</strong>의 초경량 안전 설계를 한 번에 경험하세요.",
      "hero.cta.download": "미리 릴리스 다운로드",
      "hero.cta.preview": "설정 화면 보기",
      "hero.cta.github": "GitHub 저장소 보기",
      "hero.m1": "유휴 CPU 점유율",
      "hero.m2": "즉시 순정 Windows 복귀",
      "hero.m3.num": "0개",
      "hero.m3": "외부 DLL · 시스템 파일 변경",
      "hero.m4": "Windows 11 전 아키텍처 네이티브",
      "ui.eyebrow": "LIVE SETTINGS & REAL RENDERING",
      "ui.title": "한눈에 보고 즉시 조절하는 실시간 설정 화면",
      "ui.sub": "복잡한 INI 파일을 직접 편집할 필요 없습니다. 라이트·다크 모드를 동시에 비교하며 픽셀 옵션과 광학 파라미터를 클릭 한 번으로 완성하세요.",
      "ui.tab.ko": "한국어 UI",
      "ui.tab.en": "English UI",
      "ui.zoomHint": "🔍 이미지를 클릭하면 1:1 원본 크기로 자세히 볼 수 있습니다",
      "ui.caption.ko": "실제 Windows 11에서 동작 중인 새옷 (saeot) 설정 창 — 실시간 라이트/다크 FreeType 미리보기, 픽셀 모드·힌팅·서브픽셀 제어 및 상태 배너",
      "ui.caption.en": "실제 Windows 11에서 동작 중인 새옷 (saeot) 영문 UI 설정 창 — 언어 콤보박스에서 재시작 없이 즉시 전환 가능",
      "ui.c1.t": "실시간 상태 배너 & 적용 앱 현황",
      "ui.c1.d": "현재 픽셀 모드, 실행 권한(전체 UI/표준), 실시간 후킹 중인 앱 수를 상단 배너와 트레이 아이콘 색상(초록·회색·주황)으로 즉시 확인합니다.",
      "ui.c2.t": "라이트 · 다크 듀얼 실시간 FreeType 미리보기",
      "ui.c2.d": "한글·영문·코드·풀컬러 이모지까지, 슬라이더나 픽셀 옵션을 바꾸는 순간 실제 FreeType 엔진으로 양쪽 배경의 가독성을 동시에 검증합니다.",
      "ui.c3.t": "프리셋부터 필수 픽셀 옵션까지 완벽 제어",
      "ui.c3.d": "Sequoia·Light·Strong·Classic 4종 프리셋과 그레이스케일·LCD RGB/BGR·Aliased, 힌팅, 서브픽셀(1~8단계), EBDT 내장 비트맵 무시(Chrome·Edge 미러 상태 인디케이터 및 갱신 포함), 획 굵기·감마·대비를 세밀하게 다룹니다.",
      "ui.c4.t": "자동 영구 저장 · 기본값 복원 · 0.001초 긴급 복구",
      "ui.c4.d": "모든 설정은 재부팅 후에도 자동 유지되며, 원클릭 기본값 복원이나 <code>Ctrl+Alt+Shift+F12</code>로 언제든 순정 Windows로 되돌릴 수 있습니다.",
      "proof.badge": "실제 픽셀 출력 비교 (1:1 캡처)",
      "proof.title": "새옷 (saeot) macOS Sequoia + 컬러 이모지 vs Windows 기본 ClearType",
      "proof.desc": "단순한 웹 목업이 아닌, 실제 <code>saeot</code> FreeType 엔진과 순정 Windows GDI ClearType의 픽셀 단위 출력 비교입니다. 한글 획의 균일한 농도, RGB 색 번짐 제거, 그리고 흑백 선화에서 살아나는 풀컬러 이모지를 직접 확인해 보세요.",
      "proof.caption": "상단: 새옷 (saeot) FreeType macOS Sequoia + COLRv1/sbix 풀컬러 이모지 (ClearType OFF) · 하단: Windows 기본 ClearType (RGB 색 번짐 + 흑백 이모지)",
      "why.eyebrow": "WHY SAEOT",
      "why.title": "왜 기존 폰트 렌더링 도구 대신 '새옷'인가요?",
      "why.sub": "Windows 11 시대의 고해상도·OLED·ARM64 환경과 보안·안정성 기준에 맞춰 처음부터 새롭게 설계했습니다.",
      "why.s1.tag": "01 · 압도적 가독성",
      "why.s1.t": "ClearType 없이 완성한 정통 macOS 타이포그래피",
      "why.s1.d": "Windows ClearType의 서브픽셀 RGB 색 번짐은 OLED·펜타일·고해상도 디스플레이에서 눈의 피로를 유발합니다. 새옷은 macOS CoreGraphics의 광학 스템 다크닝(Stem Darkening), 감마 1.80, 라이트/다크 독립 대비 보정을 FreeType 2.13.3으로 정밀 재현합니다.",
      "why.s2.tag": "02 · 빈틈없는 전 계층 적용",
      "why.s2.t": "WinUI 3부터 레거시 Win32 타이틀바 이모지까지",
      "why.s2.d": "DirectWrite(<code>DWriteCore</code>·<code>BitmapRenderTarget</code> 포함), Direct2D 1.1+, GDI(<code>GetGlyphOutline</code>·<code>GM_ADVANCED</code> 포함), Uniscribe, GDI+와 Chrome·Edge·WebView2·Qt(P4V·P4Merge 등)/QtWebEngine까지 앱 이름 하드코딩 없는 PE·모듈 일반화 탐지 및 <code>CreateProcess</code> 조기 주입(<code>QueueUserAPC</code>)으로 단일 파이프라인에 아우르며, 레거시 Win32 창 타이틀바에도 네이티브 크롬을 유지한 채 풀컬러 <code>COLRv1</code>/<code>sbix</code>/<code>CBDT</code> 이모지를 선명하게 그립니다.",
      "why.s3.tag": "03 · 진짜 초경량 & 제로 의존성",
      "why.s3.t": "유휴 CPU 0.00%, 사설 RAM 90% 절감, 외부 DLL 0개",
      "why.s3.d": "타이머 폴링 대신 <code>SetWinEventHook</code> 이벤트 기반 인젝션과 OS 제로카피 파일 매핑 폰트 공유를 사용합니다. Visual C++ 재배포 패키지조차 필요 없는 <code>/MT</code> 순수 정적 빌드로 압축만 풀면 즉시 실행됩니다.",
      "why.s4.tag": "04 · 차세대 ARM64 & 7단계 안전 설계",
      "why.s4.t": "Snapdragon X 네이티브 지원 + 시스템 무변경 복구",
      "why.s4.d": "x64/x86뿐 아니라 자체 ARM64 인라인 트램펄린 훅 엔진을 탑재해 Surface Pro·Snapdragon X에서도 네이티브 속도로 동작합니다. OS 시스템 파일은 일절 수정하지 않으며, CIG 프로세스 안전 보호·원본 설정 무손실 백업/복원·SEH 서킷 브레이커·0.001초 긴급 복구로 안심하고 사용할 수 있습니다.",
      "cmp.col.item": "비교 항목",
      "cmp.col.native": "Windows 기본 (ClearType)",
      "cmp.col.legacy": "기존 폰트 렌더러 (MacType 등)",
      "cmp.col.saeot": "새옷 (saeot)",
      "cmp.r1.k": "렌더링 파이프라인",
      "cmp.r1.n": "ClearType (RGB 색 번짐 발생)",
      "cmp.r1.l": "주로 GDI 중심 · DirectWrite 부분 지원",
      "cmp.r1.s": "✓ FreeType 2.13.3 macOS 광학 엔진 (DWrite/D2D/GDI/GDI+ 전 계층)",
      "cmp.r2.k": "컬러 이모지 & 레거시 타이틀바",
      "cmp.r2.n": "GDI · 레거시 타이틀바 흑백 선화",
      "cmp.r2.l": "미지원 또는 깨짐",
      "cmp.r2.s": "✓ 전 UI + 레거시 Win32 타이틀바 COLRv1/sbix/CBDT 풀컬러",
      "cmp.r3.k": "Windows 11 ARM64 네이티브",
      "cmp.r3.n": "기본 내장",
      "cmp.r3.l": "미지원 (x86/x64 한정)",
      "cmp.r3.s": "✓ x64 · x86 · ARM64 자체 인라인 훅 네이티브 지원",
      "cmp.r4.k": "실시간 설정 UI & 픽셀 옵션",
      "cmp.r4.n": "구형 ClearType 마법사 (제한적)",
      "cmp.r4.l": "복잡한 INI 수동 편집 위주",
      "cmp.r4.s": "✓ 라이트/다크 실시간 미리보기 + 픽셀·힌팅·서브픽셀 원클릭 제어",
      "cmp.r5.k": "성능 및 자원 사용",
      "cmp.r5.n": "OS 내장",
      "cmp.r5.l": "폴링·프로세스별 중복 메모리 발생 가능",
      "cmp.r5.s": "✓ 이벤트 기반 유휴 CPU 0.00% · 제로카피 공유로 RAM 90%+ 절감",
      "cmp.r6.k": "안전성 & 순정 복구",
      "cmp.r6.n": "기본 상태",
      "cmp.r6.l": "재부팅·레지스트리 정리 필요",
      "cmp.r6.s": "✓ 시스템 파일 무변경 · Ctrl+Alt+Shift+F12 0.001초 즉시 복구",
      "dl.title": "미리 릴리스 (Pre-Release) 다운로드",
      "dl.loading": "GitHub Releases에서 최신 미리 릴리스 빌드를 불러오는 중...",
      "dl.recommended": "권장",
      "dl.x64.desc": "대부분의 Intel/AMD 64비트 Windows 11 PC용 패키지 (32비트 앱용 WoW64 헬퍼 포함).",
      "dl.arm64.desc": "Snapdragon X / Surface Pro 등 Windows 11 on ARM 네이티브 후킹 엔진 패키지.",
      "dl.x86.desc": "32비트 단독 테스트 및 레거시 환경용 x86 바이너리 패키지.",
      "dl.btn": "ZIP 다운로드",
      "dl.verify": "무결성 검증 및 전체 릴리스 노트:",
      "dl.all": "모든 릴리스 보기 →",
      "feat.title": "핵심 아키텍처 및 기능",
      "feat.sub": "외부 런타임 DLL 의존성 0개 · 시스템 파일 무변경 · 0.001초 즉시 순정 복귀",
      "feat.1.t": "필수 픽셀 옵션 완비",
      "feat.1.d": "그레이스케일(권장), 서브픽셀 LCD RGB/BGR, Aliased 1-bit, 힌팅(없음/약하게/표준), 서브픽셀 위치(1~8단계), LCD 필터, EBDT 내장 비트맵 무시(Chrome·Edge CIG 미러 캐시 & 상태 인디케이터 포함)를 실시간 전환합니다.",
      "feat.2.t": "전 계층 UI + 타이틀바 컬러 이모지",
      "feat.2.d": "DirectWrite(DWriteCore·Chrome/Edge CIG 보정·BitmapRenderTarget 포함), Direct2D 1.1+, GDI(Qt/CAD GetGlyphOutline·GM_ADVANCED 포함), Uniscribe, GDI+와 PE/모듈 일반화 조기 주입(P4V·P4Merge 등 고속 기동 GUI 앱 포함), 레거시 Win32 타이틀바 COLRv1/sbix/CBDT 풀컬러 이모지를 지원합니다.",
      "feat.3.t": "해상도·DPI 변경 완벽 대응",
      "feat.3.d": "125%·150%·200% DPI 및 멀티모니터 전환 시에도 좌표 보정과 분수 서브픽셀 자리올림으로 틀어짐 없는 타이포그래피를 유지합니다.",
      "feat.4.t": "설정 영구 저장 & 기본값 복원",
      "feat.4.d": "모든 폰트·픽셀·언어 설정이 사용자 폴더에 자동 저장되어 재실행 후에도 유지되며, 원클릭으로 기본값으로 되돌릴 수 있습니다.",
      "feat.5.t": "확장형 다국어 (한국어·영어 + α)",
      "feat.5.d": "한국어와 영어를 기본 내장하고, lang/*.lang 파일만 추가하면 재컴파일 없이 어떤 언어든 즉시 확장할 수 있습니다.",
      "feat.6.t": "초경량 제로카피 & 7단계 안전 복구",
      "feat.6.d": "OS 파일 매핑 공유와 이벤트 기반 인젝션으로 유휴 CPU 0%를 유지하며, Ctrl+Alt+Shift+F12로 언제든 순정 Windows로 복귀합니다.",
      "star.title": "GitHub 스타 추이 (Star History)",
      "star.sub": "sky923/saeot 저장소의 실시간 커뮤니티 지표와 스타 성장 추이를 확인하세요.",
      "star.kpi.stars": "GitHub 스타",
      "star.kpi.forks": "포크 (Forks)",
      "star.kpi.downloads": "릴리스 다운로드",
      "star.kpi.latest": "최신 릴리스",
      "star.open": "Star History에서 보기 ↗",
      "qs.title": "직접 빌드 및 설치 (Windows 11 x86 / x64 / ARM64)",
      "qs.sub": "저장소를 clone한 뒤 PowerShell 스크립트 한 줄로 환경 구성부터 배포 패키지 생성까지 완료됩니다.",
      "qs.step1": "1. 저장소 복제 및 빌드 환경 점검",
      "qs.step2": "2. x64 · x86 · ARM64 빌드 및 배포 ZIP 생성 (일반 권한)",
      "qs.step3": "3. 설치 및 픽셀 옵션 제어 (설치는 ★ 관리자 권한 권장)"
    },
    en: {
      "nav.preview": "Settings UI",
      "nav.strengths": "Why saeot",
      "nav.downloads": "Downloads",
      "nav.features": "Features",
      "nav.stars": "Star History",
      "nav.quickstart": "Build & Install",
      "hero.title": "Bring macOS Typography &amp;<br />Full-Color Emojis to Windows 11",
      "hero.subtitle": "<strong>saeot (새옷)</strong> replaces Windows ClearType's RGB fringing with a FreeType 2.13.3 macOS CoreGraphics/CoreText pipeline — featuring an intuitive live-preview settings UI, full UI + legacy titlebar color emojis, and <strong>0% idle CPU</strong>.",
      "hero.cta.download": "Download Pre-Release",
      "hero.cta.preview": "Explore Settings UI",
      "hero.cta.github": "View on GitHub",
      "hero.m1": "Idle CPU Overhead",
      "hero.m2": "Instant Native Revert",
      "hero.m3.num": "Zero",
      "hero.m3": "External DLLs or OS File Edits",
      "hero.m4": "All Windows 11 Archs Native",
      "ui.eyebrow": "LIVE SETTINGS & REAL RENDERING",
      "ui.title": "Live-Preview Settings Control Panel",
      "ui.sub": "No cryptic INI hand-editing required. Compare Light and Dark rendering side-by-side and fine-tune pixel options and optical parameters in real time.",
      "ui.tab.ko": "Korean UI",
      "ui.tab.en": "English UI",
      "ui.zoomHint": "🔍 Click any screenshot to inspect at 1:1 native pixel resolution",
      "ui.caption.ko": "Live saeot settings window on Windows 11 (Korean UI) — dual Light/Dark FreeType preview, pixel/hinting/subpixel controls, and live status banner",
      "ui.caption.en": "Live saeot settings window on Windows 11 (English UI) — switch languages instantly from the dropdown with zero restart",
      "ui.c1.t": "Live Status Banner & Hooked App Counter",
      "ui.c1.d": "See active pixel mode, privilege scope (Full UI / Standard), and live hooked app count at a glance via the status banner and Green/Gray/Amber tray badge.",
      "ui.c2.t": "Dual Light & Dark Real-Time FreeType Preview",
      "ui.c2.d": "Every slider drag or pixel mode switch immediately re-renders Hangul, Latin, code, and full-color emojis through the real FreeType engine on both backgrounds.",
      "ui.c3.t": "Presets + Complete Essential Pixel Controls",
      "ui.c3.d": "Pick from 4 tuned presets (Sequoia, Light, Strong, Classic) or customize Grayscale, LCD RGB/BGR, Aliased, Hinting, Subpixel phases (1–8), EBDT bitmap bypass (with Chrome/Edge mirror status indicator & refresh), Stem, Gamma, and Contrast.",
      "ui.c4.t": "Auto-Saved Settings, One-Click Reset & 0.001s Revert",
      "ui.c4.d": "Every tweak persists automatically across reboots, with one-click Reset Defaults and instant <code>Ctrl+Alt+Shift+F12</code> native Windows recovery.",
      "proof.badge": "Real 1:1 Pixel Rendering Proof",
      "proof.title": "saeot macOS Sequoia + Color Emoji vs Windows Native ClearType",
      "proof.desc": "Not a CSS mockup — this is a real pixel-for-pixel capture comparing the <code>saeot</code> FreeType engine against stock Windows GDI ClearType. Notice the even stroke weight, zero RGB color fringing, and vibrant COLRv1/sbix color emojis.",
      "proof.caption": "Top: saeot FreeType macOS Sequoia + COLRv1/sbix Color Emoji (ClearType OFF) · Bottom: Windows Native ClearType (RGB Fringe + Monochrome Emoji)",
      "why.eyebrow": "WHY SAEOT",
      "why.title": "Why Choose saeot Over Legacy Font Tweakers?",
      "why.sub": "Built from scratch for modern Windows 11 HiDPI, OLED, and ARM64 devices with uncompromising safety and zero background overhead.",
      "why.s1.tag": "01 · Authentic macOS Clarity",
      "why.s1.t": "True CoreGraphics Typography Without ClearType Fringing",
      "why.s1.d": "Windows ClearType's RGB subpixel fringing causes eye strain on OLED, PenTile, and HiDPI screens. saeot faithfully reproduces macOS optical stem darkening, 1.80 gamma, and independent Light/Dark contrast curves with FreeType 2.13.3.",
      "why.s2.tag": "02 · Full-Stack UI Coverage",
      "why.s2.t": "From WinUI 3 to Legacy Win32 Titlebar Color Emojis",
      "why.s2.d": "Covers DirectWrite (including <code>DWriteCore</code> &amp; <code>BitmapRenderTarget</code>), Direct2D 1.1+, GDI (including <code>GetGlyphOutline</code> &amp; <code>GM_ADVANCED</code>), Uniscribe, GDI+, Chrome/Edge/WebView2 (Skia + CIG-safe <code>Avalon.Graphics</code> sync), and fast-starting Qt/desktop apps (such as P4V &amp; P4Merge) via generalized PE/module discovery and early <code>CreateProcess</code> <code>QueueUserAPC</code> injection — even bringing vibrant <code>COLRv1</code>/<code>sbix</code>/<code>CBDT</code> color emojis to legacy Win32 window title bars while preserving native chrome.",
      "why.s3.tag": "03 · Ultra-Lightweight & Zero Dependencies",
      "why.s3.t": "0.00% Idle CPU, 90%+ Lower Private RAM, 0 External DLLs",
      "why.s3.d": "Uses event-driven <code>SetWinEventHook</code> injection instead of polling loops and OS zero-copy file-mapped font sharing. Statically linked with <code>/MT</code> — no VC++ redistributables required.",
      "why.s4.tag": "04 · Native ARM64 & 7-Layer Safety",
      "why.s4.t": "Snapdragon X Ready + Zero System File Modification",
      "why.s4.d": "Ships with a custom native ARM64 inline trampoline hook engine alongside x64/x86. Never modifies OS system files, skips CIG-protected renderers safely, backs up user display settings for lossless restore, and includes per-process SEH circuit breakers plus 0.001s emergency revert.",
      "cmp.col.item": "Capability",
      "cmp.col.native": "Windows Native (ClearType)",
      "cmp.col.legacy": "Legacy Renderers (e.g., MacType)",
      "cmp.col.saeot": "saeot (새옷)",
      "cmp.r1.k": "Rendering Pipeline",
      "cmp.r1.n": "ClearType (RGB color fringing)",
      "cmp.r1.l": "Mostly GDI · partial DirectWrite",
      "cmp.r1.s": "✓ FreeType 2.13.3 macOS optical engine (DWrite/D2D/GDI/GDI+)",
      "cmp.r2.k": "Color Emoji & Legacy Titlebars",
      "cmp.r2.n": "Monochrome outline in GDI / legacy titlebars",
      "cmp.r2.l": "Unsupported or broken",
      "cmp.r2.s": "✓ Full UI + Legacy Win32 Titlebar COLRv1/sbix/CBDT color emoji",
      "cmp.r3.k": "Windows 11 ARM64 Native",
      "cmp.r3.n": "Built-in",
      "cmp.r3.l": "Unsupported (x86/x64 only)",
      "cmp.r3.s": "✓ Native x64 · x86 · ARM64 custom inline hook engine",
      "cmp.r4.k": "Live Settings UI & Pixel Options",
      "cmp.r4.n": "Legacy ClearType wizard (limited)",
      "cmp.r4.l": "Manual INI profile editing",
      "cmp.r4.s": "✓ Dual Light/Dark live preview + 1-click pixel/hinting/subpixel controls",
      "cmp.r5.k": "Performance & Footprint",
      "cmp.r5.n": "OS built-in",
      "cmp.r5.l": "Polling & per-process memory duplication",
      "cmp.r5.s": "✓ Event-driven 0.00% idle CPU · zero-copy sharing (90%+ RAM saved)",
      "cmp.r6.k": "Safety & Instant Recovery",
      "cmp.r6.n": "Default state",
      "cmp.r6.l": "Often requires reboot / registry cleanup",
      "cmp.r6.s": "✓ Zero OS file edits · Ctrl+Alt+Shift+F12 0.001s instant revert",
      "dl.title": "Pre-Release Downloads",
      "dl.loading": "Fetching latest pre-release builds from GitHub Releases...",
      "dl.recommended": "Recommended",
      "dl.x64.desc": "For Intel/AMD 64-bit Windows 11 PCs (includes 32-bit WoW64 companion helper).",
      "dl.arm64.desc": "Native ARM64 inline-hooking package for Snapdragon X / Surface Pro ARM64.",
      "dl.x86.desc": "Standalone 32-bit x86 binary package for legacy environments & testing.",
      "dl.btn": "Download ZIP",
      "dl.verify": "Verify checksums & release notes:",
      "dl.all": "View all releases →",
      "feat.title": "Core Architecture & Features",
      "feat.sub": "Zero External DLL Dependencies · Zero System File Modification · 0.001s Instant Recovery",
      "feat.1.t": "Essential Pixel Options",
      "feat.1.d": "Switch live between Grayscale (recommended), Subpixel LCD RGB/BGR, Aliased 1-bit, Hinting (None/Light/Normal), Subpixel Positioning (1–8 phases), LCD Filters, and EBDT bitmap bypass (with Chrome/Edge CIG mirror cache & live status indicator).",
      "feat.2.t": "Full UI Coverage + Titlebar Color Emojis",
      "feat.2.d": "DirectWrite (including DWriteCore, Chrome/Edge CIG calibration, and BitmapRenderTarget), Direct2D 1.1+, GDI (including Qt/CAD GetGlyphOutline & GM_ADVANCED), Uniscribe, GDI+, generalized PE/module early injection for fast-starting GUI apps (P4V/P4Merge), and legacy Win32 titlebar COLRv1/sbix/CBDT color emojis.",
      "feat.3.t": "Rock-Solid DPI & Resolution Scaling",
      "feat.3.d": "Exact DirectWrite transform*DPI alignment, fractional subpixel +1px carry, and WM_DISPLAYCHANGE cache invalidation across 100%–200% monitors.",
      "feat.4.t": "Persistent Settings & Reset to Defaults",
      "feat.4.d": "Every font, pixel, and language option is persisted across restarts with a one-click Reset to Defaults button and CLI command.",
      "feat.5.t": "Extensible Localization (ko / en + custom)",
      "feat.5.d": "Ships with built-in Korean and English plus drop-in UTF-8 lang/*.lang files for adding new languages with zero recompilation.",
      "feat.6.t": "Zero-Copy Memory & 7-Layer Safety",
      "feat.6.d": "OS file-mapped font sharing and event-driven injection keep idle CPU at 0.00%, with Ctrl+Alt+Shift+F12 instant native revert.",
      "star.title": "GitHub Star History",
      "star.sub": "Live community metrics and star growth trend for sky923/saeot.",
      "star.kpi.stars": "GitHub Stars",
      "star.kpi.forks": "Forks",
      "star.kpi.downloads": "Release Downloads",
      "star.kpi.latest": "Latest Release",
      "star.open": "Open on Star History ↗",
      "qs.title": "Build & Install from Source (Windows 11 x86 / x64 / ARM64)",
      "qs.sub": "Clone the repository and build/package all Windows 11 architectures with a single PowerShell command.",
      "qs.step1": "1. Clone Repository & Check Build Environment",
      "qs.step2": "2. Build x64 · x86 · ARM64 & Package Release ZIPs (Standard User)",
      "qs.step3": "3. Install & Configure Pixel Options (Admin Recommended for Install)"
    }
  };

  let currentLang = (navigator.language || "").toLowerCase().startsWith("ko") ? "ko" : "en";
  let currentShotLang = currentLang;
  let currentTheme = window.matchMedia && window.matchMedia("(prefers-color-scheme: dark)").matches ? "dark" : "light";
  let latestReleaseInfo = null;

  function updateReleaseMetaText() {
    if (!latestReleaseInfo) return;
    const meta = document.getElementById("releaseMeta");
    if (!meta) return;
    meta.removeAttribute("data-i18n");
    const { label, dateStr } = latestReleaseInfo;
    meta.textContent = currentLang === "ko"
      ? `최신 배포: ${label} (${dateStr}) · Windows 11 x64 / ARM64 / x86`
      : `Latest Build: ${label} (${dateStr}) · Windows 11 x64 / ARM64 / x86`;
  }

  function updateSettingsScreenshot(shotLang) {
    currentShotLang = shotLang === "en" ? "en" : "ko";
    const img = document.getElementById("settingsShotImg");
    const cap = document.getElementById("settingsShotCaption");
    const tabKo = document.getElementById("shotTabKo");
    const tabEn = document.getElementById("shotTabEn");
    const dict = I18N[currentLang] || I18N.en;

    if (img) {
      img.src = currentShotLang === "en" ? "./assets/settings-en.png" : "./assets/settings-ko.png";
      img.alt = currentShotLang === "en"
        ? "saeot Windows 11 Live macOS Font Settings Window (English UI)"
        : "새옷 (saeot) Windows 11 실시간 macOS 폰트 설정 화면 (한국어 UI)";
    }
    if (cap) {
      const capKey = currentShotLang === "en" ? "ui.caption.en" : "ui.caption.ko";
      cap.setAttribute("data-i18n", capKey);
      if (dict[capKey]) cap.innerHTML = dict[capKey];
    }
    if (tabKo) {
      tabKo.classList.toggle("active", currentShotLang === "ko");
      tabKo.setAttribute("aria-selected", currentShotLang === "ko" ? "true" : "false");
    }
    if (tabEn) {
      tabEn.classList.toggle("active", currentShotLang === "en");
      tabEn.setAttribute("aria-selected", currentShotLang === "en" ? "true" : "false");
    }
  }

  function applyLanguage(lang) {
    currentLang = lang;
    document.documentElement.lang = lang;
    const dict = I18N[lang] || I18N.en;
    document.querySelectorAll("[data-i18n]").forEach((el) => {
      const k = el.getAttribute("data-i18n");
      if (dict[k]) el.innerHTML = dict[k];
    });
    const btn = document.getElementById("langToggle");
    if (btn) btn.textContent = lang === "ko" ? "EN" : "한국어";
    updateSettingsScreenshot(lang);
    updateReleaseMetaText();
  }

  function updateStarHistoryImage() {
    const img = document.getElementById("starHistoryImg");
    if (!img) return;
    const themeParam = currentTheme === "dark" ? "&theme=dark" : "";
    img.src = `https://api.star-history.com/svg?repos=${OWNER}/${REPO}&type=Date${themeParam}`;
  }

  function applyTheme(theme) {
    currentTheme = theme;
    document.documentElement.setAttribute("data-theme", theme);
    const btn = document.getElementById("themeToggle");
    if (btn) btn.textContent = theme === "dark" ? "☀" : "☾";
    updateStarHistoryImage();
  }

  function formatBytes(bytes) {
    if (!bytes) return "";
    const mb = bytes / (1024 * 1024);
    return mb >= 1 ? `${mb.toFixed(2)} MB` : `${(bytes / 1024).toFixed(0)} KB`;
  }

  function renderFallbackStarChart(points, totalStars) {
    const fallback = document.getElementById("starFallbackChart");
    const svg = document.getElementById("starSvg");
    const note = document.getElementById("starFallbackNote");
    if (!fallback || !svg) return;

    fallback.hidden = false;
    const W = 760, H = 260, padL = 56, padR = 24, padT = 24, padB = 38;
    const maxY = Math.max(5, totalStars);
    const data = points.length >= 2 ? points : [
      { label: "Launch", val: 0 },
      { label: new Date().toISOString().slice(0, 10), val: totalStars }
    ];

    const toX = (i) => padL + (i / Math.max(1, data.length - 1)) * (W - padL - padR);
    const toY = (v) => padT + (1 - v / maxY) * (H - padT - padB);

    let grid = "";
    for (let g = 0; g <= 4; g++) {
      const val = Math.round((maxY * g) / 4);
      const y = toY(val);
      grid += `<line x1="${padL}" y1="${y}" x2="${W - padR}" y2="${y}" stroke="currentColor" stroke-opacity="0.12" />`;
      grid += `<text x="${padL - 10}" y="${y + 4}" text-anchor="end" font-size="11" fill="currentColor" opacity="0.65">${val}</text>`;
    }

    const polyPts = data.map((p, i) => `${toX(i).toFixed(1)},${toY(p.val).toFixed(1)}`).join(" ");
    const areaPts = `${padL},${H - padB} ${polyPts} ${toX(data.length - 1).toFixed(1)},${H - padB}`;
    const circles = data.map((p, i) =>
      `<circle cx="${toX(i).toFixed(1)}" cy="${toY(p.val).toFixed(1)}" r="4" fill="#10b981" />`
    ).join("");

    svg.innerHTML = `
      <defs>
        <linearGradient id="starGrad" x1="0" y1="0" x2="0" y2="1">
          <stop offset="0%" stop-color="#10b981" stop-opacity="0.35" />
          <stop offset="100%" stop-color="#10b981" stop-opacity="0.02" />
        </linearGradient>
      </defs>
      ${grid}
      <polygon points="${areaPts}" fill="url(#starGrad)" />
      <polyline points="${polyPts}" fill="none" stroke="#10b981" stroke-width="3" stroke-linecap="round" stroke-linejoin="round" />
      ${circles}
      <text x="${padL}" y="${H - 12}" font-size="11" fill="currentColor" opacity="0.65">${data[0].label}</text>
      <text x="${W - padR}" y="${H - 12}" text-anchor="end" font-size="11" fill="currentColor" opacity="0.65">${data[data.length - 1].label}</text>
    `;
    if (note) {
      note.textContent = currentLang === "ko"
        ? `실시간 GitHub API 기준 누적 스타: ${totalStars}개 (스타가 쌓이면 일별 추이가 자동 업데이트됩니다)`
        : `Live GitHub API star count: ${totalStars} (daily star curve updates automatically as stars grow)`;
    }
  }

  async function loadGitHubData() {
    let totalStars = 0;
    try {
      const repoRes = await fetch(REPO_API);
      if (repoRes.ok) {
        const repo = await repoRes.json();
        totalStars = repo.stargazers_count || 0;
        const starsEl = document.getElementById("statStars");
        const forksEl = document.getElementById("statForks");
        const pillEl  = document.getElementById("heroStarPill");
        if (starsEl) starsEl.textContent = totalStars.toLocaleString();
        if (forksEl) forksEl.textContent = (repo.forks_count || 0).toLocaleString();
        if (pillEl)  pillEl.textContent  = `★ ${totalStars.toLocaleString()} Stars`;
      }
    } catch (_) {}

    // Fetch releases for pre-release download cards & total download count
    try {
      const relRes = await fetch(`${REPO_API}/releases`);
      if (relRes.ok) {
        const releases = await relRes.json();
        let totalDownloads = 0;
        for (const r of releases) {
          for (const a of (r.assets || [])) totalDownloads += (a.download_count || 0);
        }
        const dlEl = document.getElementById("statDownloads");
        if (dlEl) dlEl.textContent = totalDownloads.toLocaleString();

        const latest = releases[0];
        if (latest) {
          const badge = document.getElementById("releaseBadge");
          const statLatest = document.getElementById("statLatest");
          const meta = document.getElementById("releaseMeta");
          if (badge) badge.textContent = `${latest.prerelease ? "Pre-Release" : "Release"} ${latest.tag_name}`;
          if (statLatest) statLatest.textContent = latest.tag_name;
          latestReleaseInfo = {
            label: latest.name || latest.tag_name,
            dateStr: (latest.published_at || "").slice(0, 10)
          };
          updateReleaseMetaText();

          for (const asset of (latest.assets || [])) {
            const n = asset.name.toLowerCase();
            if (n.endsWith("x64.zip")) {
              const lk = document.getElementById("link-x64");
              const mt = document.getElementById("meta-x64");
              if (lk) lk.href = asset.browser_download_url;
              if (mt) mt.textContent = `${asset.name} (${formatBytes(asset.size)})`;
            } else if (n.endsWith("arm64.zip")) {
              const lk = document.getElementById("link-arm64");
              const mt = document.getElementById("meta-arm64");
              if (lk) lk.href = asset.browser_download_url;
              if (mt) mt.textContent = `${asset.name} (${formatBytes(asset.size)})`;
            } else if (n.endsWith("x86.zip")) {
              const lk = document.getElementById("link-x86");
              const mt = document.getElementById("meta-x86");
              if (lk) lk.href = asset.browser_download_url;
              if (mt) mt.textContent = `${asset.name} (${formatBytes(asset.size)})`;
            } else if (n.includes("sha256")) {
              const lk = document.getElementById("link-sha256");
              if (lk) lk.href = asset.browser_download_url;
            }
          }
        }
      }
    } catch (_) {}

    // Attach fallback handler if Star History SVG fails (e.g. 0 stars on fresh repo or rate limit)
    const img = document.getElementById("starHistoryImg");
    if (img) {
      img.addEventListener("error", async () => {
        img.hidden = true;
        let pts = [];
        try {
          const stRes = await fetch(`${REPO_API}/stargazers?per_page=100`, {
            headers: { Accept: "application/vnd.github.star+json" }
          });
          if (stRes.ok) {
            const arr = await stRes.json();
            const byDate = new Map();
            let acc = 0;
            for (const item of arr) {
              const d = (item.starred_at || "").slice(0, 10);
              if (d) { acc += 1; byDate.set(d, acc); }
            }
            pts = Array.from(byDate.entries()).map(([label, val]) => ({ label, val }));
          }
        } catch (_) {}
        renderFallbackStarChart(pts, totalStars);
      }, { once: true });
    }
  }

  function setupLightbox() {
    const modal = document.getElementById("imgLightbox");
    const modalImg = document.getElementById("lightboxImg");
    const modalCap = document.getElementById("lightboxCaption");
    const closeBtn = document.getElementById("lightboxClose");
    if (!modal || !modalImg) return;

    const close = () => {
      modal.hidden = true;
      document.body.style.overflow = "";
    };

    document.querySelectorAll(".zoomable-img").forEach((img) => {
      img.addEventListener("click", () => {
        modalImg.src = img.src;
        modalImg.alt = img.alt;
        const fig = img.closest("figure");
        const cap = fig ? fig.querySelector("figcaption") : null;
        if (modalCap) modalCap.textContent = cap ? cap.textContent.trim() : img.alt;
        modal.hidden = false;
        document.body.style.overflow = "hidden";
      });
    });

    closeBtn?.addEventListener("click", close);
    modal.addEventListener("click", (e) => {
      if (e.target === modal) close();
    });
    document.addEventListener("keydown", (e) => {
      if (e.key === "Escape" && !modal.hidden) close();
    });
  }

  document.getElementById("shotTabKo")?.addEventListener("click", () => updateSettingsScreenshot("ko"));
  document.getElementById("shotTabEn")?.addEventListener("click", () => updateSettingsScreenshot("en"));

  document.getElementById("langToggle")?.addEventListener("click", () => {
    applyLanguage(currentLang === "ko" ? "en" : "ko");
  });
  document.getElementById("themeToggle")?.addEventListener("click", () => {
    applyTheme(currentTheme === "dark" ? "light" : "dark");
  });

  setupLightbox();
  applyLanguage(currentLang);
  applyTheme(currentTheme);
  loadGitHubData();
})();
