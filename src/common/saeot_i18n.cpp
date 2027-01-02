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

void PopulateBuiltInJapanese(std::unordered_map<std::string, std::wstring>& m);
void PopulateBuiltInChinese(std::unordered_map<std::string, std::wstring>& m);
void PopulateBuiltInChineseTraditional(std::unordered_map<std::string, std::wstring>& m);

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
    m["app.title"]              = L"새옷 — macOS 폰트 엔진";
    m["app.title.active"]       = L"새옷 [활성 · %s]";
    m["app.title.inactive"]     = L"새옷 [비활성 · Windows 기본]";
    m["app.title.stopped"]      = L"새옷 [엔진 미실행]";
    m["lang.auto"]              = L"자동 (시스템 언어)";
    m["theme.auto"]             = L"시스템 설정에 따르기";
    m["theme.light"]            = L"라이트 (Light)";
    m["theme.dark"]             = L"다크 (Dark)";
    m["theme.short.light"]      = L"라이트";
    m["theme.short.dark"]       = L"다크";

    // Presets
    m["preset.classic_grayscale"] = L"macOS Classic Grayscale (기본 · 권장)";
    m["preset.sequoia"]           = L"macOS Sequoia (균형)";
    m["preset.light"]             = L"macOS Light (4K/HiDPI · 선명)";
    m["preset.strong"]            = L"macOS Strong (FHD · 진하게)";
    m["preset.classic"]           = L"macOS Classic (Light LCD)";
    m["preset.custom"]            = L"사용자 지정 (Custom)";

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

    // Chromium CIG boost scope
    m["chromium_boost.off"]     = L"꺼짐 (기본 균형)";
    m["chromium_boost.hanja"]   = L"한자만 선명하게";
    m["chromium_boost.all"]     = L"모든 문자 진하게 (전역 감마)";

    // Update channels
    m["channel.release"]        = L"안정 버전 (Release)";
    m["channel.beta"]           = L"베타 버전 (Beta · 테스트)";
    m["channel.short.release"]  = L"Release";
    m["channel.short.beta"]     = L"Beta";
    m["channel.kind.release"]   = L"안정";
    m["channel.kind.beta"]      = L"베타";

    // Tray tips & balloons
    m["tray.tip.active"]        = L"새옷 (saeot) ● 활성 (%s) | %s";
    m["tray.tip.inactive"]      = L"새옷 (saeot) ○ 일시 중지 — Windows 기본 폰트";
    m["tray.tip.stopped"]       = L"새옷 (saeot) ⚠ 중지됨 — 우클릭 또는 더블클릭하여 설정 열기";
    m["tray.priv.admin"]        = L"관리자";
    m["tray.priv.user"]         = L"일반 권한";
    m["tray.priv.admin_full"]   = L"관리자 (전체 UI)";
    m["tray.priv.user_short"]   = L"일반 사용자";

    m["app.toast.brand"]        = L"새옷";
    m["balloon.active.title"]   = L"활성화됨";
    m["balloon.active.admin"]   = L"관리자 권한으로 모든 Windows 11 UI에 macOS 폰트가 적용됩니다.";
    m["balloon.active.user"]    = L"일반 권한으로 실행 중입니다. 전체 UI(WinUI/관리자 앱) 적용은 관리자 권한 실행을 권장합니다.";
    m["balloon.svc_fail.title"] = L"백그라운드 엔진을 시작할 수 없음";
    m["balloon.svc_fail.msg"]   = L"saeot_svc.exe 실행을 확인하지 못했습니다. 설치 폴더와 권한 상태를 확인해 주세요.";
    m["balloon.off.title"]      = L"일시 중지됨 (Windows 기본)";
    m["balloon.off.msg"]        = L"Windows 기본 폰트로 전환되었습니다. 설정 창에서 언제든 다시 켤 수 있습니다.";
    m["balloon.kill.title"]     = L"긴급 복구 완료";
    m["balloon.kill.msg"]       = L"즉시 Windows 기본 폰트로 복귀했습니다. 설정 창에서 언제든 다시 켤 수 있습니다.";
    m["balloon.stop_all.title"] = L"완전 종료됨";
    m["balloon.stop_all.msg"]   = L"엔진과 트레이를 모두 종료하고 Windows 기본 폰트로 복원했습니다. 다시 사용하려면 새옷을 실행해 주세요.";
    m["balloon.exit_tray.title"]= L"트레이 아이콘 닫힘";
    m["balloon.exit_tray.msg"]  = L"트레이만 닫았습니다. 백그라운드 폰트 엔진은 계속 실행 중이며, 새옷을 다시 실행해 설정할 수 있습니다.";
    m["balloon.reset.title"]    = L"기본값으로 초기화 완료";
    m["balloon.reset.msg"]      = L"모든 폰트·픽셀 렌더링 설정이 기본값(macOS Classic Grayscale)으로 복원되었습니다.";
    m["balloon.saved.title"]    = L"설정 저장 및 적용 완료";
    m["balloon.saved.msg"]      = L"렌더링 스타일 설정이 저장되어 적용되었습니다. 이미 실행 중인 앱은 다시 시작하거나 시스템을 다시 시작하면 완전히 반영될 수 있습니다.";
    m["balloon.fontsub_saved.title"]   = L"폰트 교체 설정 저장 및 적용 완료";
    m["balloon.fontsub_saved.msg_on"]  = L"폰트 교체 설정이 적용되었습니다 (공통 스타일: %s, 규칙: %zu개). 완전한 반영을 위해 실행 중인 앱이나 시스템을 다시 시작하는 것을 권장합니다.";
    m["balloon.fontsub_saved.msg_on_v2"] = L"폰트 교체 설정이 적용되었습니다 (윈도우 UI: %s, 공통 스타일: %s, 폰트군 규칙: %zu개). 완전한 반영을 위해 실행 중인 앱이나 시스템을 다시 시작하는 것을 권장합니다.";
    m["balloon.fontsub_saved.msg_on_v3"] = L"폰트 교체 설정이 적용되었습니다 (폰트군 규칙: %s %zu개, 윈도우 UI: %s, 공통 스타일: %s). 완전한 반영을 위해 실행 중인 앱이나 시스템을 다시 시작하는 것을 권장합니다.";
    m["balloon.fontsub_saved.msg_off"] = L"폰트 교체 설정이 저장되었습니다(비활성화). 이미 실행 중인 앱이 기본 폰트로 완전히 돌아가려면 앱이나 시스템을 다시 시작하는 것을 권장합니다.";
    m["balloon.fontsub_reboot.title"]  = L"시스템 재시작 권장";
    m["balloon.fontsub_reboot.msg"]    = L"레거시 Windows UI 시스템 폰트 설정(%s)이 저장되었습니다. Windows 부팅 시 로드되는 영역이므로 완전한 반영을 위해 시스템을 다시 시작하는 것을 권장합니다.";
    m["balloon.fontsub_reboot.msg_restore"] = L"레거시 Windows UI 시스템 폰트 설정(%s)이 기본값으로 복원되었습니다. 시스템을 다시 시작하시면 완전히 원래 상태로 돌아갑니다.";
    m["balloon.ebdt_refreshed.title"] = L"EBDT 미러 캐시 갱신 완료";
    m["balloon.ebdt_refreshed.msg"]   = L"설치된 시스템 EBDT 폰트 미러 %zu/%zu개가 최신 상태로 갱신·검증되었습니다.";
    m["balloon.diag.title"]           = L"호환성 문제 감지됨";
    m["balloon.diag.msg"]             = L"'%s'에서 렌더링/훅 실패(%s)가 기록되었습니다. 설정 창의 [진단 · 로그] 탭에서 확인하세요.";

    // Tray Menu (kept intentionally compact so popup menu stays narrow and sleek)
    m["menu.status.active"]     = L"● 활성: %s";
    m["menu.status.inactive"]   = L"○ 일시 중지 (Windows 기본)";
    m["menu.status.stopped"]    = L"⚠ 엔진 미실행";
    m["menu.toggle.off"]        = L"새옷 일시 중지";
    m["menu.toggle.on"]         = L"새옷 켜기 (macOS)";
    m["menu.open_settings"]     = L"설정";
    m["menu.update"]            = L"업데이트 확인...";
    m["menu.update_avail"]      = L"업데이트 (v%s)...";
    m["menu.install_release"]   = L"정식 버전 설치 (v%s)...";
    m["menu.diag"]              = L"진단 로그...";
    m["menu.diag_alert"]        = L"▲ 진단 오류 (%zu건)...";
    m["menu.terms"]             = L"사용자 약관...";
    m["menu.style"]             = L"스타일";
    m["menu.pixel"]             = L"픽셀 모드";
    m["menu.reset"]             = L"기본값 복원";
    m["menu.emergency"]         = L"긴급 복구 (Ctrl+Alt+Shift+F12)";
    m["menu.stop_all"]          = L"새옷 완전히 끄기";
    m["menu.exit_tray"]         = L"트레이만 닫기 (엔진 유지)";

    // GUI Control Panel
    m["gui.banner.active"]      = L"새옷 (saeot) macOS 폰트 활성화됨";
    m["gui.banner.version"]     = L"v%s · Release";
    m["gui.banner.version_beta"]= L"v%s · Beta";
    m["gui.banner.inactive"]    = L"비활성 — Windows 기본 폰트 사용 중";
    m["gui.banner.stopped"]     = L"백그라운드 엔진 미실행 — 상단 [엔진 시작 및 새옷 켜기] 버튼을 눌러 시작하세요";
    m["gui.sub.active"]         = L"픽셀: %s   |   권한: %s   |   적용 앱: %ld개";
    m["gui.sub.inactive"]       = L"엔진 대기 중 (%s)   |   언제든 0.001초 즉시 전환 가능";
    m["gui.sub.stopped"]        = L"전체 UI(작업 표시줄·WinUI·관리자 앱) 적용을 위해 시스템 설치 패키지 또는 'saeot_cli install'을 권장합니다.";
    m["gui.install.verified"]   = L"설치 상태: ✓ 정상 설치 경로에서 실행 중 (%s)";
    m["gui.install.svc_mismatch"] = L"설치 상태: ⚠ 백그라운드 엔진이 비설치 경로(%s)에서 실행 중 — 공식 설치 경로: %s";
    m["gui.install.mismatch"]   = L"설치 상태: ⚠ 비설치 경로(%s)에서 실행 중 — 정상 설치 경로: %s";
    m["gui.install.portable"]   = L"설치 상태: ○ 미설치(포터블/빌드) 경로 실행 중 (%s) — 설치 패키지로 정상 설치 권장";
    m["gui.preview.title"]      = L"새옷 실시간 미리보기 (라이트 / 다크 + 픽셀 옵션 반영)";
    m["gui.lbl.style"]          = L"렌더링 스타일:";
    m["gui.lbl.pixel"]          = L"픽셀 모드:";
    m["gui.lbl.hinting"]        = L"힌팅 (픽셀 정렬):";
    m["gui.lbl.subpixel"]       = L"서브픽셀 위치:";
    m["gui.lbl.lcdfilter"]      = L"LCD 필터:";
    m["gui.lbl.language"]       = L"언어 (Language):";
    m["gui.lbl.theme"]          = L"UI 테마:";
    m["gui.lbl.chromium_boost"] = L"크로미움 보강:";
    m["gui.lbl.update_channel"] = L"업데이트 채널";
    m["gui.upd.channel_desc"]   = L"안정 버전(Release)은 최신 정식 릴리스만 설치하며(베타에서 정식 최신 전환 포함), 베타 버전(Beta)은 정식·베타를 통틀어 가장 높은 버전으로 업데이트합니다.";
    m["gui.chk.color_emoji"]    = L"컬러 이모지 적용";
    m["gui.chk.titlebar_emoji"] = L"레거시 타이틀바 컬러 이모지";
    m["gui.chk.ignore_ebdt"]    = L"EBDT 내장 비트맵 무시 (윤곽선)";
    m["gui.chk.auto_gdi_scaling"]      = L"DPI 미지원 레거시 앱·설치기 선명화 (GDI 배율 자동 승격)";
    m["gui.chk.auto_gdi_scaling.desc"] = L"DPI 인식이 없는 구형 Win32 앱·설치기(예: Inno Setup)를 실행 시 자동으로 Windows GDI Scaling 모드로 승격해 흐린 폰트를 실제 해상도로 렌더링합니다. 일부 구형 앱에서 화면이 어긋나면 끌 수 있으며, 새로 실행되는 앱부터 반영됩니다.";
    m["gui.chk.apply_to_tray"]  = L"새옷 설정·트레이 UI에도 적용";
    m["gui.chk.trace_log"]      = L"전체 추적 로그 기록";
    m["gui.ebdt.btn_refresh"]   = L"미러 갱신";
    m["gui.ebdt.btn_status"]    = L"폰트별 미러 확인...";
    m["gui.ebdt.ind_valid_active"] = L"EBDT 미러 유효 · 활성 (%zu/%zu 캐시 검증됨) — 폰트별 미러 선택 유효";
    m["gui.ebdt.ind_valid_hits"]   = L"EBDT 미러 유효 · 활성 (%zu/%zu 캐시 검증됨 | Edge/Chrome 미러 선택 %lld회)";
    m["gui.ebdt.ind_warn"]         = L"EBDT 미러 점검 필요 (%zu/%zu 유효) — 오른쪽 버튼으로 전체 캐싱";
    m["gui.ebdt.ind_standby"]      = L"EBDT 미러 대기 (%zu/%zu 캐시됨) — EBDT 무시를 켜면 폰트별 미러 자동 선택";
    m["gui.ebdt.ind_empty"]        = L"시스템 EBDT 내장 비트맵 폰트 없음 (0개)";
    m["gui.ebdt.dlg_title"]        = L"새옷 (saeot) — 폰트별 EBDT 미러 상태";
    m["gui.ebdt.dlg_hdr_active"]   = L"EBDT 미러 유효 · 활성 (폰트별 윤곽선 미러 적용 중)";
    m["gui.ebdt.dlg_hdr_standby"]  = L"EBDT 미러 대기 (EBDT 무시 꺼짐 — 원본 폰트 사용 중)";
    m["gui.ebdt.dlg_hdr_warn"]     = L"EBDT 미러 점검 필요 (일부 미러 누락 또는 오류)";
    m["gui.ebdt.dlg_hdr_empty"]    = L"시스템에 설치된 EBDT 내장 비트맵 폰트가 없습니다";
    m["gui.ebdt.detail_fmt"]       = L"원본 폰트: %s\nEBDT 미러: %s";
    m["gui.ebdt.dlg_meta"]         = L"설치된 EBDT 폰트: %zu개   |   검증된 미러: %zu/%zu개   |   Edge/Chrome 미러 선택: %lld회";
    m["gui.ebdt.dlg_subnote"]      = L"원본 C:\\Windows\\Fonts 파일은 수정하지 않으며, 비트맵이 제거된 미러 캐시를 별도 폴더에 보관합니다.";
    m["gui.ebdt.col_status"]       = L"상태";
    m["gui.ebdt.col_font"]         = L"원본 폰트";
    m["gui.ebdt.col_faces"]        = L"페이스";
    m["gui.ebdt.col_tables"]       = L"비트맵 테이블";
    m["gui.ebdt.col_mirror"]       = L"미러 캐시 파일";
    m["gui.ebdt.col_verify"]       = L"검증 상태";
    m["gui.ebdt.st_active"]        = L"● 활성";
    m["gui.ebdt.st_standby"]       = L"○ 대기";
    m["gui.ebdt.st_invalid"]       = L"✗ 오류";
    m["gui.ebdt.ver_ok"]           = L"윤곽선 미러 정상";
    m["gui.ebdt.ver_fail"]         = L"누락 / 재생성 필요";
    m["gui.ebdt.detail_hdr"]       = L"선택한 폰트 상세 경로";
    m["gui.ebdt.detail_empty"]     = L"목록에서 폰트를 선택하면 원본 경로와 EBDT 제거 미러 파일 경로를 확인할 수 있습니다.";
    m["gui.ebdt.btn_open_dir"]     = L"미러 폴더 열기";
    m["gui.ebdt.btn_close"]        = L"닫기";
    m["gui.ebdt.row_active"]       = L"● [미러 유효·선택됨]";
    m["gui.ebdt.row_standby"]      = L"○ [미러 캐시됨·대기]";
    m["gui.ebdt.row_invalid"]      = L"✗ [미러 누락/오류]";
    m["gui.diag.ind_ok"]           = kAppIsBetaBuild
        ? L"베타 버전 (Beta) · 감지된 렌더링 실패 없음 — 사용 시 베타 사용자 약관에 암묵적 동의"
        : L"정식 버전 (Release) · 감지된 렌더링 실패 없음 — 사용 시 정식 사용자 약관에 암묵적 동의";
    m["gui.diag.ind_alert"]        = L"호환성 문제 감지됨 (%zu건) · 최근: %s [%s] — 오른쪽에서 로그 확인";
    m["gui.diag.btn_log"]          = L"진단 로그...";
    m["gui.diag.btn_terms"]        = L"사용자 약관...";
    m["gui.terms.badge_release"]   = L"정식 버전 (Release) · v%s";
    m["gui.terms.badge_beta"]      = L"베타 버전 (Beta) · v%s";
    m["gui.terms.sub_release"]     = L"안정화 검증을 거쳐 배포되는 정식 릴리스용 사용자 약관입니다.";
    m["gui.terms.sub_beta"]        = L"신규 기능·호환성 개선을 먼저 시험하는 사전 배포(develop) 베타용 약관입니다.";
    m["gui.terms.btn_copy"]        = L"약관 복사";
    m["gui.terms.btn_copied"]      = L"복사됨 ✓";
    m["gui.terms.btn_ok"]          = L"확인";
    m["gui.upd.btn_check"]         = L"업데이트 확인...";
    m["gui.upd.btn_avail"]         = L"업데이트 (v%s)";
    m["gui.upd.btn_switch_short"]  = L"정식 설치 (v%s)";
    m["gui.upd.ind_avail"]         = L"★ [%s 채널] 새 업데이트: %s (%s) · 현재 v%s";
    m["gui.upd.ind_switch"]        = L"★ [%s 채널] 정식 버전 전환 가능: %s (%s) · 현재 v%s";
    m["gui.upd.ind_uptodate"]      = L"[%s 채널] 최신 버전 사용 중 (v%s · 최신 %s)";
    m["gui.upd.ind_none"]          = L"[%s 채널] 상위 배포 버전 없음 (현재 v%s)";
    m["gui.upd.ind_checking"]      = L"[%s 채널] 업데이트 확인 중... (현재 v%s)";
    m["gui.upd.ind_err"]           = L"[%s 채널] 업데이트 확인 실패 — 다시 확인";
    m["gui.upd.dlg_title"]         = L"새옷 (saeot) — 업데이트 확인 및 업그레이드";
    m["gui.upd.checking"]          = L"GitHub Releases에서 최신 버전을 확인하는 중...";
    m["gui.upd.uptodate_hdr"]      = L"최신 버전을 사용 중입니다 (%s 채널)";
    m["gui.upd.uptodate_sub"]      = L"현재 설치 버전: v%s  |  최신 릴리스: %s (%s)";
    m["gui.upd.uptodate_none_sub"] = L"현재 설치 버전: v%s  |  선택한 채널에 더 높은 릴리스가 없습니다";
    m["gui.upd.avail_hdr"]         = L"새 버전이 있습니다 (%s 채널): %s";
    m["gui.upd.avail_sub"]         = L"현재 버전: v%s  →  새 버전: %s (%s)  |  패키지: %.2f MB";
    m["gui.upd.switch_hdr"]        = L"최신 정식 버전으로 전환할 수 있습니다 (%s 채널): %s";
    m["gui.upd.switch_sub"]        = L"현재 베타 버전: v%s  →  최신 정식 버전: %s (%s)  |  패키지: %.2f MB";
    m["gui.upd.err_hdr"]           = L"업데이트 확인에 실패했습니다";
    m["gui.upd.downloading"]       = L"설치 패키지 다운로드 중... (%d%%)";
    m["gui.upd.verifying"]         = L"SHA-256 무결성 검증 및 업그레이드 시작 중...";
    m["gui.upd.launching"]         = L"관리자 설치기를 실행했습니다. 설치 완료 후 새 버전이 자동 시작됩니다.";
    m["gui.upd.already_running"]   = L"이미 다른 새옷 설치 또는 업그레이드가 진행 중입니다. 완료 후 다시 시도해 주세요.";
    m["gui.upd.cooldown"]          = L"방금 업데이트를 확인했습니다. 잠시 후 다시 시도해 주세요.";
    m["gui.upd.btn_upgrade"]       = L"지금 업그레이드";
    m["gui.upd.btn_install_release"] = L"정식 버전 설치";
    m["gui.upd.btn_recheck"]       = L"다시 확인";
    m["gui.upd.btn_release"]       = L"릴리스 페이지 열기";
    m["gui.upd.btn_close"]         = L"닫기";
    m["gui.rst.dlg_title"]         = L"새옷 (saeot) — 업그레이드 완료 · 재시작 필요 프로세스";
    m["gui.rst.hdr_need"]          = L"v%s 업그레이드 완료 — %zu개 프로세스 재시작 필요";
    m["gui.rst.sub_need"]          = L"아래 실행 중인 앱들은 업그레이드 이전 버전의 훅 DLL을 사용 중입니다. 해당 앱을 재시작하면 새 버전이 적용됩니다.";
    m["gui.rst.hdr_none"]          = L"v%s 업그레이드 완료 — 재시작이 필요한 프로세스가 없습니다";
    m["gui.rst.sub_none"]          = L"모든 새옷 구성 요소가 최신 버전으로 실행 중이며, 앞으로 여는 앱에도 즉시 새 버전이 적용됩니다.";
    m["gui.rst.col_proc"]          = L"프로세스";
    m["gui.rst.col_pid"]           = L"PID";
    m["gui.rst.col_arch"]          = L"아키텍처";
    m["gui.rst.col_title"]         = L"창 제목";
    m["gui.rst.btn_copy"]          = L"목록 복사";
    m["gui.rst.btn_refresh"]       = L"새로고침";
    m["gui.rst.btn_close"]         = L"닫기";
    m["balloon.upd_avail.title"]   = L"새옷 (saeot) 새 버전 발견";
    m["balloon.upd_avail.msg"]     = L"새 버전 %s이(가) 출시되었습니다. 트레이 메뉴 또는 설정 창에서 바로 업그레이드할 수 있습니다.";
    m["balloon.upd_done.title"]    = L"새옷 (saeot) 업그레이드 완료";
    m["balloon.upd_done.msg"]      = L"v%s 업그레이드가 완료되었습니다. (재시작 필요 프로세스: %zu개)";
    m["balloon.upd_done.msg_none"]    = L"v%s 업그레이드가 완료되었습니다. 재시작이 필요한 실행 중 앱이 없습니다.";
    m["balloon.upd_done.msg_restart"] = L"v%s 업그레이드가 완료되었습니다. (재시작 필요 프로세스: %zu개)";
    m["gui.diag.dlg_title"]        = L"새옷 (saeot) — 호환성 진단 및 오류 로그";
    m["gui.diag.dlg_banner_ok"]    = L"감지된 렌더링·호환성 문제 없음";
    m["gui.diag.dlg_banner_alert"] = L"렌더링·호환성 문제 %zu건 감지됨 (최근 %zu건 표시)";
    m["gui.diag.dlg_sub_ok"]       = L"오류 전용 로그: %s   (문제 발생 시 별도 파일에 자동 기록됩니다)";
    m["gui.diag.dlg_sub_alert"]    = L"오류 전용 로그: %s   |   아래 목록에서 항목을 선택하면 오류 코드 해석과 조치 방법을 볼 수 있습니다.";
    m["gui.diag.col_time"]         = L"시각";
    m["gui.diag.col_level"]        = L"등급";
    m["gui.diag.col_proc"]         = L"프로세스";
    m["gui.diag.col_event"]        = L"단계 / 이벤트";
    m["gui.diag.col_code"]         = L"오류 코드";
    m["gui.diag.col_summary"]      = L"쉬운 요약";
    m["gui.diag.detail_hdr"]       = L"선택한 오류 상세 해석 및 권장 조치";
    m["gui.diag.detail_empty"]     = L"현재 기록된 호환성 오류나 렌더링 실패가 없습니다.";
    m["gui.diag.btn_expand"]       = L"크게 보기";
    m["gui.diag.btn_restore"]      = L"원래대로";
    m["gui.diag.btn_layout_side"]  = L"좌우 분할";
    m["gui.diag.btn_layout_stack"] = L"상하 분할";
    m["gui.diag.tip_splitter"]     = L"드래그하여 설명 영역 크기를 조절하세요 (더블클릭: 기본 크기 복원)";
    m["gui.diag.tip_expand"]       = L"설명 영역을 넓게 펼쳐 보기";
    m["gui.diag.tip_restore"]      = L"로그 목록과 설명 분할 보기로 돌아가기";
    m["gui.diag.tip_layout_side"]  = L"로그 목록과 설명을 좌우로 나란히 배치";
    m["gui.diag.tip_layout_stack"] = L"로그 목록과 설명을 위아래로 배치";
    m["gui.diag.btn_open_err"]     = L"오류 로그 파일 열기";
    m["gui.diag.btn_open_dir"]     = L"로그 폴더 열기";
    m["gui.diag.btn_copy"]         = L"선택 항목 복사";
    m["gui.diag.btn_copied"]       = L"복사됨 ✓";
    m["gui.diag.btn_clear"]        = L"로그 초기화";
    m["gui.diag.btn_refresh"]      = L"새로고침";
    m["gui.diag.btn_close"]        = L"닫기";
    m["gui.diag.sec_cause"]        = L"[쉬운 원인 설명]";
    m["gui.diag.sec_code"]         = L"[오류 코드 해석]";
    m["gui.diag.sec_action"]       = L"[권장 조치]";
    m["gui.diag.sec_tech"]         = L"[기술 상세 정보 (개발자/AI 분석용)]";
    m["gui.diag.dlg_empty"]        = L"현재 감지된 렌더링·호환성 실패 로그가 없습니다.";
    m["gui.diag.dlg_hdr"]          = L"총 %zu건의 렌더링/호환성 실패가 감지되었습니다. (최근 %zu건 표시)\n오류 로그 파일: %s\n\n";
    m["gui.diag.dlg_actions"]      = L"";
    m["terms.release.title"]       = L"새옷 (saeot) 정식 버전 사용자 약관";
    m["terms.release.body"]        =
        L"[새옷 (saeot) 정식 버전 사용자 약관]\n\n"
        L"1. 정식 버전 안내 및 동작 방식\n"
        L"   새옷(saeot) 정식 버전(Release)은 Windows 11에서 FreeType 기반 macOS 스타일 폰트 렌더링과 풀컬러 이모지를 제공하기 위해 안정화 검증을 거쳐 배포되는 릴리스입니다.\n"
        L"   시스템 폰트 파일(C:\\Windows\\Fonts)은 일절 수정하지 않으며, 런타임 API 훅과 비파괴 EBDT 미러 캐시(%ProgramData%\\saeot\\ebdt_cache)를 통해 동작합니다.\n\n"
        L"2. 호환성 범위 및 주의 사항\n"
        L"   커널·보안·안티치트·시스템 보호 프로세스 등 필수 제외 대상을 제외한 일반 Windows 11 애플리케이션에서 안정적으로 동작하는 것을 목표로 합니다.\n"
        L"   다만 운영체제 누적 업데이트, 그래픽 드라이버, 서드파티 보안 프로그램 또는 특수 렌더링 구조를 가진 일부 앱에서는 의도치 않은 렌더링 이상이나 호환성 문제가 발생할 수 있으며, 필요 시 설정의 제외 목록에 해당 앱을 추가할 수 있습니다.\n\n"
        L"3. 로컬 진단 로깅 (오류 전용 기본 활성)\n"
        L"   호환성 문제 해결을 돕기 위해 훅·렌더링 오류가 발생할 경우 %ProgramData%\\saeot\\logs\\saeot_errors.jsonl(권한 제한 시 %LOCALAPPDATA%\\saeot\\logs\\)에 프로세스 이름·경로·아키텍처·오류 코드 등 기술 진단 정보가 기록됩니다.\n"
        L"   전체 추적 로그(saeot_diag.jsonl)는 기본 비활성화되어 있으며 필요 시 설정에서 직접 켤 수 있습니다. 모든 로그는 100% 사용자 PC 내부에만 저장되어 외부로 자동 전송되지 않으며, 언제든 확인하거나 초기화('saeot_cli logs clear')할 수 있습니다.\n\n"
        L"4. 즉시 복구 및 책임 제한\n"
        L"   문제 발생 시 Ctrl+Alt+Shift+F12 단축키, 'saeot_cli stop', 제거('saeot_cli uninstall'), 또는 Windows 안전 모드를 통해 즉시 Windows 11 기본 폰트 렌더링으로 복귀할 수 있습니다.\n"
        L"   본 소프트웨어는 오픈소스(MIT License)로 '있는 그대로(AS-IS)' 제공되며, 사용 중 발생할 수 있는 프로그램 오동작이나 데이터 손실에 대해 개발자는 법적 책임을 지지 않습니다.\n\n"
        L"5. 업데이트 채널 및 암묵적 동의\n"
        L"   정식 버전은 기본적으로 안정 채널(release) 업데이트만 안내하며, 설정 또는 CLI에서 베타 채널(beta)로 전환할 수 있습니다.\n"
        L"   본 소프트웨어를 설치·실행·사용하는 경우 위 약관의 모든 내용(동작 방식, 호환성 안내, 로컬 오류 진단 로깅, 책임 제한)에 암묵적으로 동의한 것으로 간주됩니다. 동의하지 않는 경우 사용을 중단하고 제거('saeot_cli uninstall')해 주시기 바랍니다.";
    m["terms.beta.title"]          = L"새옷 (saeot) 베타 버전 사용자 약관";
    m["terms.beta.body"]           =
        L"[새옷 (saeot) 베타 버전 사용자 약관]\n\n"
        L"1. 베타(프리릴리스) 버전 안내\n"
        L"   새옷(saeot) 베타 버전(Beta / develop 채널)은 차기 정식 버전에 포함될 신규 기능과 호환성 개선 사항을 먼저 시험하는 사전 배포 빌드입니다.\n"
        L"   정식 버전과 달리 기능·설정·동작 방식이 예고 없이 변경되거나 미완성 동작이 포함될 수 있습니다.\n\n"
        L"2. 높은 호환성·안정성 위험 고지\n"
        L"   베타 버전 사용 중에는 정식 버전보다 더 높은 빈도로 프로그램 실행 실패, 강제 종료(크래시), 타이틀바·UI 어긋남 또는 비정상적인 폰트 렌더링이 발생할 수 있습니다.\n"
        L"   중요한 업무 환경이나 데이터 무결성이 필수적인 시스템에서는 베타 채널 대신 정식 버전(release 채널) 사용을 권장합니다.\n\n"
        L"3. 로컬 진단 로깅 및 문제 제보\n"
        L"   베타 테스트 중 발생하는 호환성 문제를 신속히 파악하고 수정할 수 있도록, 훅·렌더링 실패 시 %ProgramData%\\saeot\\logs\\saeot_errors.jsonl(권한 제한 시 %LOCALAPPDATA%\\saeot\\logs\\)에 프로세스 이름·경로·아키텍처·오류 코드 등 기술 정보가 기록됩니다.\n"
        L"   모든 로그는 로컬에만 저장되며 외부 서버로 자동 전송되지 않습니다. 사용자는 언제든 로그를 열람·복사하거나 초기화('saeot_cli logs clear')할 수 있으며, 이슈 제보 시 직접 첨부하여 품질 개선에 기여할 수 있습니다.\n\n"
        L"4. 즉시 복구 및 책임 제한\n"
        L"   이상 동작 발생 시 Ctrl+Alt+Shift+F12 단축키, 'saeot_cli stop', 정식 버전 재설치, 또는 Windows 안전 모드를 통해 즉시 Windows 기본 폰트로 복귀할 수 있습니다.\n"
        L"   본 베타 버전은 '있는 그대로(AS-IS)' 제공되며, 테스트 중 발생하는 프로그램 오동작·시스템 불안정·데이터 손실에 대해 개발자는 법적 책임을 지지 않습니다.\n\n"
        L"5. 암묵적 동의\n"
        L"   본 베타 버전을 설치·실행·사용하거나 업데이트 채널을 beta로 전환하여 업그레이드하는 경우 위 약관의 모든 내용(사전 배포 성격, 높은 호환성 위험, 로컬 진단 로깅, 책임 제한)에 암묵적으로 동의한 것으로 간주됩니다.\n"
        L"   약관에 동의하지 않는 경우 즉시 사용을 중단하고 정식 버전으로 전환하거나 제거('saeot_cli uninstall')해 주시기 바랍니다.";
    m["terms.title"]               = kAppIsBetaBuild ? m["terms.beta.title"] : m["terms.release.title"];
    m["terms.body"]                = kAppIsBetaBuild ? m["terms.beta.body"]  : m["terms.release.body"];
    m["gui.sld.stem"]           = L"획 굵기 (Stem): %.2f";
    m["gui.sld.gamma"]          = L"감마 (Gamma): %.2f";
    m["gui.sld.contrast"]       = L"라이트 대비: %.2f";
    m["gui.sld.dark_contrast"]  = L"다크 대비: %.2f";
    m["gui.nav.rendering"]      = L"폰트 렌더링";
    m["gui.nav.fontsub"]        = L"폰트 교체";
    m["gui.nav.macinput"]       = L"macOS 키 입력 지원";
    m["gui.nav.macinput.exp_short"] = L"실험적";
    m["gui.nav.macinput.tip"]   = L"macOS 키 입력 지원";
    m["gui.nav.ebdt"]           = L"EBDT 미러 캐시";
    m["gui.nav.diag"]           = L"진단 · 로그";
    m["gui.nav.updates"]        = L"업데이트";
    m["gui.nav.updates_tip_avail"] = L"새 버전 %s 사용 가능 — 클릭하여 확인 및 업그레이드";
    m["gui.nav.general"]        = L"일반";
    m["gui.sec.preview"]        = L"실시간 미리보기";
    m["gui.sec.rendering"]      = L"렌더링 프로파일";
    m["gui.sec.tuning"]         = L"미세 조정";
    m["gui.page.rendering.desc"]= L"macOS 스타일 FreeType 폰트 렌더링, 실시간 미리보기, 컬러 이모지 및 NFD 표시를 설정합니다.";
    m["gui.page.fontsub.desc"]  = L"폰트군 규칙, Windows UI 시스템 폰트, 공통 스타일 대표 폰트를 우선순위에 따라 교체합니다.";
    m["gui.page.diag.desc"]     = L"새옷 동작 상태, 렌더링·주입 오류 로그, 실시간 성능 및 폰트·아이콘 캐시를 확인합니다.";
    m["gui.page.general.desc"]  = L"표시 언어, UI 테마, 업데이트 확인, 개발 정보 및 사용자 약관을 관리합니다.";
    m["gui.preview.font_default"]= L"기본 폰트 (Malgun Gothic)";
    m["gui.preview.font_lbl"]   = L"폰트";
    m["gui.preview.size_lbl"]   = L"크기";
    m["gui.preview.bold_tip"]   = L"굵게 (Bold)";
    m["gui.preview.italic_tip"] = L"기울임 (Italic)";
    m["gui.preview.underline_tip"] = L"밑줄 (Underline)";
    m["gui.preview.strike_tip"] = L"취소선 (Strikethrough)";
    m["gui.preview.reset_text"] = L"기본 텍스트로 복원";
    m["gui.preview.edit_ph"]    = L"미리보기 텍스트를 직접 입력하거나 편집하세요...";
    m["gui.card.toggle_tip"]    = L"섹션 접기 / 펼치기";
    m["gui.diag.tab.unhint"]    = L"언힌티드 캐시";
    m["gui.diag.tab.symbols"]   = L"심볼 폰트 캐시";
    m["gui.diag.tab.other_cache"] = L"기타 캐시";
    m["gui.cache.banner.unhint_title"]  = L"언힌티드(Unhinted) 미러 폰트 캐시";
    m["gui.cache.banner.unhint_desc"]   = L"DirectWrite 힌팅 우회(gasp 정규화)용으로 생성된 읽기 전용 미러 폰트 캐시입니다.";
    m["gui.cache.banner.symbols_title"] = L"심볼 증강(SaeotSymbols) 미러 폰트 캐시";
    m["gui.cache.banner.symbols_desc"]  = L"macOS 특수문자(·⌘·⌥ 등) 및 1셀 고정폭 글리프가 증강된 사용자 폰트 미러 캐시입니다.";
    m["gui.cache.banner.other_title"]   = L"아이콘 · 런타임 폰트 · 업데이트 캐시";
    m["gui.cache.banner.other_desc"]    = L"Windows 셸 아이콘 오버레이(.ico), 런타임 폰트 및 업데이트 확인 메타데이터 캐시입니다.";
    m["gui.cache.summary_fmt"]  = L"%zu개 파일 · 총 %s · 경로: %s";
    m["gui.cache.btn.refresh"]  = L"새로고침";
    m["gui.cache.btn.open_dir"] = L"캐시 폴더 열기";
    m["gui.cache.btn.clear"]    = L"미사용 캐시 정리";
    m["gui.cache.col.category"] = L"유형";
    m["gui.cache.col.name"]     = L"파일명";
    m["gui.cache.col.size"]     = L"크기";
    m["gui.cache.col.modified"] = L"수정 시각";
    m["gui.cache.col.path"]     = L"전체 경로";
    m["gui.cache.empty"]        = L"현재 저장된 캐시 파일이 없습니다.";
    m["gui.cache.cleared_fmt"]  = L"캐시 파일 %zu개를 정리했습니다 (사용 중인 파일은 안전하게 건너뜀).";

    // Per-app independent Subpixel/Grayscale antialiasing manager
    m["gui.sec.app_aa"]              = L"앱별 자체 안티앨리어싱 설정 (Grayscale 전환)";
    m["gui.app_aa.desc"]             = L"JetBrains IDE, Android Studio, Windows Terminal, Sublime Text, Firefox 등 자체적으로 Subpixel/Grayscale 렌더링을 제어하는 설치된 앱을 감지하고, 현재 상태 확인 및 Grayscale 전환을 지원합니다.";
    m["gui.app_aa.summary_fmt"]      = L"감지됨: %zu개 앱 · Grayscale %zu/%zu";
    m["gui.app_aa.btn_all_gray"]     = L"모두 Grayscale로 변경";
    m["gui.app_aa.btn_all_revert"]   = L"모두 기본값 복원";
    m["gui.app_aa.btn_refresh"]      = L"다시 스캔";
    m["gui.app_aa.btn_to_gray"]      = L"Grayscale로 변경";
    m["gui.app_aa.btn_revert"]       = L"기본값 복원";
    m["gui.app_aa.mode_gray"]        = L"Grayscale";
    m["gui.app_aa.mode_subpixel"]    = L"Subpixel";
    m["gui.app_aa.mode_subpixel_def"]= L"Subpixel (기본값)";
    m["gui.app_aa.mode_aliased"]     = L"안티앨리어싱 끔";
    m["gui.app_aa.mode_mixed"]       = L"혼합 (일부 Subpixel)";
    m["gui.app_aa.empty"]            = L"자체 안티앨리어싱 설정을 가진 지원 앱이 감지되지 않았습니다. (지원: JetBrains IDE · Android Studio · Windows Terminal · Sublime Text · Firefox · Thunderbird · PuTTY)";
    m["gui.app_aa.hint_instant"]     = L"즉시 반영";
    m["gui.app_aa.hint_restart"]     = L"앱 재시작 후 반영";
    m["gui.app_aa.fb_switched_one"]  = L"✓ %s의 안티앨리어싱 옵션을 Grayscale로 변경했습니다.";
    m["gui.app_aa.fb_reverted_one"]  = L"✓ %s의 안티앨리어싱 옵션을 기본값으로 복원했습니다.";
    m["gui.app_aa.fb_switched_all"]  = L"✓ %d개 앱을 Grayscale로 변경했습니다 (%s).";
    m["gui.app_aa.fb_reverted_all"]  = L"✓ %d개 앱을 기본값으로 복원했습니다 (%s).";
    m["gui.app_aa.fb_none_needed"]   = L"모든 감지된 앱이 이미 해당 상태입니다.";
    m["gui.app_aa.fb_err"]           = L"⚠ 설정 변경 실패: %s";
    m["gui.app_aa.footnote"]         = L"※ Windows Terminal·Sublime Text는 즉시 반영되며, JetBrains IDE·Firefox 등은 해당 앱을 재시작하면 반영됩니다. (JetBrains IDE가 실행 중이면 종료 후 적용하는 것이 안전합니다.)";
    m["gui.sec.features"]       = L"이모지 · 비트맵 폰트 · 레거시 DPI 옵션";
    m["gui.sec.appearance"]     = L"언어 및 테마";
    m["gui.status.active_short"]  = L"동작 중";
    m["gui.status.paused_short"]  = L"일시 중지";
    m["gui.status.stopped_short"] = L"중지됨";
    m["gui.status.switching_short"] = L"전환 중...";
    m["gui.priv.admin_badge"]     = L"관리자";
    m["gui.priv.user_badge"]      = L"일반 권한";
    m["gui.priv.admin_tip"]       = L"관리자 권한으로 실행 중입니다.";
    m["gui.priv.user_tip"]        = L"일반 사용자 권한으로 실행 중입니다. 일부 시스템 기능 및 업데이트가 제한될 수 있습니다.";
    m["gui.toggle.on"]            = L"켜짐";
    m["gui.toggle.off"]           = L"꺼짐";
    m["gui.tuning.subtitle"]            = L"편집 모드에서 슬라이더를 조절한 뒤 하단의 [설정 저장 및 적용]을 눌러 적용하세요. 일반 사용자는 상단의 '렌더링 스타일' 프리셋 사용을 권장합니다.";
    m["gui.tuning.btn_edit"]            = L"편집";
    m["gui.tuning.btn_lock"]            = L"잠금";
    m["gui.tuning.lock_notice_locked"]  = L"의도하지 않게 적절하지 않은 값으로 설정되는 것을 방지하기 위해 광학 미세 조정 편집이 기본적으로 잠겨 있습니다. 직접 편집하려면 위의 [편집] 버튼을 누르세요. (창을 닫으면 다시 잠깁니다.)";
    m["gui.tuning.lock_notice_unlocked"]= L"광학 미세 조정 편집이 활성화되었습니다. 슬라이더를 움직이면 상단 미리보기에 즉시 반영되며, 의도하지 않은 값 변경 방지를 위해 창을 닫으면 자동으로 다시 잠깁니다.";
    m["gui.tuning.stem.title"]          = L"획 굵기 보강 (글자 두께)";
    m["gui.tuning.stem.desc"]           = L"작은 글씨의 얇은 획을 광학적으로 살짝 두껍게 보정해 macOS처럼 또렷한 무게감을 만듭니다. 값을 높일수록 글자가 진하고 두툼해지며, 0으로 내리면 원본 윤곽선 두께 그대로 렌더링됩니다. (권장: 0.30 ~ 0.60)";
    m["gui.tuning.gamma.title"]         = L"감마 곡선 (외곽선 부드러움)";
    m["gui.tuning.gamma.desc"]          = L"글자 외곽 픽셀의 밝기 혼합(알파 블렌딩) 곡선을 조절합니다. 값을 높이면 macOS 특유의 부드럽고 꽉 찬 획이 강조되며, 낮추면 경계가 가볍고 날카로워집니다. (macOS 표준: 1.80)";
    m["gui.tuning.contrast.title"]      = L"라이트 모드 글자 대비 (밝은 배경)";
    m["gui.tuning.contrast.desc"]       = L"흰색·밝은 배경 위 어두운 글자의 진하기와 외곽 선명도를 보정합니다. 밝은 화면에서 글자가 흐릿하거나 옅게 보일 때 값을 높이면 훨씬 또렷해집니다. (권장: 1.25 ~ 1.55)";
    m["gui.tuning.dark_contrast.title"] = L"다크 모드 글자 대비 (어두운 배경)";
    m["gui.tuning.dark_contrast.desc"]  = L"검정·어두운 배경 위 밝은 글자의 번짐을 억제하고 또렷함을 조절합니다. 다크 모드에서 글자가 지나치게 두꺼워 보이거나 눈부실 때 값을 낮춰 균형을 맞출 수 있습니다. (권장: 1.00 ~ 1.20)";
    m["gui.btn.turn_off"]       = L"새옷 끄기 (Windows 기본)";
    m["gui.btn.turn_on"]        = L"새옷 켜기 (macOS 폰트)";
    m["gui.btn.start_on"]       = L"엔진 시작 및 새옷 켜기";
    m["gui.btn.turn_off_short"] = L"새옷 끄기";
    m["gui.btn.turn_on_short"]  = L"새옷 켜기";
    m["gui.btn.start_on_short"] = L"엔진 시작";
    m["gui.toggle.switch_active_tip"]  = L"새옷 동작 중 — 클릭하여 새옷 끄기 (Windows 기본)";
    m["gui.toggle.switch_paused_tip"]  = L"새옷 일시 중지됨 — 클릭하여 새옷 켜기 (macOS 폰트)";
    m["gui.toggle.switch_stopped_tip"] = L"엔진 중지됨 — 클릭하여 엔진 시작 및 새옷 켜기";
    m["gui.toggle.switch_busy_tip"]    = L"새옷 상태 전환 중...";
    m["gui.reboot.title_badge"]        = L"시스템 재시작 권장";
    m["gui.reboot.nav_pill"]           = L"재시작 권장";
    m["gui.reboot.badge_tip"]          = L"레거시 Windows UI 폰트 변경 사항을 완전히 반영하려면 시스템을 다시 시작하는 것을 권장합니다. 클릭하여 폰트 교체 탭으로 이동합니다.";
    m["gui.upd.homepage_hdr"]          = L"공식 홈페이지";
    m["gui.upd.homepage_desc"]         = L"새옷(saeot) 공식 웹페이지에서 주요 기능, 설치 안내, FAQ 및 문제 해결 가이드를 확인할 수 있습니다.";
    m["gui.upd.btn_homepage"]          = L"홈페이지 열기";
    m["gui.btn.turning_off"]    = L"끄는 중...";
    m["gui.btn.turning_on"]     = L"켜는 중...";
    m["gui.btn.apply"]          = L"설정 저장 및 적용";
    m["gui.btn.reset"]          = L"기본값 복원";
    m["gui.btn.revert"]         = L"긴급 복구";
    m["gui.footer"]             = L"긴급 복구: Ctrl+Alt+Shift+F12  |  트레이(옷): 초선명 단색(활성)·ClearType 색번짐(비활성)·앰버 !(중지)  |  설정 자동 저장";
    m["gui.rendering.restart_notice"]    = L"렌더링 스타일 변경 효과를 완전히 적용하려면 이미 실행 중인 앱이나 시스템을 다시 시작하는 것을 권장합니다.";

    // Font Substitution Page
    m["gui.fontsub.restart_notice"]      = L"폰트 교체 효과를 완전히 적용하려면 이미 실행 중인 앱이나 시스템을 다시 시작하는 것을 권장합니다.";
    m["gui.fontsub.tab.rules"]           = L"폰트군 별 대체 규칙";
    m["gui.fontsub.tab.winui"]           = L"윈도우 UI 시스템 폰트 교체";
    m["gui.fontsub.tab.common"]          = L"공통 스타일 대표 폰트 교체";
    m["gui.fontsub.priority.title"]      = L"폰트 교체 적용 우선순위";
    m["gui.fontsub.priority.tier1"]      = L"1순위 (최우선) 폰트군 별 대체 규칙";
    m["gui.fontsub.priority.tier2"]      = L"2순위 윈도우 UI 시스템 폰트 교체";
    m["gui.fontsub.priority.tier3"]      = L"3순위 공통 스타일 대표 폰트 교체";
    m["gui.fontsub.priority.desc"]       = L"아래 탭은 폰트 교체 적용 우선순위 순으로 배치되어 있습니다. 폰트군 별 대체 규칙이 항상 최우선이며, 윈도우 UI 시스템 폰트 교체는 공통 스타일 대표 폰트 교체보다 우선합니다. 하위 순위에 지정한 폰트가 상위 규칙에서 재지정되거나 충돌하면 상위 우선순위를 따르며 각 항목 아래에 조정 사유가 표시됩니다.";
    m["gui.fontsub.winui.preview.title"] = L"윈도우 UI 컴포넌트별 실시간 미리보기";
    m["gui.fontsub.winui.preview.desc"]  = L"아래에서 각 Windows UI 컴포넌트의 폰트를 지정하면 창 타이틀바·도구 창·메뉴·대화상자·상태 표시줄·바탕 화면 아이콘의 모양새와 우선순위가 반영된 최종 폰트가 즉시 표시됩니다.";
    m["gui.fontsub.winui.preview.click_hint"]       = L"미리보기의 각 UI 영역을 클릭하면 아래 해당 폰트 설정 카드로 바로 이동하고 포커스합니다.";
    m["gui.fontsub.winui.preview.click_region_tip"] = L"클릭하여 [%s] 설정으로 이동";
    m["gui.fontsub.winui.preview.caption"]     = L"새옷 (saeot) — 문서.txt";
    m["gui.fontsub.winui.preview.menu_bar"]    = L"파일(F)    편집(E)    보기(V)    도움말(H)";
    m["gui.fontsub.winui.preview.menu_item1"]  = L"새로 만들기   Ctrl+N";
    m["gui.fontsub.winui.preview.menu_item2"]  = L"저장(S)       Ctrl+S";
    m["gui.fontsub.winui.preview.menu_item3"]  = L"끝내기(X)";
    m["gui.fontsub.winui.preview.sysui_hdr"]   = L"Windows 시스템 기본 UI · 현대 앱";
    m["gui.fontsub.winui.preview.sysui_body"]  = L"탐색기·설정·WinUI 앱의 본문과 버튼에 표시되는 기본 UI 글꼴입니다.";
    m["gui.fontsub.winui.preview.sysui_btn"]   = L"설정 적용";
    m["gui.fontsub.winui.preview.smcap"]       = L"도구 창 · 속성";
    m["gui.fontsub.winui.preview.smcap_body"]  = L"작은 캡션 팔레트 패널";
    m["gui.fontsub.winui.preview.msg_title"]   = L"메시지 박스 · 대화상자";
    m["gui.fontsub.winui.preview.msg_body"]    = L"변경 내용을 저장하시겠습니까?";
    m["gui.fontsub.winui.preview.msg_ok"]      = L"확인";
    m["gui.fontsub.winui.preview.msg_cancel"]  = L"취소";
    m["gui.fontsub.winui.preview.status"]      = L"준비 · 줄 12, 열 8 · UTF-8";
    m["gui.fontsub.winui.preview.tooltip"]     = L"툴팁: 마우스 오버 도움말 미리보기";
    m["gui.fontsub.winui.preview.desktop_hdr"] = L"바탕 화면 · 탐색기 아이콘";
    m["gui.fontsub.winui.preview.icon1"]       = L"내 문서";
    m["gui.fontsub.winui.preview.icon2"]       = L"보고서.pdf";
    m["gui.fontsub.winui.preview.icon3"]       = L"새옷 (saeot)";
    m["gui.fontsub.winui.preview.badge_default"]      = L"시스템 기본";
    m["gui.fontsub.winui.preview.badge_uninstalled"]  = L"미등록 (기본값)";
    m["gui.fontsub.winui.preview.badge_adjusted"]     = L"조정 → %s";
    m["gui.fontsub.winui.preview.badge_common"]       = L"공통: %s";
    m["gui.fontsub.winui.title"]         = L"윈도우 UI 시스템 폰트 설정 (2순위)";
    m["gui.fontsub.winui.desc"]          = L"Microsoft Windows UI 설계 기준의 각 컴포넌트별로 폰트를 지정합니다. 비워 두거나 현재 시스템에 등록되지 않은 폰트인 경우 시스템 기본값을 사용합니다.";
    m["gui.fontsub.winui.csd.title"]     = L"자체 클라이언트 영역(CSD) 앱 안내";
    m["gui.fontsub.winui.csd.body"]      = L"Chrome·Edge·Firefox 등 탭 통합 브라우저, VS Code·Discord·Notion 같은 Electron/WebView2 앱, Visual Studio·JetBrains IDE, Office·Adobe 및 일부 WinUI 앱은 Windows 기본 타이틀바 대신 자체 클라이언트 영역(CSD)으로 UI를 직접 그립니다. 이러한 프로그램은 앱 자체의 고정 글꼴·크기·레이아웃 정책을 따르므로, 여기서 지정한 폰트나 크기가 일부만 반영되거나 의도한 결과와 다르게 표시될 수 있습니다.";
    m["gui.fontsub.winui.enable"]        = L"윈도우 UI 시스템 폰트 교체 활성화";
    m["gui.fontsub.winui.comp.system"]       = L"시스템 기본 UI · 현대 앱 (System UI)";
    m["gui.fontsub.winui.comp.system.sub"]   = L"Segoe UI · Segoe UI Variable — WinUI·탐색기·설정·일반 UI";
    m["gui.fontsub.winui.comp.caption"]      = L"창 타이틀바 (Window Caption)";
    m["gui.fontsub.winui.comp.caption.sub"]  = L"NONCLIENTMETRICS.lfCaptionFont · TMT_CAPTIONFONT · 레거시 창 제목";
    m["gui.fontsub.winui.comp.smcaption"]    = L"작은 타이틀바 · 도구 창 (Small Caption)";
    m["gui.fontsub.winui.comp.smcaption.sub"]= L"NONCLIENTMETRICS.lfSmCaptionFont · TMT_SMALLCAPTIONFONT · 팔레트 창";
    m["gui.fontsub.winui.comp.menu"]         = L"메뉴 · 컨텍스트 메뉴 (Menu)";
    m["gui.fontsub.winui.comp.menu.sub"]     = L"NONCLIENTMETRICS.lfMenuFont · TMT_MENUFONT · 메뉴 막대 및 우클릭 메뉴";
    m["gui.fontsub.winui.comp.message"]      = L"메시지 박스 · 대화상자 (Message Box)";
    m["gui.fontsub.winui.comp.message.sub"]  = L"NONCLIENTMETRICS.lfMessageFont · TMT_MSGBOXFONT · MS Shell Dlg";
    m["gui.fontsub.winui.comp.status"]       = L"상태 표시줄 · 툴팁 (Status & Tooltip)";
    m["gui.fontsub.winui.comp.status.sub"]   = L"NONCLIENTMETRICS.lfStatusFont · TMT_STATUSFONT · Segoe UI Variable Small";
    m["gui.fontsub.winui.comp.icon"]         = L"바탕 화면 · 탐색기 아이콘 (Icon Title)";
    m["gui.fontsub.winui.comp.icon.sub"]     = L"SPI_GETICONTITLELOGFONT · TMT_ICONTITLEFONT · 아이콘 이름";
    m["gui.fontsub.winui.size.label"]           = L"폰트 크기";
    m["gui.fontsub.winui.size.default_opt"]     = L"시스템 기본값 (%d pt)";
    m["gui.fontsub.winui.size.reset_btn"]       = L"기본 크기";
    m["gui.fontsub.winui.size.badge_default"]   = L"기본 %d pt";
    m["gui.fontsub.winui.size.badge_custom"]    = L"크기 %d pt";
    m["gui.fontsub.winui.size.current_default"] = L"현재 적용 크기: %d pt (시스템 기본값)";
    m["gui.fontsub.winui.size.current_custom"]  = L"현재 지정 크기: %d pt (기본값 %d pt)";
    m["gui.fontsub.adj.target_redirected"]      = L"우선순위 조정: 지정한 '%s'이(가) 1순위 [폰트군 별 대체 규칙 #%zu]에 의해 '%s'(으)로 재지정되어 최종적으로 '%s'이(가) 적용됩니다.";
    m["gui.fontsub.adj.target_cleared"]         = L"우선순위 조정: 지정한 '%s'이(가) 1순위 [폰트군 별 대체 규칙 #%zu]에 의해 시스템 기본값(대상 미지정/미등록)으로 지정되어 시스템 기본 폰트가 유지됩니다.";
    m["gui.fontsub.adj.target_blocked_cycle"]   = L"무한 순환 차단: 지정한 '%s'이(가) 순환 충돌 중인 1순위 [폰트군 별 대체 규칙 #%zu] (%s)에 해당하여 무한 순환 방지를 위해 렌더링 시 사용되지 않고 시스템 기본 폰트가 유지됩니다.";
    m["gui.fontsub.adj.sys_source_override"]    = L"우선순위 조정: 이 컴포넌트의 기본 시스템 폰트 '%s'이(가) 1순위 [폰트군 별 대체 규칙 #%zu]('%s')에 직접 지정되어 지정한 '%s' 대신 1순위 규칙이 우선 적용됩니다.";
    m["gui.fontsub.adj.style_partial_custom"]   = L"우선순위 조정: 이 스타일에 속한 '%s'은(는) 1순위 [폰트군 별 대체 규칙 #%zu]('%s')이(가) 우선 적용되며, 나머지 폰트에 현재 대표 폰트가 적용됩니다.";
    m["gui.fontsub.adj.style_overridden_winui"] = L"우선순위 조정: Windows UI 영역(%s)에는 2순위 [윈도우 UI 시스템 폰트 교체]가 3순위 [공통 스타일 대표 폰트 교체]보다 우선 적용됩니다.";
    m["gui.fontsub.cycle.banner_title"]         = L"무한 순환 대체 규칙 %zu건 감지됨 — 해당 대체 대상은 렌더링 시 자동 미사용";
    m["gui.fontsub.cycle.banner_desc"]          = L"대체 대상 폰트가 다른 대체 규칙의 원본 폰트군으로 이어져 무한 순환이 발생할 수 있는 규칙이 감지되었습니다. 렌더링 중 무한 순환을 방지하기 위해 해당 대체 값은 실제 렌더링에 사용되지 않으며 시스템 기본값으로 유지됩니다.";
    m["gui.fontsub.cycle.target_blocked_hint"]  = L"무한 순환이 감지되어 렌더링 시 이 대체 대상 폰트는 사용되지 않습니다. (원본/시스템 기본 폰트 유지)";
    m["gui.fontsub.cycle.self_warn"]            = L"무한 순환(자기 참조) 차단: 원본 폰트군과 대체 대상 '%s'이(가) 동일합니다 (%s). 다른 폰트의 주요 문자 영역을 하나 이상 지정하지 않으면 렌더링 시 해당 값은 자동 차단되어 시스템 기본 폰트로 유지됩니다.";
    m["gui.fontsub.cycle.rule_warn"]            = L"무한 순환 충돌 차단 (%s): 대체 대상 '%s'이(가) 다른 대체 규칙의 원본 폰트군으로 이어져 순환합니다 (%s). 무한 순환 방지를 위해 렌더링 시 해당 대체 폰트는 사용되지 않습니다.";
    m["gui.fontsub.cycle.leads_warn"]           = L"순환 규칙 참조 차단 (%s): 대체 대상 '%s'이(가) 무한 순환 충돌 중인 규칙으로 연결됩니다 (%s). 무한 순환 방지를 위해 렌더링 시 해당 대체 폰트는 사용되지 않습니다.";
    m["gui.fontsub.cycle.chain_notice"]         = L"연쇄 대체 안내 (%s): 대체 대상 '%s'이(가) 다른 규칙의 원본 폰트군에도 지정되어 있습니다 (%s). 현재는 순환 없이 최종 폰트로 일관 적용되지만, 원래 폰트로 되돌아가면 무한 순환으로 차단됩니다.";
    m["gui.fontsub.cycle.region_self_warn"]     = L"무한 순환 차단: 보완 폰트 '%s'이(가) 대체 대상 폰트와 동일합니다 (%s). 렌더링 시 이 보완 값은 무시됩니다.";
    m["gui.fontsub.cycle.region_source_warn"]   = L"무한 순환 차단: 지정한 주요 문자 영역 폰트 '%s'이(가) 이 규칙의 원본 폰트군에 포함되어 있습니다 (%s). 렌더링 시 해당 지정은 무시됩니다.";
    m["gui.fontsub.cycle.region_cycle_warn"]    = L"무한 순환 차단 (%s): 보완 폰트 '%s'이(가) 다른 대체 규칙과 순환 충돌합니다 (%s). 렌더링 시 이 보완 값은 사용되지 않습니다.";
    m["gui.fontsub.cycle.region_cycle_cross_warn"] = L"무한 순환 차단: 보완 폰트 '%s'이(가) 다른 대체 설정과 순환 충돌합니다 (%s). 렌더링 시 이 보완 값은 사용되지 않습니다.";
    m["gui.fontsub.cycle.cross_tier_warn"]      = L"무한 순환 차단: 지정한 '%s'이(가) 다른 대체 설정과 순환 충돌합니다 (%s). 무한 순환 방지를 위해 렌더링 시 사용되지 않고 시스템 기본 폰트로 렌더링됩니다.";
    m["gui.fontsub.cycle.source_blocked_hint"]  = L"무한 순환이 시작되는 폰트 — 렌더링 시 대체되지 않고 시스템 기본 폰트로 렌더링됩니다.";
    m["gui.fontsub.cycle.slot_blocked_hint"]    = L"무한 순환이 감지되어 이 대체 폰트는 사용되지 않고 시스템 기본 폰트로 렌더링됩니다.";
    m["gui.fontsub.gasp.missing_warn"]          = L"GDI 스무딩(gasp) 정보 없음: 이 폰트에는 gasp 테이블이 없습니다. 새옷이 적용되는 앱은 정상 렌더링되지만, 예외 목록·샌드박스 등 훅이 미적용되는 GDI 창에서는 글꼴이 거칠게(1비트) 보일 수 있습니다.";
    m["gui.fontsub.gasp.no_ui_gray_warn"]       = L"UI 크기 GDI 그레이스케일(gasp) 미지원: 이 폰트는 일반 UI 크기(9–17px)에서 GDI 그레이스케일 스무딩이 꺼져 있습니다. 새옷이 적용되는 앱은 정상 렌더링되지만, 예외 목록·샌드박스 등 훅이 미적용되는 GDI 창에서는 글꼴이 거칠게(1비트) 보일 수 있습니다.";
    m["gui.fontsub.common.title"]        = L"공통 스타일 대표 폰트 교체 (3순위)";
    m["gui.fontsub.common.desc"]         = L"웹브라우저처럼 Sans-serif, Serif, Fixed-width 대표 글꼴을 지정하면 시스템 전반에 해당 규칙이 적용됩니다. 비워 두거나 현재 시스템에 등록되지 않은 폰트인 경우 시스템 기본 설정을 따릅니다.";
    m["gui.fontsub.common.enable"]       = L"공통 스타일 폰트 교체 활성화";
    m["gui.fontsub.common.sans"]         = L"Sans-serif (고딕 / 산세리프)";
    m["gui.fontsub.common.serif"]        = L"Serif (명조 / 세리프)";
    m["gui.fontsub.common.mono"]         = L"Fixed-width (고정폭 / 코딩)";
    m["gui.fontsub.rules.title"]         = L"폰트군 별 대체 규칙 (1순위 · 최우선)";
    m["gui.fontsub.rules.desc"]          = L"여러 원본 폰트를 하나의 대상 폰트로 교체합니다. 모든 교체 방식 중 최우선 순위를 가지며, 대상 폰트가 비어 있거나 미등록인 경우 해당 원본 폰트는 시스템 기본값을 사용합니다.";
    m["gui.fontsub.rules.enable"]        = L"폰트군 별 대체 규칙 활성화";
    m["gui.fontsub.rules.add_row"]       = L"+ 규칙 추가";
    m["gui.fontsub.rules.empty"]         = L"등록된 특정 폰트 대체 규칙이 없습니다. 우측 상단의 [+ 규칙 추가] 버튼을 눌러 규칙을 추가해 보세요.";
    m["gui.fontsub.row.sources"]         = L"원본 폰트군";
    m["gui.fontsub.row.target"]          = L"대체 대상 폰트";
    m["gui.fontsub.row.sources_empty"]   = L"+ 버튼을 눌러 교체할 원본 폰트를 추가하세요.";
    m["gui.fontsub.row.target_empty"]    = L"+ 버튼을 눌러 대체 대상 폰트를 지정하세요.";
    m["gui.fontsub.row.delete_tip"]      = L"이 규칙 행 삭제";
    m["gui.fontsub.chip.add_tip"]        = L"폰트 추가";
    m["gui.fontsub.chip.edit_tip"]       = L"클릭 또는 Enter로 편집 · × 또는 Delete로 제거";
    m["gui.fontsub.chip.remove_tip"]     = L"제거 (Delete)";
    m["gui.fontsub.input_placeholder"]   = L"폰트 이름 입력 또는 선택...";
    m["gui.fontsub.btn.cancel_edit"]     = L"입력 취소";
    m["gui.fontsub.btn.cancel_edit_tip"] = L"폰트 목록을 접고 원래 입력되어 적용되었던 폰트를 유지합니다 (Esc)";
    m["gui.fontsub.btn.no_replacement"]  = L"대체 폰트 지정 안함";
    m["gui.fontsub.btn.no_replacement_tip"] = L"폰트 목록을 접고 입력 중인 대체 폰트를 비워 시스템 기본값을 사용합니다";
    m["gui.fontsub.btn.copy_font_tip"]      = L"이 대체 폰트 이름을 앱 내부에 복사 (시스템 클립보드 미사용)";
    m["gui.fontsub.btn.copied_font_tip"]    = L"앱 내부에 복사됨: %ls (시스템 클립보드 미사용)";
    m["gui.fontsub.btn.paste_font_tip"]     = L"복사한 대체 폰트 붙여넣기: %ls (앱 내부 버퍼)";
    m["gui.fontsub.btn.paste_font_empty_tip"] = L"붙여넣을 대체 폰트가 없습니다 (먼저 복사 아이콘을 누르세요)";
    m["gui.fontsub.system_default"]      = L"미지정 — 시스템 기본 폰트 사용";
    m["gui.fontsub.preview_sample"]      = L"다람쥐 헌 쳇바퀴에 타고파 · The quick brown fox 0123456789";
    m["gui.fontsub.preview_sample_mono"] = L"const saeot = \"고정폭 0O1lI {}[]\"; // 0123456789";
    m["gui.fontsub.preview_missing"]     = L"현재 시스템에 등록되지 않은 폰트입니다. (미리보기 불가 · 적용 시 시스템 기본값 사용)";
    m["gui.fontsub.source_missing"]      = L"현재 시스템에 등록되지 않은 폰트입니다. (미리보기 불가 · 앱이 해당 폰트를 요청하면 정상 교체됨)";
    m["gui.fontsub.target_empty_hint"]   = L"대체 대상 폰트가 비어 있어 원본 폰트들의 시스템 기본값을 사용합니다.";
    m["gui.fontsub.target_missing_hint"] = L"현재 시스템에 등록되지 않은 폰트입니다. (미리보기 불가 · 적용 시 원본 폰트의 시스템 기본값 사용)";
    m["gui.fontsub.rule.fallback_sys_default"]     = L"원본 폰트군에 없는 영역은 시스템 기본 폰트로 렌더링";
    m["gui.fontsub.rule.fallback_sys_default_tip"] = L"켜면 원본 폰트군에 없는 문자 영역이나 아래에서 비워 둔 누락 영역을 Windows 시스템 기본 폰트로 렌더링합니다. 끄면 글로벌 주요 문자 영역을 직접 관리할 수 있으며, 미지정 누락 영역은 누락(□) 표시가 나타날 수 있습니다.";
    m["gui.fontsub.rule.missing_regions_hdr"]      = L"대체 폰트에 없는 원본 영역 (%zu개)";
    m["gui.fontsub.rule.missing_regions_desc"]     = L"원본 폰트군에는 있으나 대체 폰트에 없는 영역입니다. 각 영역을 지원하는 설치 폰트만 자동완성됩니다.";
    m["gui.fontsub.rule.missing_regions_none"]     = L"✓ 대체 폰트가 원본 폰트군의 모든 주요 문자 영역을 지원합니다.";
    m["gui.fontsub.rule.global_regions_hdr"]       = L"글로벌 주요 문자 영역 지원 (%zu개)";
    m["gui.fontsub.rule.global_regions_desc"]      = L"원본 폰트군이 지원하는 주요 문자 영역이 기본 표시됩니다. 아래 버튼으로 원본 폰트군에 없는 다른 주요 문자 영역을 추가해 개별 대체 폰트를 지정할 수 있습니다.";
    m["gui.fontsub.rule.add_region_btn"]           = L"+ 문자 영역 지원 추가";
    m["gui.fontsub.rule.add_region_tip"]           = L"원본 폰트군에 없는 다른 주요 문자 영역을 추가해 대체 폰트를 지정합니다.";
    m["gui.fontsub.rule.remove_region_tip"]        = L"추가한 문자 영역 제거";
    m["gui.fontsub.rule.region_fallback_sys_hint"] = L"비어 있음 — 시스템 기본 폰트로 렌더링";
    m["gui.fontsub.rule.region_fallback_allow_missing"] = L"비어 있음 — 누락(□) 렌더링 가능성 허용";
    m["gui.fontsub.rule.region_fallback_keep_target_hint"] = L"비어 있음 — 대체 대상 폰트 유지";
    m["gui.fontsub.rule.region_fallback_add_tip"]  = L"이 영역을 지원하는 보완 폰트 지정";
    m["gui.fontsub.rule.region_fallback_placeholder"] = L"이 영역을 지원하는 폰트 입력 또는 선택...";
    m["gui.fontsub.rule.region_not_covered_warn"]  = L"이 폰트는 해당 문자 영역을 충분히 지원하지 않습니다";
    m["gui.fontsub.rule.region_no_installed_fonts"]= L"이 영역을 지원하는 설치 폰트가 없습니다";
    m["gui.fontsub.slot.fallback_sys_default"]     = L"미지정·미지원 문자 영역은 시스템 UI 기본 폰트로 렌더링";
    m["gui.fontsub.slot.fallback_sys_default_tip"] = L"켜면 아래에서 보완 폰트를 지정하지 않은 누락 영역이나 미지원 문자를 Windows 시스템 UI 기본 폰트로 렌더링합니다. 끄면 미지정 영역에서 누락(□) 표시가 나타날 수 있습니다.";
    m["gui.fontsub.slot.missing_regions_hdr"]      = L"이 폰트로 렌더링할 수 없는 주요 문자 영역 (%zu개)";
    m["gui.fontsub.slot.missing_regions_desc"]     = L"한·중·일(C·J·K) 및 주요 문자 영역 중 현재 폰트에 없는 영역입니다. 각 영역을 지원하는 설치 폰트만 자동완성됩니다.";
    m["gui.fontsub.slot.missing_regions_none"]     = L"✓ 이 폰트가 주요 문자 영역(영문·유럽어·한글·일본어·중국어·기호)을 모두 지원합니다.";
    m["gui.fontsub.slot.region_fallback_sys_hint"] = L"비어 있음 — 시스템 UI 기본 폰트로 렌더링";
    m["gui.fontsub.region.latin_basic"]            = L"기본 라틴 (영문 · 숫자)";
    m["gui.fontsub.region.latin_ext"]              = L"확장 라틴 (유럽어 발음기호)";
    m["gui.fontsub.region.vietnamese"]             = L"베트남어";
    m["gui.fontsub.region.greek"]                  = L"그리스어";
    m["gui.fontsub.region.cyrillic"]               = L"키릴 문자 (러시아어 등)";
    m["gui.fontsub.region.hebrew"]                 = L"히브리어";
    m["gui.fontsub.region.arabic"]                 = L"아랍어";
    m["gui.fontsub.region.thai"]                   = L"태국어";
    m["gui.fontsub.region.devanagari"]             = L"데바나가리 (힌디어 등)";
    m["gui.fontsub.region.hangul"]                 = L"한글 (한국어)";
    m["gui.fontsub.region.jp_kana"]                = L"일본어 가나 (히라가나 · 가타카나)";
    m["gui.fontsub.region.cjk_jp"]                 = L"일본어 한자 (신자체 · 국자)";
    m["gui.fontsub.region.cjk_sc"]                 = L"중국어 간체 한자";
    m["gui.fontsub.region.cjk_tc"]                 = L"중국어 번체 · 한국 한자";
    m["gui.fontsub.region.symbols"]                = L"일반 기호 · 문장부호 · 통화";
    m["gui.fontsub.master_enable"]       = L"폰트 대체 기능 활성화";
    m["gui.fontsub.btn_save_apply"]      = L"저장 및 적용";
    m["gui.fontsub.dirty_hint"]          = L"변경 사항이 있습니다 — [저장 및 적용]을 눌러 반영하세요.";
    m["gui.fontsub.saved_active"]        = L"적용 중 · 공통 스타일 %s · 규칙 %zu개";
    m["gui.fontsub.saved_active_v2"]     = L"적용 중 · 윈도우 UI %s · 공통 스타일 %s · 폰트군 규칙 %zu개";
    m["gui.fontsub.saved_active_v3"]     = L"적용 중 · 폰트군 규칙 %s(%zu개) · 윈도우 UI %s · 공통 스타일 %s";
    m["gui.fontsub.saved_off"]           = L"비활성화됨 — 각 탭 제목 옆 체크박스를 켜고 [저장 및 적용]을 누르면 적용됩니다.";
    m["gui.fontsub.saved_reboot_needed"] = L"⚠ 저장됨 · 레거시 Windows UI 완전 적용을 위해 시스템 재시작을 권장합니다";
    m["gui.fontsub.reboot.dlg_title"]    = L"시스템 재시작 권장";
    m["gui.fontsub.reboot.dlg_hdr_apply"]   = L"레거시 Windows UI 폰트 교체를 완전히 반영하려면 시스템을 다시 시작하는 것을 권장합니다.";
    m["gui.fontsub.reboot.dlg_hdr_restore"] = L"레거시 Windows UI 폰트를 원래 기본값으로 완전히 복원하려면 시스템을 다시 시작하는 것을 권장합니다.";
    m["gui.fontsub.reboot.dlg_body"]     = L"Windows는 레거시 대화상자·메뉴·타이틀바·탐색기 아이콘에 사용되는 시스템 폰트 매핑(FontSubstitutes / WindowMetrics)을 부팅 시 커널에 로드합니다.\n\n변경 내용이 안전하게 저장되었으며, 시스템을 다시 시작하면 레거시 Windows UI 전반에 완전히 반영됩니다. (새옷을 끄거나 제거하면 원래 Windows 기본 폰트로 자동 복원됩니다.)";
    m["gui.fontsub.reboot.dlg_areas_lbl"]= L"재시작을 권장하는 변경 영역: %s";
    m["gui.fontsub.reboot.dlg_admin_note"]= L"참고: 관리자 권한 백그라운드 엔진이 실행 중이지 않아 HKLM 시스템 폰트 매핑(MS Shell Dlg / Segoe UI)은 생략되었습니다. 레거시 시스템 대화상자까지 완전히 적용하려면 설치 프로그램 또는 관리자 권한에서 'saeot_cli install'을 실행해 주세요.";
    m["gui.fontsub.reboot.dlg_close"]    = L"확인 (나중에 재시작)";
    m["gui.fontsub.reboot.banner_title"] = L"시스템 재시작 권장 — 레거시 Windows UI 폰트 변경 대기 중";
    m["gui.fontsub.reboot.banner_desc"]  = L"Windows 부팅 시 로드되는 레거시 시스템 폰트 설정(%s)이 변경되었습니다. 레거시 대화상자·메뉴·타이틀바·탐색기에 완전히 반영하려면 시스템을 다시 시작하는 것을 권장합니다.";
    m["gui.fontsub.reboot.banner_desc_restore"] = L"레거시 Windows UI 시스템 폰트 설정(%s)이 기본값으로 복원되었습니다. 시스템을 다시 시작하시면 완전히 원래 상태로 돌아갑니다.";

    // CLI
    m["cli.banner"]             = L"  새옷 (saeot) v%s [%s] — Windows 10/11용 macOS 폰트 & 컬러 이모지 컨트롤러";
    m["cli.priv.admin"]         = L"[관리자 권한] — 전체 Windows UI 적용 및 최고 권한 설치 가능";
    m["cli.priv.user"]          = L"[일반 사용자 권한] — 일반 앱 제어 가능 (전체 UI/자동 시작 등록은 관리자 권한 권장)";
    m["cli.priv.line"]          = L"  현재 터미널 권한: %s\n";
    m["cli.usage.cmds"]         =
        L"\n[주요 명령어]\n"
        L"  saeot_cli on                새옷 켜기 (엔진 자동 시작)               [일반 / 전체 UI는 관리자 권장]\n"
        L"  saeot_cli off               Windows 기본 폰트로 즉시 전환 (대기)     [일반 권한]\n"
        L"  saeot_cli status [--brief|--font <폰트>]  전체 렌더링·교체·순환·캐시·진단 통합 리포트 [일반 권한]\n"
        L"  saeot_cli style <이름>      스타일: classic-grayscale|sequoia|light|strong|classic\n"
        L"  saeot_cli pixel <모드>      픽셀 모드: grayscale|rgb|bgr|aliased     [일반 권한]\n"
        L"  saeot_cli hinting <모드>    힌팅 정렬: none|light|normal             [일반 권한]\n"
        L"  saeot_cli subpixel <단계>   서브픽셀 위치: 1|2|4|8                   [일반 권한]\n"
        L"  saeot_cli lcdfilter <모드>  LCD 필터: light|default|none             [일반 권한]\n"
        L"  saeot_cli ebdt <옵션>       EBDT 무시: on|off|list|cache|refresh     [일반 권한]\n"
        L"  saeot_cli fontsub [명령]    폰트 교체 설정 확인 및 편집              [일반 권한]\n"
        L"  saeot_cli macinput [명령]   macOS 키 입력(특수문자·서브워드) 설정/제어  [일반 권한]\n"
        L"  saeot_cli chromium-boost <m> 크로미움 보강: off|hanja|all            [일반 권한]\n"
        L"  saeot_cli channel <채널>    업데이트 채널: release|beta              [일반 권한]\n"
        L"  saeot_cli diagnose [필터]   실행 중 앱별 서브시스템·엔진·훅 상태 진단 [일반 권한]\n"
        L"  saeot_cli logs [clear]      호환성 진단 로그(JSONL) 확인 및 초기화   [일반 권한]\n"
        L"  saeot_cli update            GitHub Releases 최신 버전 확인           [일반 권한]\n"
        L"  saeot_cli upgrade [-y]      새 버전 다운로드·업그레이드·재시작 목록  [★ 관리자 승격]\n"
        L"  saeot_cli terms [release|beta] 사용자 약관 전문 보기 (정식/베타)      [일반 권한]\n"
        L"  saeot_cli lang <코드>       언어 변경: auto|ko|en|(lang/*.lang)      [일반 권한]\n"
        L"  saeot_cli theme <모드>      UI 테마: auto(system)|light|dark         [일반 권한]\n"
        L"  saeot_cli reset             폰트 설정을 기본값으로 되돌리기          [일반 권한]\n"
        L"  saeot_cli gui               설정 및 실시간 미리보기 창 열기          [일반 권한]\n"
        L"  saeot_cli stop              새옷 완전 중지 및 Windows 기본 복구      [일반 / 관리자 앱 중지 시 관리자]\n"
        L"\n[설치 / 제거 (부팅 시 자동 실행)]\n"
        L"  saeot_cli install           부팅 시 자동 실행 등록 + 즉시 시작       [★ 관리자 권한 권장]\n"
        L"  saeot_cli uninstall [--delete-settings|--keep-settings]\n"
        L"                              자동 실행 해제 + 중지 + 순정 복구        [★ 관리자 권한 권장]\n"
        L"\n[사용자 약관 및 긴급 복구 안내]\n"
        L"  • 본 프로그램을 설치·실행·사용하는 경우 현재 채널(정식/베타)의 사용자 약관\n"
        L"    ('saeot_cli terms')에 암묵적으로 동의한 것으로 간주됩니다.\n"
        L"  • 관리자 권한 설치 시 작업 표시줄·탐색기·WinUI/UWP·관리자 앱까지 적용됩니다.\n"
        L"  • 긴급 복구 단축키: Ctrl + Alt + Shift + F12\n\n";
    m["cli.status.hdr"]         = L"\n[새옷 (saeot) 상태]\n";
    m["cli.status.stopped"]     = L"  동작 상태:      ○ 중지됨 (Windows 기본 폰트 렌더링)\n";
    m["cli.status.cfg"]         = L"  설정 파일:      %s\n";
    m["cli.status.install_verified"] = L"  설치 경로:      ✓ 정상 설치 경로 실행 중 (%s)\n";
    m["cli.status.install_mismatch"] = L"  설치 경로:      ⚠ 비설치 경로 실행 중 (%s | 공식 설치: %s)\n";
    m["cli.status.install_portable"] = L"  설치 경로:      ○ 미설치(포터블/빌드) 경로 (%s)\n";
    m["cli.status.lang"]        = L"  표시 언어:      %s (활성: %s)\n";
    m["cli.status.theme"]       = L"  UI 테마:        %s (활성: %s)\n";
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
    m["cli.status.chromium_boost"] = L"  크로미움 보강:  %s (%s)\n";
    m["cli.status.channel"]     = L"  업데이트 채널:  %s (%s)\n";
    m["cli.status.fontsub_on"]  = L"  폰트 교체:      ● 활성 (공통 스타일: %s | 규칙: %zu개)\n";
    m["cli.status.fontsub_off"] = L"  폰트 교체:      ○ 꺼짐 (규칙: %zu개 등록됨)\n";
    m["cli.status.ebdt_on"]     = L"켜짐 (내장 비트맵 무시 · 부드러운 윤곽선 렌더링)";
    m["cli.status.ebdt_off"]    = L"꺼짐 (폰트 내장 비트맵 스트라이크 사용)";
    m["cli.status.ebdt_mirror_valid"]   = L"  EBDT 미러:      ● 유효 · 폰트별 미러 선택 활성 (%zu/%zu 캐시 검증됨 | Edge/Chrome 선택 %lld회)\n";
    m["cli.status.ebdt_mirror_warn"]    = L"  EBDT 미러:      ▲ 점검 필요 (%zu/%zu 유효 — 'saeot_cli ebdt cache'로 전체 캐싱)\n";
    m["cli.status.ebdt_mirror_standby"] = L"  EBDT 미러:      ○ 대기 (%zu/%zu 캐시됨 — EBDT 무시 꺼짐, 원본 폰트 사용)\n";
    m["cli.status.ebdt_mirror_empty"]   = L"  EBDT 미러:      — 시스템 EBDT 폰트 없음 (0개)\n";
    m["cli.status.procs"]       = L"  적용 프로세스:  %ld개 (서비스 PID %ld / 트레이 PID %ld)\n";
    m["cli.status.cig"]         = L"  Chromium CIG:   %ld개 렌더러 보호됨 (Avalon.Graphics macOS 감마·대비 자동 동기화)\n";
    m["cli.status.stats"]       = L"  렌더링 통계:    글리프 %lld회 (GDI %lld / DirectWrite %lld / 안전 폴백 %lld)\n";
    m["cli.status.tuning"]      = L"  세부 수치:      획 보정 %.2f | 감마 %.2f | 라이트 대비 %.2f | 다크 대비 %.2f\n";
    m["cli.status.diag_ok"]     = L"  진단 로그:      ● 정상 (감지된 렌더링/호환성 실패 없음 | %s)\n\n";
    m["cli.status.diag_alert"]  = L"  진단 로그:      ▲ 호환성 실패 %zu건 감지됨 (최근: %s / %s — 'saeot_cli logs'로 확인)\n\n";
    m["cli.logs.hdr"]           = L"\n[새옷 (saeot) 호환성 진단 로그 (JSONL)]\n  로그 경로:   %s\n  감지된 실패: 총 %zu건 (최근 %zu건 표시)\n";
    m["cli.logs.empty"]         = L"  기록된 렌더링/호환성 실패 이벤트가 없습니다.\n\n";
    m["cli.logs.cleared"]       = L"[saeot] ✓ 진단 로그를 초기화하고 호환성 알림을 해제했습니다.\n";
    m["cli.msg.terms_hint"]     = kAppIsBetaBuild
        ? L"  [베타 버전 약관] 사전 배포 베타 빌드 사용 시 호환성 위험 및 로컬 오류 로깅에 암묵적으로 동의한 것으로 간주됩니다. ('saeot_cli terms'로 전문 확인)\n"
        : L"  [정식 버전 약관] 사용 시 동작 방식, 호환성 안내 및 로컬 오류 로깅에 암묵적으로 동의한 것으로 간주됩니다. ('saeot_cli terms'로 전문 확인)\n";
    m["cli.msg.on"]             = L"[saeot] ● 새옷 macOS 폰트 렌더링이 활성화되었습니다.\n";
    m["cli.msg.on_user_warn"]   = L"  [안내] 일반 권한으로 실행 중입니다. WinUI/UWP·관리자 앱까지 적용하려면 관리자 PowerShell에서 'saeot_cli install'을 실행하세요.\n";
    m["cli.msg.off"]            = L"[saeot] ○ 비활성화 완료 — 즉시 Windows 기본 폰트로 전환되었습니다.\n";
    m["cli.msg.stop"]           = L"[saeot] ■ 완전 중지 완료 — Windows 11 기본 폰트 렌더링이 복원되었습니다.\n";
    m["cli.msg.reset"]          = L"[saeot] ↺ 모든 폰트·픽셀 설정이 기본값(macOS Classic Grayscale)으로 복원 및 저장되었습니다.\n";
    m["cli.msg.style_ok"]       = L"[saeot] 스타일 저장 및 적용 완료: %s\n";
    m["cli.msg.style_err"]      = L"[오류] 알 수 없는 스타일 '%s' (사용 가능: classic-grayscale | sequoia | light | strong | classic)\n";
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
    m["cli.msg.theme_ok"]       = L"[saeot] UI 테마 저장 및 적용 완료: %s (현재 활성: %s)\n";
    m["cli.msg.theme_err"]      = L"[오류] 알 수 없는 UI 테마 '%s' (사용 가능: auto | system | light | dark)\n";
    m["cli.msg.chromium_boost_ok"]  = L"[saeot] 크로미움 브라우저 글꼴 보강 모드 저장 및 적용 완료: %s (%s)\n";
    m["cli.msg.chromium_boost_err"] = L"[오류] 알 수 없는 크로미움 보강 모드 '%s' (사용 가능: off | hanja | all)\n";
    m["cli.msg.channel_ok"]         = L"[saeot] 업데이트 채널 저장 완료: %s (%s)\n";
    m["cli.msg.channel_err"]        = L"[오류] 알 수 없는 업데이트 채널 '%s' (사용 가능: release | beta)\n";
    m["cli.msg.update_banner"]      = L"  ★ [업데이트 · %s 채널] 새 버전 %s (%s) 사용 가능 (현재 v%s) — 'saeot_cli upgrade'로 업그레이드\n";
    m["cli.msg.install_user"]   = L"\n[권한 안내] 일반 사용자 권한으로 설치 중입니다. 전체 Windows 11 UI 적용은 관리자 PowerShell 실행을 권장합니다.\n\n";
    m["cli.msg.install_admin"]  = L"[saeot] ★ 관리자 권한 자동 실행 작업 등록 완료 (Task Scheduler /RL HIGHEST: %d/%d).\n";
    m["cli.msg.install_hkcu"]   = L"[saeot] 일반 권한 자동 실행 등록 완료 (HKCU\\Run).\n";
    m["cli.msg.install_done"]   = L"[saeot] ● 설치 및 시작 완료! 트레이 아이콘이 초록색이면 활성화 상태입니다. (긴급 복구: Ctrl+Alt+Shift+F12)\n";
    m["cli.msg.uninstall_user"] = L"[권한 안내] 일반 권한으로 제거 중입니다. 관리자 자동 실행 작업 삭제는 관리자 PowerShell 실행을 권장합니다.\n";
    m["cli.msg.uninstall_done"] = L"[saeot] ✓ 완전 제거 및 Windows 순정 폰트 복원 완료.\n";
    m["cli.msg.busy"]           = L"[안내] 다른 새옷 작업이 진행 중이어서 대기 시간이 초과되었습니다. 잠시 후 다시 시도해 주세요.\n";
    m["cli.msg.upgrade_busy"]   = L"[안내] 이미 다른 새옷 업그레이드 또는 설치가 진행 중입니다. 완료 후 다시 시도해 주세요.\n";
    m["cli.msg.unknown_cmd"]    = L"[오류] 알 수 없는 명령어 '%s'. 'saeot_cli help'로 사용법을 확인하세요.\n";

    // CLI Font Substitution
    m["cli.fontsub.hdr"]            = L"\n[새옷 (saeot) 폰트 교체 설정]\n";
    m["cli.fontsub.config_path"]    = L"  설정 파일:         %s\n";
    m["cli.fontsub.priority_line"]  = L"  적용 우선순위:     1순위 폰트군 별 대체 규칙  >  2순위 윈도우 UI 시스템 폰트 교체  >  3순위 공통 스타일 대표 폰트 교체\n";
    m["cli.fontsub.master_state"]   = L"  폰트 대체 활성화:  %s\n";
    m["cli.fontsub.winui_state"]    = L"  윈도우 UI 교체:    %s\n";
    m["cli.fontsub.common_state"]   = L"  공통 스타일 교체:  %s\n";
    m["cli.fontsub.winui_toggled"]  = L"[saeot] 윈도우 UI 시스템 폰트 교체가 저장 및 적용되었습니다: %s\n";
    m["cli.fontsub.winui_set"]      = L"[saeot] 윈도우 UI [%s] 폰트 저장 및 적용 완료: %s\n";
    m["cli.fontsub.winui_size_set"]     = L"[saeot] 윈도우 UI [%s] 폰트 크기 저장 및 적용 완료: %d pt\n";
    m["cli.fontsub.winui_size_cleared"] = L"[saeot] 윈도우 UI [%s] 폰트 크기를 시스템 기본값(%d pt)으로 복원했습니다.\n";
    m["cli.fontsub.err_size"]           = L"[saeot] 오류: 폰트 크기는 %d~%d 사이의 정수(pt) 또는 default/clear를 입력해 주세요.\n";
    m["cli.fontsub.on_label"]       = L"● 켜짐";
    m["cli.fontsub.off_label"]      = L"○ 꺼짐";
    m["cli.fontsub.sys_default"]    = L"(미지정 — 시스템 기본)";
    m["cli.fontsub.not_installed"]  = L" [미설치 — 시스템 기본 사용]";
    m["cli.fontsub.not_inst_src"]   = L" [미설치]";
    m["cli.fontsub.rules_hdr"]      = L"\n  [1순위 · 폰트군 별 대체 규칙: %s (%zu개)]\n";
    m["cli.fontsub.rules_toggled"]  = L"[saeot] 폰트군 별 대체 규칙 교체가 저장 및 적용되었습니다: %s\n";
    m["cli.fontsub.rules_empty"]    = L"    (등록된 규칙이 없습니다. 'saeot_cli fontsub add \"원본1,원본2\" \"대상폰트\"'로 추가하세요.)\n";
    m["cli.fontsub.saved_on"]       = L"[saeot] ● 폰트 교체 기능이 활성화되어 저장 및 적용되었습니다.\n";
    m["cli.fontsub.saved_off"]      = L"[saeot] ○ 폰트 교체 기능이 비활성화되어 저장 및 적용되었습니다.\n";
    m["cli.fontsub.common_toggled"] = L"[saeot] 공통 스타일 폰트 교체가 저장 및 적용되었습니다: %s\n";
    m["cli.fontsub.common_set"]     = L"[saeot] 공통 스타일 [%s] 대표 폰트 저장 및 적용 완료: %s\n";
    m["cli.fontsub.common_warn_missing"] = L"  [안내] '%s'은(는) 현재 시스템에 설치되어 있지 않아 적용 시 시스템 기본값이 사용됩니다.\n";
    m["cli.fontsub.rule_added"]     = L"[saeot] 규칙 #%zu 추가 및 적용 완료.\n";
    m["cli.fontsub.rule_updated"]   = L"[saeot] 규칙 #%zu 수정 및 적용 완료.\n";
    m["cli.fontsub.rule_removed"]   = L"[saeot] 규칙 #%zu 삭제 및 적용 완료.\n";
    m["cli.fontsub.rules_cleared"]  = L"[saeot] 모든 특정 폰트 대체 규칙(%zu개)이 삭제 및 적용되었습니다.\n";
    m["cli.fontsub.err_index"]      = L"[오류] 잘못된 규칙 번호 '%s' (유효 범위: 0 ~ %zu)\n";
    m["cli.fontsub.err_src_index"]  = L"[오류] 원본 폰트 '%s'을(를) 규칙 #%zu에서 찾을 수 없습니다.\n";
    m["cli.fontsub.err_args"]       = L"[오류] 인자가 부족하거나 잘못되었습니다. 'saeot_cli fontsub help'로 사용법을 확인하세요.\n";
    m["cli.fontsub.installed_hdr"]  = L"\n[시스템 설치 폰트 목록: %zu개]\n";
    m["cli.fontsub.fallback_toggled"]     = L"[saeot] 규칙 #%zu 시스템 기본 폰트 폴백 저장 및 적용 완료: %s\n";
    m["cli.fontsub.region_set"]           = L"[saeot] 규칙 #%zu [%s] 보완 폰트 저장 및 적용 완료: %s\n";
    m["cli.fontsub.region_cleared"]       = L"[saeot] 규칙 #%zu [%s] 보완 폰트 해제 및 적용 완료.\n";
    m["cli.fontsub.region_warn_uncovered"]= L"  [주의] '%s' 폰트는 [%s] 문자 영역을 충분히 지원하지 않습니다.\n";
    m["cli.fontsub.err_region"]           = L"[오류] 알 수 없는 문자 영역 '%s'. 'saeot_cli fontsub regions'로 영역 목록을 확인하세요.\n";
    m["cli.fontsub.regions_hdr"]          = L"\n[문자 영역 키 목록 (%zu개)]\n";
    m["cli.fontsub.rule_fallback_line"]   = L"      원본 외 영역 시스템 기본 폰트: %s\n";
    m["cli.fontsub.rule_missing_line"]    = L"      대체 폰트 누락 원본 영역:       %s\n";
    m["cli.fontsub.rule_region_fb_line"]  = L"      영역별 보완 폰트:               %s\n";
    m["cli.fontsub.winui_fallback_toggled"]  = L"[saeot] 윈도우 UI [%s] 미지정 영역 시스템 UI 기본 폰트 폴백 저장 및 적용 완료: %s\n";
    m["cli.fontsub.winui_region_set"]        = L"[saeot] 윈도우 UI [%s] [%s] 보완 폰트 저장 및 적용 완료: %s\n";
    m["cli.fontsub.winui_region_cleared"]    = L"[saeot] 윈도우 UI [%s] [%s] 보완 폰트 해제 및 적용 완료.\n";
    m["cli.fontsub.common_fallback_toggled"] = L"[saeot] 공통 스타일 [%s] 미지정 영역 시스템 UI 기본 폰트 폴백 저장 및 적용 완료: %s\n";
    m["cli.fontsub.common_region_set"]       = L"[saeot] 공통 스타일 [%s] [%s] 보완 폰트 저장 및 적용 완료: %s\n";
    m["cli.fontsub.common_region_cleared"]   = L"[saeot] 공통 스타일 [%s] [%s] 보완 폰트 해제 및 적용 완료.\n";
    m["cli.fontsub.slot_fallback_line"]      = L"      미지정 영역 시스템 UI 기본 폰트: %s\n";
    m["cli.fontsub.slot_missing_line"]       = L"      렌더링 불가 주요 문자 영역:      %s\n";
    m["cli.fontsub.slot_region_fb_line"]     = L"      영역별 보완 폰트:                %s\n";
    m["cli.fontsub.cycle_blocked_tag"]    = L" [무한 순환 차단 — 렌더링 시 미사용]";
    m["cli.fontsub.cycle_ok"]             = L"  순환 참조 검사:    ✓ 무한 순환 충돌 없음\n";
    m["cli.fontsub.cycle_found"]          = L"  순환 참조 검사:    ⚠ 무한 순환 충돌 %zu건 감지됨 (렌더링 시 해당 대체값 자동 미사용)\n";
    m["cli.fontsub.reboot_required"]= L"\n[!] 시스템 재시작 권장\n  레거시 Windows UI 시스템 폰트 영역(%s)이 변경되었습니다.\n  Windows가 부팅 시 로드하는 영역이므로 완전한 반영을 위해 시스템을 다시 시작하는 것을 권장합니다.\n";
    m["cli.fontsub.reboot_restore"] = L"\n[!] 시스템 재시작 권장\n  레거시 Windows UI 시스템 폰트 영역(%s)이 원래 기본값으로 복원되었습니다.\n  원래 상태로 완전히 복원하려면 시스템을 다시 시작하는 것을 권장합니다.\n";
    m["cli.fontsub.reboot_admin_note"] = L"  [참고] 관리자 권한 엔진이 실행 중이지 않아 HKLM FontSubstitutes(MS Shell Dlg / Segoe UI)는 동기화되지 않았습니다.\n         관리자 권한 터미널에서 실행하거나 'saeot_cli install'로 백그라운드 엔진을 등록하세요.\n";
    m["cli.fontsub.usage"]          =
        L"\n[saeot_cli fontsub 사용법]\n"
        L"  우선순위: 1순위 특정 폰트군별 교체  >  2순위 윈도우 UI 시스템 폰트  >  3순위 공통 스타일\n\n"
        L"  saeot_cli fontsub [status|list]                         현재 폰트 교체 설정·우선순위 조정 확인\n"
        L"  saeot_cli fontsub on | off                              폰트 대체 기능 전체 활성화 / 비활성화\n"
        L"  saeot_cli fontsub rules on | off                        폰트군 별 대체 규칙 활성화 / 비활성화\n"
        L"  saeot_cli fontsub winui on | off                        윈도우 UI 시스템 폰트 교체 활성화 / 비활성화\n"
        L"  saeot_cli fontsub winui <컴포넌트> <폰트|clear>          윈도우 UI 컴포넌트별 폰트 지정\n"
        L"  saeot_cli fontsub winui fallback <컴포넌트> on|off      윈도우 UI 미지정 영역 시스템 UI 기본 폰트 폴백\n"
        L"  saeot_cli fontsub winui region <컴포넌트> <영역> <폰트|clear>  윈도우 UI 누락 영역 보완 폰트 지정/해제\n"
        L"      컴포넌트: system | caption | smcaption | menu | message | status | icon\n"
        L"  saeot_cli fontsub common on | off                       공통 스타일 폰트 교체 활성화 / 비활성화\n"
        L"  saeot_cli fontsub common sans|serif|mono <폰트|clear>   대표 폰트 지정 (clear로 시스템 기본 복원)\n"
        L"  saeot_cli fontsub common fallback sans|serif|mono on|off       공통 스타일 미지정 영역 시스템 UI 기본 폰트 폴백\n"
        L"  saeot_cli fontsub common region sans|serif|mono <영역> <폰트|clear>  공통 스타일 누락 영역 보완 폰트 지정/해제\n"
        L"  saeot_cli fontsub add <원본1,원본2,...> <대상폰트>       특정 폰트군별 대체 규칙 행 추가 (1순위)\n"
        L"  saeot_cli fontsub edit <행번호> <원본1,...> <대상>      기존 규칙 행 전체 수정 (0부터 시작)\n"
        L"  saeot_cli fontsub add-source <행번호> <원본폰트>        규칙에 원본 폰트 추가\n"
        L"  saeot_cli fontsub remove-source <행번호> <인덱스|이름>   규칙에서 특정 원본 폰트 제거\n"
        L"  saeot_cli fontsub set-target <행번호> <대상|clear>      규칙의 대체 대상 폰트 변경 또는 비우기\n"
        L"  saeot_cli fontsub fallback <행번호> on|off              원본 외/미지정 영역 시스템 기본 폰트 폴백\n"
        L"  saeot_cli fontsub region <행번호> <영역> <폰트|clear>    누락 영역별 보완 폰트 지정 또는 해제\n"
        L"  saeot_cli fontsub regions [행번호|영역]                  지원 문자 영역 목록 또는 지원 폰트 조회\n"
        L"  saeot_cli fontsub remove <행번호>                       특정 규칙 행 삭제\n"
        L"  saeot_cli fontsub clear                                 모든 특정 폰트 대체 규칙 삭제\n"
        L"  saeot_cli fontsub installed [검색어]                     시스템에 등록된 폰트 이름 검색/목록\n\n";

    // macOS Keyboard Input (Special Characters + Subword Navigation)
    m["menu.macinput.chars"]            = L"macOS 특수문자 단축키";
    m["menu.macinput.subword"]          = L"macOS식 서브워드 커서 이동";
    m["balloon.macinput_saved.title"]   = L"macOS 키 입력 설정 적용 완료";
    m["balloon.macinput_saved.msg"]     = L"특수문자 단축키: %s · 서브워드 이동: %s";
    m["gui.macinput.page_title"]        = L"macOS 키 입력 지원";
    m["gui.macinput.exp_badge"]         = L"실험적";
    m["gui.macinput.exp_desc"]          = L"macOS ⌥ 특수문자 단축키와 CamelCase·기호 서브워드 커서 이동·삭제를 Windows에서 제공합니다.";
    m["macinput.trigger.capslock"]      = L"CapsLock";
    m["macinput.trigger.auto_kr106"]    = L"자동 (한국어 103/106키 감지 → 왼쪽 Alt)";
    m["macinput.trigger.auto_std"]      = L"자동 (표준 키보드 감지 → 양쪽 Alt)";
    m["macinput.trigger.lalt"]          = L"왼쪽 Alt (Left Alt)";
    m["macinput.trigger.ralt"]          = L"오른쪽 Alt (Right Alt / AltGr)";
    m["macinput.trigger.bothalt"]       = L"양쪽 Alt (Left / Right Alt)";
    m["macinput.trigger.rctrl"]         = L"오른쪽 Ctrl (Right Ctrl)";
    m["macinput.trigger.ctrlalt"]       = L"Ctrl + Alt 조합";
    m["macinput.trigger_sym.capslock"]  = L"⇪";
    m["macinput.trigger_sym.lalt"]      = L"왼쪽 ⌥";
    m["macinput.trigger_sym.ralt"]      = L"오른쪽 ⌥";
    m["macinput.trigger_sym.bothalt"]   = L"양쪽 ⌥";
    m["macinput.trigger_sym.rctrl"]     = L"오른쪽 ⌃";
    m["macinput.trigger_sym.ctrlalt"]   = L"⌃ + ⌥";
    m["macinput.deadkey.none"]          = L"결합 안함";
    m["macinput.deadkey.combine"]       = L"결합 부호 입력 활성화";
    m["gui.macinput.capslock_advantage"]= L"CapsLock을 트리거 키로 지정하면 왼손 홈 로우에서 바로 누를 수 있고 Windows·브라우저·IDE의 기존 Alt/Ctrl 단축키나 한/영 키와 전혀 충돌하지 않으며, 다른 키 조합 없이 단독으로 누르거나 계속 누르고 있으면 원래 CapsLock 동작(전환·길게 누르기)도 그대로 유지됩니다.";
    m["gui.macinput.chars.capslock_note"]= L"⇪를 트리거 키로 지정하면 왼손 홈 로우에서 바로 누를 수 있고 기존 ⌥/⌃ 단축키나 한/영 키와 충돌하지 않으며, 단독으로 짧게 누르거나 길게 누르면 원래 ⇪ 동작도 그대로 유지됩니다.";
    m["macinput.fallback.ctrl"]         = L"Windows 단어 이동·삭제(Ctrl+←/→/BS/Del) 폴백";
    m["macinput.fallback.passthrough"]  = L"원본 입력(트리거 키 + ←/→/BS/Del) 그대로 수용";
    m["gui.macinput.safety_title"]      = L"안티치트·게임 자동 보호 및 훅 즉시 해제";
    m["gui.macinput.safety_desc"]       = L"두 기능 모두 기본값은 꺼짐이며, 활성화된 기능이 없거나 안티치트·보호 게임이 실행되면 키보드 훅(WH_KEYBOARD_LL)이 시스템에서 완전히 해제됩니다.";
    m["gui.macinput.tab.chars"]         = L"macOS 특수문자 단축키";
    m["gui.macinput.tab.subword"]       = L"macOS식 서브워드 커서 이동";
    m["gui.macinput.chars.title"]       = L"macOS ⌥ 특수문자 단축키 (94종 · 물리 키 위치 기준)";
    m["gui.macinput.chars.desc"]        = L"한/영 입력 상태와 무관하게 물리 키 위치 기준으로 macOS 특수문자를 입력합니다. 결합 부호 5종(` · E · U · I · N)은 결합 안함 또는 결합 부호 입력 활성화 중 선택할 수 있으며, 체크 해제한 항목은 원본 키로 전달됩니다.";
    m["gui.macinput.chars.trigger_lbl"] = L"기본 트리거 키 선택";
    m["gui.macinput.chars.deadkey_lbl"] = L"결합 부호 입력 방식";
    m["gui.macinput.kb_badge_kr106"]    = L"감지된 키보드: 한국어 103/106키 — 자동 선택 시 왼쪽 Alt 사용 (오른쪽 한/영 키 보존)";
    m["gui.macinput.kb_badge_std"]      = L"감지된 키보드: 표준 키보드 — 자동 선택 시 양쪽 Alt 사용";
    m["gui.macinput.chars.kb_badge_kr106"] = L"감지된 키보드: 한국어 103/106키 (오른쪽 ⌥ 위치는 한/영 키로 사용)";
    m["gui.macinput.chars.kb_badge_std"]   = L"감지된 키보드: 표준 키보드 (양쪽 ⌥ 사용 가능)";
    m["gui.macinput.deadkey_note"]      = L"결합 안함: 데드키 5종 (%s+`, %s+E, %s+U, %s+I, %s+N)을 조합 대기 없이 해당 기호로 즉시 입력합니다.";
    m["gui.macinput.deadkey_note_combine"] = L"결합 부호 활성: %s+`, %s+E, %s+U, %s+I, %s+N 후 모음·n을 이어 누르면 조합 문자로 입력됩니다 (예: %s+E → e = é, ⇧+E = É · 공백 = 단독 기호 · ⌫/⎋ = 취소).";
    m["gui.macinput.excl.title"]        = L"예외 프로그램 (원본 입력 유지)";
    m["gui.macinput.excl.desc"]         = L"아래에 등록된 실행 파일이 활성 창일 때는 키 입력을 가로채지 않고 원본 입력을 그대로 전달합니다.";
    m["gui.macinput.excl.placeholder"]  = L"프로세스 이름 입력 (예: code.exe, idea64.exe, windowsterminal.exe)";
    m["gui.macinput.excl.add_btn"]      = L"+ 추가";
    m["gui.macinput.excl.empty"]        = L"등록된 예외 프로그램이 없습니다. 위 입력란에서 실행 파일 이름(.exe)을 추가하세요.";
    m["gui.macinput.list.title"]        = L"macOS 특수문자 단축키 목록 (항목별 활성화 / 비활성화)";
    m["gui.macinput.list.count"]        = L"활성: %zu / %zu개 (비활성 항목은 원본 트리거 키 + 문자로 인식)";
    m["gui.macinput.list.search_placeholder"] = L"키, 기호 또는 이름으로 검색 (예: 애플, 유로, k, 2, ∞)...";
    m["gui.macinput.list.enable_all"]   = L"전체 선택";
    m["gui.macinput.list.disable_all"]  = L"전체 해제";
    m["gui.macinput.list.layer1"]       = L"⌥ + 키 (47개)";
    m["gui.macinput.list.layer2"]       = L"⌥ + ⇧ + 키 (47개)";
    m["gui.macinput.list.layer1_fmt"]   = L"%s + 키 (47개)";
    m["gui.macinput.list.layer2_fmt"]   = L"%s + ⇧ + 키 (47개)";
    m["gui.macinput.list.deadkey_badge"]= L"결합 안함";
    m["gui.macinput.list.deadkey_combine_badge"] = L"결합 부호";
    m["gui.macinput.list.no_match"]     = L"검색 조건과 일치하는 단축키가 없습니다.";
    m["gui.macinput.subword.title"]     = L"macOS식 서브워드(CamelCase + 기호) 커서 이동";
    m["gui.macinput.subword.desc"]      = L"트리거 키 + ← / → (Shift 함께 누르면 범위 선택) 입력 시 알파벳 대소문자 구분(CamelCase), 약어(XMLHttp), 숫자, 공백, 특수문자·기호 경계 단위로 커서를 이동하며, 트리거 키 + Backspace / Delete로 이전·다음 서브워드 단위로 삭제합니다. 기본값은 꺼짐이며 안티치트/게임 실행 시 동작하지 않습니다.";
    m["gui.macinput.subword.trigger_lbl"]   = L"서브워드 이동 트리거 키";
    m["gui.macinput.subword.fallback_lbl"]  = L"UIA 텍스트 조회가 불가능한 경우 처리 방식";
    m["gui.macinput.subword.fallback_desc"] = L"커스텀 캔버스·터미널·비밀번호 입력란 등 UI Automation 텍스트 조회가 불가한 컨트롤에서 Windows 기본 단어 이동·삭제(Ctrl+←/→/Backspace/Delete)로 폴백할지, 원본 입력(트리거+←/→/BS/Del)을 그대로 수용할지 선택합니다. (비편집 영역의 브라우저 뒤로/앞으로는 항상 원본 유지)";
    m["gui.macinput.subword.example_title"] = L"서브워드 경계 예시 및 테스트 입력란";
    m["gui.macinput.subword.example_stops"] = L"예시 경계: get|User|ID|_|v|2|.|cpp   ·   XML|Http|Request   ·   한글|Test|123";
    m["gui.macinput.subword.test_default"]  = L"getUserID_v2.cpp XMLHttpRequest 한글Test123 foo->bar";
    m["gui.macinput.btn_save_apply"]    = L"저장 및 적용";
    m["gui.macinput.dirty_hint"]        = L"저장되지 않은 변경 사항이 있습니다 — [저장 및 적용]을 눌러 반영하세요.";
    m["gui.macinput.status_summary"]    = L"특수문자 단축키: %s (%zu/94)   ·   서브워드 이동: %s";
    m["gui.macinput.key_legend"]        = L"※ 키 기호 참고: ⇪ CapsLock · ⌥ Alt · ⌃ Ctrl · ⇧ Shift · ⌘ Win · ▤ Menu · ⌫ Backspace · ⎋ Esc";

    // Google Docs PNG fallback & VS Code / JetBrains IDE subword bridge localization
    m["gui.macinput.chars.gdocs_title"]    = L"Google Docs 거부 문자 고해상도 투명 PNG 자동 붙여넣기";
    m["gui.macinput.chars.gdocs_exp_badge"]= L"실험적";
    m["gui.macinput.chars.gdocs_chk"]      = L"Google Docs에서 거부되는 특수문자 입력 시 투명 PNG로 자동 붙여넣기";
    m["gui.macinput.chars.gdocs_size_lbl"] = L"PNG 출력 해상도 (2ⁿ px):";
    m["gui.macinput.chars.gdocs_desc"]     = L"Google Docs에서 차단·누락되는 문자( 내장 BuildAppleLogoGlyph() 벡터 및 ◊ · ﬁ · ﬂ · ˇ ˘ ˙ ˚ ˛ ˝)를 현재 글자색 그대로 고해상도(기본 2048px · A4 가로폭 전체 확대 시에도 선명) 투명 PNG 래스터화 → Windows 11 클립보드 히스토리 제외 포맷과 함께 ⌃+V 후 해상도는 유지한 채 현재 글자 크기에 맞춰 자동 조절하고 원본 클립보드를 복원합니다.";
    m["gui.macinput.subword.ide_sync_note"]= L"트리거 키 변경 후 [저장 및 적용]을 누르면 이미 등록된 VS Code 계열·JetBrains IDE 키 바인딩도 새 트리거 키에 맞춰 자동으로 함께 업데이트됩니다.";

    m["macinput.vscode.auto"]           = L"연동 켠 VS Code는 멀티커서 네이티브 브리지로, 미연동·Electron/Monaco 앱은 TSF 읽기로 자동 지원 (권장)";
    m["macinput.vscode.keybindings"]    = L"Opt-in keybindings.json 네이티브 6명령 브리지";
    m["macinput.vscode.tsf"]            = L"saeot_hook64.dll 인프로세스 TSF(EditContext) 읽기";
    m["macinput.vscode.none"]           = L"개입 안함";
    m["gui.macinput.subword.vscode_title"]      = L"VS Code (Cursor · Windsurf · VSCodium 등) & Electron/Monaco 지원 방식";
    m["gui.macinput.subword.vscode_desc_auto"]  = L"keybindings.json 6명령 브리지가 등록된 VS Code 계열은 네이티브 멀티커서 명령에 맡기고, 미등록 VS Code 및 기타 Electron/Monaco 앱은 saeot_hook64.dll 인프로세스 TSF(EditContext) 읽기로 자동 지원합니다.";
    m["gui.macinput.subword.vscode_desc_kb"]    = L"등록된 VS Code 계열 편집기의 keybindings.json 네이티브 6명령(cursorWordPart*/deleteWordPart*)만 사용하며, 멀티커서 이동·삭제를 100% 네이티브로 유지합니다.";
    m["gui.macinput.subword.vscode_desc_tsf"]   = L"keybindings.json을 수정하지 않고 saeot_hook64.dll 인프로세스 TSF(EditContext) 읽기로 현재 줄 텍스트와 커서 위치를 조회해 서브워드 이동·삭제를 수행합니다.";
    m["gui.macinput.subword.vscode_desc_none"]  = L"VS Code 계열 편집기에서는 서브워드 이동·삭제에 전혀 개입하지 않고 원본 키 입력을 그대로 전달합니다.";
    m["gui.macinput.subword.vscode_status_hdr"] = L"keybindings.json 네이티브 6명령 등록 현황";
    m["gui.macinput.subword.vscode_btn_install"]= L"keybindings.json 6명령 등록";
    m["gui.macinput.subword.vscode_btn_remove"] = L"등록 해제";
    m["gui.macinput.subword.btn_refresh"]       = L"상태 새로고침";
    m["gui.macinput.subword.vscode_none_found"] = L"설치된 VS Code 계열 편집기(%APPDATA%\\Code·Cursor·Windsurf·VSCodium\\User)가 감지되지 않았습니다.";

    m["macinput.jetbrains.keymap"]      = L"Opt-in InDifferentHumpsMode 키맵 브리지";
    m["macinput.jetbrains.none"]        = L"개입 안함";
    m["gui.macinput.subword.jb_title"]          = L"JetBrains IDE (Rider · IntelliJ IDEA · PyCharm · WebStorm · CLion · Android Studio 등) 지원 방식";
    m["gui.macinput.subword.jb_desc_keymap"]    = L"기존 활성 키맵을 부모(parent)로 보존한 'saeot macOS Subword' 키맵에 6개 InDifferentHumpsMode 액션을 비파괴 등록합니다. 등록 후 IDE를 재시작하면 멀티캐럿까지 네이티브로 동작합니다.";
    m["gui.macinput.subword.jb_desc_none"]      = L"JetBrains IDE에서는 서브워드 이동·삭제에 전혀 개입하지 않고 원본 키 입력을 그대로 전달합니다.";
    m["gui.macinput.subword.jb_status_hdr"]     = L"JetBrains InDifferentHumpsMode 키맵 등록 현황";
    m["gui.macinput.subword.jb_btn_install"]    = L"InDifferentHumpsMode 키맵 등록";
    m["gui.macinput.subword.jb_btn_remove"]     = L"등록 해제 (원본 키맵 복원)";
    m["gui.macinput.subword.jb_none_found"]     = L"설치된 JetBrains IDE / Android Studio 설정 폴더(%APPDATA%\\JetBrains · %APPDATA%\\Google)가 감지되지 않았습니다.";

    // Developer & Development Info Card (General & Terms page)
    m["gui.gen.dev.title"]        = L"개발자 · 개발 정보";
    m["gui.gen.dev.subtitle"]     = L"새옷(saeot) 프로젝트의 개발자, 오픈소스 저장소 및 핵심 기술 스택 정보입니다.";
    m["gui.gen.dev.lbl_author"]    = L"개발자";
    m["gui.gen.dev.lbl_copyright"] = L"저작권";
    m["gui.gen.dev.lbl_license"]   = L"라이선스";
    m["gui.gen.dev.lbl_repo"]     = L"GitHub 저장소";
    m["gui.gen.dev.lbl_website"]  = L"공식 홈페이지";
    m["gui.gen.dev.lbl_build"]    = L"빌드 정보";
    m["gui.gen.dev.lbl_ui_stack"] = L"UI · 언어";
    m["gui.gen.dev.lbl_engine"]   = L"렌더링 · 후킹 엔진";
    m["gui.gen.dev.lbl_pipeline"] = L"지원 파이프라인";
    m["gui.gen.dev.val_license"]  = L"MIT License (오픈소스 · 무료)";
    m["gui.gen.dev.btn_github"]   = L"GitHub 저장소 열기";
    m["gui.gen.dev.btn_website"]  = L"공식 홈페이지 열기";
    m["gui.gen.dev.btn_issues"]   = L"이슈 · 버그 제보";
    m["gui.gen.dev.btn_copy"]     = L"개발 정보 복사";

    // Explicit Option Footnotes (Instant Apply vs. App/Explorer Restart vs. Re-login/Reboot)
    m["gui.footnote.chromium_boost"]   = L"※ 변경 사항은 크로미움 계열 브라우저(Chrome·Edge 등)를 재시작하면 적용됩니다.";
    m["gui.footnote.auto_gdi_scaling"] = L"※ 새로 실행되는 레거시 앱·대화상자부터 즉시 적용됩니다 (이미 열린 앱은 재시작 필요).";
    m["gui.footnote.fontsub.rules"]    = L"※ 후킹된 앱은 즉시 또는 앱 재시작 후 반영됩니다. 레거시 OS 시스템 폰트(FontSubstitutes)가 변경된 경우에만 시스템 재시작을 권장합니다.";
    m["gui.footnote.fontsub.winui"]    = L"※ 폰트 크기는 즉시 반영됩니다(일부 Windows 셸 UI는 탐색기 재시작 또는 재로그인 권장 · Firefox 탭/타이틀바 크기 지원 · Chrome 탭바는 Chromium 12px 고정 정책). 레거시 OS 대화상자 폰트 교체(FontSubstitutes)는 시스템을 다시 시작한 뒤 완전히 반영됩니다.";
    m["gui.footnote.fontsub.common"]   = L"※ 실행 중인 앱은 즉시 또는 앱 재시작 후 적용됩니다. 시스템 기본 Sans-serif(Segoe UI 등)가 레거시 FontSubstitutes에 연동된 경우 완전 적용을 위해 시스템 재시작을 권장합니다.";
    m["gui.footnote.mac.ide_restart"]  = L"※ 키맵 등록·변경 후 해당 IDE를 재시작해야 반영됩니다.";
    m["gui.footnote.apply_to_tray"]    = L"※ 변경 즉시 새옷 설정 창에 반영됩니다 (재시작·재부팅 불필요).";
    m["gui.fontsub.saved_metrics_instant"] = L"✓ 저장 및 즉시 적용됨 (WindowMetrics 갱신 완료 · 일부 셸 UI는 탐색기 재시작 또는 재로그인 시 반영)";
    m["gui.fontsub.replaced_badge_tip"]         = L"폰트 교체가 적용된 항목 (완전 적용을 위해 앱 또는 시스템 재시작 권장)";
    m["gui.fontsub.footnote.dirty"]             = L"변경됨 · [저장 및 적용]을 눌러 반영하세요";
    m["gui.fontsub.footnote.reboot_rec"]        = L"표시 항목 완전 적용을 위해 시스템 재시작 권장 (%zu개 교체 중)";
    m["gui.fontsub.footnote.reboot_rec_restore"] = L"기본값 복원됨 · 완전 적용을 위해 시스템 재시작 권장";
    m["gui.fontsub.footnote.active"]            = L"표시 항목 교체 적용 중 (%zu개 · 일부 앱은 재시작 시 반영)";
    m["gui.fontsub.footnote.saved_instant"]     = L"표시 항목 저장·적용됨 (%zu개 · 일부 셸 UI는 재로그인 시 반영)";
    m["gui.fontsub.footnote.none"]              = L"적용 중인 폰트 교체 없음";

    // Transparent NFD -> NFC Non-English Rendering & Clipboard Detection
    m["nfd.render.off"]              = L"끄기 (원본 NFD 그대로 표시)";
    m["nfd.render.nfc_only"]         = L"켜기 · NFC처럼 표시 (기본값)";
    m["nfd.clip.off"]                = L"끄기";
    m["nfd.clip.notify"]             = L"감지 시 알림 · 클릭으로 NFC 변환 (기본값)";
    m["nfd.clip.auto"]               = L"자동으로 클립보드를 NFC로 변환";
    m["gui.sec.nfd"]                 = L"NFD";
    m["gui.nfd.desc"]                = L"한글 자모 분리(ㅎㅏㄴㄱㅡㄹ), 일본어 탁점·반탁점, 베트남어·유럽어 결합 부호 등 NFD 문자열을 원본 파일명이나 데이터 변경 없이 NFC처럼 자연스럽게 표시합니다.";
    m["gui.lbl.nfd_render"]          = L"NFD → NFC 표시 방식";
    m["gui.footnote.nfd_render"]     = L"※ 즉시 반영됩니다. 실제 파일명·텍스트 원본은 변경하지 않고 화면 표시만 NFC로 조합합니다.";
    m["gui.lbl.nfd_clip"]            = L"클립보드 NFD 감지 및 변환";
    m["gui.footnote.nfd_clip"]       = L"※ 텍스트 복사 시에만 동작하며, 파일 복사(탐색기 파일 경로)는 안전하게 무시합니다.";
    m["gui.nfd.test.header"]         = L"실시간 NFC ↔ NFD 쌍방 편집 테스트";
    m["gui.nfd.test.desc"]           = L"NFC 또는 NFD 입력란 중 어느 쪽을 수정해도 반대쪽이 실시간으로 동기화됩니다.";
    m["gui.nfd.test.nfc_label"]      = L"NFC (조합형)";
    m["gui.nfd.test.nfd_label"]      = L"NFD (분해형)";
    m["gui.nfd.test.nfc_ph"]         = L"NFC 문자열을 입력하거나 붙여넣으세요...";
    m["gui.nfd.test.nfd_ph"]         = L"NFD 문자열을 입력하거나 붙여넣으세요...";
    m["gui.nfd.test.sample_ko"]      = L"한글";
    m["gui.nfd.test.sample_ja"]      = L"일본어";
    m["gui.nfd.test.sample_eu"]      = L"베트남·유럽";
    m["gui.nfd.test.sample_mix"]     = L"혼합";
    m["gui.nfd.test.meta_nfc"]       = L"UTF-16: %zu단위";
    m["gui.nfd.test.meta_nfd"]       = L"UTF-16: %zu단위 · NFD %zu개";
    m["menu.nfd_clip_normalize"]     = L"클립보드 NFD → NFC 변환 (%zu자 · \"%s\")";
    m["balloon.nfd_clip.title"]      = L"클립보드에서 NFD 문자열 감지됨";
    m["balloon.nfd_clip.msg"]        = L"%zu개 분해 문자가 감지되었습니다 (\"%s\"). 이 알림을 클릭하거나 트레이 메뉴에서 즉시 NFC로 변환할 수 있습니다.";
    m["balloon.nfd_clip_auto.title"] = L"클립보드 NFD → NFC 자동 변환됨";
    m["balloon.nfd_clip_auto.msg"]   = L"%zu개 NFD 분해 문자를 표준 NFC로 자동 변환했습니다 (\"%s\").";
    m["balloon.nfd_clip_done.title"] = L"클립보드 NFC 변환 완료";
    m["balloon.nfd_clip_done.msg"]   = L"%zu개 NFD 분해 문자를 표준 NFC로 변환해 클립보드에 반영했습니다 (\"%s\").";

    // System Settings Tab (Shortcut Arrow & UAC Admin Shield Overlays per Major Icon Size)
    m["gui.nav.system"]                  = L"시스템 디자인 설정";
    m["gui.sys.banner.title"]            = L"Windows 셸 아이콘 오버레이 설정";
    m["gui.sys.banner.desc"]             = L"바로가기 화살표와 관리자 권한 방패 아이콘을 숨기거나 아이콘 디자인을 해치지 않는 미니멀 디자인으로 주요 아이콘 크기별 교체합니다.";
    m["gui.sys.shortcut.title"]          = L"바로가기 화살표 오버레이 (좌측 하단 · Shell Icons\\29)";
    m["gui.sys.shortcut.desc"]           = L".lnk 바로가기 아이콘 좌측 하단의 큰 화살표 상자를 주요 아이콘 크기별로 숨기거나 아이콘을 가리지 않는 미니멀 오버레이로 교체합니다.";
    m["gui.sys.shield.title"]            = L"관리자 권한 방패 오버레이 (우측 하단 · Shell Icons\\77)";
    m["gui.sys.shield.desc"]             = L"관리자 권한 실행 파일·바로가기 우측 하단의 커다란 UAC 방패 아이콘을 주요 아이콘 크기별로 숨기거나 간결한 오버레이로 교체합니다.";
    m["gui.sys.quick_all"]               = L"모든 크기에 일괄 적용:";
    m["gui.sys.preview.title"]           = L"주요 아이콘 크기별 실시간 미리보기 (실제 생성되는 다중 해상도 .ico와 동일)";
    m["gui.sys.size.16"]                 = L"소형 (16~24 px)";
    m["gui.sys.size.32"]                 = L"보통 (32~40 px)";
    m["gui.sys.size.48"]                 = L"큰 아이콘 (48~64 px)";
    m["gui.sys.size.96"]                 = L"아주 큰 아이콘 (96~256 px)";
    m["gui.sys.size.16_short"]           = L"16 px";
    m["gui.sys.size.32_short"]           = L"32 px";
    m["gui.sys.size.48_short"]           = L"48 px";
    m["gui.sys.size.96_short"]           = L"96 px+";
    m["gui.sys.style.default"]           = L"Windows 기본";
    m["gui.sys.style.hidden"]            = L"숨기기 (표시 안함)";
    m["gui.sys.style.shortcut.minimal"]  = L"미니멀 모서리 화살표";
    m["gui.sys.style.shortcut.badge"]    = L"미니멀 글래스 배지";
    m["gui.sys.style.shortcut.dot"]      = L"초미니멀 코너 도트";
    m["gui.sys.style.shield.minimal"]    = L"미니 모노크롬 방패";
    m["gui.sys.style.shield.badge"]      = L"미니 글래스 컬러 방패";
    m["gui.sys.style.shield.dot"]        = L"초미니멀 권한 도트";
    m["gui.sys.style.custom"]            = L"사용자 지정 .ico 파일";
    m["gui.sys.custom_ico.lbl"]          = L"사용자 지정 .ico 경로:";
    m["gui.sys.custom_ico.placeholder"]  = L"예: C:\\Icons\\my_overlay.ico (비어 있으면 Windows 기본 사용)";
    m["gui.sys.custom_ico.browse"]       = L"찾아보기...";
    m["gui.sys.footnote"]                = L"※ [적용 및 탐색기 다시 시작]을 누르면 재부팅 없이 2초 내 즉시 반영됩니다. 탐색기를 다시 시작하지 않을 경우 재로그인 또는 시스템 재부팅 후 적용됩니다. 모든 크기를 'Windows 기본'으로 되돌리면 원본 레지스트리가 깨끗하게 복원됩니다.";
    m["gui.sys.btn.save_apply"]          = L"저장 및 적용";
    m["gui.sys.btn.apply_restart_exp"]   = L"적용 및 탐색기 다시 시작 (즉시 반영)";
    m["gui.sys.btn.reset_default"]       = L"Windows 기본으로 복원";
    m["gui.sys.status.clean"]            = L"저장된 설정과 일치합니다.";
    m["gui.sys.status.dirty"]            = L"저장되지 않은 변경 사항이 있습니다 — 적용 버튼을 눌러 반영하세요.";
    m["gui.sys.status.applied"]          = L"✓ 적용 완료 — 탐색기를 다시 시작하거나 재로그인하면 아이콘이 갱신됩니다.";
    m["gui.sys.status.applied_restarted"]= L"✓ 적용 및 탐색기 아이콘 캐시 새로고침 완료 (재부팅 없이 즉시 반영됨)";
    m["gui.sys.status.reset"]            = L"✓ Windows 순정 아이콘 오버레이로 복원했습니다.";
    m["gui.sys.status.need_admin"]       = L"⚠ HKLM Shell Icons 변경에는 관리자 권한이 필요합니다.";
    m["gui.sys.status.failed"]           = L"✗ 아이콘 파일 생성 또는 적용에 실패했습니다.";
    m["gui.sys.status.restarting"]       = L"탐색기 아이콘 캐시를 정리하고 탐색기를 다시 시작하는 중...";
    m["balloon.sysicons_saved.title"]    = L"새옷 (saeot) — 시스템 아이콘";
    m["balloon.sysicons_saved.msg"]      = L"바로가기 화살표·관리자 방패 아이콘 설정을 적용했습니다.";
    m["balloon.sysicons_saved.msg_restarted"] = L"아이콘 캐시를 정리하고 탐색기를 다시 시작해 즉시 반영했습니다.";

    // Rendering & Compatibility Sub-Tabs (Exclusion List)
    m["gui.rend.tab.rendering"]          = L"렌더링";
    m["gui.rend.tab.compat"]             = L"호환성";
    m["gui.compat.title"]                = L"렌더링 예외 리스트";
    m["gui.compat.desc"]                 = L"목록에 활성화된 프로그램에는 새옷의 폰트 렌더링을 적용하지 않습니다. 왼쪽 토글을 끄면 목록에 유지한 채 일시적으로 렌더링을 다시 적용할 수 있습니다.";
    m["gui.compat.add_placeholder"]      = L"실행 파일명 또는 경로 입력 (예: app.exe)";
    m["gui.compat.comment_placeholder"]  = L"간단한 코멘트 (선택 · 예: UI 글꼴 깨짐, 사내 프로그램)";
    m["gui.compat.btn.browse"]           = L"찾아보기...";
    m["gui.compat.btn.add"]              = L"추가";
    m["gui.compat.btn.remove"]           = L"제거";
    m["gui.compat.search_placeholder"]   = L"예외 목록 검색 (예: exe 이름, 코멘트, 분류)...";
    m["gui.compat.summary_fmt"]          = L"사용자 예외 %zu개 (활성 %zu개) · 기본 예외 %zu개";
    m["gui.compat.sec.user"]             = L"사용자 지정 예외 프로그램";
    m["gui.compat.user_empty"]           = L"추가된 사용자 예외가 없습니다. 위 입력란에 실행 파일명(.exe)을 입력하거나 찾아보기로 추가하세요.";
    m["gui.compat.sec.builtin"]          = L"기본 호환성 예외 프로그램";
    m["gui.compat.builtin_badge"]        = L"기본 예외 · 편집 불가";
    m["gui.compat.builtin_note"]         = L"시스템 안정성과 게임·보안 호환성을 위해 기본적으로 새옷 렌더링에서 제외되는 프로그램 목록입니다.";
    m["gui.compat.no_match"]             = L"검색어와 일치하는 예외 프로그램이 없습니다.";
    m["gui.compat.toggle_tip"]           = L"목록에 유지하면서 예외 적용을 활성화하거나 비활성화합니다.";
    m["gui.compat.state.active"]         = L"예외 적용 중";
    m["gui.compat.state.inactive"]       = L"비활성";
    m["gui.compat.locked_label"]         = L"편집 불가";
    m["gui.compat.locked_tip"]           = L"호환성과 시스템 보호를 위해 항상 제외되는 기본 항목입니다.";
    m["gui.compat.cat.system"]           = L"OS 핵심";
    m["gui.compat.cat.security"]         = L"보안 · 안티치트";
    m["gui.compat.cat.gpu"]              = L"GPU 데몬";
    m["gui.compat.cat.cli"]              = L"CLI · 백그라운드";
    m["gui.compat.cat.saeot"]            = L"새옷 내부";
    m["gui.compat.msg.invalid"]          = L"유효한 실행 파일명(예: app.exe)을 입력하세요.";
    m["gui.compat.msg.already_builtin"]  = L"'%s'은(는) 이미 기본 호환성 예외 목록에 포함되어 있습니다.";
    m["gui.compat.msg.duplicate"]        = L"'%s'은(는) 이미 사용자 예외 목록에 활성화되어 있습니다.";
    m["gui.compat.msg.added"]            = L"'%s'을(를) 렌더링 예외 목록에 추가하고 적용했습니다.";
    m["gui.compat.msg.removed"]          = L"'%s'을(를) 렌더링 예외 목록에서 제거했습니다.";
    m["gui.compat.msg.enabled"]          = L"'%s'의 렌더링 예외를 활성화했습니다.";
    m["gui.compat.msg.disabled"]         = L"'%s'의 렌더링 예외를 비활성화했습니다 (목록 유지).";
    m["gui.compat.msg.comment_updated"]  = L"'%s' 항목의 코멘트를 업데이트했습니다.";

    // macOS Keyboard Input Top Tabs & Compatibility Exclusion List
    m["gui.macinput.top.main"]                     = L"macOS식 키 입력";
    m["gui.macinput.top.compat"]                   = L"호환성";
    m["gui.macinput.compat.title"]                 = L"macOS 키 입력 예외 리스트";
    m["gui.macinput.compat.desc"]                  = L"목록에 활성화된 프로그램이 활성 창일 때는 macOS 특수문자 단축키나 서브워드 커서 이동을 적용하지 않고 원본 키 입력을 그대로 전달합니다. 왼쪽 토글을 끄면 목록에 유지한 채 일시적으로 다시 적용할 수 있습니다.";
    m["gui.macinput.compat.comment_placeholder"]   = L"간단한 코멘트 (선택 · 예: 자체 단축키 충돌, 원격 데스크톱)";
    m["gui.macinput.compat.target_lbl"]            = L"적용 대상";
    m["gui.macinput.compat.target.both"]           = L"모두 (특수문자 + 서브워드)";
    m["gui.macinput.compat.target.chars"]          = L"macOS 특수문자 단축키만";
    m["gui.macinput.compat.target.subword"]        = L"macOS식 서브워드 커서 이동만";
    m["gui.macinput.compat.summary_fmt"]           = L"특수문자 %zu개 (활성 %zu개) · 서브워드 %zu개 (활성 %zu개) · 기본 예외 %zu개";
    m["gui.macinput.compat.sec.chars"]             = L"macOS 특수문자 단축키 예외 프로그램";
    m["gui.macinput.compat.chars_empty"]           = L"추가된 특수문자 단축키 예외가 없습니다. 위 입력란에 실행 파일명(.exe)을 입력하거나 찾아보기로 추가하세요.";
    m["gui.macinput.compat.sec.subword"]           = L"macOS식 서브워드 커서 이동 예외 프로그램";
    m["gui.macinput.compat.subword_empty"]         = L"추가된 서브워드 커서 이동 예외가 없습니다. 위 입력란에 실행 파일명(.exe)을 입력하거나 찾아보기로 추가하세요.";
    m["gui.macinput.compat.builtin_note"]          = L"안티치트 오탐 방지와 게임 호환성을 위해 기본적으로 macOS 키 입력 훅에서 자동 제외되는 프로그램·규칙 목록입니다.";
    m["gui.macinput.compat.cat.active_ac"]         = L"안티치트 · 즉시 해제";
    m["gui.macinput.compat.cat.idle_ac"]           = L"안티치트 상주 서비스";
    m["gui.macinput.compat.cat.game_auto"]         = L"게임 자동 감지";
    m["gui.macinput.compat.msg.added"]             = L"'%s'을(를) macOS 키 입력 예외 목록에 추가하고 적용했습니다.";
    m["gui.macinput.compat.msg.removed"]           = L"'%s'을(를) macOS 키 입력 예외 목록에서 제거했습니다.";
    m["gui.macinput.compat.msg.enabled"]           = L"'%s'의 macOS 키 입력 예외를 활성화했습니다.";
    m["gui.macinput.compat.msg.disabled"]          = L"'%s'의 macOS 키 입력 예외를 비활성화했습니다 (목록 유지).";
    m["gui.macinput.compat.msg.duplicate"]         = L"'%s'은(는) 선택한 예외 목록에 이미 활성화되어 있습니다.";
    m["gui.macinput.compat.msg.already_builtin"]   = L"'%s'은(는) 이미 기본 호환성 예외(안티치트·게임 보호)에 포함되어 있습니다.";
    m["gui.macinput.compat.msg.comment_updated"]   = L"'%s' 항목의 코멘트를 업데이트했습니다.";

    // Install / Update Completion Restart Recommendation Dialog
    m["gui.rst.setup_title_install"] = L"새옷 (saeot) 설치 완료";
    m["gui.rst.setup_title_upgrade"] = L"새옷 (saeot) 업데이트 설치 완료";
    m["gui.rst.setup_hdr_install"]   = L"v%s 설치가 완료되었습니다 — 시스템 재시작을 권장합니다";
    m["gui.rst.setup_hdr_upgrade"]   = L"v%s 업데이트가 완료되었습니다 — 시스템 재시작을 권장합니다";
    m["gui.rst.setup_hooked_hdr"]    = L"이전 버전을 사용 중인 실행 프로세스 (%zu개):";
    m["gui.rst.recommend_title"]     = L"시스템 재시작 권장";
    m["gui.rst.recommend_msg"]       = L"모든 실행 중인 앱, 시스템 UI, 셸 아이콘 오버레이 및 폰트 캐시에 새옷을 완전히 반영하려면 시스템 재시작을 권장합니다.";
    m["gui.rst.explorer_hint"]       = L"지금 전체 재시작이 어렵다면 'Explorer 재시작'으로 작업 표시줄과 바탕 화면 셸을 즉시 갱신하거나, '나중에'를 선택해 원할 때 재시작할 수 있습니다.";
    m["gui.rst.btn_restart_sys"]     = L"시스템 재시작";
    m["gui.rst.btn_restart_exp"]     = L"Explorer 재시작";
    m["gui.rst.btn_later"]           = L"나중에";
    m["gui.rst.err_restart_sys"]     = L"시스템 재시작을 시작하지 못했습니다. 시작 메뉴에서 직접 재시작해 주세요.";
    m["gui.rst.msg_restarting_exp"]  = L"Windows 탐색기(Explorer)를 안전하게 재시작하는 중...";
    m["gui.rst.msg_restarted_exp"]   = L"Windows 탐색기(Explorer)를 재시작하여 셸 및 아이콘 캐시를 갱신했습니다.";
    m["gui.rst.err_restart_exp"]     = L"Explorer 재시작에 실패했습니다. 필요 시 Windows를 재시작해 주세요.";

    // Diagnostics Connected Sub-Tabs (Logs | Performance Monitor)
    m["gui.diag.tab.logs"]                 = L"로그";
    m["gui.diag.tab.perf"]                 = L"성능";
    m["gui.perf.banner.title"]             = L"새옷 리소스 · 성능 실시간 모니터";
    m["gui.perf.banner.sub"]               = L"시스템 전체 총량이 아닌 새옷 코어 프로세스(서비스·트레이)와 훅된 앱 내부의 새옷 렌더링 로직이 사용한 리소스만 분리 측정합니다.";
    m["gui.perf.state.live"]               = L"실시간 수집 중 · 1초";
    m["gui.perf.state.paused"]             = L"일시정지됨";
    m["gui.perf.btn.pause"]                = L"일시정지";
    m["gui.perf.btn.resume"]               = L"재개";
    m["gui.perf.btn.refresh"]              = L"즉시 갱신";
    m["gui.perf.specs.title"]              = L"시스템 제원 및 새옷 엔진 구성";
    m["gui.perf.specs.cpu"]                = L"프로세서 (CPU)";
    m["gui.perf.specs.gpu"]                = L"그래픽 (GPU)";
    m["gui.perf.specs.ram"]                = L"시스템 메모리 (RAM)";
    m["gui.perf.specs.ram_avail"]          = L"가용";
    m["gui.perf.specs.os"]                 = L"운영체제 (OS)";
    m["gui.perf.specs.disp"]               = L"디스플레이 구성";
    m["gui.perf.specs.disp_count"]         = L"%zu대 연결";
    m["gui.perf.specs.disp_primary"]       = L", 주";
    m["gui.perf.specs.saeot"]              = L"새옷 엔진 제원";
    m["gui.perf.specs.cache_cap"]          = L"프로세스당 글리프 캐시 상한 %zu개";
    m["gui.perf.chart.mem_title"]          = L"새옷 메모리 점유율 · 변화율";
    m["gui.perf.chart.mem_leg_share"]      = L"새옷 메모리 점유율 (%)";
    m["gui.perf.chart.mem_leg_delta"]      = L"메모리 변화율 (Δ KB/s)";
    m["gui.perf.chart.io_title"]           = L"새옷 I/O 사용량 · 변화율";
    m["gui.perf.chart.io_leg_rate"]        = L"새옷 I/O 처리량 (KB/s)";
    m["gui.perf.chart.io_leg_delta"]       = L"I/O 변화율 (Δ KB/s)";
    m["gui.perf.chart.cpugpu_title"]       = L"새옷 CPU · GPU 사용률";
    m["gui.perf.chart.cpu_leg"]            = L"새옷 CPU 사용률 (%)";
    m["gui.perf.chart.gpu_leg"]            = L"새옷 GPU 사용률 (%)";
    m["gui.perf.chart.window_60s"]         = L"최근 60초";
    m["gui.perf.mem_sub"]                  = L"코어 프로세스 %.1f MB · 훅 글리프 캐시 %.1f MB";
    m["gui.perf.io_sub"]                   = L"코어 R/W %.1f KB/s · 훅 폰트/미러 I/O %.1f KB/s";
    m["gui.perf.cpugpu_sub"]               = L"CPU (코어 %.2f%% + 훅 로직 %.2f%%) · GPU (코어 %.2f%% + 훅 파이프라인 %.2f%% · VRAM %.1f MB) · 글리프 적중률 %.1f%% · 렌더 %.0f/s";
    m["gui.perf.procs.title"]              = L"saeot 프로세스";
    m["gui.perf.procs.sub"]                = L"현재 실행 중인 새옷(saeot) 관련 프로세스별 실시간 CPU·GPU·메모리·I/O 사용량입니다.";
    m["gui.perf.procs.summary"]            = L"실행 중 %zu개";
    m["gui.perf.procs.summary_short"]      = L"코어 %zu · 훅 %zu개";
    m["gui.perf.procs.search_placeholder"] = L"프로세스명, PID, 역할 또는 창 제목으로 필터링...";
    m["gui.perf.procs.col_proc"]           = L"프로세스";
    m["gui.perf.procs.col_pid"]            = L"PID";
    m["gui.perf.procs.col_arch"]           = L"아키텍처";
    m["gui.perf.procs.col_mode"]           = L"역할";
    m["gui.perf.procs.col_cpu"]            = L"새옷 CPU";
    m["gui.perf.procs.col_gpu"]            = L"새옷 GPU";
    m["gui.perf.procs.col_mem"]            = L"새옷 메모리";
    m["gui.perf.procs.col_io"]             = L"새옷 I/O";
    m["gui.perf.procs.col_title"]          = L"창 제목";
    m["gui.perf.procs.empty"]              = L"현재 감지된 새옷 관련 프로세스가 없습니다.";
    m["gui.perf.procs.no_match"]           = L"검색어와 일치하는 프로세스가 없습니다.";
    m["gui.perf.procs.tip_host_ram"]       = L"호스트 프로세스 전체 워킹셋";
    m["gui.perf.procs.tip_hit_rate"]       = L"글리프 캐시 적중률";
    m["gui.perf.role.svc"]                 = L"백그라운드 서비스";
    m["gui.perf.role.tray"]                = L"트레이 · 설정 UI";
    m["gui.perf.role.helper32"]            = L"32비트 WoW64 헬퍼";
    m["gui.perf.role.cli"]                 = L"CLI 도구";
    m["gui.perf.role.setup"]               = L"설치 · 업데이터";
    m["gui.perf.mode.core"]                = L"새옷 코어";
    m["gui.perf.mode.full"]                = L"전체 훅";
    m["gui.perf.mode.shell_xaml"]          = L"Shell XAML 안전";
    m["gui.perf.mode.safe_font"]           = L"안전 폰트 전용";
    m["gui.perf.mode.office_c2r"]          = L"Office C2R";
    m["gui.perf.mode.console"]             = L"콘솔 호환";
    m["gui.perf.mode.ext_ft"]              = L"외부 FreeType";
    m["gui.perf.mode.self_tray"]           = L"설정 UI 자체";
    m["gui.perf.mode.hooked"]              = L"훅 적용 중";

    // Error Notification Dedup, Silent Mode, Red Tray Alert Badge & Diag Quick-Exclude
    m["tray.tip.error_suffix"]             = L"⚠ 오류 %zu건";
    m["menu.diag_errors"]                  = L"⚠ 오류 로그 확인 (%zu건)...";
    m["gui.chk.error_notifications"]       = L"오류 발생 시 Windows 시스템 알림 표시";
    m["gui.footnote.error_notifications"]  = L"※ 같은 유형의 오류는 프로세스 종류별로 1회만 알림을 표시합니다. 끄면 시스템 알림 대신 트레이 아이콘의 붉은 느낌표(!) 배지로만 알려줍니다.";
    m["gui.diag.col_action"]               = L"빠른 조치";
    m["gui.diag.btn_quick_exclude"]        = L"예외 리스트 추가";
    m["gui.diag.btn_excluded_done"]        = L"예외 등록됨";
    m["gui.diag.action_taken"]             = L"조치가 취해짐";
    m["gui.diag.tip_quick_exclude"]        = L"'%s'을(를) 새옷 렌더링 예외 리스트와 macOS식 단축키 예외 리스트에 모두 바로 추가합니다.";
    m["gui.diag.tip_excluded_done"]        = L"'%s'은(는) 이미 새옷 렌더링 및 macOS식 단축키 예외 리스트에 등록되어 있습니다.";
    m["gui.diag.exclude_comment_fmt"]      = L"오류 로그에서 추가 (%s)";
    m["gui.diag.exclude_comment_default"]  = L"오류 로그에서 추가";
    m["gui.diag.msg_excluded_both"]        = L"'%s'을(를) 새옷 렌더링 예외 및 macOS식 단축키 예외 리스트에 모두 추가하고 즉시 적용했습니다.";
    m["gui.diag.msg_already_excluded"]     = L"'%s'은(는) 이미 새옷 렌더링 및 macOS식 단축키 예외 리스트에 모두 등록되어 있습니다.";
    m["gui.diag.msg_exclude_failed"]       = L"예외 리스트 저장에 실패했습니다. 잠시 후 다시 시도해 주세요.";

    // Snake Mini-Game (500 Stages, Single Life, Subpixel -> Saeot Graphics & Top-10 High Scores)
    m["gui.nav.snake"]                     = L"스네이크";
    m["gui.snake.highscores.title"]        = L"스네이크 최고 기록";
    m["gui.snake.btn.challenge"]           = L"도전";
    m["gui.snake.col.score"]               = L"획득한 점수";
    m["gui.snake.col.stage"]               = L"도달한 스테이지 수";
    m["gui.snake.col.date"]                = L"기록 날짜";
    m["gui.snake.highscores.empty"]        = L"아직 기록이 없습니다. [도전] 버튼을 눌러 1,000스테이지 스네이크에 도전해 보세요.";
    m["gui.snake.page.title"]              = L"스네이크";
    m["gui.snake.page.desc"]               = L"단 하나의 생명으로 멈춤 없이 이어지는 1,000개 스테이지에 도전하세요. 난이도가 급격히 올라가며 그리드가 확장되고 서브픽셀 그래픽이 새옷 렌더링으로 변모합니다.";
    m["gui.snake.hud.stage"]               = L"스테이지 %d / %d";
    m["gui.snake.hud.score"]               = L"점수 %d";
    m["gui.snake.hud.food"]                = L"목표 %d / %d";
    m["gui.snake.hud.grid"]                = L"격자 %d×%d";
    m["gui.snake.hud.lives"]               = L"생명 %d";
    m["gui.snake.hud.style"]               = L"서브픽셀 → 새옷 %d%%";
    m["gui.snake.banner.grid_up"]          = L"그리드 확장 %d×%d";
    m["gui.snake.btn.start"]               = L"시작";
    m["gui.snake.btn.pause"]               = L"일시정지";
    m["gui.snake.btn.resume"]              = L"계속하기";
    m["gui.snake.btn.restart"]             = L"다시 시작";
    m["gui.snake.btn.quit"]                = L"게임 종료";
    m["gui.snake.overlay.ready_title"]     = L"도전 준비 완료";
    m["gui.snake.overlay.ready_sub"]       = L"방향키(↑↓←→) 또는 WASD로 시작 · Space / P 일시정지 · 생명은 단 1개입니다.";
    m["gui.snake.overlay.paused_title"]    = L"일시정지됨";
    m["gui.snake.overlay.paused_sub"]      = L"Space 또는 [계속하기]를 눌러 이어서 플레이하세요.";
    m["gui.snake.overlay.clear_title"]     = L"스테이지 %d 클리어!";
    m["gui.snake.overlay.clear_sub"]       = L"다음 스테이지로 이동합니다...";
    m["gui.snake.overlay.gameover_title"]  = L"게임 오버";
    m["gui.snake.overlay.gameover_sub"]    = L"최종 점수 %d · 도달 스테이지 %d / 1000";
    m["gui.snake.overlay.victory_title"]   = L"전 1,000 스테이지 완전 정복!";
    m["gui.snake.overlay.victory_sub"]     = L"최종 점수 %d · 새옷 렌더링 완성!";
    m["gui.snake.overlay.new_record"]      = L"★ 스네이크 최고 기록 Top 10에 등재되었습니다!";
    m["gui.snake.controls_hint"]           = L"조작: ↑ ↓ ← → 또는 W A S D · 일시정지: Space / P · 공평한 플레이를 위해 4:3 고정 비율(20×15 → 48×36 동적 그리드)로 표시됩니다.";
}

void PopulateBuiltInEnglish(StringMap& m) {
    m["app.name"]               = L"saeot (새옷)";
    m["app.title"]              = L"Saeot — macOS Font Rendering Engine";
    m["app.title.active"]       = L"Saeot [Active · %s]";
    m["app.title.inactive"]     = L"Saeot [Paused · Windows Native]";
    m["app.title.stopped"]      = L"Saeot [Engine Stopped]";
    m["lang.auto"]              = L"Auto (System Language)";
    m["theme.auto"]             = L"Follow System";
    m["theme.light"]            = L"Light";
    m["theme.dark"]             = L"Dark";
    m["theme.short.light"]      = L"Light";
    m["theme.short.dark"]       = L"Dark";

    // Presets
    m["preset.classic_grayscale"] = L"macOS Classic Grayscale (Default · Recommended)";
    m["preset.sequoia"]           = L"macOS Sequoia (Balanced)";
    m["preset.light"]             = L"macOS Light (4K/HiDPI · Crisp)";
    m["preset.strong"]            = L"macOS Strong (1080p · Bold)";
    m["preset.classic"]           = L"macOS Classic (Light LCD)";
    m["preset.custom"]            = L"Custom";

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

    // Chromium CIG boost scope
    m["chromium_boost.off"]     = L"Off (Balanced Default)";
    m["chromium_boost.hanja"]   = L"Hanja Only (Sharp Ideographs)";
    m["chromium_boost.all"]     = L"All Characters (Global Gamma)";

    // Update channels
    m["channel.release"]        = L"Release (Stable)";
    m["channel.beta"]           = L"Beta (Unstable / Pre-release)";
    m["channel.short.release"]  = L"Release";
    m["channel.short.beta"]     = L"Beta";
    m["channel.kind.release"]   = L"stable";
    m["channel.kind.beta"]      = L"beta";

    // Tray tips & balloons
    m["tray.tip.active"]        = L"saeot ● Active (%s) | %s";
    m["tray.tip.inactive"]      = L"saeot ○ Paused — Windows Native Fonts";
    m["tray.tip.stopped"]       = L"saeot ⚠ Stopped — Right-click or double-click to open";
    m["tray.priv.admin"]        = L"Admin";
    m["tray.priv.user"]         = L"Standard User";
    m["tray.priv.admin_full"]   = L"Administrator (Full UI)";
    m["tray.priv.user_short"]   = L"Standard User";

    m["app.toast.brand"]        = L"Saeot";
    m["balloon.active.title"]   = L"Enabled";
    m["balloon.active.admin"]   = L"macOS font rendering is active across all Windows 11 UI (Admin mode).";
    m["balloon.active.user"]    = L"Running as Standard User. Run install.ps1 as Administrator for WinUI/UWP & elevated apps.";
    m["balloon.svc_fail.title"] = L"Background Engine Could Not Start";
    m["balloon.svc_fail.msg"]   = L"Could not start saeot_svc.exe. Please check the install folder and permissions.";
    m["balloon.off.title"]      = L"Paused (Windows Native)";
    m["balloon.off.msg"]        = L"Switched to Windows native fonts. Re-enable anytime from Settings.";
    m["balloon.kill.title"]     = L"Emergency Recovery Complete";
    m["balloon.kill.msg"]       = L"Restored Windows native fonts immediately. Re-enable anytime from Settings.";
    m["balloon.stop_all.title"] = L"Exited Completely";
    m["balloon.stop_all.msg"]   = L"Stopped the background engine and tray, and restored Windows native fonts. Launch saeot again to re-enable.";
    m["balloon.exit_tray.title"]= L"Tray Icon Closed";
    m["balloon.exit_tray.msg"]  = L"Closed the tray icon only. The background font engine is still running; launch saeot to reopen settings.";
    m["balloon.reset.title"]    = L"Settings Reset to Defaults";
    m["balloon.reset.msg"]      = L"All font & pixel rendering options have been restored to factory defaults (macOS Classic Grayscale).";
    m["balloon.saved.title"]    = L"Settings Saved & Applied";
    m["balloon.saved.msg"]      = L"Rendering style settings saved. Restarting running apps or Windows is recommended for the change to take full effect.";
    m["balloon.fontsub_saved.title"]   = L"Font Substitution Saved & Applied";
    m["balloon.fontsub_saved.msg_on"]  = L"Font substitution applied (Common styles: %s, Rules: %zu). Restarting running apps or your system is recommended for full effect.";
    m["balloon.fontsub_saved.msg_on_v2"] = L"Font substitution applied (Windows UI: %s, Common Styles: %s, Group Rules: %zu). Restarting running apps or your system is recommended for full effect.";
    m["balloon.fontsub_saved.msg_on_v3"] = L"Font substitution applied (Group Rules: %s %zu, Windows UI: %s, Common Styles: %s). Restarting running apps or your system is recommended for full effect.";
    m["balloon.fontsub_saved.msg_off"] = L"Font substitution disabled. Restarting running apps or your system is recommended so all apps return to default fonts.";
    m["balloon.fontsub_reboot.title"]  = L"System Restart Recommended";
    m["balloon.fontsub_reboot.msg"]    = L"Legacy Windows UI font settings (%s) were saved. Because Windows loads them at boot, restarting your PC is recommended for full effect.";
    m["balloon.fontsub_reboot.msg_restore"] = L"Legacy Windows UI font settings (%s) were restored to defaults. Restarting your PC is recommended to complete reverting to native fonts.";
    m["balloon.ebdt_refreshed.title"] = L"EBDT Mirror Cache Refreshed";
    m["balloon.ebdt_refreshed.msg"]   = L"Rebuilt and verified %zu/%zu installed EBDT font mirrors cleanly.";
    m["balloon.diag.title"]           = L"Compatibility Issue Detected";
    m["balloon.diag.msg"]             = L"'%s' recorded a rendering/hook failure (%s). Open [Diagnostics & Logs] in Settings to inspect.";

    // Tray Menu (kept intentionally compact so popup menu stays narrow and sleek)
    m["menu.status.active"]     = L"● Active: %s";
    m["menu.status.inactive"]   = L"○ Paused (Windows Native)";
    m["menu.status.stopped"]    = L"⚠ Engine Stopped";
    m["menu.toggle.off"]        = L"Pause saeot";
    m["menu.toggle.on"]         = L"Enable saeot (macOS)";
    m["menu.open_settings"]     = L"Settings";
    m["menu.update"]            = L"Check for Updates...";
    m["menu.update_avail"]      = L"Upgrade (v%s)...";
    m["menu.install_release"]   = L"Install Release (v%s)...";
    m["menu.diag"]              = L"Diagnostic Log...";
    m["menu.diag_alert"]        = L"▲ Diag Issues (%zu)...";
    m["menu.terms"]             = L"User Terms...";
    m["menu.style"]             = L"Style Preset";
    m["menu.pixel"]             = L"Pixel Mode";
    m["menu.reset"]             = L"Reset Defaults";
    m["menu.emergency"]         = L"Emergency Revert (Ctrl+Alt+Shift+F12)";
    m["menu.stop_all"]          = L"Exit saeot Completely";
    m["menu.exit_tray"]         = L"Close Tray Only (Keep Engine)";

    // GUI Control Panel
    m["gui.banner.active"]      = L"saeot macOS Font Rendering Active";
    m["gui.banner.version"]     = L"v%s · Release";
    m["gui.banner.version_beta"]= L"v%s · Beta";
    m["gui.banner.inactive"]    = L"Paused — Using Windows Native Fonts";
    m["gui.banner.stopped"]     = L"Background Engine Stopped — Click [Start Engine & Enable saeot] at the top to start";
    m["gui.sub.active"]         = L"Pixel: %s   |   Privilege: %s   |   Apps: %ld";
    m["gui.sub.inactive"]       = L"Engine Standby (%s)   |   Instant 0.001s switch anytime";
    m["gui.sub.stopped"]        = L"System installer package or 'saeot_cli install' (Admin) is recommended for full Windows 11 UI coverage.";
    m["gui.install.verified"]   = L"Install Origin: ✓ Running from installed path (%s)";
    m["gui.install.svc_mismatch"] = L"Install Origin: ⚠ Service running outside installed path (%s) — Installed: %s";
    m["gui.install.mismatch"]   = L"Install Origin: ⚠ Running outside installed path (%s) — Installed: %s";
    m["gui.install.portable"]   = L"Install Origin: ○ Portable / Uninstalled path (%s) — Official installer recommended";
    m["gui.preview.title"]      = L"saeot Live Preview (Light / Dark + Pixel Options)";
    m["gui.lbl.style"]          = L"Style Preset:";
    m["gui.lbl.pixel"]          = L"Pixel Mode:";
    m["gui.lbl.hinting"]        = L"Hinting (Grid-Fit):";
    m["gui.lbl.subpixel"]       = L"Subpixel Pos:";
    m["gui.lbl.lcdfilter"]      = L"LCD Filter:";
    m["gui.lbl.language"]       = L"Language:";
    m["gui.lbl.theme"]          = L"UI Theme:";
    m["gui.lbl.chromium_boost"] = L"Chromium Boost:";
    m["gui.lbl.update_channel"] = L"Update Channel";
    m["gui.upd.channel_desc"]   = L"Release installs only the latest stable Release (including switching back from Beta). Beta installs the highest version across both Release and Beta channels.";
    m["gui.chk.color_emoji"]    = L"Enable Color Emoji";
    m["gui.chk.titlebar_emoji"] = L"Legacy Titlebar Color Emoji";
    m["gui.chk.ignore_ebdt"]    = L"Ignore EBDT Bitmaps (Outlines)";
    m["gui.chk.auto_gdi_scaling"]      = L"Sharpen DPI-Unaware Legacy Apps & Installers (Auto GDI Scaling)";
    m["gui.chk.auto_gdi_scaling.desc"] = L"Automatically promotes DPI-unaware legacy Win32 apps and installers (e.g. Inno Setup) to Windows GDI Scaling at launch for crisp native-DPI text. Turn off if a legacy app shows layout quirks; applies to newly launched apps.";
    m["gui.chk.apply_to_tray"]  = L"Apply to saeot Settings & Tray UI";
    m["gui.chk.trace_log"]      = L"Record full trace log";
    m["gui.ebdt.btn_refresh"]   = L"Refresh Mirrors";
    m["gui.ebdt.btn_status"]    = L"Per-Font Mirrors...";
    m["gui.ebdt.ind_valid_active"] = L"EBDT Mirrors Valid · Active (%zu/%zu verified) — Per-font mirror selection active";
    m["gui.ebdt.ind_valid_hits"]   = L"EBDT Mirrors Valid · Active (%zu/%zu verified | Edge/Chrome mirror hits: %lld)";
    m["gui.ebdt.ind_warn"]         = L"EBDT Mirrors Need Check (%zu/%zu valid) — Click right to cache all";
    m["gui.ebdt.ind_standby"]      = L"EBDT Mirrors Standby (%zu/%zu cached) — Enable Ignore EBDT for per-font mirrors";
    m["gui.ebdt.ind_empty"]        = L"No installed EBDT embedded bitmap fonts detected (0)";
    m["gui.ebdt.dlg_title"]        = L"saeot — Per-Font EBDT Mirror Status";
    m["gui.ebdt.dlg_hdr_active"]   = L"EBDT Mirrors Valid · Active (Per-font outline mirrors in use)";
    m["gui.ebdt.dlg_hdr_standby"]  = L"EBDT Mirrors Standby (Ignore EBDT OFF — using original fonts)";
    m["gui.ebdt.dlg_hdr_warn"]     = L"EBDT Mirrors Need Attention (Some mirrors missing or invalid)";
    m["gui.ebdt.dlg_hdr_empty"]    = L"No Installed EBDT Embedded Bitmap Fonts Detected";
    m["gui.ebdt.detail_fmt"]       = L"Original Font: %s\nEBDT Mirror: %s";
    m["gui.ebdt.dlg_meta"]         = L"Installed EBDT fonts: %zu   |   Verified mirrors: %zu/%zu   |   Edge/Chrome mirror hits: %lld";
    m["gui.ebdt.dlg_subnote"]      = L"Original C:\\Windows\\Fonts files are never modified; bitmap-stripped mirrors are stored separately.";
    m["gui.ebdt.col_status"]       = L"Status";
    m["gui.ebdt.col_font"]         = L"Original Font";
    m["gui.ebdt.col_faces"]        = L"Faces";
    m["gui.ebdt.col_tables"]       = L"Bitmap Tables";
    m["gui.ebdt.col_mirror"]       = L"Mirror Cache File";
    m["gui.ebdt.col_verify"]       = L"Verification";
    m["gui.ebdt.st_active"]        = L"● Active";
    m["gui.ebdt.st_standby"]       = L"○ Standby";
    m["gui.ebdt.st_invalid"]       = L"✗ Error";
    m["gui.ebdt.ver_ok"]           = L"Outline mirror valid";
    m["gui.ebdt.ver_fail"]         = L"Missing / rebuild needed";
    m["gui.ebdt.detail_hdr"]       = L"Selected Font Paths";
    m["gui.ebdt.detail_empty"]     = L"Select a font above to inspect its original path and EBDT-stripped mirror path.";
    m["gui.ebdt.btn_open_dir"]     = L"Open Mirror Folder";
    m["gui.ebdt.btn_close"]        = L"Close";
    m["gui.ebdt.row_active"]       = L"● [Mirror Valid·Active]";
    m["gui.ebdt.row_standby"]      = L"○ [Mirror Cached·Standby]";
    m["gui.ebdt.row_invalid"]      = L"✗ [Mirror Missing/Invalid]";
    m["gui.diag.ind_ok"]           = kAppIsBetaBuild
        ? L"Beta Build · No rendering failures detected — Use implies acceptance of Beta User Terms"
        : L"Release Build · No rendering failures detected — Use implies acceptance of Release User Terms";
    m["gui.diag.ind_alert"]        = L"Compatibility issue detected (%zu) · Latest: %s [%s] — Inspect Diag Log";
    m["gui.diag.btn_log"]          = L"Diag Log...";
    m["gui.diag.btn_terms"]        = L"User Terms...";
    m["gui.terms.badge_release"]   = L"Release Version · v%s";
    m["gui.terms.badge_beta"]      = L"Beta Version · v%s";
    m["gui.terms.sub_release"]     = L"User Terms for stabilized Release builds distributed from the release channel.";
    m["gui.terms.sub_beta"]        = L"User Terms for pre-release Beta (develop) builds for early testing.";
    m["gui.terms.btn_copy"]        = L"Copy Terms";
    m["gui.terms.btn_copied"]      = L"Copied ✓";
    m["gui.terms.btn_ok"]          = L"OK";
    m["gui.upd.btn_check"]         = L"Check Updates...";
    m["gui.upd.btn_avail"]         = L"Upgrade (v%s)";
    m["gui.upd.btn_switch_short"]  = L"Install Release (v%s)";
    m["gui.upd.ind_avail"]         = L"★ [%s] Update available: %s (%s) · v%s";
    m["gui.upd.ind_switch"]        = L"★ [%s] Switch to Release %s (%s) · v%s";
    m["gui.upd.ind_uptodate"]      = L"[%s] Up to date (v%s · Latest %s)";
    m["gui.upd.ind_none"]          = L"[%s] No newer release yet (v%s)";
    m["gui.upd.ind_checking"]      = L"[%s] Checking for updates... (v%s)";
    m["gui.upd.ind_err"]           = L"[%s] Update check failed — Retry";
    m["gui.upd.dlg_title"]         = L"saeot — Check for Updates & Upgrade";
    m["gui.upd.checking"]          = L"Checking GitHub Releases for a newer version...";
    m["gui.upd.uptodate_hdr"]      = L"You are running the latest version (%s channel)";
    m["gui.upd.uptodate_sub"]      = L"Installed: v%s  |  Latest release: %s (%s)";
    m["gui.upd.uptodate_none_sub"] = L"Installed: v%s  |  No newer release published on this channel yet";
    m["gui.upd.avail_hdr"]         = L"New version available (%s channel): %s";
    m["gui.upd.avail_sub"]         = L"Installed: v%s  →  Latest: %s (%s)  |  Size: %.2f MB";
    m["gui.upd.switch_hdr"]        = L"Switch to latest stable Release (%s channel): %s";
    m["gui.upd.switch_sub"]        = L"Installed Beta: v%s  →  Latest Release: %s (%s)  |  Size: %.2f MB";
    m["gui.upd.err_hdr"]           = L"Failed to check for updates";
    m["gui.upd.downloading"]       = L"Downloading installer package... (%d%%)";
    m["gui.upd.verifying"]         = L"Verifying SHA-256 checksum & launching upgrade...";
    m["gui.upd.launching"]         = L"Administrator installer launched. saeot will restart automatically once finished.";
    m["gui.upd.already_running"]   = L"Another saeot installation or upgrade is already in progress. Please wait for it to finish.";
    m["gui.upd.cooldown"]          = L"Just checked for updates. Please wait a moment before checking again.";
    m["gui.upd.btn_upgrade"]       = L"Upgrade Now";
    m["gui.upd.btn_install_release"] = L"Install Release";
    m["gui.upd.btn_recheck"]       = L"Check Again";
    m["gui.upd.btn_release"]       = L"Open Release Page";
    m["gui.upd.btn_close"]         = L"Close";
    m["gui.rst.dlg_title"]         = L"saeot — Upgrade Complete · Processes Requiring Restart";
    m["gui.rst.hdr_need"]          = L"Upgraded to v%s — %zu process(es) need restart";
    m["gui.rst.sub_need"]          = L"The running applications below still have the previous hook DLL loaded. Restart them to activate the new version.";
    m["gui.rst.hdr_none"]          = L"Upgraded to v%s — No processes require restart";
    m["gui.rst.sub_none"]          = L"All saeot components are running the latest version, and newly launched apps will use it immediately.";
    m["gui.rst.col_proc"]          = L"Process";
    m["gui.rst.col_pid"]           = L"PID";
    m["gui.rst.col_arch"]          = L"Arch";
    m["gui.rst.col_title"]         = L"Window Title";
    m["gui.rst.btn_copy"]          = L"Copy List";
    m["gui.rst.btn_refresh"]       = L"Refresh";
    m["gui.rst.btn_close"]         = L"Close";
    m["balloon.upd_avail.title"]   = L"saeot Update Available";
    m["balloon.upd_avail.msg"]     = L"New version %s is available. Open the tray menu or Settings to upgrade.";
    m["balloon.upd_done.title"]    = L"saeot Upgrade Complete";
    m["balloon.upd_done.msg"]      = L"Upgraded to v%s. (Processes requiring restart: %zu)";
    m["balloon.upd_done.msg_none"]    = L"Upgraded to v%s. No running applications require a restart.";
    m["balloon.upd_done.msg_restart"] = L"Upgraded to v%s. (%zu running process(es) need restart)";
    m["gui.diag.dlg_title"]        = L"saeot — Compatibility & Error Diagnostic Log";
    m["gui.diag.dlg_banner_ok"]    = L"No Rendering or Compatibility Problems Detected";
    m["gui.diag.dlg_banner_alert"] = L"%zu Compatibility / Rendering Problem(s) Detected (showing latest %zu)";
    m["gui.diag.dlg_sub_ok"]       = L"Error log: %s   (Problems are automatically written to this dedicated file)";
    m["gui.diag.dlg_sub_alert"]    = L"Error log: %s   |   Select any row below to read a plain-language explanation and error-code breakdown.";
    m["gui.diag.col_time"]         = L"Time";
    m["gui.diag.col_level"]        = L"Level";
    m["gui.diag.col_proc"]         = L"Process";
    m["gui.diag.col_event"]        = L"Stage / Event";
    m["gui.diag.col_code"]         = L"Error Code";
    m["gui.diag.col_summary"]      = L"Summary";
    m["gui.diag.detail_hdr"]       = L"Plain-Language Explanation & Recommended Action";
    m["gui.diag.detail_empty"]     = L"No compatibility errors or rendering failures recorded.";
    m["gui.diag.btn_expand"]       = L"Expand";
    m["gui.diag.btn_restore"]      = L"Restore";
    m["gui.diag.btn_layout_side"]  = L"Side-by-Side";
    m["gui.diag.btn_layout_stack"] = L"Top-Bottom";
    m["gui.diag.tip_splitter"]     = L"Drag to resize the explanation view (double-click to reset)";
    m["gui.diag.tip_expand"]       = L"Expand the explanation pane to fill the view";
    m["gui.diag.tip_restore"]      = L"Restore split view with the log list";
    m["gui.diag.tip_layout_side"]  = L"Place the log list and explanation side by side";
    m["gui.diag.tip_layout_stack"] = L"Stack the log list above the explanation";
    m["gui.diag.btn_open_err"]     = L"Open Error Log";
    m["gui.diag.btn_open_dir"]     = L"Open Log Folder";
    m["gui.diag.btn_copy"]         = L"Copy Selected";
    m["gui.diag.btn_copied"]       = L"Copied ✓";
    m["gui.diag.btn_clear"]        = L"Clear Logs";
    m["gui.diag.btn_refresh"]      = L"Refresh";
    m["gui.diag.btn_close"]        = L"Close";
    m["gui.diag.sec_cause"]        = L"[What Happened]";
    m["gui.diag.sec_code"]         = L"[Error Code Explanation]";
    m["gui.diag.sec_action"]       = L"[Recommended Action]";
    m["gui.diag.sec_tech"]         = L"[Technical Details (for AI / Developer Analysis)]";
    m["gui.diag.dlg_empty"]        = L"No rendering or compatibility failure events have been recorded.";
    m["gui.diag.dlg_hdr"]          = L"%zu rendering/compatibility failure(s) detected (showing latest %zu).\nError log: %s\n\n";
    m["gui.diag.dlg_actions"]      = L"";
    m["terms.release.title"]       = L"saeot Release Version — User Terms";
    m["terms.release.body"]        =
        L"[saeot Release Version — User Terms]\n\n"
        L"1. Release Version Overview & Operation\n"
        L"   saeot Release is a stabilized Windows 11 release providing FreeType-powered macOS-style font rendering and full-color emoji.\n"
        L"   It never modifies system font files (C:\\Windows\\Fonts) and operates via runtime API hooks and a non-destructive EBDT mirror cache (%ProgramData%\\saeot\\ebdt_cache).\n\n"
        L"2. Compatibility Scope & Precautions\n"
        L"   saeot targets stable operation across general Windows 11 applications while automatically excluding kernel, security, anti-cheat, and protected system processes.\n"
        L"   However, OS updates, GPU driver changes, third-party security software, or specialized custom renderers may occasionally exhibit rendering quirks or compatibility issues. You can exclude any specific app anytime in Settings.\n\n"
        L"3. Local Diagnostic Logging (Error-Only by Default)\n"
        L"   To help diagnose compatibility issues, hook or rendering failures are recorded locally to %ProgramData%\\saeot\\logs\\saeot_errors.jsonl (or %LOCALAPPDATA%\\saeot\\logs\\ if restricted) with technical metadata such as process name, executable path, architecture, and error codes.\n"
        L"   Full attempt tracing (saeot_diag.jsonl) is disabled by default and opt-in via Settings. All logs stay 100% local on your PC, are never uploaded automatically, and can be inspected or cleared anytime ('saeot_cli logs clear').\n\n"
        L"4. Instant Recovery & Disclaimer\n"
        L"   Press Ctrl+Alt+Shift+F12, run 'saeot_cli stop' or 'saeot_cli uninstall', or boot into Windows Safe Mode to restore native Windows 11 font rendering immediately.\n"
        L"   This open-source software (MIT License) is provided 'AS-IS' without warranty; the authors are not liable for application malfunction or data loss resulting from its use.\n\n"
        L"5. Update Channel & Implicit Agreement\n"
        L"   Release builds track stable releases only by default; you may switch to the beta channel anytime in Settings or CLI.\n"
        L"   By installing, running, or using saeot, you implicitly agree to all terms above (operation model, compatibility notice, local error logging, and disclaimer). If you do not agree, stop using saeot and uninstall it ('saeot_cli uninstall').";
    m["terms.beta.title"]          = L"saeot Beta Version — User Terms";
    m["terms.beta.body"]           =
        L"[saeot Beta Version — User Terms]\n\n"
        L"1. Beta (Pre-Release) Version Notice\n"
        L"   saeot Beta (develop channel) is a pre-release test build providing early access to upcoming features and compatibility improvements ahead of the next stable release.\n"
        L"   Features, defaults, and behavior may change without notice and may contain incomplete or unverified changes.\n\n"
        L"2. Elevated Compatibility & Stability Risks\n"
        L"   Compared to Release builds, Beta builds carry a higher risk of application launch failures, crashes, titlebar/UI misalignment, or rendering regressions.\n"
        L"   For production workloads or environments where strict stability is required, we recommend staying on the stable Release channel.\n\n"
        L"3. Local Diagnostic Logging & Issue Reporting\n"
        L"   To help identify and fix regressions quickly during beta testing, hook and rendering failures are written locally to %ProgramData%\\saeot\\logs\\saeot_errors.jsonl (or %LOCALAPPDATA%\\saeot\\logs\\ if restricted) with technical metadata such as process name, path, architecture, and error codes.\n"
        L"   All logs remain 100% local and are never transmitted automatically. You may inspect, copy, or clear logs anytime ('saeot_cli logs clear') and optionally attach them when reporting issues.\n\n"
        L"4. Instant Recovery & Disclaimer\n"
        L"   Press Ctrl+Alt+Shift+F12, run 'saeot_cli stop', reinstall the stable Release build, or boot into Windows Safe Mode to restore native Windows font rendering immediately.\n"
        L"   This Beta build is provided 'AS-IS' without warranty; the authors are not liable for application malfunction, system instability, or data loss during beta testing.\n\n"
        L"5. Implicit Agreement\n"
        L"   By installing, running, using this Beta build, or switching your update channel to beta, you implicitly agree to all terms above (pre-release nature, elevated compatibility risks, local diagnostic logging, and disclaimer).\n"
        L"   If you do not agree, stop using the Beta build and switch back to Release or uninstall ('saeot_cli uninstall').";
    m["terms.title"]               = kAppIsBetaBuild ? m["terms.beta.title"] : m["terms.release.title"];
    m["terms.body"]                = kAppIsBetaBuild ? m["terms.beta.body"]  : m["terms.release.body"];
    m["gui.sld.stem"]           = L"Stem Darkening: %.2f";
    m["gui.sld.gamma"]          = L"Gamma: %.2f";
    m["gui.sld.contrast"]       = L"Light Contrast: %.2f";
    m["gui.sld.dark_contrast"]  = L"Dark Contrast: %.2f";
    m["gui.nav.rendering"]      = L"Font Rendering";
    m["gui.nav.fontsub"]        = L"Font Substitution";
    m["gui.nav.macinput"]       = L"macOS Keyboard Input";
    m["gui.nav.macinput.exp_short"] = L"Exp";
    m["gui.nav.macinput.tip"]   = L"macOS Keyboard Input";
    m["gui.nav.ebdt"]           = L"EBDT Mirror Cache";
    m["gui.nav.diag"]           = L"Diagnostics & Logs";
    m["gui.nav.updates"]        = L"Updates";
    m["gui.nav.updates_tip_avail"] = L"New version %s available — click to review and upgrade";
    m["gui.nav.general"]        = L"General";
    m["gui.sec.preview"]        = L"Live Preview";
    m["gui.sec.rendering"]      = L"Rendering Profile";
    m["gui.sec.tuning"]         = L"Fine-Tuning";
    m["gui.page.rendering.desc"]= L"Configure macOS-style FreeType font rendering, live preview, color emoji, and NFD display.";
    m["gui.page.fontsub.desc"]  = L"Replace fonts by priority across font group rules, Windows UI system fonts, and common styles.";
    m["gui.page.diag.desc"]     = L"Inspect active engine status, rendering/injection logs, real-time performance, and font/icon caches.";
    m["gui.page.general.desc"]  = L"Manage display language, UI theme, updates, developer info, and user terms.";
    m["gui.preview.font_default"]= L"Default Font (Malgun Gothic)";
    m["gui.preview.font_lbl"]   = L"Font";
    m["gui.preview.size_lbl"]   = L"Size";
    m["gui.preview.bold_tip"]   = L"Bold";
    m["gui.preview.italic_tip"] = L"Italic";
    m["gui.preview.underline_tip"] = L"Underline";
    m["gui.preview.strike_tip"] = L"Strikethrough";
    m["gui.preview.reset_text"] = L"Reset Default Text";
    m["gui.preview.edit_ph"]    = L"Type or edit preview text directly...";
    m["gui.card.toggle_tip"]    = L"Collapse / Expand section";
    m["gui.diag.tab.unhint"]    = L"Unhinted Cache";
    m["gui.diag.tab.symbols"]   = L"Symbol Fonts Cache";
    m["gui.diag.tab.other_cache"] = L"Other Caches";
    m["gui.cache.banner.unhint_title"]  = L"Unhinted Mirror Font Cache";
    m["gui.cache.banner.unhint_desc"]   = L"Read-only GASP-normalized mirror fonts cached for unhinted DirectWrite rendering.";
    m["gui.cache.banner.symbols_title"] = L"Symbol-Augmented (SaeotSymbols) Font Cache";
    m["gui.cache.banner.symbols_desc"]  = L"Per-user mirror fonts augmented with macOS symbols (·⌘·⌥) and 1-cell monospace glyphs.";
    m["gui.cache.banner.other_title"]   = L"Icons · Runtime Fonts · Update Cache";
    m["gui.cache.banner.other_desc"]    = L"Generated Windows shell icon overlays (.ico), runtime fonts, and update metadata cache.";
    m["gui.cache.summary_fmt"]  = L"%zu file(s) · Total %s · Folder: %s";
    m["gui.cache.btn.refresh"]  = L"Refresh";
    m["gui.cache.btn.open_dir"] = L"Open Cache Folder";
    m["gui.cache.btn.clear"]    = L"Clear Unused Cache";
    m["gui.cache.col.category"] = L"Type";
    m["gui.cache.col.name"]     = L"File Name";
    m["gui.cache.col.size"]     = L"Size";
    m["gui.cache.col.modified"] = L"Modified";
    m["gui.cache.col.path"]     = L"Full Path";
    m["gui.cache.empty"]        = L"No cached files found.";
    m["gui.cache.cleared_fmt"]  = L"Cleared %zu cached file(s) (in-use files safely skipped).";

    // Per-app independent Subpixel/Grayscale antialiasing manager
    m["gui.sec.app_aa"]              = L"Per-App Antialiasing Settings (Grayscale)";
    m["gui.app_aa.desc"]             = L"Detects installed apps that manage their own Subpixel/Grayscale text rendering (JetBrains IDEs, Android Studio, Windows Terminal, Sublime Text, Firefox, Thunderbird, PuTTY), shows their current mode, and switches them directly to Grayscale.";
    m["gui.app_aa.summary_fmt"]      = L"Detected: %zu app(s) · Grayscale %zu/%zu";
    m["gui.app_aa.btn_all_gray"]     = L"Switch All to Grayscale";
    m["gui.app_aa.btn_all_revert"]   = L"Restore All Defaults";
    m["gui.app_aa.btn_refresh"]      = L"Rescan";
    m["gui.app_aa.btn_to_gray"]      = L"Switch to Grayscale";
    m["gui.app_aa.btn_revert"]       = L"Restore Default";
    m["gui.app_aa.mode_gray"]        = L"Grayscale";
    m["gui.app_aa.mode_subpixel"]    = L"Subpixel";
    m["gui.app_aa.mode_subpixel_def"]= L"Subpixel (Default)";
    m["gui.app_aa.mode_aliased"]     = L"Aliased (Off)";
    m["gui.app_aa.mode_mixed"]       = L"Mixed (Partial Subpixel)";
    m["gui.app_aa.empty"]            = L"No supported apps with independent antialiasing settings were detected. (Supported: JetBrains IDEs · Android Studio · Windows Terminal · Sublime Text · Firefox · Thunderbird · PuTTY)";
    m["gui.app_aa.hint_instant"]     = L"Instant apply";
    m["gui.app_aa.hint_restart"]     = L"Restart app to apply";
    m["gui.app_aa.fb_switched_one"]  = L"✓ Switched %s antialiasing to Grayscale.";
    m["gui.app_aa.fb_reverted_one"]  = L"✓ Restored %s antialiasing to default.";
    m["gui.app_aa.fb_switched_all"]  = L"✓ Switched %d app(s) to Grayscale (%s).";
    m["gui.app_aa.fb_reverted_all"]  = L"✓ Restored %d app(s) to default (%s).";
    m["gui.app_aa.fb_none_needed"]   = L"All detected apps are already in the requested state.";
    m["gui.app_aa.fb_err"]           = L"⚠ Failed updating setting: %s";
    m["gui.app_aa.footnote"]         = L"※ Windows Terminal and Sublime Text apply immediately; JetBrains IDEs, Firefox, Thunderbird, and PuTTY apply after restarting the app. (Close running JetBrains IDEs before applying so they don't overwrite ui.lnf.xml on exit.)";
    m["gui.sec.features"]       = L"Emoji, Bitmap Fonts & Legacy DPI";
    m["gui.sec.appearance"]     = L"Language & Theme";
    m["gui.status.active_short"]  = L"Active";
    m["gui.status.paused_short"]  = L"Paused";
    m["gui.status.stopped_short"] = L"Stopped";
    m["gui.status.switching_short"] = L"Switching...";
    m["gui.priv.admin_badge"]     = L"Admin";
    m["gui.priv.user_badge"]      = L"Standard";
    m["gui.priv.admin_tip"]       = L"Running with Administrator privileges.";
    m["gui.priv.user_tip"]        = L"Running as Standard User. Some system features and updates may be restricted.";
    m["gui.toggle.on"]            = L"On";
    m["gui.toggle.off"]           = L"Off";
    m["gui.tuning.subtitle"]            = L"After unlocking Edit mode and adjusting sliders, click [Save & Apply] below to apply. Most users should stick to the Rendering Style presets above.";
    m["gui.tuning.btn_edit"]            = L"Edit";
    m["gui.tuning.btn_lock"]            = L"Lock";
    m["gui.tuning.lock_notice_locked"]  = L"Optical fine-tuning is locked by default to prevent unintentionally setting unsuitable values. Click [Edit] above to enable manual adjustments (automatically re-locks when you close Settings).";
    m["gui.tuning.lock_notice_unlocked"]= L"Optical fine-tuning editing is unlocked. Moving sliders updates the live preview immediately, and editing will automatically re-lock when you close Settings to prevent accidental changes.";
    m["gui.tuning.stem.title"]          = L"Stroke Thickness (Stem Darkening)";
    m["gui.tuning.stem.desc"]           = L"Optically thickens thin strokes on small text for macOS-like weight and legibility. Higher values make text fuller and bolder; 0 preserves the raw outline weight. (Recommended: 0.30–0.60)";
    m["gui.tuning.gamma.title"]         = L"Gamma Curve (Edge Smoothness)";
    m["gui.tuning.gamma.desc"]          = L"Controls the alpha-blending curve along glyph edges. Higher values produce smoother, fuller macOS-style strokes; lower values appear lighter and crisper. (macOS standard: 1.80)";
    m["gui.tuning.contrast.title"]      = L"Light-Mode Text Contrast (Dark Text)";
    m["gui.tuning.contrast.desc"]       = L"Boosts ink density and edge clarity of dark text on light backgrounds. Raise this if text looks faint or washed out in Light mode. (Recommended: 1.25–1.55)";
    m["gui.tuning.dark_contrast.title"] = L"Dark-Mode Text Contrast (Light Text)";
    m["gui.tuning.dark_contrast.desc"]  = L"Balances brightness and prevents blooming on light text over dark backgrounds. Lower slightly if dark-mode text looks overly thick or harsh. (Recommended: 1.00–1.20)";
    m["gui.btn.turn_off"]       = L"Pause saeot (Windows Native)";
    m["gui.btn.turn_on"]        = L"Enable saeot (macOS Fonts)";
    m["gui.btn.start_on"]       = L"Start Engine & Enable saeot";
    m["gui.btn.turn_off_short"] = L"Pause";
    m["gui.btn.turn_on_short"]  = L"Enable";
    m["gui.btn.start_on_short"] = L"Start";
    m["gui.toggle.switch_active_tip"]  = L"saeot Active — Click to pause (Windows Native)";
    m["gui.toggle.switch_paused_tip"]  = L"saeot Paused — Click to enable (macOS Fonts)";
    m["gui.toggle.switch_stopped_tip"] = L"Engine Stopped — Click to start engine & enable saeot";
    m["gui.toggle.switch_busy_tip"]    = L"Switching saeot state...";
    m["gui.reboot.title_badge"]        = L"Restart Recommended";
    m["gui.reboot.nav_pill"]           = L"Restart Rec.";
    m["gui.reboot.badge_tip"]          = L"Restarting your PC is recommended to fully apply legacy Windows UI font changes. Click to open Font Substitution.";
    m["gui.upd.homepage_hdr"]          = L"Official Homepage";
    m["gui.upd.homepage_desc"]         = L"Browse features, downloads, FAQ, and troubleshooting guides on the official saeot website.";
    m["gui.upd.btn_homepage"]          = L"Open Homepage";
    m["gui.btn.turning_off"]    = L"Turning Off...";
    m["gui.btn.turning_on"]     = L"Turning On...";
    m["gui.btn.apply"]          = L"Save & Apply";
    m["gui.btn.reset"]          = L"Reset Defaults";
    m["gui.btn.revert"]         = L"Emergency Revert";
    m["gui.footer"]             = L"Emergency Revert: Ctrl+Alt+Shift+F12  |  Tray (옷): Crisp Mono(Active)·ClearType Fringe(Paused)·Amber !(Stopped)  |  Auto-Saved";
    m["gui.rendering.restart_notice"]    = L"After changing the rendering style, restarting running apps or your system is recommended for the change to take full effect.";

    // Font Substitution Page
    m["gui.fontsub.restart_notice"]      = L"After applying font substitution, restarting running apps or your system is recommended for the replacement to take full effect.";
    m["gui.fontsub.tab.rules"]           = L"Font Group Rules";
    m["gui.fontsub.tab.winui"]           = L"Windows UI System Fonts";
    m["gui.fontsub.tab.common"]          = L"Common Style Fonts";
    m["gui.fontsub.priority.title"]      = L"Font Replacement Priority Order";
    m["gui.fontsub.priority.tier1"]      = L"1st (Highest): Font Group Rules";
    m["gui.fontsub.priority.tier2"]      = L"2nd: Windows UI System Fonts";
    m["gui.fontsub.priority.tier3"]      = L"3rd: Common Style Fonts";
    m["gui.fontsub.priority.desc"]       = L"Tabs below are ordered by replacement priority. Font Group Rules always take highest priority, followed by Windows UI System Fonts, then Common Style Fonts. Whenever a lower-priority font conflicts with or is redirected by a higher rule, the higher rule wins and the reason is displayed beneath that item.";
    m["gui.fontsub.winui.preview.title"] = L"Live Windows UI Component Preview";
    m["gui.fontsub.winui.preview.desc"]  = L"Pick fonts for each Microsoft Windows UI component below to preview titlebars, tool windows, menus, dialogs, status bars, tooltips, and desktop icons with priority-resolved effective fonts.";
    m["gui.fontsub.winui.preview.click_hint"]       = L"Click any UI region in the preview to jump directly to its font setting card below.";
    m["gui.fontsub.winui.preview.click_region_tip"] = L"Click to jump to [%s] settings";
    m["gui.fontsub.winui.preview.caption"]     = L"saeot — Document.txt";
    m["gui.fontsub.winui.preview.menu_bar"]    = L"File    Edit    View    Help";
    m["gui.fontsub.winui.preview.menu_item1"]  = L"New File      Ctrl+N";
    m["gui.fontsub.winui.preview.menu_item2"]  = L"Save          Ctrl+S";
    m["gui.fontsub.winui.preview.menu_item3"]  = L"Exit";
    m["gui.fontsub.winui.preview.sysui_hdr"]   = L"Windows System UI & Modern Apps";
    m["gui.fontsub.winui.preview.sysui_body"]  = L"Default system UI font used across Explorer, Settings, and WinUI apps.";
    m["gui.fontsub.winui.preview.sysui_btn"]   = L"Apply Settings";
    m["gui.fontsub.winui.preview.smcap"]       = L"Tool Window";
    m["gui.fontsub.winui.preview.smcap_body"]  = L"Floating tool palette";
    m["gui.fontsub.winui.preview.msg_title"]   = L"Message Box";
    m["gui.fontsub.winui.preview.msg_body"]    = L"Do you want to save your changes?";
    m["gui.fontsub.winui.preview.msg_ok"]      = L"OK";
    m["gui.fontsub.winui.preview.msg_cancel"]  = L"Cancel";
    m["gui.fontsub.winui.preview.status"]      = L"Ready · Ln 12, Col 8 · UTF-8";
    m["gui.fontsub.winui.preview.tooltip"]     = L"Tooltip: Hover hint preview";
    m["gui.fontsub.winui.preview.desktop_hdr"] = L"Desktop & Explorer Icons";
    m["gui.fontsub.winui.preview.icon1"]       = L"Documents";
    m["gui.fontsub.winui.preview.icon2"]       = L"Report.pdf";
    m["gui.fontsub.winui.preview.icon3"]       = L"saeot";
    m["gui.fontsub.winui.preview.badge_default"]      = L"System Default";
    m["gui.fontsub.winui.preview.badge_uninstalled"]  = L"Unregistered (Default)";
    m["gui.fontsub.winui.preview.badge_adjusted"]     = L"Adjusted → %s";
    m["gui.fontsub.winui.preview.badge_common"]       = L"Common: %s";
    m["gui.fontsub.winui.title"]         = L"Windows UI System Font Settings (2nd Priority)";
    m["gui.fontsub.winui.desc"]          = L"Assign fonts per Microsoft Windows UI design component. Unset or unregistered font names fall back to the Windows system default.";
    m["gui.fontsub.winui.csd.title"]     = L"Notice on Client-Side Decoration (CSD) Apps";
    m["gui.fontsub.winui.csd.body"]      = L"Apps that draw their own titlebar and chrome inside the client area (CSD)—such as tabbed browsers (Chrome, Edge, Firefox), Electron/WebView2 apps (VS Code, Discord, Notion), Visual Studio, JetBrains IDEs, Office/Adobe suites, and some WinUI apps—follow their own font, size, and layout rules. In these apps, Windows UI font or size settings here may apply only partially or produce results different from what you intended.";
    m["gui.fontsub.winui.enable"]        = L"Enable Windows UI System Font Replacement";
    m["gui.fontsub.winui.comp.system"]       = L"System Default UI & Modern Apps (System UI)";
    m["gui.fontsub.winui.comp.system.sub"]   = L"Segoe UI · Segoe UI Variable — WinUI, Explorer, Settings & General UI";
    m["gui.fontsub.winui.comp.caption"]      = L"Window Title Bar (Caption)";
    m["gui.fontsub.winui.comp.caption.sub"]  = L"NONCLIENTMETRICS.lfCaptionFont · TMT_CAPTIONFONT · Legacy Titlebars";
    m["gui.fontsub.winui.comp.smcaption"]    = L"Small Title Bar · Tool Window (Small Caption)";
    m["gui.fontsub.winui.comp.smcaption.sub"]= L"NONCLIENTMETRICS.lfSmCaptionFont · TMT_SMALLCAPTIONFONT · Palette Windows";
    m["gui.fontsub.winui.comp.menu"]         = L"Menu Bar & Context Menu (Menu)";
    m["gui.fontsub.winui.comp.menu.sub"]     = L"NONCLIENTMETRICS.lfMenuFont · TMT_MENUFONT · Menu Bars & Popups";
    m["gui.fontsub.winui.comp.message"]      = L"Message Box & Dialog Body (Message Box)";
    m["gui.fontsub.winui.comp.message.sub"]  = L"NONCLIENTMETRICS.lfMessageFont · TMT_MSGBOXFONT · MS Shell Dlg";
    m["gui.fontsub.winui.comp.status"]       = L"Status Bar & Tooltip (Status)";
    m["gui.fontsub.winui.comp.status.sub"]   = L"NONCLIENTMETRICS.lfStatusFont · TMT_STATUSFONT · Segoe UI Variable Small";
    m["gui.fontsub.winui.comp.icon"]         = L"Desktop & Explorer Icons (Icon Title)";
    m["gui.fontsub.winui.comp.icon.sub"]     = L"SPI_GETICONTITLELOGFONT · TMT_ICONTITLEFONT · Icon Labels";
    m["gui.fontsub.winui.size.label"]           = L"Font Size";
    m["gui.fontsub.winui.size.default_opt"]     = L"System Default (%d pt)";
    m["gui.fontsub.winui.size.reset_btn"]       = L"Default Size";
    m["gui.fontsub.winui.size.badge_default"]   = L"Default %d pt";
    m["gui.fontsub.winui.size.badge_custom"]    = L"Size %d pt";
    m["gui.fontsub.winui.size.current_default"] = L"Current Size: %d pt (System Default)";
    m["gui.fontsub.winui.size.current_custom"]  = L"Configured Size: %d pt (Default %d pt)";
    m["gui.fontsub.adj.target_redirected"]      = L"Priority Adjusted: Selected '%s' matches 1st-priority [Font Group Rule #%zu] (→ '%s'), so '%s' will be applied.";
    m["gui.fontsub.adj.target_cleared"]         = L"Priority Adjusted: Selected '%s' matches 1st-priority [Font Group Rule #%zu] (empty/unregistered target), so the system default font is kept.";
    m["gui.fontsub.adj.target_blocked_cycle"]   = L"Circular Loop Blocked: Selected '%s' matches cyclic 1st-priority [Font Group Rule #%zu] (%s), so it is ignored during rendering to prevent an infinite loop and the system default font is kept.";
    m["gui.fontsub.adj.sys_source_override"]    = L"Priority Adjusted: Native system font '%s' for this component is directly matched by 1st-priority [Font Group Rule #%zu] ('%s'), taking precedence over '%s'.";
    m["gui.fontsub.adj.style_partial_custom"]   = L"Priority Adjusted: '%s' in this style follows 1st-priority [Font Group Rule #%zu] ('%s'); other fonts in this style use this representative font.";
    m["gui.fontsub.adj.style_overridden_winui"] = L"Priority Adjusted: 2nd-priority [Windows UI System Fonts] (%s) take precedence over this 3rd-priority [Common Style Fonts] across Windows UI.";
    m["gui.fontsub.cycle.banner_title"]         = L"%zu Circular Font Substitution Conflict(s) Detected — Ignored During Rendering";
    m["gui.fontsub.cycle.banner_desc"]          = L"One or more replacement targets appear in another rule's source font group in a circular loop. To prevent infinite substitution loops during rendering, offending targets are automatically ignored and system defaults are kept.";
    m["gui.fontsub.cycle.target_blocked_hint"]  = L"Circular substitution detected — this target font is ignored during rendering (original/system default kept).";
    m["gui.fontsub.cycle.self_warn"]            = L"Circular Self-Reference Blocked: Target '%s' matches a source in the same rule (%s). Unless at least one major character region uses a different font, this value is automatically blocked and renders with the system default.";
    m["gui.fontsub.cycle.rule_warn"]            = L"Circular Loop Blocked (%s): Target '%s' feeds into another rule's source font group and loops back (%s). This target value is ignored during rendering to prevent an infinite loop.";
    m["gui.fontsub.cycle.leads_warn"]           = L"Blocked (Leads Into Cycle · %s): Target '%s' enters a circular rule chain (%s). This target value is ignored during rendering to prevent an infinite loop.";
    m["gui.fontsub.cycle.chain_notice"]         = L"Chained Substitution Notice (%s): Target '%s' is also listed as a source in another rule (%s). It currently terminates cleanly, but looping back to an earlier font will trigger cycle blocking.";
    m["gui.fontsub.cycle.region_self_warn"]     = L"Circular Fallback Blocked: Companion font '%s' is identical to this rule's target font (%s). Ignored during rendering.";
    m["gui.fontsub.cycle.region_source_warn"]   = L"Circular Fallback Blocked: Region font '%s' is already in this rule's source font group (%s). Ignored during rendering.";
    m["gui.fontsub.cycle.region_cycle_warn"]    = L"Circular Fallback Blocked (%s): Companion font '%s' loops through another rule (%s). Ignored during rendering.";
    m["gui.fontsub.cycle.region_cycle_cross_warn"] = L"Circular Fallback Blocked: Companion font '%s' loops through another substitution setting (%s). Ignored during rendering.";
    m["gui.fontsub.cycle.cross_tier_warn"]      = L"Circular Loop Blocked: Selected '%s' forms a circular substitution loop (%s). Ignored during rendering so the system default font is used.";
    m["gui.fontsub.cycle.source_blocked_hint"]  = L"Circular loop starts here — ignored during rendering (rendered with system default font).";
    m["gui.fontsub.cycle.slot_blocked_hint"]    = L"Circular substitution detected — ignored during rendering (system default font is used).";
    m["gui.fontsub.gasp.missing_warn"]          = L"Missing GDI Smoothing (gasp) Table: This font lacks a 'gasp' table. Hooked apps render smoothly via saeot FreeType, but unhooked GDI windows (excluded or sandboxed apps) may display jagged 1-bit text.";
    m["gui.fontsub.gasp.no_ui_gray_warn"]       = L"No GDI Grayscale (gasp) at UI Sizes: This font disables GDI grayscale smoothing at typical UI sizes (9–17px). Hooked apps render smoothly via saeot FreeType, but unhooked GDI windows (excluded or sandboxed apps) may display jagged 1-bit text.";
    m["gui.fontsub.common.title"]        = L"Common Style Representative Fonts (3rd Priority)";
    m["gui.fontsub.common.desc"]         = L"Like a web browser, set representative fonts for Sans-serif, Serif, and Fixed-width to apply system-wide. Unset or unregistered fonts fall back to system defaults.";
    m["gui.fontsub.common.enable"]       = L"Enable Common Style Font Substitution";
    m["gui.fontsub.common.sans"]         = L"Sans-serif (Gothic / UI)";
    m["gui.fontsub.common.serif"]        = L"Serif (Roman / Editorial)";
    m["gui.fontsub.common.mono"]         = L"Fixed-width (Monospace / Code)";
    m["gui.fontsub.rules.title"]         = L"Font Group Replacement Rules (1st Priority · Highest)";
    m["gui.fontsub.rules.desc"]          = L"Map one or more source fonts to a single replacement target font. Always takes highest priority; if the target font is empty or unregistered, those source fonts keep system defaults.";
    m["gui.fontsub.rules.enable"]        = L"Enable Font Group Replacement Rules";
    m["gui.fontsub.rules.add_row"]       = L"+ Add Rule";
    m["gui.fontsub.rules.empty"]         = L"No custom font replacement rules yet. Click [+ Add Rule] in the top corner to create one.";
    m["gui.fontsub.row.sources"]         = L"Source Fonts";
    m["gui.fontsub.row.target"]          = L"Target Font";
    m["gui.fontsub.row.sources_empty"]   = L"Click + to add source fonts to replace.";
    m["gui.fontsub.row.target_empty"]    = L"Click + to pick a replacement target font.";
    m["gui.fontsub.row.delete_tip"]      = L"Delete this rule row";
    m["gui.fontsub.chip.add_tip"]        = L"Add font";
    m["gui.fontsub.chip.edit_tip"]       = L"Click or press Enter to edit · Click × or press Delete to remove";
    m["gui.fontsub.chip.remove_tip"]     = L"Remove (Delete)";
    m["gui.fontsub.input_placeholder"]   = L"Type or pick a font name...";
    m["gui.fontsub.btn.cancel_edit"]     = L"Cancel";
    m["gui.fontsub.btn.cancel_edit_tip"] = L"Collapse the font list and keep the previously applied font (Esc)";
    m["gui.fontsub.btn.no_replacement"]  = L"No Replacement";
    m["gui.fontsub.btn.no_replacement_tip"] = L"Collapse the font list and clear the replacement font to use system default";
    m["gui.fontsub.btn.copy_font_tip"]      = L"Copy this replacement font name inside saeot (does not use system clipboard)";
    m["gui.fontsub.btn.copied_font_tip"]    = L"Copied inside saeot: %ls (system clipboard untouched)";
    m["gui.fontsub.btn.paste_font_tip"]     = L"Paste copied replacement font: %ls (in-app buffer)";
    m["gui.fontsub.btn.paste_font_empty_tip"] = L"No copied replacement font yet (click a Copy icon first)";
    m["gui.fontsub.system_default"]      = L"Not set — follows system default";
    m["gui.fontsub.preview_sample"]      = L"The quick brown fox jumps over 0123456789 · 다람쥐 헌 쳇바퀴";
    m["gui.fontsub.preview_sample_mono"] = L"const saeot = \"Mono 0O1lI {}[]\"; // 0123456789";
    m["gui.fontsub.preview_missing"]     = L"Not registered on this system. (Preview unavailable · System default will be used.)";
    m["gui.fontsub.source_missing"]      = L"Not registered on this system. (Preview unavailable · Still replaced when requested by apps.)";
    m["gui.fontsub.target_empty_hint"]   = L"Target font is empty — source fonts will use system defaults.";
    m["gui.fontsub.target_missing_hint"] = L"Not registered on this system. (Preview unavailable · Source fonts will use system defaults.)";
    m["gui.fontsub.rule.fallback_sys_default"]     = L"Render regions absent from source fonts using system default font";
    m["gui.fontsub.rule.fallback_sys_default_tip"] = L"When enabled, regions absent from the source fonts (or unassigned missing regions below) fall back to Windows system default fonts. When disabled, manage global major character regions directly; unassigned missing regions may render missing glyphs.";
    m["gui.fontsub.rule.missing_regions_hdr"]      = L"Source regions missing in target font (%zu)";
    m["gui.fontsub.rule.missing_regions_desc"]     = L"Regions covered by the source fonts but absent from the target font. Autocomplete lists only installed fonts that cover each region.";
    m["gui.fontsub.rule.missing_regions_none"]     = L"✓ The target font covers all major character regions of the source font group.";
    m["gui.fontsub.rule.global_regions_hdr"]       = L"Global Major Character Regions (%zu)";
    m["gui.fontsub.rule.global_regions_desc"]      = L"Major regions supported by the source font group are listed by default. Add other global major regions below to assign per-region replacement fonts.";
    m["gui.fontsub.rule.add_region_btn"]           = L"+ Add Character Region Support";
    m["gui.fontsub.rule.add_region_tip"]           = L"Add another global major character region to configure a per-region font.";
    m["gui.fontsub.rule.remove_region_tip"]        = L"Remove added character region";
    m["gui.fontsub.rule.region_fallback_sys_hint"] = L"Empty — renders with system default font";
    m["gui.fontsub.rule.region_fallback_allow_missing"] = L"Empty — missing glyphs allowed";
    m["gui.fontsub.rule.region_fallback_keep_target_hint"] = L"Empty — keeps target font";
    m["gui.fontsub.rule.region_fallback_add_tip"]  = L"Assign a companion font covering this region";
    m["gui.fontsub.rule.region_fallback_placeholder"] = L"Type or pick a font covering this region...";
    m["gui.fontsub.rule.region_not_covered_warn"]  = L"This font does not fully cover this character region";
    m["gui.fontsub.rule.region_no_installed_fonts"]= L"No installed font on this system covers this region";
    m["gui.fontsub.slot.fallback_sys_default"]     = L"Render unassigned or unsupported character regions using system UI default font";
    m["gui.fontsub.slot.fallback_sys_default_tip"] = L"When enabled, missing regions left unassigned below (or unsupported characters) fall back cleanly to Windows system UI default fonts. When disabled, unassigned regions may render missing glyphs.";
    m["gui.fontsub.slot.missing_regions_hdr"]      = L"Major character regions unsupported by this font (%zu)";
    m["gui.fontsub.slot.missing_regions_desc"]     = L"Major global & C/J/K regions absent from this font. Autocomplete lists only installed fonts that cover each region.";
    m["gui.fontsub.slot.missing_regions_none"]     = L"✓ This font covers all major global & C/J/K character regions.";
    m["gui.fontsub.slot.region_fallback_sys_hint"] = L"Empty — renders with system UI default font";
    m["gui.fontsub.region.latin_basic"]            = L"Basic Latin (English · Digits)";
    m["gui.fontsub.region.latin_ext"]              = L"Extended Latin (European Accents)";
    m["gui.fontsub.region.vietnamese"]             = L"Vietnamese";
    m["gui.fontsub.region.greek"]                  = L"Greek";
    m["gui.fontsub.region.cyrillic"]               = L"Cyrillic (Russian, etc.)";
    m["gui.fontsub.region.hebrew"]                 = L"Hebrew";
    m["gui.fontsub.region.arabic"]                 = L"Arabic";
    m["gui.fontsub.region.thai"]                   = L"Thai";
    m["gui.fontsub.region.devanagari"]             = L"Devanagari (Hindi, etc.)";
    m["gui.fontsub.region.hangul"]                 = L"Hangul (Korean)";
    m["gui.fontsub.region.jp_kana"]                = L"Japanese Kana (Hiragana · Katakana)";
    m["gui.fontsub.region.cjk_jp"]                 = L"Japanese Kanji (Shinjitai · Kokuji)";
    m["gui.fontsub.region.cjk_sc"]                 = L"Simplified Chinese Hanzi";
    m["gui.fontsub.region.cjk_tc"]                 = L"Traditional Chinese · Korean Hanja";
    m["gui.fontsub.region.symbols"]                = L"General Symbols · Punctuation · Currency";
    m["gui.fontsub.master_enable"]       = L"Enable Font Substitution";
    m["gui.fontsub.btn_save_apply"]      = L"Save & Apply";
    m["gui.fontsub.dirty_hint"]          = L"Unsaved changes — click [Save & Apply] to take effect.";
    m["gui.fontsub.saved_active"]        = L"Active · Common styles %s · %zu rule(s)";
    m["gui.fontsub.saved_active_v2"]     = L"Active · Windows UI %s · Common Styles %s · %zu Group Rule(s)";
    m["gui.fontsub.saved_active_v3"]     = L"Active · Group Rules %s (%zu) · Windows UI %s · Common Styles %s";
    m["gui.fontsub.saved_off"]           = L"Disabled — check any tab's enable box next to its title and click [Save & Apply] to activate.";
    m["gui.fontsub.saved_reboot_needed"] = L"⚠ Saved · Restarting your system is recommended for legacy Windows UI changes to take full effect";
    m["gui.fontsub.reboot.dlg_title"]    = L"System Restart Recommended";
    m["gui.fontsub.reboot.dlg_hdr_apply"]   = L"Restarting your PC is recommended so legacy Windows UI font changes take full effect.";
    m["gui.fontsub.reboot.dlg_hdr_restore"] = L"Restarting your PC is recommended to completely restore legacy Windows UI fonts to system defaults.";
    m["gui.fontsub.reboot.dlg_body"]     = L"Windows loads legacy system UI font mappings (FontSubstitutes / WindowMetrics) used by classic dialogs, menus, titlebars, and Explorer icons into the kernel at boot time.\n\nYour changes have been safely saved and will apply across legacy Windows UI after restarting your PC. (Turning saeot off or uninstalling automatically restores native Windows fonts.)";
    m["gui.fontsub.reboot.dlg_areas_lbl"]= L"Changed OS areas where restart is recommended: %s";
    m["gui.fontsub.reboot.dlg_admin_note"]= L"Note: The elevated background engine is not currently running, so HKLM system font mappings (MS Shell Dlg / Segoe UI) were skipped. Run the installer or 'saeot_cli install' as Administrator for full legacy system dialog coverage.";
    m["gui.fontsub.reboot.dlg_close"]    = L"OK (Restart Later)";
    m["gui.fontsub.reboot.banner_title"] = L"System Restart Recommended — Legacy Windows UI Font Changes Pending";
    m["gui.fontsub.reboot.banner_desc"]  = L"Boot-time legacy Windows UI font settings (%s) were changed. Restarting your PC is recommended for changes to apply completely across classic dialogs, menus, titlebars, and Explorer.";
    m["gui.fontsub.reboot.banner_desc_restore"] = L"Legacy Windows UI font settings (%s) were restored to defaults. Restarting your PC is recommended to finish reverting to native Windows fonts.";

    // CLI
    m["cli.banner"]             = L"  saeot (새옷) v%s [%s] — macOS Font Rendering & Color Emoji Controller for Windows 10/11";
    m["cli.priv.admin"]         = L"[Administrator] — Full Windows UI coverage & elevated startup install available";
    m["cli.priv.user"]          = L"[Standard User] — Desktop app control ready (Admin recommended for WinUI/UWP & install)";
    m["cli.priv.line"]          = L"  Terminal Privilege: %s\n";
    m["cli.usage.cmds"]         =
        L"\n[Commands]\n"
        L"  saeot_cli on                Enable saeot (auto-starts engine)        [User / Admin recommended]\n"
        L"  saeot_cli off               Pause & switch to Windows native fonts   [Standard User]\n"
        L"  saeot_cli status [--brief|--font <font>]  Full rendering/substitution/cycle/diag report [Standard User]\n"
        L"  saeot_cli style <name>      Preset: classic-grayscale|sequoia|light|strong|classic\n"
        L"  saeot_cli pixel <mode>      Pixel: grayscale|rgb|bgr|aliased         [Standard User]\n"
        L"  saeot_cli hinting <mode>    Hinting: none|light|normal               [Standard User]\n"
        L"  saeot_cli subpixel <n>      Subpixel positioning: 1|2|4|8            [Standard User]\n"
        L"  saeot_cli lcdfilter <mode>  LCD filter: light|default|none           [Standard User]\n"
        L"  saeot_cli ebdt <opt>        Ignore EBDT: on|off|list|cache|refresh   [Standard User]\n"
        L"  saeot_cli fontsub [cmd]     View and edit font substitution rules    [Standard User]\n"
        L"  saeot_cli macinput [cmd]    macOS input (special chars & subword)    [Standard User]\n"
        L"  saeot_cli chromium-boost <m> Chromium boost: off|hanja|all           [Standard User]\n"
        L"  saeot_cli channel <ch>      Update channel: release|beta             [Standard User]\n"
        L"  saeot_cli diagnose [filter] Inspect app subsystem, engines & hook    [Standard User]\n"
        L"  saeot_cli logs [clear]      View or clear diagnostic JSONL logs      [Standard User]\n"
        L"  saeot_cli update            Check GitHub Releases for newer version  [Standard User]\n"
        L"  saeot_cli upgrade [-y]      Download, upgrade & list restart procs   [★ Admin UAC]\n"
        L"  saeot_cli terms [release|beta] Show User Terms (Release or Beta)     [Standard User]\n"
        L"  saeot_cli lang <code>       Language: auto|ko|en|(lang/*.lang)       [Standard User]\n"
        L"  saeot_cli theme <mode>      UI Theme: auto(system)|light|dark        [Standard User]\n"
        L"  saeot_cli reset             Reset all font settings to defaults      [Standard User]\n"
        L"  saeot_cli gui               Open settings & live preview window      [Standard User]\n"
        L"  saeot_cli stop              Stop saeot completely & restore native   [User / Admin if elevated]\n"
        L"\n[Install / Uninstall (Auto-Start)]\n"
        L"  saeot_cli install           Register startup task & start            [★ Admin Recommended]\n"
        L"  saeot_cli uninstall [--delete-settings|--keep-settings]\n"
        L"                              Remove startup task & restore native     [★ Admin Recommended]\n"
        L"\n[User Terms & Recovery]\n"
        L"  • Installing, running, or using saeot implies acceptance of the User Terms for\n"
        L"    your build channel (Release/Beta) — run 'saeot_cli terms' to read.\n"
        L"  • Settings are saved automatically and persist across restarts.\n"
        L"  • Emergency Revert Hotkey: Ctrl + Alt + Shift + F12\n\n";
    m["cli.status.hdr"]         = L"\n[saeot Status]\n";
    m["cli.status.stopped"]     = L"  Status:         ○ Stopped (Windows Native Font Rendering)\n";
    m["cli.status.cfg"]         = L"  Config File:    %s\n";
    m["cli.status.install_verified"] = L"  Install Path:   ✓ Running from installed path (%s)\n";
    m["cli.status.install_mismatch"] = L"  Install Path:   ⚠ Running outside installed path (%s | Installed: %s)\n";
    m["cli.status.install_portable"] = L"  Install Path:   ○ Portable / Uninstalled path (%s)\n";
    m["cli.status.lang"]        = L"  Language:       %s (Active: %s)\n";
    m["cli.status.theme"]       = L"  UI Theme:       %s (Active: %s)\n";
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
    m["cli.status.chromium_boost"] = L"  Chromium Boost: %s (%s)\n";
    m["cli.status.channel"]     = L"  Update Channel: %s (%s)\n";
    m["cli.status.fontsub_on"]  = L"  Font Replace:   ● Active (Common styles: %s | Rules: %zu)\n";
    m["cli.status.fontsub_off"] = L"  Font Replace:   ○ Off (%zu rule(s) configured)\n";
    m["cli.status.ebdt_on"]     = L"Enabled (Ignore embedded bitmaps · smooth vector outlines)";
    m["cli.status.ebdt_off"]    = L"Disabled (Use embedded bitmap strikes when present)";
    m["cli.status.ebdt_mirror_valid"]   = L"  EBDT Mirrors:   ● Valid · Per-font mirror active (%zu/%zu cached & verified | Edge/Chrome hits: %lld)\n";
    m["cli.status.ebdt_mirror_warn"]    = L"  EBDT Mirrors:   ▲ Attention (%zu/%zu valid — run 'saeot_cli ebdt cache')\n";
    m["cli.status.ebdt_mirror_standby"] = L"  EBDT Mirrors:   ○ Standby (%zu/%zu cached — Ignore EBDT OFF, using original fonts)\n";
    m["cli.status.ebdt_mirror_empty"]   = L"  EBDT Mirrors:   — No installed EBDT fonts (0)\n";
    m["cli.status.procs"]       = L"  Hooked Apps:    %ld (Service PID %ld / Tray PID %ld)\n";
    m["cli.status.cig"]         = L"  Chromium CIG:   %ld protected renderer(s) (macOS Avalon.Graphics contrast/gamma synced)\n";
    m["cli.status.stats"]       = L"  Telemetry:      %lld glyphs (GDI %lld / DirectWrite %lld / Safe Fallbacks %lld)\n";
    m["cli.status.tuning"]      = L"  Tuning:         Stem %.2f | Gamma %.2f | Light Contrast %.2f | Dark Contrast %.2f\n";
    m["cli.status.diag_ok"]     = L"  Diag Log:       ● Clean (no rendering/compatibility failures detected | %s)\n\n";
    m["cli.status.diag_alert"]  = L"  Diag Log:       ▲ %zu compatibility failure(s) detected (Latest: %s / %s — run 'saeot_cli logs')\n\n";
    m["cli.logs.hdr"]           = L"\n[saeot Compatibility Diagnostic Log (JSONL)]\n  Log File:  %s\n  Failures:  %zu total (showing latest %zu)\n";
    m["cli.logs.empty"]         = L"  No rendering/compatibility failure events recorded.\n\n";
    m["cli.logs.cleared"]       = L"[saeot] ✓ Diagnostic logs cleared and compatibility alert acknowledged.\n";
    m["cli.msg.terms_hint"]     = kAppIsBetaBuild
        ? L"  [Beta Terms] Using this pre-release Beta build implies acceptance of the Beta User Terms, including elevated compatibility risks and local error logging. (Run 'saeot_cli terms' to read.)\n"
        : L"  [Release Terms] Using saeot implies acceptance of the Release User Terms, including operation model, compatibility notice, and local error logging. (Run 'saeot_cli terms' to read.)\n";
    m["cli.msg.on"]             = L"[saeot] ● macOS font rendering enabled.\n";
    m["cli.msg.on_user_warn"]   = L"  [Note] Running as Standard User. For WinUI/UWP & elevated apps, run 'saeot_cli install' in an Admin PowerShell.\n";
    m["cli.msg.off"]            = L"[saeot] ○ Paused — switched immediately to Windows native fonts.\n";
    m["cli.msg.stop"]           = L"[saeot] ■ Stopped completely — Windows 11 native font rendering restored.\n";
    m["cli.msg.reset"]          = L"[saeot] ↺ All font & pixel settings reset to factory defaults (macOS Classic Grayscale) and saved.\n";
    m["cli.msg.style_ok"]       = L"[saeot] Style preset saved & applied: %s\n";
    m["cli.msg.style_err"]      = L"[Error] Unknown style '%s' (available: classic-grayscale | sequoia | light | strong | classic)\n";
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
    m["cli.msg.theme_ok"]       = L"[saeot] UI theme saved & applied: %s (Active: %s)\n";
    m["cli.msg.theme_err"]      = L"[Error] Unknown UI theme '%s' (available: auto | system | light | dark)\n";
    m["cli.msg.chromium_boost_ok"]  = L"[saeot] Chromium browser boost mode saved & applied: %s (%s)\n";
    m["cli.msg.chromium_boost_err"] = L"[Error] Unknown Chromium boost mode '%s' (available: off | hanja | all)\n";
    m["cli.msg.channel_ok"]         = L"[saeot] Update channel saved: %s (%s)\n";
    m["cli.msg.channel_err"]        = L"[Error] Unknown update channel '%s' (available: release | beta)\n";
    m["cli.msg.update_banner"]      = L"  ★ [Update · %s channel] New version %s (%s) available (installed v%s) — run 'saeot_cli upgrade'\n";
    m["cli.msg.install_user"]   = L"\n[Privilege Note] Installing as Standard User. Run in an Admin PowerShell for full Windows 11 UI coverage.\n\n";
    m["cli.msg.install_admin"]  = L"[saeot] ★ Registered elevated startup tasks (Task Scheduler /RL HIGHEST: %d/%d).\n";
    m["cli.msg.install_hkcu"]   = L"[saeot] Registered user startup entry (HKCU\\Run).\n";
    m["cli.msg.install_done"]   = L"[saeot] ● Installed & started! Green tray icon means active. (Emergency Revert: Ctrl+Alt+Shift+F12)\n";
    m["cli.msg.uninstall_user"] = L"[Privilege Note] Uninstalling as Standard User. Run as Admin to remove elevated scheduled tasks.\n";
    m["cli.msg.uninstall_done"] = L"[saeot] ✓ Uninstalled completely and restored native Windows fonts.\n";
    m["cli.msg.busy"]           = L"[Busy] Another saeot operation is currently in progress. Please try again in a moment.\n";
    m["cli.msg.upgrade_busy"]   = L"[Busy] Another saeot upgrade or installation is already in progress. Please wait for it to finish.\n";
    m["cli.msg.unknown_cmd"]    = L"[Error] Unknown command '%s'. Run 'saeot_cli help' for usage.\n";

    // CLI Font Substitution
    m["cli.fontsub.hdr"]            = L"\n[saeot Font Substitution Settings]\n";
    m["cli.fontsub.config_path"]    = L"  Config File:       %s\n";
    m["cli.fontsub.priority_line"]  = L"  Priority Order:    1st Custom Font Group Rules  >  2nd Windows UI System Fonts  >  3rd Common Styles\n";
    m["cli.fontsub.master_state"]   = L"  Font Substitution: %s\n";
    m["cli.fontsub.winui_state"]    = L"  Windows UI Fonts:  %s\n";
    m["cli.fontsub.common_state"]   = L"  Common Styles:     %s\n";
    m["cli.fontsub.winui_toggled"]  = L"[saeot] Windows UI System Font replacement saved & applied: %s\n";
    m["cli.fontsub.winui_set"]      = L"[saeot] Windows UI [%s] font saved & applied: %s\n";
    m["cli.fontsub.winui_size_set"]     = L"[saeot] Windows UI [%s] font size saved & applied: %d pt\n";
    m["cli.fontsub.winui_size_cleared"] = L"[saeot] Windows UI [%s] font size restored to System Default (%d pt).\n";
    m["cli.fontsub.err_size"]           = L"[saeot] Error: font size must be an integer between %d and %d (pt), or 'default'/'clear'.\n";
    m["cli.fontsub.on_label"]       = L"● Enabled";
    m["cli.fontsub.off_label"]      = L"○ Disabled";
    m["cli.fontsub.sys_default"]    = L"(Not set — System Default)";
    m["cli.fontsub.not_installed"]  = L" [Not installed — falls back to system default]";
    m["cli.fontsub.not_inst_src"]   = L" [Not installed]";
    m["cli.fontsub.rules_hdr"]      = L"\n  [1st · Font Group Replacement Rules: %s (%zu)]\n";
    m["cli.fontsub.rules_toggled"]  = L"[saeot] Saved & applied Font Group Rules replacement: %s\n";
    m["cli.fontsub.rules_empty"]    = L"    (No rules configured. Run 'saeot_cli fontsub add \"Src1,Src2\" \"TargetFont\"' to add one.)\n";
    m["cli.fontsub.saved_on"]       = L"[saeot] ● Font substitution enabled, saved, and applied.\n";
    m["cli.fontsub.saved_off"]      = L"[saeot] ○ Font substitution disabled, saved, and applied.\n";
    m["cli.fontsub.common_toggled"] = L"[saeot] Common style font substitution saved & applied: %s\n";
    m["cli.fontsub.common_set"]     = L"[saeot] Common style [%s] font saved & applied: %s\n";
    m["cli.fontsub.common_warn_missing"] = L"  [Note] '%s' is not currently installed on this system, so system defaults will be used.\n";
    m["cli.fontsub.rule_added"]     = L"[saeot] Added & applied rule #%zu.\n";
    m["cli.fontsub.rule_updated"]   = L"[saeot] Updated & applied rule #%zu.\n";
    m["cli.fontsub.rule_removed"]   = L"[saeot] Removed & applied rule #%zu.\n";
    m["cli.fontsub.rules_cleared"]  = L"[saeot] Cleared all %zu custom font substitution rule(s) and applied.\n";
    m["cli.fontsub.err_index"]      = L"[Error] Invalid rule index '%s' (valid range: 0 .. %zu)\n";
    m["cli.fontsub.err_src_index"]  = L"[Error] Could not find source font '%s' in rule #%zu.\n";
    m["cli.fontsub.err_args"]       = L"[Error] Missing or invalid arguments. Run 'saeot_cli fontsub help' for usage.\n";
    m["cli.fontsub.installed_hdr"]  = L"\n[Installed System Fonts: %zu]\n";
    m["cli.fontsub.fallback_toggled"]     = L"[saeot] Saved & applied system-default fallback for rule #%zu: %s\n";
    m["cli.fontsub.region_set"]           = L"[saeot] Saved & applied companion fallback for rule #%zu [%s]: %s\n";
    m["cli.fontsub.region_cleared"]       = L"[saeot] Cleared & applied companion fallback for rule #%zu [%s].\n";
    m["cli.fontsub.region_warn_uncovered"]= L"  [Warning] Font '%s' does not fully cover the [%s] character region.\n";
    m["cli.fontsub.err_region"]           = L"[Error] Unknown character region '%s'. Run 'saeot_cli fontsub regions' to list valid keys.\n";
    m["cli.fontsub.regions_hdr"]          = L"\n[Supported Character Region Keys (%zu)]\n";
    m["cli.fontsub.rule_fallback_line"]   = L"      System-default fallback for uncovered regions: %s\n";
    m["cli.fontsub.rule_missing_line"]    = L"      Source regions missing in target:              %s\n";
    m["cli.fontsub.rule_region_fb_line"]  = L"      Per-region companion fallbacks:                %s\n";
    m["cli.fontsub.winui_fallback_toggled"]  = L"[saeot] Saved & applied system UI default fallback for Windows UI [%s]: %s\n";
    m["cli.fontsub.winui_region_set"]        = L"[saeot] Saved & applied companion fallback for Windows UI [%s] [%s]: %s\n";
    m["cli.fontsub.winui_region_cleared"]    = L"[saeot] Cleared & applied companion fallback for Windows UI [%s] [%s].\n";
    m["cli.fontsub.common_fallback_toggled"] = L"[saeot] Saved & applied system UI default fallback for Common Style [%s]: %s\n";
    m["cli.fontsub.common_region_set"]       = L"[saeot] Saved & applied companion fallback for Common Style [%s] [%s]: %s\n";
    m["cli.fontsub.common_region_cleared"]   = L"[saeot] Cleared & applied companion fallback for Common Style [%s] [%s].\n";
    m["cli.fontsub.slot_fallback_line"]      = L"      System UI default fallback for unassigned regions: %s\n";
    m["cli.fontsub.slot_missing_line"]       = L"      Unsupported major character regions:               %s\n";
    m["cli.fontsub.slot_region_fb_line"]     = L"      Per-region companion fallbacks:                    %s\n";
    m["cli.fontsub.cycle_blocked_tag"]    = L" [BLOCKED: Circular Loop — Unused at Runtime]";
    m["cli.fontsub.cycle_ok"]             = L"  Cycle Check:       ✓ No circular substitution conflicts detected\n";
    m["cli.fontsub.cycle_found"]          = L"  Cycle Check:       ⚠ %zu circular conflict(s) detected (offending targets ignored during rendering)\n";
    m["cli.fontsub.reboot_required"]= L"\n[!] System Restart Recommended\n  Legacy Windows UI system font area(s) changed: %s\n  Windows loads these tables at boot, so restarting your PC is recommended for full effect.\n";
    m["cli.fontsub.reboot_restore"] = L"\n[!] System Restart Recommended\n  Legacy Windows UI system font area(s) restored to native defaults: %s\n  Restarting your PC is recommended to finish reverting to native Windows fonts.\n";
    m["cli.fontsub.reboot_admin_note"] = L"  [Note] Elevated background engine is not running, so HKLM FontSubstitutes (MS Shell Dlg / Segoe UI) were not synced.\n         Run in an elevated terminal or register the background service via 'saeot_cli install'.\n";
    m["cli.fontsub.usage"]          =
        L"\n[saeot_cli fontsub Usage]\n"
        L"  Priority: 1st Custom Font Group Rules  >  2nd Windows UI System Fonts  >  3rd Common Styles\n\n"
        L"  saeot_cli fontsub [status|list]                            Show font substitution settings & priority adjustments\n"
        L"  saeot_cli fontsub on | off                                 Enable or disable font substitution\n"
        L"  saeot_cli fontsub rules on | off                           Enable or disable Font Group Replacement Rules\n"
        L"  saeot_cli fontsub winui on | off                           Enable or disable Windows UI System Font replacement\n"
        L"  saeot_cli fontsub winui <component> <font|clear>           Set a Windows UI component font\n"
        L"  saeot_cli fontsub winui fallback <component> on|off        Toggle system UI default fallback for Windows UI\n"
        L"  saeot_cli fontsub winui region <comp> <region> <font|clear> Assign or clear Windows UI companion font\n"
        L"      Components: system | caption | smcaption | menu | message | status | icon\n"
        L"  saeot_cli fontsub common on | off                          Enable or disable common style fonts\n"
        L"  saeot_cli fontsub common sans|serif|mono <font|clear>      Set representative font (or clear)\n"
        L"  saeot_cli fontsub common fallback sans|serif|mono on|off   Toggle system UI default fallback for Common Style\n"
        L"  saeot_cli fontsub common region <style> <region> <font|clear> Assign or clear Common Style companion font\n"
        L"  saeot_cli fontsub add <src1,src2,...> <target>             Add a 1st-priority custom font group rule\n"
        L"  saeot_cli fontsub edit <idx> <src1,...> <target>           Replace an existing rule (0-based)\n"
        L"  saeot_cli fontsub add-source <idx> <font>                  Append a source font to a rule\n"
        L"  saeot_cli fontsub remove-source <idx> <srcIdx|name>        Remove a source font from a rule\n"
        L"  saeot_cli fontsub set-target <idx> <target|clear>          Change or clear a rule's target font\n"
        L"  saeot_cli fontsub fallback <idx> on|off                    Toggle system-default fallback for uncovered regions\n"
        L"  saeot_cli fontsub region <idx> <region> <font|clear>       Assign or clear a missing-region companion font\n"
        L"  saeot_cli fontsub regions [idx|region]                     List region keys or installed fonts covering a region\n"
        L"  saeot_cli fontsub remove <idx>                             Delete a rule row\n"
        L"  saeot_cli fontsub clear                                    Remove all custom replacement rules\n"
        L"  saeot_cli fontsub installed [filter]                       List/search registered system fonts\n\n";

    // macOS Keyboard Input (Special Characters + Subword Navigation)
    m["menu.macinput.chars"]            = L"macOS Special Char Shortcuts";
    m["menu.macinput.subword"]          = L"macOS Subword Cursor Move";
    m["balloon.macinput_saved.title"]   = L"macOS Keyboard Input Applied";
    m["balloon.macinput_saved.msg"]     = L"Special Chars: %s · Subword Nav: %s";
    m["gui.macinput.page_title"]        = L"macOS Keyboard Input";
    m["gui.macinput.exp_badge"]         = L"Experimental";
    m["gui.macinput.exp_desc"]          = L"Brings macOS ⌥ special character shortcuts and CamelCase/symbol subword cursor navigation & deletion to Windows.";
    m["macinput.trigger.capslock"]      = L"CapsLock";
    m["macinput.trigger.auto_kr106"]    = L"Auto (Korean 103/106 detected → Left Alt)";
    m["macinput.trigger.auto_std"]      = L"Auto (Standard keyboard → Both Alt)";
    m["macinput.trigger.lalt"]          = L"Left Alt";
    m["macinput.trigger.ralt"]          = L"Right Alt (AltGr)";
    m["macinput.trigger.bothalt"]       = L"Both Alt (Left & Right Alt)";
    m["macinput.trigger.rctrl"]         = L"Right Ctrl";
    m["macinput.trigger.ctrlalt"]       = L"Ctrl + Alt Chord";
    m["macinput.trigger_sym.capslock"]  = L"⇪";
    m["macinput.trigger_sym.lalt"]      = L"Left ⌥";
    m["macinput.trigger_sym.ralt"]      = L"Right ⌥";
    m["macinput.trigger_sym.bothalt"]   = L"Both ⌥";
    m["macinput.trigger_sym.rctrl"]     = L"Right ⌃";
    m["macinput.trigger_sym.ctrlalt"]   = L"⌃ + ⌥";
    m["macinput.deadkey.none"]          = L"No Combining";
    m["macinput.deadkey.combine"]       = L"Enable Combining Accents";
    m["gui.macinput.capslock_advantage"]= L"Using CapsLock as the trigger key keeps your hand on the home row with zero conflicts against Windows, browser, or IDE Alt/Ctrl shortcuts while preserving normal CapsLock tapping and continuous native hold when no other key is combined.";
    m["gui.macinput.chars.capslock_note"]= L"Using ⇪ as the trigger key keeps your hand on the home row with zero conflicts against existing ⌥/⌃ shortcuts while preserving normal ⇪ tap and hold behavior when pressed alone.";
    m["macinput.fallback.ctrl"]         = L"Windows word move/delete (Ctrl+←/→/BS/Del)";
    m["macinput.fallback.passthrough"]  = L"Accept original input as-is (Passthrough)";
    m["gui.macinput.safety_title"]      = L"Anti-Cheat & Game Auto-Protection";
    m["gui.macinput.safety_desc"]       = L"Both features default to OFF. Whenever neither is enabled—or when any anti-cheat or protected game runs—the keyboard hook (WH_KEYBOARD_LL) is completely removed.";
    m["gui.macinput.tab.chars"]         = L"macOS Special Characters";
    m["gui.macinput.tab.subword"]       = L"macOS Subword Navigation";
    m["gui.macinput.chars.title"]       = L"macOS ⌥ Special Character Shortcuts (94 · Physical Scan Code)";
    m["gui.macinput.chars.desc"]        = L"Types macOS special characters by physical key position regardless of IME state. Choose between No Combining or Combining Accents for the 5 dead keys (`, E, U, I, N); unchecked items pass through untouched.";
    m["gui.macinput.chars.trigger_lbl"] = L"Default Trigger Key";
    m["gui.macinput.chars.deadkey_lbl"] = L"Combining Accent Input";
    m["gui.macinput.kb_badge_kr106"]    = L"Detected Keyboard: Korean 103/106-key — Auto uses Left Alt (preserves Han/Eng key)";
    m["gui.macinput.kb_badge_std"]      = L"Detected Keyboard: Standard Keyboard — Auto uses Both Alt";
    m["gui.macinput.chars.kb_badge_kr106"] = L"Detected Keyboard: Korean 103/106-key (Right ⌥ position is Han/Eng)";
    m["gui.macinput.chars.kb_badge_std"]   = L"Detected Keyboard: Standard Keyboard (Both ⌥ available)";
    m["gui.macinput.deadkey_note"]      = L"No Combining: The 5 dead keys (%s+`, %s+E, %s+U, %s+I, %s+N) immediately emit their standalone accent symbol.";
    m["gui.macinput.deadkey_note_combine"] = L"Combining Enabled: Press %s+`, %s+E, %s+U, %s+I, %s+N followed by a vowel or N to compose (e.g. %s+E → e = é, ⇧+E = É · Space = symbol · ⌫/⎋ = cancel).";
    m["gui.macinput.excl.title"]        = L"Excluded Programs (Keep Original Input)";
    m["gui.macinput.excl.desc"]         = L"When any executable listed below is the active window, key input passes through untouched.";
    m["gui.macinput.excl.placeholder"]  = L"Enter process name (e.g. code.exe, idea64.exe, windowsterminal.exe)";
    m["gui.macinput.excl.add_btn"]      = L"+ Add";
    m["gui.macinput.excl.empty"]        = L"No excluded programs configured. Add an executable name (.exe) above.";
    m["gui.macinput.list.title"]        = L"macOS Special Character Shortcuts (Per-Item Enable / Disable)";
    m["gui.macinput.list.count"]        = L"Enabled: %zu / %zu (unchecked items pass through as original Trigger + Key)";
    m["gui.macinput.list.search_placeholder"] = L"Search by key, symbol, or name (e.g. apple, euro, k, 2, ∞)...";
    m["gui.macinput.list.enable_all"]   = L"Enable All";
    m["gui.macinput.list.disable_all"]  = L"Disable All";
    m["gui.macinput.list.layer1"]       = L"⌥ + Key (47)";
    m["gui.macinput.list.layer2"]       = L"⌥ + ⇧ + Key (47)";
    m["gui.macinput.list.layer1_fmt"]   = L"%s + Key (47)";
    m["gui.macinput.list.layer2_fmt"]   = L"%s + ⇧ + Key (47)";
    m["gui.macinput.list.deadkey_badge"]= L"No Combine";
    m["gui.macinput.list.deadkey_combine_badge"] = L"Combining";
    m["gui.macinput.list.no_match"]     = L"No shortcuts match your search.";
    m["gui.macinput.subword.title"]     = L"macOS-Style Subword (CamelCase + Symbol) Navigation";
    m["gui.macinput.subword.desc"]      = L"Press Trigger + ← / → (hold Shift to select) to step across CamelCase boundaries, acronyms (XMLHttp), digits, whitespace, and symbol boundaries, and Trigger + Backspace / Delete to erase one subword backward or forward. Disabled by default and automatically suspended during anti-cheat/games.";
    m["gui.macinput.subword.trigger_lbl"]   = L"Subword Navigation Trigger Key";
    m["gui.macinput.subword.fallback_lbl"]  = L"When UI Automation Cannot Inspect Control";
    m["gui.macinput.subword.fallback_desc"] = L"Choose whether controls without UIA text support (custom canvases, terminals, password fields) fall back to Windows word move/delete (Ctrl+←/→/Backspace/Delete) or pass the original input untouched. (Non-editable browser Back/Forward always passes through.)";
    m["gui.macinput.subword.example_title"] = L"Subword Boundary Example & Interactive Test Box";
    m["gui.macinput.subword.example_stops"] = L"Example stops: get|User|ID|_|v|2|.|cpp   ·   XML|Http|Request   ·   foo|->|bar";
    m["gui.macinput.subword.test_default"]  = L"getUserID_v2.cpp XMLHttpRequest 한글Test123 foo->bar";
    m["gui.macinput.btn_save_apply"]    = L"Save & Apply";
    m["gui.macinput.dirty_hint"]        = L"Unsaved changes — click [Save & Apply] to apply.";
    m["gui.macinput.status_summary"]    = L"Special Chars: %s (%zu/94)   ·   Subword Nav: %s";
    m["gui.macinput.key_legend"]        = L"※ Key symbols: ⇪ CapsLock · ⌥ Alt · ⌃ Ctrl · ⇧ Shift · ⌘ Win · ▤ Menu · ⌫ Backspace · ⎋ Esc";

    // Google Docs PNG fallback & VS Code / JetBrains IDE subword bridge localization
    m["gui.macinput.chars.gdocs_title"]    = L"Google Docs High-Res Transparent PNG Auto-Paste Fallback";
    m["gui.macinput.chars.gdocs_exp_badge"]= L"Experimental";
    m["gui.macinput.chars.gdocs_chk"]      = L"Auto-paste transparent PNG for characters rejected by Google Docs";
    m["gui.macinput.chars.gdocs_size_lbl"] = L"PNG Resolution (2ⁿ px):";
    m["gui.macinput.chars.gdocs_desc"]     = L"For glyphs blocked/dropped by Google Docs ( built-in BuildAppleLogoGlyph() vector & ◊ · ﬁ · ﬂ · ˇ ˘ ˙ ˚ ˛ ˝), matches the exact current text color, rasterizes at high 2ⁿ resolution (default 2048px — razor-sharp even across full A4 width), pastes with Win11 clipboard history exclusion (⌃+V), automatically sizes inline to the current font size while preserving full resolution, and restores your original clipboard.";
    m["gui.macinput.subword.ide_sync_note"]= L"When you change the trigger key and click [Save & Apply], already-registered VS Code family & JetBrains IDE keybindings are automatically updated to match.";

    m["macinput.vscode.auto"]           = L"Auto Hybrid: Native multi-cursor bridge for linked VS Code, TSF read for unlinked & Electron/Monaco (Recommended)";
    m["macinput.vscode.keybindings"]    = L"Opt-in keybindings.json Native 6-Command Bridge";
    m["macinput.vscode.tsf"]            = L"saeot_hook64.dll In-Process TSF (EditContext) Read";
    m["macinput.vscode.none"]           = L"Do Not Intervene";
    m["gui.macinput.subword.vscode_title"]      = L"VS Code (Cursor · Windsurf · VSCodium) & Electron/Monaco Support";
    m["gui.macinput.subword.vscode_desc_auto"]  = L"Uses native multi-cursor keybindings.json commands for linked VS Code editors, and automatically falls back to saeot_hook64.dll in-process TSF (EditContext) reading for unlinked VS Code and Electron/Monaco apps.";
    m["gui.macinput.subword.vscode_desc_kb"]    = L"Uses only the 6 opt-in keybindings.json native commands (cursorWordPart*/deleteWordPart*) in linked VS Code editors for 100% native multi-cursor fidelity.";
    m["gui.macinput.subword.vscode_desc_tsf"]   = L"Reads the active line and caret via saeot_hook64.dll in-process TSF (EditContext) without modifying keybindings.json.";
    m["gui.macinput.subword.vscode_desc_none"]  = L"Passes all subword shortcuts straight through untouched in VS Code family editors.";
    m["gui.macinput.subword.vscode_status_hdr"] = L"keybindings.json Native 6-Command Registration Status";
    m["gui.macinput.subword.vscode_btn_install"]= L"Register 6 Commands";
    m["gui.macinput.subword.vscode_btn_remove"] = L"Unregister";
    m["gui.macinput.subword.btn_refresh"]       = L"Refresh Status";
    m["gui.macinput.subword.vscode_none_found"] = L"No VS Code family user profile directory detected under %APPDATA%\\(Code|Cursor|Windsurf|VSCodium)\\User.";

    m["macinput.jetbrains.keymap"]      = L"Opt-in InDifferentHumpsMode Keymap Bridge";
    m["macinput.jetbrains.none"]        = L"Do Not Intervene";
    m["gui.macinput.subword.jb_title"]          = L"JetBrains IDE (Rider · IntelliJ IDEA · PyCharm · WebStorm · CLion · Android Studio) Support";
    m["gui.macinput.subword.jb_desc_keymap"]    = L"Non-destructively creates a child keymap ('saeot macOS Subword') inheriting your existing active keymap with all 6 InDifferentHumpsMode actions. Restart IDE after registering.";
    m["gui.macinput.subword.jb_desc_none"]      = L"Passes all subword shortcuts straight through untouched in JetBrains IDEs.";
    m["gui.macinput.subword.jb_status_hdr"]     = L"JetBrains InDifferentHumpsMode Keymap Status";
    m["gui.macinput.subword.jb_btn_install"]    = L"Register InDifferentHumpsMode Keymap";
    m["gui.macinput.subword.jb_btn_remove"]     = L"Unregister (Restore Original Keymap)";
    m["gui.macinput.subword.jb_none_found"]     = L"No JetBrains IDE or Android Studio config directory detected under %APPDATA%\\JetBrains or %APPDATA%\\Google.";

    // Developer & Development Info Card (General & Terms page)
    m["gui.gen.dev.title"]        = L"Developer & Development Info";
    m["gui.gen.dev.subtitle"]     = L"Author, open-source repository, and core engineering stack behind saeot.";
    m["gui.gen.dev.lbl_author"]    = L"Developer";
    m["gui.gen.dev.lbl_copyright"] = L"Copyright";
    m["gui.gen.dev.lbl_license"]   = L"License";
    m["gui.gen.dev.lbl_repo"]     = L"GitHub Repository";
    m["gui.gen.dev.lbl_website"]  = L"Official Website";
    m["gui.gen.dev.lbl_build"]    = L"Build Info";
    m["gui.gen.dev.lbl_ui_stack"] = L"UI & Language";
    m["gui.gen.dev.lbl_engine"]   = L"Core Engines";
    m["gui.gen.dev.lbl_pipeline"] = L"Rendering Pipeline";
    m["gui.gen.dev.val_license"]  = L"MIT License (Free & Open Source)";
    m["gui.gen.dev.btn_github"]   = L"Open GitHub Repo";
    m["gui.gen.dev.btn_website"]  = L"Open Official Site";
    m["gui.gen.dev.btn_issues"]   = L"Report an Issue";
    m["gui.gen.dev.btn_copy"]     = L"Copy Dev Info";

    // Explicit Option Footnotes (Instant Apply vs. App/Explorer Restart vs. Re-login/Reboot)
    m["gui.footnote.chromium_boost"]   = L"※ Restart Chromium-based browsers (Chrome, Edge, etc.) for changes to take effect.";
    m["gui.footnote.auto_gdi_scaling"] = L"※ Applies immediately to newly launched legacy apps/dialogs (restart already-open apps).";
    m["gui.footnote.fontsub.rules"]    = L"※ Hooked apps update immediately or on app restart. Restarting your system is recommended only when legacy OS FontSubstitutes entries change.";
    m["gui.footnote.fontsub.winui"]    = L"※ Font sizes apply immediately (some Windows shell UI updates on Explorer restart or sign-out/in; Firefox tab/titlebar sizing supported; Chrome's CR2023 tab bar fixes 12px). Restarting your system is recommended for legacy OS dialog font changes (FontSubstitutes).";
    m["gui.footnote.fontsub.common"]   = L"※ Applies immediately or after restarting running apps. If default system Sans-serif maps into legacy FontSubstitutes, restarting your system is recommended for unhooked OS dialogs.";
    m["gui.footnote.mac.ide_restart"]  = L"※ Restart the IDE after registering or updating the keymap bridge.";
    m["gui.footnote.apply_to_tray"]    = L"※ Takes effect immediately on the saeot Settings window (no restart or reboot needed).";
    m["gui.fontsub.saved_metrics_instant"] = L"✓ Saved & applied immediately (WindowMetrics updated · some shell UI updates on Explorer restart or re-login)";
    m["gui.fontsub.replaced_badge_tip"]         = L"Active font replacement (relaunching apps or restarting system recommended)";
    m["gui.fontsub.footnote.dirty"]             = L"Unsaved changes · Click [Save & Apply]";
    m["gui.fontsub.footnote.reboot_rec"]        = L"System restart recommended for marked items to fully apply (%zu active)";
    m["gui.fontsub.footnote.reboot_rec_restore"] = L"Defaults restored · System restart recommended to fully apply";
    m["gui.fontsub.footnote.active"]            = L"Marked replacements active (%zu · relaunch apps if needed)";
    m["gui.fontsub.footnote.saved_instant"]     = L"Marked items saved & applied (%zu · some shell UI updates on sign-out/in)";
    m["gui.fontsub.footnote.none"]              = L"No font replacements active";

    // Transparent NFD -> NFC Non-English Rendering & Clipboard Detection
    m["nfd.render.off"]              = L"Off (render raw NFD)";
    m["nfd.render.nfc_only"]         = L"On · Render as NFC (Default)";
    m["nfd.clip.off"]                = L"Off";
    m["nfd.clip.notify"]             = L"Notify on copy · Click to convert to NFC (Default)";
    m["nfd.clip.auto"]               = L"Auto-convert copied NFD text to NFC";
    m["gui.sec.nfd"]                 = L"NFD";
    m["gui.nfd.desc"]                = L"Renders decomposed NFD non-English text (Hangul Jamo, Japanese Kana dakuten/handakuten, Vietnamese/European diacritics) as composed NFC without mutating filenames or text data.";
    m["gui.lbl.nfd_render"]          = L"NFD → NFC Display Mode";
    m["gui.footnote.nfd_render"]     = L"* Applies immediately. Underlying files and text buffers remain untouched.";
    m["gui.lbl.nfd_clip"]            = L"Clipboard NFD Detection & Conversion";
    m["gui.footnote.nfd_clip"]       = L"* Applies to copied text only; Explorer file copies (CF_HDROP) are strictly ignored.";
    m["gui.nfd.test.header"]         = L"Live Bidirectional NFC ↔ NFD Editing Test";
    m["gui.nfd.test.desc"]           = L"Edit either the NFC or NFD field to sync the other side in real time.";
    m["gui.nfd.test.nfc_label"]      = L"NFC (Composed)";
    m["gui.nfd.test.nfd_label"]      = L"NFD (Decomposed)";
    m["gui.nfd.test.nfc_ph"]         = L"Type or paste NFC text...";
    m["gui.nfd.test.nfd_ph"]         = L"Type or paste NFD text...";
    m["gui.nfd.test.sample_ko"]      = L"Korean";
    m["gui.nfd.test.sample_ja"]      = L"Japanese";
    m["gui.nfd.test.sample_eu"]      = L"Viet / EU";
    m["gui.nfd.test.sample_mix"]     = L"Mixed";
    m["gui.nfd.test.meta_nfc"]       = L"UTF-16: %zu units";
    m["gui.nfd.test.meta_nfd"]       = L"UTF-16: %zu units · %zu NFD";
    m["menu.nfd_clip_normalize"]     = L"Convert Clipboard NFD → NFC (%zu char(s) · \"%s\")";
    m["balloon.nfd_clip.title"]      = L"NFD Text Detected in Clipboard";
    m["balloon.nfd_clip.msg"]        = L"Detected %zu decomposed NFD sequence(s) (\"%s\"). Click this notification or use the tray menu to convert to NFC.";
    m["balloon.nfd_clip_auto.title"] = L"Clipboard NFD → NFC Auto-Converted";
    m["balloon.nfd_clip_auto.msg"]   = L"Automatically converted %zu NFD sequence(s) to standard NFC (\"%s\").";
    m["balloon.nfd_clip_done.title"] = L"Clipboard Converted to NFC";
    m["balloon.nfd_clip_done.msg"]   = L"Converted %zu NFD sequence(s) to standard NFC on the clipboard (\"%s\").";

    // System Settings Tab (Shortcut Arrow & UAC Admin Shield Overlays per Major Icon Size)
    m["gui.nav.system"]                  = L"System Design Settings";
    m["gui.sys.banner.title"]            = L"Windows Shell Icon Overlay Settings";
    m["gui.sys.banner.desc"]             = L"Hide the shortcut arrow and UAC admin shield overlays or replace them per major icon size with sleek minimal designs that preserve app icon artwork.";
    m["gui.sys.shortcut.title"]          = L"Shortcut Arrow Overlay (Bottom-Left · Shell Icons\\29)";
    m["gui.sys.shortcut.desc"]           = L"Hide or replace the large bottom-left arrow box on .lnk shortcuts independently for each major Windows icon size.";
    m["gui.sys.shield.title"]            = L"UAC Admin Shield Overlay (Bottom-Right · Shell Icons\\77)";
    m["gui.sys.shield.desc"]             = L"Hide or replace the oversized bottom-right UAC shield on elevated apps and shortcuts independently for each major icon size.";
    m["gui.sys.quick_all"]               = L"Apply to all sizes:";
    m["gui.sys.preview.title"]           = L"Live Per-Size Preview (Exact 1:1 Match With Generated Multi-Res .ico)";
    m["gui.sys.size.16"]                 = L"Small (16–24 px)";
    m["gui.sys.size.32"]                 = L"Medium (32–40 px)";
    m["gui.sys.size.48"]                 = L"Large (48–64 px)";
    m["gui.sys.size.96"]                 = L"Extra Large (96–256 px)";
    m["gui.sys.size.16_short"]           = L"16 px";
    m["gui.sys.size.32_short"]           = L"32 px";
    m["gui.sys.size.48_short"]           = L"48 px";
    m["gui.sys.size.96_short"]           = L"96 px+";
    m["gui.sys.style.default"]           = L"Windows Default";
    m["gui.sys.style.hidden"]            = L"Hidden (None)";
    m["gui.sys.style.shortcut.minimal"]  = L"Minimal Corner Arrow";
    m["gui.sys.style.shortcut.badge"]    = L"Minimal Frosted Badge";
    m["gui.sys.style.shortcut.dot"]      = L"Ultra-Minimal Corner Dot";
    m["gui.sys.style.shield.minimal"]    = L"Mini Monochrome Shield";
    m["gui.sys.style.shield.badge"]      = L"Mini Fluent Color Shield";
    m["gui.sys.style.shield.dot"]        = L"Ultra-Minimal Elevation Dot";
    m["gui.sys.style.custom"]            = L"Custom .ico File";
    m["gui.sys.custom_ico.lbl"]          = L"Custom .ico Path:";
    m["gui.sys.custom_ico.placeholder"]  = L"e.g. C:\\Icons\\my_overlay.ico (falls back to Windows Default if empty)";
    m["gui.sys.custom_ico.browse"]       = L"Browse...";
    m["gui.sys.footnote"]                = L"※ Click [Apply & Restart Explorer] to apply in ~2 seconds without rebooting. Without restarting Explorer, changes appear after sign-out/in or reboot. Setting all sizes to 'Windows Default' cleanly restores original registry state.";
    m["gui.sys.btn.save_apply"]          = L"Save & Apply";
    m["gui.sys.btn.apply_restart_exp"]   = L"Apply & Restart Explorer (Instant)";
    m["gui.sys.btn.reset_default"]       = L"Restore Windows Default";
    m["gui.sys.status.clean"]            = L"Matches saved settings.";
    m["gui.sys.status.dirty"]            = L"Unsaved changes — click Apply below to save.";
    m["gui.sys.status.applied"]          = L"✓ Applied — restart Explorer or sign out/in to refresh desktop & folder icons.";
    m["gui.sys.status.applied_restarted"]= L"✓ Applied & refreshed Explorer icon cache (active immediately without reboot)";
    m["gui.sys.status.reset"]            = L"✓ Restored stock Windows shell icon overlays.";
    m["gui.sys.status.need_admin"]       = L"⚠ Administrator privileges are required to update HKLM Shell Icons.";
    m["gui.sys.status.failed"]           = L"✗ Failed to generate or apply overlay .ico files.";
    m["gui.sys.status.restarting"]       = L"Purging icon cache and restarting Explorer cleanly...";
    m["balloon.sysicons_saved.title"]    = L"saeot — System Icons";
    m["balloon.sysicons_saved.msg"]      = L"Applied Shortcut Arrow & UAC Shield overlay settings.";
    m["balloon.sysicons_saved.msg_restarted"] = L"Purged icon cache and restarted Explorer — changes are now active.";

    // Rendering & Compatibility Sub-Tabs (Exclusion List)
    m["gui.rend.tab.rendering"]          = L"Rendering";
    m["gui.rend.tab.compat"]             = L"Compatibility";
    m["gui.compat.title"]                = L"Rendering Exclusion List";
    m["gui.compat.desc"]                 = L"Programs enabled in this list skip saeot font rendering. Turn off the left toggle to keep an entry in the list while temporarily re-enabling rendering.";
    m["gui.compat.add_placeholder"]      = L"Enter executable name or path (e.g. app.exe)";
    m["gui.compat.comment_placeholder"]  = L"Optional note (e.g. UI layout issue, internal app)";
    m["gui.compat.btn.browse"]           = L"Browse...";
    m["gui.compat.btn.add"]              = L"Add";
    m["gui.compat.btn.remove"]           = L"Remove";
    m["gui.compat.search_placeholder"]   = L"Search exclusion list (e.g. .exe name, note, category)...";
    m["gui.compat.summary_fmt"]          = L"User: %zu (%zu active) · Built-in: %zu";
    m["gui.compat.sec.user"]             = L"User Rendering Exclusions";
    m["gui.compat.user_empty"]           = L"No user exclusions yet. Enter an executable name (.exe) above or browse to add one.";
    m["gui.compat.sec.builtin"]          = L"Built-In Compatibility Exclusions";
    m["gui.compat.builtin_badge"]        = L"Default · Read-Only";
    m["gui.compat.builtin_note"]         = L"Automatically excluded from saeot rendering to protect OS stability, security software, and anti-cheat compatibility.";
    m["gui.compat.no_match"]             = L"No excluded programs match your search.";
    m["gui.compat.toggle_tip"]           = L"Enable or disable exclusion while keeping this entry in the list.";
    m["gui.compat.state.active"]         = L"Excluded";
    m["gui.compat.state.inactive"]       = L"Inactive";
    m["gui.compat.locked_label"]         = L"Read-Only";
    m["gui.compat.locked_tip"]           = L"Built-in compatibility exclusion; always active and cannot be edited.";
    m["gui.compat.cat.system"]           = L"OS Core";
    m["gui.compat.cat.security"]         = L"Security · Anti-Cheat";
    m["gui.compat.cat.gpu"]              = L"GPU Daemon";
    m["gui.compat.cat.cli"]              = L"CLI · Background";
    m["gui.compat.cat.saeot"]            = L"saeot Internal";
    m["gui.compat.msg.invalid"]          = L"Enter a valid executable name (e.g. app.exe).";
    m["gui.compat.msg.already_builtin"]  = L"'%s' is already in the built-in compatibility exclusion list.";
    m["gui.compat.msg.duplicate"]        = L"'%s' is already active in your exclusion list.";
    m["gui.compat.msg.added"]            = L"Added '%s' to the rendering exclusion list and applied.";
    m["gui.compat.msg.removed"]          = L"Removed '%s' from the rendering exclusion list.";
    m["gui.compat.msg.enabled"]          = L"Enabled rendering exclusion for '%s'.";
    m["gui.compat.msg.disabled"]         = L"Disabled rendering exclusion for '%s' (kept in list).";
    m["gui.compat.msg.comment_updated"]  = L"Updated note for '%s'.";

    // macOS Keyboard Input Top Tabs & Compatibility Exclusion List
    m["gui.macinput.top.main"]                     = L"macOS Keyboard Input";
    m["gui.macinput.top.compat"]                   = L"Compatibility";
    m["gui.macinput.compat.title"]                 = L"macOS Input Exclusion List";
    m["gui.macinput.compat.desc"]                  = L"When an enabled program is focused, saeot skips macOS Option shortcuts or subword navigation and passes through the original keystrokes. Turn off the left toggle to keep an entry in the list while temporarily re-enabling input support.";
    m["gui.macinput.compat.comment_placeholder"]   = L"Optional note (e.g. shortcut conflict, remote desktop)";
    m["gui.macinput.compat.target_lbl"]            = L"Apply To";
    m["gui.macinput.compat.target.both"]           = L"Both (Shortcuts + Subword)";
    m["gui.macinput.compat.target.chars"]          = L"macOS Option Shortcuts Only";
    m["gui.macinput.compat.target.subword"]        = L"macOS Subword Navigation Only";
    m["gui.macinput.compat.summary_fmt"]           = L"Shortcuts: %zu (%zu active) · Subword: %zu (%zu active) · Built-in: %zu";
    m["gui.macinput.compat.sec.chars"]             = L"macOS Option Shortcuts Exclusions";
    m["gui.macinput.compat.chars_empty"]           = L"No shortcut exclusions yet. Enter an executable name (.exe) above or browse to add one.";
    m["gui.macinput.compat.sec.subword"]           = L"macOS Subword Navigation Exclusions";
    m["gui.macinput.compat.subword_empty"]         = L"No subword navigation exclusions yet. Enter an executable name (.exe) above or browse to add one.";
    m["gui.macinput.compat.builtin_note"]          = L"Automatically bypassed by the macOS input hook to prevent anti-cheat false positives and preserve game input compatibility.";
    m["gui.macinput.compat.cat.active_ac"]         = L"Anti-Cheat · Instant Unhook";
    m["gui.macinput.compat.cat.idle_ac"]           = L"Anti-Cheat Background Service";
    m["gui.macinput.compat.cat.game_auto"]         = L"Game Auto-Detect";
    m["gui.macinput.compat.msg.added"]             = L"Added '%s' to the macOS input exclusion list and applied.";
    m["gui.macinput.compat.msg.removed"]           = L"Removed '%s' from the macOS input exclusion list.";
    m["gui.macinput.compat.msg.enabled"]           = L"Enabled macOS input exclusion for '%s'.";
    m["gui.macinput.compat.msg.disabled"]          = L"Disabled macOS input exclusion for '%s' (kept in list).";
    m["gui.macinput.compat.msg.duplicate"]         = L"'%s' is already active in the selected exclusion list.";
    m["gui.macinput.compat.msg.already_builtin"]   = L"'%s' is already covered by built-in compatibility exclusions (anti-cheat / game protection).";
    m["gui.macinput.compat.msg.comment_updated"]   = L"Updated note for '%s'.";

    // Install / Update Completion Restart Recommendation Dialog
    m["gui.rst.setup_title_install"] = L"saeot Installation Complete";
    m["gui.rst.setup_title_upgrade"] = L"saeot Update Complete";
    m["gui.rst.setup_hdr_install"]   = L"v%s has been installed — System restart recommended";
    m["gui.rst.setup_hdr_upgrade"]   = L"Updated to v%s — System restart recommended";
    m["gui.rst.setup_hooked_hdr"]    = L"Running processes still holding the previous version (%zu):";
    m["gui.rst.recommend_title"]     = L"System Restart Recommended";
    m["gui.rst.recommend_msg"]       = L"Restarting Windows is recommended so all running apps, system UI, shell icon overlays, and font caches load the updated saeot cleanly.";
    m["gui.rst.explorer_hint"]       = L"If you cannot reboot now, choose 'Restart Explorer' to refresh the taskbar and desktop immediately, or 'Later' to restart when convenient.";
    m["gui.rst.btn_restart_sys"]     = L"Restart System";
    m["gui.rst.btn_restart_exp"]     = L"Restart Explorer";
    m["gui.rst.btn_later"]           = L"Later";
    m["gui.rst.err_restart_sys"]     = L"Could not initiate a system restart. Please restart from the Start menu.";
    m["gui.rst.msg_restarting_exp"]  = L"Restarting Windows Explorer safely...";
    m["gui.rst.msg_restarted_exp"]   = L"Windows Explorer was restarted and the shell/icon cache refreshed.";
    m["gui.rst.err_restart_exp"]     = L"Failed to restart Explorer. Please restart Windows when convenient.";

    // Diagnostics Connected Sub-Tabs (Logs | Performance Monitor)
    m["gui.diag.tab.logs"]                 = L"Logs";
    m["gui.diag.tab.perf"]                 = L"Performance";
    m["gui.perf.banner.title"]             = L"saeot Live Resource & Performance Monitor";
    m["gui.perf.banner.sub"]               = L"Measures strictly saeot-scoped resources (core service/tray processes + in-process hook rendering logic), never whole-PC totals.";
    m["gui.perf.state.live"]               = L"Live · 1s";
    m["gui.perf.state.paused"]             = L"Paused";
    m["gui.perf.btn.pause"]                = L"Pause";
    m["gui.perf.btn.resume"]               = L"Resume";
    m["gui.perf.btn.refresh"]              = L"Refresh Now";
    m["gui.perf.specs.title"]              = L"System Specifications & saeot Engine Profile";
    m["gui.perf.specs.cpu"]                = L"Processor (CPU)";
    m["gui.perf.specs.gpu"]                = L"Graphics (GPU)";
    m["gui.perf.specs.ram"]                = L"System Memory (RAM)";
    m["gui.perf.specs.ram_avail"]          = L"avail";
    m["gui.perf.specs.os"]                 = L"Operating System";
    m["gui.perf.specs.disp"]               = L"Display Topology";
    m["gui.perf.specs.disp_count"]         = L"%zu connected";
    m["gui.perf.specs.disp_primary"]       = L", Primary";
    m["gui.perf.specs.saeot"]              = L"saeot Engine";
    m["gui.perf.specs.cache_cap"]          = L"Glyph cache cap %zu / proc";
    m["gui.perf.chart.mem_title"]          = L"saeot Memory Share & Change Rate";
    m["gui.perf.chart.mem_leg_share"]      = L"saeot Memory Share (%)";
    m["gui.perf.chart.mem_leg_delta"]      = L"Memory Delta Rate (Δ KB/s)";
    m["gui.perf.chart.io_title"]           = L"saeot I/O Throughput & Change Rate";
    m["gui.perf.chart.io_leg_rate"]        = L"saeot I/O Throughput (KB/s)";
    m["gui.perf.chart.io_leg_delta"]       = L"I/O Delta Rate (Δ KB/s)";
    m["gui.perf.chart.cpugpu_title"]       = L"saeot CPU & GPU Utilization";
    m["gui.perf.chart.cpu_leg"]            = L"saeot CPU Usage (%)";
    m["gui.perf.chart.gpu_leg"]            = L"saeot GPU Usage (%)";
    m["gui.perf.chart.window_60s"]         = L"Last 60s";
    m["gui.perf.mem_sub"]                  = L"Core processes %.1f MB · Hook glyph caches %.1f MB";
    m["gui.perf.io_sub"]                   = L"Core R/W %.1f KB/s · Hook font/mirror I/O %.1f KB/s";
    m["gui.perf.cpugpu_sub"]               = L"CPU (Core %.2f%% + Hook %.2f%%) · GPU (Core %.2f%% + Hook Pipeline %.2f%% · VRAM %.1f MB) · Cache Hit %.1f%% · Render %.0f/s";
    m["gui.perf.procs.title"]              = L"saeot processes";
    m["gui.perf.procs.sub"]                = L"Live CPU, GPU, memory, and I/O usage for currently running saeot processes.";
    m["gui.perf.procs.summary"]            = L"%zu running";
    m["gui.perf.procs.summary_short"]      = L"%zu core · %zu hooked";
    m["gui.perf.procs.search_placeholder"] = L"Filter by process name, PID, role, or window title...";
    m["gui.perf.procs.col_proc"]           = L"Process";
    m["gui.perf.procs.col_pid"]            = L"PID";
    m["gui.perf.procs.col_arch"]           = L"Arch";
    m["gui.perf.procs.col_mode"]           = L"Role";
    m["gui.perf.procs.col_cpu"]            = L"saeot CPU";
    m["gui.perf.procs.col_gpu"]            = L"saeot GPU";
    m["gui.perf.procs.col_mem"]            = L"saeot Mem";
    m["gui.perf.procs.col_io"]             = L"saeot I/O";
    m["gui.perf.procs.col_title"]          = L"Window Title";
    m["gui.perf.procs.empty"]              = L"No saeot-related processes detected yet.";
    m["gui.perf.procs.no_match"]           = L"No processes match your filter.";
    m["gui.perf.procs.tip_host_ram"]       = L"Host process total Working Set";
    m["gui.perf.procs.tip_hit_rate"]       = L"Glyph cache hit rate";
    m["gui.perf.role.svc"]                 = L"Background Service";
    m["gui.perf.role.tray"]                = L"Tray · Settings UI";
    m["gui.perf.role.helper32"]            = L"32-bit WoW64 Helper";
    m["gui.perf.role.cli"]                 = L"CLI Tool";
    m["gui.perf.role.setup"]               = L"Setup · Updater";
    m["gui.perf.mode.core"]                = L"saeot Core";
    m["gui.perf.mode.full"]                = L"Full Hook";
    m["gui.perf.mode.shell_xaml"]          = L"Shell XAML Safe";
    m["gui.perf.mode.safe_font"]           = L"Safe Font-Only";
    m["gui.perf.mode.office_c2r"]          = L"Office C2R";
    m["gui.perf.mode.console"]             = L"Console Compat";
    m["gui.perf.mode.ext_ft"]              = L"External FreeType";
    m["gui.perf.mode.self_tray"]           = L"Settings UI";
    m["gui.perf.mode.hooked"]              = L"Hooked";

    // Error Notification Dedup, Silent Mode, Red Tray Alert Badge & Diag Quick-Exclude
    m["tray.tip.error_suffix"]             = L"⚠ %zu error(s)";
    m["menu.diag_errors"]                  = L"⚠ View Error Log (%zu)...";
    m["gui.chk.error_notifications"]       = L"Show Windows system notifications on errors";
    m["gui.footnote.error_notifications"]  = L"※ Duplicate errors of the same type notify at most once per process kind. When turned off, Windows notifications are silenced and only the red '!' badge on the tray icon alerts you.";
    m["gui.diag.col_action"]               = L"Quick Action";
    m["gui.diag.btn_quick_exclude"]        = L"Add to Exclusions";
    m["gui.diag.btn_excluded_done"]        = L"Excluded";
    m["gui.diag.action_taken"]             = L"Action taken";
    m["gui.diag.tip_quick_exclude"]        = L"Add '%s' to both the saeot Rendering exclusion list and the macOS Shortcut exclusion list.";
    m["gui.diag.tip_excluded_done"]        = L"'%s' is already excluded in both the saeot Rendering and macOS Shortcut exclusion lists.";
    m["gui.diag.exclude_comment_fmt"]      = L"Added from error log (%s)";
    m["gui.diag.exclude_comment_default"]  = L"Added from error log";
    m["gui.diag.msg_excluded_both"]        = L"Added '%s' to both saeot Rendering and macOS Shortcut exclusion lists and applied immediately.";
    m["gui.diag.msg_already_excluded"]     = L"'%s' is already in both saeot Rendering and macOS Shortcut exclusion lists.";
    m["gui.diag.msg_exclude_failed"]       = L"Failed to save exclusion lists. Please try again.";

    // Snake Mini-Game (1000 Continuous Stages, Dynamic 4:3 Grid, Single Life, Subpixel -> Saeot Graphics & Top-10 High Scores)
    m["gui.nav.snake"]                     = L"Snake";
    m["gui.snake.highscores.title"]        = L"Snake High Scores";
    m["gui.snake.btn.challenge"]           = L"Challenge";
    m["gui.snake.col.score"]               = L"Score";
    m["gui.snake.col.stage"]               = L"Stage Reached";
    m["gui.snake.col.date"]                = L"Date";
    m["gui.snake.highscores.empty"]        = L"No records yet. Click [Challenge] to take on the 1,000-stage Snake challenge.";
    m["gui.snake.page.title"]              = L"Snake";
    m["gui.snake.page.desc"]               = L"Challenge 1,000 non-stop escalating stages with a single life. Grid density expands and speed ramps steeply as Subpixel ClearType graphics evolve into smooth Saeot macOS rendering.";
    m["gui.snake.hud.stage"]               = L"Stage %d / %d";
    m["gui.snake.hud.score"]               = L"Score %d";
    m["gui.snake.hud.food"]                = L"Goal %d / %d";
    m["gui.snake.hud.grid"]                = L"Grid %d×%d";
    m["gui.snake.hud.lives"]               = L"Life %d";
    m["gui.snake.hud.style"]               = L"Subpixel → Saeot %d%%";
    m["gui.snake.banner.grid_up"]          = L"Grid Expanded %d×%d";
    m["gui.snake.btn.start"]               = L"Start";
    m["gui.snake.btn.pause"]               = L"Pause";
    m["gui.snake.btn.resume"]              = L"Resume";
    m["gui.snake.btn.restart"]             = L"Restart";
    m["gui.snake.btn.quit"]                = L"End Game";
    m["gui.snake.overlay.ready_title"]     = L"Ready to Challenge";
    m["gui.snake.overlay.ready_sub"]       = L"Press Arrow keys (↑↓←→) or WASD to start · Space / P to pause · Strictly 1 life.";
    m["gui.snake.overlay.paused_title"]    = L"Paused";
    m["gui.snake.overlay.paused_sub"]      = L"Press Space or click [Resume] to continue playing.";
    m["gui.snake.overlay.clear_title"]     = L"Stage %d Clear!";
    m["gui.snake.overlay.clear_sub"]       = L"Advancing to the next stage...";
    m["gui.snake.overlay.gameover_title"]  = L"Game Over";
    m["gui.snake.overlay.gameover_sub"]    = L"Final Score %d · Stage Reached %d / 1000";
    m["gui.snake.overlay.victory_title"]   = L"All 1,000 Stages Cleared!";
    m["gui.snake.overlay.victory_sub"]     = L"Final Score %d · Saeot Rendering Mastered!";
    m["gui.snake.overlay.new_record"]      = L"★ Recorded in Snake Top 10 High Scores!";
    m["gui.snake.controls_hint"]           = L"Controls: ↑ ↓ ← → or W A S D · Pause: Space / P · Fixed 4:3 aspect ratio (dynamic 20×15 → 48×36 grid) for fair play.";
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

    const bool isNewLang = (g_languages.find(code) == g_languages.end());
    auto& entry = g_languages[code];
    entry.desc.code = code;
    if (entry.desc.displayName.empty() || !displayName.empty()) {
        entry.desc.displayName = displayName;
    }
    if (isNewLang) {
        entry.desc.external = true;
    }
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
        const WORD sub = SUBLANGID(lid);
        if ((sub == SUBLANG_CHINESE_TRADITIONAL || sub == SUBLANG_CHINESE_HONGKONG || sub == SUBLANG_CHINESE_MACAU) &&
            g_languages.count(L"zh-tw")) {
            return L"zh-tw";
        }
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

    LoadedLanguage ja;
    ja.desc = { L"ja", L"日本語 (Japanese)", false };
    PopulateBuiltInJapanese(ja.strings);
    g_languages[L"ja"] = std::move(ja);

    LoadedLanguage zh;
    zh.desc = { L"zh-cn", L"简体中文 (Chinese)", false };
    PopulateBuiltInChinese(zh.strings);
    g_languages[L"zh-cn"] = std::move(zh);

    LoadedLanguage zhTw;
    zhTw.desc = { L"zh-tw", L"繁體中文 (台灣)", false };
    PopulateBuiltInChineseTraditional(zhTw.strings);
    g_languages[L"zh-tw"] = std::move(zhTw);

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
    // Fallback to prefix match (e.g. "ko-kr" -> "ko", "en-us" -> "en", "ja-jp" -> "ja")
    size_t dash = low.find(L'-');
    if (dash != std::wstring::npos) {
        std::wstring base = low.substr(0, dash);
        if (g_languages.count(base)) {
            g_langPref = base;
            g_activeCode = base;
            return g_activeCode;
        }
    }
    // Map Traditional Chinese regional/script tags ("zh-hk", "zh-mo", "zh-hant", "zh-hant-tw", ...) to built-in "zh-tw"
    if ((low == L"zh-tw" || low == L"zh-hk" || low == L"zh-mo" || low.rfind(L"zh-hant", 0) == 0) &&
        g_languages.count(L"zh-tw")) {
        g_langPref = L"zh-tw";
        g_activeCode = L"zh-tw";
        return g_activeCode;
    }
    // Map Simplified / generic Chinese tags ("zh", "zh-hans", "zh-sg", ...) to built-in "zh-cn"
    if ((low == L"zh" || low.rfind(L"zh-", 0) == 0) && g_languages.count(L"zh-cn")) {
        g_langPref = L"zh-cn";
        g_activeCode = L"zh-cn";
        return g_activeCode;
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
    // Always list built-in ko, en, ja, zh-cn, zh-tw first, then any additional external languages alphabetically
    if (g_languages.count(L"ko"))    list.push_back(g_languages[L"ko"].desc);
    if (g_languages.count(L"en"))    list.push_back(g_languages[L"en"].desc);
    if (g_languages.count(L"ja"))    list.push_back(g_languages[L"ja"].desc);
    if (g_languages.count(L"zh-cn")) list.push_back(g_languages[L"zh-cn"].desc);
    if (g_languages.count(L"zh-tw")) list.push_back(g_languages[L"zh-tw"].desc);
    std::vector<LanguageDescriptor> extras;
    for (const auto& kv : g_languages) {
        if (kv.first != L"ko" && kv.first != L"en" && kv.first != L"ja" && kv.first != L"zh-cn" && kv.first != L"zh-tw") {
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
