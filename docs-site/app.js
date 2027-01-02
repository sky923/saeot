(() => {
  const OWNER = "sky923";
  const REPO  = "saeot";
  const REPO_API = `https://api.github.com/repos/${OWNER}/${REPO}`;
  const FALLBACK_TAG = "v2.19.0";
  const CACHE_KEY = "saeot_gh_cache_v32";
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
      "footer.copy": "© 2026-2027 sky923 · 새옷 (saeot) · MIT License · Portions © 2024 The FreeType Project",

      // Home
      "home.title": "색 번짐 없는 선명한 글꼴과<br /><span class=\"hero-accent\">풀컬러 이모지 · 전역 폰트 교체</span>",
      "home.sub": "<strong>새옷(saeot)</strong>은 FreeType 2.13.3으로 ClearType RGB 색 번짐을 제거하고 무힌팅 그레이스케일·광학 획 보정, 풀컬러 이모지, 원본 비변경 NFD→NFC 렌더링을 적용하는 초경량 엔진입니다. 탐색기·브라우저·IDE·<code>conhost.exe</code>·레거시 타이틀바까지 OS 파일 수정 없이 동작합니다.",
      "home.cta.dl": "최신 버전 다운로드",
      "home.cta.feat": "기능 · 설정 창 보기",
      "home.cta.terms": "사용자 약관",
      "home.notice": "<strong>배포 채널 안내:</strong> <code>master</code>는 안정 버전(Release), <code>develop</code>은 사전 시험 버전(Beta)입니다. 오류는 <code>saeot_errors.jsonl</code>에 로컬 저장되며(<code>saeot_diag.jsonl</code> 기본 꺼짐), 사용 시 <a href=\"./terms.html\">사용자 약관</a>에 동의한 것으로 간주됩니다.",
      "home.m1": "유휴 CPU",
      "home.m2": "단축키 즉시 복귀",
      "home.m3.num": "0개",
      "home.m3": "외부 DLL · OS 파일 수정",
      "home.m4": "Windows 10 · 11 네이티브",

      "home.proof.eyebrow": "REAL 1:1 PIXEL PROOF",
      "home.proof.title": "실제 Windows 11 1:1 픽셀 렌더링 비교",
      "home.proof.sub": "이미지를 클릭하면 1:1 원본 해상도로 확대됩니다.",
      "home.proof.c1.b": "데스크톱 · 앱 텍스트",
      "home.proof.c1.t": "순수 그레이스케일 + 컬러 이모지 vs ClearType",
      "home.proof.c1.d": "RGB 색 번짐 없는 균일한 획 농도와 풀컬러 이모지를 비교해 보세요.",
      "home.proof.c1.cap": "위: 새옷 순수 그레이스케일 (색 번짐 없음 · 컬러 이모지) / 아래: Windows 기본 ClearType",
      "home.proof.c2.b": "Windows 기본 콘솔 (conhost.exe)",
      "home.proof.c2.t": "cmd · pwsh 가변 폰트 &amp; 풀컬러 이모지",
      "home.proof.c2.d": "가시 콘솔 창만 선별 감지해 가변 굵기와 셀 맞춤 ZWJ·피부색·키캡 이모지를 적용합니다(헤드리스 ConPTY 제외).",
      "home.proof.c2.cap": "왼쪽: Windows 기본 conhost.exe / 오른쪽: 새옷 적용 (Cascadia Mono 가변 굵기 + 풀컬러 이모지)",
      "home.proof.c3.b": "WinUI 3 네이티브 설정 창",
      "home.proof.c3.t": "라이트 · 다크 모드 &amp; 실시간 FreeType 미리보기",
      "home.proof.c3.d": "타이틀바 즉시 토글, 라이트·다크 동시 미리보기(전용 기호 포함), 통합 진단·성능 모니터, 일반 탭 자동 업데이트 확인을 한 창에서 제어합니다.",
      "home.proof.c3.cap": "WinUI 3 설정 창 — 실시간 FreeType 미리보기 · 렌더링/호환성 탭 · 다크/라이트 자동 전환",
      "home.proof.c4.b": "시스템 전역 폰트 교체",
      "home.proof.c4.t": "우선순위 3탭 · `*` 교체 배지 · 무한 순환 차단",
      "home.proof.c4.d": "폰트군 규칙 › 윈도우 UI(크기 포함) › 공통 스타일을 독립 제어하고, 활성 교체 `*` 배지, 누락 언어 영역 보완, 순환 차단을 지원합니다.",
      "home.proof.c4.cap": "WinUI 3 폰트 교체 — 연결형 3탭 · `*` 교체 배지 · 누락 영역 보완 · 등록(초록)/미등록·순환 차단(붉은색)",
      "home.proof.c5.b": "macOS 키 입력 지원 · 실험적",
      "home.proof.c5.t": "Option(⌥) 94종 특수문자 단축키 (데드키 1타)",
      "home.proof.c5.d": "한/영 무관 물리 키 위치로 94종 특수문자(·⌘·∞·€)를 입력합니다. 데드키 5종 1타 출력, 항목별 해제, 키보드 자동 감지를 지원합니다.",
      "home.proof.c5.cap": "WinUI 3 macOS 키 입력 (실험적) — 94종 ⌥/⌥+⇧ 개별 토글 · 데드키 1타 · 예외 앱 관리",
      "home.proof.c6.b": "서브워드 이동·삭제 · 실험적",
      "home.proof.c6.t": "CamelCase · 기호 이동·삭제 &amp; 안티치트 자동 보호",
      "home.proof.c6.d": "트리거+←/→(Shift 선택) 이동과 트리거+Backspace/Delete 삭제를 지원합니다(기본 꺼짐). 게임·안티치트 시 키보드 훅을 즉시 해제합니다.",
      "home.proof.c6.cap": "WinUI 3 서브워드 이동·삭제 (실험적) — ←/→/BS/Del · UIA 폴백 · 테스트란 · 안티치트 훅 해제",
      "home.nfd.b": "NEW IN v2.15 · 투명 NFD → NFC",
      "home.nfd.t": "자모 분리(NFD)를 원본 변경 없이 NFC처럼 표시",
      "home.nfd.d": "타 OS에서 전달된 한글 자모·일본어 탁점·베트남어·유럽어 NFD 문자열을 원본 파일명이나 앱 데이터 변경 없이 DirectWrite·Uniscribe·GDI·GDI+ 전 계층과 터미널(Windows Terminal PowerShell·Git Bash, conhost)에서 자연스럽게 완성형(NFC)으로 렌더링합니다. 실시간 NFC↔NFD 쌍방 편집 테스트와 클립보드 NFD 원클릭 변환을 제공합니다(파일 복사 제외).",
      "home.nfd.cta": "NFD → NFC 자세히 보기 →",
      "home.nfd.cap": "WinUI 3 폰트 렌더링 탭 — 투명 NFD → NFC 렌더링 · 실시간 쌍방 NFC↔NFD 테스트 및 클립보드 NFD 감지",

      "home.hub.eyebrow": "EXPLORE SAEOT",
      "home.hub.title": "페이지별 안내",
      "home.hub.sub": "기능, 설치, 진단, 약관을 주제별로 정리했습니다.",
      "home.hub.1.t": "기능 · 설정 창 · 비교표",
      "home.hub.1.d": "WinUI 3 설정 창, 픽셀·EBDT 옵션, 기존 도구 비교, 브라우저·WinUI 적용 범위.",
      "home.hub.2.t": "다운로드 · CLI · 소스 빌드",
      "home.hub.2.d": "x64·ARM64·x86 설치 패키지, 조용한 설치(/S), CLI, 소스 빌드, 7단계 수동 제거.",
      "home.hub.3.t": "호환성 · 진단 로그",
      "home.hub.3.d": "JSONL 분리 로깅, 오류 코드 해설, 커널 샌드박스·안티치트 보호 정책.",
      "home.hub.4.t": "정식 · 베타 사용자 약관",
      "home.hub.4.d": "Release·Beta 약관, 로컬 로깅 고지, 즉시 복구 방법, 오픈소스 라이선스.",

      "home.cta2.t": "OS 파일 수정 없이 바로 시작하세요",
      "home.cta2.d": "언제든 Ctrl+Alt+Shift+F12로 0.001초 만에 기본 ClearType으로 돌아갈 수 있습니다.",
      "home.cta2.b1": "최신 패키지 받기",
      "home.cta2.b2": "호환성 · 진단 보기",

      // Features Page
      "feat.hero.t": "핵심 기능과 실시간 설정",
      "feat.hero.d": "라이트·다크 실시간 미리보기를 보며 프리셋, 픽셀 모드, 폰트 교체, EBDT 미러와 진단을 제어합니다.",
      "feat.ui.eyebrow": "LIVE SETTINGS WINDOW · WINUI 3",
      "feat.ui.title": "WinUI 3 실시간 설정 창",
      "feat.ui.sub": "Windows 시스템 테마 컬러를 자동 추적하고 스크롤 깊이 구분으로 렌더링, 폰트 교체, 셸 아이콘, 진단, 업데이트를 한 창에서 관리합니다.",
      "feat.ui.viewRendering": "폰트 렌더링",
      "feat.ui.viewNfd": "NFD → NFC",
      "feat.ui.viewFontSub": "폰트 교체",
      "feat.ui.viewMacChars": "macOS 특수문자 (실험적)",
      "feat.ui.viewMacSubword": "macOS 서브워드 (실험적)",
      "feat.ui.ko": "한국어 UI",
      "feat.ui.en": "English UI",
      "feat.ui.zoom": "🔍 클릭 시 1:1 원본 픽셀 확대 (다크/라이트 연동)",
      "feat.ui.capKo": "한국어 UI · 렌더링 &amp; 미리보기 — 타이틀바 토글, 라이트·다크 동시 FreeType 미리보기, 프리셋 제어",
      "feat.ui.capEn": "English UI · Rendering &amp; Preview — 재시작 없는 언어 전환과 실시간 FreeType 미리보기",
      "feat.ui.capNfdKo": "한국어 UI · NFD → NFC 투명 렌더링 — 실시간 쌍방 NFC↔NFD 편집 테스트 및 클립보드 NFD 감지",
      "feat.ui.capNfdEn": "English UI · Transparent NFD → NFC — live bidirectional NFC↔NFD editor &amp; clipboard NFD detection",
      "feat.ui.capFontSubKo": "한국어 UI · 폰트 교체 — 연결형 3탭, 누락 영역 보완 폰트, 인앱 복사·붙여넣기, 순환 차단",
      "feat.ui.capFontSubEn": "English UI · Font Substitution — 연결형 3탭, 다국어 누락 영역 보완, 등록(초록)/미등록·순환(붉은색) 표시",
      "feat.ui.capMacCharsKo": "한국어 UI · macOS 키 입력 (실험적) — 94종 ⌥/⌥+⇧ 단축키, 데드키 1타, 예외 앱",
      "feat.ui.capMacCharsEn": "English UI · macOS Keyboard Input — 94 ⌥/⌥+⇧ shortcuts, 2-step combining accents, excluded apps",
      "feat.ui.capMacSubwordKo": "한국어 UI · 서브워드 이동·삭제 (실험적) — CamelCase·기호 이동/삭제, UIA 폴백, 안티치트 해제",
      "feat.ui.capMacSubwordEn": "English UI · Subword Nav &amp; Delete — CamelCase/symbol stops, UIA fallback, anti-cheat unhook",
      "feat.c1.t": "타이틀바 토글 &amp; 상태 배너",
      "feat.c1.d": "상단 토글 스위치로 즉시 켜고 끄며 픽셀 모드, 권한, 설치 상태, 적용 앱 수를 확인합니다.",
      "feat.c2.t": "라이트 · 다크 동시 미리보기",
      "feat.c2.d": "한글·영문·코드·컬러 이모지·전용 기호( ⌘ ⌥ ⌃ ⇧ · 닌텐도 · Tux)를 두 배경에서 동시에 비교합니다.",
      "feat.c3.t": "전역 폰트 교체 &amp; 설치 여부 표시",
      "feat.c3.d": "OS 파일 수정 없이 3단계 우선순위로 폰트와 UI 크기를 바꿉니다. 설치됨은 초록, 미설치·순환 차단은 붉은색으로 표시합니다.",
      "feat.c4.t": "진단·성능 모니터 · 자동 업데이트 확인",
      "feat.c4.d": "진단·로그 3탭(로그·새옷 전용 성능 모니터·EBDT)과 일반 탭 자동 업데이트 확인, Ctrl+Alt+Shift+F12 즉시 복귀를 지원합니다.",

      "feat.icon.eyebrow": "WINDOWS 11 ICON FAMILY",
      "feat.icon.title": "앱 · 트레이 아이콘 디자인",
      "feat.icon.sub": "앱 아이콘은 ClearType(좌)과 선명한 벡터(우)의 대비를, 트레이 아이콘은 활성(단색)·오류(선명한 활성 아이콘 위 붉은 !)·비활성(RGB 색번짐)·중지(앰버 !) 상태를 표시합니다.",
      "feat.icon.cap": "왼쪽: 앱 아이콘(16~256px) / 오른쪽: 3상태 트레이 아이콘(활성 초선명 · 비활성 ClearType · 중지 앰버 !)",

      "feat.core.eyebrow": "CORE CAPABILITIES",
      "feat.core.title": "6가지 핵심 기술",
      "feat.1.t": "픽셀 모드 &amp; EBDT 비트맵 무시",
      "feat.1.d": "그레이스케일, LCD RGB/BGR, 1-bit, 힌팅·서브픽셀 단계와 굴림/돋움 EBDT 제거 미러를 지원합니다.",
      "feat.2.t": "컬러 이모지 &amp; 크로스 플랫폼 기호",
      "feat.2.d": "콘솔·타이틀바 풀컬러 이모지와 활성 중 애플(·⌘⌥⌃⇧)·닌텐도·리눅스 기호를 자동 렌더링합니다.",
      "feat.3.t": "멀티모니터 · Per-Monitor DPI v2",
      "feat.3.d": "100%~600% 배율과 혼합 DPI 모니터에서도 자간, 굵기, 타이틀바 정렬을 0px로 유지합니다.",
      "feat.4.t": "제로카피 &amp; 이벤트 기반 설계",
      "feat.4.d": "파일 매핑으로 사설 RAM 90% 이상을 줄이고, SetWinEventHook 주입으로 유휴 CPU 0.00%를 유지합니다.",
      "feat.5.t": "외부 DLL 0개 · ARM64 네이티브",
      "feat.5.d": "/MT 정적 빌드로 외부 런타임이 없으며, x64·x86(MinHook)과 ARM64 인라인 훅을 지원합니다.",
      "feat.6.t": "5개 언어 내장 &amp; 외부 언어팩",
      "feat.6.d": "한국어·English·日本語·简体中文·繁體中文을 내장하며 <code>lang/</code> 폴더의 <code>.lang</code> 파일로 즉시 확장됩니다.",

      "feat.cmp.eyebrow": "COMPARISON",
      "feat.cmp.title": "Windows 기본 · 기존 도구 · 새옷 비교",
      "feat.cmp.h0": "항목",
      "feat.cmp.h1": "Windows 기본 (ClearType)",
      "feat.cmp.h2": "기존 폰트 도구",
      "feat.cmp.h3": "새옷 (saeot)",
      "feat.cmp.r1.k": "OLED · 고해상도 색 번짐",
      "feat.cmp.r1.a": "RGB 서브픽셀 색 번짐",
      "feat.cmp.r1.b": "구형 LCD 서브픽셀 중심",
      "feat.cmp.r1.c": "✓ 순수 그레이스케일 + 선택적 LCD",
      "feat.cmp.r2.k": "WinUI 3 · DirectWrite · 콘솔",
      "feat.cmp.r2.a": "기본 ClearType (콘솔 단색 이모지)",
      "feat.cmp.r2.b": "GDI 중심, 최신 앱·콘솔 제한",
      "feat.cmp.r2.c": "✓ GDI·DirectWrite·D2D·GDI+·conhost·타이틀바 통합",
      "feat.cmp.r3.k": "아키텍처",
      "feat.cmp.r3.a": "OS 기본",
      "feat.cmp.r3.b": "x86/x64 한정",
      "feat.cmp.r3.c": "✓ x64 · x86 · ARM64 정적 빌드",
      "feat.cmp.r4.k": "진단 · 안전장치",
      "feat.cmp.r4.a": "없음",
      "feat.cmp.r4.b": "오류 원인 파악 어려움",
      "feat.cmp.r4.c": "✓ SEH 서킷 브레이커 · 분리 오류 로그 · 코드 해설",
      "feat.cmp.r5.k": "원상 복구",
      "feat.cmp.r5.a": "기본 상태",
      "feat.cmp.r5.b": "재부팅·레지스트리 정리 필요",
      "feat.cmp.r5.c": "✓ OS 파일 무수정 · Ctrl+Alt+Shift+F12 즉시 복구",

      "feat.br.eyebrow": "BROWSER &amp; APP COVERAGE",
      "feat.br.title": "브라우저 · 앱별 적용 방식",
      "feat.br.h0": "브라우저 / 앱",
      "feat.br.h1": "UI",
      "feat.br.h2": "본문 렌더링",
      "feat.br.r1.k": "Mozilla Firefox (권장)",
      "feat.br.r1.a": "FreeType 직접 적용 (부모 · WebRender)",
      "feat.br.r1.b": "부모 · WebRender GPU 직접 적용 (Win32kLockdown·CIG+ACG 샌드박스 보호)",
      "feat.br.r2.k": "Chrome · Edge · WebView2",
      "feat.br.r2.a": "네이티브 UI만 FreeType 직접 적용 (WebUI 설정·DevTools·WebView2는 OS 보정)",
      "feat.br.r2.b": "CIG 렌더러에 Avalon.Graphics + 무힌팅/EBDT 미러 + 선택적 한자 보강(off/hanja/all)",
      "feat.br.r3.k": "Windows 11 최신 앱 (WinUI 2 · 3)",
      "feat.br.r3.a": "비-CIG 앱 FreeType 직접 적용 (탐색기·메모장·터미널·설정 · 서명 잠금 앱은 OS 보정)",
      "feat.br.r3.b": "DirectWrite(dwrite·DWriteCore) FreeType + Direct2D 그레이스케일·컬러 이모지 (서명 잠금·WebView2는 OS 보정)",
      "feat.br.r3b.k": "Electron · Qt · CEF · Java · Win32",
      "feat.br.r3b.a": "GDI·DirectWrite·Java 번들 FreeType 직접 적용 (자체 래스터라이저·CIG/ACG 제외)",
      "feat.br.r3b.b": "조기 APC 주입, DirectWrite·GDI·GDI+·외부 freetype.dll(Java Swing/JBR)·GetGlyphOutline (CEF 안전 폰트 전용, Qt 96 DPI 클리핑 방지)",
      "feat.br.r4.k": "Windows 콘솔 (conhost.exe)",
      "feat.br.r4.a": "가시 창만 FreeType 직접 적용 (타이틀바 포함 · ConPTY 제외)",
      "feat.br.r4.b": "GDI·Uniscribe 가변 폰트 wght + 셀 맞춤 풀컬러·ZWJ·피부색·키캡 이모지 + Raster Fonts 하이브리드",

      "feat.nfd.badge": "NEW IN v2.15 · DEFAULT ON",
      "feat.nfd.title": "투명 NFD → NFC 렌더링 및 클립보드 NFD 감지",
      "feat.nfd.sub": "원본 파일명이나 앱 텍스트 데이터를 변경하지 않고 분리된 NFD 비영어권 문자열을 NFC 완성형처럼 자연스럽게 표시합니다.",
      "feat.nfd.c1.t": "원본 비변경 전 계층 NFC 렌더링",
      "feat.nfd.c1.d": "한글 자모(ㅎㅏㄴㄱㅡㄹ), 일본어 탁점·반탁점, 베트남어·유럽어·그리스어·키릴 NFD를 DirectWrite·Uniscribe·GDI·GDI+에서 투명 조합합니다.",
      "feat.nfd.c2.t": "터미널(WT · conhost) NFD 캐럿·편집 보정",
      "feat.nfd.c2.d": "Windows Terminal의 PowerShell·Git Bash 및 <code>conhost</code>에서 NFD 입력·붙여넣기·편집 시 발생하는 캐럿 이탈과 자모 깨짐을 방지합니다.",
      "feat.nfd.c3.t": "클립보드 NFD 감지 &amp; 원클릭 변환",
      "feat.nfd.c3.d": "NFD 텍스트 복사 시 트레이 알림 클릭 한 번으로 NFC 변환(기본값)하거나 즉시 자동 변환할 수 있습니다. 탐색기 파일 복사(<code>CF_HDROP</code>)는 안전하게 제외합니다.",

      "feat.mac.badge": "OPT-IN · macOS 키 입력 지원",
      "feat.mac.title": "macOS 키 입력 지원 (특수문자 94종 · 서브워드 이동·삭제)",
      "feat.mac.sub": "Option(⌥) 특수문자 입력과 CamelCase·기호 단위 커서 이동/삭제를 제공합니다. 기본값은 꺼짐이며 비활성 또는 게임·안티치트 시 키보드 훅을 즉시 해제합니다.",
      "feat.mac.c1.t": "94종 Option(⌥) 특수문자 · 데드키 1타",
      "feat.mac.c1.d": "IME 무관 물리 키 위치로 94종(·∞·≠·€·™)을 입력합니다. 데드키 5종(`·e·u·i·n)은 1타로 출력되며 Google Docs 투명 PNG 붙여넣기(기본 꺼짐)도 선택 가능합니다.",
      "feat.mac.c2.t": "CamelCase · 기호 서브워드 이동·삭제",
      "feat.mac.c2.d": "트리거+←/→(+Shift) 및 Backspace/Delete로 <code>get|User|ID</code>·<code>XML|Http</code> 경계를 편집합니다. UIA 불가 시 폴백 또는 원본 입력을 선택합니다.",
      "feat.mac.c3.t": "트리거 키 · 호환성 탭 · 안티치트 해제",
      "feat.mac.c3.d": "CapsLock·Alt·자동(한국어 103/106키 왼쪽 Alt), 전용 호환성 탭(예외 토글·코멘트·내장 안티치트/게임 목록), 트레이 토글 및 <code>WH_KEYBOARD_LL</code> 자동 해제를 지원합니다.",

      "feat.winui.eyebrow": "WINDOWS 11 MODERN APPS (WINUI)",
      "feat.winui.title": "Windows 11 최신 앱(WinUI) 지원 범위",
      "feat.winui.sub": "앱 유형별 직접 적용 범위와 보안 보호 경계입니다.",
      "feat.winui.h0": "앱 종류",
      "feat.winui.h1": "예시",
      "feat.winui.h2": "적용 방식",
      "feat.winui.h3": "참고",
      "feat.winui.r1.k": "일반 WinUI 3 앱",
      "feat.winui.r1.a": "Windows App SDK 데스크톱·스토어 앱",
      "feat.winui.r1.b": "✓ FreeType 직접 적용",
      "feat.winui.r1.c": "내장 DWriteCore·DirectWrite FreeType + Direct2D 그레이스케일·컬러 이모지",
      "feat.winui.r2.k": "Windows 11 기본 앱",
      "feat.winui.r2.a": "탐색기 · 메모장 · Windows Terminal · 설정",
      "feat.winui.r2.b": "✓ FreeType 직접 적용",
      "feat.winui.r2.c": "설치 시 AppContainer 권한 자동 설정",
      "feat.winui.r3.k": "서명 잠금 · WebView2",
      "feat.winui.r3.a": "Microsoft Store · CIG/PPL 앱 · WebView2",
      "feat.winui.r3.b": "🛡 OS 공식 보정",
      "feat.winui.r3.c": "보안 유지, 감마·대비 보정(WebView2는 폰트 미러 포함)",
      "feat.winui.r4.k": "시스템 핵심 화면",
      "feat.winui.r4.a": "잠금 화면 · 작업 관리자 · DWM",
      "feat.winui.r4.b": "— 안정성 제외",
      "feat.winui.r4.c": "OS 안정성을 위해 기본 상태 유지",
      "feat.winui.t1.t": "이미 열린 앱은 1회 재시작",
      "feat.winui.t1.d": "시작 전 열려 있던 WinUI 앱은 글자 캐시가 남아 있을 수 있으므로 한 번 닫았다가 다시 여세요.",
      "feat.winui.t2.t": "샌드박스 권한 자동 처리",
      "feat.winui.t2.d": "설치기가 AppContainer 읽기·실행 권한을 자동 부여합니다.",
      "feat.winui.t3.t": "특수 텍스트 폴백 · 전 아키텍처",
      "feat.winui.t3.d": "세로쓰기·회전 텍스트는 기본 DirectWrite로 안전 처리되며 x64·x86·ARM64를 동일 지원합니다.",

      // Download Page
      "dl.hero.t": "관리자 설치 패키지 및 소스 빌드",
      "dl.hero.d": "아키텍처별 설치 패키지(경로 지정 · 조용한 설치 지원)를 받거나 소스에서 직접 빌드합니다.",
      "dl.sec.title": "아키텍처별 설치 패키지",
      "dl.loading": "GitHub Releases 확인 중...",
      "dl.rec": "일반 PC 권장",
      "dl.x64.d": "Intel/AMD 64비트 PC용 통합 설치 패키지(32비트 WoW64 헬퍼 포함).",
      "dl.arm64.d": "Snapdragon X·Surface 등 Windows on ARM용 네이티브 훅 패키지.",
      "dl.x86.d": "32비트 전용 테스트 및 레거시 환경용 단독 x86 패키지.",
      "dl.btn": "설치 패키지 다운로드",
      "dl.verify": "검증 · 변경 이력:",
      "dl.all": "GitHub Releases 전체 ↗",
      "dl.sac.notice": "<strong>Windows 11 스마트 앱 컨트롤(SAC):</strong> 미서명 빌드이므로 SAC가 <em>켜기</em>면 차단됩니다(<em>실행</em> 버튼 없음). <strong>Windows 보안 → 앱 및 브라우저 컨트롤 → 스마트 앱 컨트롤 설정</strong>에서 <em>끄기</em>가 필요합니다(구형 빌드는 안내 확인 · Defender/SmartScreen 유지). <a href=\"./faq.html#smart-app-control\">자세히 →</a>",
      "dl.cli.eyebrow": "INSTALLER &amp; SOURCE BUILD",
      "dl.cli.title": "설치 · 제거 및 소스 빌드",
      "dl.cli.sub": "Windows 10 (1809+)·11 지원. 경로 지정(/DIR), 조용한 설치(/S), 질문 생략 제거(/DELETE-SETTINGS·/KEEP-SETTINGS)를 제공합니다.",
      "dl.copy": "복사",
      "dl.copied": "복사됨 ✓",
      "dl.rec.eyebrow": "SAFETY &amp; INSTANT RECOVERY",
      "dl.rec.title": "0.001초 즉시 복귀",
      "dl.rec.1.t": "긴급 복구 단축키",
      "dl.rec.1.d": "<code>Ctrl + Alt + Shift + F12</code>로 모든 훅을 우회하고 ClearType/Avalon 백업을 복원합니다.",
      "dl.rec.2.t": "부팅 우회 &amp; 안전 모드",
      "dl.rec.2.d": "로그인 직후 <code>Left Ctrl + Left Shift</code>를 누르면 비활성 대기하며, 안전 모드에서는 자동 중단됩니다.",
      "dl.rec.3.t": "CLI · 앱 완전 제거",
      "dl.rec.3.d": "<code>saeot_cli uninstall</code> 또는 설정 [앱] 제거로 정리합니다. 언인스톨러 없이 지우려면 <a href=\"#manual-uninstall\">7단계 수동 제거</a>를 따르세요.",
      "dl.manual.eyebrow": "MANUAL UNINSTALL (NO UNINSTALLER)",
      "dl.manual.title": "언인스톨러 없이 수동 완전 제거 (설치 · 직접 빌드 공통)",
      "dl.manual.sub": "언인스톨러나 <code>saeot_cli</code> 없이 Windows 기본 도구만으로 작업 스케줄러·레지스트리를 복원하고 모든 폴더를 삭제합니다.",
      "dl.manual.safe": "<strong>OS 파일 무수정:</strong> <code>C:\\Windows\\Fonts</code>, <code>gdi32.dll</code>, <code>dwrite.dll</code>을 변경하지 않으며 커널 드라이버나 SCM 서비스도 없습니다.",
      "dl.manual.tbl.h0": "영역",
      "dl.manual.tbl.h1": "설치 패키지 (setup.exe)",
      "dl.manual.tbl.h2": "직접 빌드 (build.ps1) + 등록",
      "dl.manual.tbl.r1.k": "<strong>작업 스케줄러 &amp; Run</strong>",
      "dl.manual.tbl.r1.a": "<code>\\saeot\\SaeotService</code>·<code>SaeotTray</code> → <code>C:\\Program Files\\saeot\\</code>",
      "dl.manual.tbl.r1.b": "<code>\\saeot\\SaeotService</code>·<code>SaeotTray</code>(또는 <code>HKCU\\...\\Run</code>) → <code>&lt;소스&gt;\\dist\\</code>",
      "dl.manual.tbl.r2.k": "<strong>레지스트리 · 폰트 섀도우</strong>",
      "dl.manual.tbl.r2.a": "ClearType·<code>Avalon.Graphics</code>, <code>HKCU\\...\\Fonts</code>, <code>HKCU\\Software\\saeot</code>, <code>AppUserModelId</code>, <code>HKLM</code> 메타·<code>Path</code>·시작 메뉴",
      "dl.manual.tbl.r2.b": "ClearType·<code>Avalon.Graphics</code>, <code>HKCU\\...\\Fonts</code>, <code>HKCU\\Software\\saeot</code>, <code>AppUserModelId</code> <em>(<code>HKLM</code> 메타 없음)</em>",
      "dl.manual.tbl.r3.k": "<strong>삭제 대상 폴더</strong>",
      "dl.manual.tbl.r3.a": "<code>C:\\Program Files\\saeot</code>, <code>%ProgramData%\\saeot</code>, <code>%LOCALAPPDATA%\\saeot</code>, <code>%TEMP%\\saeot-*</code>",
      "dl.manual.tbl.r3.b": "<code>&lt;소스&gt;\\build</code>·<code>dist</code>(또는 <code>&lt;소스&gt;</code>), <code>%ProgramData%\\saeot</code>, <code>%LOCALAPPDATA%\\saeot</code>",
      "dl.manual.1.t": "실행 프로세스 종료",
      "dl.manual.1.d": "<code>Ctrl+Alt+Shift+F12</code> 입력 후 <strong>작업 관리자</strong>(세부 정보)에서 <code>saeot_svc.exe</code>, <code>saeot_tray.exe</code>, <code>saeot_helper32.exe</code>, <code>saeot_setup.exe</code>를 종료합니다<em>(구버전 <code>winfont_*</code> 포함)</em>.",
      "dl.manual.2.t": "작업 스케줄러 · 시작 프로그램 제거",
      "dl.manual.2.d": "<code>taskschd.msc</code>에서 <code>\\saeot</code>의 <code>SaeotService</code>·<code>SaeotTray</code>와 빈 폴더를 삭제합니다<em>(구버전 <code>WinFont</code> 포함)</em>. 표준 사용자 등록 시 <code>HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Run</code>의 값도 삭제하세요.",
      "dl.manual.3.t": "폰트 섀도우 · Saeot Symbols 정리",
      "dl.manual.3.d": "<code>HKCU\\SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Fonts</code>에서 <code>Saeot Symbols (TrueType)</code>와 <code>(saeot)</code>/<code>[saeot]</code>/<code>\\saeot\\</code> 항목만 삭제합니다<em>(구버전 <code>HKLM</code>·<code>FontLink</code> 포함)</em>. 완료 후 <strong>FontCache</strong> 서비스를 재시작하세요.",
      "dl.manual.4.t": "ClearType · Avalon.Graphics 원본 복원",
      "dl.manual.4.d": "<ul><li><strong>간편 방법:</strong> <code>Win + R</code> → <code>cttune</code> 마법사를 완료합니다.</li><li><strong>백업 복원:</strong> 7단계 전 <code>%LOCALAPPDATA%\\saeot\\native_registry_backup.ini</code>를 참고해 <code>HKCU\\Control Panel\\Desktop</code>(<code>Gamma=1000~2200</code>)과 <code>Avalon.Graphics\\DISPLAY*</code> 6개 값을 복원·정리합니다.</li></ul>",
      "dl.manual.5.t": "Firefox / Gecko 프로필 정리 (사용 시)",
      "dl.manual.5.d": "프로필 폴더의 <code>chrome\\userContent.css</code>·<code>user.js</code>에서 <code>SAEOT-SYMBOLS-BEGIN</code>~<code>END</code> 마커 구간만 삭제합니다. 파일이 비면 삭제하세요.",
      "dl.manual.6.t": "레지스트리 · PATH · 바로가기 삭제",
      "dl.manual.6.d": "<code>HKCU\\Software\\saeot</code>, <code>AppUserModelId\\saeot.Desktop</code> 및 설치 키(<code>HKLM\\SOFTWARE\\saeot</code>, <code>Uninstall\\saeot</code>, <code>App Paths\\saeot_cli.exe</code>, 셸 아이콘 <code>29</code>/<code>77</code>)를 삭제합니다. <code>Path</code>에서 설치/<code>dist</code> 경로를 빼고 시작 메뉴 <code>새옷 (Saeot).lnk</code>를 삭제합니다.",
      "dl.manual.7.t": "폴더 삭제 및 재부팅",
      "dl.manual.7.d": "<p>아래 폴더를 삭제하고 <strong>재부팅</strong>합니다. <code>saeot_hook*.dll</code>이 잠겨 있으면 1~6단계 후 먼저 재부팅하세요.</p><ul><li><strong>공통:</strong> <code>C:\\ProgramData\\saeot</code>, <code>%LOCALAPPDATA%\\saeot</code>, <code>%TEMP%\\saeot-*</code></li><li><strong>설치 패키지:</strong> <code>C:\\Program Files\\saeot</code> <em>(또는 <code>/DIR</code>)</em></li><li><strong>직접 빌드:</strong> <code>&lt;소스&gt;\\build</code>, <code>dist</code>, <code>src\\ui\\packages|obj|bin</code> (또는 <code>&lt;소스&gt;</code> 전체)</li></ul>",
      "dl.manual.ps.summary": "(선택) 관리자 PowerShell 1~7단계 일괄 스크립트 보기",
      "dl.manual.ps.note": "<strong>관리자 PowerShell</strong>에서 상단 3개 변수(<code>$InstallDir</code>, <code>$SourceDir</code>, <code>$DeleteWholeSourceRepo</code>)만 환경에 맞게 수정해 실행하세요.",
      "dl.manual.ps.head": "PowerShell (관리자) — 수동 완전 제거 스크립트",
      "dl.star.eyebrow": "COMMUNITY",
      "dl.star.title": "GitHub Star History",
      "dl.star.sub": "MIT 라이선스 오픈소스 프로젝트입니다.",

      // Diagnostics Page
      "diag.hero.t": "호환성 진단 및 보호 체계",
      "diag.hero.d": "필수 OS·보안 프로세스를 제외하고 구조화 진단 로그와 실시간 알림으로 안정성을 확보합니다.",
      "diag.split.eyebrow": "DUAL-FILE JSONL LOGGING",
      "diag.split.title": "추적 로그와 오류 로그 분리",
      "diag.split.sub": "일반 이력과 실제 오류를 별도 파일로 분리해 원인을 빠르게 파악합니다.",
      "diag.f1.b": "전체 추적 로그 (선택 · 기본 꺼짐)",
      "diag.f1.t": "주입 · 렌더링 전체 이력",
      "diag.f1.d": "기본 비활성화이며 설정에서 켠 경우에만 서비스·주입·로드 이력을 JSONL로 기록합니다.",
      "diag.f2.b": "오류 전용 로그 (기본 켜짐)",
      "diag.f2.t": "WARN · ERROR · FAULT 전용",
      "diag.f2.d": "문제 발생 시에만 기록하고 프로세스별 1회 중복 억제 알림·트레이 붉은 `!` 배지·설정 창 빠른 조치(원클릭 예외 추가)로 안내합니다.",
      "diag.ex.eyebrow": "PLAIN-LANGUAGE ERROR INSPECTOR",
      "diag.ex.title": "OS 오류 코드 쉬운 해설",
      "diag.ex.sub": "설정 창 <strong>진단 · 로그</strong>(로그 · 새옷 전용 성능 모니터 · EBDT 미러 캐시)가 Win32·HRESULT·SEH 코드를 원인과 원클릭 조치로 풀이합니다.",
      "diag.ex.1.t": "SEH 0xC0000005 (ACCESS_VIOLATION)",
      "diag.ex.1.d": "SEH 서킷 브레이커가 앱 종료를 차단하고 해당 프로세스만 Windows 기본 폰트로 전환합니다.",
      "diag.ex.2.t": "HRESULT 0x88985004 (DWRITE_E_FILEACCESS)",
      "diag.ex.2.d": "AppContainer/LPAC 폰트 접근 제한 원인과 ACL·미러 복구 조치를 안내합니다.",
      "diag.ex.3.t": "Win32 5 (ACCESS_DENIED)",
      "diag.ex.3.d": "고권한 앱, PPL·안티치트 보호 프로세스, 종료 중인 프로세스 여부를 구분해 설명합니다.",
      "diag.sb.eyebrow": "KERNEL SANDBOX &amp; PRIVACY",
      "diag.sb.title": "커널 샌드박스 존중 및 로컬 보호",
      "diag.sb.1.t": "CIG · ACG · Win32kLockdown · PPL · 안티치트 감지",
      "diag.sb.1.d": "MicrosoftSignedOnly, ProhibitDynamicCode(ACG), DisallowWin32kSystemCalls, PPL, ObRegisterCallbacks 보호 프로세스는 건너뜁니다.",
      "diag.sb.2.t": "외부 전송 없음 (100% 로컬)",
      "diag.sb.2.d": "로그는 로컬에만 저장되며 설정 <strong>진단 · 로그 → 로그</strong>에서 언제든 초기화할 수 있습니다.",
      "diag.sb.3.t": "GetLastError() 무결성 보존",
      "diag.sb.3.d": "LastErrorGuard로 OS·UWP 앱의 에러 코드 폴백 분기를 보존합니다.",

      // Terms Page
      "terms.hero.t": "사용자 약관 (정식 · 베타)",
      "terms.hero.d": "설치기, 설정 창, 트레이 메뉴, <code>saeot_cli terms</code>에서 동일 약관을 확인할 수 있습니다.",
      "terms.p2": "진단 로그 100% 로컬",
      "terms.p3": "사용 시 암묵적 동의",
      "terms.rel.eyebrow": "RELEASE VERSION (STABLE CHANNEL)",
      "terms.rel.title": "정식 버전 (Release) 약관",
      "terms.rel.sub": "<code>master</code> 브랜치 정식 릴리스에 적용됩니다.",
      "terms.rel.1.t": "비파괴 동작 방식",
      "terms.rel.1.b": "<strong>정식 버전(Release)</strong>은 FreeType 기반 그레이스케일 폰트 렌더링과 풀컬러 이모지를 제공합니다. <code>C:\\Windows\\Fonts</code> 등 OS 파일은 수정하지 않으며, 런타임 API 훅과 비파괴 미러 캐시(<code>%ProgramData%\\saeot\\ebdt_cache</code>)로 동작합니다.",
      "terms.rel.2.t": "호환성 범위",
      "terms.rel.2.b": "필수 OS·보안·안티치트 프로세스를 제외한 일반 앱에서 동작합니다. OS 업데이트, GPU 드라이버, 특수 렌더러에서 이상이 생기면 제외 목록에 추가할 수 있습니다.",
      "terms.rel.3.t": "로컬 진단 로깅",
      "terms.rel.3.b": "오류 발생 시 <code>%ProgramData%\\saeot\\logs\\saeot_errors.jsonl</code>(제한 시 <code>%LOCALAPPDATA%\\saeot\\logs\\</code>)에 기술 정보를 로컬 저장합니다. 전체 추적 로그(<code>saeot_diag.jsonl</code>)는 기본 꺼짐이며, 외부 전송은 없고 <code>saeot_cli logs clear</code>로 초기화할 수 있습니다.",
      "terms.rel.4.t": "즉시 복구 및 면책",
      "terms.rel.4.b": "<code>Ctrl+Alt+Shift+F12</code>, <code>saeot_cli stop/uninstall</code>, Windows 앱 제거, 안전 모드로 즉시 복귀합니다. MIT 라이선스로 있는 그대로(AS-IS) 제공되며 사용 중 발생한 오동작·데이터 손실에 책임지지 않습니다.",
      "terms.rel.5.t": "채널 및 암묵적 동의",
      "terms.rel.5.b": "기본 채널은 <code>release</code>이며 설정·CLI에서 <code>beta</code>로 전환할 수 있습니다. 설치·실행·사용 시 위 약관에 <strong>암묵적 동의</strong>한 것으로 간주됩니다. 동의하지 않으면 <code>saeot_cli uninstall</code>로 제거하세요.",
      "terms.beta.eyebrow": "BETA VERSION (PRE-RELEASE CHANNEL)",
      "terms.beta.title": "베타 버전 (Beta) 약관",
      "terms.beta.sub": "<code>develop</code> 사전 배포 빌드에 적용됩니다.",
      "terms.beta.1.t": "사전 배포 성격",
      "terms.beta.1.b": "<strong>베타(develop)</strong>는 차기 기능을 먼저 시험하는 빌드입니다. 기능·설정·동작이 예고 없이 변경될 수 있습니다.",
      "terms.beta.2.t": "안정성 위험 고지",
      "terms.beta.2.b": "정식 버전보다 크래시·UI 어긋남·렌더링 이상 빈도가 높을 수 있습니다. 업무 환경에는 <strong><code>release</code> 채널</strong>을 권장합니다.",
      "terms.beta.3.t": "로컬 오류 로깅",
      "terms.beta.3.b": "오류는 <code>%ProgramData%\\saeot\\logs\\saeot_errors.jsonl</code>에 로컬 저장됩니다. 자동 전송은 없으며 이슈 제보 시 직접 첨부할 수 있습니다.",
      "terms.beta.4.t": "복구 및 면책",
      "terms.beta.4.b": "<code>Ctrl+Alt+Shift+F12</code>, <code>saeot_cli stop</code>, 정식 버전 재설치, 안전 모드로 즉시 복귀합니다. AS-IS 제공이며 테스트 중 발생한 손실에 책임지지 않습니다.",
      "terms.beta.5.t": "베타 암묵적 동의",
      "terms.beta.5.b": "베타 설치·실행 또는 <code>beta</code> 채널 전환 시 위 약관에 <strong>암묵적 동의</strong>한 것으로 간주됩니다. 동의하지 않으면 정식 버전으로 전환하거나 <code>saeot_cli uninstall</code>로 제거하세요.",
      "terms.lic.eyebrow": "OPEN SOURCE LICENSES",
      "terms.lic.title": "라이선스 및 서드파티 고지",
      "terms.lic.1": "<strong>새옷(saeot) &amp; ARM64 인라인 훅:</strong> Copyright © 2026-2027 sky923 · MIT License",
      "terms.lic.2": "<strong>FreeType 2.13.3:</strong> The FreeType Project License (FTL) — Portions © 2024 The FreeType Project",
      "terms.lic.3": "<strong>MinHook v1.3.4 &amp; HDE 32/64:</strong> BSD 2-Clause License",

      // FAQ Page
      "faq.p1": "보안 · 안티치트 · 브라우저 · 복구",
      "faq.hero.t": "자주 묻는 질문 (FAQ)",
      "faq.hero.d": "보안 경고, 안티치트, 브라우저·WinUI 호환성, HiDPI, 복구 관련 핵심 질문입니다.",
      "faq.cat1.eyebrow": "SECURITY &amp; TRUST",
      "faq.cat1.title": "보안 · 신뢰 · 백신 · 안티치트",
      "faq.q1.q": "Windows SmartScreen이나 백신에서 경고가 뜨는 이유는?",
      "faq.q1.a": "유료 EV 코드 서명이 없는 미서명 빌드이며, GUI 앱의 폰트 API를 후킹(<code>CreateRemoteThread</code>/<code>QueueUserAPC</code>)하므로 휴리스틱 오탐이 날 수 있습니다. 모든 릴리스는 GitHub Actions 공개 빌드이며 <code>SHA256SUMS.txt</code>를 제공합니다. <code>.\\scripts\\build.ps1</code>로 직접 빌드할 수도 있습니다.",
      "faq.q1b.q": "Windows 11 스마트 앱 컨트롤(SAC)이 차단할 때는?",
      "faq.q1b.a": "<p><strong>스마트 앱 컨트롤(SAC)</strong>은 <em>실행</em> 버튼이나 예외 목록 없이 미서명 앱을 차단합니다.</p><ul><li><strong>해결:</strong> <strong>Windows 보안 → 앱 및 브라우저 컨트롤 → 스마트 앱 컨트롤 설정</strong>에서 <strong>끄기</strong>로 전환하세요(Defender·SmartScreen 유지).</li><li><strong>주의:</strong> 구형 Windows 11 빌드에서는 끄기 후 초기화 없이 재활성화가 불가하니 화면 안내를 먼저 확인하세요.</li></ul>",
      "faq.q2.q": "설치 시 관리자 권한(UAC)이 필요한 이유는?",
      "faq.q2.a": "<code>C:\\Program Files\\saeot</code> 설치, WinUI 3/UWP용 <code>ALL APPLICATION PACKAGES</code> 권한 부여, 관리자 앱 적용, 자동 시작 등록에만 쓰입니다. <strong><code>C:\\Windows\\Fonts</code>·<code>gdi32.dll</code>·<code>dwrite.dll</code> 등 OS 파일은 수정하지 않습니다.</strong>",
      "faq.q3.q": "안티치트(Vanguard·EAC·BattlEye·FACEIT) 게임과 써도 안전한가요?",
      "faq.q3.a": "30종 이상의 OS·PPL·보안·안티치트 프로세스를 제외하고 <code>ObRegisterCallbacks</code> 보호를 존중합니다. 다만 커널 안티치트는 인젝터에 민감하므로 <strong>경쟁 게임 전 <code>Ctrl+Alt+Shift+F12</code> 또는 트레이 → 새옷 완전히 끄기를 권장</strong>합니다.",
      "faq.q4.q": "텔레메트리나 외부 전송이 있나요?",
      "faq.q4.a": "<strong>없습니다.</strong> 로그는 로컬(<code>%ProgramData%\\saeot\\logs\\saeot_errors.jsonl</code>, <code>saeot_diag.jsonl</code> 기본 꺼짐)에만 저장됩니다. 네트워크 통신은 업데이트 확인 시 <code>api.github.com/repos/sky923/saeot/releases</code> 조회·SHA-256 검증뿐이며 훅 DLL에는 네트워크 임포트가 없습니다.",
      "faq.cat2.eyebrow": "RENDERING &amp; COMPATIBILITY",
      "faq.cat2.title": "렌더링 · 브라우저 · 해상도 · 호환성",
      "faq.q5.q": "MacType과 어떤 점이 다른가요?",
      "faq.q5.a": "<strong>GDI · DirectWrite · Direct2D · Uniscribe · GDI+ · WinUI 3 · 가시 <code>conhost.exe</code></strong>를 통합 지원합니다. Chrome/Edge CIG 샌드박스를 유지한 채 <code>Avalon.Graphics</code>와 무힌팅/EBDT 미러로 보정하며, 풀컬러 이모지, 0px 타이틀바, 8K HiDPI, <code>Raster Fonts</code> 하이브리드, 무의존 <code>/MT</code> 빌드(<code>x64</code>/<code>x86</code>/<code>ARM64</code>)를 제공합니다.",
      "faq.q6.q": "Chrome / Edge와 Firefox의 적용 방식이 다른 이유는?",
      "faq.q6.a": "Chrome·Edge 렌더러는 커널 <strong>CIG(<code>MicrosoftSignedOnly</code>)</strong>로 미서명 DLL을 차단합니다. 새옷은 보안을 유지한 채 비-CIG 메인 프로세스의 <strong>네이티브 UI(탭·주소창·메뉴)</strong>에만 FreeType을 직접 적용하고, CIG 렌더러로 그려지는 <strong>웹 본문·WebUI(설정·DevTools)·WebView2</strong>는 <code>Avalon.Graphics</code>와 <code>unhint_cache</code>·<code>ebdt_cache</code> 미러로 보정합니다. 웹 본문 직접 FreeType에는 <strong>Mozilla Firefox</strong>를 권장합니다.",
      "faq.q6b.q": "탐색기·메모장·설정·스토어 등 Windows 11 최신 앱(WinUI)도 지원하나요?",
      "faq.q6b.a": "네. 비-CIG 탐색기·메모장·Windows Terminal·설정·일반 WinUI 3 앱에 DirectWrite(<code>dwrite</code>/<code>DWriteCore</code>) FreeType과 Direct2D 그레이스케일·컬러 이모지가 적용됩니다(AppContainer 권한 자동 설정). Microsoft Store 같은 서명 잠금 앱과 WebView2는 OS 보정만 적용하고 잠금 화면·작업 관리자는 제외합니다. 이미 열려 있던 앱은 <strong>1회 재시작</strong>하세요(<a href=\"./features.html#winui-guide\">지원 표 보기</a>).",
      "faq.q7.q": "지원 해상도와 DPI 배율은?",
      "faq.q7.a": "<code>720p</code>~<strong>8K·슈퍼울트라와이드</strong>(<code>16384×2048</code> GDI, <code>16384×384</code> 타이틀바) 및 <code>100%~400%</code>(상한 <code>600%</code>) DPI를 지원합니다. 11종 창 스타일 타이틀바 0px 정렬과 소형 화면 자동 축소를 제공합니다.",
      "faq.q8.q": "conhost.exe의 Raster Fonts(Terminal)에서도 한글·이모지가 나오나요?",
      "faq.q8.a": "네. 7-bit ASCII는 원본 <code>Terminal</code> 비트맵을 유지하고, 한글·CJK·박스 드로잉·컬러 이모지만 FreeType 폴백으로 콘솔 셀에 맞춰 합성합니다.",
      "faq.q9.q": "Windows 11 ARM64에서도 동작하나요?",
      "faq.q9.a": "ARM64 인라인 훅을 포함해 CI에서 자동 빌드·배포되지만, <strong>실기기 검증은 진행 중</strong>입니다. 테스트 피드백을 환영합니다.",
      "faq.q9b.q": "NFD → NFC 투명 렌더링과 클립보드 감지는 어떻게 동작하나요?",
      "faq.q9b.a": "한글 자모·일본어 탁점·베트남어·유럽어 NFD 문자열을 원본 파일명이나 문서 수정 없이 DirectWrite·Uniscribe·GDI·GDI+ 및 터미널(Windows Terminal PowerShell·Git Bash, <code>conhost</code>)에서 자연스럽게 NFC로 렌더링합니다(기본 켜짐, 설정 <strong>폰트 렌더링</strong> 탭에서 변경 가능). 또한 NFD 텍스트 복사 시 클릭 한 번으로 NFC 변환하는 클립보드 알림(기본 켜짐·파일 복사 <code>CF_HDROP</code> 제외)과 실시간 NFC↔NFD 쌍방 편집 테스트를 제공합니다.",
      "faq.cat3.eyebrow": "PERFORMANCE &amp; RECOVERY",
      "faq.cat3.title": "성능 · 문제 해결 · 완전 복구",
      "faq.q10.q": "CPU와 메모리 사용량은?",
      "faq.q10.a": "유휴 CPU <strong>0.1% 미만</strong>(<code>SetWinEventHook</code> + 500ms 스윕), 서비스·트레이 수 MB입니다. 설정 <strong>진단 · 로그 → 성능</strong>에서 새옷 전용 실시간 CPU·GPU·메모리·I/O 그래프와 <code>saeot 프로세스</code>를 확인할 수 있습니다.",
      "faq.q11.q": "특정 앱에서 글자가 깨지거나 오류가 나면?",
      "faq.q11.a": "설정 <strong>진단 · 로그 → 로그</strong>에서 오류 해설과 원클릭 예외 추가(빠른 조치)를 확인하거나, <strong>폰트 렌더링 → 호환성</strong>에서 직접 추가하세요(<code>saeot.ini</code> <code>[ExcludeProcesses]</code> 저장). 미확인 오류는 트레이 아이콘 위 붉은 <code>!</code>로 표시되며, 훅 예외 시 <strong>SEH 서킷 브레이커</strong>가 순정 폰트로 전환합니다.",
      "faq.q12.q": "즉시 끄거나 완전히 제거하려면?",
      "faq.q12.a": "<p><strong><code>Ctrl + Alt + Shift + F12</code></strong>로 0.001초 복귀합니다(Windows 10 1809+ · 11 지원).</p><ul><li><strong>제거:</strong> Windows 설정 → 앱 → 새옷 제거(<code>saeot_setup.exe /UNINSTALL</code>) 또는 <code>saeot_cli uninstall</code></li><li><strong>설정 선택:</strong> 대화형에서 <code>.ini</code> 삭제 여부 선택, <code>/DELETE-SETTINGS</code>·<code>/KEEP-SETTINGS</code>로 질문 생략</li></ul>",
      "faq.q14.q": "실험적 'macOS 키 입력 지원'은 게임·안티치트에서 안전한가요?",
      "faq.q14.a": "<p><strong>특수문자 94종</strong>과 <strong>서브워드 이동·삭제</strong> 모두 기본 <strong>꺼짐</strong>입니다.</p><ul><li><strong>특수문자:</strong> IME 무관 스캔코드 기반, 데드키 5종 1타 출력, 비활성 항목 원본 전달.</li><li><strong>안티치트 보호:</strong> 비활성 또는 게임·안티치트 실행 시 <code>WH_KEYBOARD_LL</code>을 즉시 해제하며 예외 앱도 지정 가능합니다.</li></ul>",
      "faq.q13.q": "언인스톨러 없이 수동으로 완전 제거하려면?",
      "faq.q13.a": "<p>OS 파일 수정, 커널 드라이버, SCM 서비스가 없습니다. 7단계로 제거합니다.</p><ol><li><code>Ctrl+Alt+Shift+F12</code> 후 <code>saeot_svc</code>·<code>saeot_tray</code>·<code>saeot_helper32</code> 종료</li><li>작업 스케줄러(<code>\\saeot</code>) 및 <code>HKCU\\...\\Run</code> 삭제</li><li><code>HKCU\\...\\Fonts</code>의 <code>Saeot Symbols</code>·<code>(saeot)</code> 정리 후 <code>FontCache</code> 재시작</li><li><code>cttune</code> 실행 또는 <code>native_registry_backup.ini</code> 기준 ClearType·<code>Avalon.Graphics</code> 복원</li><li>Firefox 프로필 <code>SAEOT-SYMBOLS-BEGIN</code>~<code>END</code> 삭제</li><li><code>HKCU\\Software\\saeot</code>, <code>AppUserModelId</code>, <code>HKLM</code> 설치 키, <code>Path</code>, 바로가기 삭제</li><li>설치·데이터·빌드 폴더 삭제 후 재부팅</li></ol><p>스크립트 및 상세 절차: <a href=\"./download.html#manual-uninstall\">수동 제거 가이드</a></p>",
      "faq.link.md": "GitHub FAQ.md ↗",
      "faq.link.sec": "SECURITY.md ↗",
      "faq.link.issues": "이슈 제보 ↗"
    },
    en: {
      // Shared Nav & Footer
      "nav.home": "Home",
      "nav.features": "Features",
      "nav.download": "Download",
      "nav.diagnostics": "Diagnostics",
      "nav.faq": "FAQ",
      "nav.terms": "Terms",
      "footer.copy": "© 2026-2027 sky923 · saeot · MIT License · Portions © 2024 The FreeType Project",

      // Home
      "home.title": "Fringe-Free Grayscale Typography,<br /><span class=\"hero-accent\">Color Emoji &amp; Font Substitution</span>",
      "home.sub": "<strong>saeot</strong> replaces ClearType RGB fringing with FreeType 2.13.3 unhinted grayscale rendering, optical stem darkening, full-color emoji, and non-destructive NFD→NFC display. Works across Explorer, browsers, IDEs, <code>conhost.exe</code>, and legacy titlebars without altering OS files.",
      "home.cta.dl": "Download Latest",
      "home.cta.feat": "Features &amp; UI",
      "home.cta.terms": "User Terms",
      "home.notice": "<strong>Release &amp; Beta Channels:</strong> <code>master</code> ships stable Release builds; <code>develop</code> ships pre-release Beta builds. Errors log locally to <code>saeot_errors.jsonl</code> (<code>saeot_diag.jsonl</code> OFF by default). Using saeot implies acceptance of the <a href=\"./terms.html\">User Terms</a>.",
      "home.m1": "Idle CPU",
      "home.m2": "Hotkey Rollback",
      "home.m3.num": "Zero",
      "home.m3": "External DLLs or OS Edits",
      "home.m4": "Windows 10 &amp; 11 Native",

      "home.proof.eyebrow": "REAL 1:1 PIXEL PROOF",
      "home.proof.title": "Real Windows 11 1:1 Pixel Captures",
      "home.proof.sub": "Click any image to zoom to 1:1 native pixels.",
      "home.proof.c1.b": "Desktop &amp; App Text",
      "home.proof.c1.t": "Pure Grayscale + Color Emoji vs ClearType",
      "home.proof.c1.d": "Compare zero-fringe uniform stroke weight and full-color emoji rendering.",
      "home.proof.c1.cap": "Top: saeot Pure Grayscale (zero RGB fringe, color emoji) / Bottom: Windows ClearType",
      "home.proof.c2.b": "Classic Console (conhost.exe)",
      "home.proof.c2.t": "Variable Fonts &amp; Color Emoji in cmd / pwsh",
      "home.proof.c2.d": "Targets visible consoles only with variable weights and cell-fitted ZWJ, skin-tone, and keycap emoji (headless ConPTY skipped).",
      "home.proof.c2.cap": "Left: Windows conhost.exe / Right: saeot (variable Cascadia Mono + full-color emoji)",
      "home.proof.c3.b": "Native WinUI 3 Settings",
      "home.proof.c3.t": "Light/Dark Theme &amp; Live FreeType Preview",
      "home.proof.c3.d": "Control instant titlebar toggle, dual Light/Dark previews (incl. cross-OS symbols), unified Diagnostics &amp; Performance monitor, and General auto-check updates in one window.",
      "home.proof.c3.cap": "WinUI 3 Settings — Live FreeType preview, Rendering/Compatibility tabs &amp; auto Light/Dark theme",
      "home.proof.c4.b": "System-Wide Font Substitution",
      "home.proof.c4.t": "3-Tier Priority Tabs, `*` Replacement Badges &amp; Loop Guard",
      "home.proof.c4.d": "Control Font Group Rules › Windows UI (with font sizes) › Common Styles independently, with `*` active badges, missing-region fallbacks, and cycle blocking.",
      "home.proof.c4.cap": "WinUI 3 Font Substitution — connected 3 tabs, `*` replacement badges, missing-region fallbacks &amp; green/red indicators",
      "home.proof.c5.b": "macOS Keyboard Input",
      "home.proof.c5.t": "94 Option (⌥) Special Character Shortcuts (1-Tap Dead Keys)",
      "home.proof.c5.d": "Type 94 symbols (, ⌘, ∞, €) by physical scan code regardless of IME, with 5 1-tap dead keys, per-item toggles, and keyboard auto-detect.",
      "home.proof.c5.cap": "WinUI 3 macOS Keyboard Input — 94 ⌥/⌥+⇧ toggles, combining accents &amp; excluded apps",
      "home.proof.c6.b": "Subword Nav &amp; Delete",
      "home.proof.c6.t": "CamelCase &amp; Symbol Move/Delete + Anti-Cheat Guard",
      "home.proof.c6.d": "Move/select via Trigger+←/→ (+Shift) and erase via Trigger+Backspace/Delete (default OFF). Auto-unhooks WH_KEYBOARD_LL during games/anti-cheat.",
      "home.proof.c6.cap": "WinUI 3 Subword Nav &amp; Delete — ←/→/BS/Del, UIA fallback, test box &amp; anti-cheat unhook",
      "home.nfd.b": "NEW IN v2.15 · TRANSPARENT NFD → NFC",
      "home.nfd.t": "Display Decomposed NFD Text as NFC Without Mutating Data",
      "home.nfd.d": "Transparently renders decomposed Hangul Jamo, Japanese Kana dakuten/handakuten, Vietnamese, and European NFD text as composed NFC across DirectWrite, Uniscribe, GDI, GDI+, and terminals (Windows Terminal PowerShell/Git Bash, conhost) without altering filenames or buffers, alongside a live NFC↔NFD editor and one-click clipboard conversion (ignoring file copies).",
      "home.nfd.cta": "Explore NFD → NFC →",
      "home.nfd.cap": "WinUI 3 Font Rendering Tab — Transparent NFD → NFC · live bidirectional NFC↔NFD test &amp; clipboard NFD detection",

      "home.hub.eyebrow": "EXPLORE SAEOT",
      "home.hub.title": "Explore by Topic",
      "home.hub.sub": "Features, installation, diagnostics, and terms organized into focused pages.",
      "home.hub.1.t": "Features, Settings UI &amp; Matrix",
      "home.hub.1.d": "WinUI 3 Settings, pixel/EBDT options, legacy tool comparison, and browser/WinUI coverage.",
      "home.hub.2.t": "Downloads, CLI &amp; Source Build",
      "home.hub.2.d": "x64/ARM64/x86 installers, silent /S install, CLI, source build, and 7-step manual uninstall.",
      "home.hub.3.t": "Compatibility &amp; Diagnostics",
      "home.hub.3.d": "Split JSONL logs, plain-language error inspector, and kernel sandbox/anti-cheat guards.",
      "home.hub.4.t": "Release &amp; Beta User Terms",
      "home.hub.4.d": "Release and Beta terms, local-only log notice, instant recovery, and open-source licenses.",

      "home.cta2.t": "Start Without Modifying OS Files",
      "home.cta2.d": "Press Ctrl+Alt+Shift+F12 anytime to restore native ClearType in 0.001s.",
      "home.cta2.b1": "Get Latest Package",
      "home.cta2.b2": "View Diagnostics",

      // Features Page
      "feat.hero.t": "Core Features &amp; Live Settings",
      "feat.hero.d": "Adjust presets, pixel modes, Font Substitution, EBDT mirrors, and diagnostics alongside live Light/Dark previews.",
      "feat.ui.eyebrow": "LIVE SETTINGS WINDOW · WINUI 3",
      "feat.ui.title": "WinUI 3 Live Settings Window",
      "feat.ui.sub": "Follows Windows system theme color and Light/Dark mode with layered scroll depth, unifying rendering, Font Substitution, shell icons, diagnostics, and updates.",
      "feat.ui.viewRendering": "Rendering &amp; Preview",
      "feat.ui.viewNfd": "NFD → NFC",
      "feat.ui.viewFontSub": "Font Substitution",
      "feat.ui.viewMacChars": "macOS Shortcuts (Exp)",
      "feat.ui.viewMacSubword": "macOS Subword (Exp)",
      "feat.ui.ko": "Korean UI",
      "feat.ui.en": "English UI",
      "feat.ui.zoom": "🔍 Click image for 1:1 pixels (syncs with site theme)",
      "feat.ui.capKo": "Korean UI · Rendering &amp; Preview — titlebar toggle, dual Light/Dark FreeType preview &amp; presets",
      "feat.ui.capEn": "English UI · Rendering &amp; Preview — instant language switching and live FreeType preview",
      "feat.ui.capNfdKo": "Korean UI · Transparent NFD → NFC — live bidirectional NFC↔NFD editor &amp; clipboard NFD detection",
      "feat.ui.capNfdEn": "English UI · Transparent NFD → NFC — live bidirectional NFC↔NFD editor &amp; clipboard NFD detection",
      "feat.ui.capFontSubKo": "Korean UI · Font Substitution — connected 3 tabs, missing-region fallbacks, in-app copy/paste &amp; loop guard",
      "feat.ui.capFontSubEn": "English UI · Font Substitution — connected 3 tabs, missing-region pickers &amp; green/red status",
      "feat.ui.capMacCharsKo": "Korean UI · macOS Shortcuts (Exp) — 94 ⌥/⌥+⇧ toggles, 1-tap dead keys &amp; excluded apps",
      "feat.ui.capMacCharsEn": "English UI · macOS Shortcuts (Exp) — 94 ⌥/⌥+⇧ toggles, 1-tap dead keys &amp; excluded apps",
      "feat.ui.capMacSubwordKo": "Korean UI · Subword Nav &amp; Delete (Exp) — CamelCase/symbol stops, UIA fallback &amp; anti-cheat unhook",
      "feat.ui.capMacSubwordEn": "English UI · Subword Nav &amp; Delete (Exp) — CamelCase/symbol stops, UIA fallback &amp; anti-cheat unhook",
      "feat.c1.t": "Titlebar Toggle &amp; Status Banner",
      "feat.c1.d": "Toggle saeot from the titlebar switch and view pixel mode, privileges, install status, and hooked app count.",
      "feat.c2.t": "Dual Light &amp; Dark Live Preview",
      "feat.c2.d": "Compare Hangul, Latin, code, color emoji, and cross-OS symbols ( ⌘ ⌥ ⌃ ⇧, Nintendo, Tux) on both backgrounds.",
      "feat.c3.t": "System Font Substitution &amp; Status",
      "feat.c3.d": "Replace fonts and UI sizes across 3 priority tiers with zero OS edits. Installed fonts show green; missing/blocked show red.",
      "feat.c4.t": "Diagnostics, Performance &amp; Auto-Check Updates",
      "feat.c4.d": "Unified 3-tab Diagnostics &amp; Logs (Logs, saeot-only Performance Monitor, EBDT), General auto-check updates, and Ctrl+Alt+Shift+F12 rollback.",

      "feat.icon.eyebrow": "WINDOWS 11 ICON FAMILY",
      "feat.icon.title": "App &amp; Tray Icon Design",
      "feat.icon.sub": "The app icon splits ClearType (left) and crisp vector (right); the tray icon reflects Active (crisp), Error (red '!' on crisp active icon), Paused (RGB fringe), and Stopped (amber '!').",
      "feat.icon.cap": "Left: App icon (16–256px) / Right: 3-state tray icon (Active · Paused · Stopped)",

      "feat.core.eyebrow": "CORE CAPABILITIES",
      "feat.core.title": "Six Core Capabilities",
      "feat.1.t": "Pixel Modes &amp; EBDT Bypass",
      "feat.1.d": "Grayscale, LCD RGB/BGR, 1-bit Aliased, hinting/subpixel phases, and EBDT-free font mirrors.",
      "feat.2.t": "Color Emoji &amp; Cross-OS Symbols",
      "feat.2.d": "COLRv1/sbix/CBDT emoji in consoles/titlebars plus Apple (·⌘⌥⌃⇧), Nintendo, and Linux symbols while active.",
      "feat.3.t": "Multi-Monitor &amp; Per-Monitor DPI v2",
      "feat.3.d": "Maintains 0px titlebar alignment and consistent stroke weight across 100%–600% mixed-DPI setups.",
      "feat.4.t": "Zero-Copy &amp; Event-Driven",
      "feat.4.d": "File mapping cuts private RAM by 90%+; SetWinEventHook keeps idle CPU at 0.00%.",
      "feat.5.t": "Zero External DLLs · ARM64 Native",
      "feat.5.d": "Static /MT builds across x64, x86 (MinHook), and native ARM64 inline trampolines.",
      "feat.6.t": "5 Built-in Languages &amp; .lang Packs",
      "feat.6.d": "Includes KO, EN, JA, ZH-CN, and ZH-TW; drop UTF-8 <code>.lang</code> files in <code>lang/</code> to extend without rebuilding.",

      "feat.cmp.eyebrow": "COMPARISON",
      "feat.cmp.title": "ClearType vs Legacy Tools vs saeot",
      "feat.cmp.h0": "Feature",
      "feat.cmp.h1": "Windows ClearType",
      "feat.cmp.h2": "Legacy Tools",
      "feat.cmp.h3": "saeot",
      "feat.cmp.r1.k": "OLED &amp; HiDPI Color Fringing",
      "feat.cmp.r1.a": "RGB subpixel fringing",
      "feat.cmp.r1.b": "Legacy LCD subpixel focus",
      "feat.cmp.r1.c": "✓ Pure Grayscale + optional LCD",
      "feat.cmp.r2.k": "WinUI 3 · DirectWrite · Console",
      "feat.cmp.r2.a": "ClearType (mono console emoji)",
      "feat.cmp.r2.b": "GDI-centric; limited modern support",
      "feat.cmp.r2.c": "✓ Unified GDI·DirectWrite·D2D·GDI+·conhost·Titlebar",
      "feat.cmp.r3.k": "Architecture",
      "feat.cmp.r3.a": "OS Built-in",
      "feat.cmp.r3.b": "Mostly x86/x64",
      "feat.cmp.r3.c": "✓ Native x64 · x86 · ARM64 static builds",
      "feat.cmp.r4.k": "Diagnostics &amp; Safety",
      "feat.cmp.r4.a": "None",
      "feat.cmp.r4.b": "Hard to diagnose failures",
      "feat.cmp.r4.c": "✓ SEH Circuit Breaker · Split Logs · Error Inspector",
      "feat.cmp.r5.k": "Rollback",
      "feat.cmp.r5.a": "Default",
      "feat.cmp.r5.b": "Often needs reboot/cleanup",
      "feat.cmp.r5.c": "✓ Zero OS edits · Ctrl+Alt+Shift+F12 instant restore",

      "feat.br.eyebrow": "BROWSER &amp; APP COVERAGE",
      "feat.br.title": "Coverage by Browser &amp; App Type",
      "feat.br.h0": "Browser / App",
      "feat.br.h1": "UI",
      "feat.br.h2": "Content Rendering",
      "feat.br.r1.k": "Mozilla Firefox (Recommended)",
      "feat.br.r1.a": "Direct FreeType (Parent &amp; WebRender)",
      "feat.br.r1.b": "Direct FreeType in Parent &amp; WebRender GPU (Win32kLockdown &amp; CIG+ACG sandboxes respected)",
      "feat.br.r2.k": "Chrome · Edge · WebView2",
      "feat.br.r2.a": "Direct FreeType on native browser UI only (WebUI Settings/DevTools &amp; WebView2 use OS calibration)",
      "feat.br.r2.b": "Avalon.Graphics + unhinted/EBDT mirrors + optional Hanja boost (off/hanja/all) for CIG renderers",
      "feat.br.r3.k": "Windows 11 Apps (WinUI 2 · 3)",
      "feat.br.r3.a": "Direct FreeType on non-CIG apps (Explorer, Notepad, Terminal, Settings; signature-locked apps use OS calibration)",
      "feat.br.r3.b": "DirectWrite (dwrite/DWriteCore) FreeType + Direct2D grayscale &amp; color emoji (signature-locked apps &amp; WebView2 use OS calibration)",
      "feat.br.r3b.k": "Electron · Qt · CEF · Java · Win32",
      "feat.br.r3b.a": "Direct FreeType on GDI/DirectWrite/Java bundled FreeType (excludes self-rasterizers &amp; CIG/ACG)",
      "feat.br.r3b.b": "Early APC injection, DirectWrite, GDI, GDI+, external freetype.dll (Java Swing/JBR) &amp; GetGlyphOutline (Safe Font-Only Mode for CEF, Qt 96 DPI zero-clipping)",
      "feat.br.r4.k": "Windows Console (conhost.exe)",
      "feat.br.r4.a": "Direct FreeType on visible windows only (incl. titlebar; ConPTY skipped)",
      "feat.br.r4.b": "GDI/Uniscribe variable wght + cell-fitted color, ZWJ, skin-tone &amp; keycap emoji + hybrid Raster Fonts",

      "feat.nfd.badge": "NEW IN v2.15 · DEFAULT ON",
      "feat.nfd.title": "Transparent NFD → NFC Rendering &amp; Clipboard NFD Detection",
      "feat.nfd.sub": "Displays decomposed non-English NFD strings as composed NFC cleanly without mutating filenames or document buffers.",
      "feat.nfd.c1.t": "Non-Destructive Full-Stack NFC Display",
      "feat.nfd.c1.d": "Transparently composes Hangul Jamo, Japanese Kana dakuten/handakuten, Vietnamese, European, Greek, and Cyrillic NFD across DirectWrite, Uniscribe, GDI, and GDI+.",
      "feat.nfd.c2.t": "Terminal (WT &amp; conhost) NFD Caret &amp; Editing Fix",
      "feat.nfd.c2.d": "Prevents caret drift and syllable corruption when pasting or editing NFD text in Windows Terminal (PowerShell &amp; Git Bash) and <code>conhost</code>.",
      "feat.nfd.c3.t": "Clipboard NFD Detection &amp; One-Click Convert",
      "feat.nfd.c3.d": "Alerts on copied NFD text so you can convert to NFC with one click (default) or auto-convert immediately. Explorer file copies (<code>CF_HDROP</code>) are strictly ignored.",

      "feat.mac.badge": "OPT-IN · KEYBOARD INPUT",
      "feat.mac.title": "macOS Keyboard Input (94 ⌥ Shortcuts · Subword Move &amp; Delete)",
      "feat.mac.sub": "Optional Option (⌥) special characters and CamelCase/symbol navigation &amp; deletion. Default OFF; immediately unhooks WH_KEYBOARD_LL when OFF or in games/anti-cheat.",
      "feat.mac.c1.t": "94 Option (⌥) Shortcuts &amp; 1-Tap Dead Keys",
      "feat.mac.c1.d": "Scan-code based (IME-independent) for 94 symbols (, ∞, ≠, €, ™). 5 dead keys output in 1 tap; optional Google Docs transparent PNG paste (default OFF).",
      "feat.mac.c2.t": "CamelCase &amp; Symbol Subword Move/Delete",
      "feat.mac.c2.d": "Navigate/select with Trigger+←/→ (+Shift) and erase with Backspace/Delete across <code>get|User|ID</code> and <code>XML|Http</code>, with UIA fallback choice.",
      "feat.mac.c3.t": "Trigger Key · Compatibility Tab · Anti-Cheat Safe",
      "feat.mac.c3.d": "Supports CapsLock, Alt, or Auto (Korean 103/106 Left Alt), dedicated Compatibility tab (toggle/note exclusions &amp; built-in anti-cheat catalog), tray toggle, and game auto-unhook.",

      "feat.winui.eyebrow": "WINDOWS 11 MODERN APPS (WINUI)",
      "feat.winui.title": "Windows 11 Modern Apps (WinUI) Coverage",
      "feat.winui.sub": "Direct rendering coverage and OS security boundaries by app type.",
      "feat.winui.h0": "App Type",
      "feat.winui.h1": "Examples",
      "feat.winui.h2": "Handling",
      "feat.winui.h3": "Notes",
      "feat.winui.r1.k": "Standard WinUI 3",
      "feat.winui.r1.a": "Windows App SDK desktop &amp; Store apps",
      "feat.winui.r1.b": "✓ Direct FreeType",
      "feat.winui.r1.c": "Hooks bundled DWriteCore/DirectWrite for FreeType + Direct2D grayscale &amp; color emoji",
      "feat.winui.r2.k": "Built-in Windows 11 Apps",
      "feat.winui.r2.a": "Explorer · Notepad · Windows Terminal · Settings",
      "feat.winui.r2.b": "✓ Direct FreeType",
      "feat.winui.r2.c": "AppContainer read permissions configured at install",
      "feat.winui.r3.k": "Signature-Locked &amp; WebView2",
      "feat.winui.r3.a": "Microsoft Store · CIG/PPL apps · WebView2",
      "feat.winui.r3.b": "🛡 OS Calibration",
      "feat.winui.r3.c": "Respects OS security; gamma/contrast (+ font mirrors for WebView2)",
      "feat.winui.r4.k": "Critical OS Surfaces",
      "feat.winui.r4.a": "Lock Screen · Task Manager · DWM",
      "feat.winui.r4.b": "— Excluded",
      "feat.winui.r4.c": "Kept native for system stability",
      "feat.winui.t1.t": "Restart Already-Open Apps Once",
      "feat.winui.t1.d": "Close and reopen WinUI apps that were running before saeot started to refresh cached glyphs.",
      "feat.winui.t2.t": "Automatic Sandbox Permissions",
      "feat.winui.t2.d": "The installer automatically sets AppContainer read/execute ACLs.",
      "feat.winui.t3.t": "Safe Fallbacks · All Architectures",
      "feat.winui.t3.d": "Vertical/rotated text falls back safely to DirectWrite across x64, x86, and ARM64.",

      // Download Page
      "dl.hero.t": "System Installers &amp; Build From Source",
      "dl.hero.d": "Download per-architecture installers (custom path, silent /S) or build directly from source.",
      "dl.sec.title": "Installers by Architecture",
      "dl.loading": "Checking GitHub Releases...",
      "dl.rec": "Recommended",
      "dl.x64.d": "All-in-one 64-bit Intel/AMD installer (includes 32-bit WoW64 helper).",
      "dl.arm64.d": "Native ARM64 inline-hook installer for Snapdragon X and Surface ARM devices.",
      "dl.x86.d": "Standalone 32-bit x86 installer for 32-bit testing and legacy environments.",
      "dl.btn": "Download Installer",
      "dl.verify": "Verify &amp; History:",
      "dl.all": "All GitHub Releases ↗",
      "dl.sac.notice": "<strong>Windows 11 Smart App Control (SAC):</strong> Unsigned builds are blocked when SAC is <em>On</em> (no <em>Run anyway</em> button). Switch SAC to <em>Off</em> in <strong>Windows Security → App &amp; browser control → Smart App Control settings</strong> (check older-build notice; Defender/SmartScreen stay active). <a href=\"./faq.html#smart-app-control\">Details →</a>",
      "dl.cli.eyebrow": "INSTALLER &amp; SOURCE BUILD",
      "dl.cli.title": "Install, Uninstall &amp; Build From Source",
      "dl.cli.sub": "Supports Windows 10 (1809+) &amp; 11, custom /DIR, silent /S, and prompt-free uninstall (/DELETE-SETTINGS · /KEEP-SETTINGS).",
      "dl.copy": "Copy",
      "dl.copied": "Copied ✓",
      "dl.rec.eyebrow": "SAFETY &amp; INSTANT RECOVERY",
      "dl.rec.title": "0.001s Instant Rollback",
      "dl.rec.1.t": "Emergency Hotkey",
      "dl.rec.1.d": "Press <code>Ctrl + Alt + Shift + F12</code> to bypass all hooks and restore ClearType/Avalon backups.",
      "dl.rec.2.t": "Boot Bypass &amp; Safe Mode",
      "dl.rec.2.d": "Hold <code>Left Ctrl + Left Shift</code> at sign-in to start paused; automatically disabled in Safe Mode.",
      "dl.rec.3.t": "CLI &amp; App Uninstall",
      "dl.rec.3.d": "Use <code>saeot_cli uninstall</code> or Windows Installed Apps. Without an uninstaller, follow the <a href=\"#manual-uninstall\">7-step Manual Uninstall</a>.",
      "dl.manual.eyebrow": "MANUAL UNINSTALL (NO UNINSTALLER)",
      "dl.manual.title": "Manual Uninstall (Installed or Source-Built)",
      "dl.manual.sub": "Restore Task Scheduler and registry settings and delete all folders using Windows tools only — without running the uninstaller or <code>saeot_cli</code>.",
      "dl.manual.safe": "<strong>Zero OS edits:</strong> Never modifies <code>C:\\Windows\\Fonts</code>, <code>gdi32.dll</code>, or <code>dwrite.dll</code>, and installs no drivers or SCM services.",
      "dl.manual.tbl.h0": "Area",
      "dl.manual.tbl.h1": "System Installer (setup.exe)",
      "dl.manual.tbl.h2": "Source Build (build.ps1) + Registered",
      "dl.manual.tbl.r1.k": "<strong>Task Scheduler &amp; Run</strong>",
      "dl.manual.tbl.r1.a": "<code>\\saeot\\SaeotService</code>·<code>SaeotTray</code> → <code>C:\\Program Files\\saeot\\</code>",
      "dl.manual.tbl.r1.b": "<code>\\saeot\\SaeotService</code>·<code>SaeotTray</code> (or <code>HKCU\\...\\Run</code>) → <code>&lt;repo&gt;\\dist\\</code>",
      "dl.manual.tbl.r2.k": "<strong>Registry &amp; Font Shadows</strong>",
      "dl.manual.tbl.r2.a": "ClearType·<code>Avalon.Graphics</code>, <code>HKCU\\...\\Fonts</code>, <code>HKCU\\Software\\saeot</code>, <code>AppUserModelId</code>, <code>HKLM</code> metadata, <code>Path</code>, Start Menu",
      "dl.manual.tbl.r2.b": "ClearType·<code>Avalon.Graphics</code>, <code>HKCU\\...\\Fonts</code>, <code>HKCU\\Software\\saeot</code>, <code>AppUserModelId</code> <em>(no <code>HKLM</code> metadata)</em>",
      "dl.manual.tbl.r3.k": "<strong>Folders to Delete</strong>",
      "dl.manual.tbl.r3.a": "<code>C:\\Program Files\\saeot</code>, <code>%ProgramData%\\saeot</code>, <code>%LOCALAPPDATA%\\saeot</code>, <code>%TEMP%\\saeot-*</code>",
      "dl.manual.tbl.r3.b": "<code>&lt;repo&gt;\\build</code>·<code>dist</code> (or <code>&lt;repo&gt;</code>), <code>%ProgramData%\\saeot</code>, <code>%LOCALAPPDATA%\\saeot</code>",
      "dl.manual.1.t": "Stop Running Processes",
      "dl.manual.1.d": "Press <code>Ctrl+Alt+Shift+F12</code>, then end <code>saeot_svc.exe</code>, <code>saeot_tray.exe</code>, <code>saeot_helper32.exe</code>, and <code>saeot_setup.exe</code> in Task Manager <em>(plus legacy <code>winfont_*</code>)</em>.",
      "dl.manual.2.t": "Remove Auto-Start Tasks &amp; Run Keys",
      "dl.manual.2.d": "Delete <code>SaeotService</code>, <code>SaeotTray</code>, and the empty <code>\\saeot</code> folder in <code>taskschd.msc</code> <em>(plus legacy <code>WinFont</code>)</em>, and any entries in <code>HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Run</code>.",
      "dl.manual.3.t": "Clean Font Shadows &amp; Saeot Symbols",
      "dl.manual.3.d": "Delete <code>Saeot Symbols (TrueType)</code> and <code>(saeot)</code>/<code>[saeot]</code>/<code>\\saeot\\</code> entries in <code>HKCU\\SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Fonts</code> <em>(plus legacy <code>HKLM</code>/<code>FontLink</code>)</em>, then restart <strong>FontCache</strong>.",
      "dl.manual.4.t": "Restore ClearType &amp; Avalon.Graphics",
      "dl.manual.4.d": "<ul><li><strong>Quickest:</strong> Run <code>Win + R</code> → <code>cttune</code> and complete the wizard.</li><li><strong>Exact backup:</strong> Before Step 7, restore <code>HKCU\\Control Panel\\Desktop</code> (<code>Gamma</code> in <code>1000–2200</code>) and the 6 <code>Avalon.Graphics\\DISPLAY*</code> values using <code>%LOCALAPPDATA%\\saeot\\native_registry_backup.ini</code>.</li></ul>",
      "dl.manual.5.t": "Clean Firefox / Gecko Profiles (If Used)",
      "dl.manual.5.d": "Remove only the <code>SAEOT-SYMBOLS-BEGIN</code>…<code>END</code> blocks from <code>chrome\\userContent.css</code> and <code>user.js</code>; delete empty files.",
      "dl.manual.6.t": "Remove Registry Keys, PATH &amp; Shortcut",
      "dl.manual.6.d": "Delete <code>HKCU\\Software\\saeot</code>, <code>AppUserModelId\\saeot.Desktop</code>, and installer keys (<code>HKLM\\SOFTWARE\\saeot</code>, <code>Uninstall\\saeot</code>, <code>App Paths\\saeot_cli.exe</code>, Shell Icons <code>29</code>/<code>77</code>). Remove install/<code>dist</code> from <code>Path</code> and delete Start Menu <code>새옷 (Saeot).lnk</code>.",
      "dl.manual.7.t": "Delete Folders &amp; Reboot",
      "dl.manual.7.d": "<p>Delete the folders below and <strong>reboot</strong>. If <code>saeot_hook*.dll</code> is locked, reboot after Steps 1–6 first.</p><ul><li><strong>Shared:</strong> <code>C:\\ProgramData\\saeot</code>, <code>%LOCALAPPDATA%\\saeot</code>, <code>%TEMP%\\saeot-*</code></li><li><strong>Installer:</strong> <code>C:\\Program Files\\saeot</code> <em>(or custom <code>/DIR</code>)</em></li><li><strong>Source build:</strong> <code>&lt;repo&gt;\\build</code>, <code>dist</code>, <code>src\\ui\\packages|obj|bin</code> (or entire <code>&lt;repo&gt;</code>)</li></ul>",
      "dl.manual.ps.summary": "(Optional) View Administrator PowerShell Script for Steps 1–7",
      "dl.manual.ps.note": "Adjust the top 3 variables (<code>$InstallDir</code>, <code>$SourceDir</code>, <code>$DeleteWholeSourceRepo</code>) and run in an <strong>Administrator PowerShell</strong> window.",
      "dl.manual.ps.head": "PowerShell (Administrator) — Manual Uninstall",
      "dl.star.eyebrow": "COMMUNITY",
      "dl.star.title": "GitHub Star History",
      "dl.star.sub": "Open-source under the MIT License.",

      // Diagnostics Page
      "diag.hero.t": "Compatibility Diagnostics &amp; Guards",
      "diag.hero.d": "Structured local diagnostics and live alerts keep apps stable while respecting OS/security boundaries.",
      "diag.split.eyebrow": "DUAL-FILE JSONL LOGGING",
      "diag.split.title": "Split Trace and Error Logs",
      "diag.split.sub": "Routine traces and real errors are stored separately for fast triage.",
      "diag.f1.b": "Trace Log (OPTIONAL · OFF BY DEFAULT)",
      "diag.f1.t": "All Attachment &amp; Rendering Traces",
      "diag.f1.d": "Disabled by default; when enabled in Settings, logs startup, attachment, and load events as JSONL.",
      "diag.f2.b": "Error Log (ON BY DEFAULT)",
      "diag.f2.t": "WARN · ERROR · FAULT Only",
      "diag.f2.d": "Records failures separately with per-process deduped alerts, a red '!' tray badge, and one-click Quick Actions in Settings.",
      "diag.ex.eyebrow": "PLAIN-LANGUAGE ERROR INSPECTOR",
      "diag.ex.title": "Plain-Language OS Error Explanations",
      "diag.ex.sub": "Settings → <strong>Diagnostics &amp; Logs</strong> (Logs · saeot-only Performance Monitor · EBDT) translates Win32, HRESULT, and SEH codes into causes and one-click actions.",
      "diag.ex.1.t": "SEH 0xC0000005 (ACCESS_VIOLATION)",
      "diag.ex.1.d": "Caught by the SEH circuit breaker to prevent crashes and revert that process to native rendering.",
      "diag.ex.2.t": "HRESULT 0x88985004 (DWRITE_E_FILEACCESS)",
      "diag.ex.2.d": "Explains AppContainer/LPAC font access limits and ACL/mirror recovery steps.",
      "diag.ex.3.t": "Win32 5 (ACCESS_DENIED)",
      "diag.ex.3.d": "Distinguishes elevated apps, PPL/anti-cheat processes, and exiting processes.",
      "diag.sb.eyebrow": "KERNEL SANDBOX &amp; PRIVACY",
      "diag.sb.title": "Kernel Sandbox Respect &amp; Local Privacy",
      "diag.sb.1.t": "CIG · ACG · Win32kLockdown · PPL · Anti-Cheat Detection",
      "diag.sb.1.d": "Skips MicrosoftSignedOnly, ProhibitDynamicCode (ACG), DisallowWin32kSystemCalls, PPL, and ObRegisterCallbacks protected processes.",
      "diag.sb.2.t": "Zero Telemetry (100% Local)",
      "diag.sb.2.d": "Logs stay strictly on disk and can be cleared anytime in Settings → <strong>Diagnostics &amp; Logs → Logs</strong>.",
      "diag.sb.3.t": "Global GetLastError() Preservation",
      "diag.sb.3.d": "LastErrorGuard preserves error codes across OS and UWP fallback paths.",

      // Terms Page
      "terms.hero.t": "User Terms (Release &amp; Beta)",
      "terms.hero.d": "Shown identically in the installer, Settings, Tray, and <code>saeot_cli terms</code>.",
      "terms.p2": "100% Local Logs",
      "terms.p3": "Implicit Consent Upon Use",
      "terms.rel.eyebrow": "RELEASE VERSION (STABLE CHANNEL)",
      "terms.rel.title": "Release Version Terms",
      "terms.rel.sub": "Applies to stable builds from the <code>master</code> branch.",
      "terms.rel.1.t": "Non-Destructive Operation",
      "terms.rel.1.b": "<strong>Release</strong> delivers FreeType grayscale rendering and full-color emoji without altering <code>C:\\Windows\\Fonts</code> or OS binaries, using runtime API hooks and a mirror cache (<code>%ProgramData%\\saeot\\ebdt_cache</code>).",
      "terms.rel.2.t": "Compatibility Scope",
      "terms.rel.2.b": "Targets general Windows apps while excluding OS, security, and anti-cheat processes. Apps affected by OS/driver updates or custom renderers can be excluded in Settings.",
      "terms.rel.3.t": "Local Diagnostic Logging",
      "terms.rel.3.b": "Errors log locally to <code>%ProgramData%\\saeot\\logs\\saeot_errors.jsonl</code> (or <code>%LOCALAPPDATA%\\saeot\\logs\\</code>). Trace logging (<code>saeot_diag.jsonl</code>) is OFF by default. Zero telemetry; clear anytime via <code>saeot_cli logs clear</code>.",
      "terms.rel.4.t": "Instant Recovery &amp; Disclaimer",
      "terms.rel.4.b": "Revert anytime via <code>Ctrl+Alt+Shift+F12</code>, <code>saeot_cli stop/uninstall</code>, Installed Apps, or Safe Mode. Provided AS-IS under MIT License without liability for malfunction or data loss.",
      "terms.rel.5.t": "Channel &amp; Implicit Agreement",
      "terms.rel.5.b": "Tracks <code>release</code> by default (switchable to <code>beta</code>). Installing or using saeot implies acceptance of these terms; otherwise uninstall via <code>saeot_cli uninstall</code>.",
      "terms.beta.eyebrow": "BETA VERSION (PRE-RELEASE CHANNEL)",
      "terms.beta.title": "Beta Version Terms",
      "terms.beta.sub": "Applies to pre-release <code>develop</code> builds.",
      "terms.beta.1.t": "Pre-Release Nature",
      "terms.beta.1.b": "<strong>Beta (develop)</strong> tests upcoming changes before Release. Features and defaults may change without notice.",
      "terms.beta.2.t": "Stability Risk",
      "terms.beta.2.b": "Higher risk of crashes, UI glitches, or regressions than Release. Use <strong><code>release</code></strong> for production work.",
      "terms.beta.3.t": "Local Error Logging",
      "terms.beta.3.b": "Errors log locally to <code>%ProgramData%\\saeot\\logs\\saeot_errors.jsonl</code>. Never uploaded automatically; attach voluntarily to bug reports.",
      "terms.beta.4.t": "Recovery &amp; Disclaimer",
      "terms.beta.4.b": "Revert via <code>Ctrl+Alt+Shift+F12</code>, <code>saeot_cli stop</code>, reinstalling Release, or Safe Mode. Provided AS-IS without liability.",
      "terms.beta.5.t": "Beta Implicit Agreement",
      "terms.beta.5.b": "Using Beta or switching to the <code>beta</code> channel implies acceptance of these terms; otherwise switch back to Release or uninstall via <code>saeot_cli uninstall</code>.",
      "terms.lic.eyebrow": "OPEN SOURCE LICENSES",
      "terms.lic.title": "Licenses &amp; Third-Party Notices",
      "terms.lic.1": "<strong>saeot &amp; ARM64 Inline Hook:</strong> Copyright © 2026-2027 sky923 · MIT License",
      "terms.lic.2": "<strong>FreeType 2.13.3:</strong> The FreeType Project License (FTL) — Portions © 2024 The FreeType Project",
      "terms.lic.3": "<strong>MinHook v1.3.4 &amp; HDE 32/64:</strong> BSD 2-Clause License",

      // FAQ Page
      "faq.p1": "Security · Anti-Cheat · Browsers · Recovery",
      "faq.hero.t": "Frequently Asked Questions (FAQ)",
      "faq.hero.d": "Concise answers on security warnings, anti-cheat, browsers, WinUI, HiDPI, and removal.",
      "faq.cat1.eyebrow": "SECURITY &amp; TRUST",
      "faq.cat1.title": "Security, Trust, Antivirus &amp; Anti-Cheat",
      "faq.q1.q": "Why do SmartScreen or antivirus tools flag saeot?",
      "faq.q1.a": "Releases are unsigned (no EV certificate) and hook GUI font APIs (<code>CreateRemoteThread</code>/<code>QueueUserAPC</code>), triggering heuristic false positives. Every release is publicly built by GitHub Actions with <code>SHA256SUMS.txt</code>, or build locally via <code>.\\scripts\\build.ps1</code>.",
      "faq.q1b.q": "What if Windows 11 Smart App Control blocks saeot?",
      "faq.q1b.a": "<p><strong>Smart App Control (SAC)</strong> blocks unsigned apps with no <em>Run anyway</em> button or exclusions.</p><ul><li><strong>Fix:</strong> Switch SAC to <strong>Off</strong> in <strong>Windows Security → App &amp; browser control → Smart App Control settings</strong> (Defender &amp; SmartScreen stay active).</li><li><strong>Note:</strong> Older Windows 11 builds require a reset to re-enable SAC — check the Settings notice first.</li></ul>",
      "faq.q2.q": "Why does installation need Administrator (UAC) privileges?",
      "faq.q2.a": "Only to install to <code>C:\\Program Files\\saeot</code>, grant <code>ALL APPLICATION PACKAGES</code> ACLs for WinUI 3/UWP, hook elevated apps, and register auto-start. <strong>Zero OS files (<code>C:\\Windows\\Fonts</code>, <code>gdi32.dll</code>, <code>dwrite.dll</code>) are modified.</strong>",
      "faq.q3.q": "Is it safe with anti-cheat games (Vanguard, EAC, BattlEye, FACEIT)?",
      "faq.q3.a": "30+ OS, PPL, security, and anti-cheat processes are excluded and <code>ObRegisterCallbacks</code> is respected. Still, <strong>pause or quit saeot (<code>Ctrl+Alt+Shift+F12</code>) before competitive games</strong>.",
      "faq.q4.q": "Does saeot collect telemetry?",
      "faq.q4.a": "<strong>No.</strong> Logs stay local (<code>%ProgramData%\\saeot\\logs\\saeot_errors.jsonl</code>; <code>saeot_diag.jsonl</code> OFF by default). Only update checks query <code>api.github.com/repos/sky923/saeot/releases</code> (SHA-256 verified); hook DLLs have no network imports.",
      "faq.cat2.eyebrow": "RENDERING &amp; COMPATIBILITY",
      "faq.cat2.title": "Rendering, Browsers, HiDPI &amp; Compatibility",
      "faq.q5.q": "How is saeot different from MacType?",
      "faq.q5.a": "Unifies <strong>GDI, DirectWrite, Direct2D, Uniscribe, GDI+, WinUI 3, and visible <code>conhost.exe</code></strong>. Respects Chrome/Edge CIG via <code>Avalon.Graphics</code> and unhinted/EBDT mirrors, adds full-color emoji, 0px titlebars, 8K HiDPI, hybrid <code>Raster Fonts</code>, and zero-DLL static <code>/MT</code> builds (<code>x64</code>/<code>x86</code>/<code>ARM64</code>).",
      "faq.q6.q": "Why do Chrome/Edge web pages differ from Firefox?",
      "faq.q6.a": "Chrome/Edge renderers enforce kernel <strong>CIG (<code>MicrosoftSignedOnly</code>)</strong>, blocking unsigned DLLs. saeot applies direct FreeType only to <strong>native browser UI</strong> (tabs, address bar, menus in the non-CIG main process), while CIG-protected <strong>web content, WebUI (Settings/DevTools), and WebView2</strong> use <code>Avalon.Graphics</code> + <code>unhint_cache</code>/<code>ebdt_cache</code> mirrors. Use <strong>Mozilla Firefox</strong> for direct FreeType web content.",
      "faq.q6b.q": "Does saeot support modern Windows 11 apps (WinUI)?",
      "faq.q6b.a": "Yes. Non-CIG Explorer, Notepad, Windows Terminal, Settings, and standard WinUI 3 apps get DirectWrite (<code>dwrite</code>/<code>DWriteCore</code>) FreeType + Direct2D grayscale &amp; color emoji (AppContainer ACLs set at install). Signature-locked Store apps and WebView2 use OS calibration; Lock Screen and Task Manager are excluded. <strong>Restart already-open apps once</strong> (<a href=\"./features.html#winui-guide\">coverage table</a>).",
      "faq.q7.q": "What resolutions and DPI scales are supported?",
      "faq.q7.a": "<code>720p</code> to <strong>8K / Super-Ultrawide</strong> (<code>16384×2048</code> GDI, <code>16384×384</code> titlebars) and <code>100%–400%</code> DPI (headroom to <code>600%</code>), with 0px alignment across 11 border styles and compact-screen dialog scaling.",
      "faq.q8.q": "Does conhost.exe Raster Fonts (Terminal) show CJK and emoji?",
      "faq.q8.a": "Yes. 7-bit ASCII stays native <code>Terminal</code> bitmap while CJK, box-drawing, and color emoji composite via FreeType fitted to each cell.",
      "faq.q9.q": "Does it run on Windows 11 ARM64?",
      "faq.q9.a": "CI builds native <code>ARM64</code> inline-hook packages, but <strong>physical ARM64 verification is still pending</strong>. Field reports are welcome.",
      "faq.q9b.q": "How does Transparent NFD → NFC rendering and clipboard detection work?",
      "faq.q9b.a": "Decomposed NFD text (Hangul Jamo, Japanese Kana dakuten/handakuten, Vietnamese/European combining marks) renders visually as composed NFC across DirectWrite, Uniscribe, GDI, GDI+, and terminals (Windows Terminal PowerShell/Git Bash, <code>conhost</code>) without altering filenames or text buffers (default ON, configurable in <strong>Settings → Font Rendering</strong>), alongside a live NFC↔NFD editor and one-click clipboard NFD conversion alerts (default ON, strictly ignoring <code>CF_HDROP</code> file copies).",
      "faq.cat3.eyebrow": "PERFORMANCE &amp; RECOVERY",
      "faq.cat3.title": "Performance, Troubleshooting &amp; Removal",
      "faq.q10.q": "How much CPU and RAM does saeot use?",
      "faq.q10.a": "Idle CPU stays <strong>below 0.1%</strong> (<code>SetWinEventHook</code> + 500ms sweep); service/tray use a few MB. Inspect live saeot-only CPU, GPU, memory, I/O graphs and <code>saeot processes</code> under <strong>Settings → Diagnostics &amp; Logs → Performance</strong>.",
      "faq.q11.q": "What if an app looks wrong or errors?",
      "faq.q11.a": "Open <strong>Settings → Diagnostics &amp; Logs → Logs</strong> for error details and one-click Quick Actions, or add the app under <strong>Rendering &amp; Preview → Compatibility</strong> (saved to <code>[ExcludeProcesses]</code> in <code>saeot.ini</code>). Unread errors overlay a red <code>!</code> on the tray icon; hook faults trigger the <strong>SEH circuit breaker</strong>.",
      "faq.q12.q": "How do I turn it off or uninstall completely?",
      "faq.q12.a": "<p>Press <strong><code>Ctrl + Alt + Shift + F12</code></strong> to revert in 0.001s (Windows 10 1809+ &amp; 11).</p><ul><li><strong>Uninstall:</strong> Windows Settings → Apps → Uninstall (<code>saeot_setup.exe /UNINSTALL</code>) or <code>saeot_cli uninstall</code></li><li><strong>Settings choice:</strong> Choose in the dialog or pass <code>/DELETE-SETTINGS</code> / <code>/KEEP-SETTINGS</code> to skip the prompt</li></ul>",
      "faq.q14.q": "Is 'macOS Keyboard Input' safe with games / anti-cheat?",
      "faq.q14.a": "<p>Both <strong>94 Shortcuts</strong> and <strong>Subword Move/Delete</strong> default to <strong>OFF</strong>.</p><ul><li><strong>Shortcuts:</strong> Scan-code based (IME-independent), 5 1-tap dead keys, passthrough when unchecked.</li><li><strong>Anti-Cheat:</strong> Completely unhooks <code>WH_KEYBOARD_LL</code> whenever OFF or in games/anti-cheat; supports per-feature excluded apps.</li></ul>",
      "faq.q13.q": "How do I manually uninstall without the uninstaller?",
      "faq.q13.a": "<p>Zero OS edits, drivers, or SCM services. Remove in 7 steps:</p><ol><li>Press <code>Ctrl+Alt+Shift+F12</code> and end <code>saeot_svc</code>, <code>saeot_tray</code>, <code>saeot_helper32</code></li><li>Delete Task Scheduler <code>\\saeot</code> and <code>HKCU\\...\\Run</code> entries</li><li>Clean <code>Saeot Symbols</code> / <code>(saeot)</code> under <code>HKCU\\...\\Fonts</code> and restart <code>FontCache</code></li><li>Run <code>cttune</code> or restore ClearType &amp; <code>Avalon.Graphics</code> from <code>native_registry_backup.ini</code></li><li>Remove <code>SAEOT-SYMBOLS-BEGIN</code>…<code>END</code> blocks from Firefox profiles</li><li>Delete <code>HKCU\\Software\\saeot</code>, <code>AppUserModelId</code>, <code>HKLM</code> keys, <code>Path</code>, and Start Menu shortcut</li><li>Delete install, data, and build folders, then reboot</li></ol><p>Script &amp; details: <a href=\"./download.html#manual-uninstall\">Manual Uninstall Guide</a></p>",
      "faq.link.md": "GitHub FAQ.md ↗",
      "faq.link.sec": "SECURITY.md ↗",
      "faq.link.issues": "Report Issue ↗"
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
    if (shotView === "rendering" || shotView === "nfd" || shotView === "fontsub" || shotView === "macchars" || shotView === "macsubword") {
      currentShotView = shotView;
    }

    const themeSuffix = currentTheme === "dark" ? "-dark" : "";
    const img = document.getElementById("settingsShotImg");
    const cap = document.getElementById("settingsShotCaption");
    const tabKo = document.getElementById("shotTabKo");
    const tabEn = document.getElementById("shotTabEn");
    const viewRen = document.getElementById("shotViewRendering");
    const viewNfd = document.getElementById("shotViewNfd");
    const viewFs = document.getElementById("shotViewFontSub");
    const viewMc = document.getElementById("shotViewMacChars");
    const viewMs = document.getElementById("shotViewMacSubword");
    const dict = I18N[currentLang] || I18N.en;

    const viewMeta = {
      rendering:  { prefix: "settings",         w: 1572, h: 1251, capKo: "feat.ui.capKo",           capEn: "feat.ui.capEn",           altKo: "새옷 Windows 11 WinUI 3 폰트 렌더링 설정 창 (한국어 UI)",               altEn: "saeot Windows 11 WinUI 3 Font Rendering settings window (English UI)" },
      nfd:        { prefix: "nfd",              w: 1572, h: 1251, capKo: "feat.ui.capNfdKo",        capEn: "feat.ui.capNfdEn",        altKo: "새옷 Windows 11 WinUI 3 NFD → NFC 투명 렌더링 및 클립보드 감지 (한국어 UI)", altEn: "saeot Windows 11 WinUI 3 Transparent NFD to NFC & Clipboard Detection (English UI)" },
      fontsub:    { prefix: "fontsub",          w: 1572, h: 1251, capKo: "feat.ui.capFontSubKo",    capEn: "feat.ui.capFontSubEn",    altKo: "새옷 Windows 11 WinUI 3 폰트 교체 탭 (한국어 UI)",                       altEn: "saeot Windows 11 WinUI 3 Font Substitution tab (English UI)" },
      macchars:   { prefix: "macinput",         w: 1572, h: 1251, capKo: "feat.ui.capMacCharsKo",   capEn: "feat.ui.capMacCharsEn",   altKo: "새옷 Windows 11 WinUI 3 macOS 키 입력 지원 — 특수문자 단축키 (한국어 UI)", altEn: "saeot Windows 11 WinUI 3 macOS Keyboard Input — Special Characters (English UI)" },
      macsubword: { prefix: "macinput-subword", w: 1572, h: 1251, capKo: "feat.ui.capMacSubwordKo", capEn: "feat.ui.capMacSubwordEn", altKo: "새옷 Windows 11 WinUI 3 macOS 키 입력 지원 — 서브워드 이동·삭제 (한국어 UI)", altEn: "saeot Windows 11 WinUI 3 macOS Keyboard Input — Subword Navigation & Delete (English UI)" }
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
    if (viewNfd) {
      viewNfd.classList.toggle("active", currentShotView === "nfd");
      viewNfd.setAttribute("aria-selected", currentShotView === "nfd" ? "true" : "false");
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

    const homeAssetLang = currentLang === "ko" ? "ko" : "en";
    const homeSettingsImg = document.getElementById("homeSettingsImg");
    if (homeSettingsImg) {
      homeSettingsImg.src = `./assets/settings-${homeAssetLang}${themeSuffix}.png`;
    }
    const homeNfdImg = document.getElementById("homeNfdImg");
    if (homeNfdImg) {
      homeNfdImg.src = `./assets/nfd-${homeAssetLang}${themeSuffix}.png`;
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
        home: "새옷 (saeot) — Windows 10/11 순수 그레이스케일 폰트 · 컬러 이모지 엔진"
      },
      en: {
        features: "Features & Live UI — saeot",
        download: "Downloads & Build — saeot",
        diagnostics: "Compatibility & Diagnostics — saeot",
        faq: "FAQ — saeot",
        terms: "User Terms — saeot",
        home: "saeot — Pure Grayscale Font & Color Emoji Engine for Windows 10/11"
      },
      ja: {
        features: "機能・プレビュー — saeot",
        download: "ダウンロード・ビルド — saeot",
        diagnostics: "互換性・診断 — saeot",
        faq: "よくある質問 (FAQ) — saeot",
        terms: "利用規約 — saeot",
        home: "saeot — Windows 10/11 向け純グレースケールフォント＆カラー絵文字エンジン"
      },
      "zh-cn": {
        features: "功能与界面预览 — saeot",
        download: "下载与构建 — saeot",
        diagnostics: "兼容性与诊断 — saeot",
        faq: "常见问题 (FAQ) — saeot",
        terms: "用户条款 — saeot",
        home: "saeot — Windows 10/11 纯灰度字体与彩色表情引擎"
      },
      "zh-tw": {
        features: "功能與介面預覽 — saeot",
        download: "下載與建置 — saeot",
        diagnostics: "相容性與診斷 — saeot",
        faq: "常見問題 (FAQ) — saeot",
        terms: "使用者條款 — saeot",
        home: "saeot — Windows 10/11 純灰階字型與彩色表情符號引擎"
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
    const viewNfd = document.getElementById("shotViewNfd");
    const viewFs = document.getElementById("shotViewFontSub");
    const viewMc = document.getElementById("shotViewMacChars");
    const viewMs = document.getElementById("shotViewMacSubword");
    if (tabKo) tabKo.addEventListener("click", () => updateSettingsScreenshot("ko", currentShotView));
    if (tabEn) tabEn.addEventListener("click", () => updateSettingsScreenshot("en", currentShotView));
    if (viewRen) viewRen.addEventListener("click", () => updateSettingsScreenshot(currentShotLang, "rendering"));
    if (viewNfd) viewNfd.addEventListener("click", () => updateSettingsScreenshot(currentShotLang, "nfd"));
    if (viewFs) viewFs.addEventListener("click", () => updateSettingsScreenshot(currentShotLang, "fontsub"));
    if (viewMc) viewMc.addEventListener("click", () => updateSettingsScreenshot(currentShotLang, "macchars"));
    if (viewMs) viewMs.addEventListener("click", () => updateSettingsScreenshot(currentShotLang, "macsubword"));

    loadGitHubData();
  });
})();
