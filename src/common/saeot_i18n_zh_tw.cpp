#include "saeot_shared.h"
#include <string>
#include <unordered_map>

namespace saeot::i18n {

void PopulateBuiltInChineseTraditional(std::unordered_map<std::string, std::wstring>& m) {
    m["app.name"]               = L"saeot (새옷)";
    m["app.title"]              = L"Saeot — macOS 字型渲染引擎";
    m["app.title.active"]       = L"Saeot [已啟用 · %s]";
    m["app.title.inactive"]     = L"Saeot [已暫停 · Windows 預設]";
    m["app.title.stopped"]      = L"Saeot [引擎已停止]";
    m["lang.auto"]              = L"自動 (依系統語言)";
    m["theme.auto"]             = L"依系統設定";
    m["theme.light"]            = L"淺色 (Light)";
    m["theme.dark"]             = L"深色 (Dark)";
    m["theme.short.light"]      = L"淺色";
    m["theme.short.dark"]       = L"深色";

    // Presets
    m["preset.classic_grayscale"] = L"macOS Classic Grayscale (預設 · 建議)";
    m["preset.sequoia"]           = L"macOS Sequoia (均衡)";
    m["preset.light"]             = L"macOS Light (4K/HiDPI · 銳利)";
    m["preset.strong"]            = L"macOS Strong (1080p · 加粗)";
    m["preset.classic"]           = L"macOS Classic (Light LCD)";
    m["preset.custom"]            = L"自訂 (Custom)";

    // Pixel modes
    m["pixel.grayscale"]        = L"灰階平滑 (Grayscale · 建議 · 無色邊)";
    m["pixel.rgb"]              = L"次像素 LCD (RGB)";
    m["pixel.bgr"]              = L"次像素 LCD (BGR)";
    m["pixel.aliased"]          = L"銳利點陣 (Aliased 1 位元)";
    m["pixel.native"]           = L"Windows 原生 (停用渲染)";

    // Hinting
    m["hinting.none"]           = L"無 (macOS 無微調 · 建議)";
    m["hinting.light"]          = L"輕度 (Light · 垂直格線對齊)";
    m["hinting.normal"]         = L"標準 (Normal · 完整像素對齊)";

    // Subpixel positioning
    m["subpixel.1"]             = L"1px (整數像素對齊)";
    m["subpixel.2"]             = L"1/2px (2 階段)";
    m["subpixel.4"]             = L"1/4px (macOS 預設建議)";
    m["subpixel.8"]             = L"1/8px (超精細)";

    // LCD filter
    m["lcdfilter.light"]        = L"輕度 (Light · 建議 · 柔和)";
    m["lcdfilter.default"]      = L"標準 (Default · 均衡 5 階)";
    m["lcdfilter.none"]         = L"無 (None · 原始次像素)";

    // Chromium CIG boost scope
    m["chromium_boost.off"]     = L"關閉 (預設均衡)";
    m["chromium_boost.hanja"]   = L"僅漢字清晰增強";
    m["chromium_boost.all"]     = L"所有字元加粗 (全域伽瑪)";

    // Update channels
    m["channel.release"]        = L"正式版 (Release · 穩定)";
    m["channel.beta"]           = L"測試版 (Beta · 搶先體驗)";
    m["channel.short.release"]  = L"Release";
    m["channel.short.beta"]     = L"Beta";
    m["channel.kind.release"]   = L"正式版";
    m["channel.kind.beta"]      = L"測試版";

    // Tray tips & balloons
    m["tray.tip.active"]        = L"saeot ● 已啟用 (%s) | %s";
    m["tray.tip.inactive"]      = L"saeot ○ 已暫停 — Windows 預設字型";
    m["tray.tip.stopped"]       = L"saeot ⚠ 已停止 — 按右鍵或按兩下以開啟設定";
    m["tray.priv.admin"]        = L"系統管理員";
    m["tray.priv.user"]         = L"標準使用者";
    m["tray.priv.admin_full"]   = L"系統管理員 (完整 UI)";
    m["tray.priv.user_short"]   = L"標準使用者";

    m["app.toast.brand"]        = L"Saeot";
    m["balloon.active.title"]   = L"已啟用";
    m["balloon.active.admin"]   = L"已以系統管理員權限在所有 Windows 11 介面套用 macOS 字型渲染。";
    m["balloon.active.user"]    = L"目前以標準使用者權限執行中。若需涵蓋 WinUI/UWP 與系統管理員應用程式，建議以系統管理員身分執行安裝程式。";
    m["balloon.svc_fail.title"] = L"無法啟動背景引擎";
    m["balloon.svc_fail.msg"]   = L"無法啟動 saeot_svc.exe。請檢查安裝資料夾與權限狀態。";
    m["balloon.off.title"]      = L"已暫停 (Windows 預設)";
    m["balloon.off.msg"]        = L"已切換回 Windows 預設字型。您可以隨時在設定視窗中重新啟用。";
    m["balloon.kill.title"]     = L"緊急復原完成";
    m["balloon.kill.msg"]       = L"已立即還原為 Windows 預設字型。您可以隨時在設定視窗中重新啟用。";
    m["balloon.stop_all.title"] = L"已完全結束";
    m["balloon.stop_all.msg"]   = L"已停止背景引擎並關閉系統匣圖示，同時還原為 Windows 預設字型。如需再次使用，請重新啟動 saeot。";
    m["balloon.exit_tray.title"]= L"系統匣圖示已關閉";
    m["balloon.exit_tray.msg"]  = L"僅關閉系統匣圖示，背景字型引擎仍持續執行中。重新啟動 saeot 即可再次開啟設定。";
    m["balloon.reset.title"]    = L"已重設為預設值";
    m["balloon.reset.msg"]      = L"所有字型與像素渲染設定均已還原為原廠預設值 (macOS Classic Grayscale)。";
    m["balloon.saved.title"]    = L"設定已儲存並套用";
    m["balloon.saved.msg"]      = L"渲染風格設定已儲存並套用。建議重新啟動已執行中的應用程式或系統，讓變更完全生效。";
    m["balloon.fontsub_saved.title"]   = L"字型取代設定已儲存並套用";
    m["balloon.fontsub_saved.msg_on"]  = L"已套用字型取代設定 (通用樣式：%s，規則：%zu 筆)。建議重新啟動執行中的應用程式或系統以完全生效。";
    m["balloon.fontsub_saved.msg_on_v2"] = L"已套用字型取代設定 (Windows UI：%s，通用樣式：%s，字型群組規則：%zu 筆)。建議重新啟動執行中的應用程式或系統以完全生效。";
    m["balloon.fontsub_saved.msg_on_v3"] = L"已套用字型取代設定 (字型群組規則：%s %zu 筆，Windows UI：%s，通用樣式：%s)。建議重新啟動執行中的應用程式或系統以完全生效。";
    m["balloon.fontsub_saved.msg_off"] = L"已停用字型取代設定。建議重新啟動執行中的應用程式或系統，以完全還原為預設字型。";
    m["balloon.fontsub_reboot.title"]  = L"建議重新啟動系統";
    m["balloon.fontsub_reboot.msg"]    = L"已儲存舊版 Windows UI 系統字型設定 (%s)。由於 Windows 僅於開機時載入該區域，建議重新啟動系統以完全生效。";
    m["balloon.fontsub_reboot.msg_restore"] = L"舊版 Windows UI 系統字型設定 (%s) 已還原為預設值。建議重新啟動系統以完全還原為原廠字型。";
    m["balloon.ebdt_refreshed.title"] = L"EBDT 鏡像快取已重新整理";
    m["balloon.ebdt_refreshed.msg"]   = L"已重新建立並驗證 %zu/%zu 個系統安裝的 EBDT 字型鏡像。";
    m["balloon.diag.title"]           = L"偵測到相容性問題";
    m["balloon.diag.msg"]             = L"「%s」記錄了一次渲染/掛鉤失敗 (%s)。請前往設定視窗的 [診斷與記錄] 分頁檢視詳情。";

    // Tray Menu (kept intentionally compact so popup menu stays narrow and sleek)
    m["menu.status.active"]     = L"● 已啟用：%s";
    m["menu.status.inactive"]   = L"○ 已暫停 (Windows 預設)";
    m["menu.status.stopped"]    = L"⚠ 引擎已停止";
    m["menu.toggle.off"]        = L"暫停 saeot";
    m["menu.toggle.on"]         = L"啟用 saeot (macOS)";
    m["menu.open_settings"]     = L"設定";
    m["menu.update"]            = L"檢查更新...";
    m["menu.update_avail"]      = L"升級 (v%s)...";
    m["menu.install_release"]   = L"安裝正式版 (v%s)...";
    m["menu.diag"]              = L"診斷記錄...";
    m["menu.diag_alert"]        = L"▲ 診斷問題 (%zu 筆)...";
    m["menu.terms"]             = L"使用者條款...";
    m["menu.style"]             = L"渲染風格";
    m["menu.pixel"]             = L"像素模式";
    m["menu.reset"]             = L"重設為預設值";
    m["menu.emergency"]         = L"緊急復原 (Ctrl+Alt+Shift+F12)";
    m["menu.stop_all"]          = L"完全結束 saeot";
    m["menu.exit_tray"]         = L"僅關閉系統匣 (保持引擎執行)";

    // GUI Control Panel
    m["gui.banner.active"]      = L"saeot macOS 字型渲染已啟用";
    m["gui.banner.version"]     = L"v%s · Release";
    m["gui.banner.version_beta"]= L"v%s · Beta";
    m["gui.banner.inactive"]    = L"已暫停 — 目前使用 Windows 預設字型";
    m["gui.banner.stopped"]     = L"背景引擎未執行 — 請按一下頂端的 [啟動引擎並啟用 saeot] 以開始使用";
    m["gui.sub.active"]         = L"像素：%s   |   權限：%s   |   已套用應用程式：%ld 個";
    m["gui.sub.inactive"]       = L"引擎待命中 (%s)   |   隨時可於 0.001 秒內即時切換";
    m["gui.sub.stopped"]        = L"建議使用官方安裝程式或以系統管理員身分執行 'saeot_cli install'，以涵蓋完整 Windows 11 介面 (工作列、WinUI、系統管理員應用程式)。";
    m["gui.install.verified"]   = L"安裝來源：✓ 正從正式安裝路徑執行中 (%s)";
    m["gui.install.svc_mismatch"] = L"安裝來源：⚠ 背景引擎正從非安裝路徑執行 (%s) — 正式安裝路徑：%s";
    m["gui.install.mismatch"]   = L"安裝來源：⚠ 正從非安裝路徑執行 (%s) — 正式安裝路徑：%s";
    m["gui.install.portable"]   = L"安裝來源：○ 可攜式 / 未安裝路徑 (%s) — 建議透過官方安裝程式安裝";
    m["gui.preview.title"]      = L"saeot 即時預覽 (淺色 / 深色 + 像素選項)";
    m["gui.lbl.style"]          = L"渲染風格：";
    m["gui.lbl.pixel"]          = L"像素模式：";
    m["gui.lbl.hinting"]        = L"微調 (像素對齊)：";
    m["gui.lbl.subpixel"]       = L"次像素定位：";
    m["gui.lbl.lcdfilter"]      = L"LCD 濾鏡：";
    m["gui.lbl.language"]       = L"語言 (Language)：";
    m["gui.lbl.theme"]          = L"介面主題：";
    m["gui.lbl.chromium_boost"] = L"Chromium 增強：";
    m["gui.lbl.update_channel"] = L"更新頻道";
    m["gui.upd.channel_desc"]   = L"正式版 (Release) 頻道僅安裝最新穩定版本 (包含從測試版切換回最新正式版)；測試版 (Beta) 頻道則會更新至正式版與測試版中的最高版本。";
    m["gui.chk.color_emoji"]    = L"啟用彩色表情符號";
    m["gui.chk.titlebar_emoji"] = L"舊版標題列彩色表情符號";
    m["gui.chk.ignore_ebdt"]    = L"忽略 EBDT 內嵌點陣圖 (改用向量輪廓)";
    m["gui.chk.auto_gdi_scaling"]      = L"清晰化未支援 DPI 的舊版應用程式與安裝程式 (自動套用 GDI 縮放)";
    m["gui.chk.auto_gdi_scaling.desc"] = L"啟動未具備 DPI 感知的舊版 Win32 應用程式與安裝程式 (例如 Inno Setup) 時，自動將其提升為 Windows GDI 縮放模式，以原生解析度清晰渲染字型。若特定舊版應用程式出現版面錯位，可關閉此選項；變更將套用於之後新啟動的應用程式。";
    m["gui.chk.apply_to_tray"]  = L"同時套用於 saeot 設定視窗與系統匣介面";
    m["gui.chk.trace_log"]      = L"記錄完整追蹤記錄";
    m["gui.ebdt.btn_refresh"]   = L"重新整理鏡像";
    m["gui.ebdt.btn_status"]    = L"檢視各字型鏡像...";
    m["gui.ebdt.ind_valid_active"] = L"EBDT 鏡像有效 · 已啟用 (%zu/%zu 已驗證) — 依字型鏡像選用中";
    m["gui.ebdt.ind_valid_hits"]   = L"EBDT 鏡像有效 · 已啟用 (%zu/%zu 已驗證 | Edge/Chrome 鏡像命中 %lld 次)";
    m["gui.ebdt.ind_warn"]         = L"EBDT 鏡像需要檢查 (%zu/%zu 有效) — 請按右側按鈕重新快取全部項目";
    m["gui.ebdt.ind_standby"]      = L"EBDT 鏡像待命中 (%zu/%zu 已快取) — 啟用忽略 EBDT 後將自動選用各字型鏡像";
    m["gui.ebdt.ind_empty"]        = L"未偵測到已安裝的 EBDT 內嵌點陣圖字型 (0 個)";
    m["gui.ebdt.dlg_title"]        = L"saeot — 各字型 EBDT 鏡像狀態";
    m["gui.ebdt.dlg_hdr_active"]   = L"EBDT 鏡像有效 · 已啟用 (正套用各字型向量輪廓鏡像)";
    m["gui.ebdt.dlg_hdr_standby"]  = L"EBDT 鏡像待命中 (已關閉忽略 EBDT — 目前使用原始字型)";
    m["gui.ebdt.dlg_hdr_warn"]     = L"EBDT 鏡像需要檢查 (部分鏡像遺失或異常)";
    m["gui.ebdt.dlg_hdr_empty"]    = L"系統中未偵測到已安裝的 EBDT 內嵌點陣圖字型";
    m["gui.ebdt.detail_fmt"]       = L"原始字型：%s\nEBDT 鏡像：%s";
    m["gui.ebdt.dlg_meta"]         = L"已安裝 EBDT 字型：%zu 個   |   已驗證鏡像：%zu/%zu 個   |   Edge/Chrome 鏡像命中：%lld 次";
    m["gui.ebdt.dlg_subnote"]      = L"絕不修改 C:\\Windows\\Fonts 中的原始字型檔；已移除內嵌點陣圖的鏡像快取會獨立儲存於專用資料夾。";
    m["gui.ebdt.col_status"]       = L"狀態";
    m["gui.ebdt.col_font"]         = L"原始字型";
    m["gui.ebdt.col_faces"]        = L"字面數";
    m["gui.ebdt.col_tables"]       = L"點陣圖表";
    m["gui.ebdt.col_mirror"]       = L"鏡像快取檔案";
    m["gui.ebdt.col_verify"]       = L"驗證狀態";
    m["gui.ebdt.st_active"]        = L"● 已啟用";
    m["gui.ebdt.st_standby"]       = L"○ 待命";
    m["gui.ebdt.st_invalid"]       = L"✗ 錯誤";
    m["gui.ebdt.ver_ok"]           = L"輪廓鏡像正常";
    m["gui.ebdt.ver_fail"]         = L"遺失 / 需重新建立";
    m["gui.ebdt.detail_hdr"]       = L"選取字型的詳細路徑";
    m["gui.ebdt.detail_empty"]     = L"在上方清單選取字型後，即可檢視其原始字型路徑與移除 EBDT 後的鏡像檔案路徑。";
    m["gui.ebdt.btn_open_dir"]     = L"開啟鏡像資料夾";
    m["gui.ebdt.btn_close"]        = L"關閉";
    m["gui.ebdt.row_active"]       = L"● [鏡像有效 · 啟用中]";
    m["gui.ebdt.row_standby"]      = L"○ [鏡像已快取 · 待命]";
    m["gui.ebdt.row_invalid"]      = L"✗ [鏡像遺失 / 異常]";
    m["gui.diag.ind_ok"]           = kAppIsBetaBuild
        ? L"測試版 (Beta) · 未偵測到渲染失敗 — 使用即視為默示同意測試版使用者條款"
        : L"正式版 (Release) · 未偵測到渲染失敗 — 使用即視為默示同意正式版使用者條款";
    m["gui.diag.ind_alert"]        = L"偵測到相容性問題 (%zu 筆) · 最新：%s [%s] — 請按右側檢視診斷記錄";
    m["gui.diag.btn_log"]          = L"診斷記錄...";
    m["gui.diag.btn_terms"]        = L"使用者條款...";
    m["gui.terms.badge_release"]   = L"正式版 (Release) · v%s";
    m["gui.terms.badge_beta"]      = L"測試版 (Beta) · v%s";
    m["gui.terms.sub_release"]     = L"適用於經穩定性驗證後透過正式頻道發布的正式版使用者條款。";
    m["gui.terms.sub_beta"]        = L"適用於搶先測試新功能與相容性改善的預先發行 (develop) 測試版使用者條款。";
    m["gui.terms.btn_copy"]        = L"複製條款";
    m["gui.terms.btn_copied"]      = L"已複製 ✓";
    m["gui.terms.btn_ok"]          = L"確定";
    m["gui.upd.btn_check"]         = L"檢查更新...";
    m["gui.upd.btn_avail"]         = L"升級 (v%s)";
    m["gui.upd.btn_switch_short"]  = L"安裝正式版 (v%s)";
    m["gui.upd.ind_avail"]         = L"★ [%s 頻道] 有新版本可用：%s (%s) · 目前 v%s";
    m["gui.upd.ind_switch"]        = L"★ [%s 頻道] 可切換至正式版 %s (%s) · 目前 v%s";
    m["gui.upd.ind_uptodate"]      = L"[%s 頻道] 已是最新版本 (v%s · 最新 %s)";
    m["gui.upd.ind_none"]          = L"[%s 頻道] 尚無更新版本 (目前 v%s)";
    m["gui.upd.ind_checking"]      = L"[%s 頻道] 正在檢查更新... (目前 v%s)";
    m["gui.upd.ind_err"]           = L"[%s 頻道] 檢查更新失敗 — 重試";
    m["gui.upd.dlg_title"]         = L"saeot — 檢查更新與升級";
    m["gui.upd.checking"]          = L"正在從 GitHub Releases 檢查最新版本...";
    m["gui.upd.uptodate_hdr"]      = L"您目前使用的是最新版本 (%s 頻道)";
    m["gui.upd.uptodate_sub"]      = L"已安裝版本：v%s  |  最新發行版：%s (%s)";
    m["gui.upd.uptodate_none_sub"] = L"已安裝版本：v%s  |  所選頻道尚無更高版本發行";
    m["gui.upd.avail_hdr"]         = L"有新版本可用 (%s 頻道)：%s";
    m["gui.upd.avail_sub"]         = L"目前版本：v%s  →  新版本：%s (%s)  |  套件大小：%.2f MB";
    m["gui.upd.switch_hdr"]        = L"可切換至最新穩定正式版 (%s 頻道)：%s";
    m["gui.upd.switch_sub"]        = L"目前測試版：v%s  →  最新正式版：%s (%s)  |  套件大小：%.2f MB";
    m["gui.upd.err_hdr"]           = L"無法檢查更新";
    m["gui.upd.downloading"]       = L"正在下載安裝套件... (%d%%)";
    m["gui.upd.verifying"]         = L"正在驗證 SHA-256 檢查碼並啟動升級...";
    m["gui.upd.launching"]         = L"已啟動系統管理員安裝程式。安裝完成後將會自動重新啟動新版本。";
    m["gui.upd.already_running"]   = L"目前已有另一項 saeot 安裝或升級作業正在進行，請待其完成後再試。";
    m["gui.upd.cooldown"]          = L"剛剛已檢查過更新，請稍候再試。";
    m["gui.upd.btn_upgrade"]       = L"立即升級";
    m["gui.upd.btn_install_release"] = L"安裝正式版";
    m["gui.upd.btn_recheck"]       = L"重新檢查";
    m["gui.upd.btn_release"]       = L"開啟發行頁面";
    m["gui.upd.btn_close"]         = L"關閉";
    m["gui.rst.dlg_title"]         = L"saeot — 升級完成 · 需重新啟動的處理程序";
    m["gui.rst.hdr_need"]          = L"已升級至 v%s — 有 %zu 個處理程序需要重新啟動";
    m["gui.rst.sub_need"]          = L"下方執行中的應用程式仍載入舊版掛鉤 DLL。重新啟動這些應用程式即可套用新版本。";
    m["gui.rst.hdr_none"]          = L"已升級至 v%s — 沒有需要重新啟動的處理程序";
    m["gui.rst.sub_none"]          = L"所有 saeot 元件皆已升級為最新版本，之後新開啟的應用程式也會立即套用新版本。";
    m["gui.rst.col_proc"]          = L"處理程序";
    m["gui.rst.col_pid"]           = L"PID";
    m["gui.rst.col_arch"]          = L"架構";
    m["gui.rst.col_title"]         = L"視窗標題";
    m["gui.rst.btn_copy"]          = L"複製清單";
    m["gui.rst.btn_refresh"]       = L"重新整理";
    m["gui.rst.btn_close"]         = L"關閉";
    m["balloon.upd_avail.title"]   = L"發現 saeot 新版本";
    m["balloon.upd_avail.msg"]     = L"新版本 %s 已發布。您可以透過系統匣選單或設定視窗直接升級。";
    m["balloon.upd_done.title"]    = L"saeot 升級完成";
    m["balloon.upd_done.msg"]      = L"已升級至 v%s。(需重新啟動的處理程序：%zu 個)";
    m["balloon.upd_done.msg_none"]    = L"已升級至 v%s。目前執行中的應用程式皆無須重新啟動。";
    m["balloon.upd_done.msg_restart"] = L"已升級至 v%s。(有 %zu 個執行中的處理程序需要重新啟動)";
    m["gui.diag.dlg_title"]        = L"saeot — 相容性診斷與錯誤記錄";
    m["gui.diag.dlg_banner_ok"]    = L"未偵測到渲染或相容性問題";
    m["gui.diag.dlg_banner_alert"] = L"偵測到 %zu 筆渲染/相容性問題 (顯示最新 %zu 筆)";
    m["gui.diag.dlg_sub_ok"]       = L"錯誤記錄檔：%s   (發生問題時會自動寫入此專用檔案)";
    m["gui.diag.dlg_sub_alert"]    = L"錯誤記錄檔：%s   |   選取下方任一項目，即可檢視白話原因說明、錯誤代碼解析與建議處置。";
    m["gui.diag.col_time"]         = L"時間";
    m["gui.diag.col_level"]        = L"層級";
    m["gui.diag.col_proc"]         = L"處理程序";
    m["gui.diag.col_event"]        = L"階段 / 事件";
    m["gui.diag.col_code"]         = L"錯誤代碼";
    m["gui.diag.col_summary"]      = L"摘要說明";
    m["gui.diag.detail_hdr"]       = L"選取項目的詳細說明與建議處置";
    m["gui.diag.detail_empty"]     = L"目前沒有任何相容性錯誤或算繪失敗的記錄。";
    m["gui.diag.btn_expand"]       = L"展開檢視";
    m["gui.diag.btn_restore"]      = L"還原分割";
    m["gui.diag.btn_layout_side"]  = L"左右分割";
    m["gui.diag.btn_layout_stack"] = L"上下分割";
    m["gui.diag.tip_splitter"]     = L"拖曳以調整說明區域大小 (按兩下重設預設比例)";
    m["gui.diag.tip_expand"]       = L"將說明區域展開至完整檢視";
    m["gui.diag.tip_restore"]      = L"還原記錄清單與說明的分割檢視";
    m["gui.diag.tip_layout_side"]  = L"將記錄清單與說明左右並列顯示";
    m["gui.diag.tip_layout_stack"] = L"將記錄清單與說明上下排列顯示";
    m["gui.diag.btn_open_err"]     = L"開啟錯誤記錄檔";
    m["gui.diag.btn_open_dir"]     = L"開啟記錄資料夾";
    m["gui.diag.btn_copy"]         = L"複製選取項目";
    m["gui.diag.btn_copied"]       = L"已複製 ✓";
    m["gui.diag.btn_clear"]        = L"清除記錄";
    m["gui.diag.btn_refresh"]      = L"重新整理";
    m["gui.diag.btn_close"]        = L"關閉";
    m["gui.diag.sec_cause"]        = L"[白話原因說明]";
    m["gui.diag.sec_code"]         = L"[錯誤代碼解析]";
    m["gui.diag.sec_action"]       = L"[建議處置]";
    m["gui.diag.sec_tech"]         = L"[技術詳細資訊 (供開發者 / AI 分析)]";
    m["gui.diag.dlg_empty"]        = L"目前沒有任何渲染或相容性失敗的記錄。";
    m["gui.diag.dlg_hdr"]          = L"共偵測到 %zu 筆渲染/相容性失敗記錄 (顯示最新 %zu 筆)。\n錯誤記錄檔：%s\n\n";
    m["gui.diag.dlg_actions"]      = L"";
    m["terms.release.title"]       = L"saeot 正式版 — 使用者條款";
    m["terms.release.body"]        =
        L"[saeot 正式版 — 使用者條款]\n\n"
        L"1. 正式版說明與運作原理\n"
        L"   saeot 正式版 (Release) 是經過穩定性驗證的 Windows 11 發行版本，旨在提供以 FreeType 為基礎的 macOS 風格字型渲染與全彩表情符號。\n"
        L"   本軟體絕不會修改系統字型檔 (C:\\Windows\\Fonts)，而是透過執行階段 API 掛鉤與非破壞性 EBDT 鏡像快取 (%ProgramData%\\saeot\\ebdt_cache) 運作。\n\n"
        L"2. 相容性範圍與注意事項\n"
        L"   saeot 會自動排除核心、資安與防毒軟體、防作弊程式及受保護的系統處理程序，致力於在一般 Windows 11 應用程式中穩定執行。\n"
        L"   惟受作業系統更新、顯示卡驅動程式變更、第三方安全軟體或特殊自訂渲染器影響，少數應用程式仍可能發生渲染異常或相容性問題；您可隨時在設定中將特定應用程式加入排除清單。\n\n"
        L"3. 本機診斷記錄 (預設僅記錄錯誤)\n"
        L"   為協助排查相容性問題，發生掛鉤或渲染失敗時，程式會在本機 %ProgramData%\\saeot\\logs\\saeot_errors.jsonl (權限受限時改存於 %LOCALAPPDATA%\\saeot\\logs\\) 記錄處理程序名稱、執行檔路徑、架構與錯誤代碼等技術診斷資訊。\n"
        L"   完整追蹤記錄 (saeot_diag.jsonl) 預設為關閉，僅於您在設定中手動啟用時才會寫入。所有記錄皆 100% 僅儲存在您的本機電腦，絕不會自動傳送至任何外部伺服器，您可隨時檢視或清除 ('saeot_cli logs clear')。\n\n"
        L"4. 立即復原與免責聲明\n"
        L"   若遇任何異常，您可透過快速鍵 Ctrl+Alt+Shift+F12、執行 'saeot_cli stop' 或 'saeot_cli uninstall'，或進入 Windows 安全模式，立即還原為 Windows 11 原生字型渲染。\n"
        L"   本開放原始碼軟體 (MIT License) 係「依現狀 (AS-IS)」提供，不附帶任何明示或默示擔保；開發者對於使用本軟體所致之程式異常或資料遺失不負法律責任。\n\n"
        L"5. 更新頻道與默示同意\n"
        L"   正式版預設僅追蹤穩定版頻道 (release) 更新，您可隨時在設定或 CLI 中切換至測試版頻道 (beta)。\n"
        L"   安裝、執行或使用本軟體即視為您已默示同意上述所有條款 (運作原理、相容性說明、本機錯誤記錄及免責聲明)。若您不同意，請停止使用並解除安裝 ('saeot_cli uninstall')。";
    m["terms.beta.title"]          = L"saeot 測試版 — 使用者條款";
    m["terms.beta.body"]           =
        L"[saeot 測試版 — 使用者條款]\n\n"
        L"1. 測試版 (搶先發行) 說明\n"
        L"   saeot 測試版 (Beta / develop 頻道) 為搶先測試建置，讓您提前體驗預計納入下一正式版的新功能與相容性改善。\n"
        L"   相較於正式版，其功能、預設值與行為可能隨時變更而不另行通知，亦可能包含尚未定案或未經完整驗證的改動。\n\n"
        L"2. 較高的相容性與穩定性風險告知\n"
        L"   使用測試版時，發生應用程式啟動失敗、當機、標題列或介面版面錯位、字型渲染退化等情形的機率高於正式版。\n"
        L"   於重要工作環境或高度重視系統穩定性與資料完整性的電腦上，建議維持使用穩定正式版 (release 頻道)。\n\n"
        L"3. 本機診斷記錄與問題回報\n"
        L"   為協助在測試期間快速定位並修復相容性問題，發生掛鉤或渲染失敗時，技術中繼資料 (處理程序名稱、路徑、架構與錯誤代碼等) 會寫入本機 %ProgramData%\\saeot\\logs\\saeot_errors.jsonl (權限受限時改存於 %LOCALAPPDATA%\\saeot\\logs\\)。\n"
        L"   所有記錄皆 100% 僅儲存在本機，絕不會自動傳送至外部伺服器。您可隨時檢視、複製或清除記錄 ('saeot_cli logs clear')，並於回報問題時自行決定是否附上。\n\n"
        L"4. 立即復原與免責聲明\n"
        L"   若遇異常狀況，您可透過快速鍵 Ctrl+Alt+Shift+F12、執行 'saeot_cli stop'、重新安裝穩定正式版或進入 Windows 安全模式，立即還原為 Windows 原生字型渲染。\n"
        L"   本測試版係「依現狀 (AS-IS)」提供，不附帶任何擔保；開發者對於測試期間因程式異常、系統不穩定或資料遺失所造成之任何損失不負法律責任。\n\n"
        L"5. 默示同意\n"
        L"   安裝、執行、使用本測試版，或將更新頻道切換至 beta 進行升級，即視為您已默示同意上述所有條款 (搶先發行性質、較高相容性風險、本機診斷記錄及免責聲明)。\n"
        L"   若您不同意，請立即停止使用測試版，並切換回正式版或解除安裝 ('saeot_cli uninstall')。";
    m["terms.title"]               = kAppIsBetaBuild ? m["terms.beta.title"] : m["terms.release.title"];
    m["terms.body"]                = kAppIsBetaBuild ? m["terms.beta.body"]  : m["terms.release.body"];
    m["gui.sld.stem"]           = L"筆畫加粗 (Stem)：%.2f";
    m["gui.sld.gamma"]          = L"伽瑪 (Gamma)：%.2f";
    m["gui.sld.contrast"]       = L"淺色對比度：%.2f";
    m["gui.sld.dark_contrast"]  = L"深色對比度：%.2f";
    m["gui.nav.rendering"]      = L"字型算繪";
    m["gui.nav.fontsub"]        = L"字型取代";
    m["gui.nav.macinput"]       = L"macOS 鍵盤輸入";
    m["gui.nav.macinput.exp_short"] = L"實驗";
    m["gui.nav.macinput.tip"]   = L"macOS 鍵盤輸入支援";
    m["gui.nav.ebdt"]           = L"EBDT 鏡像快取";
    m["gui.nav.diag"]           = L"診斷與記錄";
    m["gui.nav.updates"]        = L"更新";
    m["gui.nav.updates_tip_avail"] = L"有新版本 %s 可用 — 按一下檢視並升級";
    m["gui.nav.general"]        = L"一般";
    m["gui.sec.preview"]        = L"即時預覽";
    m["gui.sec.rendering"]      = L"算繪設定檔";
    m["gui.sec.tuning"]         = L"微調";
    m["gui.page.rendering.desc"]= L"設定 macOS 風格 FreeType 字型算繪、即時預覽、彩色表情符號與 NFD 顯示選項。";
    m["gui.page.fontsub.desc"]  = L"依優先順序設定字型群組規則、Windows UI 系統字型與通用樣式代表字型取代。";
    m["gui.page.diag.desc"]     = L"檢視 saeot 運作狀態、算繪與注入錯誤記錄、即時效能與各類快取。";
    m["gui.page.general.desc"]  = L"管理顯示語言、介面主題、更新檢查、開發者資訊與使用者條款。";
    m["gui.preview.font_default"]= L"預設字型 (Malgun Gothic)";
    m["gui.preview.font_lbl"]   = L"字型";
    m["gui.preview.size_lbl"]   = L"大小";
    m["gui.preview.bold_tip"]   = L"粗體 (Bold)";
    m["gui.preview.italic_tip"] = L"斜體 (Italic)";
    m["gui.preview.underline_tip"] = L"底線 (Underline)";
    m["gui.preview.strike_tip"] = L"刪除線 (Strikethrough)";
    m["gui.preview.reset_text"] = L"還原預設文字";
    m["gui.preview.edit_ph"]    = L"直接輸入或編輯預覽文字...";
    m["gui.card.toggle_tip"]    = L"摺疊 / 展開此區段";
    m["gui.diag.tab.unhint"]    = L"無微調快取";
    m["gui.diag.tab.symbols"]   = L"符號字型快取";
    m["gui.diag.tab.other_cache"] = L"其他快取";
    m["gui.cache.banner.unhint_title"]  = L"無微調 (Unhinted) 鏡像字型快取";
    m["gui.cache.banner.unhint_desc"]   = L"專為 DirectWrite 無微調算繪生成的唯讀 GASP 正規化鏡像字型快取。";
    m["gui.cache.banner.symbols_title"] = L"符號增強 (SaeotSymbols) 字型快取";
    m["gui.cache.banner.symbols_desc"]  = L"內嵌 macOS 特殊符號 (·⌘·⌥) 與單格等寬字形的使用者鏡像字型快取。";
    m["gui.cache.banner.other_title"]   = L"圖示 · 執行期字型 · 更新快取";
    m["gui.cache.banner.other_desc"]    = L"產生的 Windows Shell 圖示覆蓋 (.ico)、執行期字型與更新中繼資料快取。";
    m["gui.cache.summary_fmt"]  = L"%zu 個檔案 · 總計 %s · 路徑：%s";
    m["gui.cache.btn.refresh"]  = L"重新整理";
    m["gui.cache.btn.open_dir"] = L"開啟快取資料夾";
    m["gui.cache.btn.clear"]    = L"清理未使用快取";
    m["gui.cache.col.category"] = L"類型";
    m["gui.cache.col.name"]     = L"檔案名稱";
    m["gui.cache.col.size"]     = L"大小";
    m["gui.cache.col.modified"] = L"修改時間";
    m["gui.cache.col.path"]     = L"完整路徑";
    m["gui.cache.empty"]        = L"目前沒有快取檔案。";
    m["gui.cache.cleared_fmt"]  = L"已清理 %zu 個快取檔案（使用中的檔案已安全略過）。";

    // Per-app independent Subpixel/Grayscale antialiasing manager
    m["gui.sec.app_aa"]              = L"應用程式內建反鋸齒設定（切換為灰階）";
    m["gui.app_aa.desc"]             = L"自動偵測已安裝且內建 Subpixel/Grayscale 反鋸齒選項的應用程式（JetBrains IDE、Android Studio、Windows Terminal、Sublime Text、Firefox、Thunderbird、PuTTY），檢視目前模式並一鍵切換為灰階（Grayscale）。";
    m["gui.app_aa.summary_fmt"]      = L"已偵測: %zu 個應用程式 · 灰階 %zu/%zu";
    m["gui.app_aa.btn_all_gray"]     = L"全部切換為 Grayscale";
    m["gui.app_aa.btn_all_revert"]   = L"全部還原預設";
    m["gui.app_aa.btn_refresh"]      = L"重新掃描";
    m["gui.app_aa.btn_to_gray"]      = L"切換為 Grayscale";
    m["gui.app_aa.btn_revert"]       = L"還原預設";
    m["gui.app_aa.mode_gray"]        = L"Grayscale（灰階）";
    m["gui.app_aa.mode_subpixel"]    = L"Subpixel（次像素）";
    m["gui.app_aa.mode_subpixel_def"]= L"Subpixel（預設）";
    m["gui.app_aa.mode_aliased"]     = L"關閉反鋸齒";
    m["gui.app_aa.mode_mixed"]       = L"混合（部分次像素）";
    m["gui.app_aa.empty"]            = L"未偵測到具備獨立反鋸齒設定的支援應用程式。（支援：JetBrains IDE · Android Studio · Windows Terminal · Sublime Text · Firefox · Thunderbird · PuTTY）";
    m["gui.app_aa.hint_instant"]     = L"即時生效";
    m["gui.app_aa.hint_restart"]     = L"重新啟動應用後生效";
    m["gui.app_aa.fb_switched_one"]  = L"✓ 已將 %s 的反鋸齒設定切換為 Grayscale。";
    m["gui.app_aa.fb_reverted_one"]  = L"✓ 已將 %s 的反鋸齒設定還原為預設。";
    m["gui.app_aa.fb_switched_all"]  = L"✓ 已將 %d 個應用程式切換為 Grayscale（%s）。";
    m["gui.app_aa.fb_reverted_all"]  = L"✓ 已將 %d 個應用程式還原為預設（%s）。";
    m["gui.app_aa.fb_none_needed"]   = L"所有已偵測應用程式皆已處於該狀態。";
    m["gui.app_aa.fb_err"]           = L"⚠ 更新設定失敗: %s";
    m["gui.app_aa.footnote"]         = L"※ Windows Terminal 與 Sublime Text 即時生效；JetBrains IDE、Firefox 等需重新啟動應用後生效。（建議關閉執行中的 JetBrains IDE 後再套用，以免結束時覆寫 ui.lnf.xml。）";
    m["gui.sec.features"]       = L"表情符號 · 點陣圖字型 · 舊版 DPI 選項";
    m["gui.sec.appearance"]     = L"語言與主題";
    m["gui.status.active_short"]  = L"運作中";
    m["gui.status.paused_short"]  = L"已暫停";
    m["gui.status.stopped_short"] = L"已停止";
    m["gui.status.switching_short"] = L"切換中...";
    m["gui.priv.admin_badge"]     = L"系統管理員";
    m["gui.priv.user_badge"]      = L"標準權限";
    m["gui.priv.admin_tip"]       = L"目前正以系統管理員權限執行。";
    m["gui.priv.user_tip"]        = L"目前以標準使用者權限執行，部分系統功能與更新可能受到限制。";
    m["gui.toggle.on"]            = L"開啟";
    m["gui.toggle.off"]           = L"關閉";
    m["gui.tuning.subtitle"]            = L"解鎖編輯模式並調整滑桿後，請按一下下方的 [儲存並套用] 以套用變更。一般使用者建議直接使用上方的「渲染風格」預設集。";
    m["gui.tuning.btn_edit"]            = L"編輯";
    m["gui.tuning.btn_lock"]            = L"鎖定";
    m["gui.tuning.lock_notice_locked"]  = L"為避免誤觸導致參數不當，光學微調預設處於鎖定狀態。如需手動調整，請按一下上方的 [編輯] 按鈕 (關閉設定視窗時將自動重新鎖定)。";
    m["gui.tuning.lock_notice_unlocked"]= L"已解鎖光學微調編輯。拖曳滑桿會立即反映在上方即時預覽中；為防止意外變更，關閉設定視窗時將自動重新鎖定。";
    m["gui.tuning.stem.title"]          = L"筆畫加粗補償 (字型粗細)";
    m["gui.tuning.stem.desc"]           = L"對小字級的細筆畫進行光學微幅加粗，營造類似 macOS 的扎實份量感與易讀性。數值越高文字越飽滿厚重；設為 0 則保留原始輪廓粗細。(建議：0.30 ~ 0.60)";
    m["gui.tuning.gamma.title"]         = L"伽瑪曲線 (邊緣平滑度)";
    m["gui.tuning.gamma.desc"]          = L"控制字形邊緣像素的亮度混合 (Alpha 混合) 曲線。數值越高，筆畫越圓潤飽滿並更具 macOS 質感；數值越低則邊緣較輕盈銳利。(macOS 標準：1.80)";
    m["gui.tuning.contrast.title"]      = L"淺色模式文字對比度 (亮色背景)";
    m["gui.tuning.contrast.desc"]       = L"強化淺色或白色背景上深色文字的濃淡度與邊緣清晰度。若淺色模式下文字顯得偏淡發虛，提高此數值可大幅改善清晰度。(建議：1.25 ~ 1.55)";
    m["gui.tuning.dark_contrast.title"] = L"深色模式文字對比度 (暗色背景)";
    m["gui.tuning.dark_contrast.desc"]  = L"平衡深色或黑色背景上淺色文字的亮度並抑制溢光暈開。若深色模式下文字顯得過粗或刺眼，可略為調降以取得平衡。(建議：1.00 ~ 1.20)";
    m["gui.btn.turn_off"]       = L"暫停 saeot (Windows 預設)";
    m["gui.btn.turn_on"]        = L"啟用 saeot (macOS 字型)";
    m["gui.btn.start_on"]       = L"啟動引擎並啟用 saeot";
    m["gui.btn.turn_off_short"] = L"暫停";
    m["gui.btn.turn_on_short"]  = L"啟用";
    m["gui.btn.start_on_short"] = L"啟動";
    m["gui.toggle.switch_active_tip"]  = L"saeot 運作中 — 點擊以暫停 (Windows 預設)";
    m["gui.toggle.switch_paused_tip"]  = L"saeot 已暫停 — 點擊以啟用 (macOS 字型)";
    m["gui.toggle.switch_stopped_tip"] = L"引擎已停止 — 點擊以啟動引擎並啟用 saeot";
    m["gui.toggle.switch_busy_tip"]    = L"正在切換 saeot 狀態...";
    m["gui.reboot.title_badge"]        = L"建議重新啟動系統";
    m["gui.reboot.nav_pill"]           = L"建議重啟";
    m["gui.reboot.badge_tip"]          = L"建議重新啟動系統以完整套用傳統 Windows UI 字型變更。點擊前往「字型取代」分頁。";
    m["gui.upd.homepage_hdr"]          = L"官方網站";
    m["gui.upd.homepage_desc"]         = L"在 saeot 官方網站瀏覽功能介紹、下載指南、常見問題與疑難排解說明。";
    m["gui.upd.btn_homepage"]          = L"開啟官方網站";
    m["gui.btn.turning_off"]    = L"正在暫停...";
    m["gui.btn.turning_on"]     = L"正在啟用...";
    m["gui.btn.apply"]          = L"儲存並套用";
    m["gui.btn.reset"]          = L"重設為預設值";
    m["gui.btn.revert"]         = L"緊急復原";
    m["gui.footer"]             = L"緊急復原：Ctrl+Alt+Shift+F12  |  系統匣 (옷)：銳利單色 (啟用)·ClearType 色邊 (暫停)·琥珀色 ! (停止)  |  設定自動儲存";
    m["gui.rendering.restart_notice"]    = L"變更渲染風格後，建議重新啟動已執行中的應用程式或系統，讓效果完全套用。";

    // Font Substitution Page
    m["gui.fontsub.restart_notice"]      = L"套用字型取代後，建議重新啟動已執行中的應用程式或系統，讓取代效果完全生效。";
    m["gui.fontsub.tab.rules"]           = L"字型群組取代規則";
    m["gui.fontsub.tab.winui"]           = L"Windows UI 系統字型";
    m["gui.fontsub.tab.common"]          = L"通用樣式代表字型";
    m["gui.fontsub.priority.title"]      = L"字型取代套用優先順序";
    m["gui.fontsub.priority.tier1"]      = L"第 1 順位 (最高)：字型群組取代規則";
    m["gui.fontsub.priority.tier2"]      = L"第 2 順位：Windows UI 系統字型";
    m["gui.fontsub.priority.tier3"]      = L"第 3 順位：通用樣式代表字型";
    m["gui.fontsub.priority.desc"]       = L"下方分頁係依取代優先順序由高至低排列。字型群組取代規則永遠具有最高優先順序，其次為 Windows UI 系統字型，最後為通用樣式代表字型。當較低順位設定與較高順位規則衝突或被重新導向時，將以較高順位為準，並於該項目下方顯示調整原因。";
    m["gui.fontsub.winui.preview.title"] = L"Windows UI 元件即時預覽";
    m["gui.fontsub.winui.preview.desc"]  = L"在下方為各項 Microsoft Windows UI 元件指定字型後，即可即時預覽標題列、工具視窗、選單、對話方塊、狀態列、工具提示及桌面圖示經優先順序解析後的最終字型外觀。";
    m["gui.fontsub.winui.preview.click_hint"]       = L"點擊預覽中的任一 UI 區域，即可直接跳轉並聚焦至下方對應的字型設定卡片。";
    m["gui.fontsub.winui.preview.click_region_tip"] = L"點擊跳轉至 [%s] 設定";
    m["gui.fontsub.winui.preview.caption"]     = L"saeot — 文件.txt";
    m["gui.fontsub.winui.preview.menu_bar"]    = L"檔案(F)    編輯(E)    檢視(V)    說明(H)";
    m["gui.fontsub.winui.preview.menu_item1"]  = L"開新檔案      Ctrl+N";
    m["gui.fontsub.winui.preview.menu_item2"]  = L"儲存(S)       Ctrl+S";
    m["gui.fontsub.winui.preview.menu_item3"]  = L"結束(X)";
    m["gui.fontsub.winui.preview.sysui_hdr"]   = L"Windows 系統預設介面 · 現代應用程式";
    m["gui.fontsub.winui.preview.sysui_body"]  = L"顯示於檔案總管、設定及 WinUI 應用程式內文與按鈕的預設系統介面字型。";
    m["gui.fontsub.winui.preview.sysui_btn"]   = L"套用設定";
    m["gui.fontsub.winui.preview.smcap"]       = L"工具視窗 · 屬性";
    m["gui.fontsub.winui.preview.smcap_body"]  = L"浮動工具調色盤面板";
    m["gui.fontsub.winui.preview.msg_title"]   = L"訊息方塊 · 對話方塊";
    m["gui.fontsub.winui.preview.msg_body"]    = L"是否要儲存您的變更？";
    m["gui.fontsub.winui.preview.msg_ok"]      = L"確定";
    m["gui.fontsub.winui.preview.msg_cancel"]  = L"取消";
    m["gui.fontsub.winui.preview.status"]      = L"就緒 · 第 12 行，第 8 欄 · UTF-8";
    m["gui.fontsub.winui.preview.tooltip"]     = L"工具提示：滑鼠停留說明預覽";
    m["gui.fontsub.winui.preview.desktop_hdr"] = L"桌面與檔案總管圖示";
    m["gui.fontsub.winui.preview.icon1"]       = L"我的文件";
    m["gui.fontsub.winui.preview.icon2"]       = L"報告.pdf";
    m["gui.fontsub.winui.preview.icon3"]       = L"saeot";
    m["gui.fontsub.winui.preview.badge_default"]      = L"系統預設";
    m["gui.fontsub.winui.preview.badge_uninstalled"]  = L"未登錄 (預設值)";
    m["gui.fontsub.winui.preview.badge_adjusted"]     = L"已調整 → %s";
    m["gui.fontsub.winui.preview.badge_common"]       = L"通用：%s";
    m["gui.fontsub.winui.title"]         = L"Windows UI 系統字型設定 (第 2 順位)";
    m["gui.fontsub.winui.desc"]          = L"依 Microsoft Windows UI 設計規範為各元件指定字型。若留空或輸入系統未安裝的字型名稱，將自動改用 Windows 系統預設字型。";
    m["gui.fontsub.winui.csd.title"]     = L"自繪用戶端區域 (CSD) 應用程式說明";
    m["gui.fontsub.winui.csd.body"]      = L"Chrome、Edge、Firefox 等分頁列整合瀏覽器，VS Code、Discord、Notion 等 Electron/WebView2 應用程式，Visual Studio、JetBrains IDE、Office/Adobe 以及部分 WinUI 應用程式皆採用自繪用戶端區域 (CSD) 繪製標題列與介面，而非 Windows 原生視窗框架。由於這些程式遵循各自的字型、字級與版面規則，此處的設定可能僅部分套用，或與預期顯示結果不同。";
    m["gui.fontsub.winui.enable"]        = L"啟用 Windows UI 系統字型取代";
    m["gui.fontsub.winui.comp.system"]       = L"系統預設介面 · 現代應用程式 (System UI)";
    m["gui.fontsub.winui.comp.system.sub"]   = L"Segoe UI · Segoe UI Variable — WinUI、檔案總管、設定與一般介面";
    m["gui.fontsub.winui.comp.caption"]      = L"視窗標題列 (Window Caption)";
    m["gui.fontsub.winui.comp.caption.sub"]  = L"NONCLIENTMETRICS.lfCaptionFont · TMT_CAPTIONFONT · 舊版視窗標題";
    m["gui.fontsub.winui.comp.smcaption"]    = L"小標題列 · 工具視窗 (Small Caption)";
    m["gui.fontsub.winui.comp.smcaption.sub"]= L"NONCLIENTMETRICS.lfSmCaptionFont · TMT_SMALLCAPTIONFONT · 浮動工具視窗";
    m["gui.fontsub.winui.comp.menu"]         = L"選單列與快顯選單 (Menu)";
    m["gui.fontsub.winui.comp.menu.sub"]     = L"NONCLIENTMETRICS.lfMenuFont · TMT_MENUFONT · 選單列及右鍵選單";
    m["gui.fontsub.winui.comp.message"]      = L"訊息方塊與對話方塊內文 (Message Box)";
    m["gui.fontsub.winui.comp.message.sub"]  = L"NONCLIENTMETRICS.lfMessageFont · TMT_MSGBOXFONT · MS Shell Dlg";
    m["gui.fontsub.winui.comp.status"]       = L"狀態列與工具提示 (Status & Tooltip)";
    m["gui.fontsub.winui.comp.status.sub"]   = L"NONCLIENTMETRICS.lfStatusFont · TMT_STATUSFONT · Segoe UI Variable Small";
    m["gui.fontsub.winui.comp.icon"]         = L"桌面與檔案總管圖示 (Icon Title)";
    m["gui.fontsub.winui.comp.icon.sub"]     = L"SPI_GETICONTITLELOGFONT · TMT_ICONTITLEFONT · 圖示名稱";
    m["gui.fontsub.winui.size.label"]           = L"字型大小";
    m["gui.fontsub.winui.size.default_opt"]     = L"系統預設 (%d pt)";
    m["gui.fontsub.winui.size.reset_btn"]       = L"預設大小";
    m["gui.fontsub.winui.size.badge_default"]   = L"預設 %d pt";
    m["gui.fontsub.winui.size.badge_custom"]    = L"大小 %d pt";
    m["gui.fontsub.winui.size.current_default"] = L"目前大小: %d pt（系統預設）";
    m["gui.fontsub.winui.size.current_custom"]  = L"已指定大小: %d pt（預設 %d pt）";
    m["gui.fontsub.adj.target_redirected"]      = L"優先順序調整：指定的「%s」符合第 1 順位 [字型群組取代規則 #%zu] (→「%s」)，因此最終將套用「%s」。";
    m["gui.fontsub.adj.target_cleared"]         = L"優先順序調整：指定的「%s」符合第 1 順位 [字型群組取代規則 #%zu] (目標未指定/未登錄)，因此維持系統預設字型。";
    m["gui.fontsub.adj.target_blocked_cycle"]   = L"已封鎖無窮迴圈：指定的「%s」符合存在循環衝突的第 1 順位 [字型群組取代規則 #%zu] (%s)，為避免渲染陷入無窮迴圈，此項不會套用並維持系統預設字型。";
    m["gui.fontsub.adj.sys_source_override"]    = L"優先順序調整：此元件的原生系統字型「%s」直接符合第 1 順位 [字型群組取代規則 #%zu] (「%s」)，將優先於您指定的「%s」套用。";
    m["gui.fontsub.adj.style_partial_custom"]   = L"優先順序調整：此樣式中的「%s」將優先遵循第 1 順位 [字型群組取代規則 #%zu] (「%s」)；其餘字型則套用此處指定的代表字型。";
    m["gui.fontsub.adj.style_overridden_winui"] = L"優先順序調整：在 Windows UI 區域 (%s) 中，第 2 順位 [Windows UI 系統字型] 的優先權高於第 3 順位 [通用樣式代表字型]。";
    m["gui.fontsub.cycle.banner_title"]         = L"偵測到 %zu 筆字型取代循環衝突 — 渲染時將自動略過衝突目標";
    m["gui.fontsub.cycle.banner_desc"]          = L"偵測到部分目標取代字型指向另一條規則的來源字型群組並構成循環。為防止渲染時發生無窮迴圈，受影響的目標字型將自動停用並維持系統預設值。";
    m["gui.fontsub.cycle.target_blocked_hint"]  = L"偵測到循環取代 — 渲染時將略過此目標字型 (維持原始 / 系統預設字型)。";
    m["gui.fontsub.cycle.self_warn"]            = L"已封鎖自我參照循環：目標字型「%s」與同一規則的來源字型相同 (%s)。除非至少為一個主要字元區域指定了其他字型，否則渲染時將自動封鎖此項並維持系統預設字型。";
    m["gui.fontsub.cycle.rule_warn"]            = L"已封鎖循環衝突 (%s)：目標字型「%s」連結至另一規則的來源字型群組並形成迴圈 (%s)。為避免無窮迴圈，渲染時將略過此目標字型。";
    m["gui.fontsub.cycle.leads_warn"]           = L"已封鎖 (導向循環鏈 · %s)：目標字型「%s」會進入存在循環衝突的規則鏈 (%s)。為避免無窮迴圈，渲染時將略過此目標字型。";
    m["gui.fontsub.cycle.chain_notice"]         = L"串接取代提醒 (%s)：目標字型「%s」同時也是另一條規則的來源字型 (%s)。目前可正常解析至最終字型，但若回指先前的字型將觸發循環封鎖。";
    m["gui.fontsub.cycle.region_self_warn"]     = L"已封鎖循環備援：輔助字型「%s」與此規則的目標字型相同 (%s)，渲染時將略過此輔助設定。";
    m["gui.fontsub.cycle.region_source_warn"]   = L"已封鎖循環備援：指定的主要字元區域字型「%s」已在此規則的來源字型群組中 (%s)，渲染時將略過此設定。";
    m["gui.fontsub.cycle.region_cycle_warn"]    = L"已封鎖循環備援 (%s)：輔助字型「%s」與其他取代規則構成循環 (%s)，渲染時將略過此輔助設定。";
    m["gui.fontsub.cycle.region_cycle_cross_warn"] = L"已封鎖循環備援：輔助字型「%s」與其他取代設定構成循環 (%s)，渲染時將略過此輔助設定。";
    m["gui.fontsub.cycle.cross_tier_warn"]      = L"已封鎖循環衝突：指定的「%s」與其他取代設定構成循環 (%s)。為避免無窮迴圈，渲染時將略過此設定並改以系統預設字型渲染。";
    m["gui.fontsub.cycle.source_blocked_hint"]  = L"循環取代起點字型 — 渲染時不執行取代，直接以系統預設字型渲染。";
    m["gui.fontsub.cycle.slot_blocked_hint"]    = L"偵測到循環取代 — 渲染時將略過此目標字型並改以系統預設字型渲染。";
    m["gui.fontsub.gasp.missing_warn"]          = L"缺少 GDI 平滑 (gasp) 表：此字型未包含 gasp 表。已套用 saeot 的應用程式可正常平滑渲染，但在排除清單、沙盒等未掛鉤的 GDI 視窗中，文字可能會呈現鋸齒狀 (1 位元單色)。";
    m["gui.fontsub.gasp.no_ui_gray_warn"]       = L"UI 字級未啟用 GDI 灰階平滑 (gasp)：此字型在常見 UI 字級 (9–17px) 停用了 GDI 灰階抗鋸齒。已套用 saeot 的應用程式可正常平滑渲染，但在排除清單、沙盒等未掛鉤的 GDI 視窗中，文字可能會呈現鋸齒狀 (1 位元單色)。";
    m["gui.fontsub.common.title"]        = L"通用樣式代表字型 (第 3 順位)";
    m["gui.fontsub.common.desc"]         = L"比照網頁瀏覽器設定，為無襯線 (Sans-serif)、襯線 (Serif) 與等寬 (Fixed-width) 指定系統級代表字型。留空或未登錄的字型將依循系統預設值。";
    m["gui.fontsub.common.enable"]       = L"啟用通用樣式字型取代";
    m["gui.fontsub.common.sans"]         = L"無襯線 (Sans-serif · 黑體 / UI)";
    m["gui.fontsub.common.serif"]        = L"襯線 (Serif · 明體 / 宋體)";
    m["gui.fontsub.common.mono"]         = L"等寬 (Fixed-width · 等寬 / 程式碼)";
    m["gui.fontsub.rules.title"]         = L"字型群組取代規則 (第 1 順位 · 最高)";
    m["gui.fontsub.rules.desc"]          = L"將一或多個來源字型對應至單一目標取代字型。此項在所有取代規則中永遠擁有最高優先權；若目標字型留空或未登錄，對應的來源字型將維持系統預設值。";
    m["gui.fontsub.rules.enable"]        = L"啟用字型群組取代規則";
    m["gui.fontsub.rules.add_row"]       = L"+ 新增規則";
    m["gui.fontsub.rules.empty"]         = L"尚未建立自訂字型取代規則。請按一下右上角的 [+ 新增規則] 按鈕以新增規則。";
    m["gui.fontsub.row.sources"]         = L"來源字型群組";
    m["gui.fontsub.row.target"]          = L"目標取代字型";
    m["gui.fontsub.row.sources_empty"]   = L"按一下 + 以新增要取代的來源字型。";
    m["gui.fontsub.row.target_empty"]    = L"按一下 + 以選擇目標取代字型。";
    m["gui.fontsub.row.delete_tip"]      = L"刪除此規則列";
    m["gui.fontsub.chip.add_tip"]        = L"新增字型";
    m["gui.fontsub.chip.edit_tip"]       = L"按一下或按 Enter 編輯 · 按一下 × 或按 Delete 移除";
    m["gui.fontsub.chip.remove_tip"]     = L"移除 (Delete)";
    m["gui.fontsub.input_placeholder"]   = L"輸入或選擇字型名稱...";
    m["gui.fontsub.btn.cancel_edit"]     = L"取消";
    m["gui.fontsub.btn.cancel_edit_tip"] = L"收合字型清單並保留先前套用的字型 (Esc)";
    m["gui.fontsub.btn.no_replacement"]  = L"不指定取代字型";
    m["gui.fontsub.btn.no_replacement_tip"] = L"收合字型清單並清除取代字型，改用系統預設值";
    m["gui.fontsub.btn.copy_font_tip"]      = L"在應用程式內部複製此取代字型名稱（不使用系統剪貼簿）";
    m["gui.fontsub.btn.copied_font_tip"]    = L"已在應用程式內複製：%ls（未更動系統剪貼簿）";
    m["gui.fontsub.btn.paste_font_tip"]     = L"貼上已複製的取代字型：%ls（應用程式內部暫存）";
    m["gui.fontsub.btn.paste_font_empty_tip"] = L"尚無可貼上的取代字型（請先點擊複製圖示）";
    m["gui.fontsub.system_default"]      = L"未指定 — 依循系統預設字型";
    m["gui.fontsub.preview_sample"]      = L"微風輕拂淡水河畔，繁體中文的細緻字型美感 · The quick brown fox 0123456789 ✨";
    m["gui.fontsub.preview_sample_mono"] = L"const saeot = \"等寬字型 0O1lI {}[]\"; // 0123456789";
    m["gui.fontsub.preview_missing"]     = L"此系統尚未登錄此字型。(無法預覽 · 套用時將改用系統預設值)";
    m["gui.fontsub.source_missing"]      = L"此系統尚未登錄此字型。(無法預覽 · 應用程式要求此字型時仍會正常取代)";
    m["gui.fontsub.target_empty_hint"]   = L"目標字型為空 — 這些來源字型將使用系統預設字型。";
    m["gui.fontsub.target_missing_hint"] = L"此系統尚未登錄此字型。(無法預覽 · 來源字型將改用系統預設字型)";
    m["gui.fontsub.rule.fallback_sys_default"]     = L"來源字型群組未涵蓋的字元區域改以系統預設字型渲染";
    m["gui.fontsub.rule.fallback_sys_default_tip"] = L"啟用後，來源字型群組未涵蓋的區域或下方未指定的缺失區域將自動備援至 Windows 系統預設字型。停用後可直接管理全域主要字元區域，未指定的缺失區域可能會顯示缺字方塊 (□)。";
    m["gui.fontsub.rule.missing_regions_hdr"]      = L"目標字型缺少的來源字元區域 (%zu 項)";
    m["gui.fontsub.rule.missing_regions_desc"]     = L"來源字型群組支援但目標字型未包含的字元區域。自動完成僅列出系統已安裝且涵蓋該區域的字型。";
    m["gui.fontsub.rule.missing_regions_none"]     = L"✓ 目標字型已涵蓋來源字型群組的所有主要字元區域。";
    m["gui.fontsub.rule.global_regions_hdr"]       = L"全域主要字元區域支援 (%zu 項)";
    m["gui.fontsub.rule.global_regions_desc"]      = L"預設會列出來源字型群組支援的主要字元區域。點擊下方按鈕可新增來源字型群組未涵蓋的其他全域主要字元區域並指定個別取代字型。";
    m["gui.fontsub.rule.add_region_btn"]           = L"+ 新增字元區域支援";
    m["gui.fontsub.rule.add_region_tip"]           = L"新增來源字型群組未包含的其他主要字元區域並指定取代字型。";
    m["gui.fontsub.rule.remove_region_tip"]        = L"移除已新增的字元區域";
    m["gui.fontsub.rule.region_fallback_sys_hint"] = L"留空 — 以系統預設字型渲染";
    m["gui.fontsub.rule.region_fallback_allow_missing"] = L"留空 — 允許顯示缺字 (□)";
    m["gui.fontsub.rule.region_fallback_keep_target_hint"] = L"留空 — 維持目標字型";
    m["gui.fontsub.rule.region_fallback_add_tip"]  = L"指定涵蓋此區域的輔助字型";
    m["gui.fontsub.rule.region_fallback_placeholder"] = L"輸入或選擇支援此區域的字型...";
    m["gui.fontsub.rule.region_not_covered_warn"]  = L"此字型未能完整涵蓋該字元區域";
    m["gui.fontsub.rule.region_no_installed_fonts"]= L"系統中沒有任何已安裝的字型涵蓋此區域";
    m["gui.fontsub.slot.fallback_sys_default"]     = L"未指定或不支援的字元區域改以系統 UI 預設字型渲染";
    m["gui.fontsub.slot.fallback_sys_default_tip"] = L"啟用後，下方未指定輔助字型的缺失區域或不支援字元將自動備援至 Windows 系統 UI 預設字型。停用後，未指定區域可能會顯示缺字方塊 (□)。";
    m["gui.fontsub.slot.missing_regions_hdr"]      = L"此字型不支援的主要字元區域 (%zu 項)";
    m["gui.fontsub.slot.missing_regions_desc"]     = L"全球主要文字及中/日/韓 (C/J/K) 區域中此字型所缺少的部分。自動完成僅列出涵蓋各區域的已安裝字型。";
    m["gui.fontsub.slot.missing_regions_none"]     = L"✓ 此字型已涵蓋全球主要文字及中/日/韓所有主要字元區域。";
    m["gui.fontsub.slot.region_fallback_sys_hint"] = L"留空 — 以系統 UI 預設字型渲染";
    m["gui.fontsub.region.latin_basic"]            = L"基本拉丁字母 (英文 · 數字)";
    m["gui.fontsub.region.latin_ext"]              = L"擴展拉丁字母 (歐洲重音字元)";
    m["gui.fontsub.region.vietnamese"]             = L"越南文";
    m["gui.fontsub.region.greek"]                  = L"希臘文";
    m["gui.fontsub.region.cyrillic"]               = L"西里爾字母 (俄文等)";
    m["gui.fontsub.region.hebrew"]                 = L"希伯來文";
    m["gui.fontsub.region.arabic"]                 = L"阿拉伯文";
    m["gui.fontsub.region.thai"]                   = L"泰文";
    m["gui.fontsub.region.devanagari"]             = L"天城文 (印地文等)";
    m["gui.fontsub.region.hangul"]                 = L"韓文 (諺文)";
    m["gui.fontsub.region.jp_kana"]                = L"日文假名 (平假名 · 片假名)";
    m["gui.fontsub.region.cjk_jp"]                 = L"日文漢字 (新字體 · 國字)";
    m["gui.fontsub.region.cjk_sc"]                 = L"簡體中文漢字";
    m["gui.fontsub.region.cjk_tc"]                 = L"繁體中文 · 韓國漢字";
    m["gui.fontsub.region.symbols"]                = L"常用符號 · 標點 · 貨幣";
    m["gui.fontsub.master_enable"]       = L"啟用字型取代功能";
    m["gui.fontsub.btn_save_apply"]      = L"儲存並套用";
    m["gui.fontsub.dirty_hint"]          = L"有未儲存的變更 — 請按一下 [儲存並套用] 使之生效。";
    m["gui.fontsub.saved_active"]        = L"已啟用 · 通用樣式 %s · %zu 筆規則";
    m["gui.fontsub.saved_active_v2"]     = L"已啟用 · Windows UI %s · 通用樣式 %s · %zu 筆字型群組規則";
    m["gui.fontsub.saved_active_v3"]     = L"已啟用 · 字型群組規則 %s (%zu 筆) · Windows UI %s · 通用樣式 %s";
    m["gui.fontsub.saved_off"]           = L"已停用 — 勾選任一分頁標題旁的啟用方塊並按一下 [儲存並套用] 即可啟用。";
    m["gui.fontsub.saved_reboot_needed"] = L"⚠ 已儲存 · 建議重新啟動系統以讓舊版 Windows UI 變更完全生效";
    m["gui.fontsub.reboot.dlg_title"]    = L"建議重新啟動系統";
    m["gui.fontsub.reboot.dlg_hdr_apply"]   = L"建議重新啟動系統，讓舊版 Windows UI 字型取代完全生效。";
    m["gui.fontsub.reboot.dlg_hdr_restore"] = L"建議重新啟動系統，將舊版 Windows UI 字型完全還原為系統預設值。";
    m["gui.fontsub.reboot.dlg_body"]     = L"Windows 僅在開機時將傳統對話方塊、選單、標題列與檔案總管圖示所使用的舊版系統字型對應 (FontSubstitutes / WindowMetrics) 載入至核心。\n\n您的變更已安全儲存，重新啟動系統後即可完整套用於舊版 Windows 介面。(停用或解除安裝 saeot 時將會自動還原為原生 Windows 字型。)";
    m["gui.fontsub.reboot.dlg_areas_lbl"]= L"建議重新啟動的系統區域：%s";
    m["gui.fontsub.reboot.dlg_admin_note"]= L"注意：目前未執行具系統管理員權限的背景引擎，因此已略過 HKLM 系統字型對應 (MS Shell Dlg / Segoe UI)。如需完整涵蓋舊版系統對話方塊，請以系統管理員身分執行安裝程式或 'saeot_cli install'。";
    m["gui.fontsub.reboot.dlg_close"]    = L"確定 (稍後重新啟動)";
    m["gui.fontsub.reboot.banner_title"] = L"建議重新啟動系統 — 舊版 Windows UI 字型變更等待生效";
    m["gui.fontsub.reboot.banner_desc"]  = L"開機時載入的舊版 Windows UI 字型設定 (%s) 已變更。建議重新啟動系統，讓變更完整套用於傳統對話方塊、選單、標題列與檔案總管。";
    m["gui.fontsub.reboot.banner_desc_restore"] = L"舊版 Windows UI 字型設定 (%s) 已還原為預設值。建議重新啟動系統以完成原生 Windows 字型的還原。";

    // CLI
    m["cli.banner"]             = L"  saeot (새옷) v%s [%s] — Windows 10/11 macOS 字型渲染與彩色表情符號控制工具";
    m["cli.priv.admin"]         = L"[系統管理員權限] — 支援完整 Windows UI 涵蓋與高權限開機自動啟動安裝";
    m["cli.priv.user"]          = L"[標準使用者權限] — 可控制一般桌面應用程式 (完整 UI 與安裝建議使用系統管理員權限)";
    m["cli.priv.line"]          = L"  終端機權限：%s\n";
    m["cli.usage.cmds"]         =
        L"\n[常用命令]\n"
        L"  saeot_cli on                啟用 saeot (自動啟動背景引擎)           [標準使用者 / 建議管理員]\n"
        L"  saeot_cli off               暫停並立即切換回 Windows 預設字型       [標準使用者]\n"
        L"  saeot_cli status [--brief|--font <字型>]  渲染/取代/循環/快取/診斷完整報告 [標準使用者]\n"
        L"  saeot_cli style <名稱>      預設集：classic-grayscale|sequoia|light|strong|classic\n"
        L"  saeot_cli pixel <模式>      像素模式：grayscale|rgb|bgr|aliased       [標準使用者]\n"
        L"  saeot_cli hinting <模式>    微調模式：none|light|normal               [標準使用者]\n"
        L"  saeot_cli subpixel <階段>   次像素定位：1|2|4|8                       [標準使用者]\n"
        L"  saeot_cli lcdfilter <模式>  LCD 濾鏡：light|default|none              [標準使用者]\n"
        L"  saeot_cli ebdt <選項>       忽略 EBDT：on|off|list|cache|refresh      [標準使用者]\n"
        L"  saeot_cli fontsub [命令]    檢視與編輯字型取代規則                    [標準使用者]\n"
        L"  saeot_cli macinput [命令]   macOS 鍵盤輸入 (特殊字元與子詞)          [標準使用者]\n"
        L"  saeot_cli chromium-boost <m> Chromium 增強：off|hanja|all             [標準使用者]\n"
        L"  saeot_cli channel <頻道>    更新頻道：release|beta                    [標準使用者]\n"
        L"  saeot_cli diagnose [篩選]   診斷應用程式子系統、引擎與掛鉤狀態        [標準使用者]\n"
        L"  saeot_cli logs [clear]      檢視或清除相容性診斷記錄 (JSONL)          [標準使用者]\n"
        L"  saeot_cli update            從 GitHub Releases 檢查最新版本           [標準使用者]\n"
        L"  saeot_cli upgrade [-y]      下載、升級並列出需重新啟動的處理程序      [★ 系統管理員 UAC]\n"
        L"  saeot_cli terms [release|beta] 顯示完整使用者條款 (正式版 / 測試版)   [標準使用者]\n"
        L"  saeot_cli lang <代碼>       切換語言：auto|ko|en|ja|zh-cn|zh-tw|(lang/*.lang) [標準使用者]\n"
        L"  saeot_cli theme <模式>      介面主題：auto(system)|light|dark         [標準使用者]\n"
        L"  saeot_cli reset             將所有字型設定重設為原廠預設值            [標準使用者]\n"
        L"  saeot_cli gui               開啟設定與即時預覽視窗                    [標準使用者]\n"
        L"  saeot_cli stop              完全停止 saeot 並還原 Windows 原生渲染    [標準 / 高權限時需管理員]\n"
        L"\n[安裝 / 解除安裝 (開機自動啟動)]\n"
        L"  saeot_cli install           登錄開機自動啟動工作並立即啟動            [★ 建議系統管理員]\n"
        L"  saeot_cli uninstall [--delete-settings|--keep-settings]\n"
        L"                              移除開機自動啟動、停止服務並還原原生字型  [★ 建議系統管理員]\n"
        L"\n[使用者條款與緊急復原]\n"
        L"  • 安裝、執行或使用 saeot 即視為默示同意所屬頻道 (正式版/測試版) 之使用者條款\n"
        L"    (執行 'saeot_cli terms' 即可閱讀全文)。\n"
        L"  • 所有設定會自動儲存，重新開機後持續生效。\n"
        L"  • 緊急復原快速鍵：Ctrl + Alt + Shift + F12\n\n";
    m["cli.status.hdr"]         = L"\n[saeot 狀態]\n";
    m["cli.status.stopped"]     = L"  執行狀態：      ○ 已停止 (Windows 原生字型渲染)\n";
    m["cli.status.cfg"]         = L"  設定檔：        %s\n";
    m["cli.status.install_verified"] = L"  安裝路徑：      ✓ 正從正式安裝路徑執行 (%s)\n";
    m["cli.status.install_mismatch"] = L"  安裝路徑：      ⚠ 正從非安裝路徑執行 (%s | 正式安裝：%s)\n";
    m["cli.status.install_portable"] = L"  安裝路徑：      ○ 可攜式 / 未安裝路徑 (%s)\n";
    m["cli.status.lang"]        = L"  介面語言：      %s (目前生效：%s)\n";
    m["cli.status.theme"]       = L"  介面主題：      %s (目前生效：%s)\n";
    m["cli.status.hint_on"]     = L"  提示：          執行 'saeot_cli on' 即可立即啟用。\n\n";
    m["cli.status.active_val"]  = L"● 已啟用 (macOS FreeType 渲染中)";
    m["cli.status.inactive_val"]= L"○ 已暫停 (Windows 原生待命)";
    m["cli.status.state"]       = L"  執行狀態：      %s\n";
    m["cli.status.priv"]        = L"  引擎權限：      %s (IPC：%s)\n";
    m["cli.status.priv_admin"]  = L"系統管理員權限 (完整 UI + WinUI/UWP/系統管理員應用程式)";
    m["cli.status.priv_user"]   = L"標準使用者權限 (部分 UWP/管理員應用程式受限 — 建議系統管理員權限)";
    m["cli.status.style"]       = L"  渲染風格：      %s\n";
    m["cli.status.pixel"]       = L"  像素選項：      %s | 微調：%s | 次像素：1/%upx | LCD 濾鏡：%s\n";
    m["cli.status.titlebar"]    = L"  標題列表情符號：%s\n";
    m["cli.status.tb_on"]       = L"已啟用 (支援舊版 Win32 標題列彩色表情符號)";
    m["cli.status.tb_off"]      = L"已停用";
    m["cli.status.ebdt"]        = L"  忽略 EBDT：     %s\n";
    m["cli.status.chromium_boost"] = L"  Chromium 增強： %s (%s)\n";
    m["cli.status.channel"]     = L"  更新頻道：      %s (%s)\n";
    m["cli.status.fontsub_on"]  = L"  字型取代：      ● 已啟用 (通用樣式：%s | 規則：%zu 筆)\n";
    m["cli.status.fontsub_off"] = L"  字型取代：      ○ 已停用 (已設定 %zu 筆規則)\n";
    m["cli.status.ebdt_on"]     = L"已啟用 (忽略內嵌點陣圖 · 平滑向量輪廓渲染)";
    m["cli.status.ebdt_off"]    = L"已停用 (於符合字級時使用內嵌點陣圖)";
    m["cli.status.ebdt_mirror_valid"]   = L"  EBDT 鏡像：     ● 有效 · 依字型鏡像已啟用 (%zu/%zu 已快取並驗證 | Edge/Chrome 命中 %lld 次)\n";
    m["cli.status.ebdt_mirror_warn"]    = L"  EBDT 鏡像：     ▲ 需要檢查 (%zu/%zu 有效 — 請執行 'saeot_cli ebdt cache')\n";
    m["cli.status.ebdt_mirror_standby"] = L"  EBDT 鏡像：     ○ 待命中 (%zu/%zu 已快取 — 忽略 EBDT 已停用，使用原始字型)\n";
    m["cli.status.ebdt_mirror_empty"]   = L"  EBDT 鏡像：     — 未偵測到已安裝的 EBDT 字型 (0 個)\n";
    m["cli.status.procs"]       = L"  已掛鉤程式：    %ld 個 (服務 PID %ld / 系統匣 PID %ld)\n";
    m["cli.status.cig"]         = L"  Chromium CIG：  %ld 個受保護渲染處理程序 (已同步 Avalon.Graphics macOS 伽瑪與對比度)\n";
    m["cli.status.stats"]       = L"  渲染統計：      字形 %lld 次 (GDI %lld / DirectWrite %lld / 安全備援 %lld)\n";
    m["cli.status.tuning"]      = L"  光學參數：      筆畫加粗 %.2f | 伽瑪 %.2f | 淺色對比度 %.2f | 深色對比度 %.2f\n";
    m["cli.status.diag_ok"]     = L"  診斷記錄：      ● 正常 (未偵測到渲染/相容性失敗 | %s)\n\n";
    m["cli.status.diag_alert"]  = L"  診斷記錄：      ▲ 偵測到 %zu 筆相容性失敗 (最新：%s / %s — 執行 'saeot_cli logs' 檢視)\n\n";
    m["cli.logs.hdr"]           = L"\n[saeot 相容性診斷記錄 (JSONL)]\n  記錄檔案：  %s\n  失敗總數：  共 %zu 筆 (顯示最新 %zu 筆)\n";
    m["cli.logs.empty"]         = L"  尚未記錄任何渲染或相容性失敗事件。\n\n";
    m["cli.logs.cleared"]       = L"[saeot] ✓ 已清除診斷記錄並解除相容性警示。\n";
    m["cli.msg.terms_hint"]     = kAppIsBetaBuild
        ? L"  [測試版條款] 使用此搶先測試版即視為默示同意測試版使用者條款 (含較高相容性風險與本機錯誤記錄)。(執行 'saeot_cli terms' 閱讀全文)\n"
        : L"  [正式版條款] 使用 saeot 即視為默示同意正式版使用者條款 (含運作原理、相容性說明與本機錯誤記錄)。(執行 'saeot_cli terms' 閱讀全文)\n";
    m["cli.msg.on"]             = L"[saeot] ● macOS 字型渲染已啟用。\n";
    m["cli.msg.on_user_warn"]   = L"  [提示] 目前以標準使用者權限執行。如需涵蓋 WinUI/UWP 及系統管理員應用程式，請於系統管理員 PowerShell 執行 'saeot_cli install'。\n";
    m["cli.msg.off"]            = L"[saeot] ○ 已暫停 — 已立即切換回 Windows 預設字型。\n";
    m["cli.msg.stop"]           = L"[saeot] ■ 已完全停止 — 已還原 Windows 11 原生字型渲染。\n";
    m["cli.msg.reset"]          = L"[saeot] ↺ 所有字型與像素設定已重設為原廠預設值 (macOS Classic Grayscale) 並儲存。\n";
    m["cli.msg.style_ok"]       = L"[saeot] 渲染風格已儲存並套用：%s\n";
    m["cli.msg.style_err"]      = L"[錯誤] 未知的渲染風格 '%s' (可用值：classic-grayscale | sequoia | light | strong | classic)\n";
    m["cli.msg.pixel_ok"]       = L"[saeot] 像素模式已儲存並套用：%s\n";
    m["cli.msg.pixel_err"]      = L"[錯誤] 未知的像素模式 '%s' (可用值：grayscale | rgb | bgr | aliased)\n";
    m["cli.msg.hint_ok"]        = L"[saeot] 微調模式已儲存並套用：%s\n";
    m["cli.msg.hint_err"]       = L"[錯誤] 未知的微調模式 '%s' (可用值：none | light | normal)\n";
    m["cli.msg.sub_ok"]         = L"[saeot] 次像素定位精度已儲存並套用：1/%upx\n";
    m["cli.msg.sub_err"]        = L"[錯誤] 未知的次像素階段 '%s' (可用值：1 | 2 | 4 | 8)\n";
    m["cli.msg.lcd_ok"]         = L"[saeot] LCD 濾鏡已儲存並套用：%s\n";
    m["cli.msg.lcd_err"]        = L"[錯誤] 未知的 LCD 濾鏡 '%s' (可用值：light | default | none)\n";
    m["cli.msg.ebdt_ok_on"]     = L"[saeot] 已啟用忽略 EBDT 內嵌點陣圖 — 所有 EBDT 字型均將以平滑的 macOS 向量輪廓渲染。\n";
    m["cli.msg.ebdt_ok_off"]    = L"[saeot] 已停用忽略 EBDT 內嵌點陣圖 — 符合對應字級時將使用內嵌點陣圖。\n";
    m["cli.msg.ebdt_err"]       = L"[錯誤] 未知的 EBDT 選項 '%s' (可用值：on | off | list | cache | refresh)\n";
    m["cli.msg.ebdt_cache_ok"]  = L"[saeot] ● 已快取並驗證所有系統安裝的 EBDT 字型：%zu/%zu 個鏡像有效\n";
    m["cli.msg.ebdt_list_hdr"]  = L"\n[已安裝的系統/使用者 EBDT/EBLC 字型：%zu 個 | 鏡像快取：%zu/%zu 有效]\n";
    m["cli.msg.ebdt_list_empty"]= L"  (找不到包含 EBDT 內嵌點陣圖表的已安裝字型。)\n\n";
    m["cli.msg.lang_ok"]        = L"[saeot] 語言設定已儲存：%s (目前生效：%s)\n";
    m["cli.msg.theme_ok"]       = L"[saeot] 介面主題已儲存並套用：%s (目前生效：%s)\n";
    m["cli.msg.theme_err"]      = L"[錯誤] 未知的介面主題 '%s' (可用值：auto | system | light | dark)\n";
    m["cli.msg.chromium_boost_ok"]  = L"[saeot] Chromium 瀏覽器增強模式已儲存並套用：%s (%s)\n";
    m["cli.msg.chromium_boost_err"] = L"[錯誤] 未知的 Chromium 增強模式 '%s' (可用值：off | hanja | all)\n";
    m["cli.msg.channel_ok"]         = L"[saeot] 更新頻道已儲存：%s (%s)\n";
    m["cli.msg.channel_err"]        = L"[錯誤] 未知的更新頻道 '%s' (可用值：release | beta)\n";
    m["cli.msg.update_banner"]      = L"  ★ [更新 · %s 頻道] 發現新版本 %s (%s) (目前已安裝 v%s) — 執行 'saeot_cli upgrade' 即可升級\n";
    m["cli.msg.install_user"]   = L"\n[權限提示] 目前正以標準使用者權限安裝。如需涵蓋完整 Windows 11 介面，建議在系統管理員 PowerShell 中執行。\n\n";
    m["cli.msg.install_admin"]  = L"[saeot] ★ 已登錄高權限開機自動啟動工作 (工作排程器 /RL HIGHEST：%d/%d)。\n";
    m["cli.msg.install_hkcu"]   = L"[saeot] 已登錄使用者開機自動啟動項目 (登錄檔 HKCU\\Run)。\n";
    m["cli.msg.install_done"]   = L"[saeot] ● 安裝並啟動完成！系統匣圖示顯示為綠色即表示運作中。(緊急復原：Ctrl+Alt+Shift+F12)\n";
    m["cli.msg.uninstall_user"] = L"[權限提示] 目前以標準使用者權限解除安裝。如需移除系統管理員層級的工作排程器項目，請以系統管理員身分執行。\n";
    m["cli.msg.uninstall_done"] = L"[saeot] ✓ 已完全解除安裝並還原 Windows 原生字型。\n";
    m["cli.msg.busy"]           = L"[忙碌中] 另一項 saeot 作業正在進行中，請稍後再試。\n";
    m["cli.msg.upgrade_busy"]   = L"[忙碌中] 已有另一項 saeot 升級或安裝作業正在進行，請待其完成後再試。\n";
    m["cli.msg.unknown_cmd"]    = L"[錯誤] 未知的命令 '%s'。請執行 'saeot_cli help' 檢視用法。\n";

    // CLI Font Substitution
    m["cli.fontsub.hdr"]            = L"\n[saeot 字型取代設定]\n";
    m["cli.fontsub.config_path"]    = L"  設定檔：          %s\n";
    m["cli.fontsub.priority_line"]  = L"  優先順序：        第 1 字型群組取代規則  >  第 2 Windows UI 系統字型  >  第 3 通用樣式\n";
    m["cli.fontsub.master_state"]   = L"  字型取代總開關：  %s\n";
    m["cli.fontsub.winui_state"]    = L"  Windows UI 取代： %s\n";
    m["cli.fontsub.common_state"]   = L"  通用樣式取代：    %s\n";
    m["cli.fontsub.winui_toggled"]  = L"[saeot] Windows UI 系統字型取代已儲存並套用：%s\n";
    m["cli.fontsub.winui_set"]      = L"[saeot] Windows UI [%s] 字型已儲存並套用：%s\n";
    m["cli.fontsub.winui_size_set"]     = L"[saeot] Windows UI [%s] 字型大小已儲存並套用：%d pt\n";
    m["cli.fontsub.winui_size_cleared"] = L"[saeot] Windows UI [%s] 字型大小已還原為系統預設（%d pt）。\n";
    m["cli.fontsub.err_size"]           = L"[saeot] 錯誤：字型大小必須為 %d~%d 之間的整數（pt），或輸入 default/clear。\n";
    m["cli.fontsub.on_label"]       = L"● 已啟用";
    m["cli.fontsub.off_label"]      = L"○ 已停用";
    m["cli.fontsub.sys_default"]    = L"(未指定 — 系統預設)";
    m["cli.fontsub.not_installed"]  = L" [未安裝 — 改用系統預設字型]";
    m["cli.fontsub.not_inst_src"]   = L" [未安裝]";
    m["cli.fontsub.rules_hdr"]      = L"\n  [第 1 順位 · 字型群組取代規則：%s (%zu 筆)]\n";
    m["cli.fontsub.rules_toggled"]  = L"[saeot] 字型群組取代規則已儲存並套用：%s\n";
    m["cli.fontsub.rules_empty"]    = L"    (尚未設定規則。可執行 'saeot_cli fontsub add \"來源1,來源2\" \"目標字型\"' 以新增。)\n";
    m["cli.fontsub.saved_on"]       = L"[saeot] ● 字型取代功能已啟用、儲存並套用。\n";
    m["cli.fontsub.saved_off"]      = L"[saeot] ○ 字型取代功能已停用、儲存並套用。\n";
    m["cli.fontsub.common_toggled"] = L"[saeot] 通用樣式字型取代已儲存並套用：%s\n";
    m["cli.fontsub.common_set"]     = L"[saeot] 通用樣式 [%s] 代表字型已儲存並套用：%s\n";
    m["cli.fontsub.common_warn_missing"] = L"  [提示] 「%s」目前未安裝於此系統，套用時將改用系統預設值。\n";
    m["cli.fontsub.rule_added"]     = L"[saeot] 已新增並套用規則 #%zu。\n";
    m["cli.fontsub.rule_updated"]   = L"[saeot] 已更新並套用規則 #%zu。\n";
    m["cli.fontsub.rule_removed"]   = L"[saeot] 已移除並套用規則 #%zu。\n";
    m["cli.fontsub.rules_cleared"]  = L"[saeot] 已清除全部 %zu 筆自訂字型取代規則並套用。\n";
    m["cli.fontsub.err_index"]      = L"[錯誤] 無效的規則索引 '%s' (有效範圍：0 .. %zu)\n";
    m["cli.fontsub.err_src_index"]  = L"[錯誤] 找不到來源字型 '%s' (規則 #%zu)。\n";
    m["cli.fontsub.err_args"]       = L"[錯誤] 參數缺少或無效。請執行 'saeot_cli fontsub help' 檢視用法。\n";
    m["cli.fontsub.installed_hdr"]  = L"\n[系統已安裝字型：%zu 個]\n";
    m["cli.fontsub.fallback_toggled"]     = L"[saeot] 已儲存並套用規則 #%zu 的系統預設字型備援：%s\n";
    m["cli.fontsub.region_set"]           = L"[saeot] 已儲存並套用規則 #%zu [%s] 的輔助字型：%s\n";
    m["cli.fontsub.region_cleared"]       = L"[saeot] 已清除並套用規則 #%zu [%s] 的輔助字型。\n";
    m["cli.fontsub.region_warn_uncovered"]= L"  [警告] 字型「%s」未能完整涵蓋 [%s] 字元區域。\n";
    m["cli.fontsub.err_region"]           = L"[錯誤] 未知的字元區域 '%s'。請執行 'saeot_cli fontsub regions' 列出有效的區域鍵值。\n";
    m["cli.fontsub.regions_hdr"]          = L"\n[支援的字元區域鍵值 (%zu 項)]\n";
    m["cli.fontsub.rule_fallback_line"]   = L"      未涵蓋區域改用系統預設字型備援：%s\n";
    m["cli.fontsub.rule_missing_line"]    = L"      目標字型缺少的來源字元區域：    %s\n";
    m["cli.fontsub.rule_region_fb_line"]  = L"      各區域輔助字型：                %s\n";
    m["cli.fontsub.winui_fallback_toggled"]  = L"[saeot] 已儲存並套用 Windows UI [%s] 的系統 UI 預設備援：%s\n";
    m["cli.fontsub.winui_region_set"]        = L"[saeot] 已儲存並套用 Windows UI [%s] [%s] 的輔助字型：%s\n";
    m["cli.fontsub.winui_region_cleared"]    = L"[saeot] 已清除並套用 Windows UI [%s] [%s] 的輔助字型。\n";
    m["cli.fontsub.common_fallback_toggled"] = L"[saeot] 已儲存並套用通用樣式 [%s] 的系統 UI 預設備援：%s\n";
    m["cli.fontsub.common_region_set"]       = L"[saeot] 已儲存並套用通用樣式 [%s] [%s] 的輔助字型：%s\n";
    m["cli.fontsub.common_region_cleared"]   = L"[saeot] 已清除並套用通用樣式 [%s] [%s] 的輔助字型。\n";
    m["cli.fontsub.slot_fallback_line"]      = L"      未指定區域系統 UI 預設字型備援：%s\n";
    m["cli.fontsub.slot_missing_line"]       = L"      不支援的主要字元區域：          %s\n";
    m["cli.fontsub.slot_region_fb_line"]     = L"      各區域輔助字型：                %s\n";
    m["cli.fontsub.cycle_blocked_tag"]    = L" [已封鎖：循環參照 — 執行階段不使用]";
    m["cli.fontsub.cycle_ok"]             = L"  循環參照檢查：    ✓ 未偵測到循環取代衝突\n";
    m["cli.fontsub.cycle_found"]          = L"  循環參照檢查：    ⚠ 偵測到 %zu 筆循環衝突 (渲染時將自動略過衝突目標)\n";
    m["cli.fontsub.reboot_required"]= L"\n[!] 建議重新啟動系統\n  已變更的舊版 Windows UI 系統字型區域：%s\n  Windows 僅於開機時載入這些對應表，建議重新啟動系統以完全生效。\n";
    m["cli.fontsub.reboot_restore"] = L"\n[!] 建議重新啟動系統\n  已還原為原生預設值的舊版 Windows UI 系統字型區域：%s\n  建議重新啟動系統以完成原生 Windows 字型的還原。\n";
    m["cli.fontsub.reboot_admin_note"] = L"  [提示] 目前未執行具系統管理員權限的背景引擎，HKLM FontSubstitutes (MS Shell Dlg / Segoe UI) 尚未同步。\n         請於系統管理員終端機中執行，或透過 'saeot_cli install' 登錄背景服務。\n";
    m["cli.fontsub.usage"]          =
        L"\n[saeot_cli fontsub 用法]\n"
        L"  優先順序：第 1 自訂字型群組規則  >  第 2 Windows UI 系統字型  >  第 3 通用樣式\n\n"
        L"  saeot_cli fontsub [status|list]                            顯示字型取代設定與優先順序調整\n"
        L"  saeot_cli fontsub on | off                                 啟用或停用字型取代總開關\n"
        L"  saeot_cli fontsub rules on | off                           啟用或停用字型群組取代規則\n"
        L"  saeot_cli fontsub winui on | off                           啟用或停用 Windows UI 系統字型取代\n"
        L"  saeot_cli fontsub winui <元件> <字型|clear>                設定指定 Windows UI 元件字型\n"
        L"  saeot_cli fontsub winui fallback <元件> on|off             切換 Windows UI 系統預設備援\n"
        L"  saeot_cli fontsub winui region <元件> <區域> <字型|clear>  設定或清除 Windows UI 區域輔助字型\n"
        L"      元件：system | caption | smcaption | menu | message | status | icon\n"
        L"  saeot_cli fontsub common on | off                          啟用或停用通用樣式字型取代\n"
        L"  saeot_cli fontsub common sans|serif|mono <字型|clear>      設定代表字型 (clear 還原預設)\n"
        L"  saeot_cli fontsub common fallback sans|serif|mono on|off   切換通用樣式系統預設備援\n"
        L"  saeot_cli fontsub common region <樣式> <區域> <字型|clear> 設定或清除通用樣式區域輔助字型\n"
        L"  saeot_cli fontsub add <來源1,來源2,...> <目標字型>         新增第 1 順位字型群組取代規則\n"
        L"  saeot_cli fontsub edit <索引> <來源1,...> <目標字型>       修改既有規則 (索引自 0 起算)\n"
        L"  saeot_cli fontsub add-source <索引> <來源字型>             於規則新增來源字型\n"
        L"  saeot_cli fontsub remove-source <索引> <來源索引|名稱>     自規則移除來源字型\n"
        L"  saeot_cli fontsub set-target <索引> <目標|clear>           變更或清除規則的目標字型\n"
        L"  saeot_cli fontsub fallback <索引> on|off                   切換未涵蓋區域的系統預設備援\n"
        L"  saeot_cli fontsub region <索引> <區域> <字型|clear>        設定或清除缺失區域的輔助字型\n"
        L"  saeot_cli fontsub regions [索引|區域]                      列出字元區域鍵值或涵蓋該區域的字型\n"
        L"  saeot_cli fontsub remove <索引>                            刪除指定規則列\n"
        L"  saeot_cli fontsub clear                                    清除所有自訂字型取代規則\n"
        L"  saeot_cli fontsub installed [關鍵字]                       列出或搜尋系統已登錄的字型\n\n";

    // macOS Keyboard Input (Special Characters + Subword Navigation)
    m["menu.macinput.chars"]            = L"macOS 特殊字元快速鍵";
    m["menu.macinput.subword"]          = L"macOS 風格子詞游標移動";
    m["balloon.macinput_saved.title"]   = L"macOS 鍵盤輸入設定已套用";
    m["balloon.macinput_saved.msg"]     = L"特殊字元快速鍵：%s · 子詞移動：%s";
    m["gui.macinput.page_title"]        = L"macOS 鍵盤輸入支援";
    m["gui.macinput.exp_badge"]         = L"實驗性";
    m["gui.macinput.exp_desc"]          = L"在 Windows 上提供 macOS ⌥ 特殊字元快速鍵，以及依駝峰式 (CamelCase) 與符號邊界進行子詞游標移動與刪除。";
    m["macinput.trigger.capslock"]      = L"CapsLock";
    m["macinput.trigger.auto_kr106"]    = L"自動 (偵測到韓文 103/106 鍵 → 左 Alt)";
    m["macinput.trigger.auto_std"]      = L"自動 (偵測到標準鍵盤 → 兩側 Alt)";
    m["macinput.trigger.lalt"]          = L"左 Alt (Left Alt)";
    m["macinput.trigger.ralt"]          = L"右 Alt (Right Alt / AltGr)";
    m["macinput.trigger.bothalt"]       = L"兩側 Alt (Left / Right Alt)";
    m["macinput.trigger.rctrl"]         = L"右 Ctrl (Right Ctrl)";
    m["macinput.trigger.ctrlalt"]       = L"Ctrl + Alt 組合鍵";
    m["macinput.trigger_sym.capslock"]  = L"⇪";
    m["macinput.trigger_sym.lalt"]      = L"左 ⌥";
    m["macinput.trigger_sym.ralt"]      = L"右 ⌥";
    m["macinput.trigger_sym.bothalt"]   = L"兩側 ⌥";
    m["macinput.trigger_sym.rctrl"]     = L"右 ⌃";
    m["macinput.trigger_sym.ctrlalt"]   = L"⌃ + ⌥";
    m["macinput.deadkey.none"]          = L"不組合";
    m["macinput.deadkey.combine"]       = L"啟用結合符號輸入";
    m["gui.macinput.capslock_advantage"]= L"將 CapsLock 設為觸發鍵時，左手無須離開主鍵列即可輕鬆按下，且與 Windows、瀏覽器或 IDE 既有的 Alt/Ctrl 快速鍵完全不衝突；未與其他按鍵搭配時，單按或長按仍保留原本的 CapsLock 切換行為。";
    m["gui.macinput.chars.capslock_note"]= L"將 ⇪ 設為觸發鍵時，左手無須離開主鍵列即可輕鬆按下，且與既有的 ⌥/⌃ 快速鍵不衝突；單獨單按或長按時仍保留原本的 ⇪ 行為。";
    m["macinput.fallback.ctrl"]         = L"改用 Windows 單字移動/刪除 (Ctrl+←/→/BS/Del)";
    m["macinput.fallback.passthrough"]  = L"保留原始輸入 (原樣傳遞 觸發鍵 + ←/→/BS/Del)";
    m["gui.macinput.safety_title"]      = L"防作弊與遊戲自動保護及掛鉤即時解除";
    m["gui.macinput.safety_desc"]       = L"兩項功能預設皆為關閉。當兩者皆未啟用，或偵測到防作弊程式與受保護遊戲執行時，鍵盤掛鉤 (WH_KEYBOARD_LL) 會從系統中完全移除。";
    m["gui.macinput.tab.chars"]         = L"macOS 特殊字元快速鍵";
    m["gui.macinput.tab.subword"]       = L"macOS 風格子詞游標移動";
    m["gui.macinput.chars.title"]       = L"macOS ⌥ 特殊字元快速鍵 (94 種 · 依實體鍵位)";
    m["gui.macinput.chars.desc"]        = L"不受目前輸入法 (IME) 狀態影響，依實體鍵位直接輸入 macOS 特殊字元。5 個死鍵 (` · E · U · I · N) 可於「不組合」與「啟用結合符號輸入」間切換；取消勾選的項目會直接傳遞原始按鍵。";
    m["gui.macinput.chars.trigger_lbl"] = L"預設觸發鍵";
    m["gui.macinput.chars.deadkey_lbl"] = L"結合符號輸入方式";
    m["gui.macinput.kb_badge_kr106"]    = L"已偵測鍵盤：韓文 103/106 鍵 — 自動模式使用左 Alt (保留右側韓/英切換鍵)";
    m["gui.macinput.kb_badge_std"]      = L"已偵測鍵盤：標準鍵盤 — 自動模式使用兩側 Alt";
    m["gui.macinput.chars.kb_badge_kr106"] = L"已偵測鍵盤：韓文 103/106 鍵 (右側 ⌥ 位置為韓/英切換鍵)";
    m["gui.macinput.chars.kb_badge_std"]   = L"已偵測鍵盤：標準鍵盤 (兩側 ⌥ 皆可用)";
    m["gui.macinput.deadkey_note"]      = L"不組合：5 個死鍵 (%s+`、%s+E、%s+U、%s+I、%s+N) 不等待二次組合，直接輸出對應符號。";
    m["gui.macinput.deadkey_note_combine"] = L"結合已啟用：按下 %s+`、%s+E、%s+U、%s+I、%s+N 後再按母音或 N 即可組合輸入 (例：%s+E → e = é，⇧+E = É · 空白鍵 = 單獨符號 · ⌫/⎋ = 取消)。";
    m["gui.macinput.excl.title"]        = L"排除程式 (保留原始輸入)";
    m["gui.macinput.excl.desc"]         = L"當下方清單中的執行檔為目前使用中視窗時，不攔截按鍵並將原始輸入直接傳遞。";
    m["gui.macinput.excl.placeholder"]  = L"輸入處理程序名稱 (例如：code.exe, idea64.exe, windowsterminal.exe)";
    m["gui.macinput.excl.add_btn"]      = L"+ 新增";
    m["gui.macinput.excl.empty"]        = L"尚未設定排除程式。請於上方輸入框新增執行檔名稱 (.exe)。";
    m["gui.macinput.list.title"]        = L"macOS 特殊字元快速鍵清單 (可逐項啟用 / 停用)";
    m["gui.macinput.list.count"]        = L"已啟用：%zu / %zu 項 (未勾選項目將以原始「觸發鍵 + 按鍵」直接傳遞)";
    m["gui.macinput.list.search_placeholder"] = L"依按鍵、符號或名稱搜尋 (例如：蘋果、歐元、k、2、∞)...";
    m["gui.macinput.list.enable_all"]   = L"全部勾選";
    m["gui.macinput.list.disable_all"]  = L"全部取消";
    m["gui.macinput.list.layer1"]       = L"⌥ + 按鍵 (47 項)";
    m["gui.macinput.list.layer2"]       = L"⌥ + ⇧ + 按鍵 (47 項)";
    m["gui.macinput.list.layer1_fmt"]   = L"%s + 按鍵 (47 項)";
    m["gui.macinput.list.layer2_fmt"]   = L"%s + ⇧ + 按鍵 (47 項)";
    m["gui.macinput.list.deadkey_badge"]= L"不組合";
    m["gui.macinput.list.deadkey_combine_badge"] = L"結合符";
    m["gui.macinput.list.no_match"]     = L"找不到符合搜尋條件的快速鍵。";
    m["gui.macinput.subword.title"]     = L"macOS 風格子詞 (CamelCase + 符號) 游標移動";
    m["gui.macinput.subword.desc"]      = L"按下「觸發鍵 + ← / →」(同時按住 Shift 可選取範圍) 時，會依駝峰大小寫 (CamelCase)、縮寫 (XMLHttp)、數字、空白及特殊符號邊界逐段移動游標；按下「觸發鍵 + Backspace / Delete」可向前或向後刪除一個子詞。預設為關閉，執行防作弊/遊戲時自動暫停。";
    m["gui.macinput.subword.trigger_lbl"]   = L"子詞移動觸發鍵";
    m["gui.macinput.subword.fallback_lbl"]  = L"無法透過 UIA 讀取文字時的處理方式";
    m["gui.macinput.subword.fallback_desc"] = L"當焦點位於不支援 UI Automation 文字查詢的控制項 (自訂畫布、終端機、密碼欄位等) 時，選擇改用 Windows 預設單字移動/刪除 (Ctrl+←/→/Backspace/Delete)，或直接傳遞原始按鍵。(瀏覽器非編輯區域的上一頁/下一頁始終維持原始行為。)";
    m["gui.macinput.subword.example_title"] = L"子詞邊界範例與互動測試輸入框";
    m["gui.macinput.subword.example_stops"] = L"範例邊界：get|User|ID|_|v|2|.|cpp   ·   XML|Http|Request   ·   繁體|Test|123";
    m["gui.macinput.subword.test_default"]  = L"getUserID_v2.cpp XMLHttpRequest 繁體Test123 foo->bar";
    m["gui.macinput.btn_save_apply"]    = L"儲存並套用";
    m["gui.macinput.dirty_hint"]        = L"有未儲存的變更 — 請按一下 [儲存並套用] 使之生效。";
    m["gui.macinput.status_summary"]    = L"特殊字元快速鍵：%s (%zu/94)   ·   子詞移動：%s";
    m["gui.macinput.key_legend"]        = L"※ 按鍵符號對照：⇪ CapsLock · ⌥ Alt · ⌃ Ctrl · ⇧ Shift · ⌘ Win · ▤ Menu · ⌫ Backspace · ⎋ Esc";

    // Google Docs PNG fallback & VS Code / JetBrains IDE subword bridge localization
    m["gui.macinput.chars.gdocs_title"]    = L"Google Docs 拒收字元高解析度透明 PNG 自動貼上";
    m["gui.macinput.chars.gdocs_exp_badge"]= L"實驗性";
    m["gui.macinput.chars.gdocs_chk"]      = L"在 Google Docs 輸入遭拒收的特殊字元時自動貼上透明 PNG";
    m["gui.macinput.chars.gdocs_size_lbl"] = L"PNG 輸出解析度 (2ⁿ px)：";
    m["gui.macinput.chars.gdocs_desc"]     = L"針對 Google Docs 會封鎖或遺失的字元 ( 內建 BuildAppleLogoGlyph() 向量圖形及 ◊ · ﬁ · ﬂ · ˇ ˘ ˙ ˚ ˛ ˝)，自動比對目前文字色彩並以高解析度 2ⁿ (預設 2048px，即使放大至完整 A4 寬度依然銳利) 點陣化為透明 PNG，附上 Windows 11 剪貼簿歷程記錄排除旗標執行 ⌃+V 貼上，保留高解析度並自動縮放至目前字型大小，最後還原原本的剪貼簿內容。";
    m["gui.macinput.subword.ide_sync_note"]= L"變更觸發鍵並按一下 [儲存並套用] 後，已登錄的 VS Code 系列編輯器與 JetBrains IDE 按鍵對應也會自動同步更新為新的觸發鍵。";

    m["macinput.vscode.auto"]           = L"自動混合模式：已連結 VS Code 使用原生多游標橋接，未連結與 Electron/Monaco 應用程式自動使用 TSF 讀取 (建議)";
    m["macinput.vscode.keybindings"]    = L"選用 keybindings.json 原生 6 命令橋接";
    m["macinput.vscode.tsf"]            = L"saeot_hook64.dll 處理程序內 TSF (EditContext) 讀取";
    m["macinput.vscode.none"]           = L"不介入";
    m["gui.macinput.subword.vscode_title"]      = L"VS Code (Cursor · Windsurf · VSCodium 等) 與 Electron/Monaco 支援方式";
    m["gui.macinput.subword.vscode_desc_auto"]  = L"已登錄 keybindings.json 6 命令橋接的 VS Code 系列編輯器交由原生多游標命令處理；未登錄的 VS Code 及其他 Electron/Monaco 應用程式則自動透過 saeot_hook64.dll 處理程序內 TSF (EditContext) 讀取提供支援。";
    m["gui.macinput.subword.vscode_desc_kb"]    = L"僅於已登錄的 VS Code 系列編輯器使用 keybindings.json 的 6 項原生命令 (cursorWordPart*/deleteWordPart*)，100% 維持原生多游標移動與刪除體驗。";
    m["gui.macinput.subword.vscode_desc_tsf"]   = L"不修改 keybindings.json，而是透過 saeot_hook64.dll 處理程序內 TSF (EditContext) 讀取目前行文字與游標位置，以執行子詞移動與刪除。";
    m["gui.macinput.subword.vscode_desc_none"]  = L"在 VS Code 系列編輯器中完全不介入子詞移動與刪除，直接傳遞原始按鍵輸入。";
    m["gui.macinput.subword.vscode_status_hdr"] = L"keybindings.json 原生 6 命令登錄狀態";
    m["gui.macinput.subword.vscode_btn_install"]= L"登錄 6 項原生命令";
    m["gui.macinput.subword.vscode_btn_remove"] = L"解除登錄";
    m["gui.macinput.subword.btn_refresh"]       = L"重新整理狀態";
    m["gui.macinput.subword.vscode_none_found"] = L"未在 %APPDATA%\\(Code|Cursor|Windsurf|VSCodium)\\User 下偵測到已安裝的 VS Code 系列編輯器設定資料夾。";

    m["macinput.jetbrains.keymap"]      = L"選用 InDifferentHumpsMode 按鍵對應 (Keymap) 橋接";
    m["macinput.jetbrains.none"]        = L"不介入";
    m["gui.macinput.subword.jb_title"]          = L"JetBrains IDE (Rider · IntelliJ IDEA · PyCharm · WebStorm · CLion · Android Studio 等) 支援方式";
    m["gui.macinput.subword.jb_desc_keymap"]    = L"以非破壞性方式建立繼承目前使用中按鍵對應的子對應 ('saeot macOS Subword')，並登錄全部 6 項 InDifferentHumpsMode 動作。登錄後重新啟動 IDE 即可原生支援多游標操作。";
    m["gui.macinput.subword.jb_desc_none"]      = L"在 JetBrains IDE 中完全不介入子詞移動與刪除，直接傳遞原始按鍵輸入。";
    m["gui.macinput.subword.jb_status_hdr"]     = L"JetBrains InDifferentHumpsMode 按鍵對應狀態";
    m["gui.macinput.subword.jb_btn_install"]    = L"登錄 InDifferentHumpsMode 按鍵對應";
    m["gui.macinput.subword.jb_btn_remove"]     = L"解除登錄 (還原原按鍵對應)";
    m["gui.macinput.subword.jb_none_found"]     = L"未在 %APPDATA%\\JetBrains 或 %APPDATA%\\Google 下偵測到已安裝的 JetBrains IDE 或 Android Studio 設定資料夾。";

    // Developer & Development Info Card (General & Terms page)
    m["gui.gen.dev.title"]        = L"開發者與開發資訊";
    m["gui.gen.dev.subtitle"]     = L"saeot (새옷) 專案的開發者、開源儲存庫及核心技術架構資訊。";
    m["gui.gen.dev.lbl_author"]    = L"開發者";
    m["gui.gen.dev.lbl_copyright"] = L"版權";
    m["gui.gen.dev.lbl_license"]   = L"授權條款";
    m["gui.gen.dev.lbl_repo"]     = L"GitHub 儲存庫";
    m["gui.gen.dev.lbl_website"]  = L"官方網站";
    m["gui.gen.dev.lbl_build"]    = L"建置資訊";
    m["gui.gen.dev.lbl_ui_stack"] = L"UI 與語言";
    m["gui.gen.dev.lbl_engine"]   = L"核心引擎";
    m["gui.gen.dev.lbl_pipeline"] = L"算繪管線";
    m["gui.gen.dev.val_license"]  = L"MIT License (免費開源)";
    m["gui.gen.dev.btn_github"]   = L"開啟 GitHub 儲存庫";
    m["gui.gen.dev.btn_website"]  = L"開啟官方網站";
    m["gui.gen.dev.btn_issues"]   = L"回報問題與建議";
    m["gui.gen.dev.btn_copy"]     = L"複製開發資訊";

    // Explicit Option Footnotes
    m["gui.footnote.chromium_boost"]   = L"※ 重新啟動 Chromium 核心瀏覽器 (Chrome、Edge 等) 後生效。";
    m["gui.footnote.auto_gdi_scaling"] = L"※ 對新啟動的舊版應用程式與對話方塊立即生效 (已開啟的應用程式需重新啟動)。";
    m["gui.footnote.fontsub.rules"]    = L"※ 已掛鉤應用程式會立即或在重新啟動後生效；僅在舊版系統 FontSubstitutes 變更時建議重新啟動系統。";
    m["gui.footnote.fontsub.winui"]    = L"※ 字型大小變更會立即生效 (部分 Shell 介面建議重啟檔案總管或重新登入；支援 Firefox 分頁列/標題列縮放，Chrome 分頁列為 Chromium 固定 12px 設計)。舊版系統對話方塊字型取代 (FontSubstitutes) 建議於重新啟動系統後完全生效。";
    m["gui.footnote.fontsub.common"]   = L"※ 執行中的應用程式會立即或重新啟動後生效；若系統預設無襯線字型對應至舊版 FontSubstitutes，建議重新啟動系統以涵蓋未掛鉤系統對話方塊。";
    m["gui.footnote.mac.ide_restart"]  = L"※ 登錄或更新快速鍵對應後，需重新啟動對應的 IDE 才會生效。";
    m["gui.footnote.apply_to_tray"]    = L"※ 變更後立即套用於 saeot 設定視窗 (無需重新啟動或登出)。";
    m["gui.fontsub.saved_metrics_instant"] = L"✓ 已儲存並立即生效 (WindowMetrics 已更新 · 部分 Shell 介面於重啟檔案總管或重新登入後更新)";
    m["gui.fontsub.replaced_badge_tip"]         = L"已套用字型取代的項目 (建議重啟應用程式或系統以完全生效)";
    m["gui.fontsub.footnote.dirty"]             = L"有未儲存變更 · 請點擊 [儲存並套用]";
    m["gui.fontsub.footnote.reboot_rec"]        = L"標記項目建議重新啟動系統以完全生效 (已取代 %zu 項)";
    m["gui.fontsub.footnote.reboot_rec_restore"] = L"已還原預設 · 建議重新啟動系統以完全生效";
    m["gui.fontsub.footnote.active"]            = L"標記項目已啟用取代 (%zu 項 · 部分應用程式需重啟生效)";
    m["gui.fontsub.footnote.saved_instant"]     = L"標記項目已儲存並生效 (%zu 項 · 部分 Shell 需重新登入更新)";
    m["gui.fontsub.footnote.none"]              = L"目前無生效的字型取代";

    // Transparent NFD -> NFC Non-English Rendering & Clipboard Detection
    m["nfd.render.off"]              = L"關閉（依原始 NFD 顯示）";
    m["nfd.render.nfc_only"]         = L"開啟 · 顯示為 NFC（預設）";
    m["nfd.clip.off"]                = L"關閉";
    m["nfd.clip.notify"]             = L"偵測到時通知 · 點擊轉為 NFC（預設）";
    m["nfd.clip.auto"]               = L"自動將剪貼簿 NFD 轉為 NFC";
    m["gui.sec.nfd"]                 = L"NFD";
    m["gui.nfd.desc"]                = L"將韓文字母分解、日文組合濁音/半濁音、越南語及歐洲語言組合變音符號等 NFD 字串以 NFC 形態自然顯示，不修改原始檔案名稱或文字資料。";
    m["gui.lbl.nfd_render"]          = L"NFD → NFC 顯示方式";
    m["gui.footnote.nfd_render"]     = L"※ 即時生效。僅在算繪層合成顯示，不改動實際檔名與文字內容。";
    m["gui.lbl.nfd_clip"]            = L"剪貼簿 NFD 偵測與轉換";
    m["gui.footnote.nfd_clip"]       = L"※ 僅對文字複製生效，安全忽略檔案總管檔案複製（CF_HDROP）。";
    m["gui.nfd.test.header"]         = L"即時 NFC ↔ NFD 雙向編輯測試";
    m["gui.nfd.test.desc"]           = L"編輯 NFC 或 NFD 任一側時，另一側皆會即時同步。";
    m["gui.nfd.test.nfc_label"]      = L"NFC（組合形式）";
    m["gui.nfd.test.nfd_label"]      = L"NFD（分解形式）";
    m["gui.nfd.test.nfc_ph"]         = L"輸入或貼上 NFC 文字...";
    m["gui.nfd.test.nfd_ph"]         = L"輸入或貼上 NFD 文字...";
    m["gui.nfd.test.sample_ko"]      = L"韓語";
    m["gui.nfd.test.sample_ja"]      = L"日語";
    m["gui.nfd.test.sample_eu"]      = L"越南/歐洲";
    m["gui.nfd.test.sample_mix"]     = L"混合";
    m["gui.nfd.test.meta_nfc"]       = L"UTF-16: %zu 單元";
    m["gui.nfd.test.meta_nfd"]       = L"UTF-16: %zu 單元 · NFD %zu 處";
    m["menu.nfd_clip_normalize"]     = L"轉換剪貼簿 NFD → NFC（%zu 處 · \"%s\"）";
    m["balloon.nfd_clip.title"]      = L"剪貼簿偵測到 NFD 字串";
    m["balloon.nfd_clip.msg"]        = L"偵測到 %zu 處 NFD 分解字元（\"%s\"）。點擊此通知或從系統匣選單即可一鍵轉為 NFC。";
    m["balloon.nfd_clip_auto.title"] = L"剪貼簿 NFD → NFC 已自動轉換";
    m["balloon.nfd_clip_auto.msg"]   = L"已自動將 %zu 處 NFD 分解字元轉換為標準 NFC（\"%s\"）。";
    m["balloon.nfd_clip_done.title"] = L"剪貼簿已轉換為 NFC";
    m["balloon.nfd_clip_done.msg"]   = L"已將 %zu 處 NFD 分解字元轉為標準 NFC 並寫入剪貼簿（\"%s\"）。";

    // System Settings Tab
    m["gui.nav.system"]                  = L"系統設計設定";
    m["gui.sys.banner.title"]            = L"Windows 殼層圖示重疊設定";
    m["gui.sys.banner.desc"]             = L"依主要圖示尺寸隱藏捷徑箭頭與系統管理員盾牌圖示，或取代為不破壞圖示美感的極簡設計。";
    m["gui.sys.shortcut.title"]          = L"捷徑箭頭重疊圖示 (左下角 · Shell Icons\\29)";
    m["gui.sys.shortcut.desc"]           = L"依主要圖示尺寸隱藏 .lnk 捷徑左下角的大箭頭方塊，或取代為不遮擋原圖示的極簡設計。";
    m["gui.sys.shield.title"]            = L"系統管理員盾牌重疊圖示 (右下角 · Shell Icons\\77)";
    m["gui.sys.shield.desc"]             = L"依主要圖示尺寸隱藏系統管理員權限程式/捷徑右下角的大型 UAC 盾牌，或取代為精簡設計。";
    m["gui.sys.quick_all"]               = L"一鍵套用至全部尺寸：";
    m["gui.sys.preview.title"]           = L"各主要尺寸即時預覽 (與實際產生的多解析度 .ico 完全一致)";
    m["gui.sys.size.16"]                 = L"小圖示 (16–24 px)";
    m["gui.sys.size.32"]                 = L"中等圖示 (32–40 px)";
    m["gui.sys.size.48"]                 = L"大圖示 (48–64 px)";
    m["gui.sys.size.96"]                 = L"超大圖示 (96–256 px)";
    m["gui.sys.size.16_short"]           = L"16 px";
    m["gui.sys.size.32_short"]           = L"32 px";
    m["gui.sys.size.48_short"]           = L"48 px";
    m["gui.sys.size.96_short"]           = L"96 px+";
    m["gui.sys.style.default"]           = L"Windows 預設";
    m["gui.sys.style.hidden"]            = L"隱藏 (不顯示)";
    m["gui.sys.style.shortcut.minimal"]  = L"極簡角落箭頭";
    m["gui.sys.style.shortcut.badge"]    = L"極簡霧面徽章";
    m["gui.sys.style.shortcut.dot"]      = L"超極簡角落圓點";
    m["gui.sys.style.shield.minimal"]    = L"迷你單色盾牌";
    m["gui.sys.style.shield.badge"]      = L"迷你玻璃彩色盾牌";
    m["gui.sys.style.shield.dot"]        = L"超極簡權限圓點";
    m["gui.sys.style.custom"]            = L"自訂 .ico 檔案";
    m["gui.sys.custom_ico.lbl"]          = L"自訂 .ico 路徑：";
    m["gui.sys.custom_ico.placeholder"]  = L"例如：C:\\Icons\\my_overlay.ico (留空則使用 Windows 預設)";
    m["gui.sys.custom_ico.browse"]       = L"瀏覽...";
    m["gui.sys.footnote"]                = L"※ 按一下 [套用並重啟檔案總管] 無需重新開機，約 2 秒即可立即生效。若不重啟檔案總管，將於重新登入或重新開機後生效。將所有尺寸還原為「Windows 預設」即可乾淨復原原始登錄檔。";
    m["gui.sys.btn.save_apply"]          = L"儲存並套用";
    m["gui.sys.btn.apply_restart_exp"]   = L"套用並重啟檔案總管 (立即生效)";
    m["gui.sys.btn.reset_default"]       = L"還原為 Windows 預設";
    m["gui.sys.status.clean"]            = L"與已儲存設定一致。";
    m["gui.sys.status.dirty"]            = L"有未儲存的變更 — 請按一下下方按鈕套用。";
    m["gui.sys.status.applied"]          = L"✓ 已套用 — 重啟檔案總管或重新登入後圖示將更新。";
    m["gui.sys.status.applied_restarted"]= L"✓ 已套用並重新整理檔案總管圖示快取 (免重新開機，已立即生效)";
    m["gui.sys.status.reset"]            = L"✓ 已還原為 Windows 原生圖示重疊樣式。";
    m["gui.sys.status.need_admin"]       = L"⚠ 修改 HKLM Shell Icons 需要系統管理員權限。";
    m["gui.sys.status.failed"]           = L"✗ 產生或套用圖示檔案失敗。";
    m["gui.sys.status.restarting"]       = L"正在清理圖示快取並重新啟動檔案總管...";
    m["balloon.sysicons_saved.title"]    = L"saeot — 系統圖示";
    m["balloon.sysicons_saved.msg"]      = L"已套用捷徑箭頭與系統管理員盾牌重疊圖示設定。";
    m["balloon.sysicons_saved.msg_restarted"] = L"已清理圖示快取並重啟檔案總管，變更已立即生效。";

    // Rendering & Compatibility Sub-Tabs (Exclusion List)
    m["gui.rend.tab.rendering"]          = L"算繪";
    m["gui.rend.tab.compat"]             = L"相容性";
    m["gui.compat.title"]                = L"算繪例外清單";
    m["gui.compat.desc"]                 = L"清單中已啟用的程式會略過 saeot 字型算繪。關閉左側開關可在保留項目的同時暫時恢復算繪。";
    m["gui.compat.add_placeholder"]      = L"輸入執行檔名稱或路徑 (例如：app.exe)";
    m["gui.compat.comment_placeholder"]  = L"簡短備註（選填 · 例如：介面排版異常、內部工具）";
    m["gui.compat.btn.browse"]           = L"瀏覽...";
    m["gui.compat.btn.add"]              = L"新增";
    m["gui.compat.btn.remove"]           = L"移除";
    m["gui.compat.search_placeholder"]   = L"搜尋例外清單 (例如：exe 名稱、備註、分類)...";
    m["gui.compat.summary_fmt"]          = L"使用者例外 %zu 項 (已啟用 %zu 項) · 預設例外 %zu 項";
    m["gui.compat.sec.user"]             = L"使用者自訂例外程式";
    m["gui.compat.user_empty"]           = L"尚未新增使用者例外。請在上方輸入執行檔名稱 (.exe) 或瀏覽新增。";
    m["gui.compat.sec.builtin"]          = L"預設相容性例外程式";
    m["gui.compat.builtin_badge"]        = L"預設例外 · 不可編輯";
    m["gui.compat.builtin_note"]         = L"為確保系統穩定、安全軟體與防作弊相容性，以下程式預設排除於 saeot 算繪之外。";
    m["gui.compat.no_match"]             = L"找不到符合搜尋條件的例外程式。";
    m["gui.compat.toggle_tip"]           = L"保留於清單中並切換此項目的例外啟用／停用狀態。";
    m["gui.compat.state.active"]         = L"例外套用中";
    m["gui.compat.state.inactive"]       = L"已停用";
    m["gui.compat.locked_label"]         = L"不可編輯";
    m["gui.compat.locked_tip"]           = L"為確保相容性與系統安全，此預設項目始終排除且不可編輯。";
    m["gui.compat.cat.system"]           = L"OS 核心";
    m["gui.compat.cat.security"]         = L"安全 · 防作弊";
    m["gui.compat.cat.gpu"]              = L"GPU 背景服務";
    m["gui.compat.cat.cli"]              = L"CLI · 背景程序";
    m["gui.compat.cat.saeot"]            = L"saeot 內部";
    m["gui.compat.msg.invalid"]          = L"請輸入有效的執行檔名稱 (例如：app.exe)。";
    m["gui.compat.msg.already_builtin"]  = L"「%s」已包含在預設相容性例外清單中。";
    m["gui.compat.msg.duplicate"]        = L"「%s」已於使用者例外清單中啟用。";
    m["gui.compat.msg.added"]            = L"已將「%s」新增至算繪例外清單並套用。";
    m["gui.compat.msg.removed"]          = L"已將「%s」自算繪例外清單移除。";
    m["gui.compat.msg.enabled"]          = L"已啟用「%s」的算繪例外。";
    m["gui.compat.msg.disabled"]         = L"已停用「%s」的算繪例外 (保留於清單中)。";
    m["gui.compat.msg.comment_updated"]  = L"已更新「%s」的備註。";

    // macOS Keyboard Input Top Tabs & Compatibility Exclusion List
    m["gui.macinput.top.main"]                     = L"macOS 風格鍵盤輸入";
    m["gui.macinput.top.compat"]                   = L"相容性";
    m["gui.macinput.compat.title"]                 = L"macOS 鍵盤輸入例外清單";
    m["gui.macinput.compat.desc"]                  = L"當清單中已啟用的程式處於作用中視窗時，會略過 macOS 特殊字元快速鍵或子詞游標移動並直接傳遞原始按鍵。關閉左側開關可在保留項目的同時暫時恢復支援。";
    m["gui.macinput.compat.comment_placeholder"]   = L"簡短備註（選填 · 例如：快速鍵衝突、遠端桌面）";
    m["gui.macinput.compat.target_lbl"]            = L"套用範圍";
    m["gui.macinput.compat.target.both"]           = L"全部 (特殊字元 + 子詞)";
    m["gui.macinput.compat.target.chars"]          = L"僅 macOS 特殊字元快速鍵";
    m["gui.macinput.compat.target.subword"]        = L"僅 macOS 風格子詞游標移動";
    m["gui.macinput.compat.summary_fmt"]           = L"特殊字元 %zu 項 (已啟用 %zu 項) · 子詞 %zu 項 (已啟用 %zu 項) · 預設例外 %zu 項";
    m["gui.macinput.compat.sec.chars"]             = L"macOS 特殊字元快速鍵例外程式";
    m["gui.macinput.compat.chars_empty"]           = L"尚未新增特殊字元快速鍵例外。請在上方輸入執行檔名稱 (.exe) 或瀏覽新增。";
    m["gui.macinput.compat.sec.subword"]           = L"macOS 風格子詞游標移動例外程式";
    m["gui.macinput.compat.subword_empty"]         = L"尚未新增子詞游標移動例外。請在上方輸入執行檔名稱 (.exe) 或瀏覽新增。";
    m["gui.macinput.compat.builtin_note"]          = L"為避免防作弊誤判並維持遊戲相容性，以下程式與規則預設會自動排除於 macOS 鍵盤輸入掛鉤之外。";
    m["gui.macinput.compat.cat.active_ac"]         = L"防作弊 · 即時解除";
    m["gui.macinput.compat.cat.idle_ac"]           = L"防作弊常駐服務";
    m["gui.macinput.compat.cat.game_auto"]         = L"遊戲自動偵測";
    m["gui.macinput.compat.msg.added"]             = L"已將「%s」新增至 macOS 鍵盤輸入例外清單並套用。";
    m["gui.macinput.compat.msg.removed"]           = L"已將「%s」自 macOS 鍵盤輸入例外清單移除。";
    m["gui.macinput.compat.msg.enabled"]           = L"已啟用「%s」的 macOS 鍵盤輸入例外。";
    m["gui.macinput.compat.msg.disabled"]          = L"已停用「%s」的 macOS 鍵盤輸入例外 (保留於清單中)。";
    m["gui.macinput.compat.msg.duplicate"]         = L"「%s」已於所選例外清單中啟用。";
    m["gui.macinput.compat.msg.already_builtin"]   = L"「%s」已包含在預設相容性例外 (防作弊與遊戲保護) 中。";
    m["gui.macinput.compat.msg.comment_updated"]   = L"已更新「%s」的備註。";

    // Install / Update Completion Restart Recommendation Dialog
    m["gui.rst.setup_title_install"] = L"saeot 安裝完成";
    m["gui.rst.setup_title_upgrade"] = L"saeot 更新完成";
    m["gui.rst.setup_hdr_install"]   = L"v%s 安裝已完成 — 建議重新啟動系統";
    m["gui.rst.setup_hdr_upgrade"]   = L"已更新至 v%s — 建議重新啟動系統";
    m["gui.rst.setup_hooked_hdr"]    = L"仍在使用舊版本的執行中處理程序 (%zu 個)：";
    m["gui.rst.recommend_title"]     = L"建議重新啟動系統";
    m["gui.rst.recommend_msg"]       = L"為確保所有執行中的應用程式、系統介面、Shell 圖示覆蓋與字型快取完整套用，建議重新啟動 Windows。";
    m["gui.rst.explorer_hint"]       = L"若暫時不便重新開機，可選擇「重新啟動 Explorer」立即更新工作列與桌面，或選擇「稍後」於方便時重啟。";
    m["gui.rst.btn_restart_sys"]     = L"重新啟動系統";
    m["gui.rst.btn_restart_exp"]     = L"重新啟動 Explorer";
    m["gui.rst.btn_later"]           = L"稍後";
    m["gui.rst.err_restart_sys"]     = L"無法啟動系統重新啟動，請由開始功能表手動重新啟動。";
    m["gui.rst.msg_restarting_exp"]  = L"正在安全重新啟動 Windows 檔案總管 (Explorer)...";
    m["gui.rst.msg_restarted_exp"]   = L"已重新啟動 Windows 檔案總管並更新 Shell 與圖示快取。";
    m["gui.rst.err_restart_exp"]     = L"重新啟動 Explorer 失敗，請於方便時重新啟動 Windows。";

    // Diagnostics Connected Sub-Tabs (Logs | Performance Monitor)
    m["gui.diag.tab.logs"]                 = L"記錄";
    m["gui.diag.tab.perf"]                 = L"效能";
    m["gui.perf.banner.title"]             = L"saeot 資源與效能即時監控";
    m["gui.perf.banner.sub"]               = L"僅隔離統計 saeot 核心處理程序 (服務/系統匣) 與掛鉤應用程式內 saeot 算繪邏輯使用的資源，而非整機總量。";
    m["gui.perf.state.live"]               = L"即時採樣中 · 1秒";
    m["gui.perf.state.paused"]             = L"已暫停";
    m["gui.perf.btn.pause"]                = L"暫停";
    m["gui.perf.btn.resume"]               = L"繼續";
    m["gui.perf.btn.refresh"]              = L"立即更新";
    m["gui.perf.specs.title"]              = L"系統規格與 saeot 引擎組態";
    m["gui.perf.specs.cpu"]                = L"處理器 (CPU)";
    m["gui.perf.specs.gpu"]                = L"顯示卡 (GPU)";
    m["gui.perf.specs.ram"]                = L"系統記憶體 (RAM)";
    m["gui.perf.specs.ram_avail"]          = L"可用";
    m["gui.perf.specs.os"]                 = L"作業系統";
    m["gui.perf.specs.disp"]               = L"顯示器組態";
    m["gui.perf.specs.disp_count"]         = L"已連接 %zu 台";
    m["gui.perf.specs.disp_primary"]       = L", 主螢幕";
    m["gui.perf.specs.saeot"]              = L"saeot 引擎規格";
    m["gui.perf.specs.cache_cap"]          = L"單一處理程序字形快取上限 %zu 筆";
    m["gui.perf.chart.mem_title"]          = L"saeot 記憶體佔用率與變化率";
    m["gui.perf.chart.mem_leg_share"]      = L"saeot 記憶體佔比 (%)";
    m["gui.perf.chart.mem_leg_delta"]      = L"記憶體變化率 (Δ KB/s)";
    m["gui.perf.chart.io_title"]           = L"saeot I/O 速率與變化率";
    m["gui.perf.chart.io_leg_rate"]        = L"saeot I/O 傳輸量 (KB/s)";
    m["gui.perf.chart.io_leg_delta"]       = L"I/O 變化率 (Δ KB/s)";
    m["gui.perf.chart.cpugpu_title"]       = L"saeot CPU 與 GPU 使用率";
    m["gui.perf.chart.cpu_leg"]            = L"saeot CPU 使用率 (%)";
    m["gui.perf.chart.gpu_leg"]            = L"saeot GPU 使用率 (%)";
    m["gui.perf.chart.window_60s"]         = L"最近 60 秒";
    m["gui.perf.mem_sub"]                  = L"核心處理程序 %.1f MB · 掛鉤字形快取 %.1f MB";
    m["gui.perf.io_sub"]                   = L"核心讀寫 %.1f KB/s · 掛鉤字型/鏡像 I/O %.1f KB/s";
    m["gui.perf.cpugpu_sub"]               = L"CPU (核心 %.2f%% + 掛鉤邏輯 %.2f%%) · GPU (核心 %.2f%% + 掛鉤管線 %.2f%% · 視訊記憶體 %.1f MB) · 快取命中 %.1f%% · 算繪 %.0f/s";
    m["gui.perf.procs.title"]              = L"saeot 處理程序";
    m["gui.perf.procs.sub"]                = L"目前執行中的 saeot 相關處理程序之即時 CPU、GPU、記憶體與 I/O 使用量。";
    m["gui.perf.procs.summary"]            = L"執行中 %zu 個";
    m["gui.perf.procs.summary_short"]      = L"核心 %zu · 掛鉤 %zu 個";
    m["gui.perf.procs.search_placeholder"] = L"依處理程序名稱、PID、角色或視窗標題篩選...";
    m["gui.perf.procs.col_proc"]           = L"處理程序";
    m["gui.perf.procs.col_pid"]            = L"PID";
    m["gui.perf.procs.col_arch"]           = L"架構";
    m["gui.perf.procs.col_mode"]           = L"角色";
    m["gui.perf.procs.col_cpu"]            = L"saeot CPU";
    m["gui.perf.procs.col_gpu"]            = L"saeot GPU";
    m["gui.perf.procs.col_mem"]            = L"saeot 記憶體";
    m["gui.perf.procs.col_io"]             = L"saeot I/O";
    m["gui.perf.procs.col_title"]          = L"視窗標題";
    m["gui.perf.procs.empty"]              = L"目前尚未偵測到 saeot 相關處理程序。";
    m["gui.perf.procs.no_match"]           = L"沒有符合篩選條件的處理程序。";
    m["gui.perf.procs.tip_host_ram"]       = L"宿主處理程序總工作集";
    m["gui.perf.procs.tip_hit_rate"]       = L"字形快取命中率";
    m["gui.perf.role.svc"]                 = L"背景服務";
    m["gui.perf.role.tray"]                = L"系統匣 · 設定介面";
    m["gui.perf.role.helper32"]            = L"32 位元 WoW64 輔助";
    m["gui.perf.role.cli"]                 = L"CLI 工具";
    m["gui.perf.role.setup"]               = L"安裝 · 更新程式";
    m["gui.perf.mode.core"]                = L"saeot 核心";
    m["gui.perf.mode.full"]                = L"完整掛鉤";
    m["gui.perf.mode.shell_xaml"]          = L"Shell XAML 安全";
    m["gui.perf.mode.safe_font"]           = L"安全僅字型";
    m["gui.perf.mode.office_c2r"]          = L"Office C2R";
    m["gui.perf.mode.console"]             = L"主控台相容";
    m["gui.perf.mode.ext_ft"]              = L"外部 FreeType";
    m["gui.perf.mode.self_tray"]           = L"設定介面本身";
    m["gui.perf.mode.hooked"]              = L"已掛鉤";

    // Error Notification Dedup, Silent Mode, Red Tray Alert Badge & Diag Quick-Exclude
    m["tray.tip.error_suffix"]             = L"⚠ %zu 筆錯誤";
    m["menu.diag_errors"]                  = L"⚠ 檢視錯誤記錄 (%zu)...";
    m["gui.chk.error_notifications"]       = L"發生錯誤時顯示 Windows 系統通知";
    m["gui.footnote.error_notifications"]  = L"※ 相同類型的錯誤依處理程序種類最多通知一次。關閉後將不再彈出系統通知，僅在系統匣圖示上以紅色驚嘆號(!)徽章提示。";
    m["gui.diag.col_action"]               = L"快速操作";
    m["gui.diag.btn_quick_exclude"]        = L"加入排除清單";
    m["gui.diag.btn_excluded_done"]        = L"已加入排除";
    m["gui.diag.action_taken"]             = L"已採取措施";
    m["gui.diag.tip_quick_exclude"]        = L"立即將「%s」同時加入 saeot 算繪排除清單與 macOS 快速鍵排除清單。";
    m["gui.diag.tip_excluded_done"]        = L"「%s」已存在於 saeot 算繪與 macOS 快速鍵排除清單中。";
    m["gui.diag.exclude_comment_fmt"]      = L"從錯誤記錄加入 (%s)";
    m["gui.diag.exclude_comment_default"]  = L"從錯誤記錄加入";
    m["gui.diag.msg_excluded_both"]        = L"已將「%s」同時加入 saeot 算繪與 macOS 快速鍵排除清單並立即套用。";
    m["gui.diag.msg_already_excluded"]     = L"「%s」已同時存在於兩個排除清單中。";
    m["gui.diag.msg_exclude_failed"]       = L"儲存排除清單失敗，請稍後再試。";

    // Snake Mini-Game
    m["gui.nav.snake"]                     = L"貪吃蛇";
    m["gui.snake.highscores.title"]        = L"貪吃蛇最高紀錄";
    m["gui.snake.btn.challenge"]           = L"挑戰";
    m["gui.snake.col.score"]               = L"獲得分數";
    m["gui.snake.col.stage"]               = L"到達關卡";
    m["gui.snake.col.date"]                = L"記錄日期";
    m["gui.snake.highscores.empty"]        = L"尚無紀錄。點擊 [挑戰] 按鈕開始 1,000 關貪吃蛇挑戰。";
    m["gui.snake.page.title"]              = L"貪吃蛇";
    m["gui.snake.page.desc"]               = L"僅憑 1 條生命挑戰不間斷的 1,000 個激進遞進關卡。網格規模隨難度動態擴展，畫面從次像素風格逐漸演變為柔和的 Saeot 算繪風格。";
    m["gui.snake.hud.stage"]               = L"關卡 %d / %d";
    m["gui.snake.hud.score"]               = L"分數 %d";
    m["gui.snake.hud.food"]                = L"目標 %d / %d";
    m["gui.snake.hud.grid"]                = L"網格 %d×%d";
    m["gui.snake.hud.lives"]               = L"生命 %d";
    m["gui.snake.hud.style"]               = L"次像素 → Saeot %d%%";
    m["gui.snake.banner.grid_up"]          = L"網格擴展 %d×%d";
    m["gui.snake.btn.start"]               = L"開始";
    m["gui.snake.btn.pause"]               = L"暫停";
    m["gui.snake.btn.resume"]              = L"繼續";
    m["gui.snake.btn.restart"]             = L"重新開始";
    m["gui.snake.btn.quit"]                = L"結束遊戲";
    m["gui.snake.overlay.ready_title"]     = L"準備就緒";
    m["gui.snake.overlay.ready_sub"]       = L"按方向鍵(↑↓←→) 或 WASD 開始 · Space / P 暫停 · 僅 1 條生命。";
    m["gui.snake.overlay.paused_title"]    = L"已暫停";
    m["gui.snake.overlay.paused_sub"]      = L"按 Space 或點擊 [繼續] 恢復遊戲。";
    m["gui.snake.overlay.clear_title"]     = L"第 %d 關通關！";
    m["gui.snake.overlay.clear_sub"]       = L"正在進入下一關...";
    m["gui.snake.overlay.gameover_title"]  = L"遊戲結束";
    m["gui.snake.overlay.gameover_sub"]    = L"最終分數 %d · 到達關卡 %d / 1000";
    m["gui.snake.overlay.victory_title"]   = L"全部 1,000 關完美通關！";
    m["gui.snake.overlay.victory_sub"]     = L"最終分數 %d · Saeot 算繪達成！";
    m["gui.snake.overlay.new_record"]      = L"★ 已載入貪吃蛇最高紀錄 Top 10！";
    m["gui.snake.controls_hint"]           = L"操作: ↑ ↓ ← → 或 W A S D · 暫停: Space / P · 為確保公平，採用固定 4:3 比例 (20×15 → 48×36 動態網格) 顯示。";
}

} // namespace saeot::i18n
