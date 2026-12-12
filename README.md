# 새옷 (saeot) — Windows 11용 초경량 macOS 폰트 & 컬러 이모지 엔진

<p align="center">
  <a href="https://sky923.github.io/saeot/"><img src="https://img.shields.io/badge/Website-sky923.github.io%2Fsaeot-10b981?style=flat-square" alt="Website" /></a>
  <a href="https://github.com/sky923/saeot/releases"><img src="https://img.shields.io/github/v/release/sky923/saeot?include_prereleases&style=flat-square&color=d97706&label=Experimental" alt="Experimental Version" /></a>
  <a href="https://github.com/sky923/saeot/stargazers"><img src="https://img.shields.io/github/stars/sky923/saeot?style=flat-square" alt="GitHub Stars" /></a>
  <img src="https://img.shields.io/badge/Windows%2011-x64%20%7C%20x86%20%7C%20ARM64-0078d4?style=flat-square" alt="Windows 11 x64 x86 ARM64" />
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-MIT%20(FTL%20%2B%20BSD--2--Clause)-blue?style=flat-square" alt="License" /></a>
  <img src="https://img.shields.io/badge/i18n-한국어%20%7C%20English%20%7C%20Extensible-6366f1?style=flat-square" alt="Multilanguage" />
</p>

**새옷 (`saeot`)**은 Windows 11의 기본 ClearType을 대체하여 **FreeType 2.13.3** 기반의 **macOS CoreGraphics / CoreText 렌더링 파이프라인**을 구현하고, **GDI · Uniscribe · DirectWrite · Direct2D 1.1+ · GDI+ · Windows 기본 콘솔(`conhost.exe`의 `cmd`/`pwsh`) · 레거시 Win32 타이틀바**까지 Windows 11의 모든 UI에 macOS 폰트 품질과 풀컬러 이모지를 실시간 적용하는 초경량 오픈소스 엔진입니다.

- **공식 배포 페이지 (GitHub Pages)**: https://sky923.github.io/saeot/
- **실험적 버전 다운로드 (x64 / ARM64 / x86)**: https://github.com/sky923/saeot/releases

> **실험적 버전(Experimental Version) 안내 및 사용자 약관**  
> 새옷은 현재 호환성을 집중 개선 중인 **실험적 버전**입니다. 사용 중 일부 프로그램에서 실행 실패나 비정상 렌더링이 발생할 수 있으며, 커널·보안·시스템 보호 등 건드리면 안 되는 필수 제외 대상을 제외한 **모든 프로그램에서 안정적으로 동작하는 것**을 목표로 합니다.  
> 호환성 문제 해결을 위해 프로세스 렌더링 시도 이벤트는 로컬 전체 진단 로그(`%ProgramData%\saeot\logs\saeot_diag.jsonl`)에, 경고·오류·예외 등 **문제가 발생한 내역은 별도의 오류 전용 로그(`%ProgramData%\saeot\logs\saeot_errors.jsonl`)**에 분리 기록되며(외부 자동 전송 없음), 실패가 감지되면 설정 창과 트레이에서 즉시 알려줍니다. 본 실험적 버전을 설치·실행·사용할 경우 위 사항 및 사용자 약관(`saeot_cli terms` 또는 설정 창 **[사용자 약관...]**)에 **암묵적으로 동의**한 것으로 간주됩니다.

---

## 주요 특징

- **Windows 11 x64 · x86 · ARM64 네이티브 지원**
  - x86/x64(MinHook) 및 **ARM64 네이티브 인라인 트램펄린 훅 엔진**(`src/hook/arm64_hook.cpp`) 탑재 — 모든 아키텍처에서 외부 런타임 DLL 의존성 **0개**(`/MT` 정적 링크)
- **모든 Windows 11 UI 전 계층 커버리지**
  - **DirectWrite (`dwrite.dll` · `DWriteCore.dll`) + Direct2D 1.1+ & Chrome · Edge · WebView2 · QtWebEngine (Skia · CIG) 지원**: `IDWriteFactory/1/2/3` (`SHARED`/`ISOLATED` + `DWriteCoreCreateFactory` 동시 프로빙, `CreateGlyphRunAnalysis`, 모든 `CreateRenderingParams`/`CreateMonitorRenderingParams`), `IDWriteFontFace/1/2/3` (`GetRecommendedRenderingMode` + `CreateFontFaceFromHdc` 선행 프로빙), `IDWriteBitmapRenderTarget::DrawGlyphRun` (GDI-Interop · RichEdit · Office · Scintilla), `ID2D1DeviceContext`/`SetTextAntialiasMode` 후킹으로 WinUI 3, Windows App SDK, 탐색기, 메모장, 터미널, 설정, Firefox, Chrome, Edge, WebView2, VS Code, Electron, Qt 5/6(P4V·P4Merge 등) 전면 지원
  - **앱 이름 하드코딩 없는 일반화 자동 탐지 & 조기 주입 (PE 서브시스템 · 모듈 분류 · `CreateProcess` `QueueUserAPC`)**: 실행 파일의 PE 헤더(`IMAGE_SUBSYSTEM_WINDOWS_GUI` vs `CUI`)와 로드된 렌더링 프레임워크 모듈(GDI/DirectWrite/DWriteCore/Direct2D/GDI+/Qt/Chromium·Skia/WPF/Java/FreeType/GTK·Flutter)을 런타임에 일반화 판별합니다. 이미 후킹된 부모 프로세스(`explorer.exe`, `p4v.exe`, IDE 등)가 실행하는 GUI 자식 프로세스(`p4merge.exe` 등 고속 기동 도구)는 `WinMain`/`QApplication` 실행 **이전**에 `QueueUserAPC(LoadLibraryW)`로 선행 주입하고, CLI 부모(`git`/`p4`/`pwsh`)에서 실행된 GUI 앱도 500ms 델타 스윕·손자 포함 프로세스 트리 탐색·지수 백오프 및 일괄 훅 활성화(`MH_ApplyQueued`, ~1~2ms)로 글리프 캐시 레이스 없이 자동 적용합니다.
  - **Chrome · Edge · WebView2 · QtWebEngine/CEF (Skia · CIG) 통합 보정**: `GetProcessMitigationPolicy`로 Windows 커널 CIG(`MicrosoftSignedOnly`)가 적용된 웹페이지 렌더러를 안전하게 건너뛰어 탭 크래시(`STATUS_INVALID_IMAGE_HASH`)를 예방하고(`saeot_cli status`에 `Chromium CIG: N개 렌더러 보호됨` 표시), 비-CIG 브라우저 UI·WebView2·Electron·QtWebEngine·CEF 자식 렌더러는 로드된 런타임 모듈·export 시그니처(`GetHandleVerifier`/`IsSandboxedProcess`)로 일반화 식별해 LPAC(`S-1-15-2-2`) ACL + 다중 VTable/합성 이탤릭(`m21`) 지원 FreeType 훅으로 직접 렌더링하며, CIG 보호 웹페이지 탭에는 모니터별 `HKCU\Software\Microsoft\Avalon.Graphics\<DISPLAY*>` (`GammaLevel`, `EnhancedContrastLevel`, `GrayscaleEnhancedContrastLevel`, `ClearTypeLevel`, `PixelStructure`)를 macOS 단조 가중치로 실시간 동기화(무손실 백업/복원 포함)합니다.
  - **GDI · Uniscribe · GDI+ · Qt / CAD / OpenGL · Windows 기본 콘솔(`conhost.exe` `cmd`/`pwsh`)**: `gdi32`/`gdi32full` (`ExtTextOutW/A`, `TextOutW/A`, `PolyTextOutW`, `ScriptTextOut`, **`GetGlyphOutlineW/A`** [`GGO_GRAY8/4/2_BITMAP`·`GGO_BITMAP`·`MAT2`], **`GM_ADVANCED` `XFORM` 스케일/기울임/서브픽셀 및 `lfWidth != 0` 지원**, 가변 폰트 `wght` 축 자동 적용, `GetTextFaceW` 논리 폰트 치환 해소 및 54바이트 `'head'` 메타 2차 캐시) 및 `GdipDrawString`(`StringFormat` 단일행 포함) / `GdipSetTextRenderingHint`, `LoadLibraryExW` + **`ntdll!LdrRegisterDllNotification`** 지연 로드 후킹, `WM_FONTCHANGE` 캐시 무효화, 자동 CJK 폴백, 한글 TTC 정확 매칭
  - **Windows 콘솔 호스트(`conhost.exe`) `cmd` · `pwsh` macOS 폰트 & 풀컬러 이모지 (v1.4.9)**: `ConsoleWindowClass` 스레드 창 열거로 Windows의 콘솔 클라이언트 PID 스푸핑을 우회해 **화면에 표시된 콘솔 창만 선별 인젝션**(백그라운드 헤드리스 ConPTY `conhost.exe`/`OpenConsole.exe`는 미주입 유지). 고정폭 콘솔 셀(`lpDx`) 비율 맞춤 컬러 이모지 스케일링·`seguiemj.ttf` 제로카피 매핑·가변 폰트 `wght`(`Cascadia Mono Light` 등) 적용으로 `cmd`/`pwsh`에서도 한글·영문·일반/밀집/ZWJ·스킨톤 컬러 이모지까지 선명하게 출력
  - **레거시 Win32 타이틀바 컬러 이모지 & macOS 폰트**: `WTNCA_NODRAWCAPTION` + 클릭-투과 프리멀티플라이드 ARGB 레이어드 오버레이로 네이티브 크롬을 100% 유지하면서 풀컬러 `COLRv1`/`sbix`/`CBDT` 이모지 렌더링
- **필수 픽셀 렌더링 옵션 & 설정 영구 저장 · 기본값 복원**
  - **픽셀 모드**: `그레이스케일 (권장)` · `서브픽셀 LCD (RGB)` · `서브픽셀 LCD (BGR)` · `픽셀 선명 (Aliased 1-bit)`
  - **힌팅 / 서브픽셀 / LCD 필터 / EBDT 무시(Chrome·Edge CIG 포함)**: 힌팅(`없음`/`약하게`/`표준`), 서브픽셀 위치(`1`/`2`/`4`/`8`단계), LCD 필터(`약하게`/`표준`/`없음`), 라이트/다크 대비 슬라이더, **EBDT 내장 비트맵 무시(`IgnoreEmbeddedBitmaps`, 기본 켜짐)** — `C:\Windows\Fonts` 원본을 수정하지 않고 설치된 모든 EBDT 폰트의 미러 캐시(`%ProgramData%\saeot\ebdt_cache\`)를 자동 생성·검증해 GDI/DirectWrite뿐 아니라 **Chrome·Edge CIG 보호 렌더러**까지 부드러운 벡터 아웃라인으로 렌더링(컬러 이모지 `CBDT`/`COLR`/`sbix` 보존, 설정 창 및 CLI에 **실시간 폰트별 미러 유효 상태 인디케이터 + 미러 갱신 버튼** 제공)
  - **영구 저장 & 기본값 복원**: 모든 설정이 `%LOCALAPPDATA%\saeot\saeot.ini`에 자동 저장되어 재실행 후에도 유지되며, 설정 창/트레이 메뉴/CLI(`saeot_cli reset`)에서 원클릭으로 기본값 복원 가능
- **확장형 다국어 (i18n)**
  - **한국어(`ko`)**와 **영어(`en`)**를 기본 내장하며, [`lang/`](lang/README.md) 폴더에 UTF-8 `.lang` 파일을 추가하면 **재컴파일 없이** 새로운 언어를 즉시 선택 가능
- **해상도·DPI 변경 완벽 대응 & 초경량 안전 설계**
  - DirectWrite `(origin * m + d) * pixelsPerDip` 정밀 보정, 분수 X/Y 서브픽셀 `+1px` 자리올림, `PhysicalToLogicalPointForPerMonitorDPI` 타이틀바 좌표 변환, `WM_DISPLAYCHANGE` 전역 `displayEpoch` 캐시 무효화
  - OS 제로 카피 파일 매핑 폰트 공유(사설 RAM 90%+ 절감), `SetWinEventHook` 이벤트 기반 인젝션(**유휴 CPU 0.00%**), TLS/로더 훅 전역 `GetLastError()` 무결성 보존(`LastErrorGuard`, `SystemSettings.exe` 등 UWP/WinUI 호환), **`Ctrl + Alt + Shift + F12`** 0.001초 긴급 복구

---

## 빠른 시작: Clone & 빌드 (Windows 11 x86 / x64 / ARM64)

```powershell
# 1. 저장소 복제 (서브모듈 포함)
git clone --recursive https://github.com/sky923/saeot.git
cd saeot

# 2. Windows 11 빌드 환경 점검 (누락된 x64/x86/ARM64 도구 자동 설치는 -InstallMissing 추가)
pwsh -NoProfile -ExecutionPolicy Bypass -File .\scripts\setup-build-env.ps1

# 3. x64 · x86 · ARM64 빌드 및 배포 ZIP 산출물 생성 [일반 권한]
pwsh -NoProfile -ExecutionPolicy Bypass -File .\scripts\build.ps1 -Config Release -Arch all -Package

# 4. 197항목 자동화 검증 스위트 실행 [일반 권한]
.\dist\saeot_tests.exe

# 5. 설치 및 자동 시작 등록 [★ 관리자 권한 PowerShell 권장]
pwsh -NoProfile -ExecutionPolicy Bypass -File .\scripts\install.ps1
```

---

## 명령어 및 실행 권한 안내

| 작업 | 명령어 | 권장 실행 권한 | 설명 |
|---|---|---|---|
| **환경 점검** | `pwsh -File .\scripts\setup-build-env.ps1` | 일반 권한 *(설치 시 관리자)* | Windows 11 x86/x64/ARM64 빌드 도구 점검 및 구성 |
| **빌드 & 패키징** | `pwsh -File .\scripts\build.ps1 -Arch all -Package` | **일반 권한** | x64/x86/ARM64 빌드 및 `dist\releases\*.zip` + `SHA256SUMS.txt` 생성 |
| **테스트** | `.\dist\saeot_tests.exe` | **일반 권한** | 197항목 자동 검증 + 시각 비교 이미지 생성 |
| **설치 (자동 시작)** | `pwsh -File .\scripts\install.ps1` | **★ 관리자 권한 권장** | WinUI/UWP·작업 표시줄·관리자 앱까지 100% 적용 + 최고 권한 등록 |
| **켜기 / 끄기** | `.\dist\saeot_cli.exe on` / `off` | 일반 *(전체 UI는 관리자 권장)* | macOS 폰트 활성화 또는 즉시 Windows 기본 전환 (상태 저장) |
| **상태 확인 / 앱 진단** | `saeot_cli status` / `saeot_cli diagnose [필터]` | **일반 권한** | 활성 상태·권한·진단 실패 감지 여부·EBDT 미러·CIG 현황 및 앱별 엔진/훅 상태 진단 |
| **진단 로그 / 사용자 약관** | `saeot_cli logs [clear]` / `saeot_cli terms` | **일반 권한** | 별도 오류 전용 로그(`saeot_errors.jsonl`) 쉬운 원인·오류 코드 해설 조회·초기화 및 실험적 버전 사용자 약관 전문 확인 |
| **스타일 / 픽셀 / EBDT** | `saeot_cli style sequoia` / `saeot_cli pixel grayscale` / `saeot_cli ebdt on\|off\|list\|cache\|refresh` | **일반 권한** | 프리셋, 픽셀 모드(`grayscale`\|`rgb`\|`bgr`\|`aliased`)·`hinting`·`subpixel`·`lcdfilter`, 시스템 EBDT 폰트 미러 상태·전체 캐싱·갱신 및 무시 설정 |
| **언어 / 기본값** | `saeot_cli lang ko` / `saeot_cli reset` | **일반 권한** | 표시 언어 변경(`auto`\|`ko`\|`en`\|외부팩) 및 폰트 설정 기본값 복원 |
| **설정 창** | `.\dist\saeot_cli.exe gui` | **일반 권한** | Per-Monitor DPI v2 상태 배너 · 실시간 미리보기 · 픽셀 옵션 · 전용 EBDT 미러/진단 로그 검사 창 · 사용자 약관 |
| **완전 중지/제거** | `saeot_cli stop` / `.\scripts\uninstall.ps1` | **★ 관리자 권한 권장** | 백그라운드 엔진 완전 종료 · 자동 시작 해제 · Windows 순정 복원 |
| **긴급 복구** | `Ctrl + Alt + Shift + F12` 또는 `.\scripts\restore-native.ps1` | **일반 권한** | 바이너리 없이도 100% Windows 11 순정 상태로 즉시 복원 |

---

## Windows 브라우저별 적용 범위 및 선택 가이드

| 브라우저 / 앱 | UI (탭·주소창·메뉴) | 웹페이지 본문 | 비고 |
|---|---|---|---|
| **Firefox** *(웹 100% FreeType 권장)* | **FreeType 직접 적용** | **FreeType 100% 직접 적용** | 무힌팅·스템 다크닝·모든 슬라이더/픽셀 옵션이 웹 본문까지 100% 반영 |
| **Chrome · Edge · WebView2** | **FreeType 직접 적용** | **`Avalon.Graphics` 감마·대비 동기화 + EBDT 제거 미러 공급** | Windows 커널 CIG(`MicrosoftSignedOnly`)로 보호된 웹 렌더러는 DLL 미주입 대신 시스템 감마·대비 보정 및 브라우저 `DWriteFontProxy` 미러 리다이렉션으로 EBDT 내장 비트맵 무시 완벽 적용 |
| **Electron 앱** *(VS Code·Discord 등)* | **FreeType 직접 적용** | **FreeType 100% 직접 적용** | 비-CIG 렌더러까지 자동 탐지·적용 |
| **Qt · QtWebEngine · 고속 기동 GUI 앱** *(P4V·P4Merge·OBS·Wireshark·VirtualBox·VLC·Qt Creator 등)* | **FreeType 100% 직접 적용** | **FreeType 100% 직접 적용** | `CreateProcess` `QueueUserAPC` 조기 주입(첫 프레임 전 후킹)·PE/모듈 일반화 탐지·`GetGlyphOutlineW/A`·`GM_ADVANCED` `XFORM`·`LdrRegisterDllNotification` 전이 후킹 *(단, `-platform windows:fontengine=freetype` 등 자체 내장 래스터라이저 강제 시 제외)* |
| **Windows 기본 콘솔 (`conhost.exe` · `cmd` / `pwsh`)** | **FreeType + 풀컬러 이모지 직접 적용** | **가시 콘솔 창만 선별 적용** | `EnumThreadWindows` 기반 가시 `ConsoleWindowClass` 선별 인젝션(헤드리스 ConPTY 미간섭), `Cascadia Mono Light` 등 가변 폰트 `wght` 및 고정폭 셀 맞춤 `COLRv1`/`sbix` 풀컬러 이모지 출력 |

> **왜 Chrome·Edge 웹페이지 탭에는 `Chromium CIG`가 표시되나요?**  
> Windows 커널의 `MicrosoftSignedOnly` 정책은 일반 EV 코드 서명·Microsoft Store 서명·WHQL 드라이버 서명으로 통과할 수 없는 OS 보안 경계입니다. `saeot`는 보안을 우회하지 않고 `Avalon.Graphics` 공식 경로로 보정하며, 웹페이지 본문까지 100% FreeType 렌더링이 필요한 경우 **Firefox** 사용을 권장합니다. 자세한 내용은 [Windows 브라우저 선택 가이드](docs/05-build-and-deployment.md#6-windows-브라우저-선택-및-렌더링-적용-범위-가이드)를 참고하세요.

---

## Star History

<a href="https://star-history.com/#sky923/saeot&Date">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="https://api.star-history.com/svg?repos=sky923/saeot&type=Date&theme=dark" />
    <source media="(prefers-color-scheme: light)" srcset="https://api.star-history.com/svg?repos=sky923/saeot&type=Date" />
    <img alt="Star History Chart" src="https://api.star-history.com/svg?repos=sky923/saeot&type=Date" />
  </picture>
</a>

---

## 상세 문서 목차

1. [01-architecture.md](docs/01-architecture.md) — 전체 시스템 아키텍처, 모듈 구조 및 공유 메모리 IPC 설계
2. [02-macos-rendering-spec.md](docs/02-macos-rendering-spec.md) — macOS CoreGraphics/CoreText vs ClearType 비교 및 픽셀 렌더링 명세
3. [03-windows-font-apis.md](docs/03-windows-font-apis.md) — GDI, Uniscribe, DirectWrite, Direct2D, GDI+ 후킹 상세
4. [04-safety-and-recovery.md](docs/04-safety-and-recovery.md) — 7단계 안전 장치, SEH 서킷 브레이커, 워치독 및 순정 복구 가이드
5. [05-build-and-deployment.md](docs/05-build-and-deployment.md) — x86/x64/ARM64 빌드 환경, 배포 패키지, CLI 사용법, 트러블슈팅
6. [06-changelog-and-worklog.md](docs/06-changelog-and-worklog.md) — 전체 개발 작업 내역 및 테스트 검증 결과 기록
7. [07-color-emoji-rendering.md](docs/07-color-emoji-rendering.md) — macOS 스타일 컬러 이모지(COLRv1/COLRv0/sbix/CBDT) 및 레거시 타이틀바 렌더링 명세
8. [lang/README.md](lang/README.md) — 다국어 언어팩 추가 및 번역 가이드

---

## 라이선스 및 오픈소스 고지 (License & Third-Party Notices)

- **새옷 (`saeot`) 소스코드**: [MIT License](LICENSE)
- **서드파티 구성요소 및 전문 고지**: [THIRD_PARTY_LICENSES.txt](THIRD_PARTY_LICENSES.txt)
  - **FreeType 2.13.3**: **The FreeType Project License (FTL)** 선택 (이중 라이선스 FTL / GPLv2+ 중 MIT 호환 허용적 라이선스인 FTL 채택)
    > Portions of this software are copyright © 2024 The FreeType Project (www.freetype.org). All rights reserved.
  - **MinHook v1.3.4 & HDE 32/64** *(x86/x64 빌드)*: **BSD 2-Clause License**
  - **ARM64 인라인 훅 백엔드** (`src/hook/arm64_hook.cpp`): **MIT License** (자체 구현, 외부 의존성 0개)
