(() => {
  const OWNER = "sky923";
  const REPO  = "saeot";
  const REPO_API = `https://api.github.com/repos/${OWNER}/${REPO}`;

  const I18N = {
    ko: {
      "nav.preview": "렌더링",
      "nav.downloads": "다운로드",
      "nav.terms": "사용자 약관",
      "hero.title": "Windows 11을 위한<br />macOS 스타일 폰트 &amp; 컬러 이모지 엔진",
      "hero.lead": "<strong>새옷(saeot)</strong>은 ClearType 특유의 RGB 색 번짐 대신 FreeType 2.13.3으로 macOS와 유사한 획 농도와 부드러운 윤곽선을 렌더링합니다. 탐색기·브라우저·개발 도구부터 기본 콘솔(<code>conhost.exe</code>)과 레거시 타이틀바까지, Windows 시스템 파일을 수정하지 않고 동작합니다.",
      "hero.cta.download": "실험적 버전 다운로드",
      "hero.cta.terms": "사용자 약관 읽기",
      "hero.notice": "<strong>실험적 버전 안내:</strong> 현재 다양한 Windows 프로그램과의 호환성을 집중 개선하는 단계입니다. 일부 앱이 실행되지 않거나 글자가 어긋날 수 있으며, 문제 해결을 위해 렌더링 시도 내역은 <code>saeot_diag.jsonl</code>에, 오류·문제 내역은 별도 파일(<code>saeot_errors.jsonl</code>)에 로컬 기록됩니다. 사용 시 <a href=\"#terms\">사용자 약관</a>에 암묵적으로 동의한 것으로 간주됩니다.",
      "preview.title": "실제 렌더링 및 설정 창",
      "preview.zoom": "이미지를 누르면 1:1 원본 픽셀로 확대됩니다.",
      "preview.cap.desktop": "<strong>데스크톱 텍스트·이모지 비교 (1:1 캡처)</strong> — 위: 새옷 macOS Sequoia (색 번짐 없음 · 컬러 이모지) / 아래: Windows 기본 ClearType",
      "preview.cap.conhost": "<strong>Windows 기본 콘솔 (<code>conhost.exe</code>)</strong> — 왼쪽: 기본 렌더링 / 오른쪽: 새옷 적용 (가변 굵기 + 셀 맞춤 풀컬러 이모지)",
      "preview.settingsLabel": "실시간 설정 창",
      "preview.cap.settingsKo": "라이트·다크 실시간 미리보기, 픽셀·힌팅·EBDT 미러 설정, 호환성 실패 감지 알림 및 사용자 약관 보기 지원",
      "preview.cap.settingsEn": "영문 UI 설정 창 — 언어 메뉴에서 재시작 없이 즉시 전환됩니다.",
      "spec.title": "핵심 설계와 호환성 목표",
      "spec.1.k": "호환성 목표",
      "spec.1.v": "커널·보안·시스템 보호 등 건드리면 안 되는 필수 제외 대상을 제외한 <strong>모든 Windows 프로그램에서 안정적으로 동작</strong>하는 것이 목표입니다. Chrome·Edge의 CIG 보호 렌더러는 우회하지 않고 OS 공식 경로(<code>Avalon.Graphics</code> + EBDT 미러)로 보정합니다.",
      "spec.2.k": "진단 로그 &amp; 실패 알림",
      "spec.2.v": "프로세스 주입·렌더링 시도는 <code>saeot_diag.jsonl</code>에, 경고·오류·예외가 발생한 문제 내역은 별도의 <code>saeot_errors.jsonl</code> 파일에 분리 기록됩니다. 실패가 발생하면 환경설정 창의 진단 로그 뷰어(오류 코드 쉬운 설명 포함)와 트레이에서 즉시 알려주며, 외부로 자동 전송되지 않습니다.",
      "spec.3.k": "픽셀 제어 &amp; 경량 구조",
      "spec.3.v": "그레이스케일·LCD(RGB/BGR)·Aliased 모드, 힌팅, 서브픽셀, 내장 비트맵(EBDT) 무시 옵션을 실시간으로 바꿀 수 있습니다. 이벤트 기반 주입과 정적 링크(<code>/MT</code>)로 외부 DLL 의존성이 없고 유휴 CPU 점유를 최소화합니다.",
      "spec.4.k": "즉시 순정 복구",
      "spec.4.v": "Windows 시스템 파일은 수정하지 않습니다. 문제가 생기면 <code>Ctrl+Alt+Shift+F12</code> 단축키, <code>saeot_cli stop</code>, 또는 Windows 안전 모드로 즉시 기본 폰트로 복귀합니다.",
      "dl.title": "실험적 버전 다운로드",
      "dl.loading": "GitHub Releases 확인 중...",
      "dl.rec": "일반 PC 권장",
      "dl.x64.desc": "Intel/AMD 64비트용 패키지 (32비트 앱 지원 헬퍼 포함)",
      "dl.arm64.desc": "Snapdragon X·Surface Pro 등 ARM64 네이티브 패키지",
      "dl.x86.desc": "32비트 전용 테스트 및 레거시 환경용 단독 패키지",
      "dl.btn": "다운로드",
      "dl.all": "모든 릴리스 및 변경 이력 ↗",
      "cli.summary": "CLI 명령어 및 소스 빌드 방법",
      "terms.title": "실험적 버전 안내 및 사용자 약관",
      "terms.where": "CLI(<code>saeot_cli terms</code>) · 환경설정 창에서도 동일하게 확인할 수 있습니다.",
      "terms.1.t": "실험적 버전 성격",
      "terms.1.b": "새옷(saeot)은 현재 <strong>실험적 버전(Experimental Version)</strong>으로 배포되며, 다양한 Windows 11 구성과 프로그램에서의 호환성 문제를 분석·해결하는 과정에 있습니다.",
      "terms.2.t": "호환성 위험과 프로젝트 목표",
      "terms.2.b": "사용 중 불특정 다수의 프로그램이 실행되지 않거나 강제 종료되거나 글자가 비정상적으로 그려질 수 있습니다. 새옷은 시스템·보안상 건드리면 안 되는 필수 보호 프로세스를 제외한 모든 프로그램에서 안정적으로 동작하는 것을 목표로 지속적으로 개선됩니다.",
      "terms.3.t": "로컬 진단 로깅 및 실패 알림",
      "terms.3.b": "문제 원인을 파악할 수 있도록 프로세스 렌더링 시도 내역은 <code>%ProgramData%\\saeot\\logs\\saeot_diag.jsonl</code>에, 실패·경고·예외 등 문제 내역은 별도 파일(<code>%ProgramData%\\saeot\\logs\\saeot_errors.jsonl</code>, 권한 제한 시 <code>%LOCALAPPDATA%\\saeot\\logs\\</code>)에 기록됩니다. 기록에는 프로세스 이름·경로·아키텍처·오류 코드 등 기술 정보가 포함되며 외부로 자동 전송되지 않습니다. 실패가 감지되면 환경설정 창과 트레이에서 알려주며, 언제든 확인하거나 삭제(<code>saeot_cli logs clear</code>)할 수 있습니다.",
      "terms.4.t": "즉시 복구 및 책임 제한",
      "terms.4.b": "문제가 발생하면 <code>Ctrl+Alt+Shift+F12</code>, <code>saeot_cli stop</code>, 또는 Windows 안전 모드로 즉시 Windows 기본 폰트로 돌아갈 수 있습니다. 본 소프트웨어는 있는 그대로(AS-IS) 제공되며, 실험적 버전 사용으로 인한 프로그램 오동작이나 데이터 손실에 대해 개발자는 법적 책임을 지지 않습니다.",
      "terms.5.t": "사용에 따른 암묵적 동의",
      "terms.5.b": "본 실험적 버전을 다운로드하여 설치·실행·사용하는 경우, 위 호환성 위험과 로컬 진단 로깅을 포함한 본 약관의 모든 내용에 <strong>암묵적으로 동의</strong>한 것으로 간주됩니다. 동의하지 않는 경우 사용을 중단하고 제거(<code>saeot_cli uninstall</code>)해 주세요."
    },
    en: {
      "nav.preview": "Rendering",
      "nav.downloads": "Downloads",
      "nav.terms": "User Terms",
      "hero.title": "macOS-Style Font &amp; Color Emoji Engine<br />for Windows 11",
      "hero.lead": "<strong>saeot</strong> replaces ClearType's RGB fringing with FreeType 2.13.3 rendering tuned for macOS-like stroke weight and contrast. It covers Explorer, browsers, dev tools, classic <code>conhost.exe</code> consoles, and legacy title bars without modifying Windows system files.",
      "hero.cta.download": "Download Experimental Version",
      "hero.cta.terms": "Read User Terms",
      "hero.notice": "<strong>Experimental Version Notice:</strong> saeot is currently in active compatibility hardening. Some applications may fail to launch or render text incorrectly. Rendering attempts are logged locally to <code>saeot_diag.jsonl</code>, while warnings, errors, and faults are separated into <code>saeot_errors.jsonl</code>. Using this version implies acceptance of the <a href=\"#terms\">User Terms</a>.",
      "preview.title": "Actual Rendering &amp; Settings Window",
      "preview.zoom": "Click any image to inspect at 1:1 native pixel resolution.",
      "preview.cap.desktop": "<strong>Desktop Text &amp; Emoji (1:1 Capture)</strong> — Top: saeot macOS Sequoia (zero RGB fringe, color emoji) / Bottom: Windows native ClearType",
      "preview.cap.conhost": "<strong>Classic Windows Console (<code>conhost.exe</code>)</strong> — Left: Windows default / Right: saeot (variable weight + cell-fitted color emoji)",
      "preview.settingsLabel": "Live Settings Window",
      "preview.cap.settingsKo": "Korean UI — live Light/Dark preview, pixel/hinting/EBDT mirror controls, compatibility failure alerts, and User Terms.",
      "preview.cap.settingsEn": "English UI — switch languages on the fly with live preview, diagnostic alerts, and User Terms.",
      "spec.title": "Design &amp; Compatibility Goal",
      "spec.1.k": "Compatibility Goal",
      "spec.1.v": "Our goal is <strong>stable operation across all Windows programs</strong> except protected system and security processes that must not be touched. Chrome/Edge CIG-protected renderers are never bypassed; they are tuned via official OS paths (<code>Avalon.Graphics</code> + EBDT mirrors).",
      "spec.2.k": "Diagnostic Log &amp; Alerts",
      "spec.2.v": "Attachment/rendering traces are written to <code>saeot_diag.jsonl</code>, while problem events (warnings, errors, faults) are isolated in <code>saeot_errors.jsonl</code>. Failures surface immediately in the tray and the Settings Diagnostic Inspector with plain-language error code explanations. Nothing is uploaded automatically.",
      "spec.3.k": "Pixel Controls &amp; Footprint",
      "spec.3.v": "Switch Grayscale, LCD (RGB/BGR), Aliased, hinting, subpixel phases, and EBDT bitmap bypass live. Event-driven attachment and static linking (<code>/MT</code>) keep external DLL dependencies at zero.",
      "spec.4.k": "Instant Recovery",
      "spec.4.v": "No OS files are altered. Press <code>Ctrl+Alt+Shift+F12</code>, run <code>saeot_cli stop</code>, or boot into Windows Safe Mode to return to native Windows fonts immediately.",
      "dl.title": "Download Experimental Version",
      "dl.loading": "Checking GitHub Releases...",
      "dl.rec": "Recommended",
      "dl.x64.desc": "For 64-bit Intel/AMD Windows 11 PCs (includes 32-bit WoW64 helper)",
      "dl.arm64.desc": "Native ARM64 build for Snapdragon X and Surface Pro devices",
      "dl.x86.desc": "Standalone 32-bit x86 package for legacy testing",
      "dl.btn": "Download",
      "dl.all": "All releases &amp; changelog ↗",
      "cli.summary": "CLI commands &amp; build from source",
      "terms.title": "Experimental Version Notice &amp; User Terms",
      "terms.where": "Also accessible via <code>saeot_cli terms</code> and the Settings window.",
      "terms.1.t": "Experimental Version Status",
      "terms.1.b": "saeot is currently distributed as an <strong>Experimental Version</strong> while system and third-party application compatibility is actively investigated and resolved.",
      "terms.2.t": "Compatibility Risks &amp; Stability Goal",
      "terms.2.b": "Various applications may fail to launch, crash, or display incorrect text rendering while using this version. The project's goal is stable operation across all programs except mandatory-excluded system and security processes that must remain untouched.",
      "terms.3.t": "Local Diagnostic Logging &amp; User Alerts",
      "terms.3.b": "To diagnose compatibility issues, rendering traces are logged locally to <code>%ProgramData%\\saeot\\logs\\saeot_diag.jsonl</code> and warnings/errors/faults are separated into <code>%ProgramData%\\saeot\\logs\\saeot_errors.jsonl</code> (or <code>%LOCALAPPDATA%\\saeot\\logs\\</code> when restricted). Logs store technical details such as process name, path, architecture, and error codes; nothing is sent over the network. Failures are surfaced in the Settings window and tray, and can be inspected or cleared anytime via <code>saeot_cli logs clear</code>.",
      "terms.4.t": "Instant Recovery &amp; Disclaimer",
      "terms.4.b": "Press <code>Ctrl+Alt+Shift+F12</code>, run <code>saeot_cli stop</code>, or use Windows Safe Mode to restore native Windows rendering immediately. This software is provided AS-IS without warranty; the authors are not liable for malfunction or data loss from experimental use.",
      "terms.5.t": "Implicit Agreement",
      "terms.5.b": "By downloading, installing, running, or using this experimental version, you <strong>implicitly agree</strong> to all terms above, including compatibility risks and local diagnostic logging. If you do not agree, stop using saeot and uninstall it (<code>saeot_cli uninstall</code>)."
    }
  };

  let currentLang = (navigator.language || "").toLowerCase().startsWith("ko") ? "ko" : "en";
  let currentShotLang = currentLang;
  let currentTheme = window.matchMedia && window.matchMedia("(prefers-color-scheme: dark)").matches ? "dark" : "light";
  let latestRelease = null;

  function formatBytes(bytes) {
    if (!bytes) return "";
    const mb = bytes / (1024 * 1024);
    return mb >= 1 ? `${mb.toFixed(2)} MB` : `${(bytes / 1024).toFixed(0)} KB`;
  }

  function updateReleaseLabels() {
    const badge = document.getElementById("releaseBadge");
    const meta = document.getElementById("releaseMeta");
    const tag = latestRelease ? latestRelease.tag : "v1.4.12";
    const expPrefix = currentLang === "ko" ? "실험적 버전" : "Experimental";

    if (badge) {
      badge.textContent = `${expPrefix} · ${tag}`;
    }
    if (meta && latestRelease) {
      meta.removeAttribute("data-i18n");
      meta.textContent = currentLang === "ko"
        ? `최신 빌드: ${latestRelease.tag} (${latestRelease.date})`
        : `Latest build: ${latestRelease.tag} (${latestRelease.date})`;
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
      const capKey = currentShotLang === "en" ? "preview.cap.settingsEn" : "preview.cap.settingsKo";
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
    updateReleaseLabels();
  }

  function applyTheme(theme) {
    currentTheme = theme;
    document.documentElement.setAttribute("data-theme", theme);
    const btn = document.getElementById("themeToggle");
    if (btn) btn.textContent = theme === "dark" ? "Light" : "Dark";
  }

  async function loadGitHubData() {
    try {
      const repoRes = await fetch(REPO_API);
      if (repoRes.ok) {
        const repo = await repoRes.json();
        const starLink = document.getElementById("repoStarLink");
        if (starLink && typeof repo.stargazers_count === "number") {
          starLink.textContent = `GitHub ★ ${repo.stargazers_count.toLocaleString()}`;
        }
      }
    } catch (_) {}

    try {
      const relRes = await fetch(`${REPO_API}/releases`);
      if (relRes.ok) {
        const releases = await relRes.json();
        const latest = releases[0];
        if (latest) {
          latestRelease = {
            tag: latest.tag_name,
            date: (latest.published_at || "").slice(0, 10)
          };
          updateReleaseLabels();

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
