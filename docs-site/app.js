(() => {
  const OWNER = "sky923";
  const REPO  = "saeot";
  const REPO_API = `https://api.github.com/repos/${OWNER}/${REPO}`;

  const I18N = {
    ko: {
      "nav.preview": "미리보기",
      "nav.strengths": "왜 새옷인가요",
      "nav.downloads": "다운로드",
      "nav.features": "주요 기능",
      "nav.stars": "스타 추이",
      "nav.quickstart": "직접 빌드",
      "hero.title": "Windows 11의 모든 글자에<br />macOS의 선명함과 컬러 이모지를 입히다",
      "hero.subtitle": "<strong>새옷 (saeot)</strong>은 Windows ClearType 특유의 색 번짐을 없애고, FreeType 2.13.3으로 macOS처럼 균일하고 눈이 편안한 글꼴을 그려 주는 초경량 오픈소스 엔진입니다. 탐색기·브라우저·개발 도구부터 <strong>기본 콘솔(<code>cmd</code>/<code>pwsh</code>)과 오래된 창 제목 표시줄</strong>까지, 시스템 파일을 건드리지 않고 풀컬러 이모지와 함께 적용됩니다.",
      "hero.cta.download": "최신 버전 다운로드",
      "hero.cta.preview": "적용 화면 보기",
      "hero.cta.github": "GitHub 저장소",
      "hero.m1": "평상시 유휴 CPU",
      "hero.m2": "단축키 한 번에 순정 복귀",
      "hero.m3.num": "0개",
      "hero.m3": "외부 DLL · 시스템 파일 수정",
      "hero.m4": "Windows 11 전 아키텍처 네이티브",
      "ui.eyebrow": "LIVE SETTINGS & REAL RENDERING",
      "ui.title": "직접 보면서 클릭 한 번으로 맞추는 실시간 설정 창",
      "ui.sub": "복잡한 설정 파일을 메모장으로 고칠 필요가 없습니다. 밝은 배경과 어두운 배경을 나란히 보면서 내 모니터에 가장 편안한 글꼴 느낌을 바로 찾아보세요.",
      "ui.tab.ko": "한국어 UI",
      "ui.tab.en": "English UI",
      "ui.zoomHint": "🔍 이미지를 클릭하면 실제 1:1 픽셀 크기로 확대해 볼 수 있습니다",
      "ui.caption.ko": "실제 Windows 11에서 실행 중인 새옷 (saeot) 설정 창 — 라이트·다크 실시간 미리보기, 프리셋 및 픽셀 세부 옵션, 상태 배너",
      "ui.caption.en": "실제 Windows 11에서 실행 중인 새옷 (saeot) 영문 설정 창 — 언어 메뉴에서 재시작 없이 즉시 전환됩니다",
      "ui.c1.t": "한눈에 보이는 동작 상태",
      "ui.c1.d": "지금 적용 중인 픽셀 모드와 실행 권한, 후킹된 앱 개수를 상단 배너와 트레이 아이콘 색상(초록·회색·주황)으로 바로 확인할 수 있습니다.",
      "ui.c2.t": "라이트 · 다크 동시 실시간 미리보기",
      "ui.c2.d": "슬라이더를 움직이거나 옵션을 바꾸는 즉시 한글, 영문, 코드, 컬러 이모지가 실제 엔진으로 양쪽 배경에 그려져 차이를 바로 비교할 수 있습니다.",
      "ui.c3.t": "프리셋부터 픽셀 단위 미세 조정까지",
      "ui.c3.d": "4가지 추천 프리셋(Sequoia·Light·Strong·Classic)은 물론, 그레이스케일/LCD 모드, 힌팅, 서브픽셀, 굴림·돋움 같은 내장 비트맵 무시(EBDT)까지 원하는 대로 고를 수 있습니다.",
      "ui.c4.t": "자동 저장과 0.001초 원상 복구",
      "ui.c4.d": "바꾼 설정은 재부팅 후에도 그대로 유지됩니다. 언제든 기본값으로 되돌리거나 <code>Ctrl+Alt+Shift+F12</code>를 눌러 즉시 Windows 기본 화면으로 돌아갈 수 있습니다.",
      "proof.badge": "실제 1:1 픽셀 비교",
      "proof.title": "새옷 (saeot) macOS Sequoia + 컬러 이모지 vs Windows 기본 ClearType",
      "proof.desc": "포토샵이나 웹 시뮬레이션이 아닌, Windows 11에서 실제로 렌더링된 픽셀을 1:1로 캡처했습니다. 한글 획의 고른 농도, RGB 색 번짐이 사라진 깔끔한 윤곽선, 생생한 컬러 이모지를 직접 비교해 보세요.",
      "proof.caption": "위: 새옷 (saeot) macOS Sequoia + 풀컬러 이모지 (색 번짐 없음) · 아래: Windows 기본 ClearType (RGB 색 번짐 + 흑백 이모지)",
      "conhost.badge": "v1.4.9 NEW · Windows 기본 콘솔 지원",
      "conhost.title": "<code>conhost.exe</code> (cmd · pwsh)에서도 macOS 폰트와 풀컬러 이모지 그대로",
      "conhost.desc": "Windows 기본 콘솔 호스트(<code>conhost.exe</code>)로 연 <code>cmd</code>와 <code>pwsh</code> 창에도 이제 macOS 글꼴 렌더링과 컬러 이모지가 자연스럽게 적용됩니다. 화면에 열린 콘솔 창만 똑똑하게 감지하므로 백그라운드 콘솔 작업에는 부담을 주지 않습니다.",
      "conhost.caption": "왼쪽: Windows 기본 conhost.exe (거친 글꼴 + 흑백 선화 이모지) · 오른쪽: 새옷 적용 conhost.exe (Cascadia Mono 가변 굵기 + 셀 맞춤 풀컬러·ZWJ 이모지)",
      "why.eyebrow": "WHY SAEOT",
      "why.title": "왜 기존 폰트 렌더링 도구 대신 '새옷'일까요?",
      "why.sub": "고해상도·OLED·ARM64로 바뀐 최신 Windows 11 환경에 맞춰, 눈의 편안함과 시스템 안정성을 최우선으로 처음부터 다시 만들었습니다.",
      "why.s1.tag": "01 · 눈이 편안한 선명함",
      "why.s1.t": "색 번짐 없는 정통 macOS 타이포그래피",
      "why.s1.d": "Windows ClearType의 RGB 색 번짐은 특히 OLED나 고해상도 모니터에서 글자를 지저분하게 만듭니다. 새옷은 FreeType 2.13.3으로 macOS 특유의 자연스러운 획 보정, 감마 1.80, 밝은/어두운 화면별 맞춤 대비를 재현해 장시간 읽어도 눈이 편안합니다.",
      "why.s2.tag": "02 · 빈틈없는 앱 지원",
      "why.s2.t": "최신 앱부터 기본 콘솔, 오래된 창 제목까지",
      "why.s2.d": "탐색기·설정·Windows Terminal 같은 최신 WinUI 앱은 물론, Firefox·Chrome·Edge·VS Code·Qt 앱(P4V/P4Merge 등), <strong><code>conhost.exe</code>의 <code>cmd</code>/<code>pwsh</code></strong>, 그리고 늘 흑백으로 깨지던 오래된 Win32 프로그램과 창 제목 표시줄까지 모두 풀컬러 이모지와 함께 깔끔하게 그려 냅니다.",
      "why.s3.tag": "03 · 체감되는 가벼움",
      "why.s3.t": "평상시 CPU 0.00%, 메모리 90% 절감, 설치 부담 제로",
      "why.s3.d": "계속 백그라운드를 감시하며 CPU를 쓰지 않고, 창이 열릴 때만 반응하는 이벤트 방식으로 동작합니다. 폰트 파일도 프로세스마다 복사하지 않고 OS와 공유하며, 별도 런타임(VC++ 재배포 패키지) 설치 없이 압축만 풀면 바로 실행됩니다.",
      "why.s4.tag": "04 · ARM64 네이티브 & 안심 복구",
      "why.s4.t": "Snapdragon X 네이티브 지원 + 시스템 파일 무변경",
      "why.s4.d": "x64/x86은 물론 Surface Pro·Snapdragon X 같은 Windows 11 ARM64에서도 자체 네이티브 엔진으로 빠르게 동작합니다. Windows 시스템 파일은 단 하나도 건드리지 않으며, Chrome/Edge 보안 정책(CIG) 충돌 방지와 0.001초 긴급 복구까지 7단계 안전장치를 갖췄습니다.",
      "cmp.col.item": "비교 항목",
      "cmp.col.native": "Windows 기본 (ClearType)",
      "cmp.col.legacy": "기존 폰트 도구 (MacType 등)",
      "cmp.col.saeot": "새옷 (saeot)",
      "cmp.r1.k": "글꼴 표현 품질",
      "cmp.r1.n": "가늘고 RGB 색 번짐 발생",
      "cmp.r1.l": "구형 GDI 중심 · 최신 앱 부분 지원",
      "cmp.r1.s": "✓ 색 번짐 없는 macOS 광학 렌더링 (최신·구형 앱 전 계층)",
      "cmp.r2.k": "컬러 이모지 (콘솔·타이틀바 포함)",
      "cmp.r2.n": "기본 콘솔·레거시 창에서 흑백 선화",
      "cmp.r2.l": "미지원 또는 깨짐",
      "cmp.r2.s": "✓ 일반 앱 + conhost(cmd/pwsh) + 레거시 타이틀바까지 풀컬러",
      "cmp.r3.k": "Windows 11 ARM64 지원",
      "cmp.r3.n": "기본 내장",
      "cmp.r3.l": "미지원 (x86/x64 한정)",
      "cmp.r3.s": "✓ x64 · x86 · ARM64 전 아키텍처 네이티브 지원",
      "cmp.r4.k": "설정 및 실시간 미리보기",
      "cmp.r4.n": "제한적인 구형 ClearType 마법사",
      "cmp.r4.l": "어려운 INI 파일 수동 편집",
      "cmp.r4.s": "✓ 라이트/다크 실시간 미리보기 + 클릭 한 번으로 옵션 조정",
      "cmp.r5.k": "성능 및 메모리 효율",
      "cmp.r5.n": "OS 내장",
      "cmp.r5.l": "주기적 감시·앱별 폰트 중복 점유",
      "cmp.r5.s": "✓ 유휴 CPU 0.00% · 제로카피 공유로 RAM 90%+ 절감",
      "cmp.r6.k": "안전성 & 원상 복구",
      "cmp.r6.n": "기본 상태",
      "cmp.r6.l": "재부팅·레지스트리 정리 필요",
      "cmp.r6.s": "✓ 시스템 파일 무수정 · Ctrl+Alt+Shift+F12 즉시 복구",
      "dl.title": "최신 미리 릴리스 (Pre-Release) 다운로드",
      "dl.loading": "GitHub Releases에서 최신 빌드를 불러오는 중...",
      "dl.recommended": "권장",
      "dl.x64.desc": "일반 Intel/AMD 64비트 Windows 11 PC용 패키지입니다. 32비트 앱 지원 헬퍼가 함께 들어 있습니다.",
      "dl.arm64.desc": "Snapdragon X, Surface Pro 등 Windows 11 on ARM 기기용 네이티브 패키지입니다.",
      "dl.x86.desc": "32비트 전용 테스트나 특수 레거시 환경을 위한 단독 x86 바이너리 패키지입니다.",
      "dl.btn": "ZIP 다운로드",
      "dl.verify": "파일 무결성 확인 및 변경 이력:",
      "dl.all": "모든 릴리스 보기 →",
      "feat.title": "일상에서 바로 체감되는 핵심 기능",
      "feat.sub": "외부 런타임 의존성 0개 · 시스템 파일 무변경 · 0.001초 즉시 순정 복귀",
      "feat.1.t": "내 모니터에 딱 맞는 픽셀 옵션",
      "feat.1.d": "OLED·고해상도에 최적인 그레이스케일부터 LCD RGB/BGR, 1비트 선명 모드, 힌팅·서브픽셀 단계, 굴림/돋움 내장 비트맵 무시(Chrome·Edge 포함)까지 실시간으로 전환합니다.",
      "feat.2.t": "콘솔·타이틀바까지 살아나는 컬러 이모지",
      "feat.2.d": "최신 앱은 물론 <code>conhost.exe</code>(<code>cmd</code>/<code>pwsh</code>), 오래된 Win32 프로그램과 창 제목 표시줄에서도 흑백 선화 대신 Windows 11 3D 컬러 이모지와 Apple Color Emoji를 선명하게 보여 줍니다.",
      "feat.3.t": "멀티모니터 · 배율 전환에도 흐트러짐 없이",
      "feat.3.d": "125%·150%·200% DPI 배율이나 해상도가 서로 다른 듀얼 모니터 사이를 오가도 글자 위치와 타이틀바 오버레이가 어긋나지 않습니다.",
      "feat.4.t": "설정 자동 저장 & 원클릭 초기화",
      "feat.4.d": "맞춰 둔 스타일, 픽셀 옵션, 언어 설정이 사용자 폴더에 자동 저장되어 재부팅 후에도 유지되며, 버튼 한 번으로 처음 상태로 돌아갈 수 있습니다.",
      "feat.5.t": "한국어 · 영어 기본 내장 + 간편한 언어 확장",
      "feat.5.d": "한국어와 영어를 재시작 없이 바로 바꿀 수 있고, <code>lang/</code> 폴더에 <code>.lang</code> 파일만 넣으면 누구나 새 언어를 추가할 수 있습니다.",
      "feat.6.t": "안심하고 쓰는 7단계 안전장치",
      "feat.6.d": "OS 파일은 건드리지 않으며, 앱 오류 시 해당 앱만 자동 우회하고 <code>Ctrl+Alt+Shift+F12</code>나 안전 모드에서 즉시 순정 Windows로 복귀합니다.",
      "star.title": "커뮤니티 현황 & Star History",
      "star.sub": "sky923/saeot 오픈소스 저장소의 실시간 스타와 다운로드 추이를 확인해 보세요.",
      "star.kpi.stars": "GitHub 스타",
      "star.kpi.forks": "포크 (Forks)",
      "star.kpi.downloads": "릴리스 다운로드",
      "star.kpi.latest": "최신 릴리스",
      "star.open": "Star History에서 보기 ↗",
      "qs.title": "직접 빌드하고 설치하기",
      "qs.sub": "소스 코드를 받은 뒤 PowerShell 스크립트 세 줄이면 빌드, 검증, 자동 시작 설치까지 끝납니다.",
      "qs.step1": "1. 저장소 복제 및 빌드 도구 점검",
      "qs.step2": "2. 전체 아키텍처 빌드 & 172항목 자동 테스트 (일반 권한)",
      "qs.step3": "3. 설치 및 자주 쓰는 CLI 명령 (설치는 ★ 관리자 권한 권장)"
    },
    en: {
      "nav.preview": "Preview",
      "nav.strengths": "Why saeot",
      "nav.downloads": "Downloads",
      "nav.features": "Features",
      "nav.stars": "Stars",
      "nav.quickstart": "Build",
      "hero.title": "Crisp macOS Typography &amp;<br />Color Emojis Everywhere on Windows 11",
      "hero.subtitle": "<strong>saeot (새옷)</strong> removes ClearType's RGB color fringing and renders smooth, balanced macOS-style text with FreeType 2.13.3. From Explorer, browsers, and dev tools to <strong>classic <code>conhost.exe</code> (<code>cmd</code>/<code>pwsh</code>) consoles and legacy Win32 title bars</strong> — with zero system file edits.",
      "hero.cta.download": "Download Latest",
      "hero.cta.preview": "See Live Preview",
      "hero.cta.github": "View on GitHub",
      "hero.m1": "Idle CPU Usage",
      "hero.m2": "One-Hotkey Native Revert",
      "hero.m3.num": "Zero",
      "hero.m3": "External DLLs or OS File Edits",
      "hero.m4": "All Windows 11 Archs Native",
      "ui.eyebrow": "LIVE SETTINGS & REAL RENDERING",
      "ui.title": "Tune Your Fonts Visually in Real Time",
      "ui.sub": "Forget hand-editing cryptic INI files. Compare Light and Dark backgrounds side-by-side and dial in the exact look your eyes prefer in seconds.",
      "ui.tab.ko": "Korean UI",
      "ui.tab.en": "English UI",
      "ui.zoomHint": "🔍 Click any screenshot to inspect at 1:1 native pixel resolution",
      "ui.caption.ko": "Live saeot settings window on Windows 11 (Korean UI) — dual Light/Dark FreeType preview, presets, pixel options, and status banner",
      "ui.caption.en": "Live saeot settings window on Windows 11 (English UI) — switch languages on the fly with zero restart",
      "ui.c1.t": "Clear Status at a Glance",
      "ui.c1.d": "Check your active pixel mode, privilege level, and live hooked app count right from the top banner and Green/Gray/Amber tray badge.",
      "ui.c2.t": "Live Light & Dark Side-by-Side Preview",
      "ui.c2.d": "Every slider drag immediately re-renders Hangul, Latin, code, and color emojis through the real FreeType engine on both backgrounds.",
      "ui.c3.t": "Presets Plus Fine-Grained Pixel Controls",
      "ui.c3.d": "Choose from 4 tuned presets (Sequoia, Light, Strong, Classic) or fine-tune Grayscale/LCD modes, Hinting, Subpixel steps, and EBDT bitmap bypass.",
      "ui.c4.t": "Auto-Saved Settings & 0.001s Escape Hatch",
      "ui.c4.d": "Your choices persist automatically across reboots. Reset to defaults in one click, or press <code>Ctrl+Alt+Shift+F12</code> to revert to native Windows instantly.",
      "proof.badge": "Real 1:1 Pixel Capture",
      "proof.title": "saeot macOS Sequoia + Color Emoji vs Windows Native ClearType",
      "proof.desc": "No mockups or browser filters — this is an actual pixel-for-pixel capture on Windows 11. Compare the even stroke weight, clean zero-fringe edges, and full-color emojis.",
      "proof.caption": "Top: saeot macOS Sequoia + Full-Color Emoji (Zero RGB Fringe) · Bottom: Windows Native ClearType (RGB Fringe + Monochrome Emoji)",
      "conhost.badge": "v1.4.9 NEW · Classic Windows Console Support",
      "conhost.title": "macOS Fonts &amp; Color Emojis Inside <code>conhost.exe</code> (cmd · pwsh)",
      "conhost.desc": "Classic <code>cmd</code> and <code>pwsh</code> windows hosted by <code>conhost.exe</code> now get smooth macOS font rendering and vibrant cell-fitted color emojis too. Only visible console windows are hooked, leaving headless background ConPTY hosts completely untouched.",
      "conhost.caption": "Left: Stock Windows conhost.exe (thin text + monochrome outline emojis) · Right: saeot-enhanced conhost.exe (variable-weight Cascadia Mono + full-color & ZWJ emojis)",
      "why.eyebrow": "WHY SAEOT",
      "why.title": "Why Choose saeot Over Legacy Font Tweakers?",
      "why.sub": "Designed from the ground up for today's Windows 11 HiDPI, OLED, and ARM64 PCs — putting visual comfort and OS safety first.",
      "why.s1.tag": "01 · Effortless Readability",
      "why.s1.t": "True macOS Typography Without ClearType Fringing",
      "why.s1.d": "ClearType's RGB subpixel fringing makes text look fuzzy on OLED and HiDPI displays. saeot recreates macOS optical stem darkening, 1.80 gamma, and separate Light/Dark contrast curves with FreeType 2.13.3 for all-day reading comfort.",
      "why.s2.tag": "02 · Every Window Covered",
      "why.s2.t": "From Modern WinUI Apps to Classic Consoles &amp; Title Bars",
      "why.s2.d": "Works seamlessly across Explorer, Settings, Windows Terminal, Firefox, Chrome, Edge, VS Code, Qt apps (P4V/P4Merge), <strong><code>conhost.exe</code> (<code>cmd</code>/<code>pwsh</code>)</strong>, and even legacy Win32 programs and window title bars — with vibrant full-color emojis.",
      "why.s3.tag": "03 · Noticeably Lightweight",
      "why.s3.t": "0.00% Idle CPU, 90% Less RAM, Zero Runtime Dependencies",
      "why.s3.d": "Uses event-driven window hooks instead of background polling and shares mapped font files across apps via the OS page cache. Statically linked so you never need VC++ redistributables — just unzip and run.",
      "why.s4.tag": "04 · ARM64 Native &amp; Built for Safety",
      "why.s4.t": "Snapdragon X Ready + Zero System File Edits",
      "why.s4.d": "Includes a custom native ARM64 hook engine alongside x64/x86 for Snapdragon X and Surface Pro devices. Never touches OS files, respects Chrome/Edge CIG security boundaries, and protects you with 7 safety layers plus 0.001s instant revert.",
      "cmp.col.item": "Comparison",
      "cmp.col.native": "Windows Native (ClearType)",
      "cmp.col.legacy": "Legacy Tools (e.g., MacType)",
      "cmp.col.saeot": "saeot (새옷)",
      "cmp.r1.k": "Text Clarity",
      "cmp.r1.n": "Thin strokes with RGB color fringing",
      "cmp.r1.l": "Mostly legacy GDI · partial modern support",
      "cmp.r1.s": "✓ Zero-fringe macOS optical rendering across modern & legacy apps",
      "cmp.r2.k": "Color Emojis (Consoles & Title Bars)",
      "cmp.r2.n": "Monochrome outlines in conhost & legacy bars",
      "cmp.r2.l": "Unsupported or broken",
      "cmp.r2.s": "✓ Full color across apps, conhost (cmd/pwsh), and legacy title bars",
      "cmp.r3.k": "Windows 11 ARM64 Native",
      "cmp.r3.n": "Built-in",
      "cmp.r3.l": "Unsupported (x86/x64 only)",
      "cmp.r3.s": "✓ Native x64 · x86 · ARM64 hook engines included",
      "cmp.r4.k": "Live Preview & Controls",
      "cmp.r4.n": "Limited ClearType wizard",
      "cmp.r4.l": "Manual INI profile editing",
      "cmp.r4.s": "✓ Side-by-side Light/Dark live preview + 1-click pixel controls",
      "cmp.r5.k": "Speed & Memory Footprint",
      "cmp.r5.n": "OS built-in",
      "cmp.r5.l": "Polling & per-process font duplication",
      "cmp.r5.s": "✓ 0.00% idle CPU · zero-copy font sharing (90%+ RAM saved)",
      "cmp.r6.k": "Safety & Instant Revert",
      "cmp.r6.n": "Default state",
      "cmp.r6.l": "Often needs reboot or registry cleanup",
      "cmp.r6.s": "✓ Zero OS file edits · Ctrl+Alt+Shift+F12 instant native revert",
      "dl.title": "Download Latest Pre-Release",
      "dl.loading": "Fetching the latest builds from GitHub Releases...",
      "dl.recommended": "Recommended",
      "dl.x64.desc": "For standard Intel/AMD 64-bit Windows 11 PCs. Includes the 32-bit WoW64 helper.",
      "dl.arm64.desc": "Native ARM64 build for Snapdragon X, Surface Pro, and Windows 11 on ARM devices.",
      "dl.x86.desc": "Standalone 32-bit x86 package for legacy environments and 32-bit testing.",
      "dl.btn": "Download ZIP",
      "dl.verify": "Verify file checksums & release notes:",
      "dl.all": "Browse all releases →",
      "feat.title": "Features You'll Notice Right Away",
      "feat.sub": "Zero External DLLs · Zero System File Edits · 0.001s Instant Revert",
      "feat.1.t": "Pixel Controls Tuned for Your Display",
      "feat.1.d": "Switch live between Grayscale (best for OLED/HiDPI), Subpixel LCD RGB/BGR, crisp 1-bit Aliased, Hinting, Subpixel steps, and EBDT embedded bitmap bypass (including Chrome/Edge).",
      "feat.2.t": "Vibrant Color Emojis — Even in cmd &amp; Title Bars",
      "feat.2.d": "Brings Windows 11 3D color emojis and Apple Color Emoji to modern apps, classic <code>conhost.exe</code> (<code>cmd</code>/<code>pwsh</code>) consoles, legacy Win32 tools, and window title bars.",
      "feat.3.t": "Rock-Solid Across Multi-Monitor &amp; DPI Changes",
      "feat.3.d": "Move windows freely between 100%, 125%, 150%, and 200% displays without blurry text or misaligned title bar overlays.",
      "feat.4.t": "Auto-Saved Preferences &amp; One-Click Reset",
      "feat.4.d": "Every style, pixel, and language choice is saved automatically in your user profile, with one-click reset whenever you want a fresh start.",
      "feat.5.t": "Korean &amp; English Built In + Drop-In Languages",
      "feat.5.d": "Switch between Korean and English instantly without restarting, or drop a UTF-8 <code>.lang</code> file into <code>lang/</code> to add any language.",
      "feat.6.t": "7-Layer Safety Net",
      "feat.6.d": "Zero OS file modifications, automatic per-app fallback on any fault, Safe Mode auto-bypass, and instant recovery via <code>Ctrl+Alt+Shift+F12</code>.",
      "star.title": "Community & Star History",
      "star.sub": "Live GitHub stars, downloads, and growth trend for sky923/saeot.",
      "star.kpi.stars": "GitHub Stars",
      "star.kpi.forks": "Forks",
      "star.kpi.downloads": "Release Downloads",
      "star.kpi.latest": "Latest Release",
      "star.open": "Open on Star History ↗",
      "qs.title": "Build &amp; Install from Source",
      "qs.sub": "Clone the repo and run three PowerShell commands to build all architectures, verify tests, and install.",
      "qs.step1": "1. Clone Repository & Check Build Tools",
      "qs.step2": "2. Build All Archs & Run 172 Automated Tests (Standard User)",
      "qs.step3": "3. Install & Useful CLI Commands (Admin Recommended for Install)"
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
