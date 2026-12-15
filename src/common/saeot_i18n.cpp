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
    m["app.title.active"]       = L"새옷 (saeot) [활성 · %s]";
    m["app.title.inactive"]     = L"새옷 (saeot) [비활성 · Windows 기본]";
    m["app.title.stopped"]      = L"새옷 (saeot) [엔진 미실행]";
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

    m["app.toast.brand"]        = L"새옷 (saeot)";
    m["balloon.active.title"]   = L"활성화됨";
    m["balloon.active.admin"]   = L"관리자 권한으로 모든 Windows 11 UI에 macOS 폰트가 적용됩니다.";
    m["balloon.active.user"]    = L"일반 권한으로 실행 중입니다. 전체 UI(WinUI/관리자 앱) 적용은 관리자 권한 실행을 권장합니다.";
    m["balloon.svc_fail.title"] = L"백그라운드 엔진을 시작할 수 없음";
    m["balloon.svc_fail.msg"]   = L"saeot_svc.exe 실행을 확인하지 못했습니다. 설치 폴더와 권한 상태를 확인해 주세요.";
    m["balloon.off.title"]      = L"일시 중지됨 (Windows 기본)";
    m["balloon.off.msg"]        = L"Windows 기본 폰트로 전환되었습니다. 트레이에서 언제든 다시 켤 수 있습니다.";
    m["balloon.kill.title"]     = L"긴급 복구 완료";
    m["balloon.kill.msg"]       = L"즉시 Windows 기본 폰트로 복귀했습니다. 트레이에서 언제든 다시 켤 수 있습니다.";
    m["balloon.stop_all.title"] = L"완전 종료됨";
    m["balloon.stop_all.msg"]   = L"엔진과 트레이를 모두 종료하고 Windows 기본 폰트로 복원했습니다. 다시 사용하려면 새옷을 실행해 주세요.";
    m["balloon.exit_tray.title"]= L"트레이 아이콘 닫힘";
    m["balloon.exit_tray.msg"]  = L"트레이만 닫았습니다. 백그라운드 폰트 엔진은 계속 실행 중이며, 새옷을 다시 실행해 설정할 수 있습니다.";
    m["balloon.reset.title"]    = L"기본값으로 초기화 완료";
    m["balloon.reset.msg"]      = L"모든 폰트·픽셀 렌더링 설정이 기본값(macOS Classic Grayscale)으로 복원되었습니다.";
    m["balloon.saved.title"]    = L"설정 저장 및 적용 완료";
    m["balloon.saved.msg"]      = L"현재 폰트 설정이 저장되어 다시 실행해도 그대로 유지됩니다.";
    m["balloon.ebdt_refreshed.title"] = L"EBDT 미러 캐시 갱신 완료";
    m["balloon.ebdt_refreshed.msg"]   = L"설치된 시스템 EBDT 폰트 미러 %zu/%zu개가 최신 상태로 갱신·검증되었습니다.";
    m["balloon.diag.title"]           = L"호환성 문제 감지됨";
    m["balloon.diag.msg"]             = L"'%s'에서 렌더링/훅 실패(%s)가 기록되었습니다. 트레이 메뉴 또는 설정 창의 [진단 로그]에서 확인하세요.";

    // Tray Menu (kept intentionally compact so popup menu stays narrow and sleek)
    m["menu.status.active"]     = L"● 활성: %s";
    m["menu.status.inactive"]   = L"○ 일시 중지 (Windows 기본)";
    m["menu.status.stopped"]    = L"⚠ 엔진 미실행";
    m["menu.toggle.off"]        = L"새옷 일시 중지";
    m["menu.toggle.on"]         = L"새옷 켜기 (macOS)";
    m["menu.open_settings"]     = L"설정 및 미리보기...";
    m["menu.update"]            = L"업데이트 확인...";
    m["menu.update_avail"]      = L"업데이트 (v%s)...";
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
    m["gui.banner.stopped"]     = L"백그라운드 엔진 미실행 — 아래 버튼을 눌러 시작하세요";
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
    m["gui.lbl.update_channel"] = L"업데이트 채널:";
    m["gui.chk.color_emoji"]    = L"컬러 이모지 적용";
    m["gui.chk.titlebar_emoji"] = L"레거시 타이틀바 컬러 이모지";
    m["gui.chk.ignore_ebdt"]    = L"EBDT 내장 비트맵 무시 (윤곽선)";
    m["gui.chk.apply_to_tray"]  = L"새옷 설정·트레이 UI에도 적용";
    m["gui.chk.trace_log"]      = L"렌더링 · 주입 시도 전체 추적 로그 기록 (saeot_diag.jsonl — 기본 꺼짐 · 오류 전용 로그는 항상 기록)";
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
    m["gui.diag.ind_ok"]           = L"실험적 버전 · 감지된 렌더링 실패 없음 — 사용 시 사용자 약관에 암묵적 동의";
    m["gui.diag.ind_alert"]        = L"호환성 문제 감지됨 (%zu건) · 최근: %s [%s] — 오른쪽에서 로그 확인";
    m["gui.diag.btn_log"]          = L"진단 로그...";
    m["gui.diag.btn_terms"]        = L"사용자 약관...";
    m["gui.upd.btn_check"]         = L"업데이트 확인...";
    m["gui.upd.btn_avail"]         = L"업데이트 (v%s)";
    m["gui.upd.ind_avail"]         = L"★ [%s 채널] 새 업데이트 사용 가능: %s (%s) — 현재 v%s";
    m["gui.upd.ind_uptodate"]      = L"[%s 채널] 최신 버전 사용 중 (현재 v%s · 최신 %s)";
    m["gui.upd.ind_none"]          = L"[%s 채널] 상위 배포 버전 없음 (현재 v%s)";
    m["gui.upd.ind_checking"]      = L"[%s 채널] 업데이트 확인 중... (현재 v%s)";
    m["gui.upd.ind_err"]           = L"[%s 채널] 업데이트 확인 실패 — 오른쪽 버튼으로 다시 확인";
    m["gui.upd.dlg_title"]         = L"새옷 (saeot) — 업데이트 확인 및 업그레이드";
    m["gui.upd.checking"]          = L"GitHub Releases에서 최신 버전을 확인하는 중...";
    m["gui.upd.uptodate_hdr"]      = L"최신 버전을 사용 중입니다 (%s 채널)";
    m["gui.upd.uptodate_sub"]      = L"현재 설치 버전: v%s  |  최신 릴리스: %s (%s)";
    m["gui.upd.uptodate_none_sub"] = L"현재 설치 버전: v%s  |  선택한 채널에 더 높은 릴리스가 없습니다";
    m["gui.upd.avail_hdr"]         = L"새 버전이 있습니다 (%s 채널): %s";
    m["gui.upd.avail_sub"]         = L"현재 버전: v%s  →  새 버전: %s (%s)  |  패키지: %.2f MB";
    m["gui.upd.err_hdr"]           = L"업데이트 확인에 실패했습니다";
    m["gui.upd.downloading"]       = L"설치 패키지 다운로드 중... (%d%%)";
    m["gui.upd.verifying"]         = L"SHA-256 무결성 검증 및 업그레이드 시작 중...";
    m["gui.upd.launching"]         = L"관리자 설치기를 실행했습니다. 설치 완료 후 새 버전이 자동 시작됩니다.";
    m["gui.upd.btn_upgrade"]       = L"지금 업그레이드";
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
    m["gui.diag.detail_empty"]     = L"현재 기록된 호환성 오류나 렌더링 실패가 없습니다.\r\n\r\n새옷은 문제 발생 시 전체 추적 로그(saeot_diag.jsonl)와 별개로 오류 전용 로그(saeot_errors.jsonl)에 자동 기록하며, 이 창에서 쉬운 설명과 함께 확인할 수 있습니다.";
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
    m["terms.title"]               = L"새옷 (saeot) 실험적 버전 사용자 약관";
    m["terms.body"]                =
        L"[새옷 (saeot) 실험적 버전 사용자 약관]\n\n"
        L"1. 실험적 버전 안내\n"
        L"   새옷(saeot)은 현재 '실험적 버전(Experimental Version)'으로 제공되며, 다양한 Windows 11 환경 및 애플리케이션과의 호환성을 개선하는 과정에 있습니다.\n\n"
        L"2. 호환성 위험 및 프로젝트 목표\n"
        L"   실험적 버전 사용 중 불특정 다수의 프로그램에서 실행 실패, 크래시 또는 비정상적인 폰트 렌더링이 발생할 수 있습니다.\n"
        L"   새옷의 목표는 커널·보안·시스템 보호 등 건드리면 안 되는 필수 제외 프로그램을 제외한 모든 일반 프로그램에서 안정적으로 동작하는 것입니다.\n\n"
        L"3. 로컬 진단 로깅 (문제 해결 목적)\n"
        L"   호환성 문제를 정확히 파악하고 해결할 수 있도록, 프로세스 렌더링 시도는 saeot_diag.jsonl에, 렌더링·훅 실패는 별도의 오류 전용 파일(saeot_errors.jsonl)에 구조화된 형식으로 기록됩니다.\n"
        L"   기록 내용에는 프로세스 이름·경로·아키텍처·오류 코드 등 기술 진단 정보가 포함되며, 외부 서버로 자동 전송되지 않습니다. 사용자는 언제든 로그를 확인하거나 삭제('saeot_cli logs clear')할 수 있습니다.\n\n"
        L"4. 즉시 복구 및 책임 제한\n"
        L"   문제 발생 시 Ctrl+Alt+Shift+F12 단축키, 'saeot_cli stop', 또는 Windows 안전 모드를 통해 즉시 Windows 기본 폰트 렌더링으로 복귀할 수 있습니다.\n"
        L"   본 소프트웨어는 '있는 그대로(AS-IS)' 제공되며, 실험적 버전 사용으로 인한 프로그램 오동작이나 데이터 손실에 대해 개발자는 법적 책임을 지지 않습니다.\n\n"
        L"5. 암묵적 동의\n"
        L"   본 실험적 버전을 설치, 실행 또는 사용하는 경우 위 약관의 모든 내용(실험적 성격, 호환성 위험, 로컬 진단 로깅)에 암묵적으로 동의한 것으로 간주됩니다.\n"
        L"   약관에 동의하지 않는 경우 즉시 사용을 중단하고 제거('saeot_cli uninstall')해 주시기 바랍니다.";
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
    m["cli.banner"]             = L"  새옷 (saeot) v%s [%s] — Windows 11용 macOS 폰트 & 컬러 이모지 컨트롤러";
    m["cli.priv.admin"]         = L"[관리자 권한] — 전체 Windows 11 UI 적용 및 최고 권한 설치 가능";
    m["cli.priv.user"]          = L"[일반 사용자 권한] — 일반 앱 제어 가능 (전체 UI/자동 시작 등록은 관리자 권한 권장)";
    m["cli.priv.line"]          = L"  현재 터미널 권한: %s\n";
    m["cli.usage.cmds"]         =
        L"\n[주요 명령어]\n"
        L"  saeot_cli on                새옷 켜기 (엔진 자동 시작)               [일반 / 전체 UI는 관리자 권장]\n"
        L"  saeot_cli off               Windows 기본 폰트로 즉시 전환 (대기)     [일반 권한]\n"
        L"  saeot_cli status            현재 활성 상태 · 권한 · 진단 상태 확인   [일반 권한]\n"
        L"  saeot_cli style <이름>      스타일: classic-grayscale|sequoia|light|strong|classic\n"
        L"  saeot_cli pixel <모드>      픽셀 모드: grayscale|rgb|bgr|aliased     [일반 권한]\n"
        L"  saeot_cli hinting <모드>    힌팅 정렬: none|light|normal             [일반 권한]\n"
        L"  saeot_cli subpixel <단계>   서브픽셀 위치: 1|2|4|8                   [일반 권한]\n"
        L"  saeot_cli lcdfilter <모드>  LCD 필터: light|default|none             [일반 권한]\n"
        L"  saeot_cli ebdt <옵션>       EBDT 무시: on|off|list|cache|refresh     [일반 권한]\n"
        L"  saeot_cli chromium-boost <m> 크로미움 보강: off|hanja|all            [일반 권한]\n"
        L"  saeot_cli channel <채널>    업데이트 채널: release|beta              [일반 권한]\n"
        L"  saeot_cli diagnose [필터]   실행 중 앱별 서브시스템·엔진·훅 상태 진단 [일반 권한]\n"
        L"  saeot_cli logs [clear]      호환성 진단 로그(JSONL) 확인 및 초기화   [일반 권한]\n"
        L"  saeot_cli update            GitHub Releases 최신 버전 확인           [일반 권한]\n"
        L"  saeot_cli upgrade [-y]      새 버전 다운로드·업그레이드·재시작 목록  [★ 관리자 승격]\n"
        L"  saeot_cli terms             실험적 버전 사용자 약관 전문 보기        [일반 권한]\n"
        L"  saeot_cli lang <코드>       언어 변경: auto|ko|en|(lang/*.lang)      [일반 권한]\n"
        L"  saeot_cli theme <모드>      UI 테마: auto(system)|light|dark         [일반 권한]\n"
        L"  saeot_cli reset             폰트 설정을 기본값으로 되돌리기          [일반 권한]\n"
        L"  saeot_cli gui               설정 및 실시간 미리보기 창 열기          [일반 권한]\n"
        L"  saeot_cli stop              새옷 완전 중지 및 Windows 기본 복구      [일반 / 관리자 앱 중지 시 관리자]\n"
        L"\n[설치 / 제거 (부팅 시 자동 실행)]\n"
        L"  saeot_cli install           부팅 시 자동 실행 등록 + 즉시 시작       [★ 관리자 권한 권장]\n"
        L"  saeot_cli uninstall         자동 실행 해제 + 완전 중지 + 순정 복구   [★ 관리자 권한 권장]\n"
        L"\n[실험적 버전 · 약관 및 긴급 복구 안내]\n"
        L"  • 본 프로그램은 '실험적 버전'이며, 사용 시 호환성 위험 및 로컬 진단 로깅을 포함한\n"
        L"    사용자 약관('saeot_cli terms')에 암묵적으로 동의한 것으로 간주됩니다.\n"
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
    m["cli.msg.terms_hint"]     = L"  [실험적 버전 약관] 사용 시 호환성 위험 및 로컬 진단 로깅에 암묵적으로 동의한 것으로 간주됩니다. ('saeot_cli terms'로 전문 확인)\n";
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
    m["cli.msg.uninstall_done"] = L"[saeot] ✓ 완전 제거 및 Windows 11 기본 폰트 복원 완료.\n";
    m["cli.msg.unknown_cmd"]    = L"[오류] 알 수 없는 명령어 '%s'. 'saeot_cli help'로 사용법을 확인하세요.\n";
}

void PopulateBuiltInEnglish(StringMap& m) {
    m["app.name"]               = L"saeot (새옷)";
    m["app.title"]              = L"saeot — macOS Font Rendering Engine";
    m["app.title.active"]       = L"saeot [Active · %s]";
    m["app.title.inactive"]     = L"saeot [Paused · Windows Native]";
    m["app.title.stopped"]      = L"saeot [Engine Stopped]";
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

    m["app.toast.brand"]        = L"saeot";
    m["balloon.active.title"]   = L"Enabled";
    m["balloon.active.admin"]   = L"macOS font rendering is active across all Windows 11 UI (Admin mode).";
    m["balloon.active.user"]    = L"Running as Standard User. Run install.ps1 as Administrator for WinUI/UWP & elevated apps.";
    m["balloon.svc_fail.title"] = L"Background Engine Could Not Start";
    m["balloon.svc_fail.msg"]   = L"Could not start saeot_svc.exe. Please check the install folder and permissions.";
    m["balloon.off.title"]      = L"Paused (Windows Native)";
    m["balloon.off.msg"]        = L"Switched to Windows native fonts. Re-enable anytime from the tray.";
    m["balloon.kill.title"]     = L"Emergency Recovery Complete";
    m["balloon.kill.msg"]       = L"Restored Windows native fonts immediately. Re-enable anytime from the tray.";
    m["balloon.stop_all.title"] = L"Exited Completely";
    m["balloon.stop_all.msg"]   = L"Stopped the background engine and tray, and restored Windows native fonts. Launch saeot again to re-enable.";
    m["balloon.exit_tray.title"]= L"Tray Icon Closed";
    m["balloon.exit_tray.msg"]  = L"Closed the tray icon only. The background font engine is still running; launch saeot to reopen settings.";
    m["balloon.reset.title"]    = L"Settings Reset to Defaults";
    m["balloon.reset.msg"]      = L"All font & pixel rendering options have been restored to factory defaults (macOS Classic Grayscale).";
    m["balloon.saved.title"]    = L"Settings Saved & Applied";
    m["balloon.saved.msg"]      = L"Your font settings have been saved and will persist across restarts.";
    m["balloon.ebdt_refreshed.title"] = L"EBDT Mirror Cache Refreshed";
    m["balloon.ebdt_refreshed.msg"]   = L"Rebuilt and verified %zu/%zu installed EBDT font mirrors cleanly.";
    m["balloon.diag.title"]           = L"Compatibility Issue Detected";
    m["balloon.diag.msg"]             = L"'%s' recorded a rendering/hook failure (%s). Open [Diag Log] from the tray menu or Settings.";

    // Tray Menu (kept intentionally compact so popup menu stays narrow and sleek)
    m["menu.status.active"]     = L"● Active: %s";
    m["menu.status.inactive"]   = L"○ Paused (Windows Native)";
    m["menu.status.stopped"]    = L"⚠ Engine Stopped";
    m["menu.toggle.off"]        = L"Pause saeot";
    m["menu.toggle.on"]         = L"Enable saeot (macOS)";
    m["menu.open_settings"]     = L"Settings & Preview...";
    m["menu.update"]            = L"Check for Updates...";
    m["menu.update_avail"]      = L"Upgrade (v%s)...";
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
    m["gui.banner.stopped"]     = L"Background Engine Stopped — Click below to start";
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
    m["gui.lbl.update_channel"] = L"Update Channel:";
    m["gui.chk.color_emoji"]    = L"Enable Color Emoji";
    m["gui.chk.titlebar_emoji"] = L"Legacy Titlebar Color Emoji";
    m["gui.chk.ignore_ebdt"]    = L"Ignore EBDT Bitmaps (Outlines)";
    m["gui.chk.apply_to_tray"]  = L"Apply to saeot Settings & Tray UI";
    m["gui.chk.trace_log"]      = L"Record full rendering & injection trace log (saeot_diag.jsonl — off by default; errors always logged)";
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
    m["gui.diag.ind_ok"]           = L"Experimental Version · No rendering failures detected — Use implies acceptance of User Terms";
    m["gui.diag.ind_alert"]        = L"Compatibility issue detected (%zu) · Latest: %s [%s] — Inspect Diag Log";
    m["gui.diag.btn_log"]          = L"Diag Log...";
    m["gui.diag.btn_terms"]        = L"User Terms...";
    m["gui.upd.btn_check"]         = L"Check Updates...";
    m["gui.upd.btn_avail"]         = L"Upgrade (v%s)";
    m["gui.upd.ind_avail"]         = L"★ [%s Channel] Update available: %s (%s) — Installed v%s";
    m["gui.upd.ind_uptodate"]      = L"[%s Channel] Up to date (Installed v%s · Latest %s)";
    m["gui.upd.ind_none"]          = L"[%s Channel] No newer release published yet (Installed v%s)";
    m["gui.upd.ind_checking"]      = L"[%s Channel] Checking for updates... (Installed v%s)";
    m["gui.upd.ind_err"]           = L"[%s Channel] Update check failed — Click right to retry";
    m["gui.upd.dlg_title"]         = L"saeot — Check for Updates & Upgrade";
    m["gui.upd.checking"]          = L"Checking GitHub Releases for a newer version...";
    m["gui.upd.uptodate_hdr"]      = L"You are running the latest version (%s channel)";
    m["gui.upd.uptodate_sub"]      = L"Installed: v%s  |  Latest release: %s (%s)";
    m["gui.upd.uptodate_none_sub"] = L"Installed: v%s  |  No newer release published on this channel yet";
    m["gui.upd.avail_hdr"]         = L"New version available (%s channel): %s";
    m["gui.upd.avail_sub"]         = L"Installed: v%s  →  Latest: %s (%s)  |  Size: %.2f MB";
    m["gui.upd.err_hdr"]           = L"Failed to check for updates";
    m["gui.upd.downloading"]       = L"Downloading installer package... (%d%%)";
    m["gui.upd.verifying"]         = L"Verifying SHA-256 checksum & launching upgrade...";
    m["gui.upd.launching"]         = L"Administrator installer launched. saeot will restart automatically once finished.";
    m["gui.upd.btn_upgrade"]       = L"Upgrade Now";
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
    m["gui.diag.detail_empty"]     = L"No rendering or compatibility failures have been recorded.\r\n\r\nWhenever a problem occurs, saeot writes it to a dedicated error log (saeot_errors.jsonl) in addition to the full trace (saeot_diag.jsonl), and explains error codes here in plain language.";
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
    m["terms.title"]               = L"saeot Experimental Version — User Terms";
    m["terms.body"]                =
        L"[saeot Experimental Version — User Terms]\n\n"
        L"1. Experimental Version Notice\n"
        L"   saeot is currently provided as an Experimental Version while system and application compatibility is actively investigated and improved.\n\n"
        L"2. Compatibility Risks & Project Goal\n"
        L"   During use of this experimental version, various third-party or system applications may fail to launch, crash, or render text incorrectly.\n"
        L"   Our goal is stable operation across all programs except protected/mandatory-excluded system and security processes that must not be touched.\n\n"
        L"3. Local Diagnostic Logging\n"
        L"   To diagnose and resolve compatibility issues, saeot records rendering attempts into saeot_diag.jsonl and failures/errors into a dedicated saeot_errors.jsonl file on your PC.\n"
        L"   Logs include technical metadata such as process name, executable path, architecture, and error codes. Nothing is uploaded automatically; you may inspect or clear logs anytime ('saeot_cli logs clear').\n\n"
        L"4. Instant Recovery & Disclaimer\n"
        L"   Press Ctrl+Alt+Shift+F12, run 'saeot_cli stop', or boot into Windows Safe Mode to restore native Windows font rendering immediately.\n"
        L"   This software is provided 'AS-IS' without warranty; the authors are not liable for application malfunction or data loss arising from experimental use.\n\n"
        L"5. Implicit Agreement\n"
        L"   By installing, running, or using this experimental version, you implicitly agree to these User Terms, including compatibility risks and local diagnostic logging.\n"
        L"   If you do not agree, stop using saeot and uninstall it ('saeot_cli uninstall').";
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
    m["cli.banner"]             = L"  saeot (새옷) v%s [%s] — macOS Font Rendering & Color Emoji Controller for Windows 11";
    m["cli.priv.admin"]         = L"[Administrator] — Full Windows 11 UI coverage & elevated startup install available";
    m["cli.priv.user"]          = L"[Standard User] — Desktop app control ready (Admin recommended for WinUI/UWP & install)";
    m["cli.priv.line"]          = L"  Terminal Privilege: %s\n";
    m["cli.usage.cmds"]         =
        L"\n[Commands]\n"
        L"  saeot_cli on                Enable saeot (auto-starts engine)        [User / Admin recommended]\n"
        L"  saeot_cli off               Pause & switch to Windows native fonts   [Standard User]\n"
        L"  saeot_cli status            Show status, privilege & diag alerts     [Standard User]\n"
        L"  saeot_cli style <name>      Preset: classic-grayscale|sequoia|light|strong|classic\n"
        L"  saeot_cli pixel <mode>      Pixel: grayscale|rgb|bgr|aliased         [Standard User]\n"
        L"  saeot_cli hinting <mode>    Hinting: none|light|normal               [Standard User]\n"
        L"  saeot_cli subpixel <n>      Subpixel positioning: 1|2|4|8            [Standard User]\n"
        L"  saeot_cli lcdfilter <mode>  LCD filter: light|default|none           [Standard User]\n"
        L"  saeot_cli ebdt <opt>        Ignore EBDT: on|off|list|cache|refresh   [Standard User]\n"
        L"  saeot_cli chromium-boost <m> Chromium boost: off|hanja|all           [Standard User]\n"
        L"  saeot_cli channel <ch>      Update channel: release|beta             [Standard User]\n"
        L"  saeot_cli diagnose [filter] Inspect app subsystem, engines & hook    [Standard User]\n"
        L"  saeot_cli logs [clear]      View or clear diagnostic JSONL logs      [Standard User]\n"
        L"  saeot_cli update            Check GitHub Releases for newer version  [Standard User]\n"
        L"  saeot_cli upgrade [-y]      Download, upgrade & list restart procs   [★ Admin UAC]\n"
        L"  saeot_cli terms             Show Experimental Version User Terms     [Standard User]\n"
        L"  saeot_cli lang <code>       Language: auto|ko|en|(lang/*.lang)       [Standard User]\n"
        L"  saeot_cli theme <mode>      UI Theme: auto(system)|light|dark        [Standard User]\n"
        L"  saeot_cli reset             Reset all font settings to defaults      [Standard User]\n"
        L"  saeot_cli gui               Open settings & live preview window      [Standard User]\n"
        L"  saeot_cli stop              Stop saeot completely & restore native   [User / Admin if elevated]\n"
        L"\n[Install / Uninstall (Auto-Start)]\n"
        L"  saeot_cli install           Register startup task & start            [★ Admin Recommended]\n"
        L"  saeot_cli uninstall         Remove startup task & restore native     [★ Admin Recommended]\n"
        L"\n[Experimental Version · User Terms & Recovery]\n"
        L"  • saeot is an Experimental Version. Using it implies acceptance of the User Terms\n"
        L"    ('saeot_cli terms'), including compatibility risks and local diagnostic logging.\n"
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
    m["cli.msg.terms_hint"]     = L"  [Experimental Terms] Using this experimental version implies acceptance of the User Terms, including compatibility risks and local diagnostic logging. (Run 'saeot_cli terms' to read.)\n";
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
