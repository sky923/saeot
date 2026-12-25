(() => {
  const OWNER = "sky923";
  const REPO  = "saeot";
  const REPO_API = `https://api.github.com/repos/${OWNER}/${REPO}`;
  const FALLBACK_TAG = "v2.4.1";
  const CACHE_KEY = "saeot_gh_cache_v21";
  const CACHE_TTL_MS = 5 * 60 * 1000;

  const I18N = {
    ko: {
      // Shared Nav & Footer
      "nav.home": "홈",
      "nav.features": "기능 · 미리보기",
      "nav.download": "다운로드 · 빌드",
      "nav.diagnostics": "호환성 · 진단",
      "nav.faq": "FAQ",
      "nav.terms": "사용자 약관",
      "footer.copy": "새옷 (saeot) · MIT License · Portions © 2024 The FreeType Project",

      // Home
      "home.title": "Windows 11의 모든 글자에<br /><span class=\"hero-accent\">macOS 선명함과 컬러 이모지</span>를 입히다",
      "home.sub": "<strong>새옷(saeot)</strong>은 ClearType 특유의 RGB 색 번짐을 없애고 FreeType 2.13.3으로 macOS처럼 균일하고 편안한 글꼴을 그려 주는 초경량 오픈소스 엔진입니다. 탐색기·브라우저·개발 도구부터 기본 콘솔(<code>conhost.exe</code>)과 레거시 타이틀바까지 시스템 파일 수정 없이 적용됩니다.",
      "home.cta.dl": "최신 버전 다운로드",
      "home.cta.feat": "기능 · 설정 창 보기",
      "home.cta.terms": "사용자 약관",
      "home.notice": "<strong>정식 · 베타 채널 안내:</strong> <code>master</code>는 안정화 검증을 거친 정식 버전(Release), <code>develop</code>은 신규 기능을 먼저 시험하는 베타 버전(Beta)으로 배포됩니다. 오류 내역은 기본적으로 <code>saeot_errors.jsonl</code>에 로컬 기록되며(전체 추적 로그 <code>saeot_diag.jsonl</code>은 기본 꺼짐), 사용 시 <a href=\"./terms.html\">사용자 약관</a>에 암묵적으로 동의한 것으로 간주됩니다.",
      "home.m1": "평상시 유휴 CPU",
      "home.m2": "단축키 한 번에 순정 복귀",
      "home.m3.num": "0개",
      "home.m3": "외부 DLL · 시스템 파일 수정",
      "home.m4": "Windows 10 · 11 전 아키텍처 네이티브",

      "home.proof.eyebrow": "REAL 1:1 PIXEL PROOF",
      "home.proof.title": "시뮬레이션이 아닌 실제 Windows 11 1:1 렌더링 캡처",
      "home.proof.sub": "이미지를 클릭하면 1:1 원본 픽셀 크기로 확대해 획의 농도와 색 번짐 제거 효과를 직접 확인할 수 있습니다.",
      "home.proof.c1.b": "데스크톱 · 앱 텍스트",
      "home.proof.c1.t": "macOS Sequoia + 컬러 이모지 vs ClearType",
      "home.proof.c1.d": "RGB 색 번짐 없이 균일한 한글·영문 획 농도와 풀컬러 이모지 렌더링을 비교해 보세요.",
      "home.proof.c1.cap": "위: 새옷 macOS Sequoia (색 번짐 없음 · 컬러 이모지) / 아래: Windows 기본 ClearType",
      "home.proof.c2.b": "Windows 기본 콘솔 (conhost.exe)",
      "home.proof.c2.t": "cmd · pwsh에서도 macOS 폰트와 풀컬러 이모지",
      "home.proof.c2.d": "화면에 표시된 콘솔 창만 선별 감지해 헤드리스 ConPTY에 부담 없이 가변 굵기·ZWJ/피부색 합성 이모지·컬러 키캡을 균일 셀 폭으로 적용합니다.",
      "home.proof.c2.cap": "왼쪽: Windows 기본 conhost.exe / 오른쪽: 새옷 적용 (Cascadia Mono 가변 굵기 + ZWJ·피부색·키캡 풀컬러 이모지)",
      "home.proof.c3.b": "WinUI 3 네이티브 설정 창",
      "home.proof.c3.t": "라이트 · 다크 모드 & 실시간 FreeType 미리보기",
      "home.proof.c3.d": "타이틀바 상태 표시·즉시 토글, 라이트/다크 동시 미리보기(애플·닌텐도·리눅스 전용 기호 포함), 프리셋과 업데이트 채널을 한곳에서 제어합니다.",
      "home.proof.c3.cap": "Windows 11 WinUI 3 설정 창 — 실시간 FreeType 미리보기 · macOS Classic Grayscale 기본 프리셋 · 다크/라이트 자동 전환",
      "home.proof.c4.b": "시스템 전역 폰트 교체 (크롬 스타일 3탭 · 다국어 보완 · 순환 차단)",
      "home.proof.c4.t": "크롬 연결형 우선순위 3탭 · 누락 영역 보완 & 무한 순환 차단",
      "home.proof.c4.d": "탭별 독립 활성화 체크박스로 1순위 폰트군 별 규칙 › 2순위 윈도우 UI › 3순위 공통 스타일을 제어하며, 누락 다국어 영역 보완 폰트와 무한 순환 자동 경고·차단을 지원합니다.",
      "home.proof.c4.cap": "WinUI 3 폰트 교체 — 크롬 연결형 3탭 · 탭별 독립 체크박스 · 누락 원본 영역 보완 및 등록(초록)/미등록·순환 차단(붉은색) 표시",
      "home.proof.c5.b": "macOS 키 입력 지원 · 실험적 기능",
      "home.proof.c5.t": "macOS Option(⌥) 94종 특수문자 단축키 (데드키 1타 즉시)",
      "home.proof.c5.d": "한/영 상태와 무관한 물리 키 위치로 94종 특수문자(·⌘·∞·€ 등)를 연속 입력하며, 데드키 5종 1타 즉시 출력·항목별 원본 키 유지·한국어 103/106키 왼쪽 Alt 자동 감지를 지원합니다.",
      "home.proof.c5.cap": "WinUI 3 macOS 키 입력 지원 (실험적) — 94종 ⌥/⌥+⇧ 단축키 개별 활성화 · 1타 즉시 데드키 · 예외 프로그램 관리",
      "home.proof.c6.b": "macOS식 서브워드 이동·삭제 · 실험적 기능",
      "home.proof.c6.t": "CamelCase · 기호 단위 이동·삭제 & 안티치트 자동 보호",
      "home.proof.c6.d": "⌥+←/→(Shift 선택) 이동과 ⌥+Backspace/Delete 서브워드 삭제를 지원하며(기본 꺼짐), UIA 불가 시 폴백/원본 수용 선택과 안티치트·게임 시 키보드 훅 완전 해제를 제공합니다.",
      "home.proof.c6.cap": "WinUI 3 macOS식 서브워드 커서 이동·삭제 (실험적) — ←/→/Backspace/Delete · UIA 폴백 정책 · CamelCase 테스트란 · 안티치트 훅 해제",

      "home.hub.eyebrow": "EXPLORE SAEOT",
      "home.hub.title": "필요한 정보를 페이지별로 빠르게 살펴보세요",
      "home.hub.sub": "한 페이지에 길게 늘어놓지 않고 목적에 맞게 깔끔하게 분리했습니다.",
      "home.hub.1.t": "기능 · 설정 창 · 비교표",
      "home.hub.1.d": "실시간 라이트/다크 미리보기 설정 창, 픽셀·EBDT 옵션, 기존 도구와의 차이 및 브라우저별 적용 범위를 확인하세요.",
      "home.hub.2.t": "다운로드 · CLI · 소스 빌드",
      "home.hub.2.d": "x64 · ARM64 · x86 관리자 설치 패키지 다운로드, 조용한 설치(/S), saeot_cli 설치/제거 및 소스 빌드 과정을 안내합니다.",
      "home.hub.3.t": "호환성 목표 · 진단 로그",
      "home.hub.3.d": "saeot_diag.jsonl과 오류 전용 saeot_errors.jsonl 분리 구조, 쉬운 오류 코드 해설, 커널 샌드박스 보호 정책을 설명합니다.",
      "home.hub.4.t": "정식 · 베타 사용자 약관",
      "home.hub.4.d": "정식 버전(Release)과 베타 버전(Beta) 각각의 사용자 약관, 로컬 오류 진단 로깅(외부 전송 없음), 즉시 복구 방법 및 오픈소스 라이선스 전문입니다.",

      "home.cta2.t": "지금 바로 Windows 11에 새옷을 입혀 보세요",
      "home.cta2.d": "시스템 파일을 수정하지 않으며, Ctrl+Alt+Shift+F12로 언제든 0.001초 만에 기본 화면으로 돌아갈 수 있습니다.",
      "home.cta2.b1": "최신 패키지 받기",
      "home.cta2.b2": "호환성 · 진단 구조 보기",

      // Features Page
      "feat.hero.t": "일상에서 바로 체감되는 핵심 기능과 실시간 설정",
      "feat.hero.d": "복잡한 설정 파일 편집 없이 라이트·다크 배경을 나란히 보며 프리셋, 픽셀 모드, EBDT 미러와 진단 상태를 한눈에 제어합니다.",
      "feat.ui.eyebrow": "LIVE SETTINGS WINDOW · WINUI 3",
      "feat.ui.title": "직접 보면서 클릭 한 번으로 맞추는 WinUI 3 설정 창",
      "feat.ui.sub": "라이트·다크 시스템 테마를 자동 추적하며, 렌더링 설정·실시간 미리보기·폰트 교체·EBDT 미러·진단·업데이트를 한 창에서 제어합니다.",
      "feat.ui.viewRendering": "렌더링 · 미리보기",
      "feat.ui.viewFontSub": "폰트 교체",
      "feat.ui.viewMacChars": "macOS 특수문자 (실험적)",
      "feat.ui.viewMacSubword": "macOS 서브워드 (실험적)",
      "feat.ui.ko": "한국어 UI",
      "feat.ui.en": "English UI",
      "feat.ui.zoom": "🔍 이미지를 클릭하면 1:1 픽셀로 확대됩니다 (사이트 다크/라이트 테마 연동)",
      "feat.ui.capKo": "한국어 UI · 렌더링 & 미리보기 — 타이틀바 즉시 토글, 라이트·다크 동시 FreeType 미리보기(전용 기호·컬러 이모지), 기본 프리셋 및 앱 재시작 안내",
      "feat.ui.capEn": "English UI · Rendering & Preview — 설정 창에서 재시작 없이 즉시 언어를 전환하며 모든 옵션을 실시간 미리봅니다",
      "feat.ui.capFontSubKo": "한국어 UI · 폰트 교체 — 크롬 연결형 우선순위 3탭·탭별 독립 체크박스·누락 영역 보완 폰트 자동완성 및 무한 순환 차단",
      "feat.ui.capFontSubEn": "English UI · Font Substitution — 크롬 연결형 우선순위 3탭, 다국어 누락 영역 보완 폰트 및 등록(초록)/미등록·순환 차단(붉은색) 표시",
      "feat.ui.capMacCharsKo": "한국어 UI · macOS 키 입력 지원 (실험적 기능) — 94종 ⌥/⌥+⇧ 특수문자 단축키 개별 토글 · 데드키 5종 1타 즉시 · 키보드 자동 감지 · 예외 프로그램",
      "feat.ui.capMacCharsEn": "English UI · macOS Keyboard Input (Experimental) — 94 ⌥/⌥+⇧ shortcuts with 1-tap dead keys, per-item passthrough & excluded apps",
      "feat.ui.capMacSubwordKo": "한국어 UI · macOS식 서브워드 커서 이동·삭제 (실험적 기능) — CamelCase·약어·기호 이동 및 Backspace/Delete 삭제 · UIA 폴백 정책 · 안티치트 자동 보호",
      "feat.ui.capMacSubwordEn": "English UI · macOS Subword Navigation & Delete (Experimental) — CamelCase & symbol cursor stops + Backspace/Delete erasure, UIA fallback & anti-cheat hook auto-removal",
      "feat.c1.t": "타이틀바 즉시 토글 & 한눈에 보이는 상태 배너",
      "feat.c1.d": "상단 타이틀바에서 동작 상태와 새옷 끄기/켜기를 바로 전환하고, 활성 픽셀 모드·권한·정상 설치 경로·적용 앱 수를 한눈에 확인합니다.",
      "feat.c2.t": "라이트 · 다크 동시 실시간 FreeType 미리보기",
      "feat.c2.d": "한글·영문·코드·컬러 이모지·타 OS 전용 기호( ⌘ ⌥ ⌃ ⇧ · 닌텐도 · 펭귄)를 밝은 배경과 어두운 배경에 동시에 그려 최적 농도를 찾습니다.",
      "feat.c3.t": "시스템 전역 폰트 교체 & 등록/미등록 색상 구분",
      "feat.c3.d": "시스템 파일 무수정 런타임 훅으로 공통 스타일과 특정 폰트(N:1)를 교체하며, 설치 폰트는 초록·미설치 폰트는 붉은색 배경으로 즉시 안내합니다.",
      "feat.c4.t": "채널별 원클릭 업데이트 & 0.001초 원상 복구",
      "feat.c4.d": "Release(정식 최신 전용·베타 복귀 포함) / Beta(전 채널 최고 버전) 채널 업그레이드와 Ctrl+Alt+Shift+F12 즉시 순정 복귀를 지원합니다.",

      "feat.icon.eyebrow": "WINDOWS 11 ICON FAMILY · v2.3.0",
      "feat.icon.title": "ClearType 색번짐 ↔ 초선명 전환을 담은 앱 · 트레이 아이콘",
      "feat.icon.sub": "앱 아이콘은 비활성 ClearType(좌)에서 활성 초선명 벡터(우)로의 50:50 전환을 담고, 시스템 트레이 아이콘은 작업표시줄 테마·DPI에 맞춰 활성(순정 단색) ↔ 비활성(실제 RGB LCD 색번짐) ↔ 중지(앰버 !)를 자동 표현합니다.",
      "feat.icon.cap": "왼쪽: 풀블리드 옵시디언 글래스 스플릿 앱 아이콘(256·64·48·32·24·16px) / 오른쪽: 유선랜(14×13) 비례 순정 정자체 \"옷\" 트레이 아이콘(활성 초선명 ↔ 비활성 ClearType RGB 색번짐 ↔ 중지 앰버 !)",

      "feat.core.eyebrow": "CORE CAPABILITIES",
      "feat.core.title": "최신 Windows 11을 위해 처음부터 설계한 6가지 강점",
      "feat.1.t": "정밀 픽셀 & EBDT 내장 비트맵 무시",
      "feat.1.d": "그레이스케일(OLED/HiDPI 권장), LCD RGB/BGR, 1비트 선명 모드, 힌팅·서브픽셀 단계와 굴림/돋움 EBDT 제거 미러를 지원합니다.",
      "feat.2.t": "컬러 이모지 & 애플·닌텐도·리눅스 전용 기호",
      "feat.2.d": "콘솔·타이틀바 풀컬러 이모지는 물론 새옷 활성화 중 애플 로고()·키보드(⌘⌥⌃⇧)·닌텐도 버튼·리눅스 펭귄 기호까지 자동 표시합니다.",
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
      "feat.br.r2.b": "CIG 보호 렌더러에 라이트/다크 균형 Avalon.Graphics + 무힌팅/EBDT 미러 + 한자 전용 광학 보강(off 기본 / hanja / all) 공급",
      "feat.br.r3.k": "Windows 11 최신 앱 (WinUI 2 · WinUI 3)",
      "feat.br.r3.a": "FreeType 직접 적용 (일반 앱 · 탐색기 · 메모장 · 터미널 · 설정)",
      "feat.br.r3.b": "DWriteCore · DirectWrite · Direct2D 직접 적용 (Microsoft Store 등 서명 잠금 앱과 앱 내 WebView2는 보안을 유지하며 OS 보정 적용)",
      "feat.br.r3b.k": "Electron · Qt · CEF · 클래식 Win32",
      "feat.br.r3b.a": "FreeType 직접 적용",
      "feat.br.r3b.b": "QueueUserAPC 조기 주입 및 DirectWrite·GDI·GetGlyphOutline(Qt 100% 배율 0px 클리핑 방지 포함) 전면 적용",
      "feat.br.r4.k": "Windows 기본 콘솔 (conhost.exe)",
      "feat.br.r4.a": "가시 창만 선별 적용",
      "feat.br.r4.b": "가변 폰트 wght + 고정폭 셀 맞춤 풀컬러·ZWJ/피부색/키캡 합성 이모지 (헤드리스 ConPTY 미간섭)",

      "feat.mac.badge": "EXPERIMENTAL FEATURE · 실험적 기능",
      "feat.mac.title": "macOS 키 입력 지원 (특수문자 94종 · CamelCase 서브워드 이동·삭제)",
      "feat.mac.sub": "Windows에서도 macOS의 Option(⌥) 특수문자 입력과 대소문자·기호 단위 커서 이동 및 Backspace/Delete 삭제를 그대로 쓸 수 있는 실험적 기능입니다. 두 기능 모두 기본값은 꺼짐이며, 비활성 상태이거나 안티치트·보호 게임이 실행되면 키보드 훅이 시스템에서 즉시 완전히 해제됩니다.",
      "feat.mac.c1.t": "94종 Option(⌥) 특수문자 · 데드키 1타 즉시 출력",
      "feat.mac.c1.d": "한/영 IME 상태와 무관하게 물리 키 위치 기준으로 94종 특수문자( · ∞ · ≠ · € · ™ 등)를 연속 입력합니다. 데드키 5종(`·e·u·i·n)은 2타 대기 없이 1타로 즉시 출력되며, 비활성화한 항목은 원본 트리거 키+문자로 유지됩니다.",
      "feat.mac.c2.t": "CamelCase · 약어 · 기호 서브워드 이동 및 삭제",
      "feat.mac.c2.d": "트리거+←/→(Shift 선택) 이동과 트리거+Backspace/Delete 삭제로 <code>get|User|ID|_|v|2|.|cpp</code>·<code>XML|Http|Request</code> 경계 단위로 편집합니다. UIA 조회 불가 컨트롤은 Windows 기본 단어 이동·삭제(Ctrl+←/→/BS/Del) 폴백 또는 원본 입력 수용 중 선택할 수 있습니다.",
      "feat.mac.c3.t": "103/106키 자동 감지 · 예외 앱 · 안티치트 훅 해제",
      "feat.mac.c3.d": "한국어 103/106키 키보드는 오른쪽 한/영 키를 보존하기 위해 왼쪽 Alt를, 표준 키보드는 양쪽 Alt를 자동 선택합니다. 기능별 예외 앱 등록, 트레이 ON/OFF 토글, <code>saeot_cli macinput</code> 제어 및 안티치트·게임 실행 시 <code>WH_KEYBOARD_LL</code> 즉시 해제를 지원합니다.",

      "feat.winui.eyebrow": "WINDOWS 11 MODERN APPS (WINUI)",
      "feat.winui.title": "Windows 11 최신 앱(WinUI) 지원 범위 한눈에 보기",
      "feat.winui.sub": "파일 탐색기·메모장·설정·최신 WinUI 3 앱에서 새옷이 어디까지 직접 글꼴을 바꾸고, 보안을 위해 어떤 앱은 건드리지 않는지 쉽게 정리했습니다.",
      "feat.winui.h0": "앱 종류",
      "feat.winui.h1": "대표 앱 예시",
      "feat.winui.h2": "적용 방식",
      "feat.winui.h3": "알아두면 좋은 점",
      "feat.winui.r1.k": "일반 WinUI 3 최신 앱",
      "feat.winui.r1.a": "Windows App SDK 기반 최신 데스크톱·스토어 앱",
      "feat.winui.r1.b": "✓ macOS 글꼴 직접 적용",
      "feat.winui.r1.c": "앱 내장 엔진(DWriteCore)까지 자동 감지해 색 번짐 없이 선명하게 렌더링",
      "feat.winui.r2.k": "Windows 11 기본 최신 앱",
      "feat.winui.r2.a": "파일 탐색기 · 메모장 · Windows Terminal · 설정",
      "feat.winui.r2.b": "✓ macOS 글꼴 직접 적용",
      "feat.winui.r2.c": "설치 시 샌드박스 읽기 권한을 자동 설정해 별도 작업 없이 바로 동작",
      "feat.winui.r3.k": "보안 잠금 앱 · 앱 내 웹 화면",
      "feat.winui.r3.a": "Microsoft Store · 서명 잠금(CIG/PPL) 앱 · WebView2",
      "feat.winui.r3.b": "🛡 Windows 공식 보정 적용",
      "feat.winui.r3.c": "Windows 보안을 깨지 않고 감마·대비 보정(WebView2는 폰트 미러 포함)만 안전 적용",
      "feat.winui.r4.k": "시스템 핵심 화면",
      "feat.winui.r4.a": "잠금 화면 · 작업 관리자 · 화면 합성기(DWM)",
      "feat.winui.r4.b": "— 안정성을 위해 제외",
      "feat.winui.r4.c": "시스템 충돌을 막기 위해 의도적으로 기본 상태 유지",
      "feat.winui.t1.t": "이미 켜 둔 앱은 한 번 껐다 켜 주세요",
      "feat.winui.t1.d": "새옷을 켜기 전부터 열려 있던 탐색기·메모장·WinUI 앱은 예전 글자 이미지를 기억(캐시)하고 있을 수 있습니다. 앱을 한 번 닫았다가 다시 열면 모든 글자에 깔끔하게 반영됩니다.",
      "feat.winui.t2.t": "별도 설정 없이 샌드박스 권한 자동 처리",
      "feat.winui.t2.d": "설치 마법사가 Windows 앱 샌드박스(AppContainer) 읽기 권한을 자동으로 부여하므로 사용자가 권한을 직접 건드릴 필요가 없습니다.",
      "feat.winui.t3.t": "특수 글자 안전 처리 · 전 PC 지원",
      "feat.winui.t3.d": "세로쓰기나 비스듬히 회전된 특수 글자는 깨지지 않도록 Windows 기본 방식으로 안전하게 넘겨 주며, Intel/AMD(x64·x86)와 ARM64 PC 모두 동일하게 지원합니다.",

      // Download Page
      "dl.hero.t": "관리자 설치 패키지 및 소스 빌드",
      "dl.hero.d": "Windows 11 아키텍처별 관리자 설치 패키지(약관 동의 · 경로 지정 · 조용한 설치 지원)를 내려받거나 소스에서 직접 빌드할 수 있습니다.",
      "dl.sec.title": "아키텍처별 최신 관리자 설치 패키지",
      "dl.loading": "GitHub Releases에서 최신 빌드를 확인하는 중...",
      "dl.rec": "일반 PC 권장",
      "dl.x64.d": "일반 Intel/AMD 64비트 Windows 11 PC용 관리자 설치 패키지입니다. 32비트 앱 지원 헬퍼(WoW64)가 포함됩니다.",
      "dl.arm64.d": "Snapdragon X, Surface Pro 등 Windows 11 on ARM 기기용 네이티브 인라인 훅 설치 패키지입니다.",
      "dl.x86.d": "32비트 전용 테스트나 특수 레거시 환경 검증을 위한 단독 x86 설치 패키지입니다.",
      "dl.btn": "관리자 설치 패키지 다운로드",
      "dl.verify": "무결성 검증 및 변경 이력:",
      "dl.all": "GitHub Releases 전체 보기 ↗",
      "dl.sac.notice": "<strong>Windows 11 스마트 앱 컨트롤(Smart App Control) 안내:</strong> 새옷은 미서명 오픈소스 배포이므로 Windows 11의 <strong>스마트 앱 컨트롤</strong>이 <em>켜기</em> 상태인 PC에서는 설치·실행이 강제 차단될 수 있습니다(일반 SmartScreen과 달리 <em>추가 정보 → 실행</em> 버튼이나 예외 등록이 지원되지 않음). 실행하려면 <strong>Windows 보안 → 앱 및 브라우저 컨트롤 → 스마트 앱 컨트롤 설정</strong>에서 <em>끄기</em>가 필요하며, 일부 Windows 11 빌드에서는 한 번 끄면 초기화 없이 다시 켤 수 없으니 화면 안내를 먼저 확인하세요(꺼도 기본 Defender·SmartScreen은 유지됩니다). <a href=\"./faq.html#smart-app-control\">자세히 보기 →</a>",
      "dl.cli.eyebrow": "INSTALLER & SOURCE BUILD",
      "dl.cli.title": "관리자 설치 · 제거 및 소스 빌드",
      "dl.cli.sub": "Windows 10 (1809+) · Windows 11을 지원하며, 기본/지정 경로 설치(/DIR), 조용한 설치(/S), 사용자 설정 삭제 선택 및 질문 생략 제거(/DELETE-SETTINGS · /KEEP-SETTINGS)를 제공합니다.",
      "dl.copy": "복사",
      "dl.copied": "복사됨 ✓",
      "dl.rec.eyebrow": "SAFETY & INSTANT RECOVERY",
      "dl.rec.title": "언제든 0.001초 만에 Windows 순정으로 복귀",
      "dl.rec.1.t": "긴급 복구 단축키",
      "dl.rec.1.d": "화면이 어색하거나 문제가 생기면 <code>Ctrl + Alt + Shift + F12</code>를 누르세요. 즉시 모든 훅이 우회되고 순정 ClearType/Avalon 설정이 복원됩니다.",
      "dl.rec.2.t": "부팅 우회 & 안전 모드",
      "dl.rec.2.d": "로그인 직후 <code>Left Ctrl + Left Shift</code>를 누르고 있으면 비활성 대기 모드로 시작하며, Windows 안전 모드에서는 자동으로 완전 중단됩니다.",
      "dl.rec.3.t": "CLI · 앱 완전 제거",
      "dl.rec.3.d": "<code>saeot_cli uninstall</code> 또는 Windows 설정 [앱] 제거로 자동 시작 작업·레지스트리·설치 파일을 완전 정리하고 순정 상태로 복원합니다. 언인스톨러 없이 직접 지우려면 아래 <a href=\"#manual-uninstall\">7단계 수동 제거 가이드</a>를 참고하세요.",
      "dl.manual.eyebrow": "MANUAL UNINSTALL (NO UNINSTALLER · INSTALLED OR SOURCE-BUILT)",
      "dl.manual.title": "언인스톨러 · CLI 없이 수동으로 완전 제거하는 방법 (설치 · 직접 빌드 공통)",
      "dl.manual.sub": "설치 패키지로 설치했든 소스코드를 직접 빌드해 <code>saeot_cli install</code>로 등록했든, 언인스톨러나 <code>saeot_cli</code>를 전혀 실행하지 않고 Windows 기본 도구만으로 태스크 스케줄러·레지스트리 원본 복원 및 설치·빌드·소스 폴더까지 100% 삭제할 수 있습니다.",
      "dl.manual.safe": "<strong>안심하고 진행하세요:</strong> 새옷은 설치 패키지든 직접 빌드든 <code>C:\\Windows\\Fonts</code>, <code>gdi32.dll</code>, <code>dwrite.dll</code> 등 Windows 시스템 파일을 단 1바이트도 수정하지 않으며, 커널 드라이버나 Windows SCM 서비스(<code>services.msc</code>)도 설치하지 않습니다.",
      "dl.manual.tbl.h0": "변경 / 생성 영역",
      "dl.manual.tbl.h1": "설치 패키지 (setup.exe) 설치",
      "dl.manual.tbl.h2": "직접 소스 빌드 (build.ps1) + 등록",
      "dl.manual.tbl.r1.k": "<strong>작업 스케줄러 &amp; Run</strong>",
      "dl.manual.tbl.r1.a": "<code>\\saeot\\SaeotService</code>·<code>SaeotTray</code> → <code>C:\\Program Files\\saeot\\</code>",
      "dl.manual.tbl.r1.b": "<code>\\saeot\\SaeotService</code>·<code>SaeotTray</code>(또는 <code>HKCU\\...\\Run</code>) → <code>&lt;소스 폴더&gt;\\dist\\</code>",
      "dl.manual.tbl.r2.k": "<strong>레지스트리 변경 · 폰트 섀도우</strong>",
      "dl.manual.tbl.r2.a": "ClearType·<code>Avalon.Graphics</code>, <code>HKCU\\...\\Fonts</code>, <code>HKCU\\Software\\saeot</code>, <code>AppUserModelId</code>, <code>HKLM</code> 설치 메타·<code>Path</code>·시작 메뉴",
      "dl.manual.tbl.r2.b": "ClearType·<code>Avalon.Graphics</code>, <code>HKCU\\...\\Fonts</code>, <code>HKCU\\Software\\saeot</code>, <code>AppUserModelId</code> <em>(<code>HKLM</code> 설치 메타는 미생성)</em>",
      "dl.manual.tbl.r3.k": "<strong>삭제할 폴더 · 산출물</strong>",
      "dl.manual.tbl.r3.a": "<code>C:\\Program Files\\saeot</code> + <code>%ProgramData%\\saeot</code> + <code>%LOCALAPPDATA%\\saeot</code> + <code>%TEMP%\\saeot-*</code>",
      "dl.manual.tbl.r3.b": "<code>&lt;소스&gt;\\build</code>·<code>dist</code>(또는 <code>&lt;소스&gt;</code> 전체) + <code>%ProgramData%\\saeot</code> + <code>%LOCALAPPDATA%\\saeot</code> + 선택 NuGet 캐시",
      "dl.manual.1.t": "실행 중인 새옷 프로세스 종료",
      "dl.manual.1.d": "먼저 <code>Ctrl + Alt + Shift + F12</code>를 눌러 모든 훅을 즉시 패스스루로 전환한 뒤, <strong>작업 관리자</strong>(<code>Ctrl + Shift + Esc</code> → 세부 정보)에서 <code>saeot_svc.exe</code>, <code>saeot_tray.exe</code>, <code>saeot_helper32.exe</code>, <code>saeot_setup.exe</code>를 종료합니다. <em>(구버전 흔적이 있으면 <code>winfont_svc.exe</code> · <code>winfont_tray.exe</code> · <code>winfont_helper32.exe</code>도 종료)</em>",
      "dl.manual.2.t": "태스크 스케줄러 및 시작 프로그램(자동 실행) 제거",
      "dl.manual.2.d": "<strong>작업 스케줄러</strong>(<code>Win + R</code> → <code>taskschd.msc</code>)에서 <code>작업 스케줄러 라이브러리 → saeot</code> 폴더를 열어 <code>SaeotService</code>(관리자 권한 <code>HIGHEST</code>)와 <code>SaeotTray</code>(표준 권한 <code>LUA</code>) 작업 및 빈 <code>saeot</code> 폴더를 삭제합니다<em>(동작 탭에서 설치 경로인지 <code>&lt;소스 폴더&gt;\\dist\\</code>인지 확인 가능 · 구버전 <code>WinFont</code> 폴더도 있으면 삭제)</em>. 표준 사용자 권한으로 <code>saeot_cli install</code>을 등록했다면 <code>regedit</code>의 <code>HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Run</code>에서도 <code>SaeotService</code> · <code>SaeotTray</code> 값을 삭제하세요.",
      "dl.manual.3.t": "사용자 폰트 섀도우 · Saeot Symbols · FontLink 레지스트리 정리",
      "dl.manual.3.d": "<code>regedit</code>에서 <code>HKCU\\SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Fonts</code>를 열고 <code>Saeot Symbols (TrueType)</code>와 이름에 <code>(saeot)</code>/<code>[saeot]</code> 또는 경로에 <code>\\saeot\\sym_fonts\\</code>·<code>\\saeot\\fonts\\</code>·<code>saeot_symbols.ttf</code>가 들어간 값만 삭제합니다<em>(본인이 설치한 일반 폰트는 유지)</em>. 구버전(v1.6.2~v1.6.5) 사용 이력이 있다면 <code>HKLM\\...\\Fonts</code>의 <code>Saeot Symbols (TrueType)</code>와 <code>HKLM\\...\\FontLink\\SystemLink</code> 내 <code>saeot_symbols.ttf</code> 줄만 제거한 뒤, <code>services.msc</code>에서 <strong>Windows Font Cache Service</strong>(<code>FontCache</code>)를 다시 시작합니다.",
      "dl.manual.4.t": "ClearType 및 DirectWrite (Avalon.Graphics) 원본 레지스트리 복원",
      "dl.manual.4.d": "<strong>가장 간단한 방법:</strong> <code>Win + R</code> → <code>cttune</code>(ClearType 텍스트 튜너)을 실행해 마법사를 완료하면 Windows가 기본값을 자동 복원합니다. <strong>정확한 원본 백업 복원:</strong> 7단계에서 폴더를 삭제하기 전에 <code>%LOCALAPPDATA%\\saeot\\native_registry_backup.ini</code>(또는 <code>%ProgramData%\\saeot\\</code>)의 <code>[Desktop]</code>과 <code>[Avalon_DISPLAY*]</code>를 확인해 <code>HKCU\\Control Panel\\Desktop</code>(<code>FontSmoothing=\"2\"</code>, <code>FontSmoothingType=2</code>, <code>FontSmoothingGamma=1200</code> — 반드시 <code>1000~2200</code> 유지, <code>FontSmoothingOrientation=1</code>)을 복원하고, <code>HKCU\\Software\\Microsoft\\Avalon.Graphics\\DISPLAY*</code>의 6개 값(<code>GammaLevel</code>, <code>EnhancedContrastLevel</code>, <code>GrayscaleEnhancedContrastLevel</code>, <code>ClearTypeLevel</code>, <code>PixelStructure</code>, <code>TextContrastLevel</code>)을 <code>Existed=1</code>이면 원본으로 복원, <code>Existed=0</code>이면 삭제하세요.",
      "dl.manual.5.t": "Firefox / Gecko 브라우저 프로필의 심볼 CSS · JS 블록 제거 (해당 시)",
      "dl.manual.5.d": "Firefox(또는 Waterfox · LibreWolf · Floorp · Zen · Thunderbird)를 사용 중이라면 <code>%APPDATA%\\Mozilla\\Firefox\\Profiles\\&lt;프로필&gt;</code> 안에서 <code>chrome\\userContent.css</code>의 <code>/* &gt;&gt;&gt; SAEOT-SYMBOLS-BEGIN</code> ~ <code>/* &lt;&lt;&lt; SAEOT-SYMBOLS-END &lt;&lt;&lt; */</code> 구간과 <code>user.js</code>의 <code>// &gt;&gt;&gt; SAEOT-SYMBOLS-BEGIN</code> ~ <code>// &lt;&lt;&lt; SAEOT-SYMBOLS-END &lt;&lt;&lt;</code> 구간만 삭제합니다. 파일이 완전히 비면 파일을 삭제해도 되며, 마커 바깥의 사용자 CSS·설정은 그대로 보존됩니다.",
      "dl.manual.6.t": "설치 · 런타임 레지스트리 · 알림 ID · PATH · 시작 메뉴 바로가기 삭제",
      "dl.manual.6.d": "<code>regedit</code>에서 <strong>공통 런타임 키</strong>(<code>HKCU\\Software\\saeot</code> — 하위 <code>ChromiumRvaCache</code> 포함, <code>HKCU\\Software\\Classes\\AppUserModelId\\saeot.Desktop</code>)와 <strong>설치 패키지 키</strong>(<code>HKLM\\SOFTWARE\\saeot</code>, <code>HKLM\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\saeot</code>, <code>HKLM\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\saeot_cli.exe</code> — <code>WOW6432Node</code> 포함)를 삭제합니다. 이어 <code>sysdm.cpl</code> → 고급 → 환경 변수에서 시스템 <code>Path</code>의 <code>C:\\Program Files\\saeot</code>(및 수동 추가한 <code>&lt;소스 폴더&gt;\\dist</code>)를 제거하고, <code>C:\\ProgramData\\Microsoft\\Windows\\Start Menu\\Programs\\새옷 (saeot).lnk</code>를 삭제합니다.",
      "dl.manual.7.t": "설치 폴더 · 데이터/캐시 · 빌드 산출물 · 소스코드 삭제 및 재부팅",
      "dl.manual.7.d": "아래 폴더를 삭제한 뒤 PC를 한 번 <strong>재부팅</strong>하면 수동 완전 제거가 끝납니다. 이미 켜진 앱이 <code>saeot_hook*.dll</code>(또는 핫스왑 <code>*.old.*</code>)을 잡고 있어 <code>C:\\Program Files\\saeot</code>이나 <code>&lt;소스 폴더&gt;\\dist</code> 삭제가 거부된다면, 1~6단계를 마친 상태에서 <strong>먼저 재부팅</strong>한 뒤 삭제하면 100% 깔끔하게 지워집니다.<br />• <strong>공통 데이터·캐시·임시</strong>: <code>C:\\ProgramData\\saeot</code>, <code>%LOCALAPPDATA%\\saeot</code>, <code>%TEMP%\\saeot-upgrade</code>, <code>%TEMP%\\saeot-*-ui-*</code><br />• <strong>설치 패키지 사용 시</strong>: <code>C:\\Program Files\\saeot</code> <em>(또는 <code>/DIR</code>로 지정했던 경로)</em><br />• <strong>직접 소스 빌드 — 빌드 산출물만 삭제(소스 유지)</strong>: <code>&lt;소스 폴더&gt;\\build</code>, <code>&lt;소스 폴더&gt;\\dist</code>, <code>&lt;소스 폴더&gt;\\src\\ui\\packages|obj|bin</code><br />• <strong>직접 소스 빌드 — 소스코드까지 완전 삭제</strong>: <code>&lt;소스 폴더&gt;</code> 전체 <em>(<code>third_party\\</code> 서브모듈 포함; 선택적으로 다른 프로젝트에서 쓰지 않는 <code>%USERPROFILE%\\.nuget\\packages\\microsoft.windowsappsdk</code> 등 WinUI 3 캐시 정리 가능)</em>",
      "dl.manual.ps.summary": "(선택) 관리자 PowerShell로 1~7단계 일괄 수행 + 원본 백업 복원 · 잔여 흔적 검증 명령어 보기",
      "dl.manual.ps.note": "언인스톨러나 <code>saeot_cli</code> 없이 Windows 기본 PowerShell 명령만으로 위 7단계(원본 <code>native_registry_backup.ini</code> 복원 + <code>SystemParametersInfo</code> 즉시 반영 + 잔여 항목 점검 포함)를 직접 수행하려면 <strong>관리자 권한 PowerShell</strong>에서 상단 3개 변수(<code>$InstallDir</code>, <code>$SourceDir</code>, <code>$DeleteWholeSourceRepo</code>)만 맞춰 실행하세요.",
      "dl.manual.ps.head": "PowerShell (관리자) — 수동 완전 제거 · 레지스트리 백업 복원 · 소스/빌드 정리",
      "dl.star.eyebrow": "COMMUNITY",
      "dl.star.title": "GitHub Star History",
      "dl.star.sub": "새옷은 MIT 라이선스 오픈소스 프로젝트입니다. 스타와 이슈 제보가 호환성 개선에 큰 힘이 됩니다.",

      // Diagnostics Page
      "diag.hero.t": "모든 프로그램 안정화를 향한 호환성 진단 체계",
      "diag.hero.d": "건드리면 안 되는 필수 OS·보안 프로세스를 제외한 모든 Windows 프로그램에서 안정적으로 동작하도록 구조화 진단 로깅과 실시간 알림을 내장했습니다.",
      "diag.split.eyebrow": "DUAL-FILE JSONL LOGGING",
      "diag.split.title": "전체 시도 로그와 오류 전용 로그를 깔끔하게 분리",
      "diag.split.sub": "일반 동작 이력과 실제 문제가 발생한 항목을 별도 파일로 나누어, 사용자와 개발자 모두 원인만 즉시 확인할 수 있습니다.",
      "diag.f1.b": "전체 추적 로그 (선택 · 기본 꺼짐)",
      "diag.f1.t": "렌더링 · 주입 시도 전체 기록",
      "diag.f1.d": "기본값은 비활성화(디스크 I/O 최소화)이며, 환경설정 패널에서 켠 경우에만 서비스 시작·주입 시도·정상 로드 이력을 시간순 JSONL로 기록합니다.",
      "diag.f2.b": "오류 전용 로그 (기본 켜짐 · 항상 활성)",
      "diag.f2.t": "경고 · 오류 · 예외만 별도 분리",
      "diag.f2.d": "WARN · ERROR · FAULT가 발생한 경우에만 별도 파일에 분리 기록하고, 공유 메모리 IPC(v2)로 설정 창과 트레이에 즉시 알립니다.",
      "diag.ex.eyebrow": "PLAIN-LANGUAGE ERROR INSPECTOR",
      "diag.ex.title": "어려운 OS 오류 코드도 설정 창에서 쉽게 이해",
      "diag.ex.sub": "설정 창의 [진단 로그...] 전용 창이 Win32 · HRESULT · SEH 코드를 쉬운 문장과 권장 조치로 풀이해 보여 줍니다.",
      "diag.ex.1.t": "SEH 0xC0000005 (ACCESS_VIOLATION)",
      "diag.ex.1.d": "유효하지 않은 메모리 접근을 SEH 서킷 브레이커가 즉시 가로채 앱 강제 종료를 막고 해당 프로세스만 Windows 기본 폰트로 자동 전환합니다.",
      "diag.ex.2.t": "HRESULT 0x88985004 (DWRITE_E_FILEACCESS)",
      "diag.ex.2.d": "DirectWrite 폰트 파일 접근 권한(AppContainer/LPAC ACL 등) 제한 원인을 안내하고 EBDT 미러·권한 복구 조치를 제시합니다.",
      "diag.ex.3.t": "Win32 5 (ACCESS_DENIED)",
      "diag.ex.3.d": "고권한 앱·보안 보호 프로세스(PPL/안티치트) 또는 종료 중인 프로세스로 인한 접근 거부를 정확히 구분해 설명합니다.",
      "diag.sb.eyebrow": "KERNEL SANDBOX & PRIVACY",
      "diag.sb.title": "건드리지 않아야 할 프로세스는 커널 수준에서 안전 보호",
      "diag.sb.1.t": "CIG · Win32kLockdown · PPL · 커널 안티치트 자동 감지",
      "diag.sb.1.d": "MicrosoftSignedOnly(Chrome/Edge), DisallowWin32kSystemCalls(Firefox), PPL 및 ObRegisterCallbacks 커널 안티치트/EDR 핸들 보호 프로세스는 원격 메모리에 접근하지 않고 자동 건너뜁니다.",
      "diag.sb.2.t": "외부 자동 전송 없음 (100% 로컬)",
      "diag.sb.2.d": "모든 진단 로그는 사용자 PC 로컬 폴더에만 저장되며 외부 서버로 전송되지 않습니다. 언제든 설정 창 [진단 로그...]에서 초기화할 수 있습니다.",
      "diag.sb.3.t": "GetLastError() 전역 무결성 보존",
      "diag.sb.3.d": "TLS/로더 훅 전역에 LastErrorGuard를 적용해 SystemSettings.exe 같은 OS·UWP 앱의 에러 코드 폴백 분기를 100% 보존합니다.",

      // Terms Page
      "terms.hero.t": "사용자 약관 (정식 · 베타 버전)",
      "terms.hero.d": "설치 마법사(조용한 설치 포함), 환경설정 창 및 트레이 메뉴 [사용자 약관...]과 <code>saeot_cli terms</code>에서 현재 채널에 맞는 약관을 확인할 수 있습니다.",
      "terms.p2": "진단 로그 100% 로컬 저장",
      "terms.p3": "사용 시 암묵적 동의",
      "terms.rel.eyebrow": "RELEASE VERSION (STABLE CHANNEL)",
      "terms.rel.title": "정식 버전 (Release) 사용자 약관",
      "terms.rel.sub": "안정화 검증을 거쳐 <code>master</code> 브랜치에서 배포되는 정식 릴리스에 적용됩니다.",
      "terms.rel.1.t": "정식 버전 안내 및 비파괴 동작 방식",
      "terms.rel.1.b": "새옷(saeot) <strong>정식 버전(Release)</strong>은 Windows 11에서 FreeType 기반 macOS 스타일 폰트 렌더링과 풀컬러 이모지를 제공하기 위해 안정화 검증을 거쳐 배포되는 릴리스입니다. 시스템 폰트 파일(<code>C:\\Windows\\Fonts</code>)은 일절 수정하지 않으며, 런타임 API 훅과 비파괴 EBDT 미러 캐시(<code>%ProgramData%\\saeot\\ebdt_cache</code>)로 동작합니다.",
      "terms.rel.2.t": "호환성 범위 및 주의 사항",
      "terms.rel.2.b": "커널·보안·안티치트·시스템 보호 프로세스 등 필수 제외 대상을 제외한 일반 Windows 11 애플리케이션에서 안정적으로 동작하는 것을 목표로 합니다. 다만 OS 누적 업데이트, GPU 드라이버, 서드파티 보안 프로그램 또는 특수 렌더링 앱에서는 렌더링 이상이 발생할 수 있으며, 필요 시 설정의 제외 목록에 추가할 수 있습니다.",
      "terms.rel.3.t": "로컬 진단 로깅 (오류 전용 기본 활성)",
      "terms.rel.3.b": "훅·렌더링 오류가 발생할 경우 <code>%ProgramData%\\saeot\\logs\\saeot_errors.jsonl</code>(권한 제한 시 <code>%LOCALAPPDATA%\\saeot\\logs\\</code>)에 프로세스 이름·경로·아키텍처·오류 코드 등 기술 진단 정보가 기록됩니다. 전체 추적 로그(<code>saeot_diag.jsonl</code>)는 기본 꺼짐이며 설정에서 선택 활성화할 수 있습니다. 모든 로그는 100% 로컬에만 저장되고 외부로 전송되지 않으며, 언제든 확인하거나 초기화(<code>saeot_cli logs clear</code>)할 수 있습니다.",
      "terms.rel.4.t": "즉시 순정 복구 및 책임 제한",
      "terms.rel.4.b": "문제가 발생하면 <code>Ctrl+Alt+Shift+F12</code> 단축키, <code>saeot_cli stop</code>, <code>saeot_cli uninstall</code>, Windows 설정 [앱] 제거, 또는 Windows 안전 모드로 즉시 Windows 11 기본 폰트로 복귀할 수 있습니다. 본 소프트웨어는 MIT 라이선스로 있는 그대로(AS-IS) 제공되며, 사용 중 발생할 수 있는 프로그램 오동작이나 데이터 손실에 대해 개발자는 법적 책임을 지지 않습니다.",
      "terms.rel.5.t": "업데이트 채널 및 암묵적 동의",
      "terms.rel.5.b": "정식 버전은 기본적으로 안정 채널(<code>release</code>) 업데이트만 안내하며 설정·CLI에서 <code>beta</code> 채널로 전환할 수 있습니다. 본 소프트웨어를 설치·실행·사용하는 경우 위 약관의 모든 내용에 <strong>암묵적으로 동의</strong>한 것으로 간주됩니다. 동의하지 않는 경우 사용을 중단하고 <code>saeot_cli uninstall</code>로 제거해 주세요.",
      "terms.beta.eyebrow": "BETA VERSION (PRE-RELEASE CHANNEL)",
      "terms.beta.title": "베타 버전 (Beta) 사용자 약관",
      "terms.beta.sub": "신규 기능과 호환성 개선 사항을 먼저 시험하는 <code>develop</code> 사전 배포 빌드에 적용됩니다.",
      "terms.beta.1.t": "베타(프리릴리스) 버전 안내",
      "terms.beta.1.b": "새옷(saeot) <strong>베타 버전(Beta / develop 채널)</strong>은 차기 정식 버전에 포함될 신규 기능과 호환성 개선 사항을 먼저 시험하는 사전 배포 빌드입니다. 정식 버전과 달리 기능·설정·동작 방식이 예고 없이 변경되거나 미완성 동작이 포함될 수 있습니다.",
      "terms.beta.2.t": "높은 호환성·안정성 위험 고지",
      "terms.beta.2.b": "베타 버전 사용 중에는 정식 버전보다 더 높은 빈도로 프로그램 실행 실패, 강제 종료(크래시), 타이틀바·UI 어긋남 또는 비정상적인 폰트 렌더링이 발생할 수 있습니다. 중요한 업무 환경이나 데이터 무결성이 필수적인 시스템에서는 <strong>정식 버전(<code>release</code> 채널)</strong> 사용을 권장합니다.",
      "terms.beta.3.t": "로컬 진단 로깅 및 문제 제보",
      "terms.beta.3.b": "베타 테스트 중 발생하는 호환성 문제를 신속히 파악하고 수정할 수 있도록, 훅·렌더링 실패 시 <code>%ProgramData%\\saeot\\logs\\saeot_errors.jsonl</code>에 기술 진단 정보가 로컬 기록됩니다. 외부 서버로 자동 전송되지 않으며, 이슈 제보 시 직접 첨부하여 품질 개선에 기여할 수 있습니다.",
      "terms.beta.4.t": "즉시 복구 및 책임 제한",
      "terms.beta.4.b": "이상 동작 발생 시 <code>Ctrl+Alt+Shift+F12</code>, <code>saeot_cli stop</code>, 정식 버전 재설치 또는 Windows 안전 모드로 즉시 기본 폰트로 복귀할 수 있습니다. 베타 버전은 있는 그대로(AS-IS) 제공되며, 테스트 중 발생하는 프로그램 오동작·시스템 불안정·데이터 손실에 대해 개발자는 법적 책임을 지지 않습니다.",
      "terms.beta.5.t": "베타 사용에 따른 암묵적 동의",
      "terms.beta.5.b": "베타 버전을 설치·실행·사용하거나 업데이트 채널을 <code>beta</code>로 전환하여 업그레이드하는 경우, 사전 배포 성격과 높은 호환성 위험 및 로컬 진단 로깅을 포함한 위 베타 약관의 모든 내용에 <strong>암묵적으로 동의</strong>한 것으로 간주됩니다. 동의하지 않는 경우 정식 버전으로 전환하거나 <code>saeot_cli uninstall</code>로 제거해 주세요.",
      "terms.lic.eyebrow": "OPEN SOURCE LICENSES",
      "terms.lic.title": "라이선스 및 서드파티 고지",
      "terms.lic.1": "<strong>새옷(saeot) 소스코드 &amp; ARM64 인라인 훅:</strong> MIT License",
      "terms.lic.2": "<strong>FreeType 2.13.3:</strong> The FreeType Project License (FTL) — Portions © 2024 The FreeType Project",
      "terms.lic.3": "<strong>MinHook v1.3.4 &amp; HDE 32/64:</strong> BSD 2-Clause License",

      // FAQ Page
      "faq.p1": "보안 · 안티치트 · 브라우저 · 복구",
      "faq.hero.t": "자주 묻는 질문 (FAQ)",
      "faq.hero.d": "Windows SmartScreen, 백신 오탐, 안티치트, MacType과의 차이, Chrome CIG, 6K/8K HiDPI, Raster Fonts 및 완전 복구까지 가장 많이 받는 질문을 정리했습니다.",
      "faq.cat1.eyebrow": "SECURITY &amp; TRUST",
      "faq.cat1.title": "보안 · 신뢰 · 백신 · 안티치트",
      "faq.q1.q": "Windows SmartScreen이나 백신에서 경고가 뜨는 이유는 무엇인가요?",
      "faq.q1.a": "두 가지 이유입니다. 첫째, 아직 유료 EV 코드 서명 인증서가 없는 미서명 오픈소스 바이너리이므로 SmartScreen 경고가 표시됩니다. 둘째, MacType·Windhawk처럼 실행 중인 GUI 프로세스의 폰트 API를 후킹(<code>CreateRemoteThread</code>/<code>QueueUserAPC</code>)하므로 일부 휴리스틱 백신이 오탐을 낼 수 있습니다. 모든 릴리즈는 GitHub Actions에서 100% 공개 소스로부터 빌드되며 <code>SHA256SUMS.txt</code>가 함께 제공됩니다. 직접 <code>.\\scripts\\build.ps1</code>로 로컬 빌드해 검증할 수도 있습니다.",
      "faq.q1b.q": "Windows 11 스마트 앱 컨트롤(Smart App Control)이 설치나 실행을 막는 경우 어떻게 해야 하나요?",
      "faq.q1b.a": "Windows 11의 <strong>스마트 앱 컨트롤(SAC)</strong>은 일반 SmartScreen과 달리 <em>“추가 정보 → 실행”</em> 버튼이나 폴더·앱 예외 등록이 없는 강제 차단 기능입니다(파일 속성 차단 해제나 Defender 제외 추가도 적용되지 않습니다). 새옷은 현재 코드 서명이 없는 오픈소스 배포이므로 SAC가 <em>켜기</em> 상태인 PC에서는 설치기와 훅 DLL 실행이 차단됩니다. 사용하려면 <strong>Windows 보안 → 앱 및 브라우저 컨트롤 → 스마트 앱 컨트롤 설정</strong>에서 <strong>끄기</strong>로 변경해야 하며(꺼도 기본 Microsoft Defender와 SmartScreen은 그대로 동작합니다), 기존 Windows 11 빌드에서는 한 번 끄면 Windows 초기화 없이 다시 켤 수 없으므로 설정 화면의 안내 문구를 확인한 뒤 결정해 주세요. 모든 공식 릴리즈는 공개 소스로부터 GitHub Actions에서 자동 빌드되며 <code>SHA256SUMS.txt</code>로 무결성을 확인할 수 있습니다.",
      "faq.q2.q": "설치 시 관리자 권한(UAC)이 필요한 이유는 무엇인가요?",
      "faq.q2.a": "<code>C:\\Program Files\\saeot</code> 설치, WinUI 3 / UWP / AppContainer 앱이 훅 DLL을 읽을 수 있도록 <code>ALL APPLICATION PACKAGES</code> 읽기·실행 ACL 부여, 관리자 권한 앱 폰트 적용 및 자동 시작 등록을 위해서만 사용됩니다. <strong><code>C:\\Windows\\Fonts</code>나 <code>gdi32.dll</code>·<code>dwrite.dll</code> 등 Windows 시스템 파일은 단 하나도 수정하지 않습니다.</strong>",
      "faq.q3.q": "안티치트(Vanguard, EasyAntiCheat, BattlEye, FACEIT 등)가 있는 게임과 함께 써도 안전한가요?",
      "faq.q3.a": "새옷은 30종 이상의 필수 OS·PPL·보안·안티치트 프로세스를 원천 제외하고 <code>ObRegisterCallbacks</code> 핸들 스트리핑을 감지해 보호 프로세스를 건드리지 않습니다. 다만 커널 안티치트는 전역 인젝터에 매우 보수적으로 반응할 수 있으므로, <strong>경쟁형 온라인 게임 플레이 전에는 <code>Ctrl+Alt+Shift+F12</code> 또는 트레이 → 새옷 완전히 끄기로 중지한 뒤 실행하는 것을 권장</strong>합니다.",
      "faq.q4.q": "외부로 데이터를 전송하거나 텔레메트리를 수집하나요?",
      "faq.q4.a": "<strong>텔레메트리 0%</strong>입니다. 오류 로그(<code>%ProgramData%\\saeot\\logs\\saeot_errors.jsonl</code>, 전체 추적 로그 <code>saeot_diag.jsonl</code>은 기본 꺼짐)는 100% 로컬에만 저장됩니다. 네트워크 요청은 설정 창/CLI에서 업데이트 확인·업그레이드 시 <code>api.github.com/repos/sky923/saeot/releases</code>를 조회하고 SHA-256 해시를 검증할 때만 발생하며, 주입되는 <code>saeot_hook*.dll</code>에는 네트워크 API 임포트가 전혀 없습니다.",
      "faq.cat2.eyebrow": "RENDERING &amp; COMPATIBILITY",
      "faq.cat2.title": "렌더링 · 브라우저 · 초고해상도 · 호환성",
      "faq.q5.q": "기존 MacType과 어떤 점이 다른가요?",
      "faq.q5.a": "새옷은 Windows 11 24H2–26H2 환경을 위해 처음부터 설계되었습니다. GDI뿐 아니라 <strong>DirectWrite · Direct2D · Uniscribe · GDI+ · WinUI 3 · 가시 <code>conhost.exe</code></strong>를 통합 지원하고, Chrome/Edge CIG 샌드박스를 끄지 않고 공식 OS 경로(라이트/다크 균형 <code>Avalon.Graphics</code> + <code>unhint_cache</code>/<code>ebdt_cache</code> 미러)로 보정합니다. 또한 레거시 Win32 앱·타이틀바 풀컬러 이모지(0px 정렬), 6K/8K HiDPI, <code>Raster Fonts</code> 하이브리드 렌더링, 외부 DLL 0개 정적 <code>/MT</code> 빌드(<code>x64</code>/<code>x86</code>/<code>ARM64</code>)를 제공합니다.",
      "faq.q6.q": "Chrome / Edge 웹 본문과 Firefox의 적용 방식이 다른 이유는 무엇인가요?",
      "faq.q6.a": "Chrome과 Edge 렌더러 프로세스는 Windows 커널 <strong>CIG(<code>MicrosoftSignedOnly</code>)</strong> 보호를 받아 서명되지 않은 DLL 로드가 차단됩니다. 새옷은 브라우저 보안을 약화시키지 않기 위해 UI(탭·주소창·메뉴)는 FreeType으로 직접 렌더링하고, 본문은 라이트/다크 균형 <code>Avalon.Graphics</code> macOS 감마·대비 동기화 + 온디맨드 <code>gasp</code> 무힌팅(<code>unhint_cache</code>) · EBDT 제거 미러(<code>ebdt_cache</code>)로 보정합니다. 웹 본문까지 100% 직접 FreeType 렌더링을 원하시면 <strong>Mozilla Firefox</strong>를 권장합니다.",
      "faq.q6b.q": "탐색기·메모장·설정·스토어 같은 Windows 11 최신 앱(WinUI)도 지원하나요?",
      "faq.q6b.a": "네. <strong>파일 탐색기, 메모장, Windows Terminal, Windows 설정</strong>과 대부분의 <strong>최신 WinUI 3 앱</strong>에는 macOS 스타일 글꼴이 직접 적용됩니다(설치 시 필요한 앱 샌드박스 읽기 권한도 자동 설정). 다만 <strong>Microsoft Store</strong>처럼 Windows가 서명 잠금(CIG/PPL)으로 강하게 보호하는 일부 앱과 앱 내부 웹 화면(WebView2)은 보안을 유지하기 위해 Windows 공식 보정만 적용하며, 잠금 화면·작업 관리자는 안정성을 위해 제외합니다. 새옷을 켜기 전부터 열려 있던 WinUI 앱은 <strong>한 번 닫았다가 다시 실행</strong>하면 캐시된 글자까지 모두 깔끔하게 바뀝니다. 자세한 표는 <a href=\"./features.html#winui-guide\">기능 페이지 WinUI 안내</a>에서 볼 수 있습니다.",
      "faq.q7.q": "어떤 해상도와 DPI 배율까지 지원하나요?",
      "faq.q7.a": "<code>720p</code>/<code>1080p</code>부터 <strong>6K(<code>6144×3456</code>)·8K(<code>7680×4320</code>)·슈퍼울트라와이드</strong>(<code>16384×2048</code> GDI 행, <code>16384×384</code> 타이틀바)까지 지원합니다. <code>100% ~ 400%</code>(<code>96 ~ 384 DPI</code>, 접근성 확대 포함 최대 <code>600%</code> 상한) 전 구간에서 11종 창 스타일 타이틀바가 Windows 11 DWM과 <strong>0px 오차</strong>로 정렬되며, <code>1080p@150%</code>·<code>768p</code> 같은 소형/고배율 화면에서도 환경설정창과 설치창이 작업영역에 맞게 자동 축소됩니다.",
      "faq.q8.q": "conhost.exe에서 Raster Fonts(Terminal)를 써도 한글과 이모지가 나오나요?",
      "faq.q8.a": "네. <code>v1.4.26</code>부터 <strong>하이브리드 래스터 폰트 렌더링</strong>을 지원합니다. 7-bit ASCII는 원본 <code>Terminal</code> 비트맵 폰트를 0 오버헤드로 그대로 유지하면서, 한글·일본어·중국어·키릴·그리스어·확장 라틴(<code>é</code>)·박스 드로잉(<code>┌─█</code>)·컬러 이모지(<code>😍</code>)만 FreeType 다국어/COLRv1 폴백으로 콘솔 셀 크기에 맞춰 선명하게 합성합니다.",
      "faq.q9.q": "Windows 11 ARM64(Snapdragon X 등)에서도 동작하나요?",
      "faq.q9.a": "자체 구현한 ARM64 네이티브 인라인 트램펄린 훅을 포함해 GitHub Actions에서 <code>ARM64</code> 패키지가 자동 빌드·배포됩니다. 다만 <strong>실제 ARM64 하드웨어 실측 검증은 아직 진행 중인 초기 실험적 빌드</strong>이므로 ARM64 사용자의 테스트 피드백을 환영합니다.",
      "faq.cat3.eyebrow": "PERFORMANCE &amp; RECOVERY",
      "faq.cat3.title": "성능 · 문제 해결 · 완전 복구",
      "faq.q10.q": "CPU와 메모리 사용량은 어느 정도인가요?",
      "faq.q10.a": "평상시 유휴 CPU는 <strong>0.1% 미만</strong>(이벤트 기반 <code>SetWinEventHook</code> + 경량 500ms 델타 스윕)이며, 서비스·트레이는 수 MB 수준입니다. 각 프로세스에는 유한 크기 LRU 글리프 캐시(<code>4,096</code>개)와 대용량 이모지·폴백 폰트 제로카피 매핑을 적용해 메모리 증가를 억제합니다.",
      "faq.q11.q": "특정 프로그램에서 글자가 깨지거나 오류가 나면 어떻게 하나요?",
      "faq.q11.a": "설정 창 <strong>[진단 로그...]</strong>에서 쉬운 오류 코드 해설을 확인하고, <code>%LOCALAPPDATA%\\saeot\\saeot.ini</code>의 <code>[Exclusions]</code>에 해당 실행 파일명을 추가해 개별 제외할 수 있습니다. 예외가 발생하더라도 <strong>SEH 서킷 브레이커</strong>가 앱 강제 종료를 막고 해당 프로세스만 자동으로 순정 폰트로 전환합니다. 로그를 GitHub Issues에 제보해 주시면 빠르게 호환성을 개선합니다.",
      "faq.q12.q": "즉시 끄거나 흔적 없이 완전히 제거하려면 어떻게 하나요?",
      "faq.q12.a": "언제든 <strong><code>Ctrl + Alt + Shift + F12</code></strong>로 0.001초 만에 Windows 순정 상태로 되돌릴 수 있습니다. 완전 제거는 <strong>Windows 설정 → 앱 → 설치된 앱 → 새옷 제거</strong>(<code>saeot_setup.exe /UNINSTALL</code>) 또는 관리자 PowerShell <code>saeot_cli uninstall</code>로 실행할 수 있으며, 대화형 제거 시 <strong>사용자 설정·로그(<code>saeot.ini</code>, <code>font_sub.ini</code>, <code>mac_input.ini</code>, <code>logs</code>) 동시 삭제 여부</strong>를 선택할 수 있습니다. <code>/DELETE-SETTINGS</code>(<code>/PURGE</code>) 또는 <code>/KEEP-SETTINGS</code> 파라미터를 전달하면 질문 단계를 생략하고 즉시 결정하여 프로그램·캐시·레지스트리(<code>AppUserModelId</code> 포함)·<code>saeot_setup.exe</code>·설치 폴더까지 잔여물 없이 정리합니다. <strong>Windows 10 (1809+ / 22H2) 및 Windows 11</strong> 모두 지원합니다.",
      "faq.q14.q": "실험적 기능인 'macOS 키 입력 지원'은 어떻게 동작하며 게임·안티치트에서 안전한가요?",
      "faq.q14.a": "<strong>macOS 특수문자 단축키(94종)</strong>와 <strong>macOS식 서브워드(CamelCase+기호) 이동·삭제(←/→/Backspace/Delete)</strong> 2가지 모두 기본값은 <strong>꺼짐</strong>입니다. 특수문자 단축키는 한/영 상태와 무관한 물리 키 위치 기준으로 동작하며 데드키 5종(<code>`</code>·<code>e</code>·<code>u</code>·<code>i</code>·<code>n</code>)을 1타로 즉시 출력하고, 체크 해제한 항목은 원본 트리거 키+문자로 유지됩니다. 한국어 103/106키 키보드는 오른쪽 한/영 키를 보존하기 위해 <strong>왼쪽 Alt</strong>를, 표준 키보드는 <strong>양쪽 Alt</strong>를 자동 선택합니다. 두 기능이 모두 꺼져 있거나 안티치트·보호 게임이 실행되면 <code>WH_KEYBOARD_LL</code> 훅을 시스템에서 즉시 완전히 해제하며, 기능별 예외 프로그램(<code>code.exe</code>·<code>windowsterminal.exe</code> 등)도 지정할 수 있습니다.",
      "faq.q13.q": "설치 또는 직접 빌드 후 등록한 상태에서 언인스톨러·saeot_cli 없이 수동으로 완전 제거하려면 어떻게 하나요?",
      "faq.q13.a": "새옷은 설치 패키지든 직접 소스 빌드든 <code>C:\\Windows\\Fonts</code>·<code>gdi32.dll</code>·<code>dwrite.dll</code> 등 Windows 시스템 파일을 수정하지 않으며 커널 드라이버나 Windows SCM 서비스도 설치하지 않습니다. 언인스톨러 없이 직접 지우려면 ① <code>Ctrl+Alt+Shift+F12</code> 후 <code>saeot_svc.exe</code>·<code>saeot_tray.exe</code>·<code>saeot_helper32.exe</code> 종료 → ② 작업 스케줄러(<code>\\saeot\\SaeotService</code>·<code>SaeotTray</code>) 및 <code>HKCU\\...\\Run</code> 삭제 → ③ <code>HKCU\\...\\Fonts</code>의 <code>Saeot Symbols</code>/<code>(saeot)</code>/<code>\\saeot\\sym_fonts\\</code> 항목 정리 및 <code>FontCache</code> 재시작 → ④ <code>cttune</code> 실행(또는 <code>native_registry_backup.ini</code> 기준 ClearType·<code>Avalon.Graphics</code> 원본 복원) → ⑤ Firefox 사용 시 프로필의 <code>SAEOT-SYMBOLS-BEGIN</code>~<code>END</code> 블록 삭제 → ⑥ <code>HKCU\\Software\\saeot</code>·<code>AppUserModelId\\saeot.Desktop</code> 및 설치 키(<code>HKLM\\SOFTWARE\\saeot</code>·<code>Uninstall\\saeot</code>·<code>App Paths</code>·<code>Path</code>·시작 메뉴 바로가기) 삭제 → ⑦ <code>C:\\Program Files\\saeot</code>(설치 시), <code>%ProgramData%\\saeot</code>, <code>%LOCALAPPDATA%\\saeot</code>, 직접 빌드 시 <code>&lt;소스&gt;\\build</code>·<code>dist</code>(또는 <code>&lt;소스&gt;</code> 전체) 삭제 후 재부팅 순서로 100% 정리할 수 있습니다. 설치 vs 직접 빌드 비교표·GUI 안내·원본 백업 복원 PowerShell 명령어는 <a href=\"./download.html#manual-uninstall\">다운로드 페이지 수동 완전 제거 가이드</a>에서 확인하세요.",
      "faq.link.md": "GitHub FAQ.md 원문 ↗",
      "faq.link.sec": "SECURITY.md 보안 정책 ↗",
      "faq.link.issues": "호환성 이슈 제보 ↗"
    },
    en: {
      // Shared Nav & Footer
      "nav.home": "Home",
      "nav.features": "Features",
      "nav.download": "Download",
      "nav.diagnostics": "Diagnostics",
      "nav.faq": "FAQ",
      "nav.terms": "Terms",
      "footer.copy": "saeot · MIT License · Portions © 2024 The FreeType Project",

      // Home
      "home.title": "Bring <span class=\"hero-accent\">macOS Crispness &amp; Color Emoji</span><br />to Every Font on Windows 11",
      "home.sub": "<strong>saeot</strong> replaces ClearType's RGB fringing with FreeType 2.13.3 rendering tuned for macOS-like stroke weight and clarity. It spans Explorer, browsers, dev tools, classic <code>conhost.exe</code> consoles, and legacy title bars without altering a single OS file.",
      "home.cta.dl": "Download Latest Release",
      "home.cta.feat": "Explore Features & UI",
      "home.cta.terms": "User Terms",
      "home.notice": "<strong>Release &amp; Beta Channels:</strong> <code>master</code> ships stabilized Release builds, while <code>develop</code> ships pre-release Beta builds for early testing. Errors are logged locally to <code>saeot_errors.jsonl</code> by default (full trace logging to <code>saeot_diag.jsonl</code> is OFF by default). Using saeot implies acceptance of the <a href=\"./terms.html\">User Terms</a>.",
      "home.m1": "Idle CPU Usage",
      "home.m2": "One-Hotkey Native Restore",
      "home.m3.num": "Zero",
      "home.m3": "External DLLs or OS File Edits",
      "home.m4": "Native Windows 10 & 11 Architectures",

      "home.proof.eyebrow": "REAL 1:1 PIXEL PROOF",
      "home.proof.title": "Authentic 1:1 Windows 11 Pixel Captures",
      "home.proof.sub": "Click either capture to inspect at 1:1 native pixel resolution and compare stroke uniformity and color emoji clarity.",
      "home.proof.c1.b": "Desktop & App Text",
      "home.proof.c1.t": "macOS Sequoia + Color Emoji vs ClearType",
      "home.proof.c1.d": "Zero RGB color fringing, balanced optical stem darkening, and crisp full-color emoji.",
      "home.proof.c1.cap": "Top: saeot macOS Sequoia (zero RGB fringe, color emoji) / Bottom: Windows native ClearType",
      "home.proof.c2.b": "Classic Console (conhost.exe)",
      "home.proof.c2.t": "macOS Fonts & Full-Color Emoji in cmd / pwsh",
      "home.proof.c2.d": "Targets only visible interactive console windows with variable weights and cell-fitted ZWJ, skin-tone, composite & keycap color emoji while leaving headless ConPTY untouched.",
      "home.proof.c2.cap": "Left: Windows default conhost.exe / Right: saeot (variable Cascadia Mono + cell-fitted ZWJ, skin-tone & keycap color emoji)",
      "home.proof.c3.b": "Native WinUI 3 Settings",
      "home.proof.c3.t": "Light & Dark Theme + Live FreeType Preview",
      "home.proof.c3.d": "Control live status & titlebar pause toggle, dual Light/Dark previews (incl. Apple/Nintendo/Linux symbols), presets, diagnostics, and update channels in one modern window.",
      "home.proof.c3.cap": "Windows 11 WinUI 3 Settings — Live FreeType preview, macOS Classic Grayscale default preset & automatic Light/Dark theme",
      "home.proof.c4.b": "System-Wide Font Substitution (Chrome-Style 3 Tabs · Fallback · Loop Guard)",
      "home.proof.c4.t": "Connected 3-Tier Priority Tabs, Missing-Region Fallbacks & Loop Guard",
      "home.proof.c4.d": "Toggle each tier independently via Chrome-style connected tabs (Font Group Rules › Windows UI › Common Styles) with C/J/K missing-region companion pickers & automatic circular-loop blocking.",
      "home.proof.c4.cap": "WinUI 3 Font Substitution — Chrome-style connected 3 tabs with per-tab enable checkboxes, missing-region fallbacks & green (installed) / red (missing or cycle-blocked) status",
      "home.proof.c5.b": "macOS Keyboard Input · Experimental",
      "home.proof.c5.t": "94 macOS Option (⌥) Special Character Shortcuts (1-Tap Dead Keys)",
      "home.proof.c5.d": "Type 94 macOS symbols (, ⌘, ∞, €, ™) consecutively by physical key position regardless of IME, with 5 immediate 1-tap dead keys, per-item passthrough & Korean 103/106-key Left Alt auto-detection.",
      "home.proof.c5.cap": "WinUI 3 macOS Keyboard Input (Experimental) — 94 ⌥/⌥+⇧ shortcuts with per-item toggles, 1-tap dead keys & excluded apps",
      "home.proof.c6.b": "macOS Subword Nav & Delete · Experimental",
      "home.proof.c6.t": "CamelCase & Symbol Move/Delete + Anti-Cheat Auto-Unhook",
      "home.proof.c6.d": "Move/select via ⌥+←/→ (+Shift) and erase subwords via ⌥+Backspace/Delete (default OFF), with configurable UIA fallback and automatic WH_KEYBOARD_LL removal during games/anti-cheat.",
      "home.proof.c6.cap": "WinUI 3 macOS Subword Navigation & Delete (Experimental) — ←/→/Backspace/Delete, UIA fallback policy, CamelCase test box & anti-cheat protection",

      "home.hub.eyebrow": "EXPLORE SAEOT",
      "home.hub.title": "Focused Pages — Dive Straight Into What You Need",
      "home.hub.sub": "Instead of one endless scroll, each area has its own dedicated page.",
      "home.hub.1.t": "Features, Settings UI & Matrix",
      "home.hub.1.d": "Inspect the live Light/Dark Settings window, pixel/EBDT options, legacy tool comparison, and browser coverage.",
      "home.hub.2.t": "Downloads, CLI & Source Build",
      "home.hub.2.d": "Download x64, ARM64, or x86 Admin installers, silent install (/S), saeot_cli install/uninstall, and build from source.",
      "home.hub.3.t": "Compatibility & Diagnostics",
      "home.hub.3.d": "See how saeot_diag.jsonl and saeot_errors.jsonl split traces from errors, explain OS error codes, and respect kernel sandboxes.",
      "home.hub.4.t": "Release & Beta User Terms",
      "home.hub.4.d": "Read the User Terms for both Release and Beta builds, local-only diagnostic logging policy, instant recovery, and open-source licenses.",

      "home.cta2.t": "Give Windows 11 a Fresh Coat of Typography",
      "home.cta2.d": "Zero system files modified. Press Ctrl+Alt+Shift+F12 anytime to return to native Windows rendering in 0.001s.",
      "home.cta2.b1": "Get Latest Package",
      "home.cta2.b2": "View Diagnostic Architecture",

      // Features Page
      "feat.hero.t": "Everyday Typography Craft & Live Settings Control",
      "feat.hero.d": "Tune presets, pixel modes, EBDT bitmap bypass, and live diagnostics while watching real Light & Dark previews side by side.",
      "feat.ui.eyebrow": "LIVE SETTINGS WINDOW · WINUI 3",
      "feat.ui.title": "Modern WinUI 3 Settings — Zero Manual Config Editing",
      "feat.ui.sub": "Automatically follows Windows 11 Light/Dark theme and brings live rendering previews, Font Substitution, EBDT mirrors, diagnostics, and updates into one native window.",
      "feat.ui.viewRendering": "Rendering & Preview",
      "feat.ui.viewFontSub": "Font Substitution",
      "feat.ui.viewMacChars": "macOS Shortcuts (Exp)",
      "feat.ui.viewMacSubword": "macOS Subword (Exp)",
      "feat.ui.ko": "Korean UI",
      "feat.ui.en": "English UI",
      "feat.ui.zoom": "🔍 Click image to zoom to 1:1 native pixels (syncs with site Light/Dark mode)",
      "feat.ui.capKo": "Korean UI · Rendering & Preview — titlebar toggle, live Light/Dark FreeType preview (color emoji & cross-OS symbols), presets & restart notice",
      "feat.ui.capEn": "English UI · Rendering & Preview — switch languages live inside Settings with zero restart and preview every option in real time",
      "feat.ui.capFontSubKo": "Korean UI · Font Substitution — Chrome-style connected 3-tier tabs with per-tab enable checkboxes, Unicode missing-region companion fallbacks & circular-loop protection",
      "feat.ui.capFontSubEn": "English UI · Font Substitution — Chrome-style connected 3-tier tabs with C/J/K missing-region companion pickers, system UI default fallback & circular-loop blocking",
      "feat.ui.capMacCharsKo": "Korean UI · macOS Keyboard Input (Experimental) — 94 Option/Option+Shift shortcuts, 1-tap dead keys, keyboard auto-detection & excluded apps",
      "feat.ui.capMacCharsEn": "English UI · macOS Keyboard Input (Experimental) — 94 Option/Option+Shift shortcuts with per-item toggles, 5 immediate 1-tap dead keys & excluded apps",
      "feat.ui.capMacSubwordKo": "Korean UI · macOS Subword Navigation (Experimental) — CamelCase & symbol stops, UIA fallback policy, live test box & anti-cheat hook auto-removal",
      "feat.ui.capMacSubwordEn": "English UI · macOS Subword Navigation (Experimental) — CamelCase, acronym & symbol cursor movement with UIA fallback option, test box & anti-cheat protection",
      "feat.c1.t": "Titlebar Instant Toggle & Live Status Banner",
      "feat.c1.d": "Pause or re-enable saeot right next to the live status pill in the titlebar while monitoring pixel mode, privileges, install status, and hooked app count.",
      "feat.c2.t": "Simultaneous Light & Dark FreeType Preview",
      "feat.c2.d": "Preview Hangul, Latin, monospace code, color emoji, and cross-OS symbols ( ⌘ ⌥ ⌃ ⇧, Nintendo, Linux Tux) side by side on Light & Dark surfaces.",
      "feat.c3.t": "System-Wide Font Substitution (Green/Red Status)",
      "feat.c3.d": "Replace Sans-serif/Serif/Fixed-width and custom N:1 font rules at runtime with zero OS edits — installed fonts show green backgrounds and missing fonts show red.",
      "feat.c4.t": "Channel-Aware Updates & 0.001s Native Rollback",
      "feat.c4.d": "Upgrade on Release (latest stable only, incl. switching back from Beta) or Beta (highest version across both channels), or press Ctrl+Alt+Shift+F12 to revert instantly.",

      "feat.icon.eyebrow": "WINDOWS 11 ICON FAMILY · v2.3.0",
      "feat.icon.title": "App & System Tray Icon Family — ClearType to Ultra-Sharp",
      "feat.icon.sub": "The Obsidian Glass Wipe app icon captures the 50:50 split from ClearType RGB fringing (left) to crisp white vector (right), while the native monochrome system tray icon adapts to taskbar Dark/Light mode and DPI across Active (razor-sharp), Paused (authentic RGB LCD fringing), and Stopped (amber '!').",
      "feat.icon.cap": "Left: Full-bleed Obsidian Glass Wipe app icon (256·64·48·32·24·16px) / Right: Ethernet-matched native \"옷\" tray icon (Crisp Active ↔ ClearType Paused ↔ Amber '!' Stopped)",

      "feat.core.eyebrow": "CORE CAPABILITIES",
      "feat.core.title": "Six Pillars Built for Modern Windows 11",
      "feat.1.t": "Precision Pixel & EBDT Bitmap Bypass",
      "feat.1.d": "Switch Grayscale (OLED/HiDPI), LCD RGB/BGR, 1-bit Aliased, hinting, subpixel phases, and EBDT-free mirror caches live.",
      "feat.2.t": "Color Emoji + Apple, Nintendo & Linux Symbols",
      "feat.2.d": "Renders COLRv1/sbix/CBDT color emoji across consoles & titlebars, plus built-in Apple logo/keyboard, Nintendo buttons & Linux Tux while active.",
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
      "feat.br.r2.b": "Balanced Avalon.Graphics + unhinted/EBDT mirrors + selective Hanja optical boost (off default / hanja / all) for CIG renderers",
      "feat.br.r3.k": "Modern Windows 11 Apps (WinUI 2 · WinUI 3)",
      "feat.br.r3.a": "Direct FreeType (WinUI 3, Explorer, Notepad, Terminal, Settings)",
      "feat.br.r3.b": "Direct DWriteCore, DirectWrite & Direct2D rendering (signature-locked apps like Microsoft Store and embedded WebView2 keep OS security intact with OS calibration)",
      "feat.br.r3b.k": "Electron · Qt · CEF · Classic Win32",
      "feat.br.r3b.a": "Direct FreeType",
      "feat.br.r3b.b": "Early QueueUserAPC injection + DirectWrite, GDI & GetGlyphOutline hooks (incl. Qt 96 DPI 100% scale zero-clipping)",
      "feat.br.r4.k": "Classic Console (conhost.exe)",
      "feat.br.r4.a": "Visible consoles only",
      "feat.br.r4.b": "Variable-weight wght + cell-fitted color, ZWJ, skin-tone & keycap emoji (headless ConPTY untouched)",

      "feat.mac.badge": "EXPERIMENTAL FEATURE",
      "feat.mac.title": "macOS Keyboard Input (94 ⌥ Shortcuts · CamelCase Subword Move & Delete)",
      "feat.mac.sub": "Experimentally brings macOS Option (⌥) special character entry and CamelCase/symbol subword navigation & Backspace/Delete erasure to Windows. Both default to OFF, and WH_KEYBOARD_LL is completely removed whenever disabled or when any anti-cheat or protected game runs.",
      "feat.mac.c1.t": "94 Option (⌥) Shortcuts & Immediate 1-Tap Dead Keys",
      "feat.mac.c1.d": "Types 94 macOS symbols (, ∞, ≠, €, ™) consecutively by physical scan code regardless of IME state. The 5 dead keys (`, e, u, i, n) output immediately in 1 tap, and any unchecked shortcut passes through as the original Trigger + Key.",
      "feat.mac.c2.t": "CamelCase, Acronym & Symbol Subword Move & Delete",
      "feat.mac.c2.d": "Press Trigger + ←/→ (Shift to select) to move and Trigger + Backspace/Delete to erase across <code>get|User|ID|_|v|2|.|cpp</code> and <code>XML|Http|Request</code>. Choose Windows word move/delete (Ctrl+←/→/BS/Del) fallback or original passthrough when UIA cannot inspect a control.",
      "feat.mac.c3.t": "Korean 103/106 Auto-Detect · Excluded Apps · Anti-Cheat Safe",
      "feat.mac.c3.d": "Auto trigger picks Left Alt on Korean 103/106-key keyboards (preserving the right Han/Eng key) and Both Alt on standard keyboards. Includes per-feature excluded apps, tray toggles, <code>saeot_cli macinput</code>, and automatic <code>WH_KEYBOARD_LL</code> unhook on games.",

      "feat.winui.eyebrow": "WINDOWS 11 MODERN APPS (WINUI)",
      "feat.winui.title": "Modern Windows 11 Apps (WinUI) Support at a Glance",
      "feat.winui.sub": "A plain-language breakdown of which modern Windows 11 apps receive direct macOS font rendering and which stay protected by OS security locks.",
      "feat.winui.h0": "App Type",
      "feat.winui.h1": "Everyday Examples",
      "feat.winui.h2": "How saeot Applies",
      "feat.winui.h3": "Good to Know",
      "feat.winui.r1.k": "Standard WinUI 3 Apps",
      "feat.winui.r1.a": "Modern third-party Windows App SDK desktop & Store apps",
      "feat.winui.r1.b": "✓ Direct macOS FreeType",
      "feat.winui.r1.c": "Automatically hooks bundled DWriteCore + Direct2D for crisp, fringe-free text",
      "feat.winui.r2.k": "Built-in Windows 11 Apps",
      "feat.winui.r2.a": "File Explorer · Notepad · Windows Terminal · Settings",
      "feat.winui.r2.b": "✓ Direct macOS FreeType",
      "feat.winui.r2.c": "AppContainer sandbox read permissions are configured automatically during install",
      "feat.winui.r3.k": "Signature-Locked & WebView2",
      "feat.winui.r3.a": "Microsoft Store · CIG/PPL hardened apps · embedded WebView2",
      "feat.winui.r3.b": "🛡 Official OS Calibration",
      "feat.winui.r3.c": "Never weakens Windows security; applies safe gamma/contrast tuning (+ font mirrors for WebView2)",
      "feat.winui.r4.k": "Critical System Surfaces",
      "feat.winui.r4.a": "Lock Screen · Task Manager · Desktop Window Manager (DWM)",
      "feat.winui.r4.b": "— Excluded for Stability",
      "feat.winui.r4.c": "Intentionally left untouched so critical OS surfaces stay rock-solid",
      "feat.winui.t1.t": "Restart Already-Open Apps Once",
      "feat.winui.t1.d": "Explorer, Notepad, or WinUI apps opened before saeot started may still show cached text bitmaps. Closing and reopening them once refreshes every label cleanly.",
      "feat.winui.t2.t": "Zero Manual Sandbox Setup",
      "feat.winui.t2.d": "The installer automatically grants Windows AppContainer read/execute ACLs so modern sandboxed apps work out of the box.",
      "feat.winui.t3.t": "Safe Fallbacks · All PCs Supported",
      "feat.winui.t3.d": "Vertical or arbitrarily rotated text safely falls back to native Windows rendering to prevent glitches — with identical support across Intel/AMD (x64/x86) and ARM64.",

      // Download Page
      "dl.hero.t": "System Installers & Build From Source",
      "dl.hero.d": "Download the elevated Windows 11 installer package (Terms agreement, custom path, silent /S install) or build straight from source.",
      "dl.sec.title": "Latest Administrator Installer Packages by Architecture",
      "dl.loading": "Checking GitHub Releases for the latest build...",
      "dl.rec": "Recommended",
      "dl.x64.d": "Elevated all-in-one installer for 64-bit Intel/AMD Windows 11 PCs. Includes 32-bit WoW64 companion helper.",
      "dl.arm64.d": "Native ARM64 inline-hook installer for Snapdragon X, Surface Pro, and Windows 11 on ARM devices.",
      "dl.x86.d": "Standalone 32-bit x86 installer for dedicated 32-bit testing and legacy environments.",
      "dl.btn": "Download Installer",
      "dl.verify": "Integrity verification & release history:",
      "dl.all": "View all GitHub Releases ↗",
      "dl.sac.notice": "<strong>Windows 11 Smart App Control Notice:</strong> Because saeot is distributed as an unsigned open-source build, Windows 11 <strong>Smart App Control (SAC)</strong> in <em>On</em> mode blocks installation and execution outright (unlike SmartScreen, SAC offers no <em>Run anyway</em> button or per-app exclusion). To run saeot, turn SAC <em>Off</em> under <strong>Windows Security → App &amp; browser control → Smart App Control settings</strong> (note: on older Windows 11 builds, turning SAC off cannot be reversed without resetting Windows — check the on-screen notice first; standard Defender &amp; SmartScreen remain active). <a href=\"./faq.html#smart-app-control\">Learn more →</a>",
      "dl.cli.eyebrow": "INSTALLER & SOURCE BUILD",
      "dl.cli.title": "System Install / Uninstall & Build From Source",
      "dl.cli.sub": "Supports Windows 10 (1809+) & Windows 11, default or custom /DIR paths, silent /S installs, and zero-leftover uninstall with optional prompt-skipping flags (/DELETE-SETTINGS · /KEEP-SETTINGS).",
      "dl.copy": "Copy",
      "dl.copied": "Copied ✓",
      "dl.rec.eyebrow": "SAFETY & INSTANT RECOVERY",
      "dl.rec.title": "Return to Native Windows Rendering in 0.001s",
      "dl.rec.1.t": "Emergency Kill Switch",
      "dl.rec.1.d": "Press <code>Ctrl + Alt + Shift + F12</code> anytime to bypass all hooks immediately and restore backed-up native ClearType/Avalon settings.",
      "dl.rec.2.t": "Boot Bypass & Safe Mode",
      "dl.rec.2.d": "Hold <code>Left Ctrl + Left Shift</code> at sign-in to start paused, or boot into Windows Safe Mode where saeot automatically stays inactive.",
      "dl.rec.3.t": "CLI & System Uninstall",
      "dl.rec.3.d": "Run <code>saeot_cli uninstall</code> or uninstall from Windows Installed Apps to remove startup tasks, files, and restore native rendering. Need to remove everything manually without running any uninstaller? Follow the <a href=\"#manual-uninstall\">7-step Manual Uninstall Guide</a> below.",
      "dl.manual.eyebrow": "MANUAL UNINSTALL (NO UNINSTALLER · INSTALLED OR SOURCE-BUILT)",
      "dl.manual.title": "Step-by-Step Manual Uninstall (Installed or Source-Built)",
      "dl.manual.sub": "Whether you installed via <code>saeot-*-setup.exe</code> or built from source and registered via <code>dist\\saeot_cli.exe install</code>, you can restore Task Scheduler &amp; registry changes and remove all install, build, and source folders using only built-in Windows tools — without running the uninstaller or <code>saeot_cli</code>.",
      "dl.manual.safe": "<strong>Zero OS files modified:</strong> Whether installed via setup or built from source, saeot never alters <code>C:\\Windows\\Fonts</code>, <code>gdi32.dll</code>, or <code>dwrite.dll</code>, and installs no kernel drivers or Windows SCM services (<code>services.msc</code>).",
      "dl.manual.tbl.h0": "Area",
      "dl.manual.tbl.h1": "System Installer (setup.exe)",
      "dl.manual.tbl.h2": "Built From Source (build.ps1) + Registered",
      "dl.manual.tbl.r1.k": "<strong>Task Scheduler &amp; Run</strong>",
      "dl.manual.tbl.r1.a": "<code>\\saeot\\SaeotService</code>·<code>SaeotTray</code> → <code>C:\\Program Files\\saeot\\</code>",
      "dl.manual.tbl.r1.b": "<code>\\saeot\\SaeotService</code>·<code>SaeotTray</code> (or <code>HKCU\\...\\Run</code>) → <code>&lt;repo&gt;\\dist\\</code>",
      "dl.manual.tbl.r2.k": "<strong>Registry &amp; Font Shadows</strong>",
      "dl.manual.tbl.r2.a": "ClearType &amp; <code>Avalon.Graphics</code>, <code>HKCU\\...\\Fonts</code>, <code>HKCU\\Software\\saeot</code>, <code>AppUserModelId</code>, <code>HKLM</code> install keys, Machine <code>Path</code> &amp; Start Menu",
      "dl.manual.tbl.r2.b": "ClearType &amp; <code>Avalon.Graphics</code>, <code>HKCU\\...\\Fonts</code>, <code>HKCU\\Software\\saeot</code>, <code>AppUserModelId</code> <em>(no <code>HKLM</code> installer metadata)</em>",
      "dl.manual.tbl.r3.k": "<strong>Folders &amp; Artifacts to Delete</strong>",
      "dl.manual.tbl.r3.a": "<code>C:\\Program Files\\saeot</code> + <code>%ProgramData%\\saeot</code> + <code>%LOCALAPPDATA%\\saeot</code> + <code>%TEMP%\\saeot-*</code>",
      "dl.manual.tbl.r3.b": "<code>&lt;repo&gt;\\build</code> &amp; <code>dist</code> (or entire <code>&lt;repo&gt;</code>) + <code>%ProgramData%\\saeot</code> + <code>%LOCALAPPDATA%\\saeot</code> + optional NuGet cache",
      "dl.manual.1.t": "Stop Running saeot Processes",
      "dl.manual.1.d": "First press <code>Ctrl + Alt + Shift + F12</code> to switch all hooks into immediate passthrough, then open <strong>Task Manager</strong> (<code>Ctrl + Shift + Esc</code> → Details) and end <code>saeot_svc.exe</code>, <code>saeot_tray.exe</code>, <code>saeot_helper32.exe</code>, and <code>saeot_setup.exe</code>. <em>(If upgrading from an older legacy build, also stop <code>winfont_svc.exe</code>, <code>winfont_tray.exe</code>, and <code>winfont_helper32.exe</code>.)</em>",
      "dl.manual.2.t": "Remove Task Scheduler Tasks & Startup Registry Entries",
      "dl.manual.2.d": "Open <strong>Task Scheduler</strong> (<code>Win + R</code> → <code>taskschd.msc</code>), expand <code>Task Scheduler Library → saeot</code>, delete <code>SaeotService</code> (elevated <code>HIGHEST</code>) and <code>SaeotTray</code> (standard <code>LUA</code>), then delete the empty <code>saeot</code> folder <em>(check the Actions tab to see whether it points to <code>C:\\Program Files\\saeot\\</code> or <code>&lt;repo&gt;\\dist\\</code>; also delete legacy <code>WinFont</code> if present)</em>. If registered as a standard user, open <code>regedit</code> → <code>HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Run</code> and delete <code>SaeotService</code> and <code>SaeotTray</code>.",
      "dl.manual.3.t": "Clean Per-User Font Shadows, Saeot Symbols & Legacy FontLink",
      "dl.manual.3.d": "In <code>regedit</code>, open <code>HKCU\\SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Fonts</code> and delete <code>Saeot Symbols (TrueType)</code> plus any entry whose name contains <code>(saeot)</code>/<code>[saeot]</code> or whose path contains <code>\\saeot\\sym_fonts\\</code>, <code>\\saeot\\fonts\\</code>, or <code>saeot_symbols.ttf</code> <em>(keep your own installed fonts untouched)</em>. If you ever ran legacy v1.6.2–v1.6.5, also remove <code>Saeot Symbols (TrueType)</code> from <code>HKLM\\...\\Fonts</code> and strip any <code>saeot_symbols.ttf</code> line from <code>HKLM\\...\\FontLink\\SystemLink</code>. Finally, restart <strong>Windows Font Cache Service</strong> (<code>FontCache</code>) in <code>services.msc</code>.",
      "dl.manual.4.t": "Restore Native ClearType & DirectWrite (Avalon.Graphics) Registry",
      "dl.manual.4.d": "<strong>Easiest method:</strong> press <code>Win + R</code> → run <code>cttune</code> (ClearType Text Tuner) and finish the wizard so Windows writes fresh native defaults. <strong>Exact backup restore:</strong> before deleting folders in Step 7, inspect <code>%LOCALAPPDATA%\\saeot\\native_registry_backup.ini</code> (or <code>%ProgramData%\\saeot\\</code>) for <code>[Desktop]</code> and <code>[Avalon_DISPLAY*]</code>, restore <code>HKCU\\Control Panel\\Desktop</code> (<code>FontSmoothing=\"2\"</code>, <code>FontSmoothingType=2</code>, <code>FontSmoothingGamma=1200</code> — keep in <code>1000–2200</code>, <code>FontSmoothingOrientation=1</code>), and for each <code>HKCU\\Software\\Microsoft\\Avalon.Graphics\\DISPLAY*</code> restore the 6 values (<code>GammaLevel</code>, <code>EnhancedContrastLevel</code>, <code>GrayscaleEnhancedContrastLevel</code>, <code>ClearTypeLevel</code>, <code>PixelStructure</code>, <code>TextContrastLevel</code>) when <code>Existed=1</code> or delete them when <code>Existed=0</code>.",
      "dl.manual.5.t": "Remove Firefox / Gecko Profile Symbol Blocks (If Used)",
      "dl.manual.5.d": "If you use Firefox (or Waterfox, LibreWolf, Floorp, Zen, Thunderbird), open your profile folder under <code>%APPDATA%\\Mozilla\\Firefox\\Profiles\\&lt;profile&gt;</code> and delete only the block between <code>/* &gt;&gt;&gt; SAEOT-SYMBOLS-BEGIN</code> and <code>/* &lt;&lt;&lt; SAEOT-SYMBOLS-END &lt;&lt;&lt; */</code> in <code>chrome\\userContent.css</code>, and between <code>// &gt;&gt;&gt; SAEOT-SYMBOLS-BEGIN</code> and <code>// &lt;&lt;&lt; SAEOT-SYMBOLS-END &lt;&lt;&lt;</code> in <code>user.js</code>. Delete either file if empty; any custom rules outside the markers stay untouched.",
      "dl.manual.6.t": "Remove Install & Runtime Registry Keys, Notification ID, PATH & Shortcut",
      "dl.manual.6.d": "In <code>regedit</code>, delete the <strong>shared runtime keys</strong> (<code>HKCU\\Software\\saeot</code> including <code>ChromiumRvaCache</code>, and <code>HKCU\\Software\\Classes\\AppUserModelId\\saeot.Desktop</code>) plus the <strong>installer keys</strong> (<code>HKLM\\SOFTWARE\\saeot</code>, <code>HKLM\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\saeot</code>, and <code>HKLM\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\saeot_cli.exe</code>, including <code>WOW6432Node</code>). Then open <code>sysdm.cpl</code> → Advanced → Environment Variables, remove <code>C:\\Program Files\\saeot</code> (and <code>&lt;repo&gt;\\dist</code> if manually added) from System/User <code>Path</code>, and delete <code>C:\\ProgramData\\Microsoft\\Windows\\Start Menu\\Programs\\새옷 (saeot).lnk</code>.",
      "dl.manual.7.t": "Delete Install, Data/Cache, Build Artifacts & Source Folders, Then Reboot",
      "dl.manual.7.d": "Delete the folders below and <strong>reboot Windows</strong> to finish. If an already-open app holds a lock on <code>saeot_hook*.dll</code> (or hot-swap <code>*.old.*</code>) inside <code>C:\\Program Files\\saeot</code> or <code>&lt;repo&gt;\\dist</code>, <strong>reboot first</strong> after Steps 1–6 (auto-start is already removed), then delete the folder cleanly.<br />• <strong>Shared data, caches &amp; temp</strong>: <code>C:\\ProgramData\\saeot</code>, <code>%LOCALAPPDATA%\\saeot</code>, <code>%TEMP%\\saeot-upgrade</code>, <code>%TEMP%\\saeot-*-ui-*</code><br />• <strong>If installed via setup</strong>: <code>C:\\Program Files\\saeot</code> <em>(or your custom <code>/DIR</code> path)</em><br />• <strong>Built from source — delete build outputs only (keep source)</strong>: <code>&lt;repo&gt;\\build</code>, <code>&lt;repo&gt;\\dist</code>, <code>&lt;repo&gt;\\src\\ui\\packages|obj|bin</code><br />• <strong>Built from source — delete entire source repo</strong>: entire <code>&lt;repo&gt;</code> folder <em>(incl. <code>third_party\\</code> submodules; optionally clean unused WinUI 3 packages under <code>%USERPROFILE%\\.nuget\\packages\\microsoft.windowsappsdk</code>)</em>",
      "dl.manual.ps.summary": "(Optional) View Native PowerShell Commands for Steps 1–7 + Backup Restore & Verification",
      "dl.manual.ps.note": "Prefer running built-in Windows PowerShell commands (including exact <code>native_registry_backup.ini</code> restoration, live <code>SystemParametersInfo</code> broadcast, build/source cleanup, and final zero-leftover check)? Run the script below in an <strong>Administrator PowerShell</strong> window after adjusting the top 3 variables (<code>$InstallDir</code>, <code>$SourceDir</code>, <code>$DeleteWholeSourceRepo</code>).",
      "dl.manual.ps.head": "PowerShell (Administrator) — Full Manual Uninstall & Source/Build Cleanup",
      "dl.star.eyebrow": "COMMUNITY",
      "dl.star.title": "GitHub Star History",
      "dl.star.sub": "saeot is open source under the MIT License. Stars and compatibility reports directly guide every release.",

      // Diagnostics Page
      "diag.hero.t": "Compatibility Diagnostics Built to Stabilize Every App",
      "diag.hero.d": "Our goal is stable operation across every Windows application except mandatory OS/security protections — backed by structured local diagnostics and live alerts.",
      "diag.split.eyebrow": "DUAL-FILE JSONL LOGGING",
      "diag.split.title": "Clean Separation Between Traces and Problem Logs",
      "diag.split.sub": "Routine attachment traces and real failures live in separate JSONL files so issues surface instantly without noise.",
      "diag.f1.b": "Full Trace Log (OPTIONAL · OFF BY DEFAULT)",
      "diag.f1.t": "All Rendering & Attachment Attempts",
      "diag.f1.d": "Disabled by default to avoid routine disk I/O; when enabled in Settings, records chronological JSONL traces of service startup, injection attempts, and hook loads.",
      "diag.f2.b": "Dedicated Error Log (ON BY DEFAULT)",
      "diag.f2.t": "Warnings, Errors & Faults Isolated",
      "diag.f2.d": "Captures only WARN, ERROR, and FAULT records in a dedicated file and notifies the Settings UI and tray immediately via SharedControl IPC v2.",
      "diag.ex.eyebrow": "PLAIN-LANGUAGE ERROR INSPECTOR",
      "diag.ex.title": "Cryptic OS Error Codes Translated Into Clear Guidance",
      "diag.ex.sub": "The Settings Diagnostic Inspector decodes Win32, HRESULT, and SEH codes into plain language with recommended next steps.",
      "diag.ex.1.t": "SEH 0xC0000005 (ACCESS_VIOLATION)",
      "diag.ex.1.d": "Intercepted by saeot's per-process SEH circuit breaker to prevent an app crash, immediately falling back that process to native Windows fonts.",
      "diag.ex.2.t": "HRESULT 0x88985004 (DWRITE_E_FILEACCESS)",
      "diag.ex.2.d": "Explains AppContainer/LPAC font file access restrictions and guides ACL or EBDT mirror refresh recovery.",
      "diag.ex.3.t": "Win32 5 (ACCESS_DENIED)",
      "diag.ex.3.d": "Distinguishes elevated targets, protected security/anti-cheat processes (PPL), and processes exiting normally mid-attachment.",
      "diag.sb.eyebrow": "KERNEL SANDBOX & PRIVACY",
      "diag.sb.title": "Kernel-Level Respect for Protected Processes & Privacy",
      "diag.sb.1.t": "CIG · Win32kLockdown · PPL · Kernel Anti-Cheat Detection",
      "diag.sb.1.d": "Automatically skips MicrosoftSignedOnly (Chrome/Edge), DisallowWin32kSystemCalls (Firefox), PPL, and ObRegisterCallbacks kernel anti-cheat/EDR protected processes without touching remote memory.",
      "diag.sb.2.t": "Zero Network Telemetry (100% Local)",
      "diag.sb.2.d": "Diagnostic logs remain strictly on your local disk and are never uploaded. Clear them anytime inside the Settings Diagnostic Inspector.",
      "diag.sb.3.t": "Global GetLastError() Preservation",
      "diag.sb.3.d": "LastErrorGuard wraps TLS and loader hooks so OS/UWP apps like SystemSettings.exe preserve exact fallback error codes.",

      // Terms Page
      "terms.hero.t": "User Terms (Release & Beta Versions)",
      "terms.hero.d": "The same channel-specific terms are shown in the installer (including silent mode), Settings &amp; Tray [User Terms...], and <code>saeot_cli terms</code>.",
      "terms.p2": "100% Local Diagnostic Logs",
      "terms.p3": "Implicit Consent Upon Use",
      "terms.rel.eyebrow": "RELEASE VERSION (STABLE CHANNEL)",
      "terms.rel.title": "Release Version User Terms",
      "terms.rel.sub": "Applies to stabilized Release builds distributed from the <code>master</code> branch.",
      "terms.rel.1.t": "Release Version Overview & Non-Destructive Operation",
      "terms.rel.1.b": "saeot <strong>Release</strong> is a stabilized Windows 11 release delivering FreeType-powered macOS-style typography and full-color emoji. It never modifies system font files (<code>C:\\Windows\\Fonts</code>) and operates via runtime API hooks and a non-destructive EBDT mirror cache (<code>%ProgramData%\\saeot\\ebdt_cache</code>).",
      "terms.rel.2.t": "Compatibility Scope & Precautions",
      "terms.rel.2.b": "saeot targets stable operation across general Windows 11 applications while automatically excluding kernel, security, anti-cheat, and protected system processes. OS updates, GPU driver changes, third-party security software, or specialized custom renderers may occasionally exhibit rendering quirks; you can exclude any specific app anytime in Settings.",
      "terms.rel.3.t": "Local Diagnostic Logging (Error-Only by Default)",
      "terms.rel.3.b": "Hook or rendering failures are logged locally to <code>%ProgramData%\\saeot\\logs\\saeot_errors.jsonl</code> (or <code>%LOCALAPPDATA%\\saeot\\logs\\</code> when restricted) with technical metadata such as process name, path, architecture, and error codes. Full attempt tracing (<code>saeot_diag.jsonl</code>) is OFF by default and opt-in via Settings. All logs stay 100% local, are never uploaded automatically, and can be inspected or cleared anytime (<code>saeot_cli logs clear</code>).",
      "terms.rel.4.t": "Instant Recovery & Disclaimer",
      "terms.rel.4.b": "Press <code>Ctrl+Alt+Shift+F12</code>, run <code>saeot_cli stop</code> or <code>saeot_cli uninstall</code>, remove via Windows Installed Apps, or boot into Windows Safe Mode to restore native Windows 11 rendering immediately. This open-source software (MIT License) is provided AS-IS without warranty; the authors are not liable for malfunction or data loss resulting from its use.",
      "terms.rel.5.t": "Update Channel & Implicit Agreement",
      "terms.rel.5.b": "Release builds track the stable <code>release</code> channel by default and may switch to <code>beta</code> anytime via Settings or CLI. By installing, running, or using saeot, you <strong>implicitly agree</strong> to all terms above. If you do not agree, stop using saeot and uninstall it via <code>saeot_cli uninstall</code>.",
      "terms.beta.eyebrow": "BETA VERSION (PRE-RELEASE CHANNEL)",
      "terms.beta.title": "Beta Version User Terms",
      "terms.beta.sub": "Applies to pre-release <code>develop</code> builds offering early access to upcoming features and compatibility fixes.",
      "terms.beta.1.t": "Beta (Pre-Release) Version Notice",
      "terms.beta.1.b": "saeot <strong>Beta (develop channel)</strong> is a pre-release test build providing early access to upcoming features and compatibility improvements ahead of the next stable release. Features, defaults, and behavior may change without notice and may contain incomplete changes.",
      "terms.beta.2.t": "Elevated Compatibility & Stability Risks",
      "terms.beta.2.b": "Compared to Release builds, Beta builds carry a higher risk of application launch failures, crashes, titlebar/UI misalignment, or rendering regressions. For production workloads or strict stability requirements, staying on the <strong>stable <code>release</code> channel</strong> is recommended.",
      "terms.beta.3.t": "Local Diagnostic Logging & Issue Reporting",
      "terms.beta.3.b": "To help identify and resolve regressions quickly during beta testing, hook and rendering failures are recorded locally to <code>%ProgramData%\\saeot\\logs\\saeot_errors.jsonl</code>. Logs remain 100% local, are never uploaded automatically, and can be attached voluntarily when reporting issues.",
      "terms.beta.4.t": "Instant Recovery & Disclaimer",
      "terms.beta.4.b": "Press <code>Ctrl+Alt+Shift+F12</code>, run <code>saeot_cli stop</code>, reinstall the stable Release build, or boot into Windows Safe Mode to restore native Windows fonts immediately. Beta builds are provided AS-IS without warranty; the authors are not liable for malfunction, instability, or data loss during beta testing.",
      "terms.beta.5.t": "Implicit Agreement for Beta Use",
      "terms.beta.5.b": "By installing, running, using a Beta build, or switching your update channel to <code>beta</code>, you <strong>implicitly agree</strong> to all Beta terms above, including elevated compatibility risks and local diagnostic logging. If you do not agree, switch back to Release or uninstall via <code>saeot_cli uninstall</code>.",
      "terms.lic.eyebrow": "OPEN SOURCE LICENSES",
      "terms.lic.title": "License & Third-Party Notices",
      "terms.lic.1": "<strong>saeot Source Code &amp; ARM64 Inline Hook:</strong> MIT License",
      "terms.lic.2": "<strong>FreeType 2.13.3:</strong> The FreeType Project License (FTL) — Portions © 2024 The FreeType Project",
      "terms.lic.3": "<strong>MinHook v1.3.4 &amp; HDE 32/64:</strong> BSD 2-Clause License",

      // FAQ Page
      "faq.p1": "Security · Anti-Cheat · Browsers · Recovery",
      "faq.hero.t": "Frequently Asked Questions (FAQ)",
      "faq.hero.d": "Straight answers on Windows SmartScreen, antivirus false positives, anti-cheat, MacType differences, Chrome CIG, 6K/8K HiDPI, Raster Fonts, and clean removal.",
      "faq.cat1.eyebrow": "SECURITY &amp; TRUST",
      "faq.cat1.title": "Security, Trust, Antivirus &amp; Anti-Cheat",
      "faq.q1.q": "Why do Windows SmartScreen or some antivirus engines flag saeot?",
      "faq.q1.a": "Two reasons: first, saeot is an unsigned open-source binary (no paid EV code-signing certificate yet), which triggers SmartScreen; second, like MacType or Windhawk, it injects a hook DLL (<code>CreateRemoteThread</code>/<code>QueueUserAPC</code>) into GUI apps to replace font rendering, which heuristic AV scanners often flag. Every release is built transparently by GitHub Actions from this public repository with <code>SHA256SUMS.txt</code>, and you can also compile everything locally with <code>.\\scripts\\build.ps1</code>.",
      "faq.q1b.q": "Windows 11 Smart App Control is blocking installation or launch — what should I do?",
      "faq.q1b.a": "Unlike SmartScreen, Windows 11 <strong>Smart App Control (SAC)</strong> enforces a hard block with no <em>Run anyway</em> option and no per-app/folder allowlist (unblocking the file or adding Defender exclusions does not bypass SAC). Because saeot is currently an unsigned open-source release, SAC in <em>On</em> mode will block both the installer and hook DLLs. To run saeot, set SAC to <strong>Off</strong> in <strong>Windows Security → App &amp; browser control → Smart App Control settings</strong> (Microsoft Defender real-time protection and SmartScreen stay active). Note that on older Windows 11 builds, turning SAC off cannot be undone without a clean Windows reinstall, so review the on-screen note before switching. All official releases are built publicly by GitHub Actions with verifiable <code>SHA256SUMS.txt</code> digests.",
      "faq.q2.q": "Why does installation require Administrator (UAC) privileges?",
      "faq.q2.a": "Elevation is used strictly to install into <code>C:\\Program Files\\saeot</code>, grant read/execute ACLs to <code>ALL APPLICATION PACKAGES</code> so WinUI 3 / UWP / AppContainer apps can load the hook DLL, hook elevated desktop apps, and register optional auto-start. <strong>Zero Windows system files (<code>C:\\Windows\\Fonts</code>, <code>gdi32.dll</code>, <code>dwrite.dll</code>, etc.) are ever modified.</strong>",
      "faq.q3.q": "Is it safe to run alongside anti-cheat games (Vanguard, EAC, BattlEye, FACEIT)?",
      "faq.q3.a": "saeot explicitly excludes 30+ mandatory OS, PPL, security, and anti-cheat processes and detects <code>ObRegisterCallbacks</code> handle stripping so protected processes are skipped. However, kernel anti-cheats are intentionally strict toward system-wide injectors — <strong>before launching competitive online games, press <code>Ctrl+Alt+Shift+F12</code> or choose Tray → Completely Turn Off saeot</strong>.",
      "faq.q4.q": "Does saeot phone home or collect any telemetry?",
      "faq.q4.a": "<strong>Zero telemetry.</strong> Error logs (<code>%ProgramData%\\saeot\\logs\\saeot_errors.jsonl</code>; full trace log <code>saeot_diag.jsonl</code> is OFF by default) stay 100% local on disk. The only outbound network requests happen when you explicitly check for updates or upgrade via Settings/CLI (querying <code>api.github.com/repos/sky923/saeot/releases</code> and verifying SHA-256). The injected <code>saeot_hook*.dll</code> imports zero networking APIs.",
      "faq.cat2.eyebrow": "RENDERING &amp; COMPATIBILITY",
      "faq.cat2.title": "Rendering, Browsers, HiDPI &amp; Compatibility",
      "faq.q5.q": "How is saeot different from MacType?",
      "faq.q5.a": "saeot is built from scratch for Windows 11 24H2–26H2. Beyond GDI, it unifies <strong>DirectWrite, Direct2D, Uniscribe, GDI+, WinUI 3, and visible <code>conhost.exe</code></strong>, enhances Chrome/Edge without weakening CIG sandboxing (via Light/Dark balanced <code>Avalon.Graphics</code> + on-demand unhinted <code>gasp</code> &amp; EBDT-free font mirrors), adds 0px-aligned full-color emoji to legacy Win32 apps and titlebars, supports 6K/8K HiDPI and hybrid <code>Raster Fonts</code>, and ships static <code>/MT</code> builds with zero external DLLs (<code>x64</code>/<code>x86</code>/<code>ARM64</code>).",
      "faq.q6.q": "Why do Chrome / Edge web pages differ from Firefox?",
      "faq.q6.a": "Chrome and Edge renderer processes enforce Windows kernel <strong>CIG (<code>MicrosoftSignedOnly</code>)</strong>, which blocks unsigned DLLs. Rather than disabling browser security, saeot renders browser UI directly via FreeType and tunes web page rendering through official OS paths (Light/Dark balanced <code>Avalon.Graphics</code> macOS gamma/contrast + on-demand unhinted <code>gasp</code> <code>unhint_cache</code> &amp; EBDT-free <code>ebdt_cache</code> mirrors). If you want direct FreeType rendering inside web content too, <strong>Mozilla Firefox</strong> is recommended.",
      "faq.q6b.q": "Does saeot work with modern Windows 11 apps (WinUI — Explorer, Notepad, Settings, Store)?",
      "faq.q6b.a": "Yes! <strong>File Explorer, Notepad, Windows Terminal, Windows Settings</strong>, and standard <strong>WinUI 3 apps</strong> receive direct macOS FreeType rendering (AppContainer sandbox permissions are configured automatically during installation). Signature-locked apps like <strong>Microsoft Store</strong> (CIG/PPL) and embedded <strong>WebView2</strong> pages stay secure with official OS calibration instead of hooking, while Lock Screen and Task Manager are excluded for stability. If a WinUI app was already open before saeot started, simply <strong>close and reopen it once</strong> to refresh cached text. See the <a href=\"./features.html#winui-guide\">WinUI guide on the Features page</a> for the full table.",
      "faq.q7.q": "What display resolutions and DPI scales are supported?",
      "faq.q7.a": "From <code>720p</code>/<code>1080p</code> all the way up to <strong>6K (<code>6144×3456</code>), 8K (<code>7680×4320</code>), and super-ultrawide</strong> (<code>16384×2048</code> GDI row buffers, <code>16384×384</code> titlebar buffers). Across <code>100%–400%</code> (<code>96–384 DPI</code>, headroom up to <code>600%</code>), all 11 Win32 window frame styles align to Windows 11 DWM with <strong>0px offset</strong>, and both Settings and Setup dialogs auto-scale to fit compact/high-DPI screens (<code>1080p@150%</code>, <code>768p</code>).",
      "faq.q8.q": "Does conhost.exe with Raster Fonts (Terminal) display CJK and color emoji?",
      "faq.q8.a": "Yes. Starting in <code>v1.4.26</code>, saeot includes a <strong>hybrid Raster Fonts renderer</strong>: pure 7-bit ASCII stays 100% native GDI <code>Terminal</code> bitmap with zero overhead, while non-ASCII runs (Korean, Japanese, Chinese, Cyrillic, Greek, accented Latin <code>é</code>, box-drawing <code>┌─█</code>, and COLRv1 color emoji <code>😍</code>) are seamlessly composited with FreeType multi-script fallback fitted to each console cell.",
      "faq.q9.q": "Does it run on Windows 11 ARM64 (Snapdragon X, etc.)?",
      "faq.q9.a": "Yes — GitHub Actions automatically builds and publishes a native <code>ARM64</code> package with a custom ARM64 inline trampoline hook engine. That said, <strong>real ARM64 hardware verification is still ongoing</strong>, so field reports from ARM64 users are very welcome.",
      "faq.cat3.eyebrow": "PERFORMANCE &amp; RECOVERY",
      "faq.cat3.title": "Performance, Troubleshooting &amp; Clean Removal",
      "faq.q10.q": "How much CPU and RAM does saeot use?",
      "faq.q10.a": "Idle CPU stays <strong>below 0.1%</strong> (event-driven <code>SetWinEventHook</code> + lightweight 500ms delta sweep), and the background service + tray use just a few MB of RAM. Each hooked app uses a bounded LRU glyph cache (<code>4,096</code> entries) and OS zero-copy file mapping for large emoji/fallback fonts.",
      "faq.q11.q": "What if a specific app renders oddly or throws an error?",
      "faq.q11.a": "Open <strong>Settings → Diagnostic Logs...</strong> for plain-language Win32/HRESULT/SEH explanations, and add the process executable under <code>[Exclusions]</code> in <code>%LOCALAPPDATA%\\saeot\\saeot.ini</code>. Even if an unexpected fault occurs, the per-process <strong>SEH circuit breaker</strong> catches it to prevent crashes and falls back to native Windows fonts. Please share logs on GitHub Issues so we can fix it permanently.",
      "faq.q12.q": "How do I turn it off instantly or uninstall completely?",
      "faq.q12.a": "Press <strong><code>Ctrl + Alt + Shift + F12</code></strong> anytime to restore native Windows rendering in 0.001s. To uninstall with zero leftovers, use <strong>Windows Settings → Apps → Installed apps → Uninstall</strong> (<code>saeot_setup.exe /UNINSTALL</code>) or elevated <code>saeot_cli uninstall</code>. Interactive uninstall lets you choose whether to <strong>also delete user settings &amp; logs (<code>saeot.ini</code>, <code>font_sub.ini</code>, <code>mac_input.ini</code>, <code>logs</code>)</strong>, and passing <code>/DELETE-SETTINGS</code> (<code>/PURGE</code>) or <code>/KEEP-SETTINGS</code> decides immediately and skips the prompt—cleanly removing caches, <code>AppUserModelId</code>, registry metadata, <code>saeot_setup.exe</code>, and the install folder. Supported on both <strong>Windows 10 (1809+ / 22H2) and Windows 11</strong>.",
      "faq.q14.q": "How does the experimental 'macOS Keyboard Input' feature work, and is it safe with games / anti-cheat?",
      "faq.q14.a": "Both <strong>macOS Special Character Shortcuts (94)</strong> and <strong>macOS Subword (CamelCase + Symbol) Navigation &amp; Deletion (←/→/Backspace/Delete)</strong> default to <strong>OFF</strong>. Special character shortcuts work by physical scan code regardless of IME state with 5 immediate 1-tap dead keys (<code>`</code>, <code>e</code>, <code>u</code>, <code>i</code>, <code>n</code>) and per-item passthrough when disabled. Auto trigger picks <strong>Left Alt</strong> on Korean 103/106-key keyboards (preserving Han/Eng) and <strong>Both Alt</strong> otherwise. Whenever both features are OFF—or when any anti-cheat or protected game runs—<code>WH_KEYBOARD_LL</code> is completely removed from the system, and you can also register per-feature excluded apps (e.g. <code>code.exe</code>, <code>windowsterminal.exe</code>).",
      "faq.q13.q": "How do I manually uninstall saeot (installed OR built from source & registered) without the uninstaller or saeot_cli?",
      "faq.q13.a": "Whether installed via setup or built from source, saeot never modifies Windows system files (<code>C:\\Windows\\Fonts</code>, <code>gdi32.dll</code>, <code>dwrite.dll</code>) and installs no kernel drivers or Windows SCM services. To remove every piece by hand: ① press <code>Ctrl+Alt+Shift+F12</code> and end <code>saeot_svc.exe</code>, <code>saeot_tray.exe</code>, and <code>saeot_helper32.exe</code> → ② delete Task Scheduler entries (<code>\\saeot\\SaeotService</code>, <code>SaeotTray</code>) and <code>HKCU\\...\\Run</code> values → ③ remove <code>Saeot Symbols</code> / <code>(saeot)</code> / <code>\\saeot\\sym_fonts\\</code> entries from <code>HKCU\\...\\Fonts</code> and restart <code>FontCache</code> → ④ run <code>cttune</code> (or restore exact pre-install ClearType &amp; <code>Avalon.Graphics</code> values from <code>native_registry_backup.ini</code>) → ⑤ strip <code>SAEOT-SYMBOLS-BEGIN</code>…<code>END</code> blocks from Firefox profiles if used → ⑥ delete <code>HKCU\\Software\\saeot</code>, <code>AppUserModelId\\saeot.Desktop</code>, plus installer keys (<code>HKLM\\SOFTWARE\\saeot</code>, <code>Uninstall\\saeot</code>, <code>App Paths</code>, System/User <code>Path</code>, Start Menu shortcut) → ⑦ delete <code>C:\\Program Files\\saeot</code> (if installed), <code>%ProgramData%\\saeot</code>, <code>%LOCALAPPDATA%\\saeot</code>, and for source builds <code>&lt;repo&gt;\\build</code> &amp; <code>dist</code> (or the entire <code>&lt;repo&gt;</code> folder), then reboot. See the installed vs. source-built table and PowerShell script in the <a href=\"./download.html#manual-uninstall\">Manual Uninstall Guide</a> on the Downloads page.",
      "faq.link.md": "Read FAQ.md on GitHub ↗",
      "faq.link.sec": "SECURITY.md Policy ↗",
      "faq.link.issues": "Report Compatibility Issue ↗"
    }
  };

  if (window.SAEOT_I18N_EXTRA && typeof window.SAEOT_I18N_EXTRA === "object") {
    Object.keys(window.SAEOT_I18N_EXTRA).forEach((code) => {
      if (window.SAEOT_I18N_EXTRA[code] && typeof window.SAEOT_I18N_EXTRA[code] === "object") {
        I18N[code] = window.SAEOT_I18N_EXTRA[code];
      }
    });
  }

  function getSaved(key) {
    try { return localStorage.getItem(key); } catch (_) { return null; }
  }
  function setSaved(key, val) {
    try { localStorage.setItem(key, val); } catch (_) {}
  }

  function normalizeLang(raw) {
    const s = String(raw || "").toLowerCase().trim();
    if (s === "ko" || s.startsWith("ko-")) return "ko";
    if (s === "ja" || s.startsWith("ja-")) return "ja";
    if (s === "zh-tw" || s === "zh-hk" || s === "zh-mo" || s.startsWith("zh-hant")) return "zh-tw";
    if (s === "zh" || s === "zh-cn" || s.startsWith("zh-")) return "zh-cn";
    if (s === "en" || s.startsWith("en-")) return "en";
    return "";
  }

  let currentLang = normalizeLang(getSaved("saeot_lang")) || normalizeLang(navigator.language) || "en";
  let currentShotLang = currentLang === "ko" ? "ko" : "en";
  let currentShotView = "rendering";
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
    const isBeta = latestRelease ? !!latestRelease.prerelease : false;
    const badgeLabels = {
      ko:      { beta: "베타 버전 (Beta)",      release: "안정 버전 (Release)" },
      en:      { beta: "Beta",                 release: "Release" },
      ja:      { beta: "ベータ版 (Beta)",       release: "安定版 (Release)" },
      "zh-cn": { beta: "测试版 (Beta)",         release: "稳定版 (Release)" },
      "zh-tw": { beta: "測試版 (Beta)",         release: "正式版 (Release)" }
    };
    const lblSet = badgeLabels[currentLang] || badgeLabels.en;
    const prefix = isBeta ? lblSet.beta : lblSet.release;

    if (badge) {
      badge.classList.toggle("badge-amber", isBeta);
      badge.classList.toggle("badge-green", !isBeta);
      badge.innerHTML = `<span class="badge-dot"></span>${prefix} · ${tag}`;
    }
    if (meta && latestRelease) {
      meta.removeAttribute("data-i18n");
      const latestPrefixes = {
        ko: "최신 빌드",
        en: "Latest build",
        ja: "最新ビルド",
        "zh-cn": "最新构建",
        "zh-tw": "最新建置"
      };
      meta.textContent = `${latestPrefixes[currentLang] || latestPrefixes.en}: ${latestRelease.tag} (${latestRelease.date})`;
    }
    if (starPill && typeof starCount === "number") {
      starPill.textContent = `★ ${starCount.toLocaleString()} Stars`;
    }
  }

  function updateSettingsScreenshot(shotLang, shotView) {
    if (shotLang === "en" || shotLang === "ko") currentShotLang = shotLang;
    if (shotView === "rendering" || shotView === "fontsub" || shotView === "macchars" || shotView === "macsubword") {
      currentShotView = shotView;
    }

    const themeSuffix = currentTheme === "dark" ? "-dark" : "";
    const img = document.getElementById("settingsShotImg");
    const cap = document.getElementById("settingsShotCaption");
    const tabKo = document.getElementById("shotTabKo");
    const tabEn = document.getElementById("shotTabEn");
    const viewRen = document.getElementById("shotViewRendering");
    const viewFs = document.getElementById("shotViewFontSub");
    const viewMc = document.getElementById("shotViewMacChars");
    const viewMs = document.getElementById("shotViewMacSubword");
    const dict = I18N[currentLang] || I18N.en;

    const viewMeta = {
      rendering:  { prefix: "settings",         w: 1782, h: 1461, capKo: "feat.ui.capKo",           capEn: "feat.ui.capEn",           altKo: "새옷 Windows 11 WinUI 3 렌더링 설정 창 (한국어 UI)",                     altEn: "saeot Windows 11 WinUI 3 Rendering settings window (English UI)" },
      fontsub:    { prefix: "fontsub",          w: 1842, h: 1611, capKo: "feat.ui.capFontSubKo",    capEn: "feat.ui.capFontSubEn",    altKo: "새옷 Windows 11 WinUI 3 폰트 교체 탭 (한국어 UI)",                       altEn: "saeot Windows 11 WinUI 3 Font Substitution tab (English UI)" },
      macchars:   { prefix: "macinput",         w: 1842, h: 1611, capKo: "feat.ui.capMacCharsKo",   capEn: "feat.ui.capMacCharsEn",   altKo: "새옷 Windows 11 WinUI 3 macOS 키 입력 지원 — 특수문자 단축키 (한국어 UI)", altEn: "saeot Windows 11 WinUI 3 macOS Keyboard Input — Special Characters (English UI)" },
      macsubword: { prefix: "macinput-subword", w: 1842, h: 1551, capKo: "feat.ui.capMacSubwordKo", capEn: "feat.ui.capMacSubwordEn", altKo: "새옷 Windows 11 WinUI 3 macOS 키 입력 지원 — 서브워드 이동·삭제 (한국어 UI)", altEn: "saeot Windows 11 WinUI 3 macOS Keyboard Input — Subword Navigation & Delete (English UI)" }
    };
    const meta = viewMeta[currentShotView] || viewMeta.rendering;

    if (img) {
      img.src = `./assets/${meta.prefix}-${currentShotLang}${themeSuffix}.png`;
      img.width = meta.w;
      img.height = meta.h;
      img.alt = currentShotLang === "en" ? meta.altEn : meta.altKo;
    }
    if (cap) {
      const capKey = currentShotLang === "en" ? meta.capEn : meta.capKo;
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
    if (viewRen) {
      viewRen.classList.toggle("active", currentShotView === "rendering");
      viewRen.setAttribute("aria-selected", currentShotView === "rendering" ? "true" : "false");
    }
    if (viewFs) {
      viewFs.classList.toggle("active", currentShotView === "fontsub");
      viewFs.setAttribute("aria-selected", currentShotView === "fontsub" ? "true" : "false");
    }
    if (viewMc) {
      viewMc.classList.toggle("active", currentShotView === "macchars");
      viewMc.setAttribute("aria-selected", currentShotView === "macchars" ? "true" : "false");
    }
    if (viewMs) {
      viewMs.classList.toggle("active", currentShotView === "macsubword");
      viewMs.setAttribute("aria-selected", currentShotView === "macsubword" ? "true" : "false");
    }

    // Also sync WinUI 3 preview cards on index.html with current language & theme!
    // Screenshots on disk ship in Korean (-ko) and English (-en); JA/ZH-CN safely use English assets.
    const homeAssetLang = currentLang === "ko" ? "ko" : "en";
    const homeSettingsImg = document.getElementById("homeSettingsImg");
    if (homeSettingsImg) {
      homeSettingsImg.src = `./assets/settings-${homeAssetLang}${themeSuffix}.png`;
    }
    const homeFontSubImg = document.getElementById("homeFontSubImg");
    if (homeFontSubImg) {
      homeFontSubImg.src = `./assets/fontsub-${homeAssetLang}${themeSuffix}.png`;
    }
    const homeMacInputImg = document.getElementById("homeMacInputImg");
    if (homeMacInputImg) {
      homeMacInputImg.src = `./assets/macinput-${homeAssetLang}${themeSuffix}.png`;
    }
    const homeMacSubwordImg = document.getElementById("homeMacSubwordImg");
    if (homeMacSubwordImg) {
      homeMacSubwordImg.src = `./assets/macinput-subword-${homeAssetLang}${themeSuffix}.png`;
    }
  }

  function applyLanguage(lang, persist = true) {
    currentLang = normalizeLang(lang) || "en";
    if (!I18N[currentLang]) currentLang = "en";
    if (persist) setSaved("saeot_lang", currentLang);
    document.documentElement.lang = currentLang === "zh-tw" ? "zh-TW" : (currentLang === "zh-cn" ? "zh-CN" : currentLang);

    const dict = I18N[currentLang] || I18N.en;
    document.querySelectorAll("[data-i18n]").forEach((el) => {
      const k = el.getAttribute("data-i18n");
      if (dict[k]) el.innerHTML = dict[k];
    });

    const langSelect = document.getElementById("langSelect");
    if (langSelect && langSelect.value !== currentLang) langSelect.value = currentLang;
    const langBtn = document.getElementById("langToggle");
    if (langBtn) langBtn.textContent = currentLang === "ko" ? "EN" : "한국어";

    const path = (location.pathname || "").toLowerCase();
    const titleTable = {
      ko: {
        features: "기능 · 미리보기 — 새옷 (saeot)",
        download: "다운로드 · 빌드 — 새옷 (saeot)",
        diagnostics: "호환성 · 진단 — 새옷 (saeot)",
        faq: "자주 묻는 질문 (FAQ) — 새옷 (saeot)",
        terms: "사용자 약관 — 새옷 (saeot)",
        home: "새옷 (saeot) — Windows 11 macOS 폰트 & 컬러 이모지 엔진"
      },
      en: {
        features: "Features & Live UI — saeot",
        download: "Downloads & Build — saeot",
        diagnostics: "Compatibility & Diagnostics — saeot",
        faq: "FAQ — saeot",
        terms: "User Terms — saeot",
        home: "saeot — macOS Font & Color Emoji Engine for Windows 11"
      },
      ja: {
        features: "機能・プレビュー — saeot",
        download: "ダウンロード・ビルド — saeot",
        diagnostics: "互換性・診断 — saeot",
        faq: "よくある質問 (FAQ) — saeot",
        terms: "利用規約 — saeot",
        home: "saeot — Windows 11 向け macOS フォント＆カラー絵文字エンジン"
      },
      "zh-cn": {
        features: "功能与界面预览 — saeot",
        download: "下载与构建 — saeot",
        diagnostics: "兼容性与诊断 — saeot",
        faq: "常见问题 (FAQ) — saeot",
        terms: "用户条款 — saeot",
        home: "saeot — Windows 11 macOS 字体与彩色表情引擎"
      },
      "zh-tw": {
        features: "功能與介面預覽 — saeot",
        download: "下載與建置 — saeot",
        diagnostics: "相容性與診斷 — saeot",
        faq: "常見問題 (FAQ) — saeot",
        terms: "使用者條款 — saeot",
        home: "saeot — Windows 11 macOS 字型與彩色表情符號引擎"
      }
    };
    const titles = titleTable[currentLang] || titleTable.en;
    if (path.endsWith("features.html")) document.title = titles.features;
    else if (path.endsWith("download.html")) document.title = titles.download;
    else if (path.endsWith("diagnostics.html")) document.title = titles.diagnostics;
    else if (path.endsWith("faq.html")) document.title = titles.faq;
    else if (path.endsWith("terms.html")) document.title = titles.terms;
    else document.title = titles.home;

    updateSettingsScreenshot(currentLang === "ko" ? "ko" : "en");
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
    updateSettingsScreenshot();
  }

  function applyGitHubPayload(data) {
    if (!data) return;
    if (typeof data.stars === "number") starCount = data.stars;
    if (data.release) {
      latestRelease = data.release;
      const assets = data.release.assets || [];
      const pickArchAsset = (arch) =>
        assets.find((a) => a.name.toLowerCase().endsWith(`${arch}-setup.exe`)) ||
        assets.find((a) => a.name.toLowerCase().endsWith(`${arch}.zip`));

      for (const arch of ["x64", "arm64", "x86"]) {
        const asset = pickArchAsset(arch);
        if (asset) {
          const lk = document.getElementById(`link-${arch}`);
          const mt = document.getElementById(`meta-${arch}`);
          if (lk) lk.href = asset.url;
          if (mt) mt.textContent = `${asset.name} (${formatBytes(asset.size)})`;
        }
      }
      const sha = assets.find((a) => a.name.toLowerCase().includes("sha256"));
      if (sha) {
        const lk = document.getElementById("link-sha256");
        if (lk) lk.href = sha.url;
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
      const relRes = await fetch(`${REPO_API}/releases?per_page=10`);
      if (relRes.ok) {
        const releases = await relRes.json();
        const nonDraft = releases.filter((r) => !r.draft);
        const latest = nonDraft.find((r) => !r.prerelease) || nonDraft[0];
        if (latest) {
          payload.release = {
            tag: latest.tag_name,
            prerelease: !!latest.prerelease,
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

    const langSelect = document.getElementById("langSelect");
    if (langSelect) {
      langSelect.value = currentLang;
      langSelect.addEventListener("change", () => applyLanguage(langSelect.value, true));
    }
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
    const viewRen = document.getElementById("shotViewRendering");
    const viewFs = document.getElementById("shotViewFontSub");
    const viewMc = document.getElementById("shotViewMacChars");
    const viewMs = document.getElementById("shotViewMacSubword");
    if (tabKo) tabKo.addEventListener("click", () => updateSettingsScreenshot("ko", currentShotView));
    if (tabEn) tabEn.addEventListener("click", () => updateSettingsScreenshot("en", currentShotView));
    if (viewRen) viewRen.addEventListener("click", () => updateSettingsScreenshot(currentShotLang, "rendering"));
    if (viewFs) viewFs.addEventListener("click", () => updateSettingsScreenshot(currentShotLang, "fontsub"));
    if (viewMc) viewMc.addEventListener("click", () => updateSettingsScreenshot(currentShotLang, "macchars"));
    if (viewMs) viewMs.addEventListener("click", () => updateSettingsScreenshot(currentShotLang, "macsubword"));

    loadGitHubData();
  });
})();
