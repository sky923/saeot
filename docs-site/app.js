(() => {
  const OWNER = "sky923";
  const REPO  = "saeot";
  const REPO_API = `https://api.github.com/repos/${OWNER}/${REPO}`;
  const FALLBACK_TAG = "v1.4.14-experimental";
  const CACHE_KEY = "saeot_gh_cache_v2";
  const CACHE_TTL_MS = 5 * 60 * 1000;

  const I18N = {
    ko: {
      // Shared Nav & Footer
      "nav.home": "홈",
      "nav.features": "기능 · 미리보기",
      "nav.download": "다운로드 · 빌드",
      "nav.diagnostics": "호환성 · 진단",
      "nav.terms": "사용자 약관",
      "footer.copy": "새옷 (saeot) · MIT License · Portions © 2024 The FreeType Project",

      // Home
      "home.title": "Windows 11의 모든 글자에<br /><span class=\"hero-accent\">macOS 선명함과 컬러 이모지</span>를 입히다",
      "home.sub": "<strong>새옷(saeot)</strong>은 ClearType 특유의 RGB 색 번짐을 없애고 FreeType 2.13.3으로 macOS처럼 균일하고 편안한 글꼴을 그려 주는 초경량 오픈소스 엔진입니다. 탐색기·브라우저·개발 도구부터 기본 콘솔(<code>conhost.exe</code>)과 레거시 타이틀바까지 시스템 파일 수정 없이 적용됩니다.",
      "home.cta.dl": "실험적 버전 다운로드",
      "home.cta.feat": "기능 · 설정 창 보기",
      "home.cta.terms": "사용자 약관",
      "home.notice": "<strong>실험적 버전 안내:</strong> 다양한 Windows 프로그램과의 호환성을 집중 개선하는 단계입니다. 일부 앱에서 실행 오류나 렌더링 이상이 발생할 수 있으며, 문제 해결을 위해 전체 시도는 <code>saeot_diag.jsonl</code>에, 오류 내역은 별도 파일(<code>saeot_errors.jsonl</code>)에 로컬 기록됩니다. 사용 시 <a href=\"./terms.html\">사용자 약관</a>에 암묵적으로 동의한 것으로 간주됩니다.",
      "home.m1": "평상시 유휴 CPU",
      "home.m2": "단축키 한 번에 순정 복귀",
      "home.m3.num": "0개",
      "home.m3": "외부 DLL · 시스템 파일 수정",
      "home.m4": "Windows 11 전 아키텍처 네이티브",

      "home.proof.eyebrow": "REAL 1:1 PIXEL PROOF",
      "home.proof.title": "시뮬레이션이 아닌 실제 Windows 11 1:1 렌더링 캡처",
      "home.proof.sub": "이미지를 클릭하면 1:1 원본 픽셀 크기로 확대해 획의 농도와 색 번짐 제거 효과를 직접 확인할 수 있습니다.",
      "home.proof.c1.b": "데스크톱 · 앱 텍스트",
      "home.proof.c1.t": "macOS Sequoia + 컬러 이모지 vs ClearType",
      "home.proof.c1.d": "RGB 색 번짐 없이 균일한 한글·영문 획 농도와 풀컬러 이모지 렌더링을 비교해 보세요.",
      "home.proof.c1.cap": "위: 새옷 macOS Sequoia (색 번짐 없음 · 컬러 이모지) / 아래: Windows 기본 ClearType",
      "home.proof.c2.b": "Windows 기본 콘솔 (conhost.exe)",
      "home.proof.c2.t": "cmd · pwsh에서도 macOS 폰트와 풀컬러 이모지",
      "home.proof.c2.d": "화면에 표시된 콘솔 창만 선별 감지해 헤드리스 ConPTY에 부담 없이 가변 굵기와 컬러 이모지를 적용합니다.",
      "home.proof.c2.cap": "왼쪽: Windows 기본 conhost.exe / 오른쪽: 새옷 적용 (Cascadia Mono 가변 굵기 + 풀컬러 이모지)",

      "home.hub.eyebrow": "EXPLORE SAEOT",
      "home.hub.title": "필요한 정보를 페이지별로 빠르게 살펴보세요",
      "home.hub.sub": "한 페이지에 길게 늘어놓지 않고 목적에 맞게 깔끔하게 분리했습니다.",
      "home.hub.1.t": "기능 · 설정 창 · 비교표",
      "home.hub.1.d": "실시간 라이트/다크 미리보기 설정 창, 픽셀·EBDT 옵션, 기존 도구와의 차이 및 브라우저별 적용 범위를 확인하세요.",
      "home.hub.2.t": "다운로드 · CLI · 소스 빌드",
      "home.hub.2.d": "x64 · ARM64 · x86 실험적 버전 ZIP 다운로드, SHA256 무결성 검증, 원클릭 복사 CLI 명령과 복구 방법을 안내합니다.",
      "home.hub.3.t": "호환성 목표 · 진단 로그",
      "home.hub.3.d": "saeot_diag.jsonl과 오류 전용 saeot_errors.jsonl 분리 구조, 쉬운 오류 코드 해설, 커널 샌드박스 보호 정책을 설명합니다.",
      "home.hub.4.t": "실험적 버전 사용자 약관",
      "home.hub.4.d": "실험적 버전의 호환성 위험, 로컬 진단 로깅(외부 전송 없음), 즉시 복구 방법, 암묵적 동의 및 오픈소스 라이선스 전문입니다.",

      "home.cta2.t": "지금 바로 Windows 11에 새옷을 입혀 보세요",
      "home.cta2.d": "시스템 파일을 수정하지 않으며, Ctrl+Alt+Shift+F12로 언제든 0.001초 만에 기본 화면으로 돌아갈 수 있습니다.",
      "home.cta2.b1": "최신 패키지 받기",
      "home.cta2.b2": "호환성 · 진단 구조 보기",

      // Features Page
      "feat.hero.t": "일상에서 바로 체감되는 핵심 기능과 실시간 설정",
      "feat.hero.d": "복잡한 설정 파일 편집 없이 라이트·다크 배경을 나란히 보며 프리셋, 픽셀 모드, EBDT 미러와 진단 상태를 한눈에 제어합니다.",
      "feat.ui.eyebrow": "LIVE SETTINGS WINDOW",
      "feat.ui.title": "직접 보면서 클릭 한 번으로 맞추는 설정 창",
      "feat.ui.sub": "슬라이더와 픽셀 옵션을 바꾸는 즉시 실제 FreeType 엔진으로 미리보기가 갱신되며, 재부팅 후에도 설정이 유지됩니다.",
      "feat.ui.ko": "한국어 UI",
      "feat.ui.en": "English UI",
      "feat.ui.zoom": "🔍 이미지를 클릭하면 1:1 픽셀로 확대됩니다",
      "feat.ui.capKo": "한국어 UI — 라이트·다크 동시 미리보기, 프리셋·픽셀·EBDT 미러 제어, 실시간 호환성 알림 및 전용 검사 창",
      "feat.ui.capEn": "English UI — 설정 창 언어 메뉴에서 재시작 없이 즉시 전환됩니다",
      "feat.c1.t": "한눈에 보이는 상태 배너 & 실패 감지",
      "feat.c1.d": "활성 픽셀 모드, 권한 상태, 후킹된 앱 수는 물론 호환성 문제 감지 시 즉시 경고 배너와 트레이 알림을 표시합니다.",
      "feat.c2.t": "라이트 · 다크 동시 실시간 미리보기",
      "feat.c2.d": "한글·영문·코드·컬러 이모지를 밝은 배경과 어두운 배경에 동시에 그려 모니터별 최적 농도를 바로 찾습니다.",
      "feat.c3.t": "전용 EBDT 미러 & 진단 로그 검사 창",
      "feat.c3.d": "단순 팝업이 아닌 Windows 11 스타일 모달 창으로 폰트별 EBDT 미러 상태와 쉬운 오류 코드 해설을 확인합니다.",
      "feat.c4.t": "자동 저장과 0.001초 원상 복구",
      "feat.c4.d": "모든 옵션은 %LOCALAPPDATA%\\saeot\\saeot.ini에 자동 저장되며, Ctrl+Alt+Shift+F12로 즉시 순정 복귀합니다.",

      "feat.core.eyebrow": "CORE CAPABILITIES",
      "feat.core.title": "최신 Windows 11을 위해 처음부터 설계한 6가지 강점",
      "feat.1.t": "정밀 픽셀 & EBDT 내장 비트맵 무시",
      "feat.1.d": "그레이스케일(OLED/HiDPI 권장), LCD RGB/BGR, 1비트 선명 모드, 힌팅·서브픽셀 단계와 굴림/돋움 EBDT 제거 미러를 지원합니다.",
      "feat.2.t": "콘솔 · 레거시 타이틀바까지 풀컬러 이모지",
      "feat.2.d": "최신 앱뿐 아니라 conhost.exe(cmd/pwsh)와 오래된 Win32 창 제목 표시줄에서도 COLRv1·sbix·CBDT 컬러 이모지를 출력합니다.",
      "feat.3.t": "멀티모니터 · Per-Monitor DPI v2 완벽 대응",
      "feat.3.d": "125%·150%·200% 배율과 서로 다른 해상도 모니터를 오가도 글자 위치, 굵기, 타이틀바 오버레이가 흐트러지지 않습니다.",
      "feat.4.t": "초경량 제로카피 & 이벤트 기반 아키텍처",
      "feat.4.d": "OS 파일 매핑으로 사설 RAM 90% 이상을 절감하고, SetWinEventHook 기반 선별 인젝션으로 유휴 CPU 0.00%를 유지합니다.",
      "feat.5.t": "외부 DLL 0개 · ARM64 네이티브 훅",
      "feat.5.d": "/MT 정적 링크로 외부 런타임 의존성이 없으며, x64·x86(MinHook)과 자체 구현 ARM64 인라인 트램펄린 훅을 모두 지원합니다.",
      "feat.6.t": "확장형 다국어 (한국어 · English · 외부팩)",
      "feat.6.d": "한국어와 영어를 기본 내장하고 lang/ 폴더에 UTF-8 .lang 파일만 추가하면 재컴파일 없이 새 언어를 즉시 적용할 수 있습니다.",

      "feat.cmp.eyebrow": "COMPARISON",
      "feat.cmp.title": "Windows 기본 · 기존 도구 · 새옷(saeot) 비교",
      "feat.cmp.h0": "항목",
      "feat.cmp.h1": "Windows 기본 (ClearType)",
      "feat.cmp.h2": "기존 폰트 렌더링 도구",
      "feat.cmp.h3": "새옷 (saeot)",
      "feat.cmp.r1.k": "OLED · 고해상도 색 번짐",
      "feat.cmp.r1.a": "RGB 서브픽셀 색 번짐 발생",
      "feat.cmp.r1.b": "구형 LCD 서브픽셀 위주",
      "feat.cmp.r1.c": "✓ macOS 순수 그레이스케일 + LCD 선택 지원",
      "feat.cmp.r2.k": "WinUI 3 · DirectWrite · 콘솔",
      "feat.cmp.r2.a": "기본 ClearType (콘솔 흑백 이모지)",
      "feat.cmp.r2.b": "GDI 위주, 최신 앱·콘솔 미적용 다수",
      "feat.cmp.r2.c": "✓ GDI·DirectWrite·D2D·GDI+·conhost·타이틀바 전면 지원",
      "feat.cmp.r3.k": "아키텍처 지원",
      "feat.cmp.r3.a": "OS 기본",
      "feat.cmp.r3.b": "주로 x86/x64 한정",
      "feat.cmp.r3.c": "✓ x64 · x86 · ARM64 네이티브 정적 빌드",
      "feat.cmp.r4.k": "진단 · 호환성 안전장치",
      "feat.cmp.r4.a": "해당 없음",
      "feat.cmp.r4.b": "문제 시 원인 파악 어려움",
      "feat.cmp.r4.c": "✓ SEH 서킷 브레이커 · 분리 오류 로그 · 쉬운 코드 해설",
      "feat.cmp.r5.k": "원상 복구",
      "feat.cmp.r5.a": "기본 상태",
      "feat.cmp.r5.b": "재부팅·레지스트리 정리 필요",
      "feat.cmp.r5.c": "✓ 시스템 파일 무수정 · Ctrl+Alt+Shift+F12 즉시 복구",

      "feat.br.eyebrow": "BROWSER & APP COVERAGE",
      "feat.br.title": "브라우저 및 앱 유형별 적용 방식",
      "feat.br.h0": "브라우저 / 앱 유형",
      "feat.br.h1": "UI (탭 · 메뉴 · 창)",
      "feat.br.h2": "본문 렌더링 방식",
      "feat.br.r1.k": "Mozilla Firefox (웹 100% 권장)",
      "feat.br.r1.a": "FreeType 직접 적용",
      "feat.br.r1.b": "부모 · WebRender GPU FreeType 직접 적용 (콘텐츠 샌드박스는 안전 보호)",
      "feat.br.r2.k": "Chrome · Edge · WebView2",
      "feat.br.r2.a": "FreeType 직접 적용",
      "feat.br.r2.b": "CIG 보호 렌더러에 Avalon.Graphics 감마·대비 동기화 + EBDT 제거 미러 공급",
      "feat.br.r3.k": "Electron · Qt · CEF · WinUI 3",
      "feat.br.r3.a": "FreeType 직접 적용",
      "feat.br.r3.b": "QueueUserAPC 조기 주입 및 DirectWrite/GDI/GetGlyphOutline 전면 적용",
      "feat.br.r4.k": "Windows 기본 콘솔 (conhost.exe)",
      "feat.br.r4.a": "가시 창만 선별 적용",
      "feat.br.r4.b": "가변 폰트 wght + 고정폭 셀 맞춤 풀컬러 이모지 (헤드리스 ConPTY 미간섭)",

      // Download Page
      "dl.hero.t": "실험적 버전 다운로드 및 CLI · 빌드 가이드",
      "dl.hero.d": "사용 중인 Windows 11 아키텍처에 맞는 ZIP 패키지를 내려받아 바로 실행하거나 소스에서 직접 빌드할 수 있습니다.",
      "dl.sec.title": "아키텍처별 최신 실험적 버전 패키지",
      "dl.loading": "GitHub Releases에서 최신 빌드를 확인하는 중...",
      "dl.rec": "일반 PC 권장",
      "dl.x64.d": "일반 Intel/AMD 64비트 Windows 11 PC용 통합 패키지입니다. 32비트 앱 지원 헬퍼(WoW64)가 포함됩니다.",
      "dl.arm64.d": "Snapdragon X, Surface Pro 등 Windows 11 on ARM 기기용 네이티브 인라인 훅 패키지입니다.",
      "dl.x86.d": "32비트 전용 테스트나 특수 레거시 환경 검증을 위한 단독 x86 바이너리 패키지입니다.",
      "dl.btn": "ZIP 다운로드",
      "dl.verify": "무결성 검증 및 변경 이력:",
      "dl.all": "GitHub Releases 전체 보기 ↗",
      "dl.cli.eyebrow": "CLI & SOURCE BUILD",
      "dl.cli.title": "설치 · 제어 CLI 명령어와 소스 빌드",
      "dl.cli.sub": "오른쪽 상단 복사 버튼으로 PowerShell에 바로 붙여넣어 실행할 수 있습니다.",
      "dl.copy": "복사",
      "dl.copied": "복사됨 ✓",
      "dl.rec.eyebrow": "SAFETY & INSTANT RECOVERY",
      "dl.rec.title": "언제든 0.001초 만에 Windows 순정으로 복귀",
      "dl.rec.1.t": "긴급 복구 단축키",
      "dl.rec.1.d": "화면이 어색하거나 문제가 생기면 <code>Ctrl + Alt + Shift + F12</code>를 누르세요. 즉시 모든 훅이 우회되고 순정 ClearType/Avalon 설정이 복원됩니다.",
      "dl.rec.2.t": "부팅 우회 & 안전 모드",
      "dl.rec.2.d": "로그인 직후 <code>Left Ctrl + Left Shift</code>를 누르고 있으면 비활성 대기 모드로 시작하며, Windows 안전 모드에서는 자동으로 완전 중단됩니다.",
      "dl.rec.3.t": "독립 복구 스크립트",
      "dl.rec.3.d": "<code>saeot_cli stop</code> 또는 <code>scripts\\restore-native.ps1</code>로 서비스·작업 스케줄러·백업 레지스트리를 바이너리 없이도 완전 복원합니다.",
      "dl.star.eyebrow": "COMMUNITY",
      "dl.star.title": "GitHub Star History",
      "dl.star.sub": "새옷은 MIT 라이선스 오픈소스 프로젝트입니다. 스타와 이슈 제보가 호환성 개선에 큰 힘이 됩니다.",

      // Diagnostics Page
      "diag.hero.t": "모든 프로그램 안정화를 향한 호환성 진단 체계",
      "diag.hero.d": "건드리면 안 되는 필수 OS·보안 프로세스를 제외한 모든 Windows 프로그램에서 안정적으로 동작하도록 구조화 진단 로깅과 실시간 알림을 내장했습니다.",
      "diag.split.eyebrow": "DUAL-FILE JSONL LOGGING",
      "diag.split.title": "전체 시도 로그와 오류 전용 로그를 깔끔하게 분리",
      "diag.split.sub": "일반 동작 이력과 실제 문제가 발생한 항목을 별도 파일로 나누어, 사용자와 개발자 모두 원인만 즉시 확인할 수 있습니다.",
      "diag.f1.b": "전체 추적 로그 (ALL EVENTS)",
      "diag.f1.t": "렌더링 · 주입 시도 전체 기록",
      "diag.f1.d": "서비스 시작, 프로세스 주입 시도, 커널 샌드박스 건너뜀(INFO), 정상 로드 완료까지 시간순 JSONL로 기록합니다.",
      "diag.f2.b": "오류 전용 로그 (PROBLEMS ONLY)",
      "diag.f2.t": "경고 · 오류 · 예외만 별도 분리",
      "diag.f2.d": "WARN · ERROR · FAULT가 발생한 경우에만 별도 파일에 분리 기록하고, 공유 메모리 IPC(v2)로 설정 창과 트레이에 즉시 알립니다.",
      "diag.ex.eyebrow": "PLAIN-LANGUAGE ERROR INSPECTOR",
      "diag.ex.title": "어려운 OS 오류 코드도 설정 창에서 쉽게 이해",
      "diag.ex.sub": "설정 창의 [진단 로그 확인...] 전용 창과 <code>saeot_cli logs</code>가 Win32 · HRESULT · SEH 코드를 쉬운 문장과 권장 조치로 풀이해 보여 줍니다.",
      "diag.ex.1.t": "SEH 0xC0000005 (ACCESS_VIOLATION)",
      "diag.ex.1.d": "유효하지 않은 메모리 접근을 SEH 서킷 브레이커가 즉시 가로채 앱 강제 종료를 막고 해당 프로세스만 Windows 기본 폰트로 자동 전환합니다.",
      "diag.ex.2.t": "HRESULT 0x88985004 (DWRITE_E_FILEACCESS)",
      "diag.ex.2.d": "DirectWrite 폰트 파일 접근 권한(AppContainer/LPAC ACL 등) 제한 원인을 안내하고 EBDT 미러·권한 복구 조치를 제시합니다.",
      "diag.ex.3.t": "Win32 5 (ACCESS_DENIED)",
      "diag.ex.3.d": "고권한 앱·보안 보호 프로세스(PPL/안티치트) 또는 종료 중인 프로세스로 인한 접근 거부를 정확히 구분해 설명합니다.",
      "diag.sb.eyebrow": "KERNEL SANDBOX & PRIVACY",
      "diag.sb.title": "건드리지 않아야 할 프로세스는 커널 수준에서 안전 보호",
      "diag.sb.1.t": "CIG · Win32kLockdown · Untrusted 자동 감지",
      "diag.sb.1.d": "MicrosoftSignedOnly(Chrome/Edge), DisallowWin32kSystemCalls(Firefox 콘텐츠), Untrusted 토큰 프로세스는 커널 정책을 존중해 자동 건너뜁니다.",
      "diag.sb.2.t": "외부 자동 전송 없음 (100% 로컬)",
      "diag.sb.2.d": "모든 진단 로그는 사용자 PC 로컬 폴더에만 저장되며 외부 서버로 전송되지 않습니다. 언제든 <code>saeot_cli logs clear</code>로 비울 수 있습니다.",
      "diag.sb.3.t": "GetLastError() 전역 무결성 보존",
      "diag.sb.3.d": "TLS/로더 훅 전역에 LastErrorGuard를 적용해 SystemSettings.exe 같은 OS·UWP 앱의 에러 코드 폴백 분기를 100% 보존합니다.",

      // Terms Page
      "terms.hero.t": "실험적 버전 안내 및 사용자 약관",
      "terms.hero.d": "본 약관은 CLI(<code>saeot_cli terms</code>) 및 환경설정 창 [사용자 약관...]에서도 동일하게 확인할 수 있습니다.",
      "terms.p1": "실험적 버전 (Experimental)",
      "terms.p2": "진단 로그 100% 로컬 저장",
      "terms.p3": "사용 시 암묵적 동의",
      "terms.1.t": "실험적 버전 성격",
      "terms.1.b": "새옷(saeot)은 현재 <strong>실험적 버전(Experimental Version)</strong>으로 배포되며, 다양한 Windows 11 환경 및 서드파티 프로그램과의 호환성 문제를 분석·개선하는 단계에 있습니다.",
      "terms.2.t": "호환성 위험과 프로젝트 목표",
      "terms.2.b": "사용 중 불특정 다수의 프로그램이 실행되지 않거나 강제 종료되거나 글자가 비정상적으로 렌더링될 수 있습니다. 새옷은 OS 커널·보안·시스템 보호 등 건드리면 안 되는 필수 제외 대상을 제외한 <strong>모든 프로그램에서 안정적으로 동작하는 것</strong>을 목표로 지속적으로 개선됩니다.",
      "terms.3.t": "로컬 진단 로깅 및 실시간 실패 알림",
      "terms.3.b": "호환성 문제 해결을 위해 프로세스 렌더링 시도 내역은 <code>%ProgramData%\\saeot\\logs\\saeot_diag.jsonl</code>에, 경고·오류·예외 등 문제 내역은 별도의 <code>%ProgramData%\\saeot\\logs\\saeot_errors.jsonl</code> 파일(권한 제한 시 <code>%LOCALAPPDATA%\\saeot\\logs\\</code>)에 기록됩니다. 로그에는 프로세스 이름·경로·아키텍처·오류 코드 등 기술 정보가 포함되며 외부로 자동 전송되지 않습니다. 실패가 감지되면 설정 창과 트레이에서 즉시 알려주며, 언제든 열람하거나 삭제(<code>saeot_cli logs clear</code>)할 수 있습니다.",
      "terms.4.t": "즉시 순정 복구 및 책임 제한",
      "terms.4.b": "문제가 발생하면 <code>Ctrl+Alt+Shift+F12</code> 단축키, <code>saeot_cli stop</code>, <code>scripts\\restore-native.ps1</code>, 또는 Windows 안전 모드로 즉시 기본 폰트로 복귀할 수 있습니다. 본 소프트웨어는 있는 그대로(AS-IS) 제공되며, 실험적 버전 사용으로 인한 프로그램 오동작이나 데이터 손실에 대해 개발자는 법적 책임을 지지 않습니다.",
      "terms.5.t": "사용에 따른 암묵적 동의",
      "terms.5.b": "본 실험적 버전을 다운로드하여 설치·실행·사용하는 경우, 위 호환성 위험과 로컬 진단 로깅을 포함한 본 사용자 약관의 모든 내용에 <strong>암묵적으로 동의</strong>한 것으로 간주됩니다. 약관에 동의하지 않는 경우 즉시 사용을 중단하고 <code>saeot_cli uninstall</code>로 제거해 주세요.",
      "terms.lic.eyebrow": "OPEN SOURCE LICENSES",
      "terms.lic.title": "라이선스 및 서드파티 고지",
      "terms.lic.1": "<strong>새옷(saeot) 소스코드 &amp; ARM64 인라인 훅:</strong> MIT License",
      "terms.lic.2": "<strong>FreeType 2.13.3:</strong> The FreeType Project License (FTL) — Portions © 2024 The FreeType Project",
      "terms.lic.3": "<strong>MinHook v1.3.4 &amp; HDE 32/64:</strong> BSD 2-Clause License"
    },
    en: {
      // Shared Nav & Footer
      "nav.home": "Home",
      "nav.features": "Features",
      "nav.download": "Download",
      "nav.diagnostics": "Diagnostics",
      "nav.terms": "Terms",
      "footer.copy": "saeot · MIT License · Portions © 2024 The FreeType Project",

      // Home
      "home.title": "Bring <span class=\"hero-accent\">macOS Crispness &amp; Color Emoji</span><br />to Every Font on Windows 11",
      "home.sub": "<strong>saeot</strong> replaces ClearType's RGB fringing with FreeType 2.13.3 rendering tuned for macOS-like stroke weight and clarity. It spans Explorer, browsers, dev tools, classic <code>conhost.exe</code> consoles, and legacy title bars without altering a single OS file.",
      "home.cta.dl": "Download Experimental Version",
      "home.cta.feat": "Explore Features & UI",
      "home.cta.terms": "User Terms",
      "home.notice": "<strong>Experimental Version Notice:</strong> saeot is actively hardening compatibility across Windows applications. Some apps may fail to launch or render incorrectly. Full traces are logged locally to <code>saeot_diag.jsonl</code> and problems are isolated in <code>saeot_errors.jsonl</code>. Using this build implies acceptance of the <a href=\"./terms.html\">User Terms</a>.",
      "home.m1": "Idle CPU Usage",
      "home.m2": "One-Hotkey Native Restore",
      "home.m3.num": "Zero",
      "home.m3": "External DLLs or OS File Edits",
      "home.m4": "Native Windows 11 Architectures",

      "home.proof.eyebrow": "REAL 1:1 PIXEL PROOF",
      "home.proof.title": "Authentic 1:1 Windows 11 Pixel Captures",
      "home.proof.sub": "Click either capture to inspect at 1:1 native pixel resolution and compare stroke uniformity and color emoji clarity.",
      "home.proof.c1.b": "Desktop & App Text",
      "home.proof.c1.t": "macOS Sequoia + Color Emoji vs ClearType",
      "home.proof.c1.d": "Zero RGB color fringing, balanced optical stem darkening, and crisp full-color emoji.",
      "home.proof.c1.cap": "Top: saeot macOS Sequoia (zero RGB fringe, color emoji) / Bottom: Windows native ClearType",
      "home.proof.c2.b": "Classic Console (conhost.exe)",
      "home.proof.c2.t": "macOS Fonts & Full-Color Emoji in cmd / pwsh",
      "home.proof.c2.d": "Targets only visible interactive console windows while keeping headless ConPTY hosts untouched.",
      "home.proof.c2.cap": "Left: Windows default conhost.exe / Right: saeot (variable Cascadia Mono + cell-fitted color emoji)",

      "home.hub.eyebrow": "EXPLORE SAEOT",
      "home.hub.title": "Focused Pages — Dive Straight Into What You Need",
      "home.hub.sub": "Instead of one endless scroll, each area has its own dedicated page.",
      "home.hub.1.t": "Features, Settings UI & Matrix",
      "home.hub.1.d": "Inspect the live Light/Dark Settings window, pixel/EBDT options, legacy tool comparison, and browser coverage.",
      "home.hub.2.t": "Downloads, CLI & Source Build",
      "home.hub.2.d": "Grab x64, ARM64, or x86 experimental ZIPs, verify SHA256SUMS, copy CLI commands, and review instant recovery.",
      "home.hub.3.t": "Compatibility & Diagnostics",
      "home.hub.3.d": "See how saeot_diag.jsonl and saeot_errors.jsonl split traces from errors, explain OS error codes, and respect kernel sandboxes.",
      "home.hub.4.t": "Experimental User Terms",
      "home.hub.4.d": "Read the full experimental compatibility notice, local-only diagnostic logging policy, implicit consent, and licenses.",

      "home.cta2.t": "Give Windows 11 a Fresh Coat of Typography",
      "home.cta2.d": "Zero system files modified. Press Ctrl+Alt+Shift+F12 anytime to return to native Windows rendering in 0.001s.",
      "home.cta2.b1": "Get Latest Package",
      "home.cta2.b2": "View Diagnostic Architecture",

      // Features Page
      "feat.hero.t": "Everyday Typography Craft & Live Settings Control",
      "feat.hero.d": "Tune presets, pixel modes, EBDT bitmap bypass, and live diagnostics while watching real Light & Dark previews side by side.",
      "feat.ui.eyebrow": "LIVE SETTINGS WINDOW",
      "feat.ui.title": "Real-Time Visual Settings — No Manual Config Editing",
      "feat.ui.sub": "Every slider and pixel option renders live through the FreeType engine and persists automatically across reboots.",
      "feat.ui.ko": "Korean UI",
      "feat.ui.en": "English UI",
      "feat.ui.zoom": "🔍 Click image to zoom to 1:1 native pixels",
      "feat.ui.capKo": "Korean UI — live Light/Dark preview, presets, pixel & EBDT mirror controls, diagnostic alerts",
      "feat.ui.capEn": "English UI — switch languages instantly inside Settings with zero restart",
      "feat.c1.t": "At-a-Glance Status & Failure Alerts",
      "feat.c1.d": "Track active pixel mode, privilege level, hooked app count, and immediate compatibility alerts in the top banner and tray.",
      "feat.c2.t": "Simultaneous Light & Dark Preview",
      "feat.c2.d": "Preview Hangul, Latin, monospace code, and color emoji on both light and dark surfaces in real time.",
      "feat.c3.t": "Dedicated EBDT & Diagnostic Inspectors",
      "feat.c3.d": "Windows 11-styled modal inspector windows show per-font EBDT mirror status and plain-language OS error explanations.",
      "feat.c4.t": "Auto-Save & 0.001s Native Rollback",
      "feat.c4.d": "Settings save to %LOCALAPPDATA%\\saeot\\saeot.ini automatically, with one-click reset and Ctrl+Alt+Shift+F12 rollback.",

      "feat.core.eyebrow": "CORE CAPABILITIES",
      "feat.core.title": "Six Pillars Built for Modern Windows 11",
      "feat.1.t": "Precision Pixel & EBDT Bitmap Bypass",
      "feat.1.d": "Switch Grayscale (OLED/HiDPI), LCD RGB/BGR, 1-bit Aliased, hinting, subpixel phases, and EBDT-free mirror caches live.",
      "feat.2.t": "Color Emoji Even in Consoles & Legacy Titlebars",
      "feat.2.d": "Renders COLRv1, sbix, and CBDT full-color emoji across modern apps, conhost.exe (cmd/pwsh), and classic Win32 title bars.",
      "feat.3.t": "Per-Monitor DPI v2 & Multi-Monitor Precision",
      "feat.3.d": "Stays pixel-aligned across 125%, 150%, and 200% scaling transitions and mixed-DPI multi-monitor setups.",
      "feat.4.t": "Zero-Copy Memory & Event-Driven Engine",
      "feat.4.d": "OS read-only file mapping cuts private font RAM by 90%+, while SetWinEventHook attachment keeps idle CPU at 0.00%.",
      "feat.5.t": "Zero External DLLs · Native ARM64 Hooks",
      "feat.5.d": "Static /MT linking eliminates external runtime DLLs across x64, x86 (MinHook), and native ARM64 inline trampolines.",
      "feat.6.t": "Extensible Multi-Language Packs (i18n)",
      "feat.6.d": "Built-in Korean and English plus drop-in UTF-8 .lang files under lang/ with no recompilation required.",

      "feat.cmp.eyebrow": "COMPARISON",
      "feat.cmp.title": "Windows ClearType vs Legacy Tools vs saeot",
      "feat.cmp.h0": "Capability",
      "feat.cmp.h1": "Windows Native (ClearType)",
      "feat.cmp.h2": "Legacy Font Injectors",
      "feat.cmp.h3": "saeot",
      "feat.cmp.r1.k": "OLED & HiDPI Color Fringing",
      "feat.cmp.r1.a": "Noticeable RGB subpixel fringing",
      "feat.cmp.r1.b": "Legacy LCD subpixel focused",
      "feat.cmp.r1.c": "✓ Pure macOS Grayscale + optional LCD",
      "feat.cmp.r2.k": "WinUI 3 · DirectWrite · Console",
      "feat.cmp.r2.a": "Default ClearType (mono console emoji)",
      "feat.cmp.r2.b": "GDI-centric; misses modern apps/consoles",
      "feat.cmp.r2.c": "✓ Full GDI · DirectWrite · D2D · GDI+ · conhost · Titlebar",
      "feat.cmp.r3.k": "Architecture Coverage",
      "feat.cmp.r3.a": "OS Built-in",
      "feat.cmp.r3.b": "Mostly x86/x64 only",
      "feat.cmp.r3.c": "✓ Native x64 · x86 · ARM64 static builds",
      "feat.cmp.r4.k": "Diagnostics & Safety",
      "feat.cmp.r4.a": "N/A",
      "feat.cmp.r4.b": "Hard to diagnose failures",
      "feat.cmp.r4.c": "✓ SEH Circuit Breaker · Split Error Log · Code Explanations",
      "feat.cmp.r5.k": "Native Restoration",
      "feat.cmp.r5.a": "Default",
      "feat.cmp.r5.b": "Often needs reboot/registry cleanup",
      "feat.cmp.r5.c": "✓ Zero OS edits · Ctrl+Alt+Shift+F12 instant restore",

      "feat.br.eyebrow": "BROWSER & APP COVERAGE",
      "feat.br.title": "Rendering Coverage by Browser & App Type",
      "feat.br.h0": "Browser / App Type",
      "feat.br.h1": "UI Chrome",
      "feat.br.h2": "Page / Content Rendering",
      "feat.br.r1.k": "Mozilla Firefox (Recommended)",
      "feat.br.r1.a": "Direct FreeType",
      "feat.br.r1.b": "Direct FreeType in Browser & WebRender GPU (locked content sandboxes respected)",
      "feat.br.r2.k": "Chrome · Edge · WebView2",
      "feat.br.r2.a": "Direct FreeType",
      "feat.br.r2.b": "Avalon.Graphics macOS gamma/contrast sync + EBDT-free font mirrors for CIG renderers",
      "feat.br.r3.k": "Electron · Qt · CEF · WinUI 3",
      "feat.br.r3.a": "Direct FreeType",
      "feat.br.r3.b": "Early QueueUserAPC injection + DirectWrite, GDI & GetGlyphOutline hooks",
      "feat.br.r4.k": "Classic Console (conhost.exe)",
      "feat.br.r4.a": "Visible consoles only",
      "feat.br.r4.b": "Variable-weight wght + cell-fitted color emoji (headless ConPTY untouched)",

      // Download Page
      "dl.hero.t": "Download Experimental Builds & CLI / Build Guide",
      "dl.hero.d": "Download the prebuilt ZIP for your Windows 11 architecture or build all targets straight from source.",
      "dl.sec.title": "Latest Experimental Packages by Architecture",
      "dl.loading": "Checking GitHub Releases for the latest build...",
      "dl.rec": "Recommended",
      "dl.x64.d": "All-in-one package for 64-bit Intel/AMD Windows 11 PCs. Includes 32-bit WoW64 companion helper.",
      "dl.arm64.d": "Native ARM64 inline-hook package for Snapdragon X, Surface Pro, and Windows 11 on ARM devices.",
      "dl.x86.d": "Standalone 32-bit x86 package for dedicated 32-bit testing and legacy environments.",
      "dl.btn": "Download ZIP",
      "dl.verify": "Integrity verification & release history:",
      "dl.all": "View all GitHub Releases ↗",
      "dl.cli.eyebrow": "CLI & SOURCE BUILD",
      "dl.cli.title": "Essential CLI Commands & Building From Source",
      "dl.cli.sub": "Use the copy button in the top-right corner of each snippet to paste directly into PowerShell.",
      "dl.copy": "Copy",
      "dl.copied": "Copied ✓",
      "dl.rec.eyebrow": "SAFETY & INSTANT RECOVERY",
      "dl.rec.title": "Return to Native Windows Rendering in 0.001s",
      "dl.rec.1.t": "Emergency Kill Switch",
      "dl.rec.1.d": "Press <code>Ctrl + Alt + Shift + F12</code> anytime to bypass all hooks immediately and restore backed-up native ClearType/Avalon settings.",
      "dl.rec.2.t": "Boot Bypass & Safe Mode",
      "dl.rec.2.d": "Hold <code>Left Ctrl + Left Shift</code> at sign-in to start paused, or boot into Windows Safe Mode where saeot automatically stays inactive.",
      "dl.rec.3.t": "Standalone Restore Script",
      "dl.rec.3.d": "Run <code>saeot_cli stop</code> or <code>scripts\\restore-native.ps1</code> to remove tasks and restore native registry settings even without saeot binaries.",
      "dl.star.eyebrow": "COMMUNITY",
      "dl.star.title": "GitHub Star History",
      "dl.star.sub": "saeot is open source under the MIT License. Stars and compatibility reports directly guide every release.",

      // Diagnostics Page
      "diag.hero.t": "Compatibility Diagnostics Built to Stabilize Every App",
      "diag.hero.d": "Our goal is stable operation across every Windows application except mandatory OS/security protections — backed by structured local diagnostics and live alerts.",
      "diag.split.eyebrow": "DUAL-FILE JSONL LOGGING",
      "diag.split.title": "Clean Separation Between Traces and Problem Logs",
      "diag.split.sub": "Routine attachment traces and real failures live in separate JSONL files so issues surface instantly without noise.",
      "diag.f1.b": "Full Trace Log (ALL EVENTS)",
      "diag.f1.t": "All Rendering & Attachment Attempts",
      "diag.f1.d": "Chronological JSONL trace of service startup, injection attempts, kernel sandbox skips (INFO), and successful hook loads.",
      "diag.f2.b": "Dedicated Error Log (PROBLEMS ONLY)",
      "diag.f2.t": "Warnings, Errors & Faults Isolated",
      "diag.f2.d": "Captures only WARN, ERROR, and FAULT records in a dedicated file and notifies the Settings UI and tray immediately via SharedControl IPC v2.",
      "diag.ex.eyebrow": "PLAIN-LANGUAGE ERROR INSPECTOR",
      "diag.ex.title": "Cryptic OS Error Codes Translated Into Clear Guidance",
      "diag.ex.sub": "Both the Settings Diagnostic Inspector and <code>saeot_cli logs</code> decode Win32, HRESULT, and SEH codes into plain language with recommended next steps.",
      "diag.ex.1.t": "SEH 0xC0000005 (ACCESS_VIOLATION)",
      "diag.ex.1.d": "Intercepted by saeot's per-process SEH circuit breaker to prevent an app crash, immediately falling back that process to native Windows fonts.",
      "diag.ex.2.t": "HRESULT 0x88985004 (DWRITE_E_FILEACCESS)",
      "diag.ex.2.d": "Explains AppContainer/LPAC font file access restrictions and guides ACL or EBDT mirror refresh recovery.",
      "diag.ex.3.t": "Win32 5 (ACCESS_DENIED)",
      "diag.ex.3.d": "Distinguishes elevated targets, protected security/anti-cheat processes (PPL), and processes exiting normally mid-attachment.",
      "diag.sb.eyebrow": "KERNEL SANDBOX & PRIVACY",
      "diag.sb.title": "Kernel-Level Respect for Protected Processes & Privacy",
      "diag.sb.1.t": "CIG · Win32kLockdown · Untrusted Detection",
      "diag.sb.1.d": "Automatically skips MicrosoftSignedOnly (Chrome/Edge), DisallowWin32kSystemCalls (Firefox content), and Untrusted lockdown tokens cleanly.",
      "diag.sb.2.t": "Zero Network Telemetry (100% Local)",
      "diag.sb.2.d": "Diagnostic logs remain strictly on your local disk and are never uploaded. Clear them anytime with <code>saeot_cli logs clear</code>.",
      "diag.sb.3.t": "Global GetLastError() Preservation",
      "diag.sb.3.d": "LastErrorGuard wraps TLS and loader hooks so OS/UWP apps like SystemSettings.exe preserve exact fallback error codes.",

      // Terms Page
      "terms.hero.t": "Experimental Version Notice & User Terms",
      "terms.hero.d": "The same terms are always accessible via <code>saeot_cli terms</code> and the Settings window [User Terms...].",
      "terms.p1": "Experimental Version",
      "terms.p2": "100% Local Diagnostic Logs",
      "terms.p3": "Implicit Consent Upon Use",
      "terms.1.t": "Experimental Version Status",
      "terms.1.b": "saeot is currently distributed as an <strong>Experimental Version</strong> while system and third-party application compatibility is actively investigated and resolved.",
      "terms.2.t": "Compatibility Risks & Stability Goal",
      "terms.2.b": "Various applications may fail to launch, crash, or display incorrect text rendering while using this version. The project's goal is <strong>stable operation across all programs</strong> except mandatory-excluded OS kernel and security processes that must remain untouched.",
      "terms.3.t": "Local Diagnostic Logging & Real-Time Alerts",
      "terms.3.b": "To help diagnose compatibility issues, rendering traces are logged locally to <code>%ProgramData%\\saeot\\logs\\saeot_diag.jsonl</code> and warnings, errors, and faults are separated into <code>%ProgramData%\\saeot\\logs\\saeot_errors.jsonl</code> (or <code>%LOCALAPPDATA%\\saeot\\logs\\</code> when restricted). Logs record technical fields such as process name, path, architecture, and error codes; nothing is transmitted over the network. Failures are surfaced in the Settings window and tray and can be inspected or deleted anytime via <code>saeot_cli logs clear</code>.",
      "terms.4.t": "Instant Recovery & Disclaimer",
      "terms.4.b": "Press <code>Ctrl+Alt+Shift+F12</code>, run <code>saeot_cli stop</code> or <code>scripts\\restore-native.ps1</code>, or boot into Windows Safe Mode to restore native Windows rendering immediately. This software is provided AS-IS without warranty; the authors are not liable for malfunction or data loss resulting from experimental use.",
      "terms.5.t": "Implicit Agreement Upon Use",
      "terms.5.b": "By downloading, installing, running, or using this experimental version, you <strong>implicitly agree</strong> to all terms above, including compatibility risks and local diagnostic logging. If you do not agree, stop using saeot and uninstall it via <code>saeot_cli uninstall</code>.",
      "terms.lic.eyebrow": "OPEN SOURCE LICENSES",
      "terms.lic.title": "License & Third-Party Notices",
      "terms.lic.1": "<strong>saeot Source Code &amp; ARM64 Inline Hook:</strong> MIT License",
      "terms.lic.2": "<strong>FreeType 2.13.3:</strong> The FreeType Project License (FTL) — Portions © 2024 The FreeType Project",
      "terms.lic.3": "<strong>MinHook v1.3.4 &amp; HDE 32/64:</strong> BSD 2-Clause License"
    }
  };

  function getSaved(key) {
    try { return localStorage.getItem(key); } catch (_) { return null; }
  }
  function setSaved(key, val) {
    try { localStorage.setItem(key, val); } catch (_) {}
  }

  let currentLang = getSaved("saeot_lang") || ((navigator.language || "").toLowerCase().startsWith("ko") ? "ko" : "en");
  let currentShotLang = currentLang;
  let currentTheme = getSaved("saeot_theme") ||
    (window.matchMedia && window.matchMedia("(prefers-color-scheme: dark)").matches ? "dark" : "light");
  let latestRelease = null;
  let starCount = null;

  function formatBytes(bytes) {
    if (!bytes) return "";
    const mb = bytes / (1024 * 1024);
    return mb >= 1 ? `${mb.toFixed(2)} MB` : `${(bytes / 1024).toFixed(0)} KB`;
  }

  function updateDynamicMeta() {
    const badge = document.getElementById("releaseBadge");
    const meta = document.getElementById("releaseMeta");
    const starPill = document.getElementById("heroStarPill");
    const tag = latestRelease ? latestRelease.tag : FALLBACK_TAG;
    const prefix = currentLang === "ko" ? "실험적 버전" : "Experimental";

    if (badge) {
      badge.innerHTML = `<span class="badge-dot"></span>${prefix} · ${tag}`;
    }
    if (meta && latestRelease) {
      meta.removeAttribute("data-i18n");
      meta.textContent = currentLang === "ko"
        ? `최신 빌드: ${latestRelease.tag} (${latestRelease.date})`
        : `Latest build: ${latestRelease.tag} (${latestRelease.date})`;
    }
    if (starPill && typeof starCount === "number") {
      starPill.textContent = `★ ${starCount.toLocaleString()} Stars`;
    }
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
        ? "saeot Windows 11 settings window (English UI)"
        : "새옷 Windows 11 설정 창 (한국어 UI)";
    }
    if (cap) {
      const capKey = currentShotLang === "en" ? "feat.ui.capEn" : "feat.ui.capKo";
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

  function applyLanguage(lang, persist = true) {
    currentLang = lang === "en" ? "en" : "ko";
    if (persist) setSaved("saeot_lang", currentLang);
    document.documentElement.lang = currentLang;

    const dict = I18N[currentLang] || I18N.en;
    document.querySelectorAll("[data-i18n]").forEach((el) => {
      const k = el.getAttribute("data-i18n");
      if (dict[k]) el.innerHTML = dict[k];
    });

    const langBtn = document.getElementById("langToggle");
    if (langBtn) langBtn.textContent = currentLang === "ko" ? "EN" : "한국어";

    const path = (location.pathname || "").toLowerCase();
    const titles = currentLang === "ko"
      ? {
          features: "기능 · 미리보기 — 새옷 (saeot)",
          download: "다운로드 · 빌드 — 새옷 (saeot)",
          diagnostics: "호환성 · 진단 — 새옷 (saeot)",
          terms: "사용자 약관 — 새옷 (saeot)",
          home: "새옷 (saeot) — Windows 11 macOS 폰트 & 컬러 이모지 엔진"
        }
      : {
          features: "Features & Live UI — saeot",
          download: "Downloads & Build — saeot",
          diagnostics: "Compatibility & Diagnostics — saeot",
          terms: "User Terms — saeot",
          home: "saeot — macOS Font & Color Emoji Engine for Windows 11"
        };
    if (path.endsWith("features.html")) document.title = titles.features;
    else if (path.endsWith("download.html")) document.title = titles.download;
    else if (path.endsWith("diagnostics.html")) document.title = titles.diagnostics;
    else if (path.endsWith("terms.html")) document.title = titles.terms;
    else document.title = titles.home;

    updateSettingsScreenshot(currentLang);
    updateDynamicMeta();
  }

  function applyTheme(theme, persist = true) {
    currentTheme = theme === "dark" ? "dark" : "light";
    if (persist) setSaved("saeot_theme", currentTheme);
    document.documentElement.setAttribute("data-theme", currentTheme);

    const btn = document.getElementById("themeToggle");
    if (btn) btn.textContent = currentTheme === "dark" ? "☀" : "☾";

    const starChart = document.getElementById("starHistoryChart");
    if (starChart) {
      starChart.src = currentTheme === "dark"
        ? "https://api.star-history.com/svg?repos=sky923/saeot&type=Date&theme=dark"
        : "https://api.star-history.com/svg?repos=sky923/saeot&type=Date";
    }
  }

  function applyGitHubPayload(data) {
    if (!data) return;
    if (typeof data.stars === "number") starCount = data.stars;
    if (data.release) {
      latestRelease = data.release;
      for (const asset of (data.release.assets || [])) {
        const n = asset.name.toLowerCase();
        if (n.endsWith("x64.zip")) {
          const lk = document.getElementById("link-x64");
          const mt = document.getElementById("meta-x64");
          if (lk) lk.href = asset.url;
          if (mt) mt.textContent = `${asset.name} (${formatBytes(asset.size)})`;
        } else if (n.endsWith("arm64.zip")) {
          const lk = document.getElementById("link-arm64");
          const mt = document.getElementById("meta-arm64");
          if (lk) lk.href = asset.url;
          if (mt) mt.textContent = `${asset.name} (${formatBytes(asset.size)})`;
        } else if (n.endsWith("x86.zip")) {
          const lk = document.getElementById("link-x86");
          const mt = document.getElementById("meta-x86");
          if (lk) lk.href = asset.url;
          if (mt) mt.textContent = `${asset.name} (${formatBytes(asset.size)})`;
        } else if (n.includes("sha256")) {
          const lk = document.getElementById("link-sha256");
          if (lk) lk.href = asset.url;
        }
      }
    }
    updateDynamicMeta();
  }

  async function loadGitHubData() {
    try {
      const raw = sessionStorage.getItem(CACHE_KEY);
      if (raw) {
        const cached = JSON.parse(raw);
        if (cached && (Date.now() - cached.ts) < CACHE_TTL_MS) {
          applyGitHubPayload(cached.data);
          return;
        }
      }
    } catch (_) {}

    const payload = { stars: null, release: null };
    try {
      const repoRes = await fetch(REPO_API);
      if (repoRes.ok) {
        const repo = await repoRes.json();
        if (typeof repo.stargazers_count === "number") payload.stars = repo.stargazers_count;
      }
    } catch (_) {}

    try {
      const relRes = await fetch(`${REPO_API}/releases`);
      if (relRes.ok) {
        const releases = await relRes.json();
        const latest = releases[0];
        if (latest) {
          payload.release = {
            tag: latest.tag_name,
            date: (latest.published_at || "").slice(0, 10),
            assets: (latest.assets || []).map((a) => ({
              name: a.name,
              size: a.size,
              url: a.browser_download_url
            }))
          };
        }
      }
    } catch (_) {}

    applyGitHubPayload(payload);
    try {
      sessionStorage.setItem(CACHE_KEY, JSON.stringify({ ts: Date.now(), data: payload }));
    } catch (_) {}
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

    if (closeBtn) closeBtn.addEventListener("click", close);
    modal.addEventListener("click", (e) => { if (e.target === modal) close(); });
    document.addEventListener("keydown", (e) => { if (e.key === "Escape" && !modal.hidden) close(); });
  }

  function setupCopyButtons() {
    document.querySelectorAll("[data-copy-target]").forEach((btn) => {
      btn.addEventListener("click", async () => {
        const id = btn.getAttribute("data-copy-target");
        const target = document.getElementById(id);
        if (!target) return;
        const text = target.textContent || "";
        try {
          await navigator.clipboard.writeText(text.trim());
          const dict = I18N[currentLang] || I18N.en;
          btn.textContent = dict["dl.copied"] || "Copied";
          setTimeout(() => {
            btn.textContent = (I18N[currentLang] || I18N.en)["dl.copy"] || "Copy";
          }, 1600);
        } catch (_) {}
      });
    });
  }

  function setupMobileNav() {
    const menuBtn = document.getElementById("navMenuBtn");
    const navLinks = document.getElementById("navLinks");
    if (!menuBtn || !navLinks) return;
    menuBtn.addEventListener("click", () => {
      const open = navLinks.classList.toggle("open");
      menuBtn.setAttribute("aria-expanded", open ? "true" : "false");
    });
    navLinks.querySelectorAll("a").forEach((a) => {
      a.addEventListener("click", () => {
        navLinks.classList.remove("open");
        menuBtn.setAttribute("aria-expanded", "false");
      });
    });
  }

  document.addEventListener("DOMContentLoaded", () => {
    applyTheme(currentTheme, false);
    applyLanguage(currentLang, false);
    setupLightbox();
    setupCopyButtons();
    setupMobileNav();

    const langBtn = document.getElementById("langToggle");
    if (langBtn) {
      langBtn.addEventListener("click", () => applyLanguage(currentLang === "ko" ? "en" : "ko", true));
    }
    const themeBtn = document.getElementById("themeToggle");
    if (themeBtn) {
      themeBtn.addEventListener("click", () => applyTheme(currentTheme === "dark" ? "light" : "dark", true));
    }

    const tabKo = document.getElementById("shotTabKo");
    const tabEn = document.getElementById("shotTabEn");
    if (tabKo) tabKo.addEventListener("click", () => updateSettingsScreenshot("ko"));
    if (tabEn) tabEn.addEventListener("click", () => updateSettingsScreenshot("en"));

    loadGitHubData();
  });
})();
