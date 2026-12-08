(() => {
  const OWNER = "sky923";
  const REPO  = "saeot";
  const REPO_API = `https://api.github.com/repos/${OWNER}/${REPO}`;

  const I18N = {
    ko: {
      "nav.downloads": "다운로드",
      "nav.features": "주요 기능",
      "nav.stars": "스타 추이",
      "nav.quickstart": "빌드 · 설치",
      "hero.title": "Windows 11에 macOS의 선명한<br />타이포그래피와 컬러 이모지를 입히다",
      "hero.subtitle": "<strong>새옷 (saeot)</strong>은 ClearType을 완전히 배제한 FreeType 2.13.3 기반 macOS CoreGraphics/CoreText 렌더링 엔진입니다. 그레이스케일·LCD RGB/BGR·힌팅 등 필수 픽셀 옵션과 레거시 타이틀바 풀컬러 이모지를 유휴 CPU 0%로 제공합니다.",
      "hero.cta.download": "미리 릴리스 다운로드",
      "hero.cta.github": "GitHub 저장소 보기",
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
      "feat.1.d": "그레이스케일(권장), 서브픽셀 LCD RGB/BGR, Aliased 1-bit, 힌팅(없음/약하게/표준), 서브픽셀 위치(1~8단계), LCD 필터를 실시간 전환합니다.",
      "feat.2.t": "전 계층 UI + 타이틀바 컬러 이모지",
      "feat.2.d": "DirectWrite, Direct2D 1.1+, GDI, Uniscribe, GDI+와 레거시 Win32 타이틀바까지 COLRv1/sbix/CBDT 풀컬러 이모지를 지원합니다.",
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
      "nav.downloads": "Downloads",
      "nav.features": "Features",
      "nav.stars": "Star History",
      "nav.quickstart": "Build & Install",
      "hero.title": "Bring macOS Typography &amp;<br />Full-Color Emojis to Windows 11",
      "hero.subtitle": "<strong>saeot (새옷)</strong> replaces Windows ClearType with an ultra-lightweight FreeType 2.13.3 macOS CoreGraphics/CoreText rendering pipeline — featuring Grayscale, LCD RGB/BGR, Hinting, Legacy Titlebar Color Emojis, and 0% idle CPU.",
      "hero.cta.download": "Download Pre-Release",
      "hero.cta.github": "View on GitHub",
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
      "feat.1.d": "Switch live between Grayscale (recommended), Subpixel LCD RGB/BGR, Aliased 1-bit, Hinting (None/Light/Normal), Subpixel Positioning (1–8 phases), and LCD Filters.",
      "feat.2.t": "Full UI Coverage + Titlebar Color Emojis",
      "feat.2.d": "DirectWrite, Direct2D 1.1+, GDI, Uniscribe, GDI+, and legacy Win32 title bars all render vibrant COLRv1/sbix/CBDT color emojis.",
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
  let currentTheme = window.matchMedia && window.matchMedia("(prefers-color-scheme: dark)").matches ? "dark" : "light";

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
          if (meta) {
            const dateStr = (latest.published_at || "").slice(0, 10);
            meta.textContent = currentLang === "ko"
              ? `최신 배포: ${latest.name || latest.tag_name} (${dateStr}) · Windows 11 x64 / ARM64 / x86`
              : `Latest Build: ${latest.name || latest.tag_name} (${dateStr}) · Windows 11 x64 / ARM64 / x86`;
          }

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

  document.getElementById("langToggle")?.addEventListener("click", () => {
    applyLanguage(currentLang === "ko" ? "en" : "ko");
  });
  document.getElementById("themeToggle")?.addEventListener("click", () => {
    applyTheme(currentTheme === "dark" ? "light" : "dark");
  });

  applyLanguage(currentLang);
  applyTheme(currentTheme);
  loadGitHubData();
})();
