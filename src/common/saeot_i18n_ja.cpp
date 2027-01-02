#include "saeot_shared.h"

#include <string>
#include <unordered_map>

namespace saeot::i18n {

void PopulateBuiltInJapanese(std::unordered_map<std::string, std::wstring>& m) {
    m["app.name"]               = L"saeot (새옷)";
    m["app.title"]              = L"Saeot — macOS フォントエンジン";
    m["app.title.active"]       = L"Saeot [有効 · %s]";
    m["app.title.inactive"]     = L"Saeot [一時停止 · Windows 標準]";
    m["app.title.stopped"]      = L"Saeot [エンジン停止中]";
    m["lang.auto"]              = L"自動 (システム言語)";
    m["theme.auto"]             = L"システム設定に従う";
    m["theme.light"]            = L"ライト (Light)";
    m["theme.dark"]             = L"ダーク (Dark)";
    m["theme.short.light"]      = L"ライト";
    m["theme.short.dark"]       = L"ダーク";

    // Presets
    m["preset.classic_grayscale"] = L"macOS Classic Grayscale (既定 · 推奨)";
    m["preset.sequoia"]           = L"macOS Sequoia (バランス)";
    m["preset.light"]             = L"macOS Light (4K/HiDPI · 鮮明)";
    m["preset.strong"]            = L"macOS Strong (FHD · 濃いめ)";
    m["preset.classic"]           = L"macOS Classic (Light LCD)";
    m["preset.custom"]            = L"カスタム (Custom)";

    // Pixel modes
    m["pixel.grayscale"]        = L"グレースケール (Grayscale · 推奨)";
    m["pixel.rgb"]              = L"サブピクセル LCD (RGB)";
    m["pixel.bgr"]              = L"サブピクセル LCD (BGR)";
    m["pixel.aliased"]          = L"エイリアス 1-bit (ドットくっきり)";
    m["pixel.native"]           = L"Windows 標準 (バイパス)";

    // Hinting
    m["hinting.none"]           = L"なし (macOS ノンヒンティング · 推奨)";
    m["hinting.light"]          = L"弱 (Light · 垂直グリッド整列)";
    m["hinting.normal"]         = L"標準 (Normal · ピクセル整列)";

    // Subpixel positioning
    m["subpixel.1"]             = L"1px (整数ピクセルスナップ)";
    m["subpixel.2"]             = L"1/2px (2 段階)";
    m["subpixel.4"]             = L"1/4px (macOS 標準・推奨)";
    m["subpixel.8"]             = L"1/8px (超精密)";

    // LCD filter
    m["lcdfilter.light"]        = L"弱 (Light · 推奨)";
    m["lcdfilter.default"]      = L"標準 (Default · 5 タップバランス)";
    m["lcdfilter.none"]         = L"なし (None · 未処理サブピクセル)";

    // Chromium CIG boost scope
    m["chromium_boost.off"]     = L"オフ (標準バランス)";
    m["chromium_boost.hanja"]   = L"漢字のみ鮮明化";
    m["chromium_boost.all"]     = L"すべての文字を濃く (グローバルガンマ)";

    // Update channels
    m["channel.release"]        = L"安定版 (Release)";
    m["channel.beta"]           = L"ベータ版 (Beta · プレリリース)";
    m["channel.short.release"]  = L"Release";
    m["channel.short.beta"]     = L"Beta";
    m["channel.kind.release"]   = L"安定版";
    m["channel.kind.beta"]      = L"ベータ版";

    // Tray tips & balloons
    m["tray.tip.active"]        = L"saeot ● 有効 (%s) | %s";
    m["tray.tip.inactive"]      = L"saeot ○ 一時停止中 — Windows 標準フォント";
    m["tray.tip.stopped"]       = L"saeot ⚠ 停止中 — 右クリックまたはダブルクリックで設定を開く";
    m["tray.priv.admin"]        = L"管理者";
    m["tray.priv.user"]         = L"標準ユーザー";
    m["tray.priv.admin_full"]   = L"管理者 (全 UI 適用)";
    m["tray.priv.user_short"]   = L"標準ユーザー";

    m["app.toast.brand"]        = L"Saeot";
    m["balloon.active.title"]   = L"有効になりました";
    m["balloon.active.admin"]   = L"管理者権限により、すべての Windows 11 UI に macOS フォントが適用されています。";
    m["balloon.active.user"]    = L"標準ユーザー権限で実行中です。WinUI/UWP や管理者アプリを含む全 UI に適用するには管理者権限での実行を推奨します。";
    m["balloon.svc_fail.title"] = L"バックグラウンドエンジンを起動できません";
    m["balloon.svc_fail.msg"]   = L"saeot_svc.exe の起動を確認できませんでした。インストールフォルダーと権限状態を確認してください。";
    m["balloon.off.title"]      = L"一時停止中 (Windows 標準)";
    m["balloon.off.msg"]        = L"Windows 標準フォントに切り替えました。設定画面からいつでも再度有効にできます。";
    m["balloon.kill.title"]     = L"緊急復元が完了しました";
    m["balloon.kill.msg"]       = L"直ちに Windows 標準フォントへ復元しました。設定画面からいつでも再度有効にできます。";
    m["balloon.stop_all.title"] = L"完全に終了しました";
    m["balloon.stop_all.msg"]   = L"バックグラウンドエンジンとトレイをすべて終了し、Windows 標準フォントへ復元しました。再度使用する場合は saeot を起動してください。";
    m["balloon.exit_tray.title"]= L"トレイアイコンを閉じました";
    m["balloon.exit_tray.msg"]  = L"トレイアイコンのみを閉じました。バックグラウンドフォントエンジンは引き続き動作しています。設定を開くには saeot を再起動してください。";
    m["balloon.reset.title"]    = L"初期設定にリセットしました";
    m["balloon.reset.msg"]      = L"すべてのフォント・ピクセルレンダリング設定を初期値 (macOS Classic Grayscale) に復元しました。";
    m["balloon.saved.title"]    = L"設定を保存して適用しました";
    m["balloon.saved.msg"]      = L"レンダリングスタイル設定を保存・適用しました。すでに実行中のアプリは、再起動またはシステムを再起動すると完全に反映されます。";
    m["balloon.fontsub_saved.title"]   = L"フォント置換設定を保存して適用しました";
    m["balloon.fontsub_saved.msg_on"]  = L"フォント置換設定を適用しました (共通スタイル: %s、ルール: %zu件)。完全に反映するには実行中のアプリやシステムの再起動をおすすめします。";
    m["balloon.fontsub_saved.msg_on_v2"] = L"フォント置換設定を適用しました (Windows UI: %s、共通スタイル: %s、グループ別ルール: %zu件)。完全に反映するには実行中のアプリやシステムの再起動をおすすめします。";
    m["balloon.fontsub_saved.msg_on_v3"] = L"フォント置換設定を適用しました (グループ別ルール: %s %zu件、Windows UI: %s、共通スタイル: %s)。完全に反映するには実行中のアプリやシステムの再起動をおすすめします。";
    m["balloon.fontsub_saved.msg_off"] = L"フォント置換設定を無効にして保存しました。すでに実行中のアプリを既定フォントへ完全に戻すには、アプリやシステムの再起動をおすすめします。";
    m["balloon.fontsub_reboot.title"]  = L"システムの再起動を推奨";
    m["balloon.fontsub_reboot.msg"]    = L"レガシー Windows UI システムフォント設定 (%s) を保存しました。Windows 起動時に読み込まれる領域のため、完全に反映するにはシステムを再起動することをおすすめします。";
    m["balloon.fontsub_reboot.msg_restore"] = L"レガシー Windows UI システムフォント設定 (%s) を初期値に復元しました。システムを再起動すると完全に元の状態に戻ります。";
    m["balloon.ebdt_refreshed.title"] = L"EBDT ミラーキャッシュを更新しました";
    m["balloon.ebdt_refreshed.msg"]   = L"インストール済みのシステム EBDT フォントミラー %zu/%zu 件を最新状態に再生成・検証しました。";
    m["balloon.diag.title"]           = L"互換性の問題を検出しました";
    m["balloon.diag.msg"]             = L"'%s' でレンダリング／フック失敗 (%s) が記録されました。設定画面の [診断・ログ] タブで確認してください。";

    // Tray Menu (kept intentionally compact so popup menu stays narrow and sleek)
    m["menu.status.active"]     = L"● 有効: %s";
    m["menu.status.inactive"]   = L"○ 一時停止 (Windows 標準)";
    m["menu.status.stopped"]    = L"⚠ エンジン停止中";
    m["menu.toggle.off"]        = L"saeot を一時停止";
    m["menu.toggle.on"]         = L"saeot を有効にする (macOS)";
    m["menu.open_settings"]     = L"設定";
    m["menu.update"]            = L"アップデートを確認...";
    m["menu.update_avail"]      = L"アップデート (v%s)...";
    m["menu.install_release"]   = L"正式版をインストール (v%s)...";
    m["menu.diag"]              = L"診断ログ...";
    m["menu.diag_alert"]        = L"▲ 診断エラー (%zu件)...";
    m["menu.terms"]             = L"利用規約...";
    m["menu.style"]             = L"スタイル";
    m["menu.pixel"]             = L"ピクセルモード";
    m["menu.reset"]             = L"初期設定に戻す";
    m["menu.emergency"]         = L"緊急復元 (Ctrl+Alt+Shift+F12)";
    m["menu.stop_all"]          = L"saeot を完全終了";
    m["menu.exit_tray"]         = L"トレイのみ閉じる (エンジン維持)";

    // GUI Control Panel
    m["gui.banner.active"]      = L"saeot macOS フォントレンダリング有効";
    m["gui.banner.version"]     = L"v%s · Release";
    m["gui.banner.version_beta"]= L"v%s · Beta";
    m["gui.banner.inactive"]    = L"一時停止中 — Windows 標準フォントを使用中";
    m["gui.banner.stopped"]     = L"バックグラウンドエンジン停止中 — 上部の [エンジンを起動して saeot を有効にする] を押して開始してください";
    m["gui.sub.active"]         = L"ピクセル: %s   |   権限: %s   |   適用アプリ: %ld件";
    m["gui.sub.inactive"]       = L"エンジン待機中 (%s)   |   いつでも 0.001 秒で即時切替可能";
    m["gui.sub.stopped"]        = L"タスクバー・WinUI・管理者アプリを含む全 UI へ適用するには、公式インストーラーまたは管理者での 'saeot_cli install' を推奨します。";
    m["gui.install.verified"]   = L"インストール状態: ✓ 正規インストールパスから実行中 (%s)";
    m["gui.install.svc_mismatch"] = L"インストール状態: ⚠ バックグラウンドエンジンがインストール外パス (%s) から実行中 — 公式パス: %s";
    m["gui.install.mismatch"]   = L"インストール状態: ⚠ インストール外パス (%s) から実行中 — 公式パス: %s";
    m["gui.install.portable"]   = L"インストール状態: ○ 未インストール (ポータブル／ビルド) パスで実行中 (%s) — 公式インストーラーでの導入を推奨";
    m["gui.preview.title"]      = L"saeot リアルタイムプレビュー (ライト / ダーク + ピクセル設定反映)";
    m["gui.lbl.style"]          = L"レンダリングスタイル:";
    m["gui.lbl.pixel"]          = L"ピクセルモード:";
    m["gui.lbl.hinting"]        = L"ヒンティング (整列):";
    m["gui.lbl.subpixel"]       = L"サブピクセル位置:";
    m["gui.lbl.lcdfilter"]      = L"LCD フィルター:";
    m["gui.lbl.language"]       = L"言語 (Language):";
    m["gui.lbl.theme"]          = L"UI テーマ:";
    m["gui.lbl.chromium_boost"] = L"Chromium ブースト:";
    m["gui.lbl.update_channel"] = L"アップデートチャンネル";
    m["gui.upd.channel_desc"]   = L"安定版 (Release) は最新の正式リリースのみをインストールします (ベータから最新正式版への切替を含む)。ベータ版 (Beta) は正式版・ベータ版を通じて最も新しいバージョンへ更新します。";
    m["gui.chk.color_emoji"]    = L"カラー絵文字を有効にする";
    m["gui.chk.titlebar_emoji"] = L"レガシータイトルバーのカラー絵文字";
    m["gui.chk.ignore_ebdt"]    = L"EBDT 埋め込みビットマップを無視 (アウトライン)";
    m["gui.chk.auto_gdi_scaling"]      = L"DPI 非対応レガシーアプリ・インストーラーを鮮明化 (GDI スケーリング自動昇格)";
    m["gui.chk.auto_gdi_scaling.desc"] = L"DPI 非対応の旧 Win32 アプリやインストーラー (Inno Setup など) の起動時に Windows GDI スケーリングモードへ自動昇格し、ぼやけた文字をネイティブ解像度で鮮明に描画します。一部アプリでレイアウトが崩れる場合はオフにできます (新規起動アプリから反映)。";
    m["gui.chk.apply_to_tray"]  = L"saeot の設定・トレイ UI にも適用";
    m["gui.chk.trace_log"]      = L"全トレースログを記録";
    m["gui.ebdt.btn_refresh"]   = L"ミラーを更新";
    m["gui.ebdt.btn_status"]    = L"フォント別ミラー状態...";
    m["gui.ebdt.ind_valid_active"] = L"EBDT ミラー有効・動作中 (%zu/%zu キャッシュ検証済み) — フォント別ミラー選択が有効";
    m["gui.ebdt.ind_valid_hits"]   = L"EBDT ミラー有効・動作中 (%zu/%zu キャッシュ検証済み | Edge/Chrome ミラー選択 %lld回)";
    m["gui.ebdt.ind_warn"]         = L"EBDT ミラー要確認 (%zu/%zu 有効) — 右のボタンで一括キャッシュ";
    m["gui.ebdt.ind_standby"]      = L"EBDT ミラー待機中 (%zu/%zu キャッシュ済み) — EBDT 無視をオンにすると自動適用";
    m["gui.ebdt.ind_empty"]        = L"システムに EBDT 埋め込みビットマップフォントがありません (0件)";
    m["gui.ebdt.dlg_title"]        = L"saeot — フォント別 EBDT ミラー状態";
    m["gui.ebdt.dlg_hdr_active"]   = L"EBDT ミラー有効・動作中 (フォント別アウトラインミラーを適用中)";
    m["gui.ebdt.dlg_hdr_standby"]  = L"EBDT ミラー待機中 (EBDT 無視オフ — 元のフォントを使用中)";
    m["gui.ebdt.dlg_hdr_warn"]     = L"EBDT ミラーの確認が必要です (一部ミラーの欠落またはエラー)";
    m["gui.ebdt.dlg_hdr_empty"]    = L"システムにインストールされた EBDT 埋め込みビットマップフォントはありません";
    m["gui.ebdt.detail_fmt"]       = L"元のフォント: %s\nEBDT ミラー: %s";
    m["gui.ebdt.dlg_meta"]         = L"検出 EBDT フォント: %zu件   |   検証済みミラー: %zu/%zu件   |   Edge/Chrome ミラー選択: %lld回";
    m["gui.ebdt.dlg_subnote"]      = L"元の C:\\Windows\\Fonts ファイルは一切変更せず、ビットマップを除去したミラーキャッシュを別フォルダーに保存します。";
    m["gui.ebdt.col_status"]       = L"状態";
    m["gui.ebdt.col_font"]         = L"元のフォント";
    m["gui.ebdt.col_faces"]        = L"フェイス";
    m["gui.ebdt.col_tables"]       = L"ビットマップテーブル";
    m["gui.ebdt.col_mirror"]       = L"ミラーキャッシュファイル";
    m["gui.ebdt.col_verify"]       = L"検証状態";
    m["gui.ebdt.st_active"]        = L"● 有効";
    m["gui.ebdt.st_standby"]       = L"○ 待機";
    m["gui.ebdt.st_invalid"]       = L"✗ エラー";
    m["gui.ebdt.ver_ok"]           = L"アウトラインミラー正常";
    m["gui.ebdt.ver_fail"]         = L"欠落 / 再生成が必要";
    m["gui.ebdt.detail_hdr"]       = L"選択したフォントの詳細パス";
    m["gui.ebdt.detail_empty"]     = L"一覧からフォントを選択すると、元のフォントパスと EBDT 除去ミラーのファイルパスを確認できます。";
    m["gui.ebdt.btn_open_dir"]     = L"ミラーフォルダーを開く";
    m["gui.ebdt.btn_close"]        = L"閉じる";
    m["gui.ebdt.row_active"]       = L"● [ミラー有効・適用中]";
    m["gui.ebdt.row_standby"]      = L"○ [ミラー作成済・待機]";
    m["gui.ebdt.row_invalid"]      = L"✗ [ミラー欠落/エラー]";
    m["gui.diag.ind_ok"]           = kAppIsBetaBuild
        ? L"ベータ版 (Beta) · レンダリング失敗は未検出 — 使用によりベータ版利用規約に同意したものとみなされます"
        : L"正式版 (Release) · レンダリング失敗は未検出 — 使用により正式版利用規約に同意したものとみなされます";
    m["gui.diag.ind_alert"]        = L"互換性の問題を検出 (%zu件) · 最新: %s [%s] — 右側から診断ログを確認";
    m["gui.diag.btn_log"]          = L"診断ログ...";
    m["gui.diag.btn_terms"]        = L"利用規約...";
    m["gui.terms.badge_release"]   = L"正式版 (Release) · v%s";
    m["gui.terms.badge_beta"]      = L"ベータ版 (Beta) · v%s";
    m["gui.terms.sub_release"]     = L"安定化検証を経て配布される正式リリース向けの利用規約です。";
    m["gui.terms.sub_beta"]        = L"新機能や互換性改善を先行テストするプレリリース (develop) ベータ向けの利用規約です。";
    m["gui.terms.btn_copy"]        = L"規約をコピー";
    m["gui.terms.btn_copied"]      = L"コピー済み ✓";
    m["gui.terms.btn_ok"]          = L"OK";
    m["gui.upd.btn_check"]         = L"アップデート確認...";
    m["gui.upd.btn_avail"]         = L"更新 (v%s)";
    m["gui.upd.btn_switch_short"]  = L"正式版を導入 (v%s)";
    m["gui.upd.ind_avail"]         = L"★ [%s] 新しいバージョンあり: %s (%s) · 現在 v%s";
    m["gui.upd.ind_switch"]        = L"★ [%s] 正式版へ切替可能: %s (%s) · 現在 v%s";
    m["gui.upd.ind_uptodate"]      = L"[%s] 最新バージョンを使用中 (v%s · 最新 %s)";
    m["gui.upd.ind_none"]          = L"[%s] より新しいリリースはありません (現在 v%s)";
    m["gui.upd.ind_checking"]      = L"[%s] アップデートを確認中... (現在 v%s)";
    m["gui.upd.ind_err"]           = L"[%s] アップデート確認に失敗 — 再確認";
    m["gui.upd.dlg_title"]         = L"saeot — アップデート確認およびアップグレード";
    m["gui.upd.checking"]          = L"GitHub Releases で最新バージョンを確認しています...";
    m["gui.upd.uptodate_hdr"]      = L"最新バージョンを使用しています (%s チャンネル)";
    m["gui.upd.uptodate_sub"]      = L"インストール済み: v%s  |  最新リリース: %s (%s)";
    m["gui.upd.uptodate_none_sub"] = L"インストール済み: v%s  |  選択したチャンネルにこれより新しいリリースはありません";
    m["gui.upd.avail_hdr"]         = L"新しいバージョンが利用可能です (%s チャンネル): %s";
    m["gui.upd.avail_sub"]         = L"現在のバージョン: v%s  →  新しいバージョン: %s (%s)  |  サイズ: %.2f MB";
    m["gui.upd.switch_hdr"]        = L"最新の安定版 (Release) へ切り替えできます (%s チャンネル): %s";
    m["gui.upd.switch_sub"]        = L"現在のベータ版: v%s  →  最新正式版: %s (%s)  |  サイズ: %.2f MB";
    m["gui.upd.err_hdr"]           = L"アップデートの確認に失敗しました";
    m["gui.upd.downloading"]       = L"インストーラーパッケージをダウンロード中... (%d%%)";
    m["gui.upd.verifying"]         = L"SHA-256 整合性検証およびアップグレードを開始中...";
    m["gui.upd.launching"]         = L"管理者インストーラーを起動しました。完了後、新しいバージョンが自動的に起動します。";
    m["gui.upd.already_running"]   = L"別の saeot インストールまたはアップグレードが進行中です。完了後に再度お試しください。";
    m["gui.upd.cooldown"]          = L"直前にアップデートを確認しました。しばらく待ってから再度お試しください。";
    m["gui.upd.btn_upgrade"]       = L"今すぐアップグレード";
    m["gui.upd.btn_install_release"] = L"正式版をインストール";
    m["gui.upd.btn_recheck"]       = L"再確認";
    m["gui.upd.btn_release"]       = L"リリースページを開く";
    m["gui.upd.btn_close"]         = L"閉じる";
    m["gui.rst.dlg_title"]         = L"saeot — アップグレード完了 · 再起動が必要なプロセス";
    m["gui.rst.hdr_need"]          = L"v%s へのアップグレード完了 — %zu個のプロセスで再起動が必要";
    m["gui.rst.sub_need"]          = L"以下の実行中アプリでは旧バージョンのフック DLL が読み込まれたままです。該当アプリを再起動すると新バージョンが適用されます。";
    m["gui.rst.hdr_none"]          = L"v%s へのアップグレード完了 — 再起動が必要なプロセスはありません";
    m["gui.rst.sub_none"]          = L"すべての saeot コンポーネントが最新バージョンで動作しており、今後起動するアプリにも即座に適用されます。";
    m["gui.rst.col_proc"]          = L"プロセス";
    m["gui.rst.col_pid"]           = L"PID";
    m["gui.rst.col_arch"]          = L"アーキテクチャ";
    m["gui.rst.col_title"]         = L"ウィンドウタイトル";
    m["gui.rst.btn_copy"]          = L"一覧をコピー";
    m["gui.rst.btn_refresh"]       = L"更新";
    m["gui.rst.btn_close"]         = L"閉じる";
    m["balloon.upd_avail.title"]   = L"saeot の新しいバージョンがあります";
    m["balloon.upd_avail.msg"]     = L"新しいバージョン %s が公開されました。トレイメニューまたは設定画面からすぐアップグレードできます。";
    m["balloon.upd_done.title"]    = L"saeot のアップグレードが完了しました";
    m["balloon.upd_done.msg"]      = L"v%s へのアップグレードが完了しました。(再起動が必要なプロセス: %zu件)";
    m["balloon.upd_done.msg_none"]    = L"v%s へのアップグレードが完了しました。再起動が必要な実行中アプリはありません。";
    m["balloon.upd_done.msg_restart"] = L"v%s へのアップグレードが完了しました。(再起動が必要なプロセス: %zu件)";
    m["gui.diag.dlg_title"]        = L"saeot — 互換性診断およびエラーログ";
    m["gui.diag.dlg_banner_ok"]    = L"レンダリングおよび互換性の問題は検出されていません";
    m["gui.diag.dlg_banner_alert"] = L"レンダリング・互換性の問題を %zu件検出しました (最新 %zu件を表示)";
    m["gui.diag.dlg_sub_ok"]       = L"エラー専用ログ: %s   (問題発生時はこの専用ファイルに自動記録されます)";
    m["gui.diag.dlg_sub_alert"]    = L"エラー専用ログ: %s   |   下の項目を選択すると、分かりやすい原因説明と対処方法を確認できます。";
    m["gui.diag.col_time"]         = L"時刻";
    m["gui.diag.col_level"]        = L"レベル";
    m["gui.diag.col_proc"]         = L"プロセス";
    m["gui.diag.col_event"]        = L"段階 / イベント";
    m["gui.diag.col_code"]         = L"エラーコード";
    m["gui.diag.col_summary"]      = L"概要";
    m["gui.diag.detail_hdr"]       = L"選択したエラーの詳細解説と推奨対処";
    m["gui.diag.detail_empty"]     = L"現在、記録されている互換性エラーやレンダリング失敗はありません。";
    m["gui.diag.btn_expand"]       = L"拡大表示";
    m["gui.diag.btn_restore"]      = L"元に戻す";
    m["gui.diag.btn_layout_side"]  = L"左右分割";
    m["gui.diag.btn_layout_stack"] = L"上下分割";
    m["gui.diag.tip_splitter"]     = L"ドラッグして解説ペインのサイズを調整します (ダブルクリックで初期サイズに戻す)";
    m["gui.diag.tip_expand"]       = L"解説エリアを画面いっぱいに広げて表示";
    m["gui.diag.tip_restore"]      = L"ログ一覧と解説の分割表示に戻す";
    m["gui.diag.tip_layout_side"]  = L"ログ一覧と解説を左右に並べて表示";
    m["gui.diag.tip_layout_stack"] = L"ログ一覧と解説を上下に並べて表示";
    m["gui.diag.btn_open_err"]     = L"エラーログを開く";
    m["gui.diag.btn_open_dir"]     = L"ログフォルダーを開く";
    m["gui.diag.btn_copy"]         = L"選択項目をコピー";
    m["gui.diag.btn_copied"]       = L"コピー済み ✓";
    m["gui.diag.btn_clear"]        = L"ログをクリア";
    m["gui.diag.btn_refresh"]      = L"更新";
    m["gui.diag.btn_close"]        = L"閉じる";
    m["gui.diag.sec_cause"]        = L"[原因の解説]";
    m["gui.diag.sec_code"]         = L"[エラーコードの解説]";
    m["gui.diag.sec_action"]       = L"[推奨される対処]";
    m["gui.diag.sec_tech"]         = L"[技術詳細情報 (開発者 / AI 分析用)]";
    m["gui.diag.dlg_empty"]        = L"検出されたレンダリング・互換性エラーログはありません。";
    m["gui.diag.dlg_hdr"]          = L"合計 %zu件のレンダリング／互換性エラーが検出されました (最新 %zu件を表示)。\nエラーログファイル: %s\n\n";
    m["gui.diag.dlg_actions"]      = L"";
    m["terms.release.title"]       = L"saeot 正式版 (Release) 利用規約";
    m["terms.release.body"]        =
        L"[saeot 正式版 (Release) 利用規約]\n\n"
        L"1. 正式版の概要と動作方式\n"
        L"   saeot 正式版 (Release) は、Windows 11 で FreeType ベースの macOS 風フォントレンダリングおよびフルカラー絵文字を提供するため、安定化検証を経て配布されるリリースです。\n"
        L"   システムフォントファイル (C:\\Windows\\Fonts) は一切改変せず、実行時 API フックと非破壊 EBDT ミラーキャッシュ (%ProgramData%\\saeot\\ebdt_cache) により動作します。\n\n"
        L"2. 互換性の範囲と注意事項\n"
        L"   カーネル・セキュリティ・アンチチート・システム保護プロセスなどの必須除外対象を除き、一般的な Windows 11 アプリケーションで安定動作することを目指しています。\n"
        L"   ただし、OS 更新、GPU ドライバー、サードパーティ製セキュリティソフト、または特殊な独自レンダラーを持つ一部アプリでは予期しない描画異常や互換性問題が生じる場合があり、必要に応じて設定の除外リストへ追加できます。\n\n"
        L"3. ローカル診断ログ (既定ではエラーのみ記録)\n"
        L"   互換性問題の診断を支援するため、フックやレンダリングの失敗時に %ProgramData%\\saeot\\logs\\saeot_errors.jsonl (権限制限時は %LOCALAPPDATA%\\saeot\\logs\\) へプロセス名・実行ファイルパス・アーキテクチャ・エラーコード等の技術診断情報を記録します。\n"
        L"   全試行トレースログ (saeot_diag.jsonl) は既定で無効であり、必要な場合のみ設定から有効化できます。すべてのログは 100% お使いの PC 内にのみ保存され、外部へ自動送信されることはありません。いつでも確認または消去 ('saeot_cli logs clear') できます。\n\n"
        L"4. 即時復元および免責事項\n"
        L"   問題が発生した場合は、Ctrl+Alt+Shift+F12 ショートカット、'saeot_cli stop'、アンインストール ('saeot_cli uninstall')、または Windows セーフモードによって直ちに Windows 11 標準フォントレンダリングへ戻せます。\n"
        L"   本ソフトウェアはオープンソース (MIT License) として「現状有姿 (AS-IS)」で無保証のまま提供され、利用に伴い生じたアプリの誤動作やデータ損失について開発者は一切の法的責任を負いません。\n\n"
        L"5. アップデートチャンネルおよび黙示の同意\n"
        L"   正式版は既定で安定チャンネル (release) のアップデートのみを案内し、設定または CLI からベータチャンネル (beta) へ切り替えることも可能です。\n"
        L"   本ソフトウェアをインストール・実行・使用した場合、上記規約のすべての内容 (動作方式、互換性に関する注意、ローカルエラー診断ログ、免責事項) に同意したものとみなされます。同意いただけない場合は使用を中止し、アンインストール ('saeot_cli uninstall') してください。";
    m["terms.beta.title"]          = L"saeot ベータ版 (Beta) 利用規約";
    m["terms.beta.body"]           =
        L"[saeot ベータ版 (Beta) 利用規約]\n\n"
        L"1. ベータ (プレリリース) 版について\n"
        L"   saeot ベータ版 (Beta / develop チャンネル) は、次期正式版に搭載予定の新機能や互換性改善を先行して試用できる事前配布ビルドです。\n"
        L"   正式版とは異なり、機能・既定値・動作仕様が予告なく変更されたり、未検証・未完成の変更が含まれる場合があります。\n\n"
        L"2. 互換性・安定性リスクの告知\n"
        L"   ベータ版は正式版に比べて、アプリの起動失敗、強制終了 (クラッシュ)、タイトルバーや UI の崩れ、描画の不具合が発生する可能性が高くなります。\n"
        L"   重要な業務環境や高い安定性が求められるシステムでは、ベータ版ではなく正式版 (release チャンネル) の利用を推奨します。\n\n"
        L"3. ローカル診断ログおよび不具合報告\n"
        L"   ベータテスト中に発生した互換性問題を迅速に特定・修正するため、フックやレンダリングの失敗時に %ProgramData%\\saeot\\logs\\saeot_errors.jsonl (権限制限時は %LOCALAPPDATA%\\saeot\\logs\\) へプロセス名・パス・アーキテクチャ・エラーコード等の技術情報を記録します。\n"
        L"   すべてのログはローカルのみに保存され、外部サーバーへ自動送信されません。ログはいつでも閲覧・コピー・消去 ('saeot_cli logs clear') でき、不具合報告時に任意で添付して品質向上に協力いただけます。\n\n"
        L"4. 即時復元および免責事項\n"
        L"   異常が生じた場合は、Ctrl+Alt+Shift+F12 ショートカット、'saeot_cli stop'、正式版の再インストール、または Windows セーフモードで即座に Windows 標準フォントへ戻せます。\n"
        L"   本ベータ版は「現状有姿 (AS-IS)」で無保証のまま提供され、テスト中に発生したアプリの不具合・システムの不安定化・データ損失について開発者は一切の法的責任を負いません。\n\n"
        L"5. 黙示の同意\n"
        L"   本ベータ版をインストール・実行・使用するか、アップデートチャンネルを beta に切り替えてアップグレードした場合、上記規約のすべての内容 (事前配布の性質、高い互換性リスク、ローカル診断ログ、免責事項) に同意したものとみなされます。\n"
        L"   同意いただけない場合は直ちに使用を中止し、正式版へ戻すかアンインストール ('saeot_cli uninstall') してください。";
    m["terms.title"]               = kAppIsBetaBuild ? m["terms.beta.title"] : m["terms.release.title"];
    m["terms.body"]                = kAppIsBetaBuild ? m["terms.beta.body"]  : m["terms.release.body"];
    m["gui.sld.stem"]           = L"ストローク太さ (Stem): %.2f";
    m["gui.sld.gamma"]          = L"ガンマ (Gamma): %.2f";
    m["gui.sld.contrast"]       = L"ライトコントラスト: %.2f";
    m["gui.sld.dark_contrast"]  = L"ダークコントラスト: %.2f";
    m["gui.nav.rendering"]      = L"フォントレンダリング";
    m["gui.nav.fontsub"]        = L"フォント置換";
    m["gui.nav.macinput"]       = L"macOS キー入力支援";
    m["gui.nav.macinput.exp_short"] = L"実験的";
    m["gui.nav.macinput.tip"]   = L"macOS キー入力支援";
    m["gui.nav.ebdt"]           = L"EBDT ミラーキャッシュ";
    m["gui.nav.diag"]           = L"診断・ログ";
    m["gui.nav.updates"]        = L"アップデート";
    m["gui.nav.updates_tip_avail"] = L"新しいバージョン %s が利用可能 — クリックして確認・アップグレード";
    m["gui.nav.general"]        = L"一般";
    m["gui.sec.preview"]        = L"リアルタイムプレビュー";
    m["gui.sec.rendering"]      = L"レンダリングプロファイル";
    m["gui.sec.tuning"]         = L"微調整";
    m["gui.page.rendering.desc"]= L"macOS 風 FreeType フォントレンダリング、リアルタイムプレビュー、カラー絵文字、NFD 表示を設定します。";
    m["gui.page.fontsub.desc"]  = L"フォントグループ規則、Windows UI システムフォント、共通スタイル代表フォントを優先順位に従って置換します。";
    m["gui.page.diag.desc"]     = L"saeot 稼働状態、レンダリング・注入エラーログ、リアルタイム性能、各種キャッシュを確認します。";
    m["gui.page.general.desc"]  = L"表示言語、UI テーマ、アップデート確認、開発者情報および利用規約を管理します。";
    m["gui.preview.font_default"]= L"既定フォント (Malgun Gothic)";
    m["gui.preview.font_lbl"]   = L"フォント";
    m["gui.preview.size_lbl"]   = L"サイズ";
    m["gui.preview.bold_tip"]   = L"太字 (Bold)";
    m["gui.preview.italic_tip"] = L"斜体 (Italic)";
    m["gui.preview.underline_tip"] = L"下線 (Underline)";
    m["gui.preview.strike_tip"] = L"取り消し線 (Strikethrough)";
    m["gui.preview.reset_text"] = L"既定テキストに戻す";
    m["gui.preview.edit_ph"]    = L"プレビュー用テキストを直接入力・編集...";
    m["gui.card.toggle_tip"]    = L"セクションを折りたたむ / 展開";
    m["gui.diag.tab.unhint"]    = L"アンヒントキャッシュ";
    m["gui.diag.tab.symbols"]   = L"シンボルフォントキャッシュ";
    m["gui.diag.tab.other_cache"] = L"その他キャッシュ";
    m["gui.cache.banner.unhint_title"]  = L"アンヒント (Unhinted) ミラーフォントキャッシュ";
    m["gui.cache.banner.unhint_desc"]   = L"DirectWrite のヒンティング回避用に生成された読み取り専用ミラーフォントキャッシュです。";
    m["gui.cache.banner.symbols_title"] = L"シンボル補完 (SaeotSymbols) フォントキャッシュ";
    m["gui.cache.banner.symbols_desc"]  = L"macOS 特殊記号 (・⌘・⌥) や 1 セル等幅グリフを補完したユーザー別ミラーキャッシュです。";
    m["gui.cache.banner.other_title"]   = L"アイコン・ランタイムフォント・更新キャッシュ";
    m["gui.cache.banner.other_desc"]    = L"Windows シェルアイコンオーバーレイ (.ico)、ランタイムフォントおよび更新メタデータキャッシュです。";
    m["gui.cache.summary_fmt"]  = L"%zu ファイル · 合計 %s · パス: %s";
    m["gui.cache.btn.refresh"]  = L"更新";
    m["gui.cache.btn.open_dir"] = L"フォルダを開く";
    m["gui.cache.btn.clear"]    = L"未使用キャッシュを削除";
    m["gui.cache.col.category"] = L"種類";
    m["gui.cache.col.name"]     = L"ファイル名";
    m["gui.cache.col.size"]     = L"サイズ";
    m["gui.cache.col.modified"] = L"更新日時";
    m["gui.cache.col.path"]     = L"フルパス";
    m["gui.cache.empty"]        = L"キャッシュファイルはありません。";
    m["gui.cache.cleared_fmt"]  = L"キャッシュファイル %zu 件を削除しました (使用中のファイルは安全にスキップ)。";

    // Per-app independent Subpixel/Grayscale antialiasing manager
    m["gui.sec.app_aa"]              = L"アプリ別の独自アンチエイリアス設定（グレースケール切替）";
    m["gui.app_aa.desc"]             = L"JetBrains IDE、Android Studio、Windows Terminal、Sublime Text、Firefox など独自に Subpixel/Grayscale 描画を制御するインストール済みアプリを検出し、現在の状態確認とグレースケール切替を行えます。";
    m["gui.app_aa.summary_fmt"]      = L"検出: %zu 個のアプリ · Grayscale %zu/%zu";
    m["gui.app_aa.btn_all_gray"]     = L"すべて Grayscale に変更";
    m["gui.app_aa.btn_all_revert"]   = L"すべて既定値に戻す";
    m["gui.app_aa.btn_refresh"]      = L"再スキャン";
    m["gui.app_aa.btn_to_gray"]      = L"Grayscale に変更";
    m["gui.app_aa.btn_revert"]       = L"既定値に戻す";
    m["gui.app_aa.mode_gray"]        = L"Grayscale";
    m["gui.app_aa.mode_subpixel"]    = L"Subpixel";
    m["gui.app_aa.mode_subpixel_def"]= L"Subpixel（既定）";
    m["gui.app_aa.mode_aliased"]     = L"アンチエイリアスなし";
    m["gui.app_aa.mode_mixed"]       = L"混在（一部 Subpixel）";
    m["gui.app_aa.empty"]            = L"独自のアンチエイリアス設定を持つ対応アプリが検出されませんでした。（対応: JetBrains IDE · Android Studio · Windows Terminal · Sublime Text · Firefox · Thunderbird · PuTTY）";
    m["gui.app_aa.hint_instant"]     = L"即時反映";
    m["gui.app_aa.hint_restart"]     = L"アプリ再起動後に反映";
    m["gui.app_aa.fb_switched_one"]  = L"✓ %s のアンチエイリアス設定を Grayscale に変更しました。";
    m["gui.app_aa.fb_reverted_one"]  = L"✓ %s のアンチエイリアス設定を既定値に戻しました。";
    m["gui.app_aa.fb_switched_all"]  = L"✓ %d 個のアプリを Grayscale に変更しました（%s）。";
    m["gui.app_aa.fb_reverted_all"]  = L"✓ %d 個のアプリを既定値に戻しました（%s）。";
    m["gui.app_aa.fb_none_needed"]   = L"検出されたすべてのアプリはすでに指定の状態です。";
    m["gui.app_aa.fb_err"]           = L"⚠ 設定の変更に失敗しました: %s";
    m["gui.app_aa.footnote"]         = L"※ Windows Terminal・Sublime Text は即時反映され、JetBrains IDE・Firefox などはアプリ再起動後に反映されます。（JetBrains IDE は終了時に設定を上書きすることがあるため、終了後の適用を推奨します。）";
    m["gui.sec.features"]       = L"絵文字・ビットマップフォント・レガシー DPI オプション";
    m["gui.sec.appearance"]     = L"言語とテーマ";
    m["gui.status.active_short"]  = L"動作中";
    m["gui.status.paused_short"]  = L"一時停止";
    m["gui.status.stopped_short"] = L"停止中";
    m["gui.status.switching_short"] = L"切替中...";
    m["gui.priv.admin_badge"]     = L"管理者";
    m["gui.priv.user_badge"]      = L"標準権限";
    m["gui.priv.admin_tip"]       = L"管理者権限で実行しています。";
    m["gui.priv.user_tip"]        = L"標準ユーザー権限で実行しています。一部のシステム機能やアップデートが制限される場合があります。";
    m["gui.toggle.on"]            = L"オン";
    m["gui.toggle.off"]           = L"オフ";
    m["gui.tuning.subtitle"]            = L"編集ロックを解除してスライダーを調整した後、下部の [設定を保存して適用] を押して反映してください。通常は上部の「レンダリングスタイル」プリセットの使用を推奨します。";
    m["gui.tuning.btn_edit"]            = L"編集";
    m["gui.tuning.btn_lock"]            = L"ロック";
    m["gui.tuning.lock_notice_locked"]  = L"意図しない不適切な値への変更を防ぐため、光学微調整は既定でロックされています。手動で調整するには上の [編集] ボタンを押してください。(設定画面を閉じると自動的に再ロックされます。)";
    m["gui.tuning.lock_notice_unlocked"]= L"光学微調整の編集が有効になりました。スライダーを動かすと上部のプレビューへ即座に反映され、誤操作防止のため設定画面を閉じると自動で再ロックされます。";
    m["gui.tuning.stem.title"]          = L"ストローク太さ補正 (文字の太さ)";
    m["gui.tuning.stem.desc"]           = L"小さい文字の細い画線を光学的にわずかに太く補正し、macOS のようにくっきりした存在感を出します。値を上げるほど文字が濃く太くなり、0 にすると元のアウトライン太さのままで描画されます。(推奨: 0.30〜0.60)";
    m["gui.tuning.gamma.title"]         = L"ガンマカーブ (輪郭の滑らかさ)";
    m["gui.tuning.gamma.desc"]          = L"文字輪郭ピクセルの明度ブレンド (アルファブレンディング) カーブを調整します。値を上げると macOS 特有の滑らかで充実した画線になり、下げると軽やかでシャープな輪郭になります。(macOS 標準: 1.80)";
    m["gui.tuning.contrast.title"]      = L"ライトモード文字コントラスト (明るい背景)";
    m["gui.tuning.contrast.desc"]       = L"白や明るい背景上の暗い文字の濃さと輪郭の明瞭さを補正します。ライトモードで文字が薄くぼやけて見える場合は値を上げると鮮明になります。(推奨: 1.25〜1.55)";
    m["gui.tuning.dark_contrast.title"] = L"ダークモード文字コントラスト (暗い背景)";
    m["gui.tuning.dark_contrast.desc"]  = L"黒や暗い背景上の明るい文字のにじみを抑え、明瞭さを調整します。ダークモードで文字が太すぎる・まぶしく感じる場合は少し下げてバランスを取れます。(推奨: 1.00〜1.20)";
    m["gui.btn.turn_off"]       = L"saeot を一時停止 (Windows 標準)";
    m["gui.btn.turn_on"]        = L"saeot を有効にする (macOS フォント)";
    m["gui.btn.start_on"]       = L"エンジンを起動して saeot を有効にする";
    m["gui.btn.turn_off_short"] = L"一時停止";
    m["gui.btn.turn_on_short"]  = L"有効化";
    m["gui.btn.start_on_short"] = L"起動";
    m["gui.toggle.switch_active_tip"]  = L"saeot 動作中 — クリックして一時停止 (Windows 標準)";
    m["gui.toggle.switch_paused_tip"]  = L"saeot 一時停止中 — クリックして有効化 (macOS フォント)";
    m["gui.toggle.switch_stopped_tip"] = L"エンジン停止中 — クリックしてエンジンを起動・有効化";
    m["gui.toggle.switch_busy_tip"]    = L"saeot の状態を切替中...";
    m["gui.reboot.title_badge"]        = L"システムの再起動を推奨";
    m["gui.reboot.nav_pill"]           = L"再起動推奨";
    m["gui.reboot.badge_tip"]          = L"レガシー Windows UI フォントの変更を完全に反映するには、システムを再起動することをおすすめします。クリックして「フォント置換」タブへ移動します。";
    m["gui.upd.homepage_hdr"]          = L"公式ホームページ";
    m["gui.upd.homepage_desc"]         = L"saeot 公式ホームページで機能紹介・ダウンロード・FAQ・トラブルシューティングを確認できます。";
    m["gui.upd.btn_homepage"]          = L"ホームページを開く";
    m["gui.btn.turning_off"]    = L"停止中...";
    m["gui.btn.turning_on"]     = L"有効化中...";
    m["gui.btn.apply"]          = L"設定を保存して適用";
    m["gui.btn.reset"]          = L"初期設定に戻す";
    m["gui.btn.revert"]         = L"緊急復元";
    m["gui.footer"]             = L"緊急復元: Ctrl+Alt+Shift+F12  |  トレイ(옷): 単色くっきり(有効)・ClearType色にじみ(一時停止)・アンバー!(停止)  |  設定自動保存";
    m["gui.rendering.restart_notice"]    = L"レンダリングスタイルの変更を完全に反映するには、すでに実行中のアプリやシステムを再起動することをおすすめします。";

    // Font Substitution Page
    m["gui.fontsub.restart_notice"]      = L"フォント置換の効果を完全に反映するには、すでに実行中のアプリやシステムを再起動することをおすすめします。";
    m["gui.fontsub.tab.rules"]           = L"フォントグループ別置換ルール";
    m["gui.fontsub.tab.winui"]           = L"Windows UI システムフォント置換";
    m["gui.fontsub.tab.common"]          = L"共通スタイル代表フォント置換";
    m["gui.fontsub.priority.title"]      = L"フォント置換の適用優先順位";
    m["gui.fontsub.priority.tier1"]      = L"1位 (最優先): フォントグループ別置換ルール";
    m["gui.fontsub.priority.tier2"]      = L"2位: Windows UI システムフォント置換";
    m["gui.fontsub.priority.tier3"]      = L"3位: 共通スタイル代表フォント置換";
    m["gui.fontsub.priority.desc"]       = L"下のタブはフォント置換の適用優先順位順に並んでいます。フォントグループ別置換ルールが常に最優先され、次に Windows UI システムフォント置換、その次に共通スタイル代表フォント置換が適用されます。下位の設定が上位ルールによって再指定または競合する場合は上位が優先され、各項目の下に調整理由が表示されます。";
    m["gui.fontsub.winui.preview.title"] = L"Windows UI コンポーネント別リアルタイムプレビュー";
    m["gui.fontsub.winui.preview.desc"]  = L"以下で各 Windows UI コンポーネントのフォントを指定すると、タイトルバー・ツールウィンドウ・メニュー・ダイアログ・ステータスバー・ツールチップ・デスクトップアイコンの見た目と優先順位反映後の最終フォントが即座に確認できます。";
    m["gui.fontsub.winui.preview.click_hint"]       = L"プレビュー内の各 UI 領域をクリックすると、下の該当フォント設定カードへ直接移動してフォーカスします。";
    m["gui.fontsub.winui.preview.click_region_tip"] = L"クリックして [%s] の設定へ移動";
    m["gui.fontsub.winui.preview.caption"]     = L"saeot (새옷) — ドキュメント.txt";
    m["gui.fontsub.winui.preview.menu_bar"]    = L"ファイル(F)    編集(E)    表示(V)    ヘルプ(H)";
    m["gui.fontsub.winui.preview.menu_item1"]  = L"新規作成(N)   Ctrl+N";
    m["gui.fontsub.winui.preview.menu_item2"]  = L"保存(S)       Ctrl+S";
    m["gui.fontsub.winui.preview.menu_item3"]  = L"終了(X)";
    m["gui.fontsub.winui.preview.sysui_hdr"]   = L"Windows システム標準 UI・モダンアプリ";
    m["gui.fontsub.winui.preview.sysui_body"]  = L"エクスプローラー・設定・WinUI アプリの本文やボタンに表示される既定の UI フォントです。";
    m["gui.fontsub.winui.preview.sysui_btn"]   = L"設定を適用";
    m["gui.fontsub.winui.preview.smcap"]       = L"ツールウィンドウ・プロパティ";
    m["gui.fontsub.winui.preview.smcap_body"]  = L"フローティングパレットパネル";
    m["gui.fontsub.winui.preview.msg_title"]   = L"メッセージボックス・ダイアログ";
    m["gui.fontsub.winui.preview.msg_body"]    = L"変更内容を保存しますか？";
    m["gui.fontsub.winui.preview.msg_ok"]      = L"OK";
    m["gui.fontsub.winui.preview.msg_cancel"]  = L"キャンセル";
    m["gui.fontsub.winui.preview.status"]      = L"準備完了 · 行 12, 列 8 · UTF-8";
    m["gui.fontsub.winui.preview.tooltip"]     = L"ツールチップ: マウスオーバー時のヒントプレビュー";
    m["gui.fontsub.winui.preview.desktop_hdr"] = L"デスクトップ・エクスプローラーアイコン";
    m["gui.fontsub.winui.preview.icon1"]       = L"ドキュメント";
    m["gui.fontsub.winui.preview.icon2"]       = L"レポート.pdf";
    m["gui.fontsub.winui.preview.icon3"]       = L"saeot";
    m["gui.fontsub.winui.preview.badge_default"]      = L"システム標準";
    m["gui.fontsub.winui.preview.badge_uninstalled"]  = L"未登録 (既定値)";
    m["gui.fontsub.winui.preview.badge_adjusted"]     = L"調整 → %s";
    m["gui.fontsub.winui.preview.badge_common"]       = L"共通: %s";
    m["gui.fontsub.winui.title"]         = L"Windows UI システムフォント設定 (2位)";
    m["gui.fontsub.winui.desc"]          = L"Microsoft Windows UI 設計基準の各コンポーネント別にフォントを指定します。未指定または現在のシステムに未登録のフォント名の場合は、システム標準フォントが使用されます。";
    m["gui.fontsub.winui.csd.title"]     = L"独自クライアント領域 (CSD) アプリに関する注意";
    m["gui.fontsub.winui.csd.body"]      = L"Chrome・Edge・Firefox などのタブ統合型ブラウザ、VS Code・Discord・Notion などの Electron/WebView2 アプリ、Visual Studio・JetBrains IDE、Office・Adobe、一部の WinUI アプリは、Windows 標準のタイトルバーではなく独自クライアント領域 (CSD) で UI を描画します。これらのアプリでは独自のフォント・サイズ・レイアウト仕様が優先されるため、ここでの設定が一部しか反映されない、または意図した表示にならない場合があります。";
    m["gui.fontsub.winui.enable"]        = L"Windows UI システムフォント置換を有効にする";
    m["gui.fontsub.winui.comp.system"]       = L"システム標準 UI・モダンアプリ (System UI)";
    m["gui.fontsub.winui.comp.system.sub"]   = L"Segoe UI · Segoe UI Variable — WinUI・エクスプローラー・設定・一般 UI";
    m["gui.fontsub.winui.comp.caption"]      = L"ウィンドウタイトルバー (Window Caption)";
    m["gui.fontsub.winui.comp.caption.sub"]  = L"NONCLIENTMETRICS.lfCaptionFont · TMT_CAPTIONFONT · レガシーウィンドウタイトル";
    m["gui.fontsub.winui.comp.smcaption"]    = L"小さいタイトルバー・ツールウィンドウ (Small Caption)";
    m["gui.fontsub.winui.comp.smcaption.sub"]= L"NONCLIENTMETRICS.lfSmCaptionFont · TMT_SMALLCAPTIONFONT · パレットウィンドウ";
    m["gui.fontsub.winui.comp.menu"]         = L"メニューバー・コンテキストメニュー (Menu)";
    m["gui.fontsub.winui.comp.menu.sub"]     = L"NONCLIENTMETRICS.lfMenuFont · TMT_MENUFONT · メニューバーおよび右クリックメニュー";
    m["gui.fontsub.winui.comp.message"]      = L"メッセージボックス・ダイアログ本文 (Message Box)";
    m["gui.fontsub.winui.comp.message.sub"]  = L"NONCLIENTMETRICS.lfMessageFont · TMT_MSGBOXFONT · MS Shell Dlg";
    m["gui.fontsub.winui.comp.status"]       = L"ステータスバー・ツールチップ (Status & Tooltip)";
    m["gui.fontsub.winui.comp.status.sub"]   = L"NONCLIENTMETRICS.lfStatusFont · TMT_STATUSFONT · Segoe UI Variable Small";
    m["gui.fontsub.winui.comp.icon"]         = L"デスクトップ・エクスプローラーアイコン (Icon Title)";
    m["gui.fontsub.winui.comp.icon.sub"]     = L"SPI_GETICONTITLELOGFONT · TMT_ICONTITLEFONT · アイコン名";
    m["gui.fontsub.winui.size.label"]           = L"フォントサイズ";
    m["gui.fontsub.winui.size.default_opt"]     = L"システム既定 (%d pt)";
    m["gui.fontsub.winui.size.reset_btn"]       = L"既定サイズ";
    m["gui.fontsub.winui.size.badge_default"]   = L"既定 %d pt";
    m["gui.fontsub.winui.size.badge_custom"]    = L"サイズ %d pt";
    m["gui.fontsub.winui.size.current_default"] = L"現在のサイズ: %d pt（システム既定）";
    m["gui.fontsub.winui.size.current_custom"]  = L"指定サイズ: %d pt（既定 %d pt）";
    m["gui.fontsub.adj.target_redirected"]      = L"優先順位の調整: 指定された '%s' は最優先の [フォントグループ別置換ルール #%zu] により '%s' へ再指定されているため、最終的に '%s' が適用されます。";
    m["gui.fontsub.adj.target_cleared"]         = L"優先順位の調整: 指定された '%s' は最優先の [フォントグループ別置換ルール #%zu] で未指定／未登録となっているため、システム標準フォントが維持されます。";
    m["gui.fontsub.adj.target_blocked_cycle"]   = L"循環参照をブロック: 指定された '%s' は循環競合中の 1 位 [フォントグループ別置換ルール #%zu] (%s) に該当するため、無限ループ防止のためレンダリング時は無視され、システム標準フォントが維持されます。";
    m["gui.fontsub.adj.sys_source_override"]    = L"優先順位の調整: このコンポーネントの既定システムフォント '%s' は最優先の [フォントグループ別置換ルール #%zu] ('%s') に直接指定されているため、指定された '%s' より 1 位のルールが優先されます。";
    m["gui.fontsub.adj.style_partial_custom"]   = L"優先順位の調整: このスタイルに含まれる '%s' には最優先の [フォントグループ別置換ルール #%zu] ('%s') が優先適用され、残りのフォントにこの代表フォントが適用されます。";
    m["gui.fontsub.adj.style_overridden_winui"] = L"優先順位の調整: Windows UI 領域 (%s) では 2 位の [Windows UI システムフォント置換] が 3 位の [共通スタイル代表フォント置換] より優先されます。";
    m["gui.fontsub.cycle.banner_title"]         = L"循環参照の置換ルールを %zu件検出しました — 該当の置換先はレンダリング時に自動無視されます";
    m["gui.fontsub.cycle.banner_desc"]          = L"置換先フォントが別ルールの置換元フォントグループへ連鎖し、無限ループとなるルールが検出されました。レンダリング時の無限ループを防ぐため、該当する置換先は自動的に無視され、システム標準が維持されます。";
    m["gui.fontsub.cycle.target_blocked_hint"]  = L"循環置換が検出されたため、レンダリング時にこの置換先フォントは使用されません。(元フォント／システム標準を維持)";
    m["gui.fontsub.cycle.self_warn"]            = L"循環参照 (自己参照) をブロック: 置換先 '%s' が同一ルールの置換元と一致しています (%s)。別のフォントを指定した主要な文字領域が 1 つ以上ない限り、レンダリング時は自動ブロックされシステム標準フォントが維持されます。";
    m["gui.fontsub.cycle.rule_warn"]            = L"循環参照をブロック (%s): 置換先 '%s' が別ルールの置換元フォントグループにつながり循環しています (%s)。無限ループ防止のためレンダリング時は無視されます。";
    m["gui.fontsub.cycle.leads_warn"]           = L"循環ルール参照をブロック (%s): 置換先 '%s' が循環競合中のルールに接続しています (%s)。無限ループ防止のためレンダリング時は無視されます。";
    m["gui.fontsub.cycle.chain_notice"]         = L"連鎖置換の案内 (%s): 置換先 '%s' は別ルールの置換元にも登録されています (%s)。現在は循環せず正常に適用されますが、元のフォントへ戻ると循環参照としてブロックされます。";
    m["gui.fontsub.cycle.region_self_warn"]     = L"循環フォールバックをブロック: 補完フォント '%s' がこのルールの置換先フォントと同一です (%s)。レンダリング時は無視されます。";
    m["gui.fontsub.cycle.region_source_warn"]   = L"循環フォールバックをブロック: 指定した文字領域フォント '%s' がこのルールの置換元フォントグループに含まれています (%s)。レンダリング時は無視されます。";
    m["gui.fontsub.cycle.region_cycle_warn"]    = L"循環フォールバックをブロック (%s): 補完フォント '%s' が別ルールと循環競合しています (%s)。レンダリング時は使用されません。";
    m["gui.fontsub.cycle.region_cycle_cross_warn"] = L"循環フォールバックをブロック: 補完フォント '%s' が別の置換設定と循環競合しています (%s)。レンダリング時は使用されません。";
    m["gui.fontsub.cycle.cross_tier_warn"]      = L"循環置換をブロック: 指定した '%s' が他の置換設定と循環競合しています (%s)。無限ループ防止のためレンダリング時は使用されず、システム標準フォントで描画されます。";
    m["gui.fontsub.cycle.source_blocked_hint"]  = L"循環置換の起点となるフォント — レンダリング時は置換されず、システム標準フォントで描画されます。";
    m["gui.fontsub.cycle.slot_blocked_hint"]    = L"循環置換が検出されたため、この置換先は使用されずシステム標準フォントで描画されます。";
    m["gui.fontsub.gasp.missing_warn"]          = L"GDI スムージング (gasp) 情報なし: このフォントには gasp テーブルがありません。saeot が適用されるアプリは正常に描画されますが、除外リスト・サンドボックス等のフック未適用 GDI ウィンドウでは文字が粗く (1 ビット) 表示される場合があります。";
    m["gui.fontsub.gasp.no_ui_gray_warn"]       = L"UI サイズでの GDI グレースケール (gasp) 非対応: このフォントは一般的な UI サイズ (9–17px) で GDI グレースケールが無効になっています。saeot が適用されるアプリは正常に描画されますが、除外リスト・サンドボックス等のフック未適用 GDI ウィンドウでは文字が粗く (1 ビット) 表示される場合があります。";
    m["gui.fontsub.common.title"]        = L"共通スタイル代表フォント置換 (3位)";
    m["gui.fontsub.common.desc"]         = L"Web ブラウザーのように Sans-serif、Serif、Fixed-width の代表フォントを指定してシステム全体へ適用します。未指定または未登録のフォントはシステム標準に従います。";
    m["gui.fontsub.common.enable"]       = L"共通スタイルフォント置換を有効にする";
    m["gui.fontsub.common.sans"]         = L"Sans-serif (ゴシック / サンセリフ)";
    m["gui.fontsub.common.serif"]        = L"Serif (明朝 / セリフ)";
    m["gui.fontsub.common.mono"]         = L"Fixed-width (等幅 / コーディング)";
    m["gui.fontsub.rules.title"]         = L"フォントグループ別置換ルール (1位・最優先)";
    m["gui.fontsub.rules.desc"]          = L"複数の置換元フォントを 1 つの置換先フォントへ置き換えます。すべての置換方式の中で最優先され、置換先が空または未登録の場合、それらの置換元フォントはシステム標準を使用します。";
    m["gui.fontsub.rules.enable"]        = L"フォントグループ別置換ルールを有効にする";
    m["gui.fontsub.rules.add_row"]       = L"+ ルールを追加";
    m["gui.fontsub.rules.empty"]         = L"登録されているカスタムフォント置換ルールがありません。右上の [+ ルールを追加] ボタンからルールを作成してください。";
    m["gui.fontsub.row.sources"]         = L"置換元フォントグループ";
    m["gui.fontsub.row.target"]          = L"置換先フォント";
    m["gui.fontsub.row.sources_empty"]   = L"+ ボタンを押して置き換える置換元フォントを追加してください。";
    m["gui.fontsub.row.target_empty"]    = L"+ ボタンを押して置換先フォントを指定してください。";
    m["gui.fontsub.row.delete_tip"]      = L"このルール行を削除";
    m["gui.fontsub.chip.add_tip"]        = L"フォントを追加";
    m["gui.fontsub.chip.edit_tip"]       = L"クリックまたは Enter で編集 · × または Delete で削除";
    m["gui.fontsub.chip.remove_tip"]     = L"削除 (Delete)";
    m["gui.fontsub.input_placeholder"]   = L"フォント名を入力または選択...";
    m["gui.fontsub.btn.cancel_edit"]     = L"キャンセル";
    m["gui.fontsub.btn.cancel_edit_tip"] = L"フォント一覧を閉じ、以前適用されていたフォントをそのまま維持します (Esc)";
    m["gui.fontsub.btn.no_replacement"]  = L"置換先を指定しない";
    m["gui.fontsub.btn.no_replacement_tip"] = L"フォント一覧を閉じ、入力中の置換先フォントを空にしてシステム標準を使用します";
    m["gui.fontsub.btn.copy_font_tip"]      = L"この置換フォント名をアプリ内にコピー（システムクリップボード不使用）";
    m["gui.fontsub.btn.copied_font_tip"]    = L"アプリ内にコピー済み: %ls（システムクリップボード未使用）";
    m["gui.fontsub.btn.paste_font_tip"]     = L"コピーした置換フォントを貼り付け: %ls（アプリ内バッファ）";
    m["gui.fontsub.btn.paste_font_empty_tip"] = L"貼り付ける置換フォントがありません（先にコピーアイコンを押してください）";
    m["gui.fontsub.system_default"]      = L"未指定 — システム標準フォントを使用";
    m["gui.fontsub.preview_sample"]      = L"いろはにほへと カタカナ・漢字表示 · The quick brown fox 0123456789";
    m["gui.fontsub.preview_sample_mono"] = L"const saeot = \"等幅 0O1lI {}[]\"; // 0123456789";
    m["gui.fontsub.preview_missing"]     = L"現在のシステムに未登録のフォントです。(プレビュー不可・適用時はシステム標準を使用)";
    m["gui.fontsub.source_missing"]      = L"現在のシステムに未登録のフォントです。(プレビュー不可・アプリがそのフォントを要求すると正常に置換されます)";
    m["gui.fontsub.target_empty_hint"]   = L"置換先フォントが空のため、置換元フォントはシステム標準で描画されます。";
    m["gui.fontsub.target_missing_hint"] = L"現在のシステムに未登録のフォントです。(プレビュー不可・適用時は置換元フォントのシステム標準を使用)";
    m["gui.fontsub.rule.fallback_sys_default"]     = L"置換元に含まれない文字領域はシステム標準フォントで描画する";
    m["gui.fontsub.rule.fallback_sys_default_tip"] = L"オンにすると、置換元に含まれない文字領域や未指定の不足領域を Windows システム標準フォントで描画します。オフにするとグローバルの主要な文字領域を直接管理でき、未指定の不足領域では豆腐 (□) が表示される場合があります。";
    m["gui.fontsub.rule.missing_regions_hdr"]      = L"置換先フォントに不足している置換元領域 (%zu個)";
    m["gui.fontsub.rule.missing_regions_desc"]     = L"置換元フォントグループには含まれますが置換先フォントに存在しない領域です。各領域をカバーするインストール済みフォントのみが補完候補に表示されます。";
    m["gui.fontsub.rule.missing_regions_none"]     = L"✓ 置換先フォントが置換元フォントグループの主要な文字領域をすべてカバーしています。";
    m["gui.fontsub.rule.global_regions_hdr"]       = L"グローバル主要文字領域サポート (%zu個)";
    m["gui.fontsub.rule.global_regions_desc"]      = L"置換元フォントグループがサポートする主要な文字領域が既定で表示されます。下のボタンから他のグローバル主要文字領域を追加して個別フォントを指定できます。";
    m["gui.fontsub.rule.add_region_btn"]           = L"+ 文字領域サポートを追加";
    m["gui.fontsub.rule.add_region_tip"]           = L"置換元フォントグループにない別の主要文字領域を追加して代替フォントを指定します。";
    m["gui.fontsub.rule.remove_region_tip"]        = L"追加した文字領域を削除";
    m["gui.fontsub.rule.region_fallback_sys_hint"] = L"未指定 — システム標準フォントで描画";
    m["gui.fontsub.rule.region_fallback_allow_missing"] = L"未指定 — 文字化け (□) 表示を許容";
    m["gui.fontsub.rule.region_fallback_keep_target_hint"] = L"未指定 — 置換先フォントを維持";
    m["gui.fontsub.rule.region_fallback_add_tip"]  = L"この文字領域をカバーする補完フォントを指定";
    m["gui.fontsub.rule.region_fallback_placeholder"] = L"この領域に対応するフォントを入力または選択...";
    m["gui.fontsub.rule.region_not_covered_warn"]  = L"このフォントは該当の文字領域を十分にカバーしていません";
    m["gui.fontsub.rule.region_no_installed_fonts"]= L"この文字領域に対応するインストール済みフォントがありません";
    m["gui.fontsub.slot.fallback_sys_default"]     = L"未指定・非対応の文字領域はシステム UI 標準フォントで描画する";
    m["gui.fontsub.slot.fallback_sys_default_tip"] = L"オンにすると、下で補完フォントを指定していない不足領域や非対応文字を Windows システム UI 標準フォントで描画します。オフにすると未指定領域で豆腐 (□) が表示される場合があります。";
    m["gui.fontsub.slot.missing_regions_hdr"]      = L"このフォントで描画できない主要文字領域 (%zu個)";
    m["gui.fontsub.slot.missing_regions_desc"]     = L"日中韓 (CJK) および世界の主要文字領域のうち、このフォントに含まれない領域です。各領域をカバーするインストール済みフォントのみが補完候補に表示されます。";
    m["gui.fontsub.slot.missing_regions_none"]     = L"✓ このフォントは主要文字領域 (英数字・欧州言語・日本語・韓国語・中国語・記号) をすべてカバーしています。";
    m["gui.fontsub.slot.region_fallback_sys_hint"] = L"未指定 — システム UI 標準フォントで描画";
    m["gui.fontsub.region.latin_basic"]            = L"基本ラテン文字 (英字・数字)";
    m["gui.fontsub.region.latin_ext"]              = L"拡張ラテン文字 (欧州アクセント記号)";
    m["gui.fontsub.region.vietnamese"]             = L"ベトナム語";
    m["gui.fontsub.region.greek"]                  = L"ギリシャ文字";
    m["gui.fontsub.region.cyrillic"]               = L"キリル文字 (ロシア語など)";
    m["gui.fontsub.region.hebrew"]                 = L"ヘブライ文字";
    m["gui.fontsub.region.arabic"]                 = L"アラビア文字";
    m["gui.fontsub.region.thai"]                   = L"タイ文字";
    m["gui.fontsub.region.devanagari"]             = L"デーヴァナーガリー文字 (ヒンディー語など)";
    m["gui.fontsub.region.hangul"]                 = L"ハングル (韓国語)";
    m["gui.fontsub.region.jp_kana"]                = L"日本語仮名 (ひらがな・カタカナ)";
    m["gui.fontsub.region.cjk_jp"]                 = L"日本語漢字 (新字体・国字)";
    m["gui.fontsub.region.cjk_sc"]                 = L"中国語簡体字";
    m["gui.fontsub.region.cjk_tc"]                 = L"中国語繁体字・韓国漢字";
    m["gui.fontsub.region.symbols"]                = L"一般記号・句読点・通貨記号";
    m["gui.fontsub.master_enable"]       = L"フォント置換機能を有効にする";
    m["gui.fontsub.btn_save_apply"]      = L"保存して適用";
    m["gui.fontsub.dirty_hint"]          = L"未保存の変更があります — [保存して適用] を押して反映してください。";
    m["gui.fontsub.saved_active"]        = L"適用中 · 共通スタイル %s · ルール %zu件";
    m["gui.fontsub.saved_active_v2"]     = L"適用中 · Windows UI %s · 共通スタイル %s · グループ別ルール %zu件";
    m["gui.fontsub.saved_active_v3"]     = L"適用中 · グループ別ルール %s (%zu件) · Windows UI %s · 共通スタイル %s";
    m["gui.fontsub.saved_off"]           = L"無効 — 各タブタイトル横のチェックボックスをオンにして [保存して適用] を押すと有効になります。";
    m["gui.fontsub.saved_reboot_needed"] = L"⚠ 保存済み · レガシー Windows UI へ完全に適用するにはシステムの再起動を推奨します";
    m["gui.fontsub.reboot.dlg_title"]    = L"システムの再起動を推奨";
    m["gui.fontsub.reboot.dlg_hdr_apply"]   = L"レガシー Windows UI フォント置換を完全に反映するには、システムを再起動することをおすすめします。";
    m["gui.fontsub.reboot.dlg_hdr_restore"] = L"レガシー Windows UI フォントを初期値へ完全に復元するには、システムを再起動することをおすすめします。";
    m["gui.fontsub.reboot.dlg_body"]     = L"Windows は、レガシーダイアログ・メニュー・タイトルバー・エクスプローラーアイコンで使用されるシステムフォントマッピング (FontSubstitutes / WindowMetrics) を起動時にカーネルへ読み込みます。\n\n変更内容は安全に保存されており、システムを再起動するとレガシー Windows UI 全般へ反映されます。(saeot を無効化またはアンインストールすると、元の Windows 標準フォントへ自動復元されます。)";
    m["gui.fontsub.reboot.dlg_areas_lbl"]= L"再起動を推奨する変更領域: %s";
    m["gui.fontsub.reboot.dlg_admin_note"]= L"注意: 管理者権限のバックグラウンドエンジンが実行されていないため、HKLM システムフォントマッピング (MS Shell Dlg / Segoe UI) はスキップされました。レガシーシステムダイアログまで完全に適用するには、インストーラーまたは管理者権限で 'saeot_cli install' を実行してください。";
    m["gui.fontsub.reboot.dlg_close"]    = L"OK (後で再起動)";
    m["gui.fontsub.reboot.banner_title"] = L"システムの再起動を推奨 — レガシー Windows UI フォント変更が保留中";
    m["gui.fontsub.reboot.banner_desc"]  = L"Windows 起動時に読み込まれるレガシーシステムフォント設定 (%s) が変更されました。レガシーダイアログ・メニュー・タイトルバー・エクスプローラーへ完全に反映するにはシステムを再起動することをおすすめします。";
    m["gui.fontsub.reboot.banner_desc_restore"] = L"レガシー Windows UI システムフォント設定 (%s) が初期値に復元されました。システムを再起動すると完全に元の状態に戻ります。";

    // CLI
    m["cli.banner"]             = L"  saeot (새옷) v%s [%s] — Windows 10/11 用 macOS フォント＆カラー絵文字コントローラー";
    m["cli.priv.admin"]         = L"[管理者権限] — 全 Windows UI 適用および最高権限での自動起動登録が可能";
    m["cli.priv.user"]          = L"[標準ユーザー権限] — 一般アプリの制御が可能 (全 UI／自動起動登録は管理者権限を推奨)";
    m["cli.priv.line"]          = L"  現在のターミナル権限: %s\n";
    m["cli.usage.cmds"]         =
        L"\n[主なコマンド]\n"
        L"  saeot_cli on                saeot を有効化 (エンジン自動起動)        [標準 / 全UIは管理者推奨]\n"
        L"  saeot_cli off               Windows 標準フォントへ即座に切替 (待機)  [標準権限]\n"
        L"  saeot_cli status [--brief|--font <フォント>] 描画・置換・循環・キャッシュ・診断の統合レポート [標準権限]\n"
        L"  saeot_cli style <名前>      スタイル: classic-grayscale|sequoia|light|strong|classic\n"
        L"  saeot_cli pixel <モード>    ピクセルモード: grayscale|rgb|bgr|aliased [標準権限]\n"
        L"  saeot_cli hinting <モード>  ヒンティング: none|light|normal          [標準権限]\n"
        L"  saeot_cli subpixel <段階>   サブピクセル位置: 1|2|4|8                [標準権限]\n"
        L"  saeot_cli lcdfilter <モード> LCD フィルター: light|default|none      [標準権限]\n"
        L"  saeot_cli ebdt <オプション> EBDT 無視: on|off|list|cache|refresh     [標準権限]\n"
        L"  saeot_cli fontsub [コマンド] フォント置換設定の確認と編集            [標準権限]\n"
        L"  saeot_cli macinput [コマンド] macOS キー入力 (特殊文字・サブワード) 設定/制御 [標準権限]\n"
        L"  saeot_cli chromium-boost <m> Chromium ブースト: off|hanja|all        [標準権限]\n"
        L"  saeot_cli channel <ch>      アップデートチャンネル: release|beta     [標準権限]\n"
        L"  saeot_cli diagnose [フィルタ] 実行中アプリのサブシステム・エンジン・フック診断 [標準権限]\n"
        L"  saeot_cli logs [clear]      互換性診断ログ (JSONL) の確認・消去      [標準権限]\n"
        L"  saeot_cli update            GitHub Releases の最新バージョンを確認   [標準権限]\n"
        L"  saeot_cli upgrade [-y]      新版ダウンロード・更新・再起動一覧表示   [★ 管理者 UAC]\n"
        L"  saeot_cli terms [release|beta] 利用規約の全文を表示 (正式版/ベータ版) [標準権限]\n"
        L"  saeot_cli lang <コード>     言語変更: auto|ko|en|ja|(lang/*.lang)    [標準権限]\n"
        L"  saeot_cli theme <モード>    UI テーマ: auto(system)|light|dark       [標準権限]\n"
        L"  saeot_cli reset             フォント設定を初期値へリセット           [標準権限]\n"
        L"  saeot_cli gui               設定およびリアルタイムプレビュー画面を開く [標準権限]\n"
        L"  saeot_cli stop              saeot を完全停止して Windows 標準へ復元  [標準 / 管理者アプリ停止時は管理者]\n"
        L"\n[インストール / アンインストール (起動時自動実行)]\n"
        L"  saeot_cli install           自動起動タスク登録＋即時開始             [★ 管理者権限推奨]\n"
        L"  saeot_cli uninstall [--delete-settings|--keep-settings]\n"
        L"                              自動起動解除＋停止＋標準フォント復元     [★ 管理者権限推奨]\n"
        L"\n[利用規約および緊急復元のご案内]\n"
        L"  • 本プログラムをインストール・実行・使用すると、現在のチャンネル (正式版/ベータ版) の\n"
        L"    利用規約 ('saeot_cli terms') に同意したものとみなされます。\n"
        L"  • 管理者権限でインストールするとタスクバー・エクスプローラー・WinUI/UWP・管理者アプリまで適用されます。\n"
        L"  • 緊急復元ショートカット: Ctrl + Alt + Shift + F12\n\n";
    m["cli.status.hdr"]         = L"\n[saeot ステータス]\n";
    m["cli.status.stopped"]     = L"  動作状態:       ○ 停止中 (Windows 標準フォントレンダリング)\n";
    m["cli.status.cfg"]         = L"  設定ファイル:   %s\n";
    m["cli.status.install_verified"] = L"  実行パス:       ✓ 正規インストールパスから実行中 (%s)\n";
    m["cli.status.install_mismatch"] = L"  実行パス:       ⚠ インストール外パスから実行中 (%s | 公式パス: %s)\n";
    m["cli.status.install_portable"] = L"  実行パス:       ○ 未インストール (ポータブル／ビルド) パス (%s)\n";
    m["cli.status.lang"]        = L"  表示言語:       %s (現在: %s)\n";
    m["cli.status.theme"]       = L"  UI テーマ:      %s (現在: %s)\n";
    m["cli.status.hint_on"]     = L"  ヒント:         'saeot_cli on' で即座に有効化できます。\n\n";
    m["cli.status.active_val"]  = L"● 有効 (macOS FreeType レンダリング適用中)";
    m["cli.status.inactive_val"]= L"○ 一時停止 (Windows 標準フォントで待機中)";
    m["cli.status.state"]       = L"  動作状態:       %s\n";
    m["cli.status.priv"]        = L"  エンジン権限:   %s (IPC: %s)\n";
    m["cli.status.priv_admin"]  = L"管理者権限 (全 UI + WinUI/UWP/管理者アプリに適用)";
    m["cli.status.priv_user"]   = L"標準権限 (一部システム／管理者アプリは制限 — 管理者での再実行を推奨)";
    m["cli.status.style"]       = L"  スタイル:       %s\n";
    m["cli.status.pixel"]       = L"  ピクセル設定:   %s | ヒンティング: %s | サブピクセル: 1/%upx | LCDフィルター: %s\n";
    m["cli.status.titlebar"]    = L"  タイトルバー絵文字: %s\n";
    m["cli.status.tb_on"]       = L"有効 (レガシー Win32 ウィンドウのカラー絵文字に対応)";
    m["cli.status.tb_off"]      = L"無効";
    m["cli.status.ebdt"]        = L"  EBDT 無視:      %s\n";
    m["cli.status.chromium_boost"] = L"  Chromium ブースト: %s (%s)\n";
    m["cli.status.channel"]     = L"  更新チャンネル: %s (%s)\n";
    m["cli.status.fontsub_on"]  = L"  フォント置換:   ● 有効 (共通スタイル: %s | ルール: %zu件)\n";
    m["cli.status.fontsub_off"] = L"  フォント置換:   ○ オフ (登録済みルール: %zu件)\n";
    m["cli.status.ebdt_on"]     = L"有効 (埋め込みビットマップを無視・滑らかなアウトライン描画)";
    m["cli.status.ebdt_off"]    = L"無効 (一致サイズでフォント内蔵ビットマップを使用)";
    m["cli.status.ebdt_mirror_valid"]   = L"  EBDT ミラー:    ● 有効・フォント別ミラー適用中 (%zu/%zu 検証済み | Edge/Chrome 選択 %lld回)\n";
    m["cli.status.ebdt_mirror_warn"]    = L"  EBDT ミラー:    ▲ 要確認 (%zu/%zu 有効 — 'saeot_cli ebdt cache' で一括キャッシュ)\n";
    m["cli.status.ebdt_mirror_standby"] = L"  EBDT ミラー:    ○ 待機中 (%zu/%zu キャッシュ済み — EBDT 無視オフ、元フォントを使用)\n";
    m["cli.status.ebdt_mirror_empty"]   = L"  EBDT ミラー:    — システム EBDT フォントなし (0件)\n";
    m["cli.status.procs"]       = L"  適用プロセス:   %ld件 (サービス PID %ld / トレイ PID %ld)\n";
    m["cli.status.cig"]         = L"  Chromium CIG:   %ld個の保護レンダラー (Avalon.Graphics macOS ガンマ・コントラスト自動同期)\n";
    m["cli.status.stats"]       = L"  描画統計:       グリフ %lld回 (GDI %lld / DirectWrite %lld / 安全フォールバック %lld)\n";
    m["cli.status.tuning"]      = L"  光学微調整:     ストローク %.2f | ガンマ %.2f | ライトコントラスト %.2f | ダークコントラスト %.2f\n";
    m["cli.status.diag_ok"]     = L"  診断ログ:       ● 正常 (レンダリング／互換性エラーなし | %s)\n\n";
    m["cli.status.diag_alert"]  = L"  診断ログ:       ▲ 互換性エラー %zu件検出 (最新: %s / %s — 'saeot_cli logs' で確認)\n\n";
    m["cli.logs.hdr"]           = L"\n[saeot 互換性診断ログ (JSONL)]\n  ログパス:   %s\n  検出エラー: 合計 %zu件 (最新 %zu件を表示)\n";
    m["cli.logs.empty"]         = L"  記録されているレンダリング／互換性エラーイベントはありません。\n\n";
    m["cli.logs.cleared"]       = L"[saeot] ✓ 診断ログを消去し、互換性アラートを解除しました。\n";
    m["cli.msg.terms_hint"]     = kAppIsBetaBuild
        ? L"  [ベータ版利用規約] 事前配布ベータビルドを使用すると、互換性リスクおよびローカルエラーログ記録に同意したものとみなされます。('saeot_cli terms' で全文確認)\n"
        : L"  [正式版利用規約] 本ソフトを使用すると、動作方式・互換性案内およびローカルエラーログ記録に同意したものとみなされます。('saeot_cli terms' で全文確認)\n";
    m["cli.msg.on"]             = L"[saeot] ● macOS フォントレンダリングを有効にしました。\n";
    m["cli.msg.on_user_warn"]   = L"  [案内] 標準ユーザー権限で実行中です。WinUI/UWP や管理者アプリにも適用するには、管理者 PowerShell で 'saeot_cli install' を実行してください。\n";
    m["cli.msg.off"]            = L"[saeot] ○ 一時停止しました — 直ちに Windows 標準フォントへ切り替えました。\n";
    m["cli.msg.stop"]           = L"[saeot] ■ 完全に停止しました — Windows 11 標準フォントレンダリングを復元しました。\n";
    m["cli.msg.reset"]          = L"[saeot] ↺ すべてのフォント・ピクセル設定を初期値 (macOS Classic Grayscale) に復元・保存しました。\n";
    m["cli.msg.style_ok"]       = L"[saeot] スタイルプリセットを保存・適用しました: %s\n";
    m["cli.msg.style_err"]      = L"[エラー] 不明なスタイル '%s' (指定可能: classic-grayscale | sequoia | light | strong | classic)\n";
    m["cli.msg.pixel_ok"]       = L"[saeot] ピクセルモードを保存・適用しました: %s\n";
    m["cli.msg.pixel_err"]      = L"[エラー] 不明なピクセルモード '%s' (指定可能: grayscale | rgb | bgr | aliased)\n";
    m["cli.msg.hint_ok"]        = L"[saeot] ヒンティングモードを保存・適用しました: %s\n";
    m["cli.msg.hint_err"]       = L"[エラー] 不明なヒンティングモード '%s' (指定可能: none | light | normal)\n";
    m["cli.msg.sub_ok"]         = L"[saeot] サブピクセル位置精度を保存・適用しました: 1/%upx\n";
    m["cli.msg.sub_err"]        = L"[エラー] 不明なサブピクセル段階 '%s' (指定可能: 1 | 2 | 4 | 8)\n";
    m["cli.msg.lcd_ok"]         = L"[saeot] LCD フィルターを保存・適用しました: %s\n";
    m["cli.msg.lcd_err"]        = L"[エラー] 不明な LCD フィルター '%s' (指定可能: light | default | none)\n";
    m["cli.msg.ebdt_ok_on"]     = L"[saeot] EBDT 埋め込みビットマップ無視を有効にしました — すべての EBDT フォントを滑らかな macOS アウトラインで描画します。\n";
    m["cli.msg.ebdt_ok_off"]    = L"[saeot] EBDT 埋め込みビットマップ無視を無効にしました — 一致サイズではフォント内蔵ビットマップを使用します。\n";
    m["cli.msg.ebdt_err"]       = L"[エラー] 不明な EBDT オプション '%s' (指定可能: on | off | list | cache | refresh)\n";
    m["cli.msg.ebdt_cache_ok"]  = L"[saeot] ● システム EBDT フォントの一括キャッシュおよび検証が完了しました: %zu/%zu件のミラーが有効\n";
    m["cli.msg.ebdt_list_hdr"]  = L"\n[システム／ユーザーにインストール済みの EBDT/EBLC フォント: %zu件 | ミラーキャッシュ: %zu/%zu 有効]\n";
    m["cli.msg.ebdt_list_empty"]= L"  (EBDT 埋め込みビットマップテーブルを含むフォントは見つかりませんでした。)\n\n";
    m["cli.msg.lang_ok"]        = L"[saeot] 言語設定を保存しました: %s (現在の言語: %s)\n";
    m["cli.msg.theme_ok"]       = L"[saeot] UI テーマを保存・適用しました: %s (現在適用中: %s)\n";
    m["cli.msg.theme_err"]      = L"[エラー] 不明な UI テーマ '%s' (指定可能: auto | system | light | dark)\n";
    m["cli.msg.chromium_boost_ok"]  = L"[saeot] Chromium ブラウザーブーストモードを保存・適用しました: %s (%s)\n";
    m["cli.msg.chromium_boost_err"] = L"[エラー] 不明な Chromium ブーストモード '%s' (指定可能: off | hanja | all)\n";
    m["cli.msg.channel_ok"]         = L"[saeot] アップデートチャンネルを保存しました: %s (%s)\n";
    m["cli.msg.channel_err"]        = L"[エラー] 不明なアップデートチャンネル '%s' (指定可能: release | beta)\n";
    m["cli.msg.update_banner"]      = L"  ★ [アップデート · %s チャンネル] 新バージョン %s (%s) が利用可能 (現在 v%s) — 'saeot_cli upgrade' で更新\n";
    m["cli.msg.install_user"]   = L"\n[権限の案内] 標準ユーザー権限でインストールしています。全 Windows 11 UI に適用するには管理者 PowerShell での実行を推奨します。\n\n";
    m["cli.msg.install_admin"]  = L"[saeot] ★ 管理者権限の自動起動タスクを登録しました (Task Scheduler /RL HIGHEST: %d/%d)。\n";
    m["cli.msg.install_hkcu"]   = L"[saeot] 標準ユーザー権限の自動起動エントリーを登録しました (HKCU\\Run)。\n";
    m["cli.msg.install_done"]   = L"[saeot] ● インストールと起動が完了しました。トレイアイコンが緑色であれば有効状態です。(緊急復元: Ctrl+Alt+Shift+F12)\n";
    m["cli.msg.uninstall_user"] = L"[権限の案内] 標準ユーザー権限でアンインストールしています。管理者用の自動起動タスクを削除するには管理者 PowerShell での実行を推奨します。\n";
    m["cli.msg.uninstall_done"] = L"[saeot] ✓ アンインストールを完了し、Windows 標準フォントを復元しました。\n";
    m["cli.msg.busy"]           = L"[待機] 別の saeot 処理が実行中のためタイムアウトしました。しばらくしてから再度お試しください。\n";
    m["cli.msg.upgrade_busy"]   = L"[待機] 別の saeot アップグレードまたはインストールがすでに進行中です。完了後に再度お試しください。\n";
    m["cli.msg.unknown_cmd"]    = L"[エラー] 不明なコマンド '%s'。'saeot_cli help' で使い方を確認してください。\n";

    // CLI Font Substitution
    m["cli.fontsub.hdr"]            = L"\n[saeot フォント置換設定]\n";
    m["cli.fontsub.config_path"]    = L"  設定ファイル:       %s\n";
    m["cli.fontsub.priority_line"]  = L"  適用優先順位:       1位 フォントグループ別置換ルール  >  2位 Windows UI システムフォント置換  >  3位 共通スタイル代表フォント置換\n";
    m["cli.fontsub.master_state"]   = L"  フォント置換有効:   %s\n";
    m["cli.fontsub.winui_state"]    = L"  Windows UI 置換:    %s\n";
    m["cli.fontsub.common_state"]   = L"  共通スタイル置換:   %s\n";
    m["cli.fontsub.winui_toggled"]  = L"[saeot] Windows UI システムフォント置換を保存・適用しました: %s\n";
    m["cli.fontsub.winui_set"]      = L"[saeot] Windows UI [%s] フォントを保存・適用しました: %s\n";
    m["cli.fontsub.winui_size_set"]     = L"[saeot] Windows UI [%s] のフォントサイズを保存・適用しました: %d pt\n";
    m["cli.fontsub.winui_size_cleared"] = L"[saeot] Windows UI [%s] のフォントサイズをシステム既定（%d pt）に戻しました。\n";
    m["cli.fontsub.err_size"]           = L"[saeot] エラー: フォントサイズは %d〜%d の整数（pt）または default/clear を指定してください。\n";
    m["cli.fontsub.on_label"]       = L"● 有効";
    m["cli.fontsub.off_label"]      = L"○ 無効";
    m["cli.fontsub.sys_default"]    = L"(未指定 — システム標準)";
    m["cli.fontsub.not_installed"]  = L" [未インストール — システム標準を使用]";
    m["cli.fontsub.not_inst_src"]   = L" [未インストール]";
    m["cli.fontsub.rules_hdr"]      = L"\n  [1位 · フォントグループ別置換ルール: %s (%zu件)]\n";
    m["cli.fontsub.rules_toggled"]  = L"[saeot] フォントグループ別置換ルールを保存・適用しました: %s\n";
    m["cli.fontsub.rules_empty"]    = L"    (登録されたルールがありません。'saeot_cli fontsub add \"元1,元2\" \"置換先フォント\"' で追加してください。)\n";
    m["cli.fontsub.saved_on"]       = L"[saeot] ● フォント置換機能を有効にして保存・適用しました。\n";
    m["cli.fontsub.saved_off"]      = L"[saeot] ○ フォント置換機能を無効にして保存・適用しました。\n";
    m["cli.fontsub.common_toggled"] = L"[saeot] 共通スタイルフォント置換を保存・適用しました: %s\n";
    m["cli.fontsub.common_set"]     = L"[saeot] 共通スタイル [%s] 代表フォントを保存・適用しました: %s\n";
    m["cli.fontsub.common_warn_missing"] = L"  [注意] '%s' は現在のシステムにインストールされていないため、適用時はシステム標準が使用されます。\n";
    m["cli.fontsub.rule_added"]     = L"[saeot] ルール #%zu を追加・適用しました。\n";
    m["cli.fontsub.rule_updated"]   = L"[saeot] ルール #%zu を更新・適用しました。\n";
    m["cli.fontsub.rule_removed"]   = L"[saeot] ルール #%zu を削除・適用しました。\n";
    m["cli.fontsub.rules_cleared"]  = L"[saeot] すべてのカスタムフォント置換ルール (%zu件) を削除・適用しました。\n";
    m["cli.fontsub.err_index"]      = L"[エラー] 無効なルール番号 '%s' (有効範囲: 0 .. %zu)\n";
    m["cli.fontsub.err_src_index"]  = L"[エラー] 置換元フォント '%s' がルール #%zu に見つかりません。\n";
    m["cli.fontsub.err_args"]       = L"[エラー] 引数が不足しているか無効です。'saeot_cli fontsub help' で使い方を確認してください。\n";
    m["cli.fontsub.installed_hdr"]  = L"\n[システムインストール済みフォント一覧: %zu件]\n";
    m["cli.fontsub.fallback_toggled"]     = L"[saeot] ルール #%zu のシステム標準フォントフォールバックを保存・適用しました: %s\n";
    m["cli.fontsub.region_set"]           = L"[saeot] ルール #%zu [%s] の補完フォントを保存・適用しました: %s\n";
    m["cli.fontsub.region_cleared"]       = L"[saeot] ルール #%zu [%s] の補完フォントを解除・適用しました。\n";
    m["cli.fontsub.region_warn_uncovered"]= L"  [警告] フォント '%s' は [%s] の文字領域を十分にカバーしていません。\n";
    m["cli.fontsub.err_region"]           = L"[エラー] 不明な文字領域 '%s'。'saeot_cli fontsub regions' で有効なキー一覧を確認してください。\n";
    m["cli.fontsub.regions_hdr"]          = L"\n[対応する文字領域キー一覧 (%zu件)]\n";
    m["cli.fontsub.rule_fallback_line"]   = L"      未カバー領域のシステム標準フォールバック: %s\n";
    m["cli.fontsub.rule_missing_line"]    = L"      置換先に不足している置換元領域:           %s\n";
    m["cli.fontsub.rule_region_fb_line"]  = L"      領域別の補完フォント:                     %s\n";
    m["cli.fontsub.winui_fallback_toggled"]  = L"[saeot] Windows UI [%s] の未指定領域システム UI 標準フォールバックを保存・適用しました: %s\n";
    m["cli.fontsub.winui_region_set"]        = L"[saeot] Windows UI [%s] [%s] の補完フォントを保存・適用しました: %s\n";
    m["cli.fontsub.winui_region_cleared"]    = L"[saeot] Windows UI [%s] [%s] の補完フォントを解除・適用しました。\n";
    m["cli.fontsub.common_fallback_toggled"] = L"[saeot] 共通スタイル [%s] の未指定領域システム UI 標準フォールバックを保存・適用しました: %s\n";
    m["cli.fontsub.common_region_set"]       = L"[saeot] 共通スタイル [%s] [%s] の補完フォントを保存・適用しました: %s\n";
    m["cli.fontsub.common_region_cleared"]   = L"[saeot] 共通スタイル [%s] [%s] の補完フォントを解除・適用しました。\n";
    m["cli.fontsub.slot_fallback_line"]      = L"      未指定領域のシステム UI 標準フォールバック: %s\n";
    m["cli.fontsub.slot_missing_line"]       = L"      描画不可の主要文字領域:                     %s\n";
    m["cli.fontsub.slot_region_fb_line"]     = L"      領域別の補完フォント:                       %s\n";
    m["cli.fontsub.cycle_blocked_tag"]    = L" [循環参照ブロック — 実行時は未使用]";
    m["cli.fontsub.cycle_ok"]             = L"  循環参照チェック:   ✓ 循環置換の競合はありません\n";
    m["cli.fontsub.cycle_found"]          = L"  循環参照チェック:   ⚠ 循環競合を %zu件検出 (該当の置換先はレンダリング時に自動無視)\n";
    m["cli.fontsub.reboot_required"]= L"\n[!] システムの再起動を推奨\n  レガシー Windows UI システムフォント領域 (%s) が変更されました。\n  Windows 起動時に読み込まれる領域のため、完全に反映するにはシステムを再起動することをおすすめします。\n";
    m["cli.fontsub.reboot_restore"] = L"\n[!] システムの再起動を推奨\n  レガシー Windows UI システムフォント領域 (%s) が初期値に復元されました。\n  Windows 標準フォントへ完全に元に戻すにはシステムを再起動することをおすすめします。\n";
    m["cli.fontsub.reboot_admin_note"] = L"  [注意] 管理者権限のバックグラウンドエンジンが未実行のため、HKLM FontSubstitutes (MS Shell Dlg / Segoe UI) は同期されませんでした。\n         管理者ターミナルで実行するか、'saeot_cli install' でバックグラウンドエンジンを登録してください。\n";
    m["cli.fontsub.usage"]          =
        L"\n[saeot_cli fontsub の使い方]\n"
        L"  優先順位: 1位 フォントグループ別置換ルール  >  2位 Windows UI システムフォント  >  3位 共通スタイル\n\n"
        L"  saeot_cli fontsub [status|list]                              現在のフォント置換設定と優先順位調整を確認\n"
        L"  saeot_cli fontsub on | off                                   フォント置換機能全体を有効化 / 無効化\n"
        L"  saeot_cli fontsub rules on | off                             フォントグループ別置換ルールを有効化 / 無効化\n"
        L"  saeot_cli fontsub winui on | off                             Windows UI システムフォント置換を有効化 / 無効化\n"
        L"  saeot_cli fontsub winui <コンポーネント> <フォント|clear>    Windows UI コンポーネント別のフォントを指定\n"
        L"  saeot_cli fontsub winui fallback <コンポーネント> on|off     Windows UI の未指定領域システム UI 標準フォールバック\n"
        L"  saeot_cli fontsub winui region <コンポーネント> <領域> <フォント|clear> Windows UI の不足領域補完フォントを指定/解除\n"
        L"      コンポーネント: system | caption | smcaption | menu | message | status | icon\n"
        L"  saeot_cli fontsub common on | off                            共通スタイルフォント置換を有効化 / 無効化\n"
        L"  saeot_cli fontsub common sans|serif|mono <フォント|clear>    代表フォントを指定 (clear でシステム標準へ復元)\n"
        L"  saeot_cli fontsub common fallback sans|serif|mono on|off     共通スタイルの未指定領域システム UI 標準フォールバック\n"
        L"  saeot_cli fontsub common region <スタイル> <領域> <フォント|clear> 共通スタイルの不足領域補完フォントを指定/解除\n"
        L"  saeot_cli fontsub add <元1,元2,...> <置換先フォント>         1 位のフォントグループ別置換ルールを追加\n"
        L"  saeot_cli fontsub edit <行番号> <元1,...> <置換先>           既存ルール行を編集 (0 始まり)\n"
        L"  saeot_cli fontsub add-source <行番号> <元フォント>           ルールに置換元フォントを追加\n"
        L"  saeot_cli fontsub remove-source <行番号> <番号|名前>         ルールから特定の置換元フォントを削除\n"
        L"  saeot_cli fontsub set-target <行番号> <置換先|clear>         ルールの置換先フォントを変更またはクリア\n"
        L"  saeot_cli fontsub fallback <行番号> on|off                   未カバー領域のシステム標準フォールバック切替\n"
        L"  saeot_cli fontsub region <行番号> <領域> <フォント|clear>    不足領域の補完フォントを指定または解除\n"
        L"  saeot_cli fontsub regions [行番号|領域]                      対応文字領域一覧または対応フォントを検索\n"
        L"  saeot_cli fontsub remove <行番号>                            指定したルール行を削除\n"
        L"  saeot_cli fontsub clear                                      すべてのカスタム置換ルールを削除\n"
        L"  saeot_cli fontsub installed [検索語]                         システム登録済みフォント名を検索・一覧表示\n\n";

    // macOS Keyboard Input (Special Characters + Subword Navigation)
    m["menu.macinput.chars"]            = L"macOS 特殊文字ショートカット";
    m["menu.macinput.subword"]          = L"macOS 風サブワードカーソル移動";
    m["balloon.macinput_saved.title"]   = L"macOS キー入力設定を適用しました";
    m["balloon.macinput_saved.msg"]     = L"特殊文字ショートカット: %s · サブワード移動: %s";
    m["gui.macinput.page_title"]        = L"macOS キー入力支援";
    m["gui.macinput.exp_badge"]         = L"実験的";
    m["gui.macinput.exp_desc"]          = L"macOS の ⌥ 特殊文字ショートカットと、CamelCase・記号区切りのサブワード移動・削除を Windows 上で提供します。";
    m["macinput.trigger.capslock"]      = L"CapsLock";
    m["macinput.trigger.auto_kr106"]    = L"自動 (韓国語 103/106 キー検出 → 左 Alt)";
    m["macinput.trigger.auto_std"]      = L"自動 (標準キーボード検出 → 左右 Alt)";
    m["macinput.trigger.lalt"]          = L"左 Alt (Left Alt)";
    m["macinput.trigger.ralt"]          = L"右 Alt (Right Alt / AltGr)";
    m["macinput.trigger.bothalt"]       = L"左右 Alt (Left / Right Alt)";
    m["macinput.trigger.rctrl"]         = L"右 Ctrl (Right Ctrl)";
    m["macinput.trigger.ctrlalt"]       = L"Ctrl + Alt 同時押し";
    m["macinput.trigger_sym.capslock"]  = L"⇪";
    m["macinput.trigger_sym.lalt"]      = L"左 ⌥";
    m["macinput.trigger_sym.ralt"]      = L"右 ⌥";
    m["macinput.trigger_sym.bothalt"]   = L"左右 ⌥";
    m["macinput.trigger_sym.rctrl"]     = L"右 ⌃";
    m["macinput.trigger_sym.ctrlalt"]   = L"⌃ + ⌥";
    m["macinput.deadkey.none"]          = L"結合なし";
    m["macinput.deadkey.combine"]       = L"結合記号入力を有効化";
    m["gui.macinput.capslock_advantage"]= L"CapsLock をトリガーキーにすると左手のホームポジションからすぐに押せ、Windows・ブラウザー・IDE の既存 Alt/Ctrl ショートカットと一切競合しません。他キーを組み合わせず単押し・長押しした場合は、元の CapsLock 動作もそのまま維持されます。";
    m["gui.macinput.chars.capslock_note"]= L"⇪ をトリガーキーにすると左手のホームポジションからすぐに押せ、既存の ⌥/⌃ ショートカットと競合しません。単独での単押し・長押し時は元の ⇪ 動作もそのまま維持されます。";
    m["macinput.fallback.ctrl"]         = L"Windows の単語移動・削除 (Ctrl+←/→/BS/Del) へフォールバック";
    m["macinput.fallback.passthrough"]  = L"元の入力 (トリガーキー + ←/→/BS/Del) をそのまま通す";
    m["gui.macinput.safety_title"]      = L"アンチチート・ゲーム自動保護およびフック即時解除";
    m["gui.macinput.safety_desc"]       = L"どちらの機能も既定ではオフです。有効な機能がない場合やアンチチート・保護対象ゲームが起動すると、キーボードフック (WH_KEYBOARD_LL) はシステムから完全に解除されます。";
    m["gui.macinput.tab.chars"]         = L"macOS 特殊文字ショートカット";
    m["gui.macinput.tab.subword"]       = L"macOS 風サブワード移動";
    m["gui.macinput.chars.title"]       = L"macOS ⌥ 特殊文字ショートカット (94種 · 物理キー位置基準)";
    m["gui.macinput.chars.desc"]        = L"IME の入力状態に関わらず、物理キー位置基準で macOS の特殊文字を入力します。デッドキー 5種 (` · E · U · I · N) は「結合なし」または「結合記号入力を有効化」から選択でき、チェックを外した項目は元の入力のまま通過します。";
    m["gui.macinput.chars.trigger_lbl"] = L"既定のトリガーキー";
    m["gui.macinput.chars.deadkey_lbl"] = L"結合記号の入力方式";
    m["gui.macinput.kb_badge_kr106"]    = L"検出キーボード: 韓国語 103/106 キー — 自動選択時は左 Alt を使用 (右の韓/英キーを保護)";
    m["gui.macinput.kb_badge_std"]      = L"検出キーボード: 標準キーボード — 自動選択時は左右 Alt を使用";
    m["gui.macinput.chars.kb_badge_kr106"] = L"検出キーボード: 韓国語 103/106 キー (右 ⌥ 位置は韓/英キー)";
    m["gui.macinput.chars.kb_badge_std"]   = L"検出キーボード: 標準キーボード (左右 ⌥ 利用可能)";
    m["gui.macinput.deadkey_note"]      = L"結合なし: デッドキー 5種 (%s+`, %s+E, %s+U, %s+I, %s+N) を合成待ちせずそのまま出力します。";
    m["gui.macinput.deadkey_note_combine"] = L"結合記号有効: %s+`, %s+E, %s+U, %s+I, %s+N の後に母音・N を押すと合成文字を入力します (例: %s+E → e = é, ⇧+E = É · Space = 単独記号 · ⌫/⎋ = 取消)。";
    m["gui.macinput.excl.title"]        = L"除外プログラム (元の入力を維持)";
    m["gui.macinput.excl.desc"]         = L"下に登録された実行ファイルがアクティブウィンドウの間は、キー入力を横取りせずそのまま渡します。";
    m["gui.macinput.excl.placeholder"]  = L"プロセス名を入力 (例: code.exe, idea64.exe, windowsterminal.exe)";
    m["gui.macinput.excl.add_btn"]      = L"+ 追加";
    m["gui.macinput.excl.empty"]        = L"除外プログラムは登録されていません。上の入力欄から実行ファイル名 (.exe) を追加してください。";
    m["gui.macinput.list.title"]        = L"macOS 特殊文字ショートカット一覧 (項目別に有効 / 無効)";
    m["gui.macinput.list.count"]        = L"有効: %zu / %zu個 (無効な項目は元のトリガーキー + 文字として入力されます)";
    m["gui.macinput.list.search_placeholder"] = L"キー、記号、または名前で検索 (例: Apple、ユーロ、k、2、∞)...";
    m["gui.macinput.list.enable_all"]   = L"すべて選択";
    m["gui.macinput.list.disable_all"]  = L"すべて解除";
    m["gui.macinput.list.layer1"]       = L"⌥ + キー (47個)";
    m["gui.macinput.list.layer2"]       = L"⌥ + ⇧ + キー (47個)";
    m["gui.macinput.list.layer1_fmt"]   = L"%s + キー (47個)";
    m["gui.macinput.list.layer2_fmt"]   = L"%s + ⇧ + キー (47個)";
    m["gui.macinput.list.deadkey_badge"]= L"結合なし";
    m["gui.macinput.list.deadkey_combine_badge"] = L"結合記号";
    m["gui.macinput.list.no_match"]     = L"検索条件に一致するショートカットがありません。";
    m["gui.macinput.subword.title"]     = L"macOS 風サブワード (CamelCase + 記号) カーソル移動";
    m["gui.macinput.subword.desc"]      = L"トリガーキー + ← / → (Shift 併用で範囲選択) で英字の大文字・小文字境界 (CamelCase)、略語 (XMLHttp)、数字、空白、記号の区切り単位でカーソルを移動し、トリガーキー + Backspace / Delete で前後 1 サブワードを削除します。既定ではオフで、アンチチートやゲーム実行中は自動的に一時停止します。";
    m["gui.macinput.subword.trigger_lbl"]   = L"サブワード移動のトリガーキー";
    m["gui.macinput.subword.fallback_lbl"]  = L"UI Automation でテキスト取得できない場合の動作";
    m["gui.macinput.subword.fallback_desc"] = L"カスタムキャンバス・ターミナル・パスワード欄など UI Automation によるテキスト参照ができないコントロールで、Windows 標準の単語移動・削除 (Ctrl+←/→/Backspace/Delete) へフォールバックするか、元の入力 (トリガー+←/→/BS/Del) をそのまま通すかを選択します。(非編集領域でのブラウザー戻る／進むは常に元の動作を維持)";
    m["gui.macinput.subword.example_title"] = L"サブワード区切り例とテスト入力欄";
    m["gui.macinput.subword.example_stops"] = L"区切り例: get|User|ID|_|v|2|.|cpp   ·   XML|Http|Request   ·   日本語|Test|123";
    m["gui.macinput.subword.test_default"]  = L"getUserID_v2.cpp XMLHttpRequest 日本語Test123 foo->bar";
    m["gui.macinput.btn_save_apply"]    = L"保存して適用";
    m["gui.macinput.dirty_hint"]        = L"未保存の変更があります — [保存して適用] を押して反映してください。";
    m["gui.macinput.status_summary"]    = L"特殊文字ショートカット: %s (%zu/94)   ·   サブワード移動: %s";
    m["gui.macinput.key_legend"]        = L"※ キー記号ガイド: ⇪ CapsLock · ⌥ Alt · ⌃ Ctrl · ⇧ Shift · ⌘ Win · ▤ Menu · ⌫ Backspace · ⎋ Esc";

    // Google Docs PNG fallback & VS Code / JetBrains IDE subword bridge localization
    m["gui.macinput.chars.gdocs_title"]    = L"Google Docs 拒否文字の高解像度透過 PNG 自動貼り付け";
    m["gui.macinput.chars.gdocs_exp_badge"]= L"実験的";
    m["gui.macinput.chars.gdocs_chk"]      = L"Google Docs で拒否される特殊文字の入力時に透過 PNG で自動貼り付け";
    m["gui.macinput.chars.gdocs_size_lbl"] = L"PNG 出力解像度 (2ⁿ px):";
    m["gui.macinput.chars.gdocs_desc"]     = L"Google Docs でブロック・欠落する文字 ( 内蔵 BuildAppleLogoGlyph() ベクターおよび ◊ · ﬁ · ﬂ · ˇ ˘ ˙ ˚ ˛ ˝) を現在の文字色そのままに高解像度 (既定 2048px・A4 横幅いっぱいに拡大しても鮮明) の透過 PNG にラスタライズし、Windows 11 クリップボード履歴除外フォーマット付きで ⌃+V 貼り付け後、解像度を保ったまま現在の文字サイズへ自動調整して元のクリップボードを復元します。";
    m["gui.macinput.subword.ide_sync_note"]= L"トリガーキーを変更して [保存して適用] を押すと、登録済みの VS Code 系・JetBrains IDE のキーバインドも新しいトリガーキーに合わせて自動更新されます。";

    m["macinput.vscode.auto"]           = L"自動ハイブリッド: 連携済み VS Code はマルチカーソル対応ネイティブブリッジ、未連携・Electron/Monaco アプリは TSF 読み取り (推奨)";
    m["macinput.vscode.keybindings"]    = L"Opt-in keybindings.json ネイティブ 6 コマンドブリッジ";
    m["macinput.vscode.tsf"]            = L"saeot_hook64.dll インプロセス TSF (EditContext) 読み取り";
    m["macinput.vscode.none"]           = L"介入しない";
    m["gui.macinput.subword.vscode_title"]      = L"VS Code (Cursor · Windsurf · VSCodium 等) & Electron/Monaco 対応方式";
    m["gui.macinput.subword.vscode_desc_auto"]  = L"keybindings.json 6 コマンドブリッジ登録済みの VS Code 系ではネイティブのマルチカーソルコマンドを使用し、未登録の VS Code やその他 Electron/Monaco アプリでは saeot_hook64.dll のインプロセス TSF (EditContext) 読み取りで自動対応します。";
    m["gui.macinput.subword.vscode_desc_kb"]    = L"登録済み VS Code 系エディターの keybindings.json ネイティブ 6 コマンド (cursorWordPart*/deleteWordPart*) のみを使用し、マルチカーソル移動・削除を 100% ネイティブ精度で維持します。";
    m["gui.macinput.subword.vscode_desc_tsf"]   = L"keybindings.json を変更せず、saeot_hook64.dll のインプロセス TSF (EditContext) 読み取りで現在行のテキストとキャレット位置を取得してサブワード移動・削除を行います。";
    m["gui.macinput.subword.vscode_desc_none"]  = L"VS Code 系エディターではサブワード移動・削除に一切介入せず、元のキー入力をそのまま渡します。";
    m["gui.macinput.subword.vscode_status_hdr"] = L"keybindings.json ネイティブ 6 コマンド登録状況";
    m["gui.macinput.subword.vscode_btn_install"]= L"6 コマンドを登録";
    m["gui.macinput.subword.vscode_btn_remove"] = L"登録解除";
    m["gui.macinput.subword.btn_refresh"]       = L"状態を更新";
    m["gui.macinput.subword.vscode_none_found"] = L"VS Code 系エディターのユーザー設定フォルダー (%APPDATA%\\Code·Cursor·Windsurf·VSCodium\\User) が検出されませんでした。";

    m["macinput.jetbrains.keymap"]      = L"Opt-in InDifferentHumpsMode キーマップブリッジ";
    m["macinput.jetbrains.none"]        = L"介入しない";
    m["gui.macinput.subword.jb_title"]          = L"JetBrains IDE (Rider · IntelliJ IDEA · PyCharm · WebStorm · CLion · Android Studio 等) 対応方式";
    m["gui.macinput.subword.jb_desc_keymap"]    = L"現在アクティブなキーマップを親 (parent) として保持したまま、'saeot macOS Subword' 子キーマップへ 6 つの InDifferentHumpsMode アクションを非破壊登録します。登録後に IDE を再起動するとマルチキャレットを含めネイティブに動作します。";
    m["gui.macinput.subword.jb_desc_none"]      = L"JetBrains IDE ではサブワード移動・削除に一切介入せず、元のキー入力をそのまま渡します。";
    m["gui.macinput.subword.jb_status_hdr"]     = L"JetBrains InDifferentHumpsMode キーマップ登録状況";
    m["gui.macinput.subword.jb_btn_install"]    = L"InDifferentHumpsMode キーマップを登録";
    m["gui.macinput.subword.jb_btn_remove"]     = L"登録解除 (元のキーマップへ復元)";
    m["gui.macinput.subword.jb_none_found"]     = L"JetBrains IDE または Android Studio の設定フォルダー (%APPDATA%\\JetBrains · %APPDATA%\\Google) が検出されませんでした。";

    // Developer & Development Info Card (General & Terms page)
    m["gui.gen.dev.title"]        = L"開発者・開発情報";
    m["gui.gen.dev.subtitle"]     = L"saeot (새옷) プロジェクトの開発者、オープンソースリポジトリ、および主要技術スタック情報です。";
    m["gui.gen.dev.lbl_author"]    = L"開発者";
    m["gui.gen.dev.lbl_copyright"] = L"著作権";
    m["gui.gen.dev.lbl_license"]   = L"ライセンス";
    m["gui.gen.dev.lbl_repo"]     = L"GitHub リポジトリ";
    m["gui.gen.dev.lbl_website"]  = L"公式サイト";
    m["gui.gen.dev.lbl_build"]    = L"ビルド情報";
    m["gui.gen.dev.lbl_ui_stack"] = L"UI・言語";
    m["gui.gen.dev.lbl_engine"]   = L"コアエンジン";
    m["gui.gen.dev.lbl_pipeline"] = L"対応パイプライン";
    m["gui.gen.dev.val_license"]  = L"MIT License (オープンソース・無料)";
    m["gui.gen.dev.btn_github"]   = L"GitHub を開く";
    m["gui.gen.dev.btn_website"]  = L"公式サイトを開く";
    m["gui.gen.dev.btn_issues"]   = L"Issue・不具合報告";
    m["gui.gen.dev.btn_copy"]     = L"開発情報をコピー";

    // Explicit Option Footnotes
    m["gui.footnote.chromium_boost"]   = L"※ Chromium 系ブラウザー (Chrome・Edge 等) を再起動すると反映されます。";
    m["gui.footnote.auto_gdi_scaling"] = L"※ 新規起動するレガシーアプリ・ダイアログから即時適用されます (起動中のアプリは再起動が必要)。";
    m["gui.footnote.fontsub.rules"]    = L"※ フック済みアプリは即時またはアプリ再起動後に反映されます。レガシー OS の FontSubstitutes が変更された場合のみシステムの再起動を推奨します。";
    m["gui.footnote.fontsub.winui"]    = L"※ フォントサイズは即時反映されます (一部シェル UI はエクスプローラー再起動または再サインインを推奨・Firefox タブ/タイトルバー対応・Chrome タブバーは Chromium 固定 12px 仕様)。レガシー OS ダイアログのフォント変更 (FontSubstitutes) はシステム再起動後に完全反映されます。";
    m["gui.footnote.fontsub.common"]   = L"※ 実行中のアプリは即時または再起動後に適用されます。システム既定の Sans-serif がレガシー FontSubstitutes に連動する場合は、完全反映のためシステムの再起動をおすすめします。";
    m["gui.footnote.mac.ide_restart"]  = L"※ キーマップの登録・変更後、該当 IDE を再起動すると反映されます。";
    m["gui.footnote.apply_to_tray"]    = L"※ 設定変更と同時に saeot 設定ウィンドウへ即時反映されます (再起動・再ログイン不要)。";
    m["gui.fontsub.saved_metrics_instant"] = L"✓ 保存・即時適用しました (WindowMetrics 更新済み・一部シェル UI はエクスプローラー再起動または再サインイン後に反映)";
    m["gui.fontsub.replaced_badge_tip"]         = L"フォント置換が適用された項目 (完全適用にはアプリまたはシステムの再起動を推奨)";
    m["gui.fontsub.footnote.dirty"]             = L"未保存の変更 · [保存して適用] をクリック";
    m["gui.fontsub.footnote.reboot_rec"]        = L"印の項目は完全適用にシステム再起動を推奨 (%zu件適用中)";
    m["gui.fontsub.footnote.reboot_rec_restore"] = L"既定に復元済み · 完全適用にシステム再起動を推奨";
    m["gui.fontsub.footnote.active"]            = L"印の置換を適用中 (%zu件・一部アプリは再起動で反映)";
    m["gui.fontsub.footnote.saved_instant"]     = L"印の項目を保存・適用済み (%zu件・一部シェル UI は再サインインで反映)";
    m["gui.fontsub.footnote.none"]              = L"適用中のフォント置換はありません";

    // Transparent NFD -> NFC Non-English Rendering & Clipboard Detection
    m["nfd.render.off"]              = L"オフ（元の NFD のまま表示）";
    m["nfd.render.nfc_only"]         = L"オン・NFC として表示（既定）";
    m["nfd.clip.off"]                = L"オフ";
    m["nfd.clip.notify"]             = L"検出時に通知・クリックで NFC 変換（既定）";
    m["nfd.clip.auto"]               = L"クリップボードを自動で NFC 変換";
    m["gui.sec.nfd"]                 = L"NFD";
    m["gui.nfd.desc"]                = L"ハングル字母分解、日本語の結合濁点・半濁点、ベトナム語・欧州言語の結合記号などの NFD 文字列を、ファイル名や元データを変更せずに NFC として自然に表示します。";
    m["gui.lbl.nfd_render"]          = L"NFD → NFC 表示方式";
    m["gui.footnote.nfd_render"]     = L"※ 即時反映されます。実際のファイル名やテキスト本体は変更せず、表示のみ合成します。";
    m["gui.lbl.nfd_clip"]            = L"クリップボード NFD 検出・変換";
    m["gui.footnote.nfd_clip"]       = L"※ テキストコピー時のみ動作し、ファイルコピー（エクスプローラー）は安全に無視します。";
    m["gui.nfd.test.header"]         = L"リアルタイム NFC ↔ NFD 双方向編集テスト";
    m["gui.nfd.test.desc"]           = L"NFC・NFD のどちらを編集しても反対側がリアルタイムに同期されます。";
    m["gui.nfd.test.nfc_label"]      = L"NFC（合成済み）";
    m["gui.nfd.test.nfd_label"]      = L"NFD（分解形式）";
    m["gui.nfd.test.nfc_ph"]         = L"NFC 文字列を入力または貼り付け...";
    m["gui.nfd.test.nfd_ph"]         = L"NFD 文字列を入力または貼り付け...";
    m["gui.nfd.test.sample_ko"]      = L"韓国語";
    m["gui.nfd.test.sample_ja"]      = L"日本語";
    m["gui.nfd.test.sample_eu"]      = L"ベトナム・欧州";
    m["gui.nfd.test.sample_mix"]     = L"混在";
    m["gui.nfd.test.meta_nfc"]       = L"UTF-16: %zu 単位";
    m["gui.nfd.test.meta_nfd"]       = L"UTF-16: %zu 単位・NFD %zu 件";
    m["menu.nfd_clip_normalize"]     = L"クリップボード NFD → NFC 変換 (%zu文字・\"%s\")";
    m["balloon.nfd_clip.title"]      = L"クリップボードで NFD 文字列を検出";
    m["balloon.nfd_clip.msg"]        = L"%zu個の分解文字を検出しました (\"%s\")。この通知をクリックするかトレイメニューから NFC へ変換できます。";
    m["balloon.nfd_clip_auto.title"] = L"クリップボード NFD → NFC 自動変換完了";
    m["balloon.nfd_clip_auto.msg"]   = L"%zu個の NFD 分解文字を標準 NFC に自動変換しました (\"%s\")。";
    m["balloon.nfd_clip_done.title"] = L"クリップボードを NFC に変換しました";
    m["balloon.nfd_clip_done.msg"]   = L"%zu個の NFD 分解文字を標準 NFC に変換して反映しました (\"%s\")。";

    // System Settings Tab
    m["gui.nav.system"]                  = L"システムデザイン設定";
    m["gui.sys.banner.title"]            = L"Windows シェルアイコンオーバーレイ設定";
    m["gui.sys.banner.desc"]             = L"ショートカット矢印や管理者権限シールドアイコンを非表示にしたり、アイコンのデザインを損なわないミニマルなオーバーレイへ主要サイズ別に差し替えます。";
    m["gui.sys.shortcut.title"]          = L"ショートカット矢印オーバーレイ (左下・Shell Icons\\29)";
    m["gui.sys.shortcut.desc"]           = L".lnk ショートカット左下の大きな矢印ボックスを、主要アイコンサイズ別に非表示またはミニマルなデザインへ置き換えます。";
    m["gui.sys.shield.title"]            = L"管理者権限シールドオーバーレイ (右下・Shell Icons\\77)";
    m["gui.sys.shield.desc"]             = L"管理者権限の実行ファイル・ショートカット右下の大きな UAC シールドを、主要アイコンサイズ別に非表示またはすっきりしたデザインへ置き換えます。";
    m["gui.sys.quick_all"]               = L"すべてのサイズへ一括適用:";
    m["gui.sys.preview.title"]           = L"サイズ別リアルタイムプレビュー (実際に生成されるマルチ解像度 .ico と同一)";
    m["gui.sys.size.16"]                 = L"小 (16〜24 px)";
    m["gui.sys.size.32"]                 = L"中 (32〜40 px)";
    m["gui.sys.size.48"]                 = L"大 (48〜64 px)";
    m["gui.sys.size.96"]                 = L"特大 (96〜256 px)";
    m["gui.sys.size.16_short"]           = L"16 px";
    m["gui.sys.size.32_short"]           = L"32 px";
    m["gui.sys.size.48_short"]           = L"48 px";
    m["gui.sys.size.96_short"]           = L"96 px+";
    m["gui.sys.style.default"]           = L"Windows 標準";
    m["gui.sys.style.hidden"]            = L"非表示 (表示しない)";
    m["gui.sys.style.shortcut.minimal"]  = L"ミニマルコーナー矢印";
    m["gui.sys.style.shortcut.badge"]    = L"ミニマルフロストバッジ";
    m["gui.sys.style.shortcut.dot"]      = L"極小コーナードット";
    m["gui.sys.style.shield.minimal"]    = L"ミニモノクロシールド";
    m["gui.sys.style.shield.badge"]      = L"ミニカラーガラスシールド";
    m["gui.sys.style.shield.dot"]        = L"極小権限ドット";
    m["gui.sys.style.custom"]            = L"カスタム .ico ファイル";
    m["gui.sys.custom_ico.lbl"]          = L"カスタム .ico パス:";
    m["gui.sys.custom_ico.placeholder"]  = L"例: C:\\Icons\\my_overlay.ico (空欄時は Windows 標準を使用)";
    m["gui.sys.custom_ico.browse"]       = L"参照...";
    m["gui.sys.footnote"]                = L"※ [適用してエクスプローラーを再起動] を押すと、PC を再起動せずに約 2 秒で即時反映されます。エクスプローラーを再起動しない場合は、再サインインまたはシステム再起動後に反映されます。全サイズを「Windows 標準」に戻すと元のレジストリがきれいに復元されます。";
    m["gui.sys.btn.save_apply"]          = L"保存して適用";
    m["gui.sys.btn.apply_restart_exp"]   = L"適用してエクスプローラーを再起動 (即時反映)";
    m["gui.sys.btn.reset_default"]       = L"Windows 標準へ復元";
    m["gui.sys.status.clean"]            = L"保存済みの設定と一致しています。";
    m["gui.sys.status.dirty"]            = L"未保存の変更があります — 下のボタンから適用してください。";
    m["gui.sys.status.applied"]          = L"✓ 適用完了 — エクスプローラーを再起動するか再サインインするとアイコンが更新されます。";
    m["gui.sys.status.applied_restarted"]= L"✓ 適用およびアイコンキャッシュ更新が完了しました (再起動不要で即時反映)";
    m["gui.sys.status.reset"]            = L"✓ Windows 標準のシェルアイコンオーバーレイへ復元しました。";
    m["gui.sys.status.need_admin"]       = L"⚠ HKLM Shell Icons の変更には管理者権限が必要です。";
    m["gui.sys.status.failed"]           = L"✗ アイコンファイルの生成または適用に失敗しました。";
    m["gui.sys.status.restarting"]       = L"アイコンキャッシュを削除し、エクスプローラーを再起動しています...";
    m["balloon.sysicons_saved.title"]    = L"saeot — システムアイコン";
    m["balloon.sysicons_saved.msg"]      = L"ショートカット矢印・管理者シールドの設定を適用しました。";
    m["balloon.sysicons_saved.msg_restarted"] = L"アイコンキャッシュを更新し、エクスプローラーを再起動して即時反映しました。";

    // Rendering & Compatibility Sub-Tabs (Exclusion List)
    m["gui.rend.tab.rendering"]          = L"レンダリング";
    m["gui.rend.tab.compat"]             = L"互換性";
    m["gui.compat.title"]                = L"レンダリング例外リスト";
    m["gui.compat.desc"]                 = L"リストで有効になっているプログラムには saeot のフォントレンダリングを適用しません。左端のトグルをオフにすると、リストに残したまま一時的にレンダリングを再開できます。";
    m["gui.compat.add_placeholder"]      = L"実行ファイル名またはパスを入力 (例: app.exe)";
    m["gui.compat.comment_placeholder"]  = L"簡単なメモ（任意 · 例: UI 文字崩れ、社内ツール）";
    m["gui.compat.btn.browse"]           = L"参照...";
    m["gui.compat.btn.add"]              = L"追加";
    m["gui.compat.btn.remove"]           = L"削除";
    m["gui.compat.search_placeholder"]   = L"例外リストを検索 (例: exe 名、メモ、分類)...";
    m["gui.compat.summary_fmt"]          = L"ユーザー例外 %zu件 (有効 %zu件) · 標準例外 %zu件";
    m["gui.compat.sec.user"]             = L"ユーザー指定の例外プログラム";
    m["gui.compat.user_empty"]           = L"追加されたユーザー例外はありません。上の入力欄から実行ファイル名 (.exe) を追加してください。";
    m["gui.compat.sec.builtin"]          = L"標準の互換性例外プログラム";
    m["gui.compat.builtin_badge"]        = L"標準例外 · 編集不可";
    m["gui.compat.builtin_note"]         = L"システムの安定性とセキュリティ・アンチチート互換性のため、標準で saeot レンダリングから除外されるプログラム一覧です。";
    m["gui.compat.no_match"]             = L"検索条件に一致する例外プログラムがありません。";
    m["gui.compat.toggle_tip"]           = L"リストに保持したまま例外適用の有効／無効を切り替えます。";
    m["gui.compat.state.active"]         = L"例外適用中";
    m["gui.compat.state.inactive"]       = L"無効";
    m["gui.compat.locked_label"]         = L"編集不可";
    m["gui.compat.locked_tip"]           = L"互換性とシステム保護のため常に除外される標準項目です。";
    m["gui.compat.cat.system"]           = L"OS コア";
    m["gui.compat.cat.security"]         = L"セキュリティ · アンチチート";
    m["gui.compat.cat.gpu"]              = L"GPU デーモン";
    m["gui.compat.cat.cli"]              = L"CLI · バックグラウンド";
    m["gui.compat.cat.saeot"]            = L"saeot 内部";
    m["gui.compat.msg.invalid"]          = L"有効な実行ファイル名 (例: app.exe) を入力してください。";
    m["gui.compat.msg.already_builtin"]  = L"'%s' はすでに標準の互換性例外リストに含まれています。";
    m["gui.compat.msg.duplicate"]        = L"'%s' はすでにユーザー例外リストで有効です。";
    m["gui.compat.msg.added"]            = L"'%s' をレンダリング例外リストに追加して適用しました。";
    m["gui.compat.msg.removed"]          = L"'%s' をレンダリング例外リストから削除しました。";
    m["gui.compat.msg.enabled"]          = L"'%s' のレンダリング例外を有効にしました。";
    m["gui.compat.msg.disabled"]         = L"'%s' のレンダリング例外を無効にしました (リスト保持)。";
    m["gui.compat.msg.comment_updated"]  = L"'%s' のメモを更新しました。";

    // macOS Keyboard Input Top Tabs & Compatibility Exclusion List
    m["gui.macinput.top.main"]                     = L"macOS 風キー入力";
    m["gui.macinput.top.compat"]                   = L"互換性";
    m["gui.macinput.compat.title"]                 = L"macOS キー入力例外リスト";
    m["gui.macinput.compat.desc"]                  = L"リストで有効になっているプログラムがアクティブな間は、macOS 特殊文字ショートカットやサブワード移動を適用せず元のキー入力をそのまま通します。左端のトグルをオフにすると、リストに残したまま一時的に再有効化できます。";
    m["gui.macinput.compat.comment_placeholder"]   = L"簡単なメモ（任意 · 例: ショートカット競合、リモートデスクトップ）";
    m["gui.macinput.compat.target_lbl"]            = L"適用対象";
    m["gui.macinput.compat.target.both"]           = L"両方 (特殊文字 + サブワード)";
    m["gui.macinput.compat.target.chars"]          = L"macOS 特殊文字ショートカットのみ";
    m["gui.macinput.compat.target.subword"]        = L"macOS 風サブワード移動のみ";
    m["gui.macinput.compat.summary_fmt"]           = L"特殊文字 %zu件 (有効 %zu件) · サブワード %zu件 (有効 %zu件) · 標準例外 %zu件";
    m["gui.macinput.compat.sec.chars"]             = L"macOS 特殊文字ショートカット例外プログラム";
    m["gui.macinput.compat.chars_empty"]           = L"追加された特殊文字ショートカット例外はありません。上の入力欄から実行ファイル名 (.exe) を追加してください。";
    m["gui.macinput.compat.sec.subword"]           = L"macOS 風サブワード移動例外プログラム";
    m["gui.macinput.compat.subword_empty"]         = L"追加されたサブワード移動例外はありません。上の入力欄から実行ファイル名 (.exe) を追加してください。";
    m["gui.macinput.compat.builtin_note"]          = L"アンチチート誤検知の防止とゲーム互換性のため、標準で macOS キー入力フックから自動除外されるプログラム・ルール一覧です。";
    m["gui.macinput.compat.cat.active_ac"]         = L"アンチチート · 即時解除";
    m["gui.macinput.compat.cat.idle_ac"]           = L"アンチチート常駐サービス";
    m["gui.macinput.compat.cat.game_auto"]         = L"ゲーム自動検出";
    m["gui.macinput.compat.msg.added"]             = L"'%s' を macOS キー入力例外リストに追加して適用しました。";
    m["gui.macinput.compat.msg.removed"]           = L"'%s' を macOS キー入力例外リストから削除しました。";
    m["gui.macinput.compat.msg.enabled"]           = L"'%s' の macOS キー入力例外を有効にしました。";
    m["gui.macinput.compat.msg.disabled"]          = L"'%s' の macOS キー入力例外を無効にしました (リスト保持)。";
    m["gui.macinput.compat.msg.duplicate"]         = L"'%s' は選択した例外リストですでに有効です。";
    m["gui.macinput.compat.msg.already_builtin"]   = L"'%s' はすでに標準の互換性例外 (アンチチート・ゲーム保護) に含まれています。";
    m["gui.macinput.compat.msg.comment_updated"]   = L"'%s' のメモを更新しました。";

    // Install / Update Completion Restart Recommendation Dialog
    m["gui.rst.setup_title_install"] = L"saeot インストール完了";
    m["gui.rst.setup_title_upgrade"] = L"saeot アップデート完了";
    m["gui.rst.setup_hdr_install"]   = L"v%s のインストールが完了しました — システムの再起動を推奨します";
    m["gui.rst.setup_hdr_upgrade"]   = L"v%s へのアップデートが完了しました — システムの再起動を推奨します";
    m["gui.rst.setup_hooked_hdr"]    = L"旧バージョンを保持したまま実行中のプロセス (%zu件):";
    m["gui.rst.recommend_title"]     = L"システムの再起動を推奨";
    m["gui.rst.recommend_msg"]       = L"実行中の全アプリ・システム UI・シェルアイコンオーバーレイ・フォントキャッシュへ完全に反映するため、Windows の再起動を推奨します。";
    m["gui.rst.explorer_hint"]       = L"今すぐ再起動できない場合は「Explorer 再起動」でタスクバーとデスクトップを即時更新するか、「あとで」を選んで後ほど再起動できます。";
    m["gui.rst.btn_restart_sys"]     = L"システム再起動";
    m["gui.rst.btn_restart_exp"]     = L"Explorer 再起動";
    m["gui.rst.btn_later"]           = L"あとで";
    m["gui.rst.err_restart_sys"]     = L"システム再起動を開始できませんでした。スタートメニューから手動で再起動してください。";
    m["gui.rst.msg_restarting_exp"]  = L"Windows エクスプローラーを安全に再起動しています...";
    m["gui.rst.msg_restarted_exp"]   = L"Windows エクスプローラーを再起動し、シェルおよびアイコンキャッシュを更新しました。";
    m["gui.rst.err_restart_exp"]     = L"Explorer の再起動に失敗しました。必要に応じて Windows を再起動してください。";

    // Diagnostics Connected Sub-Tabs (Logs | Performance Monitor)
    m["gui.diag.tab.logs"]                 = L"ログ";
    m["gui.diag.tab.perf"]                 = L"パフォーマンス";
    m["gui.perf.banner.title"]             = L"saeot リソース・パフォーマンス リアルタイムモニター";
    m["gui.perf.banner.sub"]               = L"PC 全体ではなく、saeot コアプロセス (サービス・トレイ) とフック先アプリ内の saeot 描画ロジックが使用したリソースのみを分離計測します。";
    m["gui.perf.state.live"]               = L"リアルタイム計測中 · 1秒";
    m["gui.perf.state.paused"]             = L"一時停止中";
    m["gui.perf.btn.pause"]                = L"一時停止";
    m["gui.perf.btn.resume"]               = L"再開";
    m["gui.perf.btn.refresh"]              = L"今すぐ更新";
    m["gui.perf.specs.title"]              = L"システム仕様および saeot エンジン構成";
    m["gui.perf.specs.cpu"]                = L"プロセッサ (CPU)";
    m["gui.perf.specs.gpu"]                = L"グラフィックス (GPU)";
    m["gui.perf.specs.ram"]                = L"システムメモリ (RAM)";
    m["gui.perf.specs.ram_avail"]          = L"空き";
    m["gui.perf.specs.os"]                 = L"オペレーティングシステム";
    m["gui.perf.specs.disp"]               = L"ディスプレイ構成";
    m["gui.perf.specs.disp_count"]         = L"%zu台接続";
    m["gui.perf.specs.disp_primary"]       = L", 主";
    m["gui.perf.specs.saeot"]              = L"saeot エンジン仕様";
    m["gui.perf.specs.cache_cap"]          = L"プロセス毎グリフキャッシュ上限 %zu件";
    m["gui.perf.chart.mem_title"]          = L"saeot メモリ占有率・変化率";
    m["gui.perf.chart.mem_leg_share"]      = L"saeot メモリ占有率 (%)";
    m["gui.perf.chart.mem_leg_delta"]      = L"メモリ変化率 (Δ KB/s)";
    m["gui.perf.chart.io_title"]           = L"saeot I/O 使用量・変化率";
    m["gui.perf.chart.io_leg_rate"]        = L"saeot I/O 転送量 (KB/s)";
    m["gui.perf.chart.io_leg_delta"]       = L"I/O 変化率 (Δ KB/s)";
    m["gui.perf.chart.cpugpu_title"]       = L"saeot CPU・GPU 使用率";
    m["gui.perf.chart.cpu_leg"]            = L"saeot CPU 使用率 (%)";
    m["gui.perf.chart.gpu_leg"]            = L"saeot GPU 使用率 (%)";
    m["gui.perf.chart.window_60s"]         = L"直近 60秒";
    m["gui.perf.mem_sub"]                  = L"コアプロセス %.1f MB · フックキャッシュ %.1f MB";
    m["gui.perf.io_sub"]                   = L"コア R/W %.1f KB/s · フックフォント/ミラー I/O %.1f KB/s";
    m["gui.perf.cpugpu_sub"]               = L"CPU (コア %.2f%% + フック %.2f%%) · GPU (コア %.2f%% + フック処理 %.2f%% · VRAM %.1f MB) · キャッシュ的中 %.1f%% · 描画 %.0f/s";
    m["gui.perf.procs.title"]              = L"saeot プロセス";
    m["gui.perf.procs.sub"]                = L"実行中の saeot 関連プロセスごとのリアルタイム CPU・GPU・メモリ・I/O 使用量です。";
    m["gui.perf.procs.summary"]            = L"実行中 %zu件";
    m["gui.perf.procs.summary_short"]      = L"コア %zu · フック %zu件";
    m["gui.perf.procs.search_placeholder"] = L"プロセス名、PID、役割、ウィンドウタイトルで検索...";
    m["gui.perf.procs.col_proc"]           = L"プロセス";
    m["gui.perf.procs.col_pid"]            = L"PID";
    m["gui.perf.procs.col_arch"]           = L"アーキ";
    m["gui.perf.procs.col_mode"]           = L"役割";
    m["gui.perf.procs.col_cpu"]            = L"saeot CPU";
    m["gui.perf.procs.col_gpu"]            = L"saeot GPU";
    m["gui.perf.procs.col_mem"]            = L"saeot メモリ";
    m["gui.perf.procs.col_io"]             = L"saeot I/O";
    m["gui.perf.procs.col_title"]          = L"ウィンドウタイトル";
    m["gui.perf.procs.empty"]              = L"saeot 関連プロセスはまだ検出されていません。";
    m["gui.perf.procs.no_match"]           = L"検索条件に一致するプロセスがありません。";
    m["gui.perf.procs.tip_host_ram"]       = L"ホストプロセス全体のワーキングセット";
    m["gui.perf.procs.tip_hit_rate"]       = L"グリフキャッシュ的中率";
    m["gui.perf.role.svc"]                 = L"バックグラウンドサービス";
    m["gui.perf.role.tray"]                = L"トレイ · 設定 UI";
    m["gui.perf.role.helper32"]            = L"32-bit WoW64 ヘルパー";
    m["gui.perf.role.cli"]                 = L"CLI ツール";
    m["gui.perf.role.setup"]               = L"セットアップ · 更新";
    m["gui.perf.mode.core"]                = L"saeot コア";
    m["gui.perf.mode.full"]                = L"フルフック";
    m["gui.perf.mode.shell_xaml"]          = L"Shell XAML 安全";
    m["gui.perf.mode.safe_font"]           = L"安全フォント専用";
    m["gui.perf.mode.office_c2r"]          = L"Office C2R";
    m["gui.perf.mode.console"]             = L"コンソール互換";
    m["gui.perf.mode.ext_ft"]              = L"外部 FreeType";
    m["gui.perf.mode.self_tray"]           = L"設定 UI 本体";
    m["gui.perf.mode.hooked"]              = L"フック適用中";

    // Error Notification Dedup, Silent Mode, Red Tray Alert Badge & Diag Quick-Exclude
    m["tray.tip.error_suffix"]             = L"⚠ エラー %zu件";
    m["menu.diag_errors"]                  = L"⚠ エラーログを確認 (%zu件)...";
    m["gui.chk.error_notifications"]       = L"エラー発生時に Windows システム通知を表示";
    m["gui.footnote.error_notifications"]  = L"※ 同じ種類のエラーはプロセス種別ごとに 1 回のみ通知されます。オフにするとシステム通知は表示されず、トレイアイコンの赤い「!」バッジのみで知らせます。";
    m["gui.diag.col_action"]               = L"クイック操作";
    m["gui.diag.btn_quick_exclude"]        = L"除外リストへ追加";
    m["gui.diag.btn_excluded_done"]        = L"除外登録済み";
    m["gui.diag.action_taken"]             = L"対処済み";
    m["gui.diag.tip_quick_exclude"]        = L"「%s」を saeot レンダリング除外リストと macOS ショートカット除外リストの両方にすぐ追加します。";
    m["gui.diag.tip_excluded_done"]        = L"「%s」はすでに saeot レンダリングと macOS ショートカットの除外リストに登録されています。";
    m["gui.diag.exclude_comment_fmt"]      = L"エラーログから追加 (%s)";
    m["gui.diag.exclude_comment_default"]  = L"エラーログから追加";
    m["gui.diag.msg_excluded_both"]        = L"「%s」を saeot レンダリング除外と macOS ショートカット除外の両リストに追加し、即時適用しました。";
    m["gui.diag.msg_already_excluded"]     = L"「%s」はすでに両方の除外リストに登録されています。";
    m["gui.diag.msg_exclude_failed"]       = L"除外リストの保存に失敗しました。もう一度お試しください。";

    // Snake Mini-Game
    m["gui.nav.snake"]                     = L"スネーク";
    m["gui.snake.highscores.title"]        = L"スネーク ハイスコア";
    m["gui.snake.btn.challenge"]           = L"挑戦";
    m["gui.snake.col.score"]               = L"獲得スコア";
    m["gui.snake.col.stage"]               = L"到達ステージ";
    m["gui.snake.col.date"]                = L"記録日時";
    m["gui.snake.highscores.empty"]        = L"まだ記録がありません。[挑戦] を押して 1,000 ステージのスネークに挑戦してみましょう。";
    m["gui.snake.page.title"]              = L"スネーク";
    m["gui.snake.page.desc"]               = L"ライフ 1 つだけでノンストップ 1,000 ステージに挑戦します。難易度が急上昇しグリッドも拡大、サブピクセル描画が滑らかな Saeot レンダリングへと進化します。";
    m["gui.snake.hud.stage"]               = L"ステージ %d / %d";
    m["gui.snake.hud.score"]               = L"スコア %d";
    m["gui.snake.hud.food"]                = L"目標 %d / %d";
    m["gui.snake.hud.grid"]                = L"グリッド %d×%d";
    m["gui.snake.hud.lives"]               = L"ライフ %d";
    m["gui.snake.hud.style"]               = L"サブピクセル → Saeot %d%%";
    m["gui.snake.banner.grid_up"]          = L"グリッド拡大 %d×%d";
    m["gui.snake.btn.start"]               = L"スタート";
    m["gui.snake.btn.pause"]               = L"一時停止";
    m["gui.snake.btn.resume"]              = L"再開";
    m["gui.snake.btn.restart"]             = L"リスタート";
    m["gui.snake.btn.quit"]                = L"ゲーム終了";
    m["gui.snake.overlay.ready_title"]     = L"挑戦準備完了";
    m["gui.snake.overlay.ready_sub"]       = L"矢印キー(↑↓←→) または WASD で開始 · Space / P で一時停止 · ライフは 1 つのみ。";
    m["gui.snake.overlay.paused_title"]    = L"一時停止中";
    m["gui.snake.overlay.paused_sub"]      = L"Space または [再開] を押してプレイを続けてください。";
    m["gui.snake.overlay.clear_title"]     = L"ステージ %d クリア！";
    m["gui.snake.overlay.clear_sub"]       = L"次のステージへ進みます...";
    m["gui.snake.overlay.gameover_title"]  = L"ゲームオーバー";
    m["gui.snake.overlay.gameover_sub"]    = L"最終スコア %d · 到達ステージ %d / 1000";
    m["gui.snake.overlay.victory_title"]   = L"全 1,000 ステージ完全制覇！";
    m["gui.snake.overlay.victory_sub"]     = L"最終スコア %d · Saeot レンダリング達成！";
    m["gui.snake.overlay.new_record"]      = L"★ ハイスコア Top 10 に登録されました！";
    m["gui.snake.controls_hint"]           = L"操作: ↑ ↓ ← → または W A S D · 一時停止: Space / P · 公平なプレイのため 4:3 固定比率 (20×15 → 48×36 動的グリッド) で表示されます。";
}

} // namespace saeot::i18n
