#include "saeot_i18n.h"
#include "saeot_config.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <fstream>
#include <mutex>
#include <unordered_map>

namespace saeot::i18n {

namespace {

using StringMap = std::unordered_map<std::string, std::wstring>;

struct LoadedLanguage {
    LanguageDescriptor desc;
    StringMap strings;
};

std::mutex g_i18nMutex;
bool g_initialized = false;
std::wstring g_langPref = L"auto";
std::wstring g_activeCode = L"ko";
std::unordered_map<std::wstring, LoadedLanguage> g_languages;

std::wstring ToLowerW(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) {
        return static_cast<wchar_t>(towlower(c));
    });
    return s;
}

std::wstring Utf8ToWide(const std::string& u8) {
    if (u8.empty()) return {};
    int needed = MultiByteToWideChar(CP_UTF8, 0, u8.data(), static_cast<int>(u8.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, u8.data(), static_cast<int>(u8.size()), out.data(), needed);
    return out;
}

std::string TrimAscii(const std::string& s) {
    size_t b = 0;
    while (b < s.size() && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n')) ++b;
    size_t e = s.size();
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n')) --e;
    return s.substr(b, e - b);
}

std::wstring UnescapeValue(const std::wstring& s) {
    std::wstring out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == L'\\' && i + 1 < s.size()) {
            wchar_t n = s[i + 1];
            if (n == L'n') { out.push_back(L'\n'); ++i; continue; }
            if (n == L't') { out.push_back(L'\t'); ++i; continue; }
            if (n == L'\\') { out.push_back(L'\\'); ++i; continue; }
        }
        out.push_back(s[i]);
    }
    return out;
}

void PopulateBuiltInKorean(StringMap& m) {
    m["app.name"]               = L"새옷 (saeot)";
    m["app.title"]              = L"새옷 (saeot) — macOS 폰트 엔진";
    m["app.title.active"]       = L"새옷 (saeot) [활성 · %s] — macOS 폰트 엔진";
    m["app.title.inactive"]     = L"새옷 (saeot) [비활성 · Windows 기본] — macOS 폰트 엔진";
    m["app.title.stopped"]      = L"새옷 (saeot) [엔진 미실행] — macOS 폰트 엔진";
    m["lang.auto"]              = L"자동 (시스템 언어)";

    // Presets
    m["preset.sequoia"]         = L"macOS Sequoia (권장 · 균형)";
    m["preset.light"]           = L"macOS Light (4K/HiDPI · 선명)";
    m["preset.strong"]          = L"macOS Strong (FHD · 진하게)";
    m["preset.classic"]         = L"macOS Classic (Light LCD)";
    m["preset.custom"]          = L"사용자 지정 (Custom)";

    // Pixel modes
    m["pixel.grayscale"]        = L"그레이스케일 (Grayscale · 권장)";
    m["pixel.rgb"]              = L"서브픽셀 LCD (RGB)";
    m["pixel.bgr"]              = L"서브픽셀 LCD (BGR)";
    m["pixel.aliased"]          = L"픽셀 선명 (Aliased 1-bit)";
    m["pixel.native"]           = L"Windows 기본 (비활성)";

    // Hinting
    m["hinting.none"]           = L"없음 (macOS 무힌팅 · 권장)";
    m["hinting.light"]          = L"약하게 (Light · 수직 정렬)";
    m["hinting.normal"]         = L"표준 (Normal · 픽셀 맞춤)";

    // Subpixel positioning
    m["subpixel.1"]             = L"1px (정수 픽셀 스냅)";
    m["subpixel.2"]             = L"1/2px (2단계)";
    m["subpixel.4"]             = L"1/4px (macOS 기본 권장)";
    m["subpixel.8"]             = L"1/8px (초정밀)";

    // LCD filter
    m["lcdfilter.light"]        = L"약하게 (Light · 권장)";
    m["lcdfilter.default"]      = L"표준 (Default · 선명)";
    m["lcdfilter.none"]         = L"없음 (None · 원시)";

    // Tray tips & balloons
    m["tray.tip.active"]        = L"새옷 (saeot) ● 활성 (%s) | %s";
    m["tray.tip.inactive"]      = L"새옷 (saeot) ○ 비활성 — Windows 기본 폰트";
    m["tray.tip.stopped"]       = L"새옷 (saeot) ⚠ 중지됨 — 클릭하여 macOS 폰트 켜기";
    m["tray.priv.admin"]        = L"관리자";
    m["tray.priv.user"]         = L"일반 권한";
    m["tray.priv.admin_full"]   = L"관리자 (전체 UI)";
    m["tray.priv.user_short"]   = L"일반 사용자";

    m["balloon.active.title"]   = L"새옷 (saeot) 활성화됨";
    m["balloon.active.admin"]   = L"관리자 권한으로 모든 Windows 11 UI에 macOS 폰트가 적용됩니다.";
    m["balloon.active.user"]    = L"일반 권한으로 실행 중입니다. 전체 UI(WinUI/관리자 앱) 적용은 관리자 권한 실행을 권장합니다.";
    m["balloon.off.title"]      = L"새옷 (saeot) 꺼짐 (Windows 기본)";
    m["balloon.off.msg"]        = L"Windows 기본 폰트 렌더링으로 전환되었습니다.";
    m["balloon.kill.title"]     = L"새옷 (saeot) 긴급 복구 완료";
    m["balloon.kill.msg"]       = L"즉시 Windows 기본 폰트로 복귀했습니다. 트레이에서 언제든 다시 켤 수 있습니다.";
    m["balloon.reset.title"]    = L"기본값으로 초기화 완료";
    m["balloon.reset.msg"]      = L"모든 폰트·픽셀 렌더링 설정이 기본값(macOS Sequoia · 그레이스케일)으로 복원되었습니다.";
    m["balloon.saved.title"]    = L"설정 저장 및 적용 완료";
    m["balloon.saved.msg"]      = L"현재 폰트 설정이 저장되어 다시 실행해도 그대로 유지됩니다.";
    m["balloon.ebdt_refreshed.title"] = L"EBDT 미러 캐시 갱신 완료";
    m["balloon.ebdt_refreshed.msg"]   = L"설치된 시스템 EBDT 폰트 미러 %zu/%zu개가 최신 상태로 갱신·검증되었습니다.";

    // Tray Menu
    m["menu.status.active"]     = L"● 활성: 새옷 (%s)";
    m["menu.status.inactive"]   = L"○ 비활성: Windows 기본 폰트";
    m["menu.status.stopped"]    = L"⚠ 중지됨: 백그라운드 엔진 미실행";
    m["menu.toggle.off"]        = L"새옷 끄기 (Windows 기본)";
    m["menu.toggle.on"]         = L"새옷 켜기 (macOS 폰트)";
    m["menu.open_settings"]     = L"설정 및 미리보기 열기...";
    m["menu.style"]             = L"스타일 선택";
    m["menu.pixel"]             = L"픽셀 모드";
    m["menu.reset"]             = L"폰트 설정 기본값으로 되돌리기";
    m["menu.emergency"]         = L"긴급 복구 (Ctrl+Alt+Shift+F12)";
    m["menu.stop_all"]          = L"새옷 완전 중지";
    m["menu.exit_tray"]         = L"트레이 아이콘만 닫기";

    // GUI Control Panel
    m["gui.banner.active"]      = L"새옷 (saeot) macOS 폰트 활성화됨";
    m["gui.banner.inactive"]    = L"비활성 — Windows 기본 폰트 사용 중";
    m["gui.banner.stopped"]     = L"백그라운드 엔진 미실행 — 아래 버튼을 눌러 시작하세요";
    m["gui.sub.active"]         = L"픽셀: %s   |   권한: %s   |   적용 앱: %ld개";
    m["gui.sub.inactive"]       = L"엔진 대기 중 (%s)   |   언제든 0.001초 즉시 전환 가능";
    m["gui.sub.stopped"]        = L"전체 UI(작업 표시줄·WinUI·관리자 앱) 적용을 위해 관리자 권한 설치(install.ps1)를 권장합니다.";
    m["gui.preview.title"]      = L"새옷 실시간 미리보기 (라이트 / 다크 + 픽셀 옵션 반영)";
    m["gui.lbl.style"]          = L"렌더링 스타일:";
    m["gui.lbl.pixel"]          = L"픽셀 모드:";
    m["gui.lbl.hinting"]        = L"힌팅 (픽셀 정렬):";
    m["gui.lbl.subpixel"]       = L"서브픽셀 위치:";
    m["gui.lbl.lcdfilter"]      = L"LCD 필터:";
    m["gui.lbl.language"]       = L"언어 (Language):";
    m["gui.chk.color_emoji"]    = L"컬러 이모지 적용";
    m["gui.chk.titlebar_emoji"] = L"레거시 타이틀바 컬러 이모지";
    m["gui.chk.ignore_ebdt"]    = L"EBDT 내장 비트맵 무시 (윤곽선)";
    m["gui.ebdt.btn_refresh"]   = L"미러 갱신";
    m["gui.ebdt.btn_status"]    = L"폰트별 미러 확인...";
    m["gui.ebdt.ind_valid_active"] = L"EBDT 미러 유효 · 활성 (%zu/%zu 캐시 검증됨) — 폰트별 미러 선택 유효";
    m["gui.ebdt.ind_valid_hits"]   = L"EBDT 미러 유효 · 활성 (%zu/%zu 캐시 검증됨 | Edge/Chrome 미러 선택 %lld회)";
    m["gui.ebdt.ind_warn"]         = L"EBDT 미러 점검 필요 (%zu/%zu 유효) — 오른쪽 버튼으로 전체 캐싱";
    m["gui.ebdt.ind_standby"]      = L"EBDT 미러 대기 (%zu/%zu 캐시됨) — EBDT 무시를 켜면 폰트별 미러 자동 선택";
    m["gui.ebdt.ind_empty"]        = L"시스템 EBDT 내장 비트맵 폰트 없음 (0개)";
    m["gui.ebdt.dlg_title"]        = L"새옷 (saeot) — 폰트별 EBDT 미러 상태 확인";
    m["gui.ebdt.dlg_hdr_active"]   = L"● 상태: 유효 · 활성 (EBDT 무시 켜짐 — 폰트별 미러 선택 동작 중)\n";
    m["gui.ebdt.dlg_hdr_standby"]  = L"○ 상태: 대기 (EBDT 무시 꺼짐 — 원본 시스템 폰트 사용 중)\n";
    m["gui.ebdt.dlg_hdr_warn"]     = L"▲ 상태: 일부 미러 점검 필요\n";
    m["gui.ebdt.dlg_meta"]         = L"설치된 EBDT 폰트: %zu개  |  검증된 미러: %zu/%zu개  |  Edge/Chrome 미러 선택: %lld회\n\n";
    m["gui.ebdt.row_active"]       = L"● [미러 유효·선택됨]";
    m["gui.ebdt.row_standby"]      = L"○ [미러 캐시됨·대기]";
    m["gui.ebdt.row_invalid"]      = L"✗ [미러 누락/오류]";
    m["gui.sld.stem"]           = L"획 굵기 (Stem): %.2f";
    m["gui.sld.gamma"]          = L"감마 (Gamma): %.2f";
    m["gui.sld.contrast"]       = L"라이트 대비: %.2f";
    m["gui.sld.dark_contrast"]  = L"다크 대비: %.2f";
    m["gui.btn.turn_off"]       = L"새옷 끄기 (Windows 기본)";
    m["gui.btn.turn_on"]        = L"새옷 켜기 (macOS 폰트)";
    m["gui.btn.start_on"]       = L"엔진 시작 및 새옷 켜기";
    m["gui.btn.apply"]          = L"설정 저장 및 적용";
    m["gui.btn.reset"]          = L"기본값 복원";
    m["gui.btn.revert"]         = L"긴급 복구";
    m["gui.footer"]             = L"긴급 복구: Ctrl+Alt+Shift+F12  |  트레이 색상: 초록(활성)·회색(비활성)·주황(중지)  |  설정 자동 저장";

    // CLI
    m["cli.banner"]             = L"  새옷 (saeot) v%s — Windows 11용 macOS 폰트 & 컬러 이모지 컨트롤러";
    m["cli.priv.admin"]         = L"[관리자 권한] — 전체 Windows 11 UI 적용 및 최고 권한 설치 가능";
    m["cli.priv.user"]          = L"[일반 사용자 권한] — 일반 앱 제어 가능 (전체 UI/자동 시작 등록은 관리자 권한 권장)";
    m["cli.priv.line"]          = L"  현재 터미널 권한: %s\n";
    m["cli.usage.cmds"]         =
        L"\n[주요 명령어]\n"
        L"  saeot_cli on                새옷 켜기 (엔진 자동 시작)               [일반 / 전체 UI는 관리자 권장]\n"
        L"  saeot_cli off               Windows 기본 폰트로 즉시 전환 (대기)     [일반 권한]\n"
        L"  saeot_cli status            현재 활성 상태 · 권한 · 설정 확인        [일반 권한]\n"
        L"  saeot_cli style <이름>      스타일: sequoia|light|strong|classic     [일반 권한]\n"
        L"  saeot_cli pixel <모드>      픽셀 모드: grayscale|rgb|bgr|aliased     [일반 권한]\n"
        L"  saeot_cli hinting <모드>    힌팅 정렬: none|light|normal             [일반 권한]\n"
        L"  saeot_cli subpixel <단계>   서브픽셀 위치: 1|2|4|8                   [일반 권한]\n"
        L"  saeot_cli lcdfilter <모드>  LCD 필터: light|default|none             [일반 권한]\n"
        L"  saeot_cli ebdt <옵션>       EBDT 무시: on|off|list|cache|refresh     [일반 권한]\n"
        L"  saeot_cli diagnose [필터]   실행 중 앱별 서브시스템·엔진·훅 상태 진단 [일반 권한]\n"
        L"  saeot_cli lang <코드>       언어 변경: auto|ko|en|(lang/*.lang)      [일반 권한]\n"
        L"  saeot_cli reset             폰트 설정을 기본값으로 되돌리기          [일반 권한]\n"
        L"  saeot_cli gui               설정 및 실시간 미리보기 창 열기          [일반 권한]\n"
        L"  saeot_cli stop              새옷 완전 중지 및 Windows 기본 복구      [일반 / 관리자 앱 중지 시 관리자]\n"
        L"\n[설치 / 제거 (부팅 시 자동 실행)]\n"
        L"  saeot_cli install           부팅 시 자동 실행 등록 + 즉시 시작       [★ 관리자 권한 권장]\n"
        L"  saeot_cli uninstall         자동 실행 해제 + 완전 중지 + 순정 복구   [★ 관리자 권한 권장]\n"
        L"\n[권한 및 긴급 복구 안내]\n"
        L"  • 관리자 권한 설치 시 작업 표시줄·탐색기·WinUI/UWP·관리자 앱까지 100%% 적용됩니다.\n"
        L"  • 모든 설정은 사용자 폴더에 저장되어 재실행 후에도 그대로 유지됩니다.\n"
        L"  • 긴급 복구 단축키: Ctrl + Alt + Shift + F12\n\n";
    m["cli.status.hdr"]         = L"\n[새옷 (saeot) 상태]\n";
    m["cli.status.stopped"]     = L"  동작 상태:      ○ 중지됨 (Windows 기본 폰트 렌더링)\n";
    m["cli.status.cfg"]         = L"  설정 파일:      %s\n";
    m["cli.status.lang"]        = L"  표시 언어:      %s (활성: %s)\n";
    m["cli.status.hint_on"]     = L"  안내:           'saeot_cli on'으로 즉시 켤 수 있습니다.\n\n";
    m["cli.status.active_val"]  = L"● 활성 (macOS FreeType 적용 중)";
    m["cli.status.inactive_val"]= L"○ 비활성 (Windows 기본 폰트 대기 중)";
    m["cli.status.state"]       = L"  동작 상태:      %s\n";
    m["cli.status.priv"]        = L"  엔진 권한:      %s (IPC: %s)\n";
    m["cli.status.priv_admin"]  = L"관리자 권한 (전체 UI + WinUI/UWP/관리자 앱 적용)";
    m["cli.status.priv_user"]   = L"일반 권한 (일부 시스템/관리자 앱 제한 — 관리자 권한 재실행 권장)";
    m["cli.status.style"]       = L"  스타일:         %s\n";
    m["cli.status.pixel"]       = L"  픽셀 옵션:      %s | 힌팅: %s | 서브픽셀: 1/%upx | LCD필터: %s\n";
    m["cli.status.titlebar"]    = L"  타이틀바 이모지:%s\n";
    m["cli.status.tb_on"]       = L" 켜짐 (레거시 창 컬러 이모지 지원)";
    m["cli.status.tb_off"]      = L" 꺼짐";
    m["cli.status.ebdt"]        = L"  EBDT 무시:      %s\n";
    m["cli.status.ebdt_on"]     = L"켜짐 (내장 비트맵 무시 · 부드러운 윤곽선 렌더링)";
    m["cli.status.ebdt_off"]    = L"꺼짐 (폰트 내장 비트맵 스트라이크 사용)";
    m["cli.status.ebdt_mirror_valid"]   = L"  EBDT 미러:      ● 유효 · 폰트별 미러 선택 활성 (%zu/%zu 캐시 검증됨 | Edge/Chrome 선택 %lld회)\n";
    m["cli.status.ebdt_mirror_warn"]    = L"  EBDT 미러:      ▲ 점검 필요 (%zu/%zu 유효 — 'saeot_cli ebdt cache'로 전체 캐싱)\n";
    m["cli.status.ebdt_mirror_standby"] = L"  EBDT 미러:      ○ 대기 (%zu/%zu 캐시됨 — EBDT 무시 꺼짐, 원본 폰트 사용)\n";
    m["cli.status.ebdt_mirror_empty"]   = L"  EBDT 미러:      — 시스템 EBDT 폰트 없음 (0개)\n";
    m["cli.status.procs"]       = L"  적용 프로세스:  %ld개 (서비스 PID %ld / 트레이 PID %ld)\n";
    m["cli.status.cig"]         = L"  Chromium CIG:   %ld개 렌더러 보호됨 (Avalon.Graphics macOS 감마·대비 자동 동기화)\n";
    m["cli.status.stats"]       = L"  렌더링 통계:    글리프 %lld회 (GDI %lld / DirectWrite %lld / 안전 폴백 %lld)\n";
    m["cli.status.tuning"]      = L"  세부 수치:      획 보정 %.2f | 감마 %.2f | 라이트 대비 %.2f | 다크 대비 %.2f\n\n";
    m["cli.msg.on"]             = L"[saeot] ● 새옷 macOS 폰트 렌더링이 활성화되었습니다.\n";
    m["cli.msg.on_user_warn"]   = L"  [안내] 일반 권한으로 실행 중입니다. WinUI/UWP·관리자 앱까지 적용하려면 관리자 PowerShell에서 'saeot_cli install'을 실행하세요.\n";
    m["cli.msg.off"]            = L"[saeot] ○ 비활성화 완료 — 즉시 Windows 기본 폰트로 전환되었습니다.\n";
    m["cli.msg.stop"]           = L"[saeot] ■ 완전 중지 완료 — Windows 11 기본 폰트 렌더링이 복원되었습니다.\n";
    m["cli.msg.reset"]          = L"[saeot] ↺ 모든 폰트·픽셀 설정이 기본값(macOS Sequoia · 그레이스케일)으로 복원 및 저장되었습니다.\n";
    m["cli.msg.style_ok"]       = L"[saeot] 스타일 저장 및 적용 완료: %s\n";
    m["cli.msg.style_err"]      = L"[오류] 알 수 없는 스타일 '%s' (사용 가능: sequoia | light | strong | classic)\n";
    m["cli.msg.pixel_ok"]       = L"[saeot] 픽셀 모드 저장 및 적용 완료: %s\n";
    m["cli.msg.pixel_err"]      = L"[오류] 알 수 없는 픽셀 모드 '%s' (사용 가능: grayscale | rgb | bgr | aliased)\n";
    m["cli.msg.hint_ok"]        = L"[saeot] 힌팅 모드 저장 및 적용 완료: %s\n";
    m["cli.msg.hint_err"]       = L"[오류] 알 수 없는 힌팅 모드 '%s' (사용 가능: none | light | normal)\n";
    m["cli.msg.sub_ok"]         = L"[saeot] 서브픽셀 정밀도 저장 및 적용 완료: 1/%upx\n";
    m["cli.msg.sub_err"]        = L"[오류] 알 수 없는 서브픽셀 단계 '%s' (사용 가능: 1 | 2 | 4 | 8)\n";
    m["cli.msg.lcd_ok"]         = L"[saeot] LCD 필터 저장 및 적용 완료: %s\n";
    m["cli.msg.lcd_err"]        = L"[오류] 알 수 없는 LCD 필터 '%s' (사용 가능: light | default | none)\n";
    m["cli.msg.ebdt_ok_on"]     = L"[saeot] EBDT 내장 비트맵 무시 활성화 — 모든 EBDT 폰트를 부드러운 macOS 윤곽선으로 렌더링합니다.\n";
    m["cli.msg.ebdt_ok_off"]    = L"[saeot] EBDT 내장 비트맵 무시 해제 — 일치하는 크기에서 폰트 내장 비트맵 스트라이크를 사용합니다.\n";
    m["cli.msg.ebdt_err"]       = L"[오류] 알 수 없는 EBDT 옵션 '%s' (사용 가능: on | off | list | cache | refresh)\n";
    m["cli.msg.ebdt_cache_ok"]  = L"[saeot] ● 시스템 EBDT 폰트 전체 캐싱 및 검증 완료: %zu/%zu개 미러 유효\n";
    m["cli.msg.ebdt_list_hdr"]  = L"\n[시스템에 설치된 EBDT/EBLC 내장 비트맵 폰트: %zu개 | 미러 캐시: %zu/%zu 유효]\n";
    m["cli.msg.ebdt_list_empty"]= L"  (EBDT 내장 비트맵 테이블이 포함된 설치 폰트가 없습니다.)\n\n";
    m["cli.msg.lang_ok"]        = L"[saeot] 언어 설정 저장 완료: %s (활성 언어: %s)\n";
    m["cli.msg.install_user"]   = L"\n[권한 안내] 일반 사용자 권한으로 설치 중입니다. 전체 Windows 11 UI 적용은 관리자 PowerShell 실행을 권장합니다.\n\n";
    m["cli.msg.install_admin"]  = L"[saeot] ★ 관리자 권한 자동 실행 작업 등록 완료 (Task Scheduler /RL HIGHEST: %d/%d).\n";
    m["cli.msg.install_hkcu"]   = L"[saeot] 일반 권한 자동 실행 등록 완료 (HKCU\\Run).\n";
    m["cli.msg.install_done"]   = L"[saeot] ● 설치 및 시작 완료! 트레이 아이콘이 초록색이면 활성화 상태입니다. (긴급 복구: Ctrl+Alt+Shift+F12)\n";
    m["cli.msg.uninstall_user"] = L"[권한 안내] 일반 권한으로 제거 중입니다. 관리자 자동 실행 작업 삭제는 관리자 PowerShell 실행을 권장합니다.\n";
    m["cli.msg.uninstall_done"] = L"[saeot] ✓ 완전 제거 및 Windows 11 기본 폰트 복원 완료.\n";
    m["cli.msg.unknown_cmd"]    = L"[오류] 알 수 없는 명령어 '%s'. 'saeot_cli help'로 사용법을 확인하세요.\n";
}

void PopulateBuiltInEnglish(StringMap& m) {
    m["app.name"]               = L"saeot (새옷)";
    m["app.title"]              = L"saeot — macOS Font Rendering Engine";
    m["app.title.active"]       = L"saeot [Active · %s] — macOS Font Engine";
    m["app.title.inactive"]     = L"saeot [Paused · Windows Native] — macOS Font Engine";
    m["app.title.stopped"]      = L"saeot [Engine Stopped] — macOS Font Engine";
    m["lang.auto"]              = L"Auto (System Language)";

    // Presets
    m["preset.sequoia"]         = L"macOS Sequoia (Recommended · Balanced)";
    m["preset.light"]           = L"macOS Light (4K/HiDPI · Crisp)";
    m["preset.strong"]          = L"macOS Strong (1080p · Bold)";
    m["preset.classic"]         = L"macOS Classic (Light LCD)";
    m["preset.custom"]          = L"Custom";

    // Pixel modes
    m["pixel.grayscale"]        = L"Grayscale (Recommended · 0% Fringing)";
    m["pixel.rgb"]              = L"Subpixel LCD (RGB)";
    m["pixel.bgr"]              = L"Subpixel LCD (BGR)";
    m["pixel.aliased"]          = L"Aliased 1-bit (Crisp Pixel)";
    m["pixel.native"]           = L"Windows Native (Bypass)";

    // Hinting
    m["hinting.none"]           = L"None (macOS Unhinted · Recommended)";
    m["hinting.light"]          = L"Light (Vertical Grid-Fit)";
    m["hinting.normal"]         = L"Normal (Full Pixel Grid-Fit)";

    // Subpixel positioning
    m["subpixel.1"]             = L"1px (Integer Pixel Snap)";
    m["subpixel.2"]             = L"1/2px (2 Phases)";
    m["subpixel.4"]             = L"1/4px (macOS Default)";
    m["subpixel.8"]             = L"1/8px (Ultra-Fine)";

    // LCD filter
    m["lcdfilter.light"]        = L"Light (Recommended · Soft)";
    m["lcdfilter.default"]      = L"Default (Balanced 5-tap)";
    m["lcdfilter.none"]         = L"None (Raw Subpixel)";

    // Tray tips & balloons
    m["tray.tip.active"]        = L"saeot ● Active (%s) | %s";
    m["tray.tip.inactive"]      = L"saeot ○ Paused — Windows Native Fonts";
    m["tray.tip.stopped"]       = L"saeot ⚠ Stopped — Click to enable macOS fonts";
    m["tray.priv.admin"]        = L"Admin";
    m["tray.priv.user"]         = L"Standard User";
    m["tray.priv.admin_full"]   = L"Administrator (Full UI)";
    m["tray.priv.user_short"]   = L"Standard User";

    m["balloon.active.title"]   = L"saeot Enabled";
    m["balloon.active.admin"]   = L"macOS font rendering is active across all Windows 11 UI (Admin mode).";
    m["balloon.active.user"]    = L"Running as Standard User. Run install.ps1 as Administrator for WinUI/UWP & elevated apps.";
    m["balloon.off.title"]      = L"saeot Paused (Windows Native)";
    m["balloon.off.msg"]        = L"Switched immediately to Windows native font rendering.";
    m["balloon.kill.title"]     = L"saeot Emergency Recovery Complete";
    m["balloon.kill.msg"]       = L"Restored Windows native fonts immediately. Re-enable anytime from the tray.";
    m["balloon.reset.title"]    = L"Settings Reset to Defaults";
    m["balloon.reset.msg"]      = L"All font & pixel rendering options have been restored to factory defaults (macOS Sequoia · Grayscale).";
    m["balloon.saved.title"]    = L"Settings Saved & Applied";
    m["balloon.saved.msg"]      = L"Your font settings have been saved and will persist across restarts.";
    m["balloon.ebdt_refreshed.title"] = L"EBDT Mirror Cache Refreshed";
    m["balloon.ebdt_refreshed.msg"]   = L"Rebuilt and verified %zu/%zu installed EBDT font mirrors cleanly.";

    // Tray Menu
    m["menu.status.active"]     = L"● Active: saeot (%s)";
    m["menu.status.inactive"]   = L"○ Paused: Windows Native Fonts";
    m["menu.status.stopped"]    = L"⚠ Stopped: Background Engine Not Running";
    m["menu.toggle.off"]        = L"Pause saeot (Windows Native)";
    m["menu.toggle.on"]         = L"Enable saeot (macOS Fonts)";
    m["menu.open_settings"]     = L"Open Settings & Live Preview...";
    m["menu.style"]             = L"Style Preset";
    m["menu.pixel"]             = L"Pixel Mode";
    m["menu.reset"]             = L"Reset Font Settings to Defaults";
    m["menu.emergency"]         = L"Emergency Revert (Ctrl+Alt+Shift+F12)";
    m["menu.stop_all"]          = L"Stop saeot Completely";
    m["menu.exit_tray"]         = L"Close Tray Icon Only";

    // GUI Control Panel
    m["gui.banner.active"]      = L"saeot macOS Font Rendering Active";
    m["gui.banner.inactive"]    = L"Paused — Using Windows Native Fonts";
    m["gui.banner.stopped"]     = L"Background Engine Stopped — Click below to start";
    m["gui.sub.active"]         = L"Pixel: %s   |   Privilege: %s   |   Apps: %ld";
    m["gui.sub.inactive"]       = L"Engine Standby (%s)   |   Instant 0.001s switch anytime";
    m["gui.sub.stopped"]        = L"Administrator install (install.ps1) is recommended for full Windows 11 UI coverage.";
    m["gui.preview.title"]      = L"saeot Live Preview (Light / Dark + Pixel Options)";
    m["gui.lbl.style"]          = L"Style Preset:";
    m["gui.lbl.pixel"]          = L"Pixel Mode:";
    m["gui.lbl.hinting"]        = L"Hinting (Grid-Fit):";
    m["gui.lbl.subpixel"]       = L"Subpixel Pos:";
    m["gui.lbl.lcdfilter"]      = L"LCD Filter:";
    m["gui.lbl.language"]       = L"Language:";
    m["gui.chk.color_emoji"]    = L"Enable Color Emoji";
    m["gui.chk.titlebar_emoji"] = L"Legacy Titlebar Color Emoji";
    m["gui.chk.ignore_ebdt"]    = L"Ignore EBDT Bitmaps (Outlines)";
    m["gui.ebdt.btn_refresh"]   = L"Refresh Mirrors";
    m["gui.ebdt.btn_status"]    = L"Per-Font Mirrors...";
    m["gui.ebdt.ind_valid_active"] = L"EBDT Mirrors Valid · Active (%zu/%zu verified) — Per-font mirror selection active";
    m["gui.ebdt.ind_valid_hits"]   = L"EBDT Mirrors Valid · Active (%zu/%zu verified | Edge/Chrome mirror hits: %lld)";
    m["gui.ebdt.ind_warn"]         = L"EBDT Mirrors Need Check (%zu/%zu valid) — Click right to cache all";
    m["gui.ebdt.ind_standby"]      = L"EBDT Mirrors Standby (%zu/%zu cached) — Enable Ignore EBDT for per-font mirrors";
    m["gui.ebdt.ind_empty"]        = L"No installed EBDT embedded bitmap fonts detected (0)";
    m["gui.ebdt.dlg_title"]        = L"saeot — Per-Font EBDT Mirror Status";
    m["gui.ebdt.dlg_hdr_active"]   = L"● Status: VALID · ACTIVE (Ignore EBDT ON — Per-font mirror selection active)\n";
    m["gui.ebdt.dlg_hdr_standby"]  = L"○ Status: STANDBY (Ignore EBDT OFF — Using original system fonts)\n";
    m["gui.ebdt.dlg_hdr_warn"]     = L"▲ Status: ATTENTION REQUIRED (Some mirrors missing/invalid)\n";
    m["gui.ebdt.dlg_meta"]         = L"Installed EBDT fonts: %zu  |  Verified mirrors: %zu/%zu  |  Edge/Chrome mirror hits: %lld\n\n";
    m["gui.ebdt.row_active"]       = L"● [Mirror Valid·Active]";
    m["gui.ebdt.row_standby"]      = L"○ [Mirror Cached·Standby]";
    m["gui.ebdt.row_invalid"]      = L"✗ [Mirror Missing/Invalid]";
    m["gui.sld.stem"]           = L"Stem Darkening: %.2f";
    m["gui.sld.gamma"]          = L"Gamma: %.2f";
    m["gui.sld.contrast"]       = L"Light Contrast: %.2f";
    m["gui.sld.dark_contrast"]  = L"Dark Contrast: %.2f";
    m["gui.btn.turn_off"]       = L"Pause saeot (Windows Native)";
    m["gui.btn.turn_on"]        = L"Enable saeot (macOS Fonts)";
    m["gui.btn.start_on"]       = L"Start Engine & Enable saeot";
    m["gui.btn.apply"]          = L"Save & Apply";
    m["gui.btn.reset"]          = L"Reset Defaults";
    m["gui.btn.revert"]         = L"Emergency Revert";
    m["gui.footer"]             = L"Emergency Revert: Ctrl+Alt+Shift+F12  |  Tray: Green(Active)·Gray(Paused)·Amber(Stopped)  |  Auto-Saved";

    // CLI
    m["cli.banner"]             = L"  saeot (새옷) v%s — macOS Font Rendering & Color Emoji Controller for Windows 11";
    m["cli.priv.admin"]         = L"[Administrator] — Full Windows 11 UI coverage & elevated startup install available";
    m["cli.priv.user"]          = L"[Standard User] — Desktop app control ready (Admin recommended for WinUI/UWP & install)";
    m["cli.priv.line"]          = L"  Terminal Privilege: %s\n";
    m["cli.usage.cmds"]         =
        L"\n[Commands]\n"
        L"  saeot_cli on                Enable saeot (auto-starts engine)        [User / Admin recommended]\n"
        L"  saeot_cli off               Pause & switch to Windows native fonts   [Standard User]\n"
        L"  saeot_cli status            Show status, privilege & pixel settings  [Standard User]\n"
        L"  saeot_cli style <name>      Preset: sequoia|light|strong|classic     [Standard User]\n"
        L"  saeot_cli pixel <mode>      Pixel: grayscale|rgb|bgr|aliased         [Standard User]\n"
        L"  saeot_cli hinting <mode>    Hinting: none|light|normal               [Standard User]\n"
        L"  saeot_cli subpixel <n>      Subpixel positioning: 1|2|4|8            [Standard User]\n"
        L"  saeot_cli lcdfilter <mode>  LCD filter: light|default|none           [Standard User]\n"
        L"  saeot_cli ebdt <opt>        Ignore EBDT: on|off|list|cache|refresh   [Standard User]\n"
        L"  saeot_cli diagnose [filter] Inspect app subsystem, engines & hook    [Standard User]\n"
        L"  saeot_cli lang <code>       Language: auto|ko|en|(lang/*.lang)       [Standard User]\n"
        L"  saeot_cli reset             Reset all font settings to defaults      [Standard User]\n"
        L"  saeot_cli gui               Open settings & live preview window      [Standard User]\n"
        L"  saeot_cli stop              Stop saeot completely & restore native   [User / Admin if elevated]\n"
        L"\n[Install / Uninstall (Auto-Start)]\n"
        L"  saeot_cli install           Register startup task & start            [★ Admin Recommended]\n"
        L"  saeot_cli uninstall         Remove startup task & restore native     [★ Admin Recommended]\n"
        L"\n[Notes]\n"
        L"  • Settings are saved automatically and persist across restarts.\n"
        L"  • Emergency Revert Hotkey: Ctrl + Alt + Shift + F12\n\n";
    m["cli.status.hdr"]         = L"\n[saeot Status]\n";
    m["cli.status.stopped"]     = L"  Status:         ○ Stopped (Windows Native Font Rendering)\n";
    m["cli.status.cfg"]         = L"  Config File:    %s\n";
    m["cli.status.lang"]        = L"  Language:       %s (Active: %s)\n";
    m["cli.status.hint_on"]     = L"  Tip:            Run 'saeot_cli on' to enable immediately.\n\n";
    m["cli.status.active_val"]  = L"● Active (macOS FreeType Rendering)";
    m["cli.status.inactive_val"]= L"○ Paused (Windows Native Standby)";
    m["cli.status.state"]       = L"  Status:         %s\n";
    m["cli.status.priv"]        = L"  Engine Rights:  %s (IPC: %s)\n";
    m["cli.status.priv_admin"]  = L"Administrator (Full UI + WinUI/UWP/Admin Apps)";
    m["cli.status.priv_user"]   = L"Standard User (Some UWP/Admin apps restricted — Admin recommended)";
    m["cli.status.style"]       = L"  Style Preset:   %s\n";
    m["cli.status.pixel"]       = L"  Pixel Options:  %s | Hinting: %s | Subpixel: 1/%upx | LCD Filter: %s\n";
    m["cli.status.titlebar"]    = L"  Titlebar Emoji: %s\n";
    m["cli.status.tb_on"]       = L"Enabled (Legacy Win32 color emoji overlay)";
    m["cli.status.tb_off"]      = L"Disabled";
    m["cli.status.ebdt"]        = L"  Ignore EBDT:    %s\n";
    m["cli.status.ebdt_on"]     = L"Enabled (Ignore embedded bitmaps · smooth vector outlines)";
    m["cli.status.ebdt_off"]    = L"Disabled (Use embedded bitmap strikes when present)";
    m["cli.status.ebdt_mirror_valid"]   = L"  EBDT Mirrors:   ● Valid · Per-font mirror active (%zu/%zu cached & verified | Edge/Chrome hits: %lld)\n";
    m["cli.status.ebdt_mirror_warn"]    = L"  EBDT Mirrors:   ▲ Attention (%zu/%zu valid — run 'saeot_cli ebdt cache')\n";
    m["cli.status.ebdt_mirror_standby"] = L"  EBDT Mirrors:   ○ Standby (%zu/%zu cached — Ignore EBDT OFF, using original fonts)\n";
    m["cli.status.ebdt_mirror_empty"]   = L"  EBDT Mirrors:   — No installed EBDT fonts (0)\n";
    m["cli.status.procs"]       = L"  Hooked Apps:    %ld (Service PID %ld / Tray PID %ld)\n";
    m["cli.status.cig"]         = L"  Chromium CIG:   %ld protected renderer(s) (macOS Avalon.Graphics contrast/gamma synced)\n";
    m["cli.status.stats"]       = L"  Telemetry:      %lld glyphs (GDI %lld / DirectWrite %lld / Safe Fallbacks %lld)\n";
    m["cli.status.tuning"]      = L"  Tuning:         Stem %.2f | Gamma %.2f | Light Contrast %.2f | Dark Contrast %.2f\n\n";
    m["cli.msg.on"]             = L"[saeot] ● macOS font rendering enabled.\n";
    m["cli.msg.on_user_warn"]   = L"  [Note] Running as Standard User. For WinUI/UWP & elevated apps, run 'saeot_cli install' in an Admin PowerShell.\n";
    m["cli.msg.off"]            = L"[saeot] ○ Paused — switched immediately to Windows native fonts.\n";
    m["cli.msg.stop"]           = L"[saeot] ■ Stopped completely — Windows 11 native font rendering restored.\n";
    m["cli.msg.reset"]          = L"[saeot] ↺ All font & pixel settings reset to factory defaults (macOS Sequoia · Grayscale) and saved.\n";
    m["cli.msg.style_ok"]       = L"[saeot] Style preset saved & applied: %s\n";
    m["cli.msg.style_err"]      = L"[Error] Unknown style '%s' (available: sequoia | light | strong | classic)\n";
    m["cli.msg.pixel_ok"]       = L"[saeot] Pixel mode saved & applied: %s\n";
    m["cli.msg.pixel_err"]      = L"[Error] Unknown pixel mode '%s' (available: grayscale | rgb | bgr | aliased)\n";
    m["cli.msg.hint_ok"]        = L"[saeot] Hinting mode saved & applied: %s\n";
    m["cli.msg.hint_err"]       = L"[Error] Unknown hinting mode '%s' (available: none | light | normal)\n";
    m["cli.msg.sub_ok"]         = L"[saeot] Subpixel positioning saved & applied: 1/%upx\n";
    m["cli.msg.sub_err"]        = L"[Error] Unknown subpixel phase '%s' (available: 1 | 2 | 4 | 8)\n";
    m["cli.msg.lcd_ok"]         = L"[saeot] LCD filter saved & applied: %s\n";
    m["cli.msg.lcd_err"]        = L"[Error] Unknown LCD filter '%s' (available: light | default | none)\n";
    m["cli.msg.ebdt_ok_on"]     = L"[saeot] Ignore EBDT bitmaps enabled — rendering smooth macOS outlines for all EBDT fonts.\n";
    m["cli.msg.ebdt_ok_off"]    = L"[saeot] Ignore EBDT bitmaps disabled — embedded bitmap strikes will be used at matching sizes.\n";
    m["cli.msg.ebdt_err"]       = L"[Error] Unknown EBDT option '%s' (available: on | off | list | cache | refresh)\n";
    m["cli.msg.ebdt_cache_ok"]  = L"[saeot] ● Cached & verified all installed system EBDT fonts: %zu/%zu mirrors valid\n";
    m["cli.msg.ebdt_list_hdr"]  = L"\n[Installed System/User EBDT/EBLC Fonts: %zu | Mirror Cache: %zu/%zu valid]\n";
    m["cli.msg.ebdt_list_empty"]= L"  (No installed fonts with EBDT embedded bitmap tables found.)\n\n";
    m["cli.msg.lang_ok"]        = L"[saeot] Language saved: %s (Active: %s)\n";
    m["cli.msg.install_user"]   = L"\n[Privilege Note] Installing as Standard User. Run in an Admin PowerShell for full Windows 11 UI coverage.\n\n";
    m["cli.msg.install_admin"]  = L"[saeot] ★ Registered elevated startup tasks (Task Scheduler /RL HIGHEST: %d/%d).\n";
    m["cli.msg.install_hkcu"]   = L"[saeot] Registered user startup entry (HKCU\\Run).\n";
    m["cli.msg.install_done"]   = L"[saeot] ● Installed & started! Green tray icon means active. (Emergency Revert: Ctrl+Alt+Shift+F12)\n";
    m["cli.msg.uninstall_user"] = L"[Privilege Note] Uninstalling as Standard User. Run as Admin to remove elevated scheduled tasks.\n";
    m["cli.msg.uninstall_done"] = L"[saeot] ✓ Uninstalled completely and restored Windows 11 native fonts.\n";
    m["cli.msg.unknown_cmd"]    = L"[Error] Unknown command '%s'. Run 'saeot_cli help' for usage.\n";
}

bool LoadLanguageFileLocked(const std::wstring& filePath) {
    std::ifstream ifs(filePath, std::ios::binary);
    if (!ifs.is_open()) return false;

    StringMap parsed;
    std::string line;
    bool firstLine = true;
    while (std::getline(ifs, line)) {
        if (firstLine) {
            firstLine = false;
            // Strip UTF-8 BOM if present
            if (line.size() >= 3 &&
                static_cast<uint8_t>(line[0]) == 0xEF &&
                static_cast<uint8_t>(line[1]) == 0xBB &&
                static_cast<uint8_t>(line[2]) == 0xBF) {
                line.erase(0, 3);
            }
        }
        std::string trimmed = TrimAscii(line);
        if (trimmed.empty() || trimmed[0] == '#' || trimmed[0] == ';') continue;
        size_t eq = trimmed.find('=');
        if (eq == std::string::npos || eq == 0) continue;
        std::string key = TrimAscii(trimmed.substr(0, eq));
        std::string valUtf8 = trimmed.substr(eq + 1);
        // Strip leading single space after '=' if present, keep trailing formatting if intentional
        if (!valUtf8.empty() && valUtf8.back() == '\r') valUtf8.pop_back();
        if (!key.empty()) {
            parsed[key] = UnescapeValue(Utf8ToWide(valUtf8));
        }
    }

    // Derive language code from meta.code or filename stem (e.g. "ja.lang" -> "ja")
    std::wstring code;
    auto itCode = parsed.find("meta.code");
    if (itCode != parsed.end() && !itCode->second.empty()) {
        code = ToLowerW(itCode->second);
    } else {
        size_t slash = filePath.find_last_of(L"\\/");
        std::wstring fname = (slash == std::wstring::npos) ? filePath : filePath.substr(slash + 1);
        size_t dot = fname.find_last_of(L'.');
        code = ToLowerW(dot == std::wstring::npos ? fname : fname.substr(0, dot));
    }
    if (code.empty()) return false;

    std::wstring displayName = code;
    auto itName = parsed.find("meta.name");
    if (itName != parsed.end() && !itName->second.empty()) {
        displayName = itName->second;
    }

    auto& entry = g_languages[code];
    entry.desc.code = code;
    if (entry.desc.displayName.empty() || !displayName.empty()) {
        entry.desc.displayName = displayName;
    }
    entry.desc.external = true;
    for (auto& kv : parsed) {
        if (kv.first == "meta.code" || kv.first == "meta.name") continue;
        entry.strings[kv.first] = std::move(kv.second);
    }
    return true;
}

void ScanLangDirLocked(const std::wstring& dir) {
    if (dir.empty()) return;
    WIN32_FIND_DATAW fd{};
    HANDLE hFind = FindFirstFileW((dir + L"\\*.lang").c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) return;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
            LoadLanguageFileLocked(dir + L"\\" + fd.cFileName);
        }
    } while (FindNextFileW(hFind, &fd));
    FindClose(hFind);
}

std::wstring DetectSystemLanguageLocked() {
    LANGID lid = GetUserDefaultUILanguage();
    WORD primary = PRIMARYLANGID(lid);
    if (primary == LANG_KOREAN) return L"ko";
    if (primary == LANG_JAPANESE && g_languages.count(L"ja")) return L"ja";
    if (primary == LANG_CHINESE) {
        if (SUBLANGID(lid) == SUBLANG_CHINESE_TRADITIONAL && g_languages.count(L"zh-tw")) return L"zh-tw";
        if (g_languages.count(L"zh-cn")) return L"zh-cn";
        if (g_languages.count(L"zh")) return L"zh";
    }
    if (primary == LANG_GERMAN && g_languages.count(L"de")) return L"de";
    if (primary == LANG_FRENCH && g_languages.count(L"fr")) return L"fr";
    if (primary == LANG_SPANISH && g_languages.count(L"es")) return L"es";
    return L"en";
}

void EnsureInitializedLocked() {
    if (g_initialized) return;
    g_initialized = true;

    LoadedLanguage ko;
    ko.desc = { L"ko", L"한국어 (Korean)", false };
    PopulateBuiltInKorean(ko.strings);
    g_languages[L"ko"] = std::move(ko);

    LoadedLanguage en;
    en.desc = { L"en", L"English", false };
    PopulateBuiltInEnglish(en.strings);
    g_languages[L"en"] = std::move(en);

    // Discover external language packs (allows adding any new language without recompiling!)
    std::wstring exeDir = GetExecutableDirectory();
    ScanLangDirLocked(exeDir + L"\\lang");
    ScanLangDirLocked(exeDir + L"\\..\\lang");
    ScanLangDirLocked(GetSaeotDataDir() + L"\\lang");
    ScanLangDirLocked(GetSaeotUserDataDir() + L"\\lang");

    g_activeCode = DetectSystemLanguageLocked();
}

} // namespace

void Initialize() {
    std::lock_guard<std::mutex> lock(g_i18nMutex);
    EnsureInitializedLocked();
}

void ReloadExternalLanguages() {
    std::lock_guard<std::mutex> lock(g_i18nMutex);
    EnsureInitializedLocked();
    std::wstring exeDir = GetExecutableDirectory();
    ScanLangDirLocked(exeDir + L"\\lang");
    ScanLangDirLocked(exeDir + L"\\..\\lang");
    ScanLangDirLocked(GetSaeotDataDir() + L"\\lang");
    ScanLangDirLocked(GetSaeotUserDataDir() + L"\\lang");
}

bool LoadLanguageFile(const std::wstring& filePath) {
    std::lock_guard<std::mutex> lock(g_i18nMutex);
    EnsureInitializedLocked();
    return LoadLanguageFileLocked(filePath);
}

std::wstring SetLanguage(const std::wstring& langPref) {
    std::lock_guard<std::mutex> lock(g_i18nMutex);
    EnsureInitializedLocked();

    std::wstring low = ToLowerW(langPref);
    if (low.empty() || low == L"auto") {
        g_langPref = L"auto";
        g_activeCode = DetectSystemLanguageLocked();
        return g_activeCode;
    }
    if (g_languages.count(low)) {
        g_langPref = low;
        g_activeCode = low;
        return g_activeCode;
    }
    // Fallback to prefix match (e.g. "ko-kr" -> "ko", "en-us" -> "en")
    size_t dash = low.find(L'-');
    if (dash != std::wstring::npos) {
        std::wstring base = low.substr(0, dash);
        if (g_languages.count(base)) {
            g_langPref = base;
            g_activeCode = base;
            return g_activeCode;
        }
    }
    g_langPref = L"auto";
    g_activeCode = DetectSystemLanguageLocked();
    return g_activeCode;
}

std::wstring GetLanguagePreference() {
    std::lock_guard<std::mutex> lock(g_i18nMutex);
    EnsureInitializedLocked();
    return g_langPref;
}

std::wstring GetActiveLanguageCode() {
    std::lock_guard<std::mutex> lock(g_i18nMutex);
    EnsureInitializedLocked();
    return g_activeCode;
}

std::vector<LanguageDescriptor> GetAvailableLanguages() {
    std::lock_guard<std::mutex> lock(g_i18nMutex);
    EnsureInitializedLocked();

    std::vector<LanguageDescriptor> list;
    // Always list ko and en first, then any additional external languages alphabetically
    if (g_languages.count(L"ko")) list.push_back(g_languages[L"ko"].desc);
    if (g_languages.count(L"en")) list.push_back(g_languages[L"en"].desc);
    std::vector<LanguageDescriptor> extras;
    for (const auto& kv : g_languages) {
        if (kv.first != L"ko" && kv.first != L"en") {
            extras.push_back(kv.second.desc);
        }
    }
    std::sort(extras.begin(), extras.end(), [](const auto& a, const auto& b) { return a.code < b.code; });
    list.insert(list.end(), extras.begin(), extras.end());
    return list;
}

std::wstring Tr(const char* key) {
    if (!key) return {};
    std::lock_guard<std::mutex> lock(g_i18nMutex);
    EnsureInitializedLocked();

    std::string k(key);
    auto itLang = g_languages.find(g_activeCode);
    if (itLang != g_languages.end()) {
        auto itStr = itLang->second.strings.find(k);
        if (itStr != itLang->second.strings.end()) {
            return itStr->second;
        }
    }
    // Graceful fallback to English
    auto itEn = g_languages.find(L"en");
    if (itEn != g_languages.end()) {
        auto itStr = itEn->second.strings.find(k);
        if (itStr != itEn->second.strings.end()) {
            return itStr->second;
        }
    }
    return Utf8ToWide(k);
}

std::wstring TrFmt(const char* key, ...) {
    std::wstring fmt = Tr(key);
    wchar_t buf[4096]{};
    va_list args;
    va_start(args, key);
    _vsnwprintf_s(buf, _countof(buf), _TRUNCATE, fmt.c_str(), args);
    va_end(args);
    return std::wstring(buf);
}

} // namespace saeot::i18n
